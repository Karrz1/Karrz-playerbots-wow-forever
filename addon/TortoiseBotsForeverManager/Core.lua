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
    if TB.Forever and not TB.Forever.Native() then
        text = "|cffffd200WIP:|r some features are not available yet while the bots are being fully ported"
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
    if type(db.positions) ~= "table" then db.positions = {} end
    if type(db.raidSetups) ~= "table" then db.raidSetups = {} end
    if db.activeTab ~= "actions" and db.activeTab ~= "party" and db.activeTab ~= "roster"
        and db.activeTab ~= "raid" and db.activeTab ~= "camp" and db.activeTab ~= "log"
        and db.activeTab ~= "guild" and db.activeTab ~= "loot"
        and db.activeTab ~= "positions" then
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
        or string.find(message, "^Raid: ") then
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

local function ensureQueueFrame()
    if queueFrame then return end
    queueFrame = CreateFrame("Frame", "TortoiseBotsManagerQueueFrame", nil, BackdropTemplateMixin and "BackdropTemplate" or nil)
    queueFrame:SetScript("OnUpdate", function(self, elapsed)
        if #sendQueue == 0 then return end
        if not TB.CanSend() then return end
        if not (TB.AddonCommandChannel and TB.AddonCommandChannel()) and TB.ChatBlocked() then return end
        local item = table.remove(sendQueue, 1)
        if item and item.cmd then
            TB.SendBotCommand(item.cmd, item.opts or { queued = true })
        end
    end)
end

local function queueSend(cmd, opts)
    table.insert(sendQueue, {
        cmd = cmd, opts = opts, at = (GetTime and GetTime()) or 0,
    })
    if TB.OnCommandQueued then TB.OnCommandQueued(cmd) end
    ensureQueueFrame()
end

function TB.TracePrint(text)
    if DEFAULT_CHAT_FRAME then DEFAULT_CHAT_FRAME:AddMessage("|cff9aa0a6TBM " .. text .. "|r") end
end

function TB.SendBotCommand(cmd, opts)
    opts = opts or {}
    cmd = TB.Trim(cmd or "")
    if cmd == "" then return false end

    -- Hybrid transport: use `.tb` bridge only when this command is not native.
    local F = TB.Forever
    if F and not F.Native(cmd) and not (TB.fake and TB.fake.enabled) then
        if F.Available(cmd) and F.Translate(cmd) then
            local sent = F.Send(cmd)
            if sent then
                TB.lastCommand = cmd
                if TB.OnCommandSent then TB.OnCommandSent(cmd) end
            end
            return sent
        end
        -- No twin: only a silent group probe, so a server that learns the
        -- native protocol can answer it (TBM:CAPS switches the bridge off).
        if TB.PartyCount and TB.PartyCount() > 0 and TB.SendAddonMessageCompat then
            TB.SendAddonMessageCompat((C and C.ADDON_PREFIX) or "TBM", cmd, "PARTY")
        end
        return false
    end

    local full = ".bot " .. cmd
    local channel = TB.AddonCommandChannel and TB.AddonCommandChannel()
    if TB.trace then TB.TracePrint("> " .. cmd .. "   [" .. (channel or "chat") .. (TB.CanSend() and "" or ", queued") .. "]") end
    if TB.CanSend() then
        if TB.fake and TB.fake.enabled and TB.FakeServerSend then
            -- Offline test mode: answer locally, nothing leaves the client.
            lastSend = (GetTime and GetTime()) or 0
            TB.FakeServerSend(cmd)
        elseif channel then
            lastSend = (GetTime and GetTime()) or 0
            TB.SendAddonMessageCompat((C and C.ADDON_PREFIX) or "TBM", cmd, channel)
        else
            if TB.ChatBlocked() then
                queueSend(cmd, opts)
                if TB.SetStatus then TB.SetStatus("Chat transport is blocked in combat; queued.", "pending") end
                return false
            end
            lastSend = (GetTime and GetTime()) or 0
            local send = (C_ChatInfo and C_ChatInfo.SendChatMessage) or SendChatMessage
            local player = UnitName and UnitName("player") or nil
            local ok = send and player and pcall(send, full, "WHISPER", nil, player)
            if not ok and send and TB.SetStatus then
                TB.SetStatus("Could not send: type " .. full .. " in chat.", "warn")
            end
        end
        TB.lastCommand   = cmd
        TB.lastCommandAt = lastSend
        if TB.OnCommandSent then TB.OnCommandSent(cmd) end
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
function TB.SendActionIntent(intent)
    intent = TB.Trim(intent or "")
    if intent == "" then return false end
    -- A player order pauses a running dungeon run: say so before it lands.
    if TB.WarnRunPause then TB.WarnRunPause() end
    return TB.SendBotCommand("action " .. intent)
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
    if TB.HasServerCapability and not TB.HasServerCapability("downtime") then return false end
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
TB.OnListCommandSent = function(verb)
    TB._pollQueued = false
    TB._pollPending = true
    if TB.BeginPoll then TB.BeginPoll(verb) end
    scheduleReconcile()
end

function TB.PollList(force)
    local now = (GetTime and GetTime()) or 0
    local throttle = (C and (C.ROSTER_THROTTLE or C.LIST_THROTTLE)) or 5
    if TB._pollPending or TB._pollQueued then return false end
    if not force and (TB._lastPoll or 0) > 0 and (now - TB._lastPoll) < throttle then
        return false
    end
    TB._pollQueued = true
    local sent = TB.SendBotCommand("roster")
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
        for intent, entry in pairs(TB.actionFeedback) do
            if (entry.untilAt or 0) <= now then
                TB.actionFeedback[intent] = nil
                expired = expired or {}
                table.insert(expired, intent)
            end
        end
        if expired then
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
        TB.Print("Commands: /tbfm — toggle, /tbfm party — show party, /tbfm bags [name] — bot gear & bags, /tbfm mini | full — small fight bar or full window, /tbfm minilayout [horizontal|vertical] — mini bar direction, /tbfm settings — window options, /tbfm trace — show what is sent and received, /tbfm fake — offline demo, /tbfm status — trace and demo state, /tbfm log — show log, /tbfm list — poll, /tbfm resetpos — center, /tbfm help — this")
        TB.Print("TortoiseBots by " .. TB.C.AUTHOR .. " — " .. TB.C.SOURCE_URL)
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
        TB.Print("v" .. TB.version .. " loaded by " .. TB.C.AUTHOR .. ". /tbfm to open. Requires TortoiseBots module on server.")
    elseif event == "PLAYER_ENTERING_WORLD" or event == "PLAYER_LOGIN" then
        installBotCommandChatFilter()
        if TB.RequestServerCapabilities then TB.RequestServerCapabilities() end
        if TB.NoteLootLogin then TB.NoteLootLogin() end
        TB.RequestPollSoon(3.5)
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
    if not TortoiseBotsDB or not TortoiseBotsDB.autoPoll then return end
    local shown = TB.frame and TB.frame:IsVisible()
    local fallbackPanel = (C and C.POLL_PANEL_IV) or 8
    local fallbackHidden = (C and C.POLL_HIDDEN_IV) or 20
    local iv = shown and (TortoiseBotsDB.pollInterval or fallbackPanel) or fallbackHidden
    if type(iv) ~= "number" then iv = fallbackHidden end
    if (now - (TB._lastPoll or 0)) >= iv then TB.PollList() end
end)
