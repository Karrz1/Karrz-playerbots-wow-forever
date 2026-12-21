-- TortoiseBotsForever hybrid transport (native TBM:VERBS + .tb bridge fallback).
--
-- The server advertises the verbs it answers natively via the counted stream
-- `TBM:VERBS_BEGIN|<n>`, `TBM:VERBS|tok,...` chunks, `TBM:VERBS_END` right
-- before `TBM:CAPS` (Comms.lua accumulates and commits on END when the count
-- matches; this file reads the committed set). Each command routes
-- independently:
--   1. Native (.bot / TBM addon channel) when its verb/intent is in VERBS,
--      or when CAPS arrived without VERBS (old/other server fallback).
--   2. Bridge (.tb whisper) only for explicit GMs, and after the handshake
--      only when CAPS includes "tb-gm".
--   3. Unavailable (disabled with a reason) otherwise.
--
-- The handshake asks for `roster` over a TBM addon-message whisper to the
-- player, retries with backoff until VERBS+CAPS commit, and resyncs on world
-- changes, group changes, server version/protocol changes, and unanswered
-- periodic checks.

TortoiseBots = TortoiseBots or {}
local TB = TortoiseBots
TB.Forever = TB.Forever or {}
local F = TB.Forever
local C = TB.C or {}

local function trim(s)
    return (string.gsub(s or "", "^%s*(.-)%s*$", "%1"))
end

local function clock()
    return (GetTime and GetTime()) or 0
end

-- Extract the top verb and (for `action ...`) the intent tokens for VERBS lookup.
function F.CommandTokens(cmd)
    cmd = trim(cmd)
    if cmd == "" then return nil end
    local verb, rest = string.match(cmd, "^(%S+)%s*(.*)$")
    if not verb then return nil end
    verb = string.lower(verb)
    if verb ~= "action" then
        return verb
    end
    rest = string.lower(trim(rest))
    if rest == "" then return "action" end
    local sub = string.match(rest, "^(%S+)")
    local noNum = string.gsub(rest, "%s+%d+$", "")
    noNum = string.gsub(noNum, "%s+on$", "")
    noNum = string.gsub(noNum, "%s+off$", "")
    return verb, "action:" .. rest, (noNum ~= rest) and ("action:" .. noNum) or nil,
        sub and ("action:" .. sub) or nil
end

function F.IsVerbNative(cmd)
    if not F.HandshakeReady() then return false end
    if not (TB.ServerVerbsKnown and TB.ServerVerbsKnown()) then return false end
    if not TB.HasServerVerb then return false end
    local verb, exactAction, noNumAction, subAction = F.CommandTokens(cmd)
    if not verb then return false end
    if verb ~= "action" then
        -- The guild-orders token is the order verb's own advertisement: a
        -- server that advertises the feature answers `order ...` even when
        -- the VERBS list does not repeat the verb.
        if verb == "order" and TB.HasServerCapability and TB.HasServerCapability("guild-orders") then
            return true
        end
        return TB.HasServerVerb(verb)
    end
    if exactAction and TB.HasServerVerb(exactAction) then return true end
    if noNumAction and TB.HasServerVerb(noNumAction) then return true end
    if subAction and TB.HasServerVerb(subAction) then return true end
    return TB.HasServerVerb("action")
end

-- True when the command (or, with no argument, the whole server) is native.
-- Old/other servers that send TBM:CAPS without TBM:VERBS stay all-native.
function F.Native(cmd)
    local ready = F.HandshakeReady()
    local capsKnown = ready or (TB.ServerCapabilitiesKnown and TB.ServerCapabilitiesKnown() or false)
    local verbsKnown = TB.ServerVerbsKnown and TB.ServerVerbsKnown() or false
    if capsKnown and not verbsKnown then
        return true
    end
    if cmd and cmd ~= "" then
        return F.IsVerbNative(cmd)
    end
    return false
end

-- Bridge (.tb) is only for explicit GMs: before the handshake as a bootstrap,
-- after the handshake only when TBM:CAPS advertises "tb-gm".
function F.BridgeAllowed()
    return F.IsGM and F.IsGM() or false
end

function F.Available(cmd)
    if F.Native(cmd) then return true end
    if not F.BridgeAllowed() then return false end
    return F.Translate(cmd) ~= nil
end

function F.Route(cmd)
    if F.Native(cmd) then return "native" end
    if F.BridgeAllowed() and F.Translate(cmd) ~= nil then return "bridge" end
    if not F.HandshakeReady() then return "waiting" end
    return "grey"
end

-- ── handshake state machine ─────────────────────────────────────────────────
local H = TB.Handshake or {}
TB.Handshake = H
H.RETRY_DELAYS = (C and C.HANDSHAKE_RETRIES) or { 2, 5, 15, 60 }
H.TIMEOUT = (C and C.HANDSHAKE_TIMEOUT) or 15
H.GROUP_DEBOUNCE = (C and C.HANDSHAKE_GROUP_DEBOUNCE) or 0.5
H.CHECK_TIMEOUT = (C and C.HANDSHAKE_CHECK_TIMEOUT) or 3

local function retryDelay(index)
    local delays = H.RETRY_DELAYS or { 2, 5, 15, 60 }
    local d = delays[index]
    if not d then d = delays[#delays] or 60 end
    return d
end

local function setHandshakeStatus(text, kind)
    if TB.SetStatus then TB.SetStatus(text, kind) end
end

local function notifyHandshakeState()
    if TB.RefreshForeverGating then TB.RefreshForeverGating() end
    if TB.RefreshMiniBar then TB.RefreshMiniBar() end
end

function H.Reset()
    H.active = false
    H.committed = false
    H.state = "idle"
    H.attempts = 0
    H.retryIndex = 0
    H.nextRetryAt = nil
    H.startedAt = nil
    H.timeoutShown = false
    H.lastRequestAt = nil
    H.lastRequestChannel = nil
    H.lastRequestReason = nil
    H.lastReply = nil
    H.lastReplyAt = nil
    H.checkSentAt = nil
    H.groupPendingAt = nil
    H.cycleVerbsAttempted = false
    H.cycleVerbs = false
    H.cycleCaps = false
    H.cycleMismatch = false
    H.capsReceived = false
    H.lastCapsCount = 0
    H.lastVerbsCount = 0
    H.lastError = nil
    H.debugLog = {}
end

function H.IsReady()
    return H.committed and true or false
end

function H.IsActive()
    return H.active and not H.committed
end

function H.SendRequest(reason, now)
    now = now or clock()
    local player = UnitName and UnitName("player") or nil
    if player and TB.PlainString then player = TB.PlainString(player) end
    H.attempts = (H.attempts or 0) + 1
    H.lastRequestAt = now
    H.lastRequestReason = reason or "handshake"
    if TB.fake and TB.fake.enabled and TB.FakeServerSend then
        H.lastRequestChannel = "WHISPER (fake)"
        if TB.trace and TB.TracePrint then TB.TracePrint("> roster   [handshake fake]") end
        TB.FakeServerSend("roster")
        return true
    end
    H.lastRequestChannel = player and ("WHISPER:" .. player) or "WHISPER"
    local prefix = (C and C.ADDON_PREFIX) or "TBM"
    local ok = false
    if TB.SendAddonMessageCompat then
        ok = TB.SendAddonMessageCompat(prefix, "roster", "WHISPER", player)
    end
    if TB.trace and TB.TracePrint then
        TB.TracePrint("> roster   [handshake " .. tostring(H.lastRequestChannel) .. "]")
    end
    return ok
end

function H.Commit(reason)
    H.committed = true
    H.active = false
    H.state = "connected"
    H.timeoutShown = false
    H.nextRetryAt = nil
    H.retryIndex = 0
    H.checkSentAt = nil
    H.lastCommitReason = reason
    setHandshakeStatus("Connected to server.", "ok")
    notifyHandshakeState()
    if TB.RefreshVersionLine then TB.RefreshVersionLine() end
end

function H.Start(reason)
    local now = clock()
    H.active = true
    H.committed = false
    H.state = "connecting"
    H.startedAt = now
    H.timeoutShown = false
    H.attempts = 0
    H.retryIndex = 1
    H.nextRetryAt = nil
    H.cycleVerbsAttempted = false
    H.cycleVerbs = false
    H.cycleCaps = false
    H.cycleMismatch = false
    H.lastError = nil
    H.lastReason = reason or "start"
    setHandshakeStatus("Connecting to server…", "pending")
    notifyHandshakeState()
    H.SendRequest(H.lastReason, now)
    if not H.committed then
        H.nextRetryAt = now + retryDelay(H.retryIndex)
    end
    return true
end

function H.OnGroupRosterUpdate(now)
    now = now or clock()
    H.groupPendingAt = now + (H.GROUP_DEBOUNCE or 0.5)
end

function H.Update(now)
    now = now or clock()
    if H.groupPendingAt and now >= H.groupPendingAt then
        H.groupPendingAt = nil
        H.Start("group roster update")
    end
    if H.committed then
        if H.checkSentAt and (now - H.checkSentAt) >= (H.CHECK_TIMEOUT or 3) then
            H.checkSentAt = nil
            H.Start("periodic check unanswered")
        end
        return
    end
    if not H.active then return end
    if not H.timeoutShown and (now - (H.startedAt or now)) >= (H.TIMEOUT or 15) then
        H.timeoutShown = true
        H.state = "not_answering"
        setHandshakeStatus("Server not answering", "warn")
    end
    if H.nextRetryAt and now >= H.nextRetryAt then
        local index = H.retryIndex or 1
        H.SendRequest("retry", now)
        if not H.committed then
            H.retryIndex = index + 1
            H.nextRetryAt = now + retryDelay(H.retryIndex)
        else
            H.nextRetryAt = nil
        end
    end
end

function H.OnReply(msg)
    local now = clock()
    H.lastReply = msg
    H.lastReplyAt = now
    H.checkSentAt = nil
end

function H.OnCheckSent()
    if H.committed then H.checkSentAt = clock() end
end

function H.OnVersion(oldVersion, newVersion)
    if oldVersion ~= nil and newVersion ~= nil and oldVersion ~= newVersion then
        H.Start("server version changed")
        return true
    end
    return false
end

function H.OnProto(oldProto, oldMin, newProto, newMin)
    if oldProto ~= nil
        and (oldProto ~= newProto or oldMin ~= newMin) then
        H.Start("server protocol changed")
        return true
    end
    return false
end

function H.OnVerbsBegin(total)
    H.cycleVerbsAttempted = true
    H.cycleVerbs = false
    H.cycleMismatch = false
    H.pendingVerbsTotal = tonumber(total)
end

function H.OnVerbsCommitted(count)
    local now = clock()
    H.cycleVerbsAttempted = true
    H.cycleVerbs = true
    H.cycleMismatch = false
    H.lastVerbsCount = tonumber(count) or (TB.ServerVerbCount and TB.ServerVerbCount() or 0)
    H.lastError = nil
    if H.committed then
        if TB.RefreshVersionLine then TB.RefreshVersionLine() end
        return true
    end
    if H.cycleCaps then
        H.Commit("verbs")
        return true
    end
    if H.active and not H.nextRetryAt then
        H.nextRetryAt = now + retryDelay(1)
    end
    return false
end

function H.OnVerbsMismatch(received, total)
    local now = clock()
    local text = string.format("Handshake: VERBS count mismatch (received %s of %s); retrying",
        tostring(received), tostring(total))
    H.lastError = text
    H.debugLog = H.debugLog or {}
    table.insert(H.debugLog, text)
    if #H.debugLog > 20 then table.remove(H.debugLog, 1) end
    if TB.LogMessage then TB.LogMessage(text) end
    if TB.trace and TB.TracePrint then TB.TracePrint("! " .. text) end
    if H.committed or not H.active then
        H.Start("verbs count mismatch")
        H.lastError = text
    end
    H.committed = false
    H.active = true
    H.cycleMismatch = true
    H.cycleVerbsAttempted = true
    H.cycleVerbs = false
    H.state = H.timeoutShown and "not_answering" or "connecting"
    if not H.startedAt then H.startedAt = now end
    H.retryIndex = 1
    H.nextRetryAt = now + retryDelay(1)
    notifyHandshakeState()
    return false
end

function H.OnCaps(count)
    local now = clock()
    H.capsReceived = true
    H.lastCapsCount = tonumber(count) or (TB.ServerCapCount and TB.ServerCapCount() or 0)
    H.cycleCaps = true
    if H.committed then
        H.lastError = nil
        return true
    end
    if H.cycleMismatch then
        if H.active then
            H.retryIndex = 1
            H.nextRetryAt = now + retryDelay(1)
        end
        return false
    end
    local verbsKnown = TB.ServerVerbsKnown and TB.ServerVerbsKnown() or false
    local legacy = not H.cycleVerbsAttempted
    if H.cycleVerbs or verbsKnown or legacy then
        H.Commit("caps")
        return true
    end
    if H.active then
        H.retryIndex = 1
        H.nextRetryAt = now + retryDelay(1)
    end
    return false
end

function H.Snapshot()
    return {
        state = H.state or "idle",
        committed = H.committed and true or false,
        active = H.active and true or false,
        lastRequestAt = H.lastRequestAt,
        lastRequestChannel = H.lastRequestChannel,
        lastRequestReason = H.lastRequestReason,
        lastReply = H.lastReply,
        lastReplyAt = H.lastReplyAt,
        verbs = TB.ServerVerbCount and TB.ServerVerbCount() or 0,
        caps = TB.ServerCapCount and TB.ServerCapCount() or 0,
        lastError = H.lastError,
        attempts = H.attempts or 0,
        nextRetryAt = H.nextRetryAt,
        retryIndex = H.retryIndex or 0,
    }
end

function H.DebugLines()
    local s = H.Snapshot()
    local lines = {
        "Handshake state: " .. tostring(s.state) .. (s.committed and " (committed)" or ""),
        "Last request: "
            .. (s.lastRequestAt and string.format("%.2f", s.lastRequestAt) or "never")
            .. " channel " .. tostring(s.lastRequestChannel or "-"),
        "Last reply: " .. tostring(s.lastReply or "-")
            .. (s.lastReplyAt and (" at " .. string.format("%.2f", s.lastReplyAt)) or ""),
        string.format("Verbs: %d · Caps: %d", s.verbs, s.caps),
    }
    if s.lastError then lines[#lines + 1] = "Last error: " .. s.lastError end
    return lines
end

function H.PrintDebug()
    for _, line in ipairs(H.DebugLines()) do
        if TB.Print then TB.Print(line) end
    end
end

H.Reset()

TB.HandshakeStart = function(reason) return H.Start(reason or "start") end
TB.SyncHandshake = function() return H.Start("sync") end
TB.HandshakeOnGroupRosterUpdate = function() H.OnGroupRosterUpdate() end
TB.HandshakeOnReply = function(msg) H.OnReply(msg) end
TB.HandshakeOnVersion = function(oldVersion, newVersion) return H.OnVersion(oldVersion, newVersion) end
TB.HandshakeOnProto = function(oldProto, oldMin, newProto, newMin)
    return H.OnProto(oldProto, oldMin, newProto, newMin)
end
TB.HandshakeOnVerbsBegin = function(total) H.OnVerbsBegin(total) end
TB.HandshakeOnVerbsCommitted = function(count) return H.OnVerbsCommitted(count) end
TB.HandshakeOnVerbsMismatch = function(received, total) return H.OnVerbsMismatch(received, total) end
TB.HandshakeOnCaps = function(count) return H.OnCaps(count) end
TB.HandshakeOnCheckSent = function() H.OnCheckSent() end
TB.HandshakeUpdate = function(now) H.Update(now) end
TB.HandshakeTick = TB.HandshakeUpdate
TB.UpdateHandshake = TB.HandshakeUpdate
TB.HandshakeDebug = function() return H.Snapshot() end
TB.PrintHandshakeDebug = function() H.PrintDebug() end

local handshakeFrame = CreateFrame("Frame", "TortoiseBotsManagerHandshakeFrame", nil,
    BackdropTemplateMixin and "BackdropTemplate" or nil)
handshakeFrame:SetScript("OnUpdate", function()
    H.Update(clock())
end)
if handshakeFrame.Show then handshakeFrame:Show() end
H.frame = handshakeFrame
