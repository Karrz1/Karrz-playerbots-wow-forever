-- TortoiseBotsManager/Core.lua
-- Responsibilities:
--   * UI-preference SavedVariables init + migration
--   * Throttled SendChatMessage queue for ".bot …"
--   * Authoritative roster poll orchestration (.bot roster)
--   * Slash commands (/tbfm primary, /tb /tbot aliases)
--   * Lifecycle (ADDON_LOADED, PLAYER_ENTERING_WORLD)
--
-- Non-responsibilities: roster model (Roster.lua), protocol parsing (Comms.lua), layout (UI.lua).

TortoiseBots = TortoiseBots or {}
local TB = TortoiseBots
local C = TB.C or {} -- from Constants.lua (defensive fallback)

TB.version = (C and C.VERSION) or TB.version or "0.1.0"
TB.ADDON_NAME = "TortoiseBotsForeverManager"
TB.serverVersion = TB.serverVersion or nil

-- Semantic versions read "v1.2.3"; any other build string (an older
-- module's dated build id) has no place in the header and returns nil.
function TB.FormatSemver(version)
    if not version then return nil end
    local _, _, core = string.find(tostring(version), "^[vV]?(%d+%.%d+%.?%d*[%w%.%-]*)$")
    if core then return "v" .. core end
    return nil
end

-- Header: the addon version once, in the title; the line under it carries
-- the credit and, when the server module reports a semantic version, that.
function TB.RefreshVersionLine()
    local addonVersion = TB.version or "?"
    local moduleVersion = TB.FormatSemver(TB.serverVersion)
    local text = "by " .. (TB.C.AUTHOR or "Sagiroth")
    if moduleVersion then
        text = text .. "  ·  server module " .. moduleVersion
    elseif TB.serverVersion then
        text = text .. "  ·  server module connected"
    end
    local problem = TB.CompatProblem()
    if problem == "addon" then
        text = text .. "  ·  |cffff9933addon outdated|r"
    elseif problem == "module" then
        text = text .. "  ·  |cffff9933server module outdated|r"
    elseif TB.IsNewerVersion(TB.latestAddon, TB.version) then
        text = text .. "  ·  |cffff9933addon update v" .. TB.latestAddon .. "|r"
    end
    if TB.IsNewerVersion(TB.latestModule, TB.serverVersion) then
        text = text .. "  ·  |cffff9933bots update v" .. TB.latestModule .. "|r"
    end
    if TB.versionLine and TB.versionLine.SetText then
        TB.versionLine:SetText(text)
    end
    if TB.versionTitle and TB.versionTitle.SetText then
        TB.versionTitle:SetText("|cffd8a657Tortoise|r|cff4ecb5aBots|r |cfffff2ccForever Manager|r  |cff8c8270v"
            .. tostring(addonVersion) .. "|r")
    end
end

-- True when both are "1.2.3"-style versions and latest is newer.
function TB.IsNewerVersion(latest, running)
    local _, _, a1, a2, a3 = string.find(tostring(latest or ""), "^[vV]?(%d+)%.(%d+)%.(%d+)$")
    local _, _, b1, b2, b3 = string.find(tostring(running or ""), "^[vV]?(%d+)%.(%d+)%.(%d+)$")
    if not a1 or not b1 then return false end
    a1, a2, a3 = tonumber(a1), tonumber(a2), tonumber(a3)
    b1, b2, b3 = tonumber(b1), tonumber(b2), tonumber(b3)
    if a1 ~= b1 then return a1 > b1 end
    if a2 ~= b2 then return a2 > b2 end
    return a3 > b3
end

-- "addon" when this addon is too old for the server module, "module" when
-- the module is too old for this addon, nil when they fit or are unknown.
function TB.CompatProblem()
    if not TB.serverVersion then return nil end
    if (TB.serverMinAddonProtocol or 0) > ((C and C.PROTOCOL) or 0) then return "addon" end
    if (TB.serverProtocol or 0) < ((C and C.MIN_MODULE_PROTOCOL) or 0) then return "module" end
    return nil
end

-- One popup per session for a mismatch or a newer addon release. "Don't
-- show again" lets a player keep an older addon or module on purpose: no
-- popup until the versions change. OK only closes it. The header note stays
-- either way.
function TB.CheckCompat()
    local problem = TB.CompatProblem()
    if not problem and TB.IsNewerVersion(TB.latestAddon, TB.version) then problem = "update" end
    if not problem or TB._compatShown then return false end
    local moduleText = TB.FormatSemver(TB.serverVersion) or tostring(TB.serverVersion)
    local key = problem .. ":" .. tostring(TB.version) .. ":" .. tostring(TB.serverVersion)
        .. ":" .. tostring(TB.latestAddon)
    if TortoiseBotsDB and TortoiseBotsDB.compatDismissed == key then return false end
    TB._compatShown = true
    local text
    if problem == "addon" then
        text = "TortoiseBotsManager v" .. tostring(TB.version) .. " is too old for the bots on this server (module "
            .. moduleText .. ").\n\nPlease update the addon:\n" .. ((C and C.SOURCE_URL) or "")
    elseif problem == "update" then
        text = "A newer TortoiseBotsManager is available: v" .. TB.latestAddon .. " (you have v"
            .. tostring(TB.version) .. ").\n\n" .. ((C and C.SOURCE_URL) or "")
    else
        text = "The bots on this server (module " .. moduleText .. ") are too old for TortoiseBotsManager v"
            .. tostring(TB.version) .. ".\n\nPlease update TortoiseBots on the server."
    end
    if StaticPopupDialogs and StaticPopup_Show then
        StaticPopupDialogs["TORTOISEBOTSMANAGER_COMPAT"] = {
            text = text,
            button1 = "Don't show again",
            button2 = "OK",
            OnAccept = function()
                if TortoiseBotsDB then TortoiseBotsDB.compatDismissed = key end
            end,
            timeout = 0,
            whileDead = 1,
            hideOnEscape = 1,
        }
        StaticPopup_Show("TORTOISEBOTSMANAGER_COMPAT")
    end
    return true
end

-- ── SavedVariables (UI preferences only) ─────────────────────────────────────
local function initDB()
    if not TortoiseBotsDB then TortoiseBotsDB = {} end
    local db = TortoiseBotsDB

    -- Roster ownership is durable on the server now.  Drop old local roster
    -- shapes so they cannot accidentally become authoritative after reload.
    db.roster = nil
    db.rosterList = nil

    -- C may be nil if Constants.lua failed to load; use hard defaults.
    local defMinimap = (C and C.MINIMAP_DEFAULT) or { x = 52, y = 52 }
    if type(db.minimap) ~= "table" then db.minimap = {} end
    if db.minimap.x == nil then db.minimap.x = defMinimap.x end
    if db.minimap.y == nil then db.minimap.y = defMinimap.y end
    if type(db.frame) ~= "table" then db.frame = {} end
    if not db.frame.point then db.frame.point = "CENTER" end
    if not db.frame.rpoint then db.frame.rpoint = "CENTER" end
    if db.frame.x == nil then db.frame.x = 0 end
    if db.frame.y == nil then db.frame.y = 15 end
    if db.minimapShown == nil then db.minimapShown = true end
    if db.miniLocked == nil then db.miniLocked = false end
    if type(db.windowScale) == "number" then db.windowScale = TB.ClampWindowScale and TB.ClampWindowScale(db.windowScale) or db.windowScale end
    if type(db.pollInterval) ~= "number" then db.pollInterval = (C and C.POLL_PANEL_IV) or 8 end
    if db.pollInterval and TB.ClampPollInterval then db.pollInterval = TB.ClampPollInterval(db.pollInterval) end
    -- Adjustable pull timers (seconds, 0-60): DPS delay before pull, join
    -- delay before pullback. Sent as "pull <n>" / "pullback <n>" only when
    -- the server advertises the pull-seconds capability; older servers get
    -- the plain intents. Clamped on load so stale values cannot escape.
    if type(db.pullDelay) ~= "number" then db.pullDelay = (C and C.PULL_DELAY_DEFAULT) or 10 end
    if type(db.pullbackDelay) ~= "number" then db.pullbackDelay = (C and C.PULLBACK_DELAY_DEFAULT) or 3 end
    db.pullDelay = TB.ClampPullSeconds(db.pullDelay)
    db.pullbackDelay = TB.ClampPullSeconds(db.pullbackDelay)
    if type(db.botRoles) ~= "table" then db.botRoles = {} end
    db.positions = nil
    if type(db.raidSetups) ~= "table" then db.raidSetups = {} end
    if db.activeTab ~= "actions" and db.activeTab ~= "party" and db.activeTab ~= "roster"
        and db.activeTab ~= "raid" and db.activeTab ~= "camp" and db.activeTab ~= "log"
        and db.activeTab ~= "guild" and db.activeTab ~= "loot"
        and db.activeTab ~= "armory" and db.activeTab ~= "hire" and db.activeTab ~= "dungeon" then
        db.activeTab = "actions"
    end
end

-- The server still consumes normal chat commands on this client version.
-- Hide transport echoes and machine-readable TBM payloads.  Tortoise clients
-- may omit ChatFrame_AddMessageEventFilter, so also guard the legacy global
-- ChatFrame_OnEvent dispatcher when it exists; critical non-TBM errors stay
-- visible.
local function parseBotLifecycleMessage(message)
    if not message or type(message) ~= "string" then return nil end
    local _, _, b, m = string.find(message, "^Bot%s+(%S+)%s+queued for login;%s*it will follow%s+(%S+)%s+after entering the world%.?")
    if b and m then
        return b .. " queued for login (following " .. m .. ")"
    end
    local _, _, b2 = string.find(message, "^Bot%s+(%S+)%s+logout requested;%s*durable ownership was retained%.?")
    if b2 then
        return b2 .. " logout requested"
    end
    local _, _, b3 = string.find(message, "^Summoning%s+(%S+)%s+to a safe position near you %(3s%);%s*it will follow on arrival%.?")
    if b3 then
        return "Summoning " .. b3 .. " to your position (3s)"
    end
    local _, _, t = string.find(message, "^Pullback requested:%s*tank%s+(%S+)%s+is using its native pull strategy%.?")
    if t then
        return "Pullback requested for tank " .. t
    end
    local _, _, bo = string.find(message, "^Character%s+'([^']+)'%s+is already online")
    if bo then
        return "Character '" .. bo .. "' is already online"
    end
    local _, _, bow = string.find(message, "^Character%s+'([^']+)'%s+is already owned")
    if bow then
        return "Character '" .. bow .. "' is already owned"
    end
    local _, _, f = string.find(message, "^Failed to add bot%s+(%S+)")
    if f then
        return "Failed to add bot " .. f
    end
    local _, _, fs = string.find(message, "^Failed to summon bot%s+'([^']+)'")
    if fs then
        return "Failed to summon bot '" .. fs .. "'"
    end
    local _, _, bnf = string.find(message, "^Bot%s+'([^']+)'%s+not found or not online")
    if bnf then
        return "Bot '" .. bnf .. "' not found or not online"
    end
    local _, _, bd = string.find(message, "^Bot%s+'([^']+)'%s+is dead")
    if bd then
        return "Bot '" .. bd .. "' is dead"
    end
    local _, _, bc = string.find(message, "^Bot%s+'([^']+)'%s+is in combat")
    if bc then
        return "Bot '" .. bc .. "' is in combat"
    end
    return nil
end

function TB.LogMessage(cleanMsg, rawMsg)
    local timeStr = (date and date("%H:%M:%S")) or (os and os.date and os.date("%H:%M:%S")) or "00:00:00"
    TortoiseBotsDB = TortoiseBotsDB or {}
    TortoiseBotsDB.logHistory = TortoiseBotsDB.logHistory or {}
    table.insert(TortoiseBotsDB.logHistory, {
        time = timeStr,
        msg = cleanMsg,
        raw = rawMsg or cleanMsg,
    })
    if #TortoiseBotsDB.logHistory > 150 then
        table.remove(TortoiseBotsDB.logHistory, 1)
    end
    if TB.RefreshLogView then
        TB.RefreshLogView()
    end
end

function TB.GetLogHistory()
    TortoiseBotsDB = TortoiseBotsDB or {}
    TortoiseBotsDB.logHistory = TortoiseBotsDB.logHistory or {}
    return TortoiseBotsDB.logHistory
end

function TB.ClearLogHistory()
    TortoiseBotsDB = TortoiseBotsDB or {}
    TortoiseBotsDB.logHistory = {}
end

local function isBotCommandMessage(message, event, sender)
    if not message then return false end
    if TB.Forever and not TB.Forever.Native() and TB.Forever.ShouldHideChatMessage then
        if TB.Forever.ShouldHideChatMessage(event, message, sender) then
            return true
        end
    end
    if string.find(message, "^%.bot$") or string.find(message, "^%.bot%s") or string.find(message, "^TBM:") then
        return true
    end
    -- The run window reads these replies itself (plan list, run mode, raid layout).
    if string.find(message, "^Dungeon plans:") or string.find(message, "^Run mode:")
        or string.find(message, "^Server features:") or string.find(message, "^Config: %d+ keys match")
        or string.find(message, "^Run plan here:") or string.find(message, "^Raid layout:")
        or string.find(message, "^Raid: ")
        or string.find(message, "^TortoiseBots: dungeon list:")
        or string.find(message, "^TortoiseBots: dungeon: ok %d+ dungeons?%s*$") then
        return true
    end
    if string.find(message, "^Bot commands:") then
        local now = (GetTime and GetTime()) or 0
        if now - (TB._lastEnabledPrint or 0) > 1 then
            TB._lastEnabledPrint = now
            if DEFAULT_CHAT_FRAME and DEFAULT_CHAT_FRAME.AddMessage then
                DEFAULT_CHAT_FRAME:AddMessage("|cffd8a657TortoiseBots:|r |cff20ff20Enabled|r")
            end
        end
        return true
    end
    local cleanMsg = parseBotLifecycleMessage(message)
    if cleanMsg then
        TB.LogMessage(cleanMsg, message)
        return true
    end
    return false
end

local CHAT_FILTER_EVENTS = {
    CHAT_MSG_SYSTEM = true,
    CHAT_MSG_SAY = true,
    CHAT_MSG_YELL = true,
    CHAT_MSG_PARTY = true,
    CHAT_MSG_RAID = true,
    CHAT_MSG_RAID_LEADER = true,
    CHAT_MSG_CHANNEL = true,
    CHAT_MSG_WHISPER = true,
    CHAT_MSG_WHISPER_INFORM = true,
}

local function installBotCommandChatFilter()
    if TB._chatFilterInstalled then return end
    local installed = false
    local function filter(_, event, message, sender)
        if isBotCommandMessage(message, event, sender) then return true end
    end
    if ChatFrame_AddMessageEventFilter then
        for eventName in pairs(CHAT_FILTER_EVENTS) do
            ChatFrame_AddMessageEventFilter(eventName, filter)
        end
        installed = true
    end
    TB._chatFilterInstalled = installed
end

-- ── Throttled send queue ────────────────────────────────────────────────────
local sendQueue = {} -- { {cmd, at} }
local lastSend = 0
local capabilitiesRequested = false
local rosterBatchQueue = {}
local activeRosterBatch = nil
local rosterBatchFrame
local rosterBatchId = 0

function TB.CanSend()
    local now = (GetTime and GetTime()) or 0
    local delay = (C and C.SEND_DELAY) or 0.35
    return (now - (lastSend or 0)) >= delay
end

-- The 1.60 client blocks SendChatMessage from addon code in combat/BGs; calling
-- it from the throttle queue taints the UI and prints ADDON_ACTION_BLOCKED
-- UNKNOWN(). The addon channel is safe; the chat/native fallback waits.
function TB.ChatBlocked()
    if InCombatLockdown and InCombatLockdown() then return true end
    if UnitAffectingCombat and UnitAffectingCombat("player") then return true end
    return false
end

local queueFrame -- lazy

local function addonTransportReady()
    local channel = TB.AddonCommandChannel and TB.AddonCommandChannel()
    if not channel then return false end
    if channel == "WHISPER" then
        return TB.AddonCommandTarget and TB.AddonCommandTarget() ~= nil
    end
    return true
end

local function ensureQueueFrame()
    if queueFrame then return end
    queueFrame = CreateFrame("Frame", "TortoiseBotsManagerQueueFrame", nil, BackdropTemplateMixin and "BackdropTemplate" or nil)
    queueFrame:SetScript("OnUpdate", function(self, elapsed)
        if #sendQueue == 0 then return end
        if not TB.CanSend() then return end
        if not addonTransportReady() and TB.ChatBlocked() then return end
        local item = table.remove(sendQueue, 1)
        if item and item.cmd then
            local opts = item.opts or {}
            opts.queued = nil
            local sent = TB.SendBotCommand(item.cmd, opts)
            if not sent and not opts.queued then
                local key = TB.ActionFeedbackKey and TB.ActionFeedbackKey(item.cmd)
                if key then
                    if TB.NoteActionFeedback then TB.NoteActionFeedback(key, "error") end
                    if TB.OnActionFeedbackTimeout then TB.OnActionFeedbackTimeout(key) end
                end
            end
        end
    end)
end

local function queueSend(cmd, opts)
    opts = opts or {}
    opts.queued = true
    table.insert(sendQueue, {
        cmd = cmd, opts = opts, at = (GetTime and GetTime()) or 0,
    })
    if TB.OnCommandQueued then TB.OnCommandQueued(cmd, opts) end
    ensureQueueFrame()
end

function TB.TracePrint(text)
    if DEFAULT_CHAT_FRAME then DEFAULT_CHAT_FRAME:AddMessage("|cff9aa0a6TBM " .. text .. "|r") end
end

function TB.SendBotCommand(cmd, opts)
    opts = opts or {}
    cmd = TB.Trim(cmd or "")
    if cmd == "" then return false end

    -- Hybrid transport: native commands continue below; the `.tb` bridge is
    -- only for explicit GMs; everything else explains why it cannot be sent.
    local F = TB.Forever
    if F and not (TB.fake and TB.fake.enabled) then
        local route = F.Route and F.Route(cmd)
        if not route then
            if F.Native(cmd) or (F.Native() and (not F.Translate or not F.Translate(cmd))) then
                route = "native"
            elseif F.Available(cmd) and F.Translate and F.Translate(cmd) then
                route = "bridge"
            elseif F.HandshakeReady and not F.HandshakeReady() then
                route = "waiting"
            else
                route = "grey"
            end
        end
        if route == "bridge" then
            local sent = F.Send(cmd)
            if sent then
                TB.lastCommand = cmd
                if TB.OnCommandSent then TB.OnCommandSent(cmd, opts) end
            end
            return sent
        elseif route == "waiting" then
            if TB.SetStatus then
                TB.SetStatus((F and F.WAIT_TEXT) or "Waiting for server…", "pending")
            end
            return false
        elseif route ~= "native" then
            if TB.SetStatus then
                TB.SetStatus((F and F.UNSUPPORTED_TEXT) or "Not supported by this server", "warn")
            end
            return false
        end
    end

    local full = ".bot " .. cmd
    local channel = TB.AddonCommandChannel and TB.AddonCommandChannel()
    local target = nil
    if channel == "WHISPER" then
        target = TB.AddonCommandTarget and TB.AddonCommandTarget() or UnitName and UnitName("player") or nil
        if not target then channel = nil end
    end
    if TB.trace then TB.TracePrint("> " .. cmd .. "   [" .. (channel or "chat") .. (TB.CanSend() and "" or ", queued") .. "]") end
    if TB.CanSend() then
        local player = UnitName and UnitName("player") or nil
        local ok = true
        if TB.fake and TB.fake.enabled and TB.FakeServerSend then
            -- Offline test mode: answer locally, nothing leaves the client.
            lastSend = (GetTime and GetTime()) or 0
            TB.FakeServerSend(cmd)
        elseif channel then
            local prefix = (C and C.ADDON_PREFIX) or "TBM"
            ok = TB.SendAddonMessageCompat(prefix, cmd, channel, target)
            if ok then lastSend = (GetTime and GetTime()) or 0 end
        else
            if TB.ChatBlocked() then
                queueSend(cmd, opts)
                if TB.SetStatus then TB.SetStatus("Chat transport is blocked in combat; queued.", "pending") end
                return false
            end
            local send = (C_ChatInfo and C_ChatInfo.SendChatMessage) or SendChatMessage
            ok = (send and player and pcall(send, full, "WHISPER", nil, player)) and true or false
            if ok then lastSend = (GetTime and GetTime()) or 0 end
            if not ok and TB.SetStatus then
                TB.SetStatus("Could not send: type " .. full .. " in chat.", "warn")
            end
        end
        if not ok then return false end
        TB.lastCommand   = cmd
        TB.lastCommandAt = lastSend
        if TB.OnCommandSent then TB.OnCommandSent(cmd, opts) end
        if opts.rosterBatch and TB.OnRosterBatchCommandSent then
            TB.OnRosterBatchCommandSent(cmd)
        end
        local verb = string.lower(string.gsub(cmd, "%s+.*", ""))
        if verb == "roster" or verb == "list" then
            TB._lastPoll = lastSend
            if TB.OnListCommandSent then TB.OnListCommandSent(verb) end
        end
        return true
    else
        queueSend(cmd, opts)
        return false
    end
end

-- Roster lifecycle batches are serialized at the server-response boundary.
-- The generic transport queue still handles chat throttling, but a second
-- invite is not released until the first invite has been accepted or rejected.
local function rosterBatchNow()
    return (GetTime and GetTime()) or 0
end

local startRosterBatch

local function finishRosterBatch(batch)
    if activeRosterBatch ~= batch then return end
    activeRosterBatch = nil
    if rosterBatchFrame and rosterBatchFrame.Hide then rosterBatchFrame:Hide() end
    local total = #batch.names
    local completed = batch.succeeded or 0
    local failed = batch.failed or 0
    if TB.SetStatus then
        local kind = failed > 0 and "warn" or "ok"
        local outcome = batch.verb == "invite" and "joined" or "acknowledged"
        TB.SetStatus(batch.verb .. " complete · " .. completed .. "/" .. total .. " " .. outcome, kind)
    end
    local nextBatch = table.remove(rosterBatchQueue, 1)
    if nextBatch then startRosterBatch(nextBatch) end
end

local function rosterBatchTimeout()
    local batch = activeRosterBatch
    if not batch or not batch.sentAt then return end
    local timeout = (C and C.ACTION_TIMEOUT) or 8
    if batch.verb == "invite" and batch.inviteDispatched then
        timeout = (C and C.INVITE_ACCEPT_TIMEOUT) or 20
    end
    if rosterBatchNow() - batch.sentAt < timeout then return end

    local name = batch.names[batch.index]
    if not name then return end
    local message = name .. " " .. batch.verb .. " timed out."
    if batch.verb == "invite" and batch.inviteDispatched then
        if TB.CompleteOperation then
            TB.CompleteOperation(name, batch.verb, false, message)
        end
        if TB.OnRosterBatchResult then
            TB.OnRosterBatchResult(name, batch.verb, false, message)
        end
    -- A repeated summon pulls the bot back even when only the reply was
    -- lost, so summon never retries on its own.
    elseif batch.verb ~= "summon" and (batch.attempts or 0) < 2 then
        batch.sentAt = nil
        if TB.AcknowledgeOperation then TB.AcknowledgeOperation(name, batch.verb) end
        if TB.BeginOperation then TB.BeginOperation(name, batch.verb, true) end
        if TB.SetStatus then TB.SetStatus("Retrying " .. batch.verb .. " for " .. name .. "…", "pending") end
        TB.SendBotCommand(batch.command, { rosterBatch = true })
    else
        if TB.CompleteOperation then
            TB.CompleteOperation(name, batch.verb, false, message)
        end
        if TB.OnRosterBatchResult then
            TB.OnRosterBatchResult(name, batch.verb, false, message)
        end
    end
end

local function ensureRosterBatchFrame()
    if rosterBatchFrame then return end
    rosterBatchFrame = CreateFrame("Frame", "TortoiseBotsManagerRosterBatchFrame", nil, BackdropTemplateMixin and "BackdropTemplate" or nil)
    rosterBatchFrame:SetScript("OnUpdate", function(self, elapsed)
        rosterBatchTimeout()
    end)
end

startRosterBatch = function(batch)
    activeRosterBatch = batch
    batch.index = 1
    batch.attempts = 0
    batch.succeeded = 0
    batch.failed = 0

    local timeout = (batch.verb == "invite" and (C and C.INVITE_ACCEPT_TIMEOUT))
        or (C and C.ACTION_TIMEOUT) or 8
    local batchDeadline = rosterBatchNow() + timeout * (#batch.names * 2 + 1)
    for _, name in ipairs(batch.names) do
        if TB.BeginOperation then TB.BeginOperation(name, batch.verb, true) end
        local st = TB.GetState and TB.GetState(name) or nil
        if st and st.operation then st.operation.deadline = batchDeadline end
    end

    ensureRosterBatchFrame()
    if rosterBatchFrame.Show then rosterBatchFrame:Show() end
    batch.command = TB.BuildCommand(batch.verb, batch.names[batch.index])
    TB.SendBotCommand(batch.command, { rosterBatch = true })
end

function TB.IsRosterBatchActive(verb)
    verb = verb and string.lower(TB.Trim(verb)) or nil
    if activeRosterBatch and (not verb or activeRosterBatch.verb == verb) then return true end
    for _, batch in ipairs(rosterBatchQueue) do
        if not verb or batch.verb == verb then return true end
    end
    return false
end

function TB.QueueRosterBatch(verb, names)
    verb = string.lower(TB.Trim(verb or ""))
    if verb == "" or type(names) ~= "table" then return false end
    local clean, seen = {}, {}
    for _, name in ipairs(names) do
        name = TB.NormalizeName and TB.NormalizeName(name or "") or name
        if name and name ~= "" and not seen[name] then
            seen[name] = true
            table.insert(clean, name)
        end
    end
    if #clean == 0 then return false end
    -- Clicking Summon Party again while one runs would summon everyone twice.
    if verb == "summon" and TB.IsRosterBatchActive("summon") then
        if TB.SetStatus then TB.SetStatus("Summon already running.", "muted") end
        return false
    end

    rosterBatchId = rosterBatchId + 1
    local batch = { id = rosterBatchId, verb = verb, names = clean }
    table.insert(rosterBatchQueue, batch)
    if not activeRosterBatch then
        startRosterBatch(table.remove(rosterBatchQueue, 1))
    elseif TB.SetStatus then
        TB.SetStatus(verb .. " queued · " .. #clean .. " bots", "pending")
    end
    return true
end

function TB.OnRosterBatchCommandSent(cmd)
    local batch = activeRosterBatch
    if not batch or batch.command ~= cmd then return false end
    batch.sentAt = rosterBatchNow()
    batch.inviteDispatched = nil
    batch.attempts = (batch.attempts or 0) + 1
    return true
end

function TB.OnRosterBatchInviteDispatched(name)
    local batch = activeRosterBatch
    name = TB.NormalizeName and TB.NormalizeName(name or "") or name
    if not batch or not batch.sentAt or batch.verb ~= "invite"
        or batch.names[batch.index] ~= name then
        return false
    end
    batch.inviteDispatched = true
    batch.sentAt = rosterBatchNow()
    return true
end

function TB.OnRosterBatchInviteJoined(name)
    if not TB.OnRosterBatchResult then return false end
    return TB.OnRosterBatchResult(name, "invite", true)
end

function TB.OnRosterBatchResult(name, verb, success)
    local batch = activeRosterBatch
    name = TB.NormalizeName and TB.NormalizeName(name or "") or name
    verb = string.lower(TB.Trim(verb or ""))
    if not batch or not batch.sentAt or batch.verb ~= verb
        or batch.names[batch.index] ~= name then
        return false
    end

    batch.sentAt = nil
    if success then batch.succeeded = batch.succeeded + 1
    else batch.failed = batch.failed + 1 end
    batch.index = batch.index + 1
    batch.attempts = 0

    local nextName = batch.names[batch.index]
    if not nextName then
        finishRosterBatch(batch)
        return true
    end
    batch.command = TB.BuildCommand(batch.verb, nextName)
    TB.SendBotCommand(batch.command, { rosterBatch = true })
    return true
end

-- One gameplay intent is one server request.  Roster selection never enters
-- this path; the server resolves dynamic scope from the normal WoW target.
function TB.SendActionIntent(intent, opts)
    intent = TB.Trim(intent or "")
    if intent == "" then return false end
    -- A player order pauses a running dungeon run: say so before it lands.
    local pausedWarn = TB.WarnRunPause and TB.WarnRunPause() or false
    opts = opts or {}
    if pausedWarn then opts.keepStatus = true end
    return TB.SendBotCommand("action " .. intent, opts)
end

-- Pull timers: clamp to 0-60 whole seconds, then append only when the server
-- advertised pull-seconds. Old servers (no CAPS line) get the plain intent.
function TB.ClampPullSeconds(value)
    local n = tonumber(value) or 0
    n = math.floor(n + 0.5)
    if n < 0 then n = 0 end
    if n > 60 then n = 60 end
    return n
end

function TB.PullIntent(kind)
    local db = TortoiseBotsDB or {}
    local raw = (kind == "pullback") and db.pullbackDelay or db.pullDelay
    if TB.HasServerCapability and TB.HasServerCapability("pull-seconds") then
        return kind .. " " .. TB.ClampPullSeconds(raw)
    end
    return kind
end

function TB.SetFormation(formationId)
    formationId = TB.Trim(formationId or "default")
    TB.currentFormation = formationId
    local scope, botName = "party", nil
    if TB.GetTargetScope then
        scope, botName = TB.GetTargetScope()
    end
    if botName then
        TB.SendBotCommand("formation " .. botName .. " " .. formationId)
    else
        TB.SendBotCommand("formation " .. formationId)
    end
    if TB.UpdateFormationPills then TB.UpdateFormationPills() end
end
function TB.SetStance(stanceId)
    stanceId = TB.Trim(stanceId or "near")
    TB.currentStance = stanceId
    TB.SendActionIntent("stance " .. stanceId)
    if TB.UpdateStancePills then TB.UpdateStancePills() end
end

function TB.UpdateStancePills()
    local pills = TB.stancePills
    if not pills then return end
    local active = TB.currentStance
    for id, btn in pairs(pills) do
        if btn and btn.SetActive then
            btn:SetActive(active ~= nil and id == active)
        end
    end
end

-- Camp chores with non-action verbs. Strategy, totem and downtime sends keep
-- the exact server wire (.bot strategy / .bot totem party drop / .bot downtime).
function TB.SendStrategyCommand(change)
    change = TB.Trim(change or "")
    if change == "" then return false end
    return TB.SendStrategy and TB.SendStrategy(change) or TB.SendBotCommand("strategy " .. change)
end

function TB.SendTotemDrop()
    return TB.SendBotCommand("totem party drop")
end

function TB.SendDowntime()
    if TB.HasServerCapability and not TB.HasServerCapability("downtime") then
        if TB.SetStatus then
            local F = TB.Forever
            local text = (F and not F.HandshakeReady() and (F.WAIT_TEXT or "Waiting for server…"))
                or (F and F.UNSUPPORTED_TEXT) or "Not supported by this server"
            TB.SetStatus(text, "warn")
        end
        return false
    end
    return TB.SendBotCommand("downtime")
end

function TB.SendGrindToggle()
    if TB.GetGrindState and TB.GetGrindState() == "on" then
        return TB.SendStrategyCommand("-grind")
    end
    return TB.SendStrategyCommand("+grind")
end

function TB.SendReadyCheck()
    if type(DoReadyCheck) == "function" then DoReadyCheck() end
    return TB.SendActionIntent("ready")
end

-- ── Raid ready sequence ──────────────────────────────────────────────────────
-- Runs for the player's own bots:
--   1) invite online ungrouped owned bots (skips if none / unavailable)
--   2) convert party to raid when leader and >= 1 bot (never if not leader)
--   3) summon grouped owned bots that are far away / on another map
--   4) apply raid bind (when server advertises raid-layout) or formation
--   5) wait for accepted summons to settle, then run ready check
local raidReadyRun = nil
local raidReadyFrame = nil
local raidReadySeq = 0

local function raidReadyNow()
    return (GetTime and GetTime()) or 0
end

local function raidReadyFeedback(state)
    if TB.NoteActionFeedback then TB.NoteActionFeedback("raid ready", state) end
end

local function keepRaidReadyFeedbackAlive()
    if raidReadyRun and TB.actionFeedback and TB.actionFeedback["raid ready"] then
        TB.actionFeedback["raid ready"].untilAt = raidReadyNow() + ((C and C.ACTION_TIMEOUT) or 8)
    end
end

local function groupUnitMap()
    local map = {}
    local raidCount = TB.RaidCount and TB.RaidCount() or 0
    if raidCount > 0 then
        for i = 1, raidCount do
            local unit = "raid" .. i
            local uname = UnitName and UnitName(unit)
            if TB.PlainString then uname = TB.PlainString(uname) end
            local norm = uname and TB.NormalizeName and TB.NormalizeName(uname) or uname
            if norm then map[norm] = unit end
        end
    else
        local partyCount = TB.PartyCount and TB.PartyCount() or 0
        for i = 1, partyCount do
            local unit = "party" .. i
            local uname = UnitName and UnitName(unit)
            if TB.PlainString then uname = TB.PlainString(uname) end
            local norm = uname and TB.NormalizeName and TB.NormalizeName(uname) or uname
            if norm then map[norm] = unit end
        end
    end
    return map
end

local function playerZoneName()
    local z = (GetRealZoneText and GetRealZoneText()) or (GetZoneText and GetZoneText()) or nil
    if TB.PlainString then z = TB.PlainString(z) end
    if z == "" then return nil end
    return z
end

function TB.IsRaidReadyBotNear(name, unit, st, zone)
    if unit and UnitExists and UnitExists(unit) then
        if TB.IsUnitVisible and not TB.IsUnitVisible(unit) then
            return false
        end
        if CheckInteractDistance and not CheckInteractDistance(unit, 4) then
            return false
        end
        if not CheckInteractDistance and not _G.UnitIsVisible
            and st and st.location and zone and zone ~= "" then
            return string.lower(st.location) == string.lower(zone)
        end
        return true
    end
    if st and st.location and zone and zone ~= "" then
        return string.lower(st.location) == string.lower(zone)
    end
    return false
end

local function ownedBotsList()
    if TB.GetOwnedBots then return TB.GetOwnedBots() end
    return TB.GetDisplayRows and TB.GetDisplayRows("") or {}
end

local function ownedGroupedBots(units)
    local out = {}
    local seen = {}
    for _, bot in ipairs(ownedBotsList()) do
        if bot.name and (bot.inGroup or (TB.IsInGroup and TB.IsInGroup(bot.name))) then
            table.insert(out, bot)
            seen[bot.name] = true
        end
    end
    if #out == 0 and not (TB.HasRosterSnapshot and TB.HasRosterSnapshot()) then
        local names = {}
        for name in pairs(units or {}) do
            local isBot = (TB.GetBotState and TB.GetBotState(name)) or (TB.GetState and TB.GetState(name))
            if isBot and not seen[name] then table.insert(names, name) end
        end
        table.sort(names)
        for _, name in ipairs(names) do
            local st = TB.GetState and TB.GetState(name) or nil
            table.insert(out, { name = name, st = st, classId = st and st.classId })
        end
    end
    return out
end

local function inviteEligibleOwnedBots()
    local raidCount = TB.RaidCount and TB.RaidCount() or 0
    local groupSize = raidCount
    if groupSize == 0 then
        local partyCount = TB.PartyCount and TB.PartyCount() or 0
        groupSize = partyCount > 0 and (partyCount + 1) or 1
    end
    local free = 40 - groupSize
    if free <= 0 then return {} end
    local out = {}
    for _, bot in ipairs(ownedBotsList()) do
        if #out >= free then break end
        if bot.name and TB.IsRosterActionEligible and TB.IsRosterActionEligible(bot.name, "invite") then
            table.insert(out, bot.name)
        end
    end
    return out
end

local function findRaidLeadTank(grouped)
    if TB.GetTargetScope then
        local _, targetBot = TB.GetTargetScope()
        if targetBot then
            for _, bot in ipairs(grouped) do
                if bot.name == targetBot then return targetBot end
            end
        end
    end
    for _, bot in ipairs(grouped) do
        local role = TB.Roles and TB.Roles.GetBotRole and TB.Roles.GetBotRole(bot.name, bot.classId)
        if role == "tank" then return bot.name end
        local armory = TB.GetArmory and TB.GetArmory(bot.name)
        if armory and armory.role == "tank" then return bot.name end
    end
    return nil
end

local function finishRaidReady(statusText, statusKind, feedbackState)
    raidReadyRun = nil
    if raidReadyFrame and raidReadyFrame.Hide then raidReadyFrame:Hide() end
    raidReadyFeedback(feedbackState or "ok")
    if statusText and TB.SetStatus then TB.SetStatus(statusText, statusKind or "ok") end
    if TB.RefreshMiniBar then TB.RefreshMiniBar() end
end

function TB.RaidReadyAvailable()
    local F = TB.Forever
    if not F then return true end
    if F.Native() then return true end
    if F.Available("invite Alpha") then return true end
    if F.Available("summon Alpha") then return true end
    if F.Available("formation default") then return true end
    if F.Available("action ready") then return true end
    if TB.HasServerCapability and (TB.HasServerCapability("raid-layout") or TB.HasServerCapability("raid-bind"))
        and F.Available("commander bind Alpha raid") then
        return true
    end
    return false
end

function TB.IsRaidReadyActive()
    return raidReadyRun ~= nil
end

function TB.CancelRaidReady(silent)
    if not raidReadyRun then return false end
    raidReadyRun = nil
    if raidReadyFrame and raidReadyFrame.Hide then raidReadyFrame:Hide() end
    raidReadyFeedback("clear")
    if not silent and TB.SetStatus then
        TB.SetStatus("Raid ready cancelled.", "muted")
    end
    if TB.RefreshMiniBar then TB.RefreshMiniBar() end
    return true
end

local function stepAvailable(cmd)
    local F = TB.Forever
    return not F or F.Available(cmd)
end

local function advanceRaidReady()
    local run = raidReadyRun
    if not run then
        if raidReadyFrame and raidReadyFrame.Hide then raidReadyFrame:Hide() end
        return
    end
    local now = raidReadyNow()
    keepRaidReadyFeedbackAlive()

    if run.phase == "invite" then
        local names = inviteEligibleOwnedBots()
        if stepAvailable("invite Alpha") and #names > 0 then
            if TB.IsRosterBatchActive and TB.IsRosterBatchActive("invite") then
                run.phase = "wait_invite"
                run.waitDeadline = now + 120
                if TB.SetStatus then TB.SetStatus("Raid ready (1/5): waiting for invites…", "pending") end
                return
            end
            if not (TB.IsInRaid and TB.IsInRaid()) and (TB.PartyCount and TB.PartyCount() or 0) >= 4
                and (TB.IsGroupLeader and TB.IsGroupLeader()) and TB.ConvertToRaid then
                TB.ConvertToRaid()
            end
            if TB.QueueRosterBatch and TB.QueueRosterBatch("invite", names) then
                run.phase = "wait_invite"
                run.waitDeadline = now + 120
                if TB.SetStatus then
                    TB.SetStatus("Raid ready (1/5): inviting " .. #names .. " bot(s)…", "pending")
                end
                return
            end
        end
        run.phase = "convert"
    end

    if run.phase == "wait_invite" then
        if TB.IsRosterBatchActive and TB.IsRosterBatchActive("invite") and now < (run.waitDeadline or 0) then
            return
        end
        run.phase = "convert"
    end

    local units = groupUnitMap()
    local grouped = ownedGroupedBots(units)
    local partyCount = TB.PartyCount and TB.PartyCount() or 0
    local raidCount = TB.RaidCount and TB.RaidCount() or 0

    if #grouped == 0 and partyCount == 0 and raidCount == 0 then
        finishRaidReady("Raid ready: no online or grouped owned bots.", "muted", "clear")
        return
    end

    if run.phase == "convert" then
        local inRaid = TB.IsInRaid and TB.IsInRaid() or false
        if not inRaid and partyCount > 0 and (TB.IsGroupLeader and TB.IsGroupLeader())
            and (#grouped >= 1 or not (TB.HasRosterSnapshot and TB.HasRosterSnapshot())) then
            if TB.ConvertToRaid then TB.ConvertToRaid() end
            if TB.SetStatus then TB.SetStatus("Raid ready (2/5): converting party to raid…", "pending") end
        end
        run.phase = "summon"
    end

    if run.phase == "summon" then
        if stepAvailable("summon Alpha") and #grouped > 0 then
            local zone = playerZoneName()
            local summonNames = {}
            for _, bot in ipairs(grouped) do
                local st = bot.st or (TB.GetState and TB.GetState(bot.name))
                local offline = st and (st.serverState == "offline" or st.online == false)
                if not offline then
                    if st and st.summonPendingUntil and now < st.summonPendingUntil then
                        run.hadPendingSummon = true
                    elseif not (st and st.operation)
                        and not TB.IsRaidReadyBotNear(bot.name, units[bot.name], st, zone) then
                        table.insert(summonNames, bot.name)
                    end
                end
            end
            if #summonNames > 0 then
                if TB.IsRosterBatchActive and TB.IsRosterBatchActive("summon") then
                    run.phase = "wait_summon"
                    run.waitDeadline = now + 120
                    if TB.SetStatus then TB.SetStatus("Raid ready (3/5): waiting for summons…", "pending") end
                    return
                end
                run.summonTargets = summonNames
                if TB.QueueRosterBatch and TB.QueueRosterBatch("summon", summonNames) then
                    run.phase = "wait_summon"
                    run.waitDeadline = now + 120
                    if TB.SetStatus then
                        TB.SetStatus("Raid ready (3/5): summoning " .. #summonNames .. " bot(s)…", "pending")
                    end
                    return
                end
            end
        end
        run.phase = "layout"
    end

    if run.phase == "wait_summon" then
        if TB.IsRosterBatchActive and TB.IsRosterBatchActive("summon") and now < (run.waitDeadline or 0) then
            return
        end
        run.phase = "layout"
    end

    if run.phase == "layout" then
        local hasRaidBindCap = TB.HasServerCapability
            and (TB.HasServerCapability("raid-layout") or TB.HasServerCapability("raid-bind"))
        local canRaidBind = hasRaidBindCap and stepAvailable("commander bind Alpha raid")
        local leadTank = canRaidBind and (TB.IsInRaid and TB.IsInRaid()) and findRaidLeadTank(grouped) or nil
        if leadTank then
            TB.SendBotCommand("commander bind " .. leadTank .. " raid")
            if TB.SetStatus then
                TB.SetStatus("Raid ready (4/5): applying raid layout (" .. leadTank .. ")…", "pending")
            end
        elseif stepAvailable("formation default") then
            local formId = TB.currentFormation or "default"
            TB.currentFormation = formId
            TB.SendBotCommand("formation " .. formId)
            if TB.UpdateFormationPills then TB.UpdateFormationPills() end
            if TB.SetStatus then
                TB.SetStatus("Raid ready (4/5): formation set to " .. formId .. ".", "pending")
            end
        end
        run.phase = "settle"
    end

    if run.phase == "settle" then
        local pendingUntil = 0
        for _, bot in ipairs(grouped) do
            local st = bot.st or (TB.GetState and TB.GetState(bot.name))
            if st and st.summonPendingUntil and now < st.summonPendingUntil then
                if st.summonPendingUntil > pendingUntil then pendingUntil = st.summonPendingUntil end
            end
        end
        if pendingUntil > 0 and not run.settleUntil then
            local settle = (C and C.RAID_READY_SETTLE) or 4
            run.settleUntil = math.min(pendingUntil, now + settle)
            if TB.SetStatus then TB.SetStatus("Raid ready (5/5): waiting for summons to settle…", "pending") end
            return
        end
        if run.settleUntil and now < run.settleUntil then
            return
        end
        if stepAvailable("action ready") then
            TB.SendReadyCheck()
            finishRaidReady("Raid ready: ready check sent.", "ok", "ok")
        else
            finishRaidReady("Raid ready: preparation complete.", "ok", "ok")
        end
    end
end

local function ensureRaidReadyFrame()
    if raidReadyFrame then return end
    raidReadyFrame = CreateFrame("Frame", "TortoiseBotsManagerRaidReadyFrame", nil, BackdropTemplateMixin and "BackdropTemplate" or nil)
    raidReadyFrame.elapsed = 0
    raidReadyFrame:SetScript("OnUpdate", function(self, elapsed)
        if not raidReadyRun then
            if self.Hide then self:Hide() end
            return
        end
        self.elapsed = (self.elapsed or 0) + (elapsed or 0)
        if self.elapsed < 0.25 then return end
        self.elapsed = 0
        advanceRaidReady()
    end)
end

function TB.StartRaidReady()
    if raidReadyRun then
        TB.CancelRaidReady()
        return false
    end
    if not TB.RaidReadyAvailable() then
        if TB.SetStatus then
            local F = TB.Forever
            local text = (F and not F.HandshakeReady() and (F.WAIT_TEXT or "Waiting for server…"))
                or (F and F.UNSUPPORTED_TEXT) or "Not supported by this server"
            TB.SetStatus(text, "warn")
        end
        return false
    end
    raidReadySeq = raidReadySeq + 1
    raidReadyRun = { id = raidReadySeq, phase = "invite" }
    raidReadyFeedback("waiting")
    ensureRaidReadyFrame()
    raidReadyFrame.elapsed = 0
    if raidReadyFrame.Show then raidReadyFrame:Show() end
    advanceRaidReady()
    return true
end

-- Accept/share loop over grouped owned bots via the proxy verb.
function TB.SendQuestOrders(order)
    order = TB.Trim(order or "")
    if order ~= "accept" and order ~= "share" then return false end
    local names = TB.GetGroupedBotNames and TB.GetGroupedBotNames() or {}
    if #names == 0 then
        if TB.SetStatus then TB.SetStatus("No grouped bots to " .. order .. ".", "muted") end
        return false
    end
    for _, name in ipairs(names) do
        TB.SendBotCommand("command " .. name .. " " .. order)
    end
    return true
end

-- Grouped owned bots for quest loops: snapshot names in the client group.
function TB.GetGroupedBotNames()
    local out = {}
    if not (TB.GetDisplayRows and TB.IsInGroup) then return out end
    for _, row in ipairs(TB.GetDisplayRows("") or {}) do
        if row.name and TB.IsInGroup(row.name) then
            table.insert(out, row.name)
        end
    end
    table.sort(out)
    return out
end

function TB.RequestServerCapabilities()
    if TB.HandshakeStart then return TB.HandshakeStart("capabilities") end
    if capabilitiesRequested then return false end
    capabilitiesRequested = true
    return TB.SendBotCommand("help")
end

-- ── Poll orchestration ──────────────────────────────────────────────────────
TB._lastPoll = TB._lastPoll or 0
local pendingReconcileFrame

local function scheduleReconcile()
    local wait = (C and C.POLL_WAIT) or 1.2
    if pendingReconcileFrame then
        pendingReconcileFrame.wait = wait
        pendingReconcileFrame.elapsed = 0
        if pendingReconcileFrame.Show then pendingReconcileFrame:Show() end
        return
    end
    pendingReconcileFrame = CreateFrame("Frame", "TortoiseBotsManagerReconcileFrame", nil, BackdropTemplateMixin and "BackdropTemplate" or nil)
    pendingReconcileFrame.elapsed = 0
    pendingReconcileFrame.wait = wait
    pendingReconcileFrame:SetScript("OnUpdate", function(self, elapsed)
        if not self.wait then return end
        self.elapsed = (self.elapsed or 0) + (elapsed or 0)
        if self.elapsed >= self.wait then
            local w = self.wait
            self.wait = nil
            self.elapsed = 0
            if self.Hide then self:Hide() end
            if w and TB.ReconcilePoll then TB.ReconcilePoll() end
        end
    end)
    if pendingReconcileFrame.Show then pendingReconcileFrame:Show() end
end

-- Called only after a roster/list command has actually left the client,
-- including commands released from the throttle queue.
TB._pollPending = TB._pollPending or false
TB._pollQueued = false
TB._pollQueuedAt = TB._pollQueuedAt or nil
TB.OnListCommandSent = function(verb)
    TB._pollQueued = false
    TB._pollQueuedAt = nil
    TB._pollPending = true
    if TB.BeginPoll then TB.BeginPoll(verb) end
    if TB.HandshakeOnCheckSent then TB.HandshakeOnCheckSent() end
    scheduleReconcile()
end

function TB.PollList(force)
    local now = (GetTime and GetTime()) or 0
    local throttle = (C and (C.ROSTER_THROTTLE or C.LIST_THROTTLE)) or 5
    if TB.Handshake and TB.Handshake.IsActive and TB.Handshake.IsActive() then
        TB._pollQueued = false
        TB._pollQueuedAt = nil
        return false
    end
    if TB._pollQueued then
        local timeout = (C and C.POLL_QUEUE_TIMEOUT) or (C and C.HANDSHAKE_CHECK_TIMEOUT) or 3
        if TB._pollQueuedAt and (now - TB._pollQueuedAt) >= timeout then
            TB._pollQueued = false
            TB._pollQueuedAt = nil
        else
            return false
        end
    end
    if TB._pollPending then return false end
    if not force and (TB._lastPoll or 0) > 0 and (now - TB._lastPoll) < throttle then
        return false
    end
    TB._pollQueued = true
    TB._pollQueuedAt = now
    local opts = {}
    local sent = TB.SendBotCommand("roster", opts)
    if not sent and not opts.queued then
        TB._pollQueued = false
        TB._pollQueuedAt = nil
        local H = TB.Handshake
        if H and H.IsActive and not H.IsReady() and not H.IsActive() and TB.HandshakeStart then
            TB.HandshakeStart("roster poll")
        elseif TB.RequestPollSoon then
            TB.RequestPollSoon((C and C.POLL_RETRY) or 2)
        end
    end
    return sent
end

local pollFrame
function TB.RequestPollSoon(delay)
    delay = delay or (C and C.POLL_AFTER_CMD) or 1.4
    if type(delay) ~= "number" then delay = 1.4 end
    if not pollFrame then
        pollFrame = CreateFrame("Frame", "TortoiseBotsManagerPollFrame", nil, BackdropTemplateMixin and "BackdropTemplate" or nil)
        pollFrame.elapsed = 0
        pollFrame.wait = nil
        pollFrame:SetScript("OnUpdate", function(self, elapsed)
            if not self.wait then return end
            self.elapsed = (self.elapsed or 0) + (elapsed or 0)
            if self.elapsed >= self.wait then
                self.wait = nil; self.elapsed = 0
                if self.Hide then self:Hide() end
                TB.PollList(true)
            end
        end)
    end
    pollFrame.wait = delay
    pollFrame.elapsed = 0
    if pollFrame.Show then pollFrame:Show() end
end

-- ── Action feedback timeout ─────────────────────────────────────────────
-- A missing ACK/ERR must not stick a button in its waiting look: once a
-- second, drop expired entries and repaint whatever they touched.
local feedbackFrame
local function ensureFeedbackFrame()
    if feedbackFrame then return end
    feedbackFrame = CreateFrame("Frame", "TortoiseBotsManagerFeedbackFrame", nil, BackdropTemplateMixin and "BackdropTemplate" or nil)
    feedbackFrame.elapsed = 0
    feedbackFrame:SetScript("OnUpdate", function(self, elapsed)
        self.elapsed = (self.elapsed or 0) + (elapsed or 0)
        if self.elapsed < 1 then return end
        self.elapsed = 0
        if not TB.actionFeedback then return end
        local now = (GetTime and GetTime()) or 0
        local expired = nil
        local timedOutKey = nil
        local timedOut = nil
        for intent, entry in pairs(TB.actionFeedback) do
            if (entry.untilAt or 0) <= now then
                expired = expired or {}
                table.insert(expired, intent)
                if entry.state == "waiting" then
                    timedOutKey = intent
                    timedOut = timedOut or {}
                    table.insert(timedOut, intent)
                end
            end
        end
        if expired then
            -- Remove every expired entry before repainting or running hooks:
            -- a repaint reads ActionFeedbackState and would otherwise prune
            -- another expired entry mid-iteration, skipping its hook.
            for _, intent in ipairs(expired) do TB.actionFeedback[intent] = nil end
            if timedOutKey and TB.SetStatus then
                local label = TB.FeedbackLabel and TB.FeedbackLabel(timedOutKey) or "Order"
                TB.SetStatus(label .. ": no reply from server (timed out).", "warn")
            end
            if timedOut and TB.OnActionFeedbackTimeout then
                for _, intent in ipairs(timedOut) do TB.OnActionFeedbackTimeout(intent) end
            end
            if TB.PaintActionFeedback then
                for _, intent in ipairs(expired) do TB.PaintActionFeedback(intent) end
            end
            if TB.RefreshMiniBar then TB.RefreshMiniBar() end
        end
    end)
    if feedbackFrame.Show then feedbackFrame:Show() end
end
ensureFeedbackFrame()
-- ── Slash ───────────────────────────────────────────────────────────────────
SLASH_TORTOISEBOTSMANAGER1 = "/tbfm"
SLASH_TORTOISEBOTSMANAGER2 = "/tb"
SLASH_TORTOISEBOTSMANAGER3 = "/tbot"
SLASH_TORTOISEBOTSMANAGER4 = "/tortoise"
SlashCmdList["TORTOISEBOTSMANAGER"] = function(msg)
    msg = string.lower(TB.Trim(msg or ""))
    local _, _, bagsName = string.find(msg, "^bags%s*(%S*)$")
    if bagsName then
        -- "/tbfm bags <name>", or the targeted bot when no name is given.
        local targetName = UnitName and UnitName("target")
        if TB.PlainString then targetName = TB.PlainString(targetName) end
        local name = bagsName ~= "" and bagsName or targetName or nil
        if name and TB.OpenBotPanel then TB.OpenBotPanel(name) else TB.Print("Usage: /tbfm bags <bot name> (or target the bot)") end
        return
    end
    if msg == "help" or msg == "h" then
        TB.Print("Commands: /tbfm — toggle, /tbfm party — show party, /tbfm raidready — prepare raid and ready check, /tbfm sync — re-run the server handshake, /tbfm bags [name] — bot gear & bags, /tbfm mini | full — small fight bar or full window, /tbfm minilayout [horizontal|vertical] — mini bar direction, /tbfm settings — window options, /tbfm trace — show what is sent and received, /tbfm debug handshake — handshake state, /tbfm fake — offline demo, /tbfm status — trace and demo state, /tbfm log — show log, /tbfm list — poll, /tbfm resetpos — center, /tbfm help — this")
        TB.Print("TortoiseBots by " .. TB.C.AUTHOR .. " — " .. TB.C.SOURCE_URL)
        return
    elseif msg == "raidready" or msg == "raid-ready" then
        if TB.StartRaidReady then TB.StartRaidReady() end
        return
    elseif (msg == "fake" or msg == "status") and TB.FakeCommand then
        TB.FakeCommand(msg)
        return
    elseif msg == "trace" then
        TB.trace = not TB.trace
        TB.Print("Trace " .. (TB.trace and "on: every command sent (>) and server line received (<) shows in chat" or "off"))
        return
    elseif msg == "mini" or msg == "full" then
        TB.RequestMode(msg)
        return
    elseif msg == "minilayout" or msg == "minilayout horizontal" or msg == "minilayout vertical" then
        local _, _, want = string.find(msg, "^minilayout%s*(%S*)$")
        if TB.SetMiniLayout then
            if want == "horizontal" or want == "vertical" then TB.SetMiniLayout(want)
            else TB.ToggleMiniLayout() end
        else
            TB.Print("Mini bar layout is not loaded yet. Exit and restart the game client: WoW only loads new addon files on a full restart, not on /reload.")
        end
        return
    elseif msg == "party" then
        if TB.SetMode then TB.SetMode("full") end
        if TB.ShowTab then TB.ShowTab("party") end
        return
    elseif msg == "log" then
        if TB.SetMode then TB.SetMode("full") end
        if TB.ShowTab then TB.ShowTab("log") end
        return
    elseif msg == "settings" or msg == "options" or msg == "config" then
        if TB.ToggleSettings then TB.ToggleSettings() else TB.Print("UI not loaded yet.") end
        return
    elseif msg == "list" then
        TB.PollList(true); TB.Print("Polling server roster…"); return
    elseif msg == "sync" then
        if TB.SyncHandshake then
            TB.SyncHandshake()
            TB.Print("Sync: asking the server for its handshake…")
        else
            TB.PollList(true)
        end
        return
    elseif msg == "debug handshake" then
        if TB.PrintHandshakeDebug then
            TB.PrintHandshakeDebug()
        else
            TB.Print("Handshake debug is not loaded.")
        end
        return
    elseif msg == "resetpos" then
        TortoiseBotsDB.frame = { point = "CENTER", rpoint = "CENTER", x = 0, y = 15 }
        if TB.frame then TB.frame:ClearAllPoints(); TB.frame:SetPoint("CENTER", UIParent, "CENTER", 0, 15) end
        TortoiseBotsDB.miniBar = nil
        if TB.miniBar then
            TB.miniBar:ClearAllPoints()
            TB.miniBar:SetPoint("BOTTOM", UIParent, "BOTTOM", 0, 160)
        end
        TB.Print("Position reset."); return
    end
    if TB.Toggle then TB.Toggle() else TB.Print("UI not loaded yet.") end
end

function TB.Print(msg)
    if DEFAULT_CHAT_FRAME then DEFAULT_CHAT_FRAME:AddMessage("|cffd8a657TortoiseBots Manager:|r " .. tostring(msg)) end
end

-- Mini mode lives in MiniBar.lua. The 1.12 client loads a file that is new
-- to the .toc only after a full restart (/reload is not enough), so after an
-- update the Mini button can exist without its bar. Say so instead of
-- silently doing nothing.
function TB.RequestMode(mode)
    if TB.SetMode then
        TB.SetMode(mode)
        return
    end
    TB.Print("Mini mode is not loaded yet. Exit and restart the game client: WoW only loads new addon files on a full restart, not on /reload.")
end

-- ── Lifecycle ────────────────────────────────────────────────────────────────
local ef = CreateFrame("Frame", "TortoiseBotsManagerCoreFrame", nil, BackdropTemplateMixin and "BackdropTemplate" or nil)
ef:RegisterEvent("ADDON_LOADED")
ef:RegisterEvent("PLAYER_ENTERING_WORLD")
ef:RegisterEvent("PLAYER_LOGIN")
if TB.RegisterGroupEvents then TB.RegisterGroupEvents(ef) else pcall(ef.RegisterEvent, ef, "GROUP_ROSTER_UPDATE") end
ef:SetScript("OnEvent", function(self, event, ...)
local arg1 = ...
    if event == "ADDON_LOADED" and (arg1 == TB.ADDON_NAME or arg1 == "TortoiseBotsManager" or arg1 == "TortoiseBots") then
        initDB()
        TB.RegisterAddonPrefix(TB.C and TB.C.ADDON_PREFIX or "TBM")
        installBotCommandChatFilter()
        if TB.InitRoster  then TB.InitRoster()  end
        if TB.InitComms   then TB.InitComms()   end
        if TB.InitUI      then TB.InitUI()      end
        if TB.InitMinimap then TB.InitMinimap() end
        if TB.HandshakeStart then TB.HandshakeStart("addon loaded") end
        TB.Print("v" .. TB.version .. " loaded by " .. TB.C.AUTHOR .. ". /tbfm to open. Requires TortoiseBots module on server.")
    elseif event == "PLAYER_ENTERING_WORLD" or event == "PLAYER_LOGIN" then
        installBotCommandChatFilter()
        if TB.HandshakeStart then TB.HandshakeStart(event == "PLAYER_LOGIN" and "login" or "entering world") end
        if TB.NoteLootLogin then TB.NoteLootLogin() end
        TB.RequestPollSoon(3.5)
    elseif TB.GROUP_EVENTS and TB.GROUP_EVENTS[event] then
        if TB.HandshakeOnGroupRosterUpdate then TB.HandshakeOnGroupRosterUpdate() end
    end
end)

-- Periodic poll (panel open: 8s, hidden: 20s, respects autoPoll)
local pf = CreateFrame("Frame", "TortoiseBotsManagerAutoPoll", nil, BackdropTemplateMixin and "BackdropTemplate" or nil)
pf.elapsed = 0
pf:SetScript("OnUpdate", function(self, elapsed)
    pf.elapsed = (pf.elapsed or 0) + (elapsed or 0)
    if (pf.elapsed or 0) < 1 then return end
    pf.elapsed = 0
    local now = (GetTime and GetTime()) or 0
    if TB.UpdateStateTimers then TB.UpdateStateTimers(now) end
    if TB.HandshakeUpdate then TB.HandshakeUpdate(now) end
    if not TortoiseBotsDB or not TortoiseBotsDB.autoPoll then return end
    local shown = TB.frame and TB.frame:IsVisible()
    local fallbackPanel = (C and C.POLL_PANEL_IV) or 8
    local fallbackHidden = (C and C.POLL_HIDDEN_IV) or 20
    local iv = shown and (TortoiseBotsDB.pollInterval or fallbackPanel) or fallbackHidden
    if type(iv) ~= "number" then iv = fallbackHidden end
    if (now - (TB._lastPoll or 0)) >= iv then TB.PollList() end
end)
