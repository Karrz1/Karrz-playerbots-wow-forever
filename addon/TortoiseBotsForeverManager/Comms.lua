-- TortoiseBotsManager/Comms.lua
-- Protocol: send "<verb> [name] [extra]" and parse the server's replies.
-- Transport: the addon command channel (addon message, prefix TBM) while the
-- server advertises TBM:TRANSPORT|party (PARTY) or TBM:TRANSPORT|whisper
-- (WHISPER to self) on a roster response, otherwise plain ".bot" chat.
-- Replies arrive on the transport that carried the request: addon messages
-- for the addon channel, CHAT_MSG_SYSTEM for chat.
-- The roster response also carries a separate TBM:CC_ASSIGN_* snapshot for
-- live per-bot crowd-control mark preferences.
--
-- Source of truth for every pattern is commands/BotCommands.cpp (module repo).
-- Keep PAT lenient (substring, not full equality) so minor wording tweaks don't
-- silently break the addon. Anchored where possible.
--
-- Flow:
--   UI/Core calls TB.SendBotCommand("summon Aran")
--     → Addon command channel or throttled SendChatMessage
--     → TB.OnCommandSent  (optimistic state)
--   Server answers "Summoning Aran to a safe position near you…" on the same
--   transport
--     → TB.OnSystemMessage (reconcile, status, refresh)

local TB = TortoiseBots
local C = TB.C or {}
if not C.STATUS then C.STATUS = {
    OFFLINE="offline", OFFLINE_PENDING="offline-pending", UNKNOWN="unknown", FAILED="failed",
    QUEUED="queued", STARTING="starting", ONLINE="online", COMMANDING="commanding",
    SUMMONING="summoning", INVITING="inviting", KICKING="kicking", REMOVING="removing",
} end

-- Matches BotCommands.cpp at the TortoiseBots headless-command baseline.
-- If server changes wording, update here and add commit SHA to comment.
local PAT = {
    queued        = "queued for login",                            -- Bot X queued for login; it will follow
    alreadyOnline = "already online and cannot be claimed",
    sameAccount   = "You may only control characters on your account",
    summoning     = "Summoning (.+) to a safe position near you",    -- native safe-position summon
    summonStarted = "^TortoiseBots: summon (%S+): ok",                -- Forever player layer: "summon <bot>: ok started; ..."
    summonRefused = "^TortoiseBots: summon: refused",                 -- Forever player layer: "summon: refused <code>: <text>"
    summonFail    = "cannot be summoned",
    alreadySummon = "already being summoned",
    inviteSent    = "Invitation sent to bot",
    inviteReject  = "was rejected by the native group handler",
    uninviteSent  = "Uninvite sent for bot",
    noBotsOnline  = "No owned PlayerBots are online",
    willStay      = "will stay",
    nowFollowing  = "now following",
    pullback      = "Pullback requested: tank",
    pullbackNoTarget = "You have no target",
    pullbackTargetMissing = "Target not found",
    pullbackDead   = "Target is dead",
    pullbackCombat = "Target is already in combat",
    pullbackHostile = "Target is not hostile",
    pullbackNoTank = "No tank bot found",
    pullbackBusy   = "Pullback already active",
    pullbackWorld  = "You must be in world to use pullback",
    pullbackFailed = "could not start a pull",
    pullbackAssignFailed = "could not be assigned to you for pullback",
    removed       = "Removal requested for bot",
    -- list line: PSendSysMessage("%s: %s, random %u, AI %u", name, state, random, hasAI)
    listLine      = "^(.+): (.+), random (%d+), AI (%d+)",
    statsLine     = "Owned PlayerBots: (%d+) online",
    helpLine      = "Bot commands:",
    statusLine    = "^(.+): (.+), AI (%d+), movement (%S+), random (%d+), owner (.+)%.?$",
    forwarded     = "Forwarded command for",
    nowGuarding   = "will guard this position",
    nowFree       = "is free to move",
    nowAttacking  = "will attack your selected target",
    nowReady       = "will run a readiness check",
    formationSet   = "formation set to",
    addFailed     = "Failed to add bot",
    summonFailed  = "Failed to summon bot",
    summonNoWorld = "is not in world",
    summonTeleporting = "is already teleporting",
    summonTaxi    = "is on a taxi",
    summonAssignFailed = "could not be assigned to you for summon",
    summonRestricted = "restricted to GameMasters",
    followFailed  = "could not enter follow mode",
    stayFailed    = "could not enter stay mode",
    addNotFound   = "Character '[^']+' not found",
    botNotFound   = "Bot '[^']+' not found",
    removeFailed  = "not found or not removable",
    noAI          = "has no AI yet",
    unknownCommand = "Unknown bot command",
    unknownModuleCommand = "Unknown command",
    -- transport trailer on a roster response: "party", "whisper" or "none"
    transportLine = "^TBM:TRANSPORT|(%S+)",
}

local serverCommands = {}
local serverCapabilitiesKnown = false
local responseHistory = {}
-- Capability trailer ("TBM:CAPS|a,b|c") on a roster response. Newer servers
-- advertise "pull-seconds" when ".bot action pull [seconds]" is accepted;
-- older servers send no CAPS line at all, and every intent stays plain.
local serverCaps = {}
local serverCapsReceived = false
local serverVerbs = {}
local serverVerbsKnown = false
-- Counted VERBS stream (TBM:VERBS_BEGIN|<n>, TBM:VERBS| chunks, TBM:VERBS_END):
-- the token list outgrew one 255-byte addon message, so chunks accumulate and
-- only commit on END when the count matches; a mismatch keeps the previous set.
local pendingVerbs = nil

function TB.HasServerCapability(name)
    if not name then return false end
    return serverCaps[string.lower(TB.Trim(name))] and true or false
end

function TB.HasServerVerb(token)
    if not token then return false end
    return serverVerbs[string.lower(TB.Trim(token))] and true or false
end

function TB.ServerVerbsKnown()
    return serverVerbsKnown
end

function TB.ServerVerbCount()
    local n = 0
    for _ in pairs(serverVerbs) do n = n + 1 end
    return n
end

function TB.ServerCapCount()
    local n = 0
    for _ in pairs(serverCaps) do n = n + 1 end
    return n
end

function TB.ServerCapsReceived()
    return serverCapsReceived
end

function TB.ClearServerVerbs()
    for key in pairs(serverVerbs) do serverVerbs[key] = nil end
    serverVerbsKnown = false
    pendingVerbs = nil
    TB._serverVerbs = serverVerbs
end

local function commitVerbs(tokens)
    for key in pairs(serverVerbs) do serverVerbs[key] = nil end
    for _, item in ipairs(tokens) do
        serverVerbs[string.lower(TB.Trim(item))] = true
    end
    serverVerbsKnown = true
    TB._serverVerbs = serverVerbs
    if TB.HandshakeOnVerbsCommitted then TB.HandshakeOnVerbsCommitted(TB.ServerVerbCount()) end
    if TB.RefreshForeverGating then TB.RefreshForeverGating() end
    if TB.RefreshMiniBar then TB.RefreshMiniBar() end
    if TB.RefreshVersionLine then TB.RefreshVersionLine() end
end

local function collectVerbs(text, into)
    for item in string.gmatch(text or "", "[^,|]+") do
        item = TB.Trim(item)
        if item ~= "" then into[#into + 1] = item end
    end
end

-- ── command transport ───────────────────────────────────────────────────────
-- The module answers every roster request with "TBM:TRANSPORT|<channel>".
-- "party" means the core dispatches addon messages for the requester's current
-- group, so UI commands can travel as addon messages and never reach the chat
-- frame. "whisper" means the same addon messages go as self-whispers (solo or
-- in a battleground). Anything else - a missing verdict, an older module, or
-- one invalidated by a group change - keeps the ".bot" chat transport.
local addonTransport = nil
local addonTransportKnown = false

function TB.InvalidateAddonTransport()
    addonTransportKnown = false
end

function TB.SetAddonTransport(channel)
    channel = string.lower(TB.Trim(channel or ""))
    if channel ~= "party" and channel ~= "whisper" and channel ~= "none" then return false end
    addonTransport = channel
    addonTransportKnown = true
    return true
end

function TB.AddonCommandTarget()
    if not addonTransportKnown or addonTransport ~= "whisper" then return nil end
    local player = UnitName and UnitName("player") or nil
    if player and TB.PlainString then player = TB.PlainString(player) end
    return player
end

function TB.AddonCommandChannel()
    local c = TB.C or C
    if not addonTransportKnown then return nil end
    if not TB.CanSendAddon() then return nil end
    if addonTransport == "party" then
        return (c and c.ADDON_TRANSPORT) or "PARTY"
    end
    if addonTransport == "whisper" then return "WHISPER" end
    return nil
end

local function splitProtocol(text)
    local fields = {}
    local start = 1
    while true do
        local at = string.find(text, "|", start, true)
        if at then
            table.insert(fields, string.sub(text, start, at - 1))
            start = at + 1
        else
            table.insert(fields, string.sub(text, start))
            break
        end
    end
    return fields
end

local function actionLabel(intent)
    local def = TB.GetActionDefinition and TB.GetActionDefinition(intent)
    if def and def.label then return def.label end
    if intent == "hire" then return "Hire" end
    if intent == "strategy +grind" or intent == "strategy -grind" then return "Grind" end
    if intent == "totem drop" then
        if C.ACTION_LABELS and C.ACTION_LABELS["totem party drop"] then return C.ACTION_LABELS["totem party drop"] end
        return "Drop totems"
    end
    if C.ACTION_LABELS and C.ACTION_LABELS[intent] then return C.ACTION_LABELS[intent] end
    local _, _, behaviorKey = string.find(intent or "", "^behavior%s+(%S+)$")
    if behaviorKey then
        for _, b in ipairs(C.BEHAVIORS or {}) do
            if b.key == behaviorKey then return b.label end
        end
        return behaviorKey
    end
    local _, _, mark, bot = string.find(intent or "", "^cc%s+(%a+)%s*(%S*)$")
    if mark == "clear" then
        if bot and bot ~= "" then return "CC clear (" .. bot .. ")" end
        return "CC clear"
    end
    if mark and C.CC_MARK_LABELS and C.CC_MARK_LABELS[mark] then
        if bot and bot ~= "" then return "CC " .. C.CC_MARK_LABELS[mark] .. " (" .. bot .. ")" end
        return "CC " .. C.CC_MARK_LABELS[mark]
    end
    if TB.FeedbackLabel then return TB.FeedbackLabel(intent) end
    return intent
end

local function setActionAck(fields)
    if #fields < 4 then return nil end
    local intent, scope, count, executor = fields[1], fields[2], fields[3], fields[4]
    if TB.Trim(intent) == "" or TB.Trim(scope) == ""
        or not string.find(count, "^%d+$") then
        return nil
    end
    -- An empty executor means "no detail", like "-": the engage order
    -- answers with a trailing "|" and no detail word.
    if TB.Trim(executor) == "" then executor = "-" end
    if string.sub(scope, 1, 4) == "bot:" and TB.Trim(string.sub(scope, 5)) == "" then return nil end
    return {
        intent = intent,
        scope = scope,
        count = tonumber(count),
        executor = executor,
    }
end

local function setActionError(fields)
    if #fields < 3 or TB.Trim(fields[1]) == "" or TB.Trim(fields[2]) == "" then
        return nil
    end
    return { intent = fields[1], code = fields[2], message = fields[3] }
end

local ORDER_FAIL_PREFIX = "TBM:ORDER_FAIL|"
local ORDER_FAIL_DEDUP_SECONDS = 8

local function parseOrderFail(msg)
    if string.sub(msg or "", 1, string.len(ORDER_FAIL_PREFIX)) ~= ORDER_FAIL_PREFIX then
        return nil
    end
    local fields = splitProtocol(string.sub(msg, string.len(ORDER_FAIL_PREFIX) + 1))
    if #fields < 4 then return nil end
    local bot = TB.Trim(fields[1] or "")
    local verb = TB.Trim(fields[2] or "")
    local code = TB.Trim(fields[3] or "")
    local text = TB.Trim(fields[4] or "")
    if bot == "-" then bot = "" end
    if verb == "-" then verb = "" end
    if code == "-" then code = "" end
    if text == "-" then text = "" end
    if bot == "" or verb == "" or (code == "" and text == "") then
        return nil
    end
    return { bot = bot, verb = verb, code = code, text = text }
end

function TB.GetLastOrderFail(botName)
    if not TB.lastOrderFail or not botName then return nil end
    local key = string.lower(TB.Trim(botName))
    if key == "" then return nil end
    return TB.lastOrderFail[key]
end

local function clearOrderFailOnAck(packet)
    if not TB.lastOrderFail or not packet then return false end
    local _, _, scopeBot = string.find(packet.scope or "", "^bot:(.+)$")
    if not scopeBot then return false end
    local key = string.lower(TB.Trim(scopeBot))
    local fail = key ~= "" and TB.lastOrderFail[key] or nil
    if not fail then return false end
    local failVerb = string.lower(TB.Trim(fail.verb or ""))
    local intent = string.lower(TB.Trim(packet.intent or ""))
    local executor = string.lower(TB.Trim(packet.executor or ""))
    local matches = failVerb ~= "" and (failVerb == intent
        or (intent == "order" and executor ~= "" and executor ~= "-" and failVerb == executor))
    if not matches then return false end
    TB.lastOrderFail[key] = nil
    return true
end

local function stripCountSuffix(text)
    return TB.Trim(string.gsub(text or "", "%s*%(%d+%s+bot%(s%)%)%s*$", ""))
end

local function lastCommandFeedbackKey()
    if not TB.ActionFeedbackKey then return nil end
    if not TB.lastCommand or TB.lastCommand == "" then return nil end
    return TB.ActionFeedbackKey(TB.lastCommand)
end

local function rememberRoleCommand(cmd)
    local target, token = string.match(cmd or "", "^role%s+(%S+)%s+(%S+)")
    if not target or not token then return end
    local key = string.lower(target) == "self" and "self"
        or (TB.NormalizeName and TB.NormalizeName(target)) or target
    TB._lastRoleToken = TB._lastRoleToken or {}
    TB._lastRoleToken[key] = string.lower(token)
end

local function roleFeedbackKey(botName, executor)
    local player = UnitName and UnitName("player") or nil
    local isSelf = player and botName and TB.NormalizeName(player) == TB.NormalizeName(botName)
    local target = isSelf and "self" or (TB.NormalizeName(botName) or botName)
    local token = TB._lastRoleToken and TB._lastRoleToken[target] or nil
    if (not token or token == "") and executor and executor ~= "" and executor ~= "-" then
        token = string.lower(executor)
    end
    if token and token ~= "" then return "role:" .. target .. ":" .. token end
    return "role:" .. target
end

local function resolveFeedbackKey(packet, isError)
    local intent = packet.intent or ""
    if intent == "stance" then
        local ex = stripCountSuffix(packet.executor or "")
        if not isError and ex ~= "" and ex ~= "-" then return "stance " .. string.lower(ex) end
        if TB.currentStance then return "stance " .. TB.currentStance end
    end
    if intent == "formation" then
        local ex = stripCountSuffix(packet.executor or "")
        if not isError and ex ~= "" and ex ~= "-" then
            local key = TB.ActionFeedbackKey and TB.ActionFeedbackKey("formation " .. ex)
            if key then return key end
        end
        if TB.currentFormation then return "formation " .. TB.currentFormation end
    end
    if intent == "strategy" then
        local ex = stripCountSuffix(packet.executor or "")
        if not isError and ex ~= "" and ex ~= "-" and TB.ActionFeedbackKey then
            return TB.ActionFeedbackKey("strategy " .. ex)
        end
        if TB._lastStrategyKey then return TB._lastStrategyKey end
    end
    if string.sub(intent, 1, 9) == "behavior " and packet.scope then
        local _, _, botName = string.find(packet.scope, "^bot:(.+)$")
        local key = string.lower(TB.Trim(string.sub(intent, 10)))
        if botName and key ~= "" then return "behavior:" .. TB.NormalizeName(botName) .. ":" .. key end
    end
    if intent == "totem drop" or intent == "totem party drop" then return "totem party drop" end
    if intent == "autogear" and packet.scope then
        local _, _, botName = string.find(packet.scope, "^bot:(.+)$")
        if botName then return "autogear:" .. TB.NormalizeName(botName) end
    end
    if intent == "maintenance" and packet.scope then
        local _, _, botName = string.find(packet.scope, "^bot:(.+)$")
        if botName then return "maintenance:" .. TB.NormalizeName(botName) end
    end
    if intent == "role" and packet.scope then
        local _, _, botName = string.find(packet.scope, "^bot:(.+)$")
        if botName then return roleFeedbackKey(botName, packet.executor) end
    end
    if intent == "command" and packet.scope then
        local _, _, botName = string.find(packet.scope, "^bot:(.+)$")
        local detail = TB.Trim(packet.executor or "")
        detail = string.gsub(detail, "^forwarded:%s*", "")
        if botName and detail ~= "" and detail ~= "-" then
            local key = TB.ActionFeedbackKey and TB.ActionFeedbackKey("command " .. botName .. " " .. detail)
            if key and string.find(key, ":", 1, true) then return key end
        end
    end
    local behaviorIntent = intent == "behavior" or string.sub(intent, 1, 9) == "behavior "
    if isError and (intent == "command" or intent == "role" or intent == "autogear"
        or intent == "maintenance" or intent == "strategy" or intent == "formation"
        or intent == "hire" or intent == "downtime" or behaviorIntent) then
        local key = lastCommandFeedbackKey()
        local behaviorKey = behaviorIntent and string.lower(TB.Trim(string.sub(intent, 10))) or nil
        if behaviorKey == "" then behaviorKey = nil end
        if key and (intent ~= "strategy" or string.sub(key, 1, 9) == "strategy ")
            and (intent ~= "formation" or string.sub(key, 1, 10) == "formation ")
            and (intent ~= "role" or string.sub(key, 1, 5) == "role:")
            and (intent ~= "command" or string.find(key, ":", 1, true))
            and (not behaviorIntent or (string.sub(key, 1, 9) == "behavior:"
                and (not behaviorKey or behaviorKey == "" or string.sub(key, -#behaviorKey - 1) == ":" .. behaviorKey))) then
            return key
        end
    end
    if TB.ActionFeedbackKey then
        return TB.ActionFeedbackKey(intent) or intent
    end
    return intent
end

-- Parse the machine-readable gameplay response.  This is public so the Lua
-- harness and alternate front ends can consume packets without scraping text.
function TB.ParseActionMessage(msg)
    if not msg or msg == "" then return false end
    if string.sub(msg, 1, string.len(ORDER_FAIL_PREFIX)) == ORDER_FAIL_PREFIX then
        local fail = parseOrderFail(msg)
        if not fail then return true, "fail", nil end
        local now = (GetTime and GetTime()) or 0
        local botKey = string.lower(fail.bot)
        local entry = { verb = fail.verb, code = fail.code, text = fail.text, at = now }
        TB.lastOrderFail = TB.lastOrderFail or {}
        TB.lastOrderFail[botKey] = entry
        local throttleKey = botKey .. "\031" .. string.lower(fail.verb)
            .. "\031" .. string.lower(fail.code)
        TB.orderFailShownAt = TB.orderFailShownAt or {}
        local lastShown = TB.orderFailShownAt[throttleKey]
        if not lastShown or now - lastShown >= ORDER_FAIL_DEDUP_SECONDS then
            TB.orderFailShownAt[throttleKey] = now
            local text = fail.text
            if text == "" then
                text = fail.bot .. ": " .. fail.verb .. " failed (" .. fail.code .. ")."
            end
            if UIErrorsFrame and UIErrorsFrame.AddMessage then
                UIErrorsFrame:AddMessage(text, 1.0, 0.3, 0.3)
            end
            -- The server already writes the same sentence to chat as a system message: no second chat line here.
        end
        if TB.RefreshBotPanel then TB.RefreshBotPanel() end
        return true, "fail", entry
    end
    local ackPrefix = "TBM:ACTION_ACK|"
    if string.sub(msg, 1, string.len(ackPrefix)) == ackPrefix then
        local packet = setActionAck(splitProtocol(string.sub(msg, string.len(ackPrefix) + 1)))
        if not packet then
            TB.lastActionError = { intent = "unknown", code = "malformed", message = "Malformed action response." }
            if TB.SetStatus then TB.SetStatus("Malformed action response.", "warn") end
            return true, "error", TB.lastActionError
        end
        TB.lastActionAck = packet
        TB.lastActionError = nil
        if clearOrderFailOnAck(packet) and TB.RefreshBotPanel then TB.RefreshBotPanel() end
        if TB.NoteActionFeedback then
            TB.NoteActionFeedback(resolveFeedbackKey(packet, false), "ok")
        end
        local _, _, ccMark = string.find(packet.intent or "", "^cc%s+(%a+)")
        if ccMark and C.CC_MARK_LABELS and C.CC_MARK_LABELS[ccMark]
            and packet.executor ~= "-" and TB.SetCcAssignment then
            TB.SetCcAssignment(packet.executor, ccMark)
        end
        local isClear = string.find(packet.intent or "", "^cc%s+clear") ~= nil
        if isClear and packet.executor ~= "-" then
            if packet.scope == "party" and TB.ClearAllCcAssignments then
                TB.ClearAllCcAssignments()
            elseif TB.ClearCcAssignment then
                TB.ClearCcAssignment(packet.executor)
            end
        end
        -- Debounced roster refresh: RequestPollSoon only re-arms a timer, so
        -- back-to-back CC ACKs (and the send throttle) are never disturbed.
        if (ccMark or isClear) and TB.RequestPollSoon then TB.RequestPollSoon() end
        -- Party toggles (aoe / auto cc / loot): the ACK detail is the
        -- resulting state ("on", "off" or "mixed") across the scoped bots.
        local toggleKey = TB.PartyToggleKey and TB.PartyToggleKey(packet.intent)
        if toggleKey then
            if TB.OnPartyToggleResult then
                TB.OnPartyToggleResult(toggleKey, packet.scope, packet.executor)
            end
        end
        -- Combat stances: ACK detail carries the chosen stance
        -- ("TBM:ACTION_ACK|stance|party|N|<option>"); the server confirms
        -- the intent, the pill click already set the active stance.
        if packet.intent == "stance" and TB.currentStance and TB.UpdateStancePills then
            TB.UpdateStancePills()
        end
        if TB.OnMoveModeAck then TB.OnMoveModeAck(packet) end
        -- Bot panel and raid replies render their own text.
        if TB.OnBotPanelAck and TB.OnBotPanelAck(packet) then
            if TB.Refresh then TB.Refresh() end
            return true, "ack", packet
        end
        if TB.OnBlessingAck and TB.OnBlessingAck(packet) then
            if TB.Refresh then TB.Refresh() end
            return true, "ack", packet
        end
        if TB.OnRaidAck and TB.OnRaidAck(packet) then
            if TB.Refresh then TB.Refresh() end
            return true, "ack", packet
        end
        if TB.OnOrderAck and TB.OnOrderAck(packet) then
            if TB.Refresh then TB.Refresh() end
            return true, "ack", packet
        end
        -- Dungeon run: clears the model on the "no run" status ACK; the
        -- generic text below still reports every run ACK/ERR.
        if TB.OnRunAck then TB.OnRunAck(packet) end
        -- Hire: the ACK detail carries the tier and fee the server charged.
        if TB.OnHireReply then TB.OnHireReply(packet, true) end
        -- TBF player layer: `invite <Bot>` joins the party immediately and
        -- answers `joined your party` / `already in your party`.
        if packet.intent == "invite" then
            local _, _, botName = string.find(packet.scope or "", "^bot:(.+)$")
            if botName and (string.find(packet.executor or "", "^joined")
                or string.find(packet.executor or "", "^already in")) then
                local st = TB.GetState and TB.GetState(botName) or nil
                if st then st.group = true end
                if TB.CompleteOperation then TB.CompleteOperation(botName, "invite", true, packet.executor) end
                if TB.OnRosterBatchInviteJoined then TB.OnRosterBatchInviteJoined(botName) end
            end
        end
        local scope = packet.scope == "party" and "party" or packet.scope
        local text
        if packet.intent == "run list" then
            text = "Dungeon plans loaded (" .. tostring(packet.count or 0) .. ")"
        else
            text = actionLabel(packet.intent) .. " accepted · " .. scope .. " · " .. packet.count
            if packet.executor ~= "-" then text = text .. " (" .. packet.executor .. ")" end
        end
        if TB.SetStatus then TB.SetStatus(text, "ok") end
        if TB.Refresh then TB.Refresh() end
        return true, "ack", packet
    end

    local errorPrefix = "TBM:ACTION_ERR|"
    if string.sub(msg, 1, string.len(errorPrefix)) == errorPrefix then
        local packet = setActionError(splitProtocol(string.sub(msg, string.len(errorPrefix) + 1)))
        if not packet then
            packet = { intent = "unknown", code = "malformed", message = "Malformed action response." }
        end
        TB.lastActionError = packet
        TB.lastActionAck = nil
        local toggleKey = TB.PartyToggleKey and TB.PartyToggleKey(packet.intent)
        if TB.NoteActionFeedback then
            TB.NoteActionFeedback(resolveFeedbackKey(packet, true), "error")
        end
        if toggleKey and TB.OnPartyToggleResult then
            TB.OnPartyToggleResult(toggleKey, nil, nil)
        end
        if TB.OnBotPanelError then TB.OnBotPanelError(packet) end
        if TB.OnBlessingError then TB.OnBlessingError(packet) end
        if TB.OnRunError then TB.OnRunError(packet) end
        if TB.OnHireReply then TB.OnHireReply(packet, false) end
        if TB.OnOrderError then TB.OnOrderError(packet) end
        if TB.OnLootError and TB.OnLootError(packet) then
            if TB.Refresh then TB.Refresh() end
            return true, "error", packet
        end
        local text = actionLabel(packet.intent) .. ": " .. packet.code
        if packet.message ~= "" then text = text .. " — " .. packet.message end
        if TB.SetStatus then TB.SetStatus(text, "warn") end
        if TB.Refresh then TB.Refresh() end
        return true, "error", packet
    end
    return false
end

-- ── bot panel protocol ──────────────────────────────────────────────────────
-- Live per-bot state (roster trailer, and the reply to ".bot behavior"):
--   TBM:BOTSTATE_BEGIN|<n>  TBM:BOTSTATE|<bot>|move=follow,loot=on,...  TBM:BOTSTATE_END
-- A BOTSTATE line outside BEGIN/END updates that one bot.
-- Inventory snapshot (reply to ".bot inv", ".bot item equip/unequip"):
--   TBM:INV_BEGIN|<bot>|<copper>
--   TBM:INV_EQ|<slot>|<itemId>|<durability>|<maxDurability>[|<slots>]
--   TBM:INV_ITEM|<bag>|<slot>|<itemId>|<count>|<flags>
--   TBM:INV_END|<bot>|<free>|<total>
-- Service snapshot (reply to ".bot service", mages and warlocks):
--   TBM:SERVICE|<bot>|<food 0/1>|<water 0/1>|<healthstone 0/1>|<portals>
-- <portals> is "-" or comma-separated "<spellId>:<city>" pairs.
-- Totem snapshot (reply to ".bot totem <bot> status", shamans):
--   TBM:TOTEM|<bot>|earth=<v>,fire=<v>,water=<v>,air=<v>,mode=<auto|prepull|manual>[,known=<t>+<t>]
-- Choice snapshot (reply to ".bot choice <scope> status"): one line per kind,
--   TBM:CHOICE|<bot>|<kind>=<value|auto>,known=<v>+<v>+...
-- Blessing snapshot (reply to ".bot blessing <scope> status", paladins):
--   TBM:BLESSING|<bot>|warrior=<b>,paladin=<b>,...,druid=<b>,known=<b>+<b>
-- Professions snapshot (reply to ".bot professions"):
--   TBM:PROF_BEGIN|<bot>
--   TBM:PROF|<skillId>|<value>|<max>
--   TBM:RECIPE|<skillId>|<spellId>|<itemId or 0>|<orange>|<yellow>|<green>|<grey>[|<order>]
--   TBM:RECIPE_MISSING|<skillId>|<spellId>|<itemId or 0>|<reqSkill>|<recipeItemId or 0>
--   TBM:PROF_END|<bot>|<recipeCount>[|<missingCount>]
-- The END commits only when both counts match the lines received; an old
-- 3-field END (no missing count) commits with zero missing lines.
-- Armory snapshot (reply to ".bot armory" / ".bot armory <bot>"):
--   TBM:ARMORY_BEGIN|<count>
--   TBM:ARMORY|<name>|<classId>|<level>|<online>|<inGroup>|<role>|<spec>|...
--   TBM:ARMORY_EQ|<name>|<part>/<parts>|<slot>:<itemId>:<enchantId>:<miss>:<quality>,...
--   TBM:ARMORY_END|<count>
-- A strip longer than one addon message (255 bytes) arrives in numbered
-- parts; the strip counts as known only when every part reached this half.
local botStateReceiving = nil
local inventoryReceiving = nil
local professionsReceiving = nil
local armoryReceiving = nil

local function parseStateFields(text)
    local state = {}
    for pair in string.gmatch(text or "", "[^,]+") do
        -- Values may hold spaces: specs=tank feral+offdps.
        local _, _, key, value = string.find(pair, "^%s*([%w_]+)=(.-)%s*$")
        if key then state[string.lower(key)] = string.lower(value) end
    end
    return state
end

local function numberFields(fields, first, last)
    for i = first, last do
        if not fields[i] or not string.find(fields[i], "^%d+$") then return false end
    end
    return true
end

function TB.ParseBotPanelMessage(msg)
    if string.sub(msg or "", 1, 4) ~= "TBM:" then return false end

    local _, _, count = string.find(msg, "^TBM:BOTSTATE_BEGIN|(%d+)")
    if count then
        botStateReceiving = { expected = tonumber(count), rows = {} }
        return true
    end
    if msg == "TBM:BOTSTATE_END" then
        local batch = botStateReceiving
        botStateReceiving = nil
        if batch and #batch.rows == batch.expected and TB.SetBotStates then
            TB.SetBotStates(batch.rows)
        end
        return true
    end
    if string.sub(msg, 1, 13) == "TBM:BOTSTATE|" then
        local fields = splitProtocol(string.sub(msg, 14))
        local name = fields[1] and TB.NormalizeName(fields[1]) or nil
        if #fields >= 2 and name and name ~= "" then
            local state = parseStateFields(fields[2])
            if botStateReceiving then
                table.insert(botStateReceiving.rows, { name = name, state = state })
            elseif TB.SetBotState then
                TB.SetBotState(name, state)
            end
        end
        return true
    end

    if string.sub(msg, 1, 12) == "TBM:SERVICE|" then
        if TB.ConsumeServiceLine then return TB.ConsumeServiceLine(msg) end
        return true
    end
    if string.sub(msg, 1, 11) == "TBM:CHOICE|" then
        if TB.ConsumeChoiceLine and TB.ConsumeChoiceLine(msg) then
            if TB.RefreshBlessings then TB.RefreshBlessings() end
        end
        return true
    end
    if string.sub(msg, 1, 10) == "TBM:TOTEM|" then
        if TB.ConsumeTotemLine then TB.ConsumeTotemLine(msg) end
        return true
    end
    if string.sub(msg, 1, 13) == "TBM:BLESSING|" then
        if TB.ConsumeBlessingLine then TB.ConsumeBlessingLine(msg) end
        return true
    end
    if string.sub(msg, 1, 17) == "TBM:ARMORY_BEGIN|" then
        local count = tonumber(string.sub(msg, 18))
        if count then
            armoryReceiving = { expected = count, rows = {}, eq = {} }
        else
            armoryReceiving = nil
        end
        return true
    end
    if string.sub(msg, 1, 11) == "TBM:ARMORY|" then
        local fields = splitProtocol(string.sub(msg, 12))
        if armoryReceiving and #fields >= 16 and TB.ParseArmoryRow then
            local row = TB.ParseArmoryRow(fields)
            if row then table.insert(armoryReceiving.rows, row) end
        end
        return true
    end
    if string.sub(msg, 1, 14) == "TBM:ARMORY_EQ|" then
        local fields = splitProtocol(string.sub(msg, 15))
        local name = fields[1] and TB.NormalizeName(fields[1]) or nil
        local _, _, part, parts = string.find(fields[2] or "", "^(%d+)/(%d+)$")
        if armoryReceiving and name and name ~= "" and part and TB.ParseArmoryEquipment then
            local strip = armoryReceiving.eq[name]
            if not strip then strip = { slots = {}, parts = 0, want = 0 }; armoryReceiving.eq[name] = strip end
            strip.want = math.max(strip.want, tonumber(parts))
            strip.parts = strip.parts + 1
            for slot, entry in pairs(TB.ParseArmoryEquipment(fields[3])) do strip.slots[slot] = entry end
        end
        return true
    end
    if string.sub(msg, 1, 15) == "TBM:ARMORY_END|" then
        local count = tonumber(string.sub(msg, 16))
        local batch = armoryReceiving
        armoryReceiving = nil
        if batch and count and count == batch.expected and #batch.rows == batch.expected
            and (not TB.HasArmoryCapability or TB.HasArmoryCapability()) and TB.SetArmory then
            for _, row in ipairs(batch.rows) do
                local strip = batch.eq[row.name]
                row.eq = strip and strip.slots or {}
                row.eqKnown = strip ~= nil and strip.parts >= strip.want
            end
            local full = true
            if TB.ArmoryRequestMode then full = TB.ArmoryRequestMode() end
            TB.SetArmory(batch.rows, full)
        end
        return true
    end
    if string.sub(msg, 1, 14) == "TBM:INV_BEGIN|" then
        local fields = splitProtocol(string.sub(msg, 15))
        local name = fields[1] and TB.NormalizeName(fields[1]) or nil
        if #fields >= 2 and name and name ~= "" and numberFields(fields, 2, 2) then
            inventoryReceiving = { name = name, money = tonumber(fields[2]), equipped = {}, items = {} }
        else
            inventoryReceiving = nil
        end
        return true
    end
    if string.sub(msg, 1, 11) == "TBM:INV_EQ|" then
        local fields = splitProtocol(string.sub(msg, 12))
        if inventoryReceiving and #fields >= 4 and numberFields(fields, 1, 4) then
            inventoryReceiving.equipped[tonumber(fields[1])] = {
                id = tonumber(fields[2]), durability = tonumber(fields[3]), maxDurability = tonumber(fields[4]),
                slots = fields[5] and tonumber(fields[5]) or nil,
            }
        end
        return true
    end
    if string.sub(msg, 1, 13) == "TBM:INV_ITEM|" then
        local fields = splitProtocol(string.sub(msg, 14))
        if inventoryReceiving and #fields >= 5 and numberFields(fields, 1, 4) then
            local flags = fields[5] or "-"
            table.insert(inventoryReceiving.items, {
                bag = tonumber(fields[1]), slot = tonumber(fields[2]),
                id = tonumber(fields[3]), count = tonumber(fields[4]),
                equippable = string.find(flags, "e", 1, true) ~= nil,
                upgrade = string.find(flags, "u", 1, true) ~= nil,
                noTrade = string.find(flags, "b", 1, true) ~= nil,
            })
        end
        return true
    end
    if string.sub(msg, 1, 15) == "TBM:PROF_BEGIN|" then
        local name = TB.NormalizeName(string.sub(msg, 16)) or nil
        if name and name ~= "" then
            professionsReceiving = { name = name, skills = {}, recipes = {}, missing = {} }
        else
            professionsReceiving = nil
        end
        return true
    end
    if string.sub(msg, 1, 9) == "TBM:PROF|" then
        local fields = splitProtocol(string.sub(msg, 10))
        if professionsReceiving and #fields >= 3 and numberFields(fields, 1, 3) then
            table.insert(professionsReceiving.skills, {
                skill = tonumber(fields[1]), value = tonumber(fields[2]),
                max = tonumber(fields[3]),
            })
        end
        return true
    end
    if string.sub(msg, 1, 11) == "TBM:RECIPE|" then
        local recipe = TB.ParseProfessionRecipeLine and TB.ParseProfessionRecipeLine(msg) or nil
        if professionsReceiving and recipe then table.insert(professionsReceiving.recipes, recipe) end
        return true
    end
    if string.sub(msg, 1, 19) == "TBM:RECIPE_MISSING|" then
        local fields = splitProtocol(string.sub(msg, 20))
        if professionsReceiving and #fields >= 5 and numberFields(fields, 1, 5) then
            table.insert(professionsReceiving.missing, {
                skill = tonumber(fields[1]), spell = tonumber(fields[2]),
                item = tonumber(fields[3]), reqSkill = tonumber(fields[4]),
                recipeItem = tonumber(fields[5]),
            })
        end
        return true
    end
    -- Old 3-field END (no missing count) commits with zero missing lines.
    local _, _, profEndBot, profRecipes, profMissing = string.find(msg or "", "^TBM:PROF_END|([^|]*)|(%d+)|?(%d*)")
    if profEndBot then
        local batch = professionsReceiving
        professionsReceiving = nil
        local name = TB.NormalizeName(profEndBot) or nil
        local wantRecipes = tonumber(profRecipes)
        local wantMissing = (profMissing and profMissing ~= "") and tonumber(profMissing) or 0
        if batch and name == batch.name and wantRecipes and wantMissing
            and #batch.recipes == wantRecipes
            and #batch.missing == wantMissing
            and TB.SetProfessions then
            TB.SetProfessions(name, { skills = batch.skills, recipes = batch.recipes, missing = batch.missing })
        end
        return true
    end
    if string.sub(msg, 1, 12) == "TBM:INV_END|" then
        local fields = splitProtocol(string.sub(msg, 13))
        local inv = inventoryReceiving
        inventoryReceiving = nil
        local name = fields[1] and TB.NormalizeName(fields[1]) or nil
        if inv and name == inv.name and #fields >= 3 and numberFields(fields, 2, 3) then
            inv.free = tonumber(fields[2])
            inv.total = tonumber(fields[3])
            if TB.SetInventory then TB.SetInventory(name, inv) end
        end
        return true
    end
    return false
end

function TB.HasServerCommand(command)
    if not command then return false end
    return serverCommands[string.lower(TB.Trim(command))] and true or false
end

function TB.ServerCapabilitiesKnown()
    return serverCapabilitiesKnown
end

local function updateServerCommands(msg)
    if string.find(msg, "^TortoiseBots:%s*Enabled") then
        -- This is a module health response, not a command capability list.
        -- Keep capabilities unknown until the server sends an explicit list;
        -- UI controls otherwise fail closed even though the module is usable.
        if TB.Refresh then TB.Refresh() end
        return true
    end
    local _, _, list = string.find(msg, "^Bot commands:%s*(.*)$")
    if not list then return false end
    for key in pairs(serverCommands) do serverCommands[key] = nil end
    local start = 1
    while true do
        local first, last, command = string.find(list, "([^/]+)", start)
        if not command then break end
        command = string.lower(TB.Trim(command))
        command = string.gsub(command, "[%s%.]+$", "")
        if command ~= "" then serverCommands[command] = true end
        start = last + 1
    end
    serverCapabilitiesKnown = true
    TB._serverCommands = serverCommands
    if TB.Refresh then TB.Refresh() end
    return true
end

function TB.GetResponseHistory()
    return responseHistory
end

function TB.RecordAIResponse(name, msg, kind)
    if not msg or msg == "" then return end
    table.insert(responseHistory, { name = name, message = msg, kind = kind or "info" })
    while #responseHistory > 8 do table.remove(responseHistory, 1) end
    TB.lastAIResponse = { name = name, message = msg, kind = kind or "info" }
    local statusKind = kind == "error" and "warn" or (kind == "pending" and "pending" or "ok")
    if TB.SetStatus then TB.SetStatus((name and (name .. ": ") or "") .. msg, statusKind) end
end

local function messageBotName(msg)
    local _, _, name = string.find(msg, "'([^']+)'")
    if not name then _, _, name = string.find(msg, "[Bb]ot ([^%s%.,;]+)") end
    if not name then _, _, name = string.find(msg, "for ([^%s%.,;]+) was rejected") end
    if not name then _, _, name = string.find(msg, "for ([^%s:]+):") end
    return name and TB.NormalizeName(name) or nil
end

local function lastCommandVerb()
    local command = TB.lastCommand or ""
    return string.lower(string.gsub(command, "%s+.*", ""))
end

local function lastCommandBotName(expectedVerb)
    local command = TB.lastCommand or ""
    local verb = lastCommandVerb()
    if expectedVerb and verb ~= expectedVerb then return nil end
    local rest = TB.Trim(string.gsub(command, "^%S+%s*", ""))
    local _, _, name = string.find(rest, "^(%S+)")
    return name and TB.NormalizeName(name) or nil
end

local function rollbackTransient(msg, includeStarting, expectedVerb)
    expectedVerb = expectedVerb or lastCommandVerb()
    local name = messageBotName(msg) or lastCommandBotName(expectedVerb)
    if not name or not TB.GetState then return end
    local st = TB.GetState(name)
    if not st then return end
    if st.operation and expectedVerb and st.operation.verb ~= expectedVerb then
        return
    elseif st.operation then
        if TB.CompleteOperation then TB.CompleteOperation(name, expectedVerb, false, msg) end
    elseif st.status == C.STATUS.SUMMONING or st.status == C.STATUS.INVITING
        or st.status == C.STATUS.REMOVING or (includeStarting and st.status == C.STATUS.STARTING) then
        st.status = st.online and C.STATUS.ONLINE or C.STATUS.OFFLINE
    end
end

local function markFailure(msg, includeStarting, expectedVerb)
    rollbackTransient(msg, includeStarting, expectedVerb)
    local name = messageBotName(msg) or lastCommandBotName(expectedVerb)
    local verb = expectedVerb or lastCommandVerb()
    if name and TB.OnRosterBatchResult then
        TB.OnRosterBatchResult(name, verb, false, msg)
    end
    if TB.SetStatus then TB.SetStatus(msg, "warn") end
    if TB.NoteActionFeedback and (verb == "follow" or verb == "stay" or verb == "guard"
        or verb == "free" or verb == "attack" or verb == "ready") then
        TB.NoteActionFeedback(verb, "error")
    end
    if TB.RequestPollSoon then TB.RequestPollSoon((C and C.POLL_AFTER_CMD) or 1.4) end
end

local function acknowledgeAction(msg, verb, movement)
    local name = messageBotName(msg) or lastCommandBotName(verb)
    if not name or not TB.GetState then return false end
    local st = TB.GetState(name)
    if st and st.operation and st.operation.verb ~= verb then return false end
    local completed = TB.CompleteOperation and TB.CompleteOperation(name, verb, true, msg)
    st = TB.GetState(name)
    if st and completed and movement then st.movement = movement end
    if completed and TB.OnRosterBatchResult then
        TB.OnRosterBatchResult(name, verb, true, msg)
    end
    return completed and true or false
end

local function acknowledgeInviteDispatch(msg)
    local name = messageBotName(msg) or lastCommandBotName("invite")
    if not name then return nil end
    local st = TB.GetState and TB.GetState(name) or nil
    if st and st.operation and st.operation.verb ~= "invite" then return nil end
    if TB.OnRosterBatchInviteDispatched then
        TB.OnRosterBatchInviteDispatched(name)
    end
    return name
end

-- ── outbound ────────────────────────────────────────────────────────────────
function TB.BuildCommand(verb, name, extra)
    verb  = TB.Trim(verb or "")
    name  = TB.NormalizeName(name or "")
    extra = TB.Trim(extra or "")
    if name and name ~= "" then
        if extra ~= "" then return verb .. " " .. name .. " " .. extra end
        return verb .. " " .. name
    else
        if extra ~= "" then return verb .. " " .. extra end
        return verb
    end
end

-- Bot panel requests (inventory, item orders, behaviour toggles) are answered
-- by structured lines of their own; they are not roster lifecycle operations.
function TB.IsPanelVerb(verb)
    return verb == "inv" or verb == "inventory" or verb == "item" or verb == "behavior"
        or verb == "armory" or verb == "totem" or verb == "choice"
        or verb == "service" or verb == "professions"
end

local function commandTargetName(cmd)
    local rest = TB.Trim(string.gsub(cmd or "", "^%S+%s*", ""))
    local _, _, name = string.find(rest, "^(%S+)")
    return name and TB.NormalizeName(name) or nil
end

local ORDER_ECHO_VERBS = {
    action = true, strategy = true, formation = true, downtime = true,
    behavior = true, autogear = true, maintenance = true, role = true,
    hire = true, raid = true, run = true, commander = true,
}

-- Only roster lifecycle verbs own a per-bot operation. Feature and order
-- verbs are answered by their own structured replies and must not create a
-- phantom state row from their first argument (e.g. "hire raid", "role self").
local ROSTER_OP_VERBS = {
    add = true, remove = true, logout = true, summon = true,
    invite = true, uninvite = true, command = true, status = true,
}
-- "dungeon" is deliberately absent: "dungeon list" and "dungeon <key>" are
-- party-wide player teleports, not a per-bot operation. Their argument must
-- never create a phantom roster row.

local function startsRosterOperation(verb, name)
    return name and ROSTER_OP_VERBS[verb] and not TB.IsPanelVerb(verb)
end

local function sendEchoLabel(cmd)
    local verb = string.lower(string.gsub(cmd or "", "%s+.*", ""))
    if verb == "behavior" and string.find(string.lower(cmd or ""), "%sstatus$") then
        return nil
    end
    if verb == "totem" and string.find(string.lower(cmd or ""), "^totem%s+party%s+drop") then
        return "Drop totems"
    end
    if verb == "command" then
        local key = TB.ActionFeedbackKey and TB.ActionFeedbackKey(cmd)
        if key == "quest:accept" then return "Accept quest" end
        if key == "quest:share" then return "Share quest" end
        if key and string.sub(key, 1, 6) == "equip:" then return "Equip upgrades" end
        return nil
    end
    if not ORDER_ECHO_VERBS[verb] then return nil end
    local key = TB.ActionFeedbackKey and TB.ActionFeedbackKey(cmd)
    if key and TB.FeedbackLabel then return TB.FeedbackLabel(key) end
    if key and TB.GetActionDefinition then
        local def = TB.GetActionDefinition(key)
        if def and def.label then return def.label end
    end
    if key and C.ACTION_LABELS and C.ACTION_LABELS[key] then return C.ACTION_LABELS[key] end
    if verb == "strategy" then return "Strategy" end
    if verb == "formation" then return "Formation" end
    if verb == "behavior" then return "Behaviour" end
    if verb == "role" then return "Role" end
    return actionLabel(key or verb)
end

local function noteOrderPending(cmd, opts, queued)
    local label = sendEchoLabel(cmd)
    if not label then return end
    if TB.ActionFeedbackKey and TB.NoteActionFeedback then
        local key = TB.ActionFeedbackKey(cmd)
        if key then
            if string.sub(key, 1, 9) == "strategy " then TB._lastStrategyKey = key end
            TB.NoteActionFeedback(key, "waiting", queued and { defer = true } or nil)
        end
    end
    if not (opts and opts.keepStatus) and TB.SetStatus then
        TB.SetStatus((queued and "Queued " or "Sending ") .. label .. "…", "pending")
    end
end

function TB.OnCommandQueued(cmd, opts)
    local verb = string.lower(string.gsub(cmd or "", "%s+.*", ""))
    local name = commandTargetName(cmd)
    if verb == "role" then rememberRoleCommand(cmd) end
    noteOrderPending(cmd, opts, true)
    if startsRosterOperation(verb, name) and TB.BeginOperation then
        if verb == "add" then TB.AddToRoster(name) end
        TB.BeginOperation(name, verb, true)
        if TB.Refresh then TB.Refresh() end
    end
end

function TB.OnCommandSent(cmd, opts)
    local verb = string.lower(string.gsub(cmd, "%s+.*", ""))
    local name = commandTargetName(cmd)
    if verb == "role" then rememberRoleCommand(cmd) end

    if verb == "list" or verb == "roster" then
        -- Actual send time is authoritative for throttle (Core also sets
        -- _lastPoll).  The structured stream commits the roster at END.
        return
    end

    noteOrderPending(cmd, opts, false)
    if TB.IsPanelVerb(verb) then return end

    if verb == "add" and name then TB.AddToRoster(name) end
    -- commander / cmd / run / lootlog take a lead bot, a plan or a cursor,
    -- not a roster name: no per-bot operation for them.
    if startsRosterOperation(verb, name) and TB.BeginOperation then
        TB.BeginOperation(name, verb, false)
    end

    if verb == "command" and name then
        local st = TB.GetState and TB.GetState(name) or nil
        if st then
            st.pendingAI = true
            st.pendingAIUntil = ((GetTime and GetTime()) or 0) + (C.ACTION_TIMEOUT or 8)
        end
    end
    if verb == "summon" and name then
        if TB.SetStatus then TB.SetStatus("Summoning " .. name .. "…", "pending") end
    end
    if TB.Refresh then TB.Refresh() end
    if verb ~= "action" and verb ~= "strategy" and verb ~= "lootlog" and verb ~= "order"
        and verb ~= "alts" and verb ~= "dungeon" then
        TB.RequestPollSoon((C and C.POLL_AFTER_CMD) or 1.4)
    end
end

-- ── inbound (CHAT_MSG_SYSTEM) ───────────────────────────────────────────────
function TB.InitComms()
    local f = CreateFrame("Frame", "TortoiseBotsManagerCommsFrame", nil, BackdropTemplateMixin and "BackdropTemplate" or nil)
    f:RegisterEvent("CHAT_MSG_SYSTEM")
    f:RegisterEvent("CHAT_MSG_WHISPER")
    f:RegisterEvent("CHAT_MSG_ADDON")
    f:SetScript("OnEvent", function(self, event, ...)
local arg1, arg2, arg3, arg4 = ...
        if event == "CHAT_MSG_SYSTEM" then TB.OnSystemMessage(arg1 or "")
        elseif event == "CHAT_MSG_WHISPER" then TB.OnWhisperMessage(arg1 or "", arg2 or "")
        elseif event == "CHAT_MSG_ADDON" then TB.OnAddonMessage(arg1 or "", arg2 or "", arg3 or "", arg4 or "") end
    end)
end

function TB.OnWhisperMessage(msg, sender)
    local name = TB.NormalizeName(sender or "")
    -- Vault lines from the open vault bot go to the bank/mail lists, not
    -- the command-op gate: the gate completes on the first whisper and would
    -- swallow the rest of the list.
    if name and TB.ConsumeVaultReply and TB.ConsumeVaultReply(name, msg or "") then
        local entry = TB.GetVault and TB.GetVault(name)
        local bank = entry and entry.bank and #entry.bank or 0
        local mail = entry and entry.mail and #entry.mail or 0
        if TB.SetStatus then
            if string.find(msg or "", "=== Bank ===") or string.find(msg or "", "=== Mailbox ===") then
                TB.SetStatus("Reading " .. name .. "'s vault…", "pending")
            else
                TB.SetStatus(name .. "'s vault · bank " .. bank .. " · mail " .. mail, "ok")
            end
        end
        return
    end
    -- List whispers feed their own pending list first, then the command-op
    -- gate below: the gate completes on the first whisper and would swallow
    -- the rest of a burst. Each route only consumes lines of its own open
    -- reply; anything else falls through.
    if name and TB.ConsumeTaxiReply and TB.ConsumeTaxiReply(name, msg or "") then
        local entry = TB.GetNpcErrands and TB.GetNpcErrands(name)
        local count = entry and entry.flights and #entry.flights or 0
        if TB.SetStatus then
            if string.find(msg or "", "=== Taxi ===") then
                TB.SetStatus("Reading " .. name .. "'s flights…", "pending")
            else
                TB.SetStatus(name .. "'s flights · " .. count, "ok")
            end
        end
        return
    end

    if name and TB.ConsumeSpellReply and TB.ConsumeSpellReply(name, msg or "") then
        local st = name and TB.GetState and TB.GetState(name) or nil
        if st and st.operation and st.operation.verb == "command" then
            st.pendingAI = nil
            if TB.CompleteOperation then TB.CompleteOperation(name, "command", true, msg) end
        end
        local entry = TB.GetSpellList and TB.GetSpellList(name)
        local count = entry and entry.spells and #entry.spells or 0
        if TB.SetStatus then
            if string.find(msg or "", "=== Spells ===") then
                TB.SetStatus("Reading " .. name .. "'s spellbook…", "pending")
            else
                TB.SetStatus(name .. "'s spellbook · " .. count, "ok")
            end
        end
        return
    end
    local st = name and TB.GetState and TB.GetState(name) or nil
    if not st or not st.pendingAI or not st.operation or st.operation.verb ~= "command" then return end
    local now = (GetTime and GetTime()) or 0
    if st.pendingAIUntil and now > st.pendingAIUntil then
        st.pendingAI = nil
        return
    end
    st.pendingAI = nil
    if TB.CompleteOperation then TB.CompleteOperation(name, "command", true, msg) end
    TB.RecordAIResponse(name, msg, "info")
end

function TB.OnAddonMessage(prefix, msg, channel, sender)
    if prefix == ((C and C.ADDON_PREFIX) or "TBM") then
        -- Reply to a command sent over the addon channel: the module mirrors
        -- its chat replies onto this transport, so parse them the same way.
        if TB.OnSystemMessage then TB.OnSystemMessage(msg) end
        return
    end
    local name = TB.NormalizeName(sender or "")
    local st = name and TB.GetState and TB.GetState(name) or nil
    if not st or not st.pendingAI or not st.operation or st.operation.verb ~= "command" then return end
    st.pendingAI = nil
    if TB.CompleteOperation then TB.CompleteOperation(name, "command", true, msg) end
    TB.RecordAIResponse(name, msg, "info")
end

function TB.OnSystemMessage(msg)
    -- The client hands some system lines over as secret values (battlegrounds); they cannot be compared or parsed.
    if _G.issecretvalue and _G.issecretvalue(msg) then return end
    if not msg or msg == "" then return end
    if TB.Forever and not TB.Forever.Native() and TB.Forever.OnSystemMessage then
        if TB.Forever.OnSystemMessage(msg) then
            TB.lastSystem = msg
            return
        end
    end
    if TB.trace and string.sub(msg, 1, 4) == "TBM:" then TB.TracePrint("< " .. msg) end
    -- Some clients double the "|" of a "|A"/"|T" pair on server-delivered
    -- chat lines before Lua sees them. Protocol fields never contain "||",
    -- so restore those two pairs on TBM lines. Stock clients never send
    -- "||" here and are unaffected.
    if string.sub(msg, 1, 4) == "TBM:" then
        msg = string.gsub(msg, "||([AT])", "|%1")
        if TB.HandshakeOnReply then TB.HandshakeOnReply(msg) end
    end
    local handled = false

    do
        local _, _, latestModule, latestAddon = string.find(msg, "^TBM:LATEST|([^|]*)|([^|]*)")
        if latestModule then
            TB.latestModule = (latestModule ~= "-" and latestModule ~= "") and latestModule or nil
            TB.latestAddon = (latestAddon ~= "-" and latestAddon ~= "") and latestAddon or nil
            TB.lastSystem = msg
            return
        end
    end

    do
        local _, _, proto, minAddon = string.find(msg, "^TBM:PROTO|(%d+)|(%d+)")
        if proto then
            local oldProto, oldMin = TB.serverProtocol, TB.serverMinAddonProtocol
            TB.serverProtocol = tonumber(proto)
            TB.serverMinAddonProtocol = tonumber(minAddon)
            if TB.HandshakeOnProto then
                TB.HandshakeOnProto(oldProto, oldMin, tonumber(proto), tonumber(minAddon))
            end
            TB.lastSystem = msg
            return
        end
    end

    do
        local _, _, serverVersion = string.find(msg, "^TBM:VERSION|([^|%s]+)")
        if serverVersion then
            local oldVersion = TB.serverVersion
            TB.serverVersion = serverVersion
            if TB.HandshakeOnVersion then TB.HandshakeOnVersion(oldVersion, serverVersion) end
            if TB.RefreshVersionLine then TB.RefreshVersionLine() end
            TB.lastSystem = msg
            return
        end
    end

    do
        local _, _, beginTotal = string.find(msg, "^TBM:VERBS_BEGIN|(%d+)%s*$")
        if beginTotal then
            pendingVerbs = { total = tonumber(beginTotal), tokens = {} }
            if TB.HandshakeOnVerbsBegin then TB.HandshakeOnVerbsBegin(tonumber(beginTotal)) end
            TB.lastSystem = msg
            return
        end
    end

    do
        local _, _, verbs = string.find(msg, "^TBM:VERBS|(.*)$")
        if verbs then
            if pendingVerbs then
                collectVerbs(verbs, pendingVerbs.tokens)
            else
                -- Old servers send one bare line with no BEGIN/END framing.
                local tokens = {}
                collectVerbs(verbs, tokens)
                commitVerbs(tokens)
            end
            TB.lastSystem = msg
            return
        end
    end

    do
        if string.find(msg, "^TBM:VERBS_END%s*$") then
            if pendingVerbs then
                if #pendingVerbs.tokens == pendingVerbs.total then
                    commitVerbs(pendingVerbs.tokens)
                elseif TB.HandshakeOnVerbsMismatch then
                    TB.HandshakeOnVerbsMismatch(#pendingVerbs.tokens, pendingVerbs.total)
                else
                    local text = string.format("Handshake: VERBS count mismatch (received %d of %d); retrying",
                        #pendingVerbs.tokens, pendingVerbs.total)
                    if TB.LogMessage then TB.LogMessage(text) end
                end
                pendingVerbs = nil
            end
            TB.lastSystem = msg
            return
        end
    end

    do
        local _, _, caps = string.find(msg, "^TBM:CAPS|(.*)$")
        if caps then
            for key in pairs(serverCaps) do serverCaps[key] = nil end
            -- Comma- and pipe-separated lists both parse ("a,b|c d"); empty
            -- items and surrounding spaces are ignored.
            for item in string.gmatch(caps, "[^,%s|]+") do
                serverCaps[string.lower(TB.Trim(item))] = true
            end
            TB._serverCaps = serverCaps
            serverCapsReceived = true
            if TB.HandshakeOnCaps then TB.HandshakeOnCaps(TB.ServerCapCount()) end
            -- The run feature can vanish with a restart: re-gate the window
            -- (and its button, via Refresh) on every CAPS line.
            if TB.NoteRunCaps then TB.NoteRunCaps() end
            if TB.NoteLootCaps then TB.NoteLootCaps() end
            if TB.NoteBotPanelCaps then TB.NoteBotPanelCaps() end
            if TB.NoteHireCaps then TB.NoteHireCaps() end
            if TB.NoteOrderCaps then TB.NoteOrderCaps() end
            if TB.NoteProfessionsCaps then TB.NoteProfessionsCaps() end
            if TB.NoteBlessingCaps then TB.NoteBlessingCaps() end
            if TB.NoteChoiceCaps then TB.NoteChoiceCaps() end
            if TB.NoteChoiceBlockCaps then TB.NoteChoiceBlockCaps() end
            if TB.NoteArmoryCaps then TB.NoteArmoryCaps() end
            if TB.NoteDungeonTeleportCaps then TB.NoteDungeonTeleportCaps() end
            -- The mini bar lays out its favourites by capability; rebuild
            -- the row when the flags change so pinned actions appear or hide.
            if TB.LayoutMiniBar then TB.LayoutMiniBar() end
            -- CAPS closes the roster reply, after PROTO and VERSION: a module
            -- that sent no PROTO by now is older than the protocol check.
            if TB.CheckCompat then TB.CheckCompat() end
            if TB.RefreshVersionLine then TB.RefreshVersionLine() end
            if TB.Refresh then TB.Refresh() end
            TB.lastSystem = msg
            return
        end
    end

    do
        local _, _, transport = string.find(msg, PAT.transportLine)
        if transport then
            TB.SetAddonTransport(transport)
            TB.lastSystem = msg
            return
        end
    end

    if TB.ParseBotPanelMessage(msg) then
        TB.lastSystem = msg
        return
    end

    local rosterHandled, rosterKind, rosterData = false, nil, nil
    if TB.ParseRosterMessage then
        rosterHandled, rosterKind, rosterData = TB.ParseRosterMessage(msg)
    end
    if rosterHandled then
        if rosterKind == "begin" then
            if TB.SetStatus then TB.SetStatus("Syncing roster…", "pending") end
        elseif rosterKind == "end" then
            if TB.SetStatus then TB.SetStatus("Roster updated · " .. tostring(rosterData), "ok") end
        elseif rosterKind == "claimed_begin" then
            if TB.SetStatus then TB.SetStatus("Syncing guild bots…", "pending") end
        elseif rosterKind == "claimed_end" then
            if TB.SetStatus then TB.SetStatus("Guild bots updated · " .. tostring(rosterData), "ok") end
        elseif rosterKind == "error" then
            local message = rosterData and rosterData.message or "Roster request failed."
            if TB.SetStatus then TB.SetStatus("Roster: " .. message, "warn") end
        end
        TB.lastSystem = msg
        return
    end

    if TB.ParseFeatureMessage and TB.ParseFeatureMessage(msg) then
        TB.lastSystem = msg
        return
    end

    if TB.ParseHireMessage and TB.ParseHireMessage(msg) then
        TB.lastSystem = msg
        return
    end

    if TB.ParseRunMessage then
        local runHandled = TB.ParseRunMessage(msg)
        if runHandled then
            TB.lastSystem = msg
            return
        end
    end

    if TB.ParseLootMessage and TB.ParseLootMessage(msg) then
        TB.lastSystem = msg
        return
    end

    if TB.ParseOrderMessage and TB.ParseOrderMessage(msg) then
        TB.lastSystem = msg
        return
    end

    if TB.ParseDungeonMessage and TB.ParseDungeonMessage(msg) then
        TB.lastSystem = msg
        return
    end

    local actionHandled = TB.ParseActionMessage and TB.ParseActionMessage(msg)
    if actionHandled then
        TB.lastSystem = msg
        return
    end
    do
        local _, _, change = string.find(msg, "^Strategy change '([^']+)' applied")
        if change then
            if TB.NoteActionFeedback and TB.ActionFeedbackKey then
                TB.NoteActionFeedback(TB.ActionFeedbackKey("strategy " .. change), "ok")
            end
            if TB.NoteStrategyChange then TB.NoteStrategyChange(change) end
            if TB.SetStatus then TB.SetStatus(change .. " applied", "ok") end
            if TB.Refresh then TB.Refresh() end
            TB.lastSystem = msg
            return
        end
    end
    if updateServerCommands(msg) then
        if TB.SetStatus then TB.SetStatus(msg, "muted") end
        TB.lastSystem = msg
        return
    end

    do
        local _, _, n, lifecycle, ai, movement, random, owner = string.find(msg, PAT.statusLine)
        if n then
            local enteredWorld = lifecycle == "in world"
            TB.SetState(n, {
                online = true,
                enteredWorld = enteredWorld,
                hasAI = (ai == "1"),
                movement = movement,
                random = (random == "1"),
                lifecycle = lifecycle,
                owner = owner,
            })
            local st = TB.GetState(n)
            if st and st.operation and st.operation.verb == "status" then st.operation = nil end
            if st and not st.operation then
                st.lastError = nil
                if lifecycle == "removing" then st.status = C.STATUS.REMOVING
                elseif lifecycle == "in world" then st.status = C.STATUS.ONLINE
                elseif lifecycle == "starting" then st.status = C.STATUS.STARTING
                else st.status = C.STATUS.UNKNOWN end
            end
            if TB.SetStatus then TB.SetStatus(msg, "ok") end
            if TB.Refresh then TB.Refresh() end
            return
        end
    end

    -- 1) list line (may arrive N times per poll)
    do
        local _, _, n, s, r, a = string.find(msg, PAT.listLine)
        if n then
            TB.ConfirmSeen(n, {
                enteredWorld = (s == "in world"),
                random = (r == "1"),
                hasAI  = (a == "1"),
            })
            if TB.SetStatus then TB.SetStatus(msg, "ok") end
            if TB.Refresh  then TB.Refresh() end
            return -- list lines are exclusive
        end
    end

    if string.find(msg, PAT.noBotsOnline) then
        TB.MarkPollGotAny()
        if TB.SetStatus then TB.SetStatus("No owned bots online.", "muted") end
        if TB.Refresh  then TB.Refresh() end
        return
    end
    if string.find(msg, PAT.statsLine) then
        -- stats alone doesn't prove list window, but counts as activity
        if TB.SetStatus then TB.SetStatus(msg, "muted") end
        return
    end

    -- 2) action replies (optimistic → confirmed / rolled back)
    if string.find(msg, PAT.queued) then
        local _, _, botName = string.find(msg, "Bot (%S+) queued")
        if botName then TB.SetState(botName, { status = C.STATUS.STARTING, online = false }) end
        if TB.SetStatus then TB.SetStatus(msg, "pending") end
        TB.RequestPollSoon(C.POLL_AFTER_ADD); handled = true

    elseif string.find(msg, PAT.summoning) or string.find(msg, PAT.summonStarted) then
        local _, _, botName = string.find(msg, "Summoning (%S+)")
        if not botName then _, _, botName = string.find(msg, PAT.summonStarted) end
        if botName then
            if TB.AcknowledgeOperation then TB.AcknowledgeOperation(botName, "summon") end
            -- Without this a Summon Party batch never hears the success,
            -- times out and summons the same bot again.
            if TB.OnRosterBatchResult then TB.OnRosterBatchResult(botName, "summon", true) end
            local st = TB.GetState and TB.GetState(botName) or nil
            if st then
                st.status = C.STATUS.SUMMONING
                st.summonPendingUntil = ((GetTime and GetTime()) or 0) + (C.SUMMON_SETTLE or 15)
            end
        end
        if TB.SetStatus then TB.SetStatus(msg, "pending") end; handled = true

    elseif string.find(msg, PAT.inviteSent) then
        local name = acknowledgeInviteDispatch(msg)
        if TB.SetStatus then
            local text = name and (name .. ": invite sent; waiting for group join…") or msg
            TB.SetStatus(text, "pending")
        end
        TB.RequestPollSoon(C.POLL_AFTER_CMD); handled = true

    elseif string.find(msg, PAT.inviteReject) then
        markFailure(msg, false, "invite"); handled = true

    elseif string.find(msg, PAT.uninviteSent) then
        acknowledgeAction(msg, "uninvite")
        if TB.SetStatus then TB.SetStatus(msg, "pending") end
        TB.RequestPollSoon(C.POLL_AFTER_CMD); handled = true

    elseif string.find(msg, PAT.willStay) then
        acknowledgeAction(msg, "stay", "stay")
        if TB.NoteActionFeedback then TB.NoteActionFeedback("stay", "ok") end
        if TB.SetStatus then TB.SetStatus(msg, "ok") end; handled = true

    elseif string.find(msg, PAT.nowFollowing) then
        acknowledgeAction(msg, "follow", "follow")
        if TB.NoteActionFeedback then TB.NoteActionFeedback("follow", "ok") end
        if TB.SetStatus then TB.SetStatus(msg, "ok") end; handled = true

    elseif string.find(msg, PAT.nowGuarding) then
        acknowledgeAction(msg, "guard", "guard")
        if TB.NoteActionFeedback then TB.NoteActionFeedback("guard", "ok") end
        if TB.SetStatus then TB.SetStatus(msg, "ok") end; handled = true

    elseif string.find(msg, PAT.nowFree) then
        acknowledgeAction(msg, "free", "free")
        if TB.NoteActionFeedback then TB.NoteActionFeedback("free", "ok") end
        if TB.SetStatus then TB.SetStatus(msg, "ok") end; handled = true

    elseif string.find(msg, PAT.nowAttacking) then
        acknowledgeAction(msg, "attack")
        if TB.NoteActionFeedback then TB.NoteActionFeedback("attack", "ok") end
        if TB.SetStatus then TB.SetStatus(msg, "ok") end; handled = true

    elseif string.find(msg, PAT.nowReady) then
        acknowledgeAction(msg, "ready")
        if TB.NoteActionFeedback then TB.NoteActionFeedback("ready", "ok") end
        if TB.SetStatus then TB.SetStatus(msg, "ok") end; handled = true

    elseif string.find(msg, PAT.formationSet) then
        acknowledgeAction(msg, "formation")
        if TB.NoteActionFeedback and TB.currentFormation then
            TB.NoteActionFeedback("formation " .. TB.currentFormation, "ok")
        end
        if TB.SetStatus then TB.SetStatus(msg, "ok") end; handled = true

    elseif string.find(msg, PAT.pullback) then
        if TB.NoteActionFeedback then TB.NoteActionFeedback("pullback", "ok") end
        if TB.SetStatus then TB.SetStatus(msg, "ok") end; handled = true

    elseif string.find(msg, PAT.forwarded) then
        local name = messageBotName(msg) or lastCommandBotName("command")
        if name and TB.GetState then
            local st = TB.GetState(name)
            if st and st.operation and st.operation.verb == "command" then
                st.status = C.STATUS.COMMANDING
            end
        end
        if TB.NoteActionFeedback and TB.ActionFeedbackKey and TB.lastCommand then
            local key = TB.ActionFeedbackKey(TB.lastCommand)
            if key and (string.sub(key, 1, 6) == "quest:" or string.sub(key, 1, 6) == "equip:") then
                TB.NoteActionFeedback(key, "ok")
            end
        end
        if TB.RecordAIResponse then TB.RecordAIResponse(name, msg, "pending")
        elseif TB.SetStatus then TB.SetStatus(msg, "ok") end
        handled = true

    elseif string.find(msg, PAT.removed) then
        if TB.SetStatus then TB.SetStatus(msg, "pending") end
        TB.RequestPollSoon(C.POLL_AFTER_CMD); handled = true

    elseif string.find(msg, PAT.addFailed) or string.find(msg, PAT.addNotFound) then
        markFailure(msg, true, "add"); handled = true

    elseif string.find(msg, PAT.removeFailed) then
        markFailure(msg, false, "remove"); handled = true

    elseif string.find(msg, PAT.summonFailed) or string.find(msg, PAT.summonNoWorld)
        or string.find(msg, PAT.summonTeleporting) or string.find(msg, PAT.summonTaxi)
        or string.find(msg, PAT.summonFail) or string.find(msg, PAT.alreadySummon)
        or string.find(msg, PAT.summonAssignFailed) or string.find(msg, PAT.summonRestricted)
        or string.find(msg, PAT.summonRefused) then
        markFailure(msg, false, "summon"); handled = true

    elseif string.find(msg, PAT.followFailed) then
        markFailure(msg, false, "follow"); handled = true

    elseif string.find(msg, PAT.stayFailed) then
        markFailure(msg, false, "stay"); handled = true

    elseif string.find(msg, PAT.pullbackNoTarget) or string.find(msg, PAT.pullbackTargetMissing)
        or string.find(msg, PAT.pullbackDead) or string.find(msg, PAT.pullbackCombat)
        or string.find(msg, PAT.pullbackHostile) or string.find(msg, PAT.pullbackNoTank)
        or string.find(msg, PAT.pullbackBusy) or string.find(msg, PAT.pullbackWorld)
        or string.find(msg, PAT.pullbackFailed) or string.find(msg, PAT.pullbackAssignFailed) then
        if TB.NoteActionFeedback then TB.NoteActionFeedback("pullback", "error") end
        if TB.SetStatus then TB.SetStatus(msg, "warn") end; handled = true

    elseif string.find(msg, PAT.noAI) or string.find(msg, PAT.botNotFound)
        or string.find(msg, PAT.unknownCommand) or string.find(msg, PAT.unknownModuleCommand) then
        markFailure(msg, true, nil); handled = true

    elseif string.find(msg, PAT.alreadyOnline) or string.find(msg, PAT.sameAccount) then
        markFailure(msg, true, "add")
        handled = true
    else
        local _, _, subject, code, text = string.find(msg, "^TortoiseBots:%s*([^:]+):%s*refused%s+([^:%s]+):?%s*(.*)$")
        if subject and code then
            subject = TB.Trim(subject)
            text = TB.Trim(text)
            local line = subject .. ": " .. code
            if text ~= "" then line = line .. " — " .. text end
            if TB.SetStatus then TB.SetStatus(line, "warn") end
            if TB.NoteActionFeedback and TB.ActionFeedbackKey then
                local lowerSubject = string.lower(subject)
                local key
                if (lowerSubject == "command" or lowerSubject == "role" or lowerSubject == "autogear"
                    or lowerSubject == "maintenance" or lowerSubject == "strategy"
                    or lowerSubject == "formation" or lowerSubject == "hire" or lowerSubject == "downtime")
                    and TB.lastCommand and TB.lastCommand ~= "" then
                    key = TB.ActionFeedbackKey(TB.lastCommand)
                end
                TB.NoteActionFeedback(key or TB.ActionFeedbackKey(subject) or subject, "error")
            end
            handled = true
        end
    end

    if handled and TB.Refresh then TB.Refresh() end
    TB.lastSystem = msg
end
