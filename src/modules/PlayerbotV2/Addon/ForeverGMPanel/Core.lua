-- ForeverGM Panel — core: settings, languages, sending commands, server replies, lookups.
-- Credits: Tempritscher
--
-- Every button sends a normal GM chat command (".gm on", ".npc add 1234" ...) on the SAY channel, exactly as if you typed it.
-- The server decides what your account may use; the panel never grants anything and sends nothing at login.
-- After a login/reload the persisted visibility and GM-badge states are queried on the first real click
-- (SAY is protected outside user input), so the state pill, the minimap button and the GM-page toggles catch up.
-- All commands were checked against the ForeverCore command tables (src/server/scripts/Commands,
-- src/modules/PlayerbotV2/Commands).

local ADDON, ns = ...

ns.VERSION     = "1.3.0"
ns.CREDITS     = "Tempritscher"
ns.DISCORD_URL = "https://discord.gg/QJBM6tR3E4"
ns.DONATE_URL  = "https://www.paypal.com/paypalme/tempritscher"

local DEFAULTS = {
    scale = 0.9, locked = false, onTop = false, echo = false, shown = false,
    confirmDanger = true, confirmSpawn = true, minimap = true, mmAngle = 200,
    page = "gm", pos = nil, lang = nil, speed = 1, delay = 2, itemQuality = 0,
}
local LIST_KEYS = { "history", "savedCmds", "favItems", "favCreatures", "favObjects", "recentItems", "bookmarks" }

---------------------------------------------------------------------------------------------------- languages
-- code = WoW client locale, tr = translation table (Locales\*.lua). enUS / enGB are the English originals.
ns.LANGS = {
    { code = "enUS", name = "English (US)",   flag = "us" },
    { code = "enGB", name = "English (UK)",   flag = "gb" },
    { code = "deDE", name = "Deutsch",        flag = "de", tr = "deDE" },
    { code = "esES", name = "Español (ES)",   flag = "es", tr = "esES" },
    { code = "esMX", name = "Español (MX)",   flag = "mx", tr = "esMX" },
    { code = "frFR", name = "Français",       flag = "fr", tr = "frFR" },
    { code = "itIT", name = "Italiano",       flag = "it", tr = "itIT" },
    { code = "koKR", name = "한국어",          flag = "kr", tr = "koKR" },
    { code = "ptBR", name = "Português (BR)", flag = "br", tr = "ptBR" },
    { code = "ruRU", name = "Русский",        flag = "ru", tr = "ruRU" },
    { code = "zhCN", name = "简体中文",        flag = "cn", tr = "zhCN" },
    { code = "zhTW", name = "繁體中文",        flag = "tw", tr = "zhTW" },
}
ns.LANG_BY_CODE = {}
for _, l in ipairs(ns.LANGS) do ns.LANG_BY_CODE[l.code] = l end
ns.LANG_ALIASES = {
    en = "enUS", us = "enUS", gb = "enGB", uk = "enGB", de = "deDE", es = "esES", mx = "esMX", fr = "frFR",
    it = "itIT", ko = "koKR", kr = "koKR", pt = "ptBR", br = "ptBR", ru = "ruRU", cn = "zhCN", zh = "zhCN", tw = "zhTW",
}
ns.lang = "enUS"

function ns.T(s)
    local l = ns.LANG_BY_CODE[ns.lang]
    local loc = FGM_LOCALES
    local tbl = l and l.tr and loc and (loc[l.tr] or (l.tr == "esMX" and loc.esES))
    return (tbl and tbl[s]) or s
end
local T = ns.T

---------------------------------------------------------------------------------------------------- tiny event bus
local listeners = {}
function ns.On(ev, fn)
    listeners[ev] = listeners[ev] or {}
    table.insert(listeners[ev], fn)
end
function ns.Fire(ev, ...)
    for _, fn in ipairs(listeners[ev] or {}) do
        local ok, err = pcall(fn, ...)
        if not ok then geterrorhandler()(err) end
    end
end

---------------------------------------------------------------------------------------------------- helpers
function ns.Trim(s) return (tostring(s or ""):gsub("^%s+", ""):gsub("%s+$", "")) end

function ns.Print(msg)
    if DEFAULT_CHAT_FRAME then DEFAULT_CHAT_FRAME:AddMessage("|cffe8b84bForeverGM:|r " .. tostring(msg)) end
end
function ns.PrintT(key, ...)
    if select("#", ...) > 0 then ns.Print(T(key):format(...)) else ns.Print(T(key)) end
end

function ns.Normalize(cmd)
    cmd = ns.Trim(cmd):gsub("[\r\n]+", " "):gsub("%s+", " ")
    if cmd ~= "" and cmd:sub(1, 1) ~= "." then cmd = "." .. cmd end
    return cmd
end

-- commands that change or remove things for good: they go through the confirmation window
local DANGER_PREFIXES = {
    ".server shutdown", ".server restart", ".server exit", ".server idleshutdown", ".server idlerestart",
    ".ban", ".unban", ".kick", ".die", ".npc delete", ".npc move", ".gobject delete", ".gobject move", ".gobject turn",
    ".reset", ".character erase", ".character deleted", ".character rename", ".character changerace",
    ".character changefaction", ".character customize", ".playerbot wipefleet", ".playerbot logoutall",
    ".playerbot levelall", ".playerbot delete", ".reload", ".tele add", ".tele del", ".account", ".pdump",
    ".event start", ".event stop", ".mute",
}
local SAFE = { [".server restart cancel"] = true, [".server shutdown cancel"] = true, [".account"] = true }

function ns.IsDangerous(cmd)
    local c = ns.Normalize(cmd):lower()
    if SAFE[c] then return false end
    for _, p in ipairs(DANGER_PREFIXES) do
        if c == p or c:sub(1, #p + 1) == p .. " " then return true end
    end
    return false
end

-- player name argument: no spaces, first letter upper case
function ns.CleanName(n)
    n = ns.Trim(n):gsub("%s+", "")
    if n == "" then return "" end
    return n
end

---------------------------------------------------------------------------------------------------- lists in the saved variables
function ns.PushList(key, value, max, same)
    local list = ns.DB[key]
    for i = #list, 1, -1 do
        if (same and same(list[i], value)) or list[i] == value then table.remove(list, i) end
    end
    table.insert(list, 1, value)
    while #list > (max or 30) do table.remove(list) end
    ns.Fire("LISTS", key)
end

-- favourites: { id = "123", name = "..." } entries, toggled by id
function ns.IsFav(key, id)
    for _, f in ipairs(ns.DB[key]) do if f.id == tostring(id) then return true end end
    return false
end
function ns.ToggleFav(key, id, name)
    local list = ns.DB[key]
    id = tostring(id)
    for i, f in ipairs(list) do
        if f.id == id then table.remove(list, i); ns.Fire("LISTS", key); return false end
    end
    table.insert(list, 1, { id = id, name = name })
    ns.Fire("LISTS", key)
    return true
end

---------------------------------------------------------------------------------------------------- sending
ns.lastCmd = nil

local function OpenChat(text)
    if ChatFrame_OpenChat then ChatFrame_OpenChat(text); return true end
    if ChatFrameUtil and ChatFrameUtil.OpenChat then ChatFrameUtil.OpenChat(text); return true end
    return false
end

local goHideUntil = 0   -- the panel's own background .gobject info: its reply lines are kept out of the chat until then

-- sends at once (no questions). Returns true when sent or placed into the chat box.
function ns.Send(cmd)
    if type(cmd) ~= "string" then return false end
    cmd = ns.Normalize(cmd)
    if cmd == "" or cmd == "." then return false end
    if #cmd > 255 then ns.PrintT("The command is longer than 255 characters."); return false end
    goHideUntil = 0    -- a command of the user's: show its answer in full
    ns.PushList("history", cmd, 40)
    ns.lastCmd = cmd
    if InCombatLockdown and InCombatLockdown() then
        -- the client blocks chat sent by add-ons in combat: put it into the chat box instead
        if OpenChat(cmd) then ns.PrintT("In combat: press Enter to send %s", cmd)
        else ns.PrintT("In combat, please type it yourself: %s", cmd) end
        ns.Fire("SENT", cmd)
        return true
    end
    local send = (C_ChatInfo and C_ChatInfo.SendChatMessage) or SendChatMessage
    local ok = send and pcall(send, cmd, "SAY")
    if not ok and not OpenChat(cmd) then ns.PrintT("Could not send it, please type it yourself: %s", cmd) end
    if ns.DB.echo then ns.PrintT("Sent: %s", cmd) end
    ns.Fire("SENT", cmd)
    if ok then ns.FlushStateQuery() end
    return true
end

-- sends many commands inside one click (SAY chat is only allowed from user input, so no timers).
-- The batch is kept out of the history (it would push out everything else); the footer shows `summary`.
-- Not in combat: there every command would land in the chat box. Returns the number of commands sent.
function ns.SendMany(cmds, summary)
    if type(cmds) ~= "table" or #cmds == 0 then return 0 end
    if InCombatLockdown and InCombatLockdown() then ns.PrintT("Not possible in combat."); return 0 end
    local send = (C_ChatInfo and C_ChatInfo.SendChatMessage) or SendChatMessage
    if not send then return 0 end
    goHideUntil = 0
    local sent = 0
    for _, cmd in ipairs(cmds) do
        cmd = ns.Normalize(cmd)
        if cmd ~= "" and cmd ~= "." and #cmd <= 255 then
            if not pcall(send, cmd, "SAY") then break end
            sent = sent + 1
        end
    end
    if sent > 0 then
        ns.lastCmd = summary or cmds[sent]
        if ns.DB.echo then ns.PrintT("Sent %d commands.", sent) end
        ns.Fire("SENT", ns.lastCmd)
        ns.FlushStateQuery()
    end
    if sent < #cmds then ns.PrintT("Only %d of %d commands could be sent.", sent, #cmds) end
    return sent
end

-- the normal way to run a command.
-- opts: danger (ask first), spawn (ask first: something is created in the world), title / text / icon /
--       creature (entry shown as a 3D model in the window), after (function run once it was sent)
-- returns true (sent), "pending" (waiting for the confirmation window) or false
function ns.Run(cmd, opts)
    opts = opts or {}
    if type(cmd) ~= "string" then return false end
    cmd = ns.Normalize(cmd)
    if cmd == "" or cmd == "." then return false end
    local ask = (opts.spawn and ns.DB.confirmSpawn) or ((opts.danger or ns.IsDangerous(cmd)) and ns.DB.confirmDanger)
    if ask and ns.Confirm then
        ns.Confirm({
            title = opts.title or T(opts.spawn and "Spawn?" or "Are you sure?"),
            text = opts.text and T(opts.text), cmd = cmd, icon = opts.icon, creature = opts.creature,
            danger = not opts.spawn,
            accept = function()
                if ns.Send(cmd) and opts.after then opts.after() end
            end,
        })
        return "pending"
    end
    local ok = ns.Send(cmd)
    if ok and opts.after then opts.after() end
    return ok
end

-- state queries that need a real click: SAY chat is protected outside user input, so they wait for
-- the first moment the user actually does something (opens the panel or sends a command)
function ns.FlushStateQuery()
    if not ns.pendingStateQuery then return end
    if InCombatLockdown and InCombatLockdown() then return end   -- try again on the next click after combat
    ns.pendingStateQuery = nil
    ns.Send(".gm chat")       -- no argument: ForeverCore reports the saved state
    ns.Send(".gm visible")    -- no argument: ForeverCore reports the saved state
end

---------------------------------------------------------------------------------------------------- on/off states the server reports
ns.toggles = {}

local REPLIES = {
    ["gm mode is on"] = { "gm", "on" },                    ["gm mode is off"] = { "gm", "off" },
    ["gm mode: on"] = { "gm", "on" },                      ["gm mode: off"] = { "gm", "off" },
    ["gm is on"] = { "gm", "on" },                         ["gm is off"] = { "gm", "off" },
    ["you are now visible."] = { "visible", "on" },        ["you are now invisible."] = { "visible", "off" },
    ["you are: visible"] = { "visible", "on" },            ["you are: invisible"] = { "visible", "off" },
    ["gm chat badge is on"] = { "gmchat", "on" },          ["gm chat badge is off"] = { "gmchat", "off" },
    ["godmode is on. you won't take damage."] = { "god", "on" },
    ["godmode is off. you can take damage."] = { "god", "off" },
    ["godmode: on."] = { "god", "on" },                    ["godmode: off."] = { "god", "off" },
    ["casttime cheat is on. your spells won't have a casttime."] = { "casttime", "on" },
    ["casttime cheat is off. your spells will have a casttime."] = { "casttime", "off" },
    ["casttime: on."] = { "casttime", "on" },              ["casttime: off."] = { "casttime", "off" },
    ["cooldown cheat is on. you are not on the global cooldown."] = { "cooldown", "on" },
    ["cooldown cheat is off. you are on the global cooldown."] = { "cooldown", "off" },
    ["cooldown: on."] = { "cooldown", "on" },              ["cooldown: off."] = { "cooldown", "off" },
    ["power cheat is on. you don't need mana/rage/energy to use spells."] = { "power", "on" },
    ["power cheat is off. you need mana/rage/energy to use spells."] = { "power", "off" },
    ["power: on."] = { "power", "on" },                    ["power: off."] = { "power", "off" },
    ["waterwalking is on. you can walk on water."] = { "waterwalk", "on" },
    ["waterwalking is off. you can't walk on water."] = { "waterwalk", "off" },
    ["waterwalk: on."] = { "waterwalk", "on" },            ["waterwalk: off."] = { "waterwalk", "off" },
    ["taxinodes: on."] = { "taxi", "on" },                 ["taxinodes: off."] = { "taxi", "off" },
    ["accepting whisper: on"] = { "whispers", "on" },      ["accepting whisper: off"] = { "whispers", "off" },
}

function ns.StripCodes(s)
    s = tostring(s or ""):gsub("|c%x%x%x%x%x%x%x%x", ""):gsub("|r", "")
    s = s:gsub("|H[^|]+|h%[([^%]]*)%]|h", "%1"):gsub("|h", "")
    return ns.Trim(s)
end
local StripCodes = ns.StripCodes

function ns.SetToggle(id, state)
    if ns.toggles[id] == state then return end
    ns.toggles[id] = state
    ns.Fire("TOGGLE", id, state)
end

local function ParseToggle(clean)
    local hit = REPLIES[clean:lower()]
    if hit then ns.SetToggle(hit[1], hit[2]); return end
    local who, st = clean:match("^(.-)'s Fly Mode (%a+)$")
    if who and (st:lower() == "on" or st:lower() == "off") then
        local me = UnitName and UnitName("player")
        if not me or who:lower() == me:lower() then ns.SetToggle("fly", st:lower()) end
        return
    end
    if clean:find("has access to all taxi nodes now", 1, true) then ns.SetToggle("taxi", "on")
    elseif clean:find("has no more access to all taxi nodes", 1, true) then ns.SetToggle("taxi", "off") end
end

---------------------------------------------------------------------------------------------------- lookups (.lookup item / creature / object / tele / event ...)
ns.LOOKUP_CMD = {
    item = ".lookup item", creature = ".lookup creature", object = ".lookup object", tele = ".lookup tele",
    event = ".lookup event", spell = ".lookup spell", quest = ".lookup quest",
    activeevent = ".event activelist",    -- no search text: lists the running events (gameevent links)
}
local LOOKUP_NO_QUERY = { activeevent = true }
local LINK_ALIAS = { activeevent = "event" } -- a session of this kind collects links of that kind
local LINK_KIND = {
    item = "item", creature_entry = "creature", gameobject_entry = "object", tele = "tele",
    gameevent = "event", spell = "spell", quest = "quest",
}
ns.lookups = {}            -- kind -> { state = "idle"|"searching"|"done"|"empty", query, results = { {id, name} } }
local session              -- the running lookup (the server answers one command after the other)
local MAX_RESULTS = 200

local function LookupState(kind)
    ns.lookups[kind] = ns.lookups[kind] or { state = "idle", results = {}, keys = {} }
    return ns.lookups[kind]
end
ns.LookupState = LookupState

-- starts a server search; the results arrive as system messages and are collected for a few seconds
function ns.Lookup(kind, query)
    query = ns.Trim(query or "")
    if query == "" and not LOOKUP_NO_QUERY[kind] then ns.PrintT("Type something to search for first."); return false end
    local st = LookupState(kind)
    wipe(st.results); wipe(st.keys)
    st.query = query
    local cmd = ns.LOOKUP_CMD[kind] .. (query ~= "" and (" " .. query) or "")
    if ns.Send(cmd) then
        st.state = "searching"
        session = { kind = kind, untilT = GetTime() + 6 }
    end
    ns.Fire("LOOKUP", kind)
    return true
end

-- adds a result by hand (a number typed into the search box needs no server search)
function ns.AddResult(kind, id, name, active)
    local st = LookupState(kind)
    id = tostring(id)
    if st.keys[id] or #st.results >= MAX_RESULTS then return false end
    st.keys[id] = true
    st.results[#st.results + 1] = { id = id, name = StripCodes(name), active = active }
    return true
end

local function CaptureLookup(msg)
    if not session then return end
    if GetTime() > session.untilT then return end
    local st = LookupState(session.kind)
    local added, sawLink = false, false
    -- event lines end in the server's "active" word when the event runs (active, aktiv, actif, activo, attivo, ativo)
    local isActive = nil
    if msg:find("|Hgameevent:", 1, true) then
        local tail = StripCodes((msg:gsub("|H.-|h.-|h", ""))):lower()
        isActive = (tail:find("activ", 1, true) or tail:find("aktiv", 1, true) or tail:find("ativ", 1, true)) and true or false
    end
    for ltype, id, name in msg:gmatch("|H([%w_]+):(%d+)[^|]*|h%[(.-)%]|h") do
        local kind = LINK_KIND[ltype]
        if kind then
            sawLink = true
            if (kind == session.kind or LINK_ALIAS[session.kind] == kind)
                and ns.AddResult(session.kind, id, name, isActive) then added = true end
        end
    end
    if not sawLink then
        local clean = StripCodes(msg)
        local id, name = clean:match("^%s*(%d+)%s*[%-:]%s*(.+)$")
        if id and name and not name:lower():find("found", 1, true) then
            if ns.AddResult(session.kind, id, name) then added = true end
        end
    end
    if added then
        st.state = "searching"
        session.untilT = GetTime() + 2       -- more lines may follow
        ns.Fire("LOOKUP", session.kind)
    end
end

---------------------------------------------------------------------------------------------------- spawns near you (.npc near / .gobject near) and the selected world object
ns.near = { creature = {}, object = {} }
local nearCapture                          -- { kind, untilT }
ns.selObject = nil                         -- { guid, entry, name } — the object the builder works on

function ns.Near(kind)
    wipe(ns.near[kind])
    nearCapture = { kind = kind, untilT = GetTime() + 5 }
    ns.Send(kind == "object" and ".gobject near" or ".npc near")
    ns.Fire("NEAR", kind)
end

local function CaptureNear(msg)
    if not nearCapture or GetTime() > nearCapture.untilT then nearCapture = nil; return false end
    local kind = nearCapture.kind
    local ltype = (kind == "object") and "gameobject" or "creature"
    local guid, inner = msg:match("|H" .. ltype .. ":(%d+)|h%[(.-)%]|h")
    if not guid then return false end
    local clean = StripCodes(msg)
    local entry = clean:match("[Ee]ntry:? ?(%d+)")
    local name = inner:match("^(.-)%s+X:") or inner
    local x, y, z = inner:match("X:%s*([%-%d%.]+)%s+Y:%s*([%-%d%.]+)%s+Z:%s*([%-%d%.]+)")
    local list = ns.near[kind]
    if #list < 100 then
        list[#list + 1] = { guid = guid, entry = entry, name = StripCodes(name), x = tonumber(x), y = tonumber(y), z = tonumber(z) }
    end
    nearCapture.untilT = GetTime() + 2
    ns.Fire("NEAR", kind)
    return true
end

function ns.SelectObject(guid, entry, name)
    ns.selObject = { guid = tostring(guid), entry = entry and tostring(entry), name = name }
    ns.Fire("OBJSEL")
end

---------------------------------------------------------------------------------------------------- object models (3D view)
-- The client has no call from an object entry to its model, so the panel asks the server: ".gobject info <entry>" reports
-- the display ID, and Data_ObjectModels.lua turns that into the model file. Answers are cached for the session, and the
-- reply lines of these background queries are kept out of the chat. Needs a click to send (SAY is protected).
ns.goDisplay = {}       -- entry -> display ID, or false when the server knows no such object
local goQuery           -- { entry, untilT, fn }

local function FinishGoQuery(display)
    local q = goQuery
    if not q then return end
    goQuery = nil
    if display ~= nil then ns.goDisplay[q.entry] = display end
    goHideUntil = GetTime() + 0.6   -- the last reply lines (name, size, AI, model box) are still on their way
    if q.fn then q.fn(display or nil, display and ns.GO_MODELS and ns.GO_MODELS[display] or nil) end
end

-- calls fn(displayId, model) with model = { fileID, radius } from Data_ObjectModels.lua; both nil when unknown
function ns.ObjectModel(entry, fn)
    entry = tonumber(entry)
    if not entry then return end
    local d = ns.goDisplay[entry]
    if d ~= nil then fn(d or nil, d and ns.GO_MODELS and ns.GO_MODELS[d] or nil); return end
    if goQuery and goQuery.entry == entry and GetTime() < goQuery.untilT then goQuery.fn = fn; return end
    if InCombatLockdown and InCombatLockdown() then fn(nil, nil); return end   -- no chat box spam in combat
    local send = (C_ChatInfo and C_ChatInfo.SendChatMessage) or SendChatMessage
    if not send then fn(nil, nil); return end
    local q = { entry = entry, untilT = GetTime() + 3, fn = fn }
    goQuery = q
    goHideUntil = q.untilT
    if not pcall(send, ".gobject info " .. entry, "SAY") then goQuery = nil; goHideUntil = 0; fn(nil, nil); return end
    if C_Timer and C_Timer.After then
        C_Timer.After(3.2, function() if goQuery == q then goQuery = nil; if q.fn then q.fn(nil, nil) end end end)
    end
end

local function CaptureGoInfo(msg)
    local q = goQuery
    if not q then return false end
    if GetTime() > q.untilT then goQuery = nil; return false end
    local line = StripCodes(msg):lower()
    local d = line:match("^%s*display%s*id:?%s*(%d+)")
    if d then FinishGoQuery(tonumber(d)); return true end
    if line:find("not found", 1, true) or line:find("not exist", 1, true) then
        if line:find(tostring(q.entry), 1, true) then FinishGoQuery(false); return true end
    end
    return false
end

-- reply lines of .gobject info (Entry, Type, LootId, DisplayID, Name, Size, AIName, model box); only hidden while a
-- background query runs. Called once per chat window, so it only looks and never changes anything.
local GO_INFO_LINES = { "entry:", "type:", "lootid", "loot id", "displayid", "display id", "name:", "size:", "ainame",
                        "ai name", "ai type", "aitype", "model", "scriptname", "script name", "gameobject (entry" }
local function HideGoInfo(_, _, msg)
    if GetTime() > goHideUntil or type(msg) ~= "string" or (issecretvalue and issecretvalue(msg)) then return false end
    local line = StripCodes(msg):lower():gsub("^%s+", "")
    for _, p in ipairs(GO_INFO_LINES) do
        if line:sub(1, #p) == p then return true end
    end
    return false
end
if ChatFrame_AddMessageEventFilter then ChatFrame_AddMessageEventFilter("CHAT_MSG_SYSTEM", HideGoInfo) end

---------------------------------------------------------------------------------------------------- where we stand (.gps): the client API has no real world coordinates here
local gpsCapture   -- { untilT, x, y, z, map, o, fn } — fields arrive across the reply lines

-- asks the server for our position and calls fn({ x, y, z, map, o }) when the answer is complete
function ns.Gps(fn)
    gpsCapture = { untilT = GetTime() + 5, fn = fn }
    local sent = ns.Send(".gps")
    if sent and C_Timer and C_Timer.After then
        C_Timer.After(5.2, function()
            if gpsCapture and gpsCapture.fn == fn then
                gpsCapture = nil
                ns.PrintT("The server did not answer .gps - nothing was saved.")
            end
        end)
    end
    return sent
end

local function CaptureGps(msg)
    local cap = gpsCapture
    if not cap then return false end
    if GetTime() > cap.untilT then gpsCapture = nil; return false end
    local line = " " .. StripCodes(msg)   -- leading space: field names must sit on a word edge ("X:", not "ZoneX:")
    local took = false
    local x, y, z = line:match("%sX:%s*([%-%d%.]+)%s+Y:%s*([%-%d%.]+)%s+Z:%s*([%-%d%.]+)")
    if x then
        cap.x, cap.y, cap.z = tonumber(x), tonumber(y), tonumber(z); took = true
    else
        x = line:match("%sX:%s*([%-%d%.]+)"); if x then cap.x = tonumber(x); took = true end
        y = line:match("%sY:%s*([%-%d%.]+)"); if y then cap.y = tonumber(y); took = true end
        z = line:match("%sZ:%s*([%-%d%.]+)"); if z then cap.z = tonumber(z); took = true end
    end
    local map = line:match("%sMapID:?%s*(%d+)") or line:match("%sMap:?%s*(%d+)")
    local o = line:match("%sOrientation:%s*([%-%d%.]+)") or line:match("%sO:%s*([%-%d%.]+)")
    if map then cap.map = tonumber(map); took = true end
    if o then cap.o = tonumber(o); took = true end
    if not (cap.x and cap.y and cap.z) then return took end
    if not cap.map then
        local _, _, _, m = UnitPosition("player")
        cap.map = m or 0
    end
    if not cap.o then cap.o = (GetPlayerFacing and GetPlayerFacing()) or 0 end
    local fn = cap.fn
    gpsCapture = nil
    if fn then fn({ x = cap.x, y = cap.y, z = cap.z, map = cap.map, o = cap.o }) end
    return true
end

local function CaptureObject(msg)
    -- ".gobject add": "Add Game Object '123' (Name) (GUID: 4567) added at ..."
    local entry, name, guid = StripCodes(msg):match("Game Object '(%d+)' %((.-)%) %(GUID: (%d+)%)")
    if guid then ns.SelectObject(guid, entry, name); return end
    -- ".gobject target": "Selected object: [Name] GUID: 4567 ID: 123"
    local g, n = msg:match("|Hgameobject:(%d+)|h%[(.-)%]|h")
    if g and msg:find("GUID", 1, true) then
        local id = StripCodes(msg):match("ID: (%d+)")
        ns.SelectObject(g, id, StripCodes(n))
    end
end

---------------------------------------------------------------------------------------------------- items (client cache)
function ns.ItemInfo(id)
    id = tonumber(id)
    if not id then return nil end
    local get = (C_Item and C_Item.GetItemInfo) or GetItemInfo
    if not get then return nil end
    local a1, a2, a3, a4, a5, a6, a7, _, a9, a10, _, a12, a13 = get(id)
    local name, link, quality, ilvl, reqLevel, typeName, subType, equipLoc, icon, classID, subClassID
    if type(a1) == "table" then
        local info = a1
        name = info.itemName or info.name
        link = info.itemLink or info.hyperlink or info.link
        quality = info.itemQuality or info.quality
        ilvl = info.itemLevel or info.level
        reqLevel = info.itemMinLevel or info.minLevel or info.reqLevel
        typeName = info.itemType or info.typeName
        subType = info.itemSubType or info.subType
        equipLoc = info.itemEquipLoc or info.equipLoc
        icon = info.itemTexture or info.iconFileID or info.icon
        classID = info.classID
        subClassID = info.subClassID or info.subclassID
    else
        name, link, quality, ilvl, reqLevel, typeName, subType = a1, a2, a3, a4, a5, a6, a7
        equipLoc, icon, classID, subClassID = a9, a10, a12, a13
    end
    local inst = (C_Item and C_Item.GetItemInfoInstant) or GetItemInfoInstant
    if inst then
        local ok, instantID, instantType, instantSubType, eq, ic, itemClass, itemSubClass = pcall(inst, id)
        if ok then
            icon, equipLoc = icon or ic, equipLoc or eq
            classID, subClassID = classID or itemClass, subClassID or itemSubClass
        end
    end
    if icon == 0 then icon = nil end
    if not icon and C_Item and C_Item.GetItemIconByID then
        local ok, itemIcon = pcall(C_Item.GetItemIconByID, id)
        if ok and itemIcon ~= 0 then icon = itemIcon end
    end
    return { name = name, link = link, quality = quality, ilvl = ilvl, reqLevel = reqLevel, typeName = typeName,
             subType = subType, equipLoc = equipLoc, icon = icon, classID = classID, subClassID = subClassID }
end

function ns.RequestItem(id)
    id = tonumber(id)
    if not id then return end
    if C_Item and C_Item.RequestLoadItemDataByID then pcall(C_Item.RequestLoadItemDataByID, id) end
end

---------------------------------------------------------------------------------------------------- target helpers
function ns.TargetName()
    if UnitExists("target") and UnitIsPlayer("target") then return (UnitName("target")) end
    return nil
end
function ns.TargetIsNPC() return UnitExists("target") and not UnitIsPlayer("target") end

---------------------------------------------------------------------------------------------------- loading
local ev = CreateFrame("Frame")
ev:RegisterEvent("ADDON_LOADED")
ev:SetScript("OnEvent", function(self, event, a1, a2, _, _, _, a6)
    if event == "ADDON_LOADED" then
        if a1 ~= ADDON then return end
        self:UnregisterEvent("ADDON_LOADED")
        if type(ForeverGMPanelDB) ~= "table" then ForeverGMPanelDB = {} end
        local DB = ForeverGMPanelDB
        if DB.dbVersion ~= 2 then        -- settings of the early test builds: keep position, size and language only
            local keep = { pos = DB.pos, scale = DB.scale, lang = DB.lang, history = DB.history, minimap = DB.minimap, mmAngle = DB.mmAngle }
            wipe(DB)
            for k, v in pairs(keep) do DB[k] = v end
            DB.dbVersion = 2
        end
        for k, v in pairs(DEFAULTS) do if DB[k] == nil then DB[k] = v end end
        for _, k in ipairs(LIST_KEYS) do if type(DB[k]) ~= "table" then DB[k] = {} end end
        if type(DB.scale) ~= "number" or DB.scale < 0.6 or DB.scale > 1.5 then DB.scale = 0.9 end
        if not ns.LANG_BY_CODE[DB.lang] then
            local loc = GetLocale and GetLocale() or ""
            DB.lang = ns.LANG_BY_CODE[loc] and loc or "enUS"
        end
        ns.DB = DB
        ns.lang = DB.lang
        for _, e in ipairs({ "CHAT_MSG_SYSTEM", "CHAT_MSG_SAY", "CHAT_MSG_YELL", "CHAT_MSG_PARTY",
                             "CHAT_MSG_PARTY_LEADER", "CHAT_MSG_RAID", "CHAT_MSG_RAID_LEADER",
                             "CHAT_MSG_GUILD", "CHAT_MSG_OFFICER", "CHAT_MSG_WHISPER", "CHAT_MSG_CHANNEL",
                             "PLAYER_TARGET_CHANGED", "GET_ITEM_INFO_RECEIVED",
                             "ITEM_DATA_LOAD_RESULT", "PLAYER_ENTERING_WORLD", "PLAYER_REGEN_ENABLED" }) do
            pcall(self.RegisterEvent, self, e)
        end
        ns.Fire("READY")
        ns.PrintT("v%s ready: /fgm opens the panel, /fgm settings the settings.", ns.VERSION)
    elseif event == "CHAT_MSG_SYSTEM" then
        -- in a boss fight the client hands chat text over as secret values: reading one is an error, so they are left alone
        if type(a1) ~= "string" or (issecretvalue and issecretvalue(a1)) then return end
        ParseToggle(StripCodes(a1))
        CaptureLookup(a1)
        if not (CaptureGoInfo(a1) or CaptureGps(a1) or CaptureNear(a1)) then CaptureObject(a1) end
    elseif event:sub(1, 9) == "CHAT_MSG_" then
        -- fallback: our own chat carries the GM badge flag; Forever passes it as a string ("GM")
        local me = UnitName and UnitName("player")
        if issecretvalue and (issecretvalue(me) or issecretvalue(a2) or issecretvalue(a6)) then return end
        if me and type(a2) == "string" and a2:gsub("%-.*", "") == me and type(a6) == "string" then
            if a6 == "GM" then
                ns.SetToggle("gmchat", "on")
            elseif a6 == "" and ns.toggles.gmchat == nil then
                ns.SetToggle("gmchat", "off")
            end
        end
    elseif event == "PLAYER_TARGET_CHANGED" then
        ns.Fire("TARGET")
    elseif event == "GET_ITEM_INFO_RECEIVED" or event == "ITEM_DATA_LOAD_RESULT" then
        ns.Fire("ITEMINFO", a1)
    elseif event == "PLAYER_ENTERING_WORLD" then
        ns.Fire("WORLD")
        if a1 or a2 then
            -- visibility and GM-badge states persist on this server; ask once a real click makes SAY allowed
            ns.pendingStateQuery = true
        end
    else
        ns.Fire("WORLD")
    end
end)

-- ends lookups that got no (more) answers
ev:SetScript("OnUpdate", function(self, elapsed)
    self.t = (self.t or 0) + elapsed
    if self.t < 0.25 then return end
    self.t = 0
    if session and GetTime() > session.untilT then
        local st = LookupState(session.kind)
        st.state = (#st.results > 0) and "done" or "empty"
        local kind = session.kind
        session = nil
        ns.Fire("LOOKUP", kind)
    end
    if nearCapture and GetTime() > nearCapture.untilT then
        local kind = nearCapture.kind
        nearCapture = nil
        ns.Fire("NEAR", kind)
    end
end)
