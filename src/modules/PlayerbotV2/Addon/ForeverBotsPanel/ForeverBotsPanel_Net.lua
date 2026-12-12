--[[
ForeverBots Panel: hidden requests to the server's bot module (roster, gear, quests, dungeon finder, positions).

Ported from the ForeverBots add-on by Karrz (ForeverBots_Net.lua, GPL-2.0, see README). Same wire format, so the panel works
with or without ForeverBots installed:
  the add-on sends itself a frame "1|<seq hex>|<part>|<parts>|<TYPE>|<fields>" under the PBC prefix and the server answers the
  same way, hidden from chat. Fields are joined by "|"; inside a field "\" is written "\\" and "|" is written "\p". Long frames
  come in parts. Answers arrive as add-on messages or, on clients that drop those, as system lines starting with "PBC~" (hidden).
When ForeverBots is installed too, both add-ons see every answer; each one only takes the answers to its own requests.
]]

local ADDON, ns = ...
local Net = {}
ns.Net = Net

Net.PREFIX = "PBC"
Net.CHUNK = 200          -- payload bytes per part; the envelope adds about 30, the client limit is 255
Net.TIMEOUT = 6          -- seconds before a request's callback gets (nil, "timeout")
Net.GAP, Net.WAIT, Net.TRIES = 0.15, 1.0, 10

local prefixOk = false
do
    local reg = C_ChatInfo and C_ChatInfo.RegisterAddonMessagePrefix or RegisterAddonMessagePrefix
    if reg then
        local ok, res = pcall(reg, Net.PREFIX)
        prefixOk = ok and res ~= false
    end
end
function Net.Ready() return prefixOk end

local function IsSecret(v) return issecretvalue ~= nil and issecretvalue(v) end

local function SafeName(unit)
    local n = UnitName and UnitName(unit)
    if n == nil or IsSecret(n) then return nil end
    return n
end
ns.SafeName = ns.SafeName or SafeName

function Net.Escape(s)
    s = tostring(s or "")
    return (s:gsub("\\", "\\\\"):gsub("|", "\\p"))
end

local function Unescape(s)
    if not s:find("\\", 1, true) then return s end
    local out, i, n = {}, 1, #s
    while i <= n do
        local c = s:sub(i, i)
        if c == "\\" and i < n then
            local nx = s:sub(i + 1, i + 1)
            out[#out + 1] = (nx == "p") and "|" or nx
            i = i + 2
        else
            out[#out + 1] = c
            i = i + 1
        end
    end
    return table.concat(out)
end
Net.Unescape = Unescape

-- Split on the "|" that are not escaped, then unescape each field.
function Net.Split(s)
    local fields, start, i, n = {}, 1, 1, #s
    while i <= n do
        local c = s:sub(i, i)
        if c == "\\" and i < n then
            i = i + 2
        elseif c == "|" then
            fields[#fields + 1] = Unescape(s:sub(start, i - 1))
            start = i + 1
            i = i + 1
        else
            i = i + 1
        end
    end
    fields[#fields + 1] = Unescape(s:sub(start))
    return fields
end

-- Frames the server sends. Anything else under PBC is a request coming back to us, which is skipped.
local ANSWERS = { ROSTER_RESP = true, BOT_DETAIL_RESP = true, STATS_RESP = true, PONG = true, ALTS_RESP = true,
                  EVENT_PUSH = true, SUMMON_RESP = true, LOGIN_RESP = true, LOGOUT_RESP = true, SELF_RESP = true,
                  GEAR_RESP = true, BAGS_RESP = true, QUESTS_RESP = true, SPEC_RESP = true, LFG_RESP = true,
                  ASSIGN_RESP = true, PLACE_RESP = true, HIRE_RESP = true }
Net.ANSWERS = ANSWERS

Net.seq = math.random(1, 0x3fffffff)
Net.pending = {}         -- seq -> { cb, mtype, at }
Net.parts = {}           -- seq -> { total, got, mtype, [i] = text, at }
Net.queue, Net.pumping = {}, false

local function Now() return GetTime and GetTime() or 0 end

-- Where a message to the server goes: the group channel when you are in a group, else a whisper to yourself.
function Net.Channel()
    if IsInRaid and IsInRaid() then return "RAID" end
    if (IsInGroup and IsInGroup()) or (GetNumPartyMembers and GetNumPartyMembers() > 0) then return "PARTY" end
    return "WHISPER", SafeName("player")
end

local function SendPart(text)
    local send = C_ChatInfo and C_ChatInfo.SendAddonMessage or SendAddonMessage
    local channel, me = Net.Channel()
    if not (prefixOk and send and (me or channel ~= "WHISPER")) then return false, nil end
    local ok, res = pcall(send, Net.PREFIX, text, channel, me)
    if ok and (res == nil or res == true or res == 0 or (Enum and Enum.SendAddonMessageResult and res == Enum.SendAddonMessageResult.Success)) then
        return true
    end
    return false, ok and tonumber(res) or nil
end

-- The client lets about ten add-on messages out at once, then one a second (result 3 or 8 = throttled): parts wait their turn.
local THROTTLED = { [3] = true, [8] = true }
function Net.Pump()
    local head = Net.queue[1]
    if not head then Net.pumping = false return end
    local sent, code = SendPart(head.text)
    if not sent and code and THROTTLED[code] and head.tries < Net.TRIES and C_Timer and C_Timer.After then
        head.tries = head.tries + 1
        C_Timer.After(Net.WAIT, Net.Pump)
        return
    end
    table.remove(Net.queue, 1)
    if not sent then
        local p = Net.pending[head.seq]
        Net.pending[head.seq] = nil
        if p and p.cb then pcall(p.cb, nil, "not sent" .. (code and (" (" .. code .. ")") or "")) end
    end
    if Net.queue[1] and C_Timer and C_Timer.After then
        C_Timer.After(Net.GAP, Net.Pump)
    else
        Net.pumping = false
    end
end

-- Net.Request(mtype, fields, cb): cb(fields, mtype) with the answer's fields, or cb(nil, reason).
function Net.Request(mtype, fields, cb)
    if not prefixOk then
        if cb then pcall(cb, nil, "no prefix") end
        return nil
    end
    Net.seq = (Net.seq % 0x7ffffffe) + 1
    local seq = Net.seq
    local esc = {}
    for i, f in ipairs(fields or {}) do esc[i] = Net.Escape(f) end
    local body = table.concat(esc, "|")
    local total = math.max(1, math.ceil(#body / Net.CHUNK))
    for i = 1, total do
        local piece = body:sub((i - 1) * Net.CHUNK + 1, i * Net.CHUNK)
        Net.queue[#Net.queue + 1] = { seq = seq, tries = 0,
            text = string.format("1|%08x|%d|%d|%s|%s", seq, i, total, mtype, piece) }
    end
    if cb then Net.pending[seq] = { cb = cb, mtype = mtype, at = Now() } end
    if not Net.pumping then
        Net.pumping = true
        Net.Pump()
    end
    return seq
end

-- A bot order without chat: "<bot name>", verb, args... The bot answers the way it answers a whisper.
function Net.Cmd(addr, verb, ...)
    local fields = { addr, verb }
    for i = 1, select("#", ...) do fields[#fields + 1] = tostring((select(i, ...))) end
    return Net.Request("CMD", fields)
end

local function Deliver(seq, mtype, body)
    local p = Net.pending[seq]
    -- EVENT_PUSH is the server's own message (alt logged in, summon refused ...): no request of ours waits for it
    if not p and mtype == "EVENT_PUSH" and Net.onPush then
        local ok, err = pcall(Net.onPush, Net.Split(body))
        if not ok and ns.Print then ns.Print("window error: " .. tostring(err)) end
        return
    end
    if not p then return end             -- an answer to another add-on's request (ForeverBots), not ours
    Net.pending[seq] = nil
    if p.cb then
        local ok, err = pcall(p.cb, Net.Split(body), mtype)
        if not ok and ns.Print then ns.Print("window error: " .. tostring(err)) end
    end
end

-- Parses one received part. Returns true when it was a server frame.
function Net.OnMessage(text)
    if type(text) ~= "string" or IsSecret(text) then return false end
    local seqHex, idx, tot, mtype, payload = text:match("^1|(%x+)|(%d+)|(%d+)|([%u_]+)|(.*)$")
    if not seqHex or not ANSWERS[mtype] then return false end
    local seq = tonumber(seqHex, 16)
    idx, tot = tonumber(idx), tonumber(tot)
    if not (seq and idx and tot) or idx < 1 or idx > tot or tot > 64 then return false end
    if tot == 1 then
        Deliver(seq, mtype, payload)
        return true
    end
    local buf = Net.parts[seq]
    if not buf or buf.total ~= tot then
        buf = { total = tot, got = 0, mtype = mtype, at = Now() }
        Net.parts[seq] = buf
    end
    if not buf[idx] then
        buf[idx] = payload
        buf.got = buf.got + 1
    end
    if buf.got == buf.total then
        Net.parts[seq] = nil
        local all = {}
        for i = 1, buf.total do all[i] = buf[i] end
        Deliver(seq, buf.mtype, table.concat(all))
    end
    return true
end

-- Requests nobody answered get (nil, "timeout") so a window never waits forever.
function Net.Sweep()
    local now = Now()
    local late = {}
    for seq, p in pairs(Net.pending) do
        if now - p.at > Net.TIMEOUT then late[#late + 1] = seq end
    end
    for _, seq in ipairs(late) do
        local p = Net.pending[seq]
        Net.pending[seq] = nil
        if p and p.cb then pcall(p.cb, nil, "timeout") end
    end
    for seq, buf in pairs(Net.parts) do
        if now - buf.at > Net.TIMEOUT then Net.parts[seq] = nil end
    end
end

-- Answers come as hidden add-on messages, or as system lines starting with SYS_MARKER that the chat frames hide.
local SYS_MARKER = "PBC~"
local function IsMarked(msg) return type(msg) == "string" and not IsSecret(msg) and msg:sub(1, #SYS_MARKER) == SYS_MARKER end

local netFrame = CreateFrame("Frame")
netFrame:RegisterEvent("CHAT_MSG_ADDON")
netFrame:RegisterEvent("CHAT_MSG_SYSTEM")
netFrame:RegisterEvent("PLAYER_LOGIN")
netFrame:SetScript("OnEvent", function(_, event, a1, a2)
    if event == "CHAT_MSG_ADDON" then
        if a1 == Net.PREFIX then Net.OnMessage(a2) end
    elseif event == "CHAT_MSG_SYSTEM" then
        if IsMarked(a1) then Net.OnMessage(a1:sub(#SYS_MARKER + 1)) end
    elseif event == "PLAYER_LOGIN" and C_Timer and C_Timer.After then
        -- find the way answers reach this client, quietly, a moment after login
        C_Timer.After(7, function() Net.Negotiate() end)
    end
end)
if ChatFrame_AddMessageEventFilter then
    ChatFrame_AddMessageEventFilter("CHAT_MSG_SYSTEM", function(_, _, msg) return IsMarked(msg) end)
end
if C_Timer and C_Timer.NewTicker then C_Timer.NewTicker(2, Net.Sweep) end

-- Asks for answers as add-on messages first, then as system lines; the server keeps the first that comes back for this account.
Net.mode = nil
function Net.Negotiate()
    Net.Request("PING", { "0", "addon" }, function(fields)
        if fields then Net.mode = "addon" return end
        Net.Request("PING", { "0", "sys" }, function(fields2)
            Net.mode = fields2 and "sys" or "none"
        end)
    end)
end
