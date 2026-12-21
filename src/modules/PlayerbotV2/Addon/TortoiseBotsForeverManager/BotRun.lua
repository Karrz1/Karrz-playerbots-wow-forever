-- TortoiseBotsManager/BotRun.lua
-- Dungeon run window (Preview): drives the server's opt-in run leader
-- (docs/play/commands/commander.md "Run Leader (.bot run)").
--
-- The server appends "dungeon-run" to "TBM:CAPS|..." only while
-- AiPlayerbot.DungeonSelfClear and AiPlayerbot.RemoteCommander are both on.
-- No capability: no button, no window, no sends. Every CAPS line replaces
-- the set, so the gate is re-checked on each one (a restart that drops the
-- feature hides everything again).
--
-- Sends (byte-exact, one per click; Commander.cpp):
--   "commander bind party <LeadBot>" (bot-led: the server binds every bot
--     of your party, hires included; you stay in the party)
--   "commander unbind" / "commander status"
--   "run list" -> "Dungeon plans: <name> (map <m>, <s> steps[, <u> not
--     supported yet])[, ...]" + TBM:ACTION_ACK|run list|plans|<n>|-
--   "run start [plan] [from leg|step N] [player [tank <Bot>]]" (player:
--     you lead, the start binds your party itself) / pause / resume / skip /
--     "stop [reason]" / status
-- Inbound:
--   TBM:RUN|<plan>|<state>|<step>/<steps>|<leg>|<kind>|<phase>|<note>
--     [|left <K>][|speed <x> (test)]
--   The first 8 fields always exist; later fields are optional extras.
--   "no run" is TBM:RUN|-|none|0/0|-|-|-|no run.
--   TBM:ACTION_ACK/ERR for the commander / cmd / run intents (generic
--   routing in Comms.lua; labels live in C.ACTION_LABELS).
--
-- Bot-led: any player order to the party (.bot action, .bot cmd, whispers)
-- pauses a running run until resume: the window says so, and
-- SendActionIntent warns on the status line when a run is running.
-- Player-led: your orders are obeyed and never pause the run.

local TB = TortoiseBots
local C = TB.C or {}
local COL = C.COLOR or {}
local RW = 300
local PROW = 5

local CAP = "dungeon-run"

local feedbackButtons = {}
TB.runFeedbackButtons = feedbackButtons
local function withFeedback(button, key)
    if not button then return button end
    button.feedbackKey = key
    for _, b in ipairs(feedbackButtons) do
        if b == button then return button end
    end
    table.insert(feedbackButtons, button)
    return button
end

local function norm(name) return name and TB.NormalizeName(name) or nil end
local function color(name) return COL[name] or { 1, 1, 1 } end

-- ── capability gate ─────────────────────────────────────────────────────
function TB.HasRunCapability()
    return TB.HasServerCapability and TB.HasServerCapability(CAP) or false
end

-- ── model ─────────────────────────────────────────────────────────────────
-- run = { plan, state, step, steps, leg, kind, phase, note, left, speed }
local run = nil

function TB.GetRun()
    return run
end

-- The window's answer line: what was sent, then the server's ACK or ERR.
-- Lives above the parsers: the layout router reports through it.
local feedback = nil

local function setFeedback(text, kind)
    feedback = { text = text, kind = kind }
    if TB.RefreshRunWindow then TB.RefreshRunWindow() end
end

function TB.GetRunFeedback()
    return feedback
end

-- layout = { bots, tanks, tankHealers, raidHealers, groups } from
-- TBM:RAID_LAYOUT (what the raid bind applied; tanks list the main first),
-- or { warning } from the TBM:RAID_LAYOUT|warning line.
local layout = nil

function TB.GetRaidLayout()
    return layout
end
-- plans = { { name, map, steps, unsupported } }, from the "run list" reply.
local plans = {}
local plansAt = 0
local plansPending = false

function TB.GetRunPlans()
    return plans
end

function TB.IsRunListPending()
    return plansPending
end

-- Parses one loaded plan: "uldaman (map 70, 41 steps, 2 not supported yet)".
-- Returns name, map, steps, unsupported. The "not supported" tail appears
-- only when some step is unsupported (Commander.cpp:6938-6940).
local function parsePlanEntry(text)
    if not text or text == "" then return nil end
    local _, _, name, map, steps, unsupported = string.find(text,
        "^%s*(.-)%s*%(%s*map%s+(%d+)%s*,%s*(%d+)%s+steps%s*(.-)%)%s*$")
    if not name or name == "" then return nil end
    local unsup = 0
    if unsupported and unsupported ~= "" then
        local _, _, n = string.find(unsupported, "(%d+)%s+not supported yet")
        unsup = tonumber(n) or 0
    end
    return name, tonumber(map), tonumber(steps), unsup
end
TB.ParseRunPlanEntry = parsePlanEntry

-- Parses the "run list" reply: "Dungeon plans: <entry>[, <entry> ...]" or
-- "Dungeon plans: none loaded". Commas split entries, but they also sit
-- inside the "(map …, … steps…)"tails, so split on "), " boundaries.
local function parsePlanList(msg)
    if not msg then return nil end
    local _, _, body = string.find(msg, "^Dungeon plans:%s*(.-)%s*$")
    if not body then return nil end
    if body == "none loaded" then return {} end
    local list = {}
    local rest = body
    while rest and rest ~= "" do
        local cut = string.find(rest, "%)%s*,%s*", 1)
        local entry
        if cut then
            entry = string.sub(rest, 1, cut)
            rest = string.sub(rest, cut + 1)
            rest = string.gsub(rest, "^%s*,%s*", "")
        else
            entry = rest
            rest = ""
        end
        local name, map, steps, unsupported = parsePlanEntry(entry)
        if name then
            table.insert(list, { name = name, map = map, steps = steps,
                unsupported = unsupported or 0 })
        end
    end
    return list
end
TB.ParseRunPlanList = parsePlanList

-- Parses TBM:RAID_LAYOUT|<bots>|<tanks>|<tankHealers>|<raidHealers>|<groups>
-- (the layout the raid bind applied; tanks list the main tank first) and the
-- warning form TBM:RAID_LAYOUT|warning|<text> (a member not where planned).
local function parseRaidLayout(msg)
    if not msg then return nil end
    if string.sub(msg, 1, 16) ~= "TBM:RAID_LAYOUT|" then return nil end
    local rest = string.sub(msg, 17)
    -- The warning rides its own short line (a layout line always carries
    -- all five fields).
    local _, _, warn = string.find(rest, "^warning|(.-)%s*$")
    if warn then return { warning = warn ~= "" and warn or "raid layout changed" } end
    local fields = {}
    while #fields < 4 do
        local at = string.find(rest, "|", 1, true)
        if not at then return nil end
        table.insert(fields, string.sub(rest, 1, at - 1))
        rest = string.sub(rest, at + 1)
    end
    table.insert(fields, rest)
    if fields[1] == "" or fields[2] == "" then return nil end
    -- The layout line's tank list: lead (main) tank first, off-tanks after.
    local tankNames = {}
    for name in string.gmatch(fields[2] .. ",", "([^,]+),") do
        name = TB.Trim(name)
        if name ~= "" then table.insert(tankNames, name) end
    end
    return {
        bots = tonumber(fields[1]) or 0,
        mainTank = tankNames[1],
        tankCount = #tankNames,
        tanks = fields[2],
        tankHealers = fields[3] ~= "" and fields[3] or "-",
        raidHealers = fields[4] ~= "" and fields[4] or "-",
        groups = fields[5] ~= "" and fields[5] or "-",
    }
end
TB.ParseRaidLayout = parseRaidLayout

-- "Alpha + 2 off": the main tank named, the rest counted, so the line never
-- wraps onto the plan header whatever the raid's size.
local function shortTanks(lay)
    if not lay or not lay.mainTank then return "-" end
    local extra = (lay.tankCount or 1) - 1
    if extra > 0 then return lay.mainTank .. " + " .. extra .. " off" end
    return lay.mainTank
end

-- TBM:RUN|<plan>|<state>|<step>/<steps>|<leg>|<kind>|<phase>|<note>
-- [|left <K>][|speed <x> (test)]
-- The note never holds a "|" (the server turns them into spaces), so split
-- the first 8 fields and treat the rest as optional extras.
local function parseRunLine(msg)
    if not msg then return nil end
    local prefix = "TBM:RUN|"
    if string.sub(msg, 1, string.len(prefix)) ~= prefix then return nil end
    -- Plan, state, step/steps, leg, kind: the first five separators. The
    -- tail (phase, note, extras) holds no "|" of its own — the server
    -- turns them into spaces — so it splits at its first two separators.
    local fields = {}
    local rest = string.sub(msg, string.len(prefix) + 1)
    while #fields < 5 do
        local at = string.find(rest, "|", 1, true)
        if not at then return nil end
        table.insert(fields, string.sub(rest, 1, at - 1))
        rest = string.sub(rest, at + 1)
    end
    local at = string.find(rest, "|", 1, true)
    if not at then return nil end
    table.insert(fields, string.sub(rest, 1, at - 1)) -- phase
    rest = string.sub(rest, at + 1)
    local note, extras
    at = string.find(rest, "|", 1, true)
    if at then
        note = string.sub(rest, 1, at - 1)
        extras = string.sub(rest, at + 1)
    else
        note = rest
    end
    local plan, state, frac, leg, kind, phase = fields[1], fields[2],
        fields[3], fields[4], fields[5], fields[6]
    if plan == "" or state == "" or frac == "" or leg == "" or kind == ""
        or phase == "" then
        return nil
    end
    local _, _, step, steps = string.find(frac, "^(%d+)/(%d+)$")
    if not step then return nil end
    if note == "" then note = "-" end
    local out = {
        plan = plan,
        state = state,
        step = tonumber(step),
        steps = tonumber(steps),
        leg = leg,
        kind = kind,
        phase = phase,
        note = note,
        left = nil,
        speed = nil,
        untilStop = nil,
    }
    -- Optional extras: "|left <K>" (packs deferred), "|speed <x> (test)",
    -- "|until <clause> (step N)" (a start's stop before that step).
    if extras and extras ~= "" then
        -- The speed and until labels share one field joined with "; " on a
        -- test-speed run ("speed 3.0 (test); until boss (step 38)"), so split
        -- each extra on ";" before matching.
        for extra in string.gmatch(extras, "[^|]+") do
            for chunk in string.gmatch(extra .. ";", "([^;]*);") do
                local _, _, left = string.find(chunk, "^%s*left%s+(%d+)%s*$")
                if left then out.left = tonumber(left) end
                local _, _, speed = string.find(chunk, "^%s*speed%s+(.-)%s*$")
                if speed and speed ~= "" then out.speed = speed end
                local _, _, stop = string.find(chunk, "^%s*(until%s+.+%s+%(step%s+%d+%))%s*$")
                if stop and stop ~= "" then out.untilStop = stop end
            end
        end
    end
    return out
end
TB.ParseRunLine = parseRunLine

-- Inbound router hook (called from Comms OnSystemMessage): the TBM:RUN
-- status line and the "run list" plan reply.
function TB.ParseRunMessage(msg)
    if not msg or msg == "" then return false end
    local _, _, here = string.find(msg, "^TBM:RUN_HERE|([^|]+)|")
    if here then
        if TB.NoteRunHere then TB.NoteRunHere(here ~= "-" and here or nil) end
        return true, "here", here
    end
    if string.sub(msg, 1, 8) == "TBM:RUN|" then
        local parsed = parseRunLine(msg)
        if not parsed then return false end
        run = parsed
        if TB.RefreshRunWindow then TB.RefreshRunWindow() end
        -- The bots wait at a locked door for the player: say what opens it on the status line.
        local _, _, ask = string.find(parsed.note, "the way is locked.-open it with ([^;]+)")
        if parsed.state == "paused" and ask and TB.SetStatus then
            TB.SetStatus("Paused at a locked door: open it with " .. ask .. ", then Resume.", "warn")
        end
        return true, "run", parsed
    end
    if string.sub(msg, 1, 16) == "TBM:RAID_LAYOUT|" then
        local parsed = parseRaidLayout(msg)
        if not parsed then return false end
        if parsed.warning then
            layout = layout or {}
            layout.warning = parsed.warning
            if TB.SetStatus then TB.SetStatus("Raid layout: " .. parsed.warning, "warn") end
            setFeedback("|cffffb040Layout:|r " .. parsed.warning, "warn")
        else
            -- A clean layout clears the old warning: it described the
            -- previous bind's placement, not this one.
            layout = parsed
            if TB.SetStatus then
                TB.SetStatus("Raid layout: " .. tostring(parsed.bots) .. " bots, main tank " .. parsed.tanks .. ".", "ok")
            end
        end
        if TB.RefreshRunWindow then TB.RefreshRunWindow() end
        return true, "layout", layout
    end
    local list = parsePlanList(msg)
    if list then
        plans = list
        plansAt = (GetTime and GetTime()) or 0
        plansPending = false
        if TB.RefreshRunWindow then TB.RefreshRunWindow() end
        if TB.SetStatus then
            if #list == 0 then
                TB.SetStatus("No dungeon plans loaded.", "warn")
            else
                TB.SetStatus("Dungeon plans loaded (" .. #list .. ")", "ok")
            end
        end
        return true, "plans", list
    end
    return false
end

-- ── feedback ──────────────────────────────────────────────────────────────
-- The state lives above the parsers; labels for the run intents follow.

local FEEDBACK_LABEL = {
    ["commander bind"] = "Bind", ["commander unbind"] = "Unbind", ["commander status"] = "Party status",
    ["run list"] = "Plans", ["run start"] = "Start", ["run pause"] = "Pause",
    ["run resume"] = "Resume", ["run skip"] = "Skip", ["run stop"] = "Stop", ["run status"] = "Status",
}

local function feedbackLabel(intent)
    for prefix, label in pairs(FEEDBACK_LABEL) do
        if string.sub(intent or "", 1, string.len(prefix)) == prefix then return label end
    end
    return nil
end

local function sent(cmd, ok)
    local label = feedbackLabel(cmd)
    if ok and label then setFeedback(label .. " sent, waiting for the server...", "pending") end
    return ok
end

function TB.OnRunError(packet)
    local label = packet and feedbackLabel(packet.intent)
    if not label then return false end
    -- The window's own status ask with no run is no refusal: just no run.
    if packet.intent == "run status" and packet.code == "not-bound" then
        run = { plan = "-", state = "none", step = 0, steps = 0, leg = "-",
            kind = "-", phase = "-", note = "no run" }
        if TB.RefreshRunWindow then TB.RefreshRunWindow() end
        if TB.RefreshRunTab then TB.RefreshRunTab() end
        return false
    end
    local message = packet.message ~= "" and packet.message or packet.code
    if string.len(message) > 80 then message = string.sub(message, 1, 77) .. "..." end
    setFeedback("|cffff5050" .. label .. " refused:|r " .. message, "err")
    if TB.RefreshRunTab then TB.RefreshRunTab() end
    return false
end

-- ACK/ERR routing for the run intents (called from ParseActionMessage):
-- "run status" with no run answers "no run" plus this ACK, so clear the
-- model; every other ACK/ERR keeps the generic status text.
function TB.OnRunAck(packet)
    if not packet then return false end
    local intent = packet.intent or ""
    local label = feedbackLabel(intent)
    if label then
        local text = "|cff40ff40" .. label .. " done.|r"
        if intent == "run list" then text = "|cff40ff40" .. packet.count .. " plans loaded.|r"
        -- A raid bind ACKs scope "raid" (a party bind "party"): both name the lead bot.
        elseif intent == "commander bind" and packet.scope == "raid" and packet.executor ~= "-" then
            text = "|cff40ff40Bind done:|r " .. packet.executor .. " (raid)"
        elseif packet.executor ~= "-" then text = "|cff40ff40" .. label .. " done:|r " .. packet.executor end
        setFeedback(text, "ok")
    end
    if intent == "run status" and packet.executor == "-"
        and (packet.count or 0) == 0 then
        run = { plan = "-", state = "none", step = 0, steps = 0, leg = "-",
            kind = "-", phase = "-", note = "no run" }
        if TB.RefreshRunWindow then TB.RefreshRunWindow() end
    end
    if TB.RefreshRunTab then TB.RefreshRunTab() end
    return false
end

-- ── sends ─────────────────────────────────────────────────────────────────
-- All gated on the capability: without it nothing goes out.
local function sendRun(cmd)
    if not TB.HasRunCapability() then return false end
    cmd = TB.Trim(cmd or "")
    if cmd == "" then return false end
    return sent(cmd, TB.SendBotCommand(cmd))
end

-- Binds the targeted bot as the lead of your party's bots.
-- You stay in the party (it needs you to lead it) and the lead
-- bot takes the lead from you while the binding stands.
function TB.SendRunBind()
    local lead
    if TB.GetTargetScope then
        local _, bot = TB.GetTargetScope()
        lead = bot
    end
    if not lead then
        if TB.SetStatus then
            TB.SetStatus("Target a bot first: it leads the bound party.", "warn")
        end
        setFeedback("|cffff5050Bind:|r target your tank bot first; it leads the party.", "err")
        return false
    end
    -- "bind party <Lead>": the server names every bot of your party itself
    -- (hires included), so a bot this addon has no state for yet (a fresh
    -- hire) is never left out; an in-party bind that misses one is refused
    -- with "unnamed-bot". The party form implies inparty.
    -- A party bind leaves the raid behind: drop its layout with it.
    layout = nil
    return sendRun("commander bind party " .. lead)
end
function TB.SendRunUnbind()
    layout = nil
    return sendRun("commander unbind")
end

function TB.SendRunCommanderStatus()
    return sendRun("commander status")
end

function TB.SendRunList()
    if not TB.HasRunCapability() then return false end
    plansPending = true
    if TB.RefreshRunWindow then TB.RefreshRunWindow() end
    return sent("run list", TB.SendBotCommand("run list"))
end

function TB.SendRunStart(plan, fromKind, fromValue)
    if not TB.HasRunCapability() then return false end
    plan = TB.Trim(plan or "")
    local cmd = "run start"
    if plan ~= "" and plan ~= "-" then cmd = cmd .. " " .. plan end
    fromKind = TB.Trim(fromKind or "")
    fromValue = TB.Trim(fromValue or "")
    if (fromKind == "leg" or fromKind == "step") and fromValue ~= "" then
        cmd = cmd .. " from " .. fromKind .. " " .. fromValue
    end
    -- "Stop before the boss": a trash walk ends at the boss stand instead.
    -- The server refuses it for player-led runs, so only bot-led runs add it.
    if TB.GetRunStopBeforeBoss and TB.GetRunStopBeforeBoss() and TB.GetRunMode() ~= "player" then
        cmd = cmd .. " until boss"
    end
    if TB.GetRunMode() == "player" then
        cmd = cmd .. " player"
        -- A targeted bot is the run's puller; else the server takes the
        -- party's first tank bot (a player tank needs one named).
        if TB.GetTargetScope then
            local _, bot = TB.GetTargetScope()
            if bot then cmd = cmd .. " tank " .. bot end
        end
    end
    return sent(cmd, TB.SendBotCommand(cmd))
end

function TB.SendRunPause()
    return sendRun("run pause")
end

function TB.SendRunResume()
    return sendRun("run resume")
end

function TB.SendRunSkip()
    return sendRun("run skip")
end

function TB.SendRunStop(reason)
    if not TB.HasRunCapability() then return false end
    reason = TB.Trim(reason or "")
    -- The server keeps 80 printable characters (RunStopNote).
    reason = string.gsub(reason, "[%c|]", "")
    if string.len(reason) > 80 then reason = string.sub(reason, 1, 80) end
    reason = TB.Trim(reason)
    if reason == "" then return sent("run stop", TB.SendBotCommand("run stop")) end
    return sent("run stop", TB.SendBotCommand("run stop " .. reason))
end

function TB.SendRunStatus()
    return sendRun("run status")
end

-- The combat/move warn: any player order pauses a running run, so a click
-- on a gameplay action while a run is running says so on the status line.
-- Returns true when a running run was warned about.
function TB.WarnRunPause()
    if run and run.state == "running" and TB.GetRunMode() ~= "player" then
        if TB.SetStatus then
            TB.SetStatus("That order pauses the dungeon run (Resume to go on).", "warn")
        end
        return true
    end
    return false
end

-- ── window ────────────────────────────────────────────────────────────────
local win
local selectedPlan = nil
local planPage = 1
local planSearch = ""
local planZone = nil
-- In a dungeon with one plan per wing the zone name cannot tell the wing;
-- the server answers "run here" with the plan nearest the player.
local herePlan = nil
local hereAsked = false

function TB.NoteRunHere(plan)
    herePlan = plan
    if plan then selectedPlan = plan end
    if TB.RefreshRunWindow then TB.RefreshRunWindow() end
end
-- The search list is open (Change) or closed (the zone's plan only).
local planPicker = false
local stopReason = ""
-- "Stop before the boss": run start carries "until boss" (bot-led only).
local stopBeforeBoss = false

function TB.GetRunStopBeforeBoss()
    return stopBeforeBoss
end

function TB.SetRunStopBeforeBoss(on)
    stopBeforeBoss = on and true or false
    if TB.RefreshRunWindow then TB.RefreshRunWindow() end
end
local runMode = "bot"

function TB.GetRunMode()
    return runMode
end

function TB.SetRunMode(mode)
    runMode = (mode == "player") and "player" or "bot"
    if TB.RefreshRunWindow then TB.RefreshRunWindow() end
end

function TB.GetRunWindowOpen()
    return win and win:IsVisible() or false
end

function TB.GetRunSelectedPlan()
    return selectedPlan
end

function TB.SetRunSelectedPlan(name)
    selectedPlan = (name and name ~= "") and name or nil
    if TB.RefreshRunWindow then TB.RefreshRunWindow() end
end

function TB.SetRunStopReason(text)
    stopReason = text or ""
end

local function setTooltip(button, title, lines)
    button:SetScript("OnEnter", function(self, motion)
        GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
        local reason = TB.DisabledReason and TB.DisabledReason(self) or nil
        if reason then
            GameTooltip:SetText(reason)
            for _, line in ipairs(lines) do GameTooltip:AddLine(line, 0.65, 0.65, 0.65, 1) end
        else
            GameTooltip:SetText(title)
            for _, line in ipairs(lines) do GameTooltip:AddLine(line, 0.9, 0.9, 0.9, 1) end
        end
        GameTooltip:Show()
    end)
    button:SetScript("OnLeave", function(self) GameTooltip:Hide() end)
end

local function smallButton(parent, label, width, x, y, tipTitle, tip, onClick)
    local b = TB.StyleButton(CreateFrame("Button", nil, parent, "UIPanelButtonTemplate"))
    b:SetWidth(width); b:SetHeight(22)
    b:SetPoint("TOPLEFT", parent, "TOPLEFT", x, y)
    b:SetText(label)
    b:SetScript("OnClick", onClick)
    setTooltip(b, tipTitle, { tip })
    return b
end

local function lampColor(state)
    if state == "running" then return 0.30, 0.90, 0.45 end
    if state == "paused" then return 1.00, 0.82, 0.10 end
    if state == "done" then return 0.62, 0.60, 0.56 end
    return 0.45, 0.45, 0.45
end

local function createWindow()
    win = CreateFrame("Frame", "TortoiseBotsManagerRunWindow", TB.frame or UIParent, BackdropTemplateMixin and "BackdropTemplate" or nil)
    win:SetWidth(RW); win:SetHeight(500)
    win:SetFrameStrata("DIALOG")
    win:EnableMouse(true)
    win:SetMovable(true)
    win:SetClampedToScreen(true)
    win:RegisterForDrag("LeftButton")
    win:SetScript("OnDragStart", function(self, button) win:StartMoving() end)
    win:SetScript("OnDragStop", function(self)
        win:StopMovingOrSizing()
        -- 1.12-safe: StopMovingOrSizing detaches the anchor from the
        -- logical parent (see UI.lua drag header), so re-anchor with
        -- GetLeft/GetTop instead of ever calling GetPoint() after a drag.
        local left, top = win:GetLeft(), win:GetTop()
        if left and top then
            win:ClearAllPoints()
            win:SetPoint("TOPLEFT", UIParent, "BOTTOMLEFT", left, top)
        end
    end)
    if UISpecialFrames then table.insert(UISpecialFrames, "TortoiseBotsManagerRunWindow") end
    TB.ApplySurface(win, "window")
    TB.AddWindowHeader(win, 30)

    local title = win:CreateFontString(nil, "OVERLAY", "GameFontNormalLarge")
    title:SetPoint("TOPLEFT", win, "TOPLEFT", 12, -9)
    TB.StyleTitle(title, 14)
    title:SetWidth(RW - 50); title:SetJustifyH("LEFT")
    title:SetText("Dungeon run  |cff9d9d9dPreview|r")
    TB.SetTextColor(title, color("title"))

    local close = CreateFrame("Button", nil, win, "UIPanelCloseButton")
    TB.StyleCloseButton(close, -7, -6)
    close:SetScript("OnClick", function(self, button) TB.CloseRunWindow() end)

    local head = win:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    head:SetPoint("TOPLEFT", win, "TOPLEFT", 12, -36)
    head:SetWidth(RW - 24); head:SetJustifyH("LEFT")
    head:SetText("Your bots clear a dungeon plan by themselves.")
    TB.SetTextColor(head, color("muted"))

    -- Mode: who leads the run (tooltips say which role each one suits).
    local mode = win:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
    mode:SetPoint("TOPLEFT", win, "TOPLEFT", 12, -56)
    mode:SetText("MODE")
    TB.SetTextColor(mode, color("title"))
    win.modeBot = TB.StyleButton(CreateFrame("Button", nil, win, "UIPanelButtonTemplate"))
    win.modeBot.flatKind = "mode"
    -- A segmented switch: the two halves touch, the picked one is filled.
    win.modeBot:SetWidth(139); win.modeBot:SetHeight(24)
    win.modeBot:SetPoint("TOPLEFT", win, "TOPLEFT", 12, -73)
    win.modeBot:SetScript("OnClick", function(self, button) TB.SetRunMode("bot") end)
    setTooltip(win.modeBot, "Bots lead", {
        "Suggested when you play healer or DPS.",
        "A bot tank leads the way and pulls; you stay in the party and follow.",
        "Bind first (target the tank bot), then Start.",
        "Your own orders to the bots pause the run until Resume.",
    })
    win.modeYou = TB.StyleButton(CreateFrame("Button", nil, win, "UIPanelButtonTemplate"))
    win.modeYou.flatKind = "mode"
    win.modeYou:SetWidth(139); win.modeYou:SetHeight(24)
    win.modeYou:SetPoint("TOPLEFT", win, "TOPLEFT", 149, -73)
    win.modeYou:SetScript("OnClick", function(self, button) TB.SetRunMode("player") end)
    setTooltip(win.modeYou, "I lead", {
        "Suggested when you play the tank.",
        "You walk where you like; the bots pull the plan's packs near you,",
        "mark, crowd-control, rest and revive. Your orders never pause it.",
        "No Bind needed: Start binds your party. Target a bot to make it",
        "the puller (needed when no bot in your party is a tank).",
    })
    win.modeHint = win:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    win.modeHint:SetPoint("TOPLEFT", win, "TOPLEFT", 12, -100)
    win.modeHint:SetWidth(RW - 24); win.modeHint:SetJustifyH("LEFT")
    TB.SetTextColor(win.modeHint, color("muted"))

    -- Party: bind a lead bot + its group (or the whole raid), enter, status.
    local party = win:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
    party:SetPoint("TOPLEFT", win, "TOPLEFT", 12, -122)
    party:SetText("PARTY")
    TB.SetTextColor(party, color("title"))
    win.bind = smallButton(win, "Bind", 88, 12, -140,
        "Bind", "Bind your target as the lead bot, with its group beside it.",
        function() TB.SendRunBind() end)
    win.unbind = smallButton(win, "Unbind", 88, 104, -140,
        "Unbind", "Release the bound party (this ends a run).",
        function() TB.SendRunUnbind() end)
    win.cmdStatus = smallButton(win, "Status", 88, 196, -140,
        "Party status", "Ask who the bound group is.",
        function() TB.SendRunCommanderStatus() end)
    withFeedback(win.bind, "commander bind")
    withFeedback(win.unbind, "commander unbind")
    withFeedback(win.cmdStatus, "commander status")
    win.bindHint = win:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    win.bindHint:SetPoint("TOPLEFT", win, "TOPLEFT", 12, -166)
    win.bindHint:SetWidth(RW - 24); win.bindHint:SetJustifyH("LEFT")
    win.bindHint:SetText("Target the main tank, then Bind. The party must be grouped and you lead it.")
    TB.SetTextColor(win.bindHint, color("muted"))
    win.layout = win:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    win.layout:SetPoint("TOPLEFT", win, "TOPLEFT", 12, -180)
    win.layout:SetWidth(RW - 24); win.layout:SetJustifyH("LEFT")
    win.layout:SetText("")
    TB.SetTextColor(win.layout, color("muted"))
    -- Plan: the dungeon the player stands in picks its plan (or lists its
    -- wings); Change opens a search over every plan. Start takes the pick.
    local plan = win:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
    plan:SetPoint("TOPLEFT", win, "TOPLEFT", 12, -194)
    plan:SetText("PLAN")
    TB.SetTextColor(plan, color("title"))
    win.planPick = win:CreateFontString(nil, "OVERLAY", "GameFontHighlight")
    win.planPick:SetPoint("TOPLEFT", win, "TOPLEFT", 52, -193)
    win.planPick:SetWidth(156); win.planPick:SetJustifyH("LEFT")
    win.planToggle = smallButton(win, "Change", 76, 212, -188,
        "Change plan", "Search every plan and pick another one.",
        function() TB.SetRunPlanPicker(not planPicker) end)
    win.planHint = win:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    win.planHint:SetPoint("TOPLEFT", win, "TOPLEFT", 12, -212)
    win.planHint:SetWidth(RW - 24); win.planHint:SetJustifyH("LEFT")
    TB.SetTextColor(win.planHint, color("muted"))
    win.planSearch = CreateFrame("EditBox", "TortoiseBotsManagerRunPlanSearch", win, "InputBoxTemplate")
    TB.StyleEditBox(win.planSearch, "Search plans")
    win.planSearch:SetWidth(RW - 34); win.planSearch:SetHeight(20)
    win.planSearch:SetPoint("TOPLEFT", win, "TOPLEFT", 18, -228)
    win.planSearch:SetAutoFocus(false)
    win.planSearch:SetScript("OnEscapePressed", function(self) self:ClearFocus() end)
    win.planSearch:SetScript("OnEnterPressed", function(self) self:ClearFocus() end)
    win.planSearch:SetScript("OnTextChanged", function(self, userInput)
        planSearch = self:GetText() or ""
        planPage = 1
        TB.RefreshRunWindow()
    end)
    setTooltip(win.planSearch, "Search plans", { "Type part of a dungeon name, e.g. scarlet or kraul." })
    win.planRows = {}
    for i = 1, PROW do
        local row = TB.StyleButton(CreateFrame("Button", nil, win, "UIPanelButtonTemplate"))
        row:SetWidth(RW - 24); row:SetHeight(20)
        row:SetPoint("TOPLEFT", win, "TOPLEFT", 12, -254 - (i - 1) * 22)
        row:SetScript("OnClick", function(self, button)
            if self.planName then
                planPicker = false
                TB.SetRunSelectedPlan(self.planName)
            end
        end)
        table.insert(win.planRows, row)
    end
    win.planEmpty = win:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    win.planEmpty:SetPoint("TOPLEFT", win, "TOPLEFT", 12, -254)
    win.planEmpty:SetWidth(RW - 24); win.planEmpty:SetJustifyH("CENTER")
    TB.SetTextColor(win.planEmpty, color("muted"))
    win.plans = smallButton(win, "Reload", 88, 12, -256 - PROW * 22,
        "Reload plans", "Load the dungeon plans from the server again.",
        function() TB.SendRunList() end)
    win.planPrev = TB.StyleButton(CreateFrame("Button", nil, win, "UIPanelButtonTemplate"))
    win.planPrev:SetWidth(26); win.planPrev:SetHeight(22)
    win.planPrev:SetPoint("TOPLEFT", win, "TOPLEFT", 104, -256 - PROW * 22)
    win.planPrev:SetText("<")
    win.planPrev:SetScript("OnClick", function(self, button) planPage = planPage - 1; TB.RefreshRunWindow() end)
    win.planNext = TB.StyleButton(CreateFrame("Button", nil, win, "UIPanelButtonTemplate"))
    win.planNext:SetWidth(26); win.planNext:SetHeight(22)
    win.planNext:SetPoint("TOPLEFT", win, "TOPLEFT", 212, -256 - PROW * 22)
    win.planNext:SetText(">")
    win.planNext:SetScript("OnClick", function(self, button) planPage = planPage + 1; TB.RefreshRunWindow() end)
    win.planPageText = win:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    win.planPageText:SetPoint("TOPLEFT", win, "TOPLEFT", 132, -260 - PROW * 22)
    win.planPageText:SetWidth(78); win.planPageText:SetJustifyH("CENTER")
    TB.SetTextColor(win.planPageText, color("muted"))
    win:RegisterEvent("ZONE_CHANGED_NEW_AREA")
    win:SetScript("OnEvent", function(self, event, ...)
        herePlan = nil
        hereAsked = false
        TB.RefreshRunWindow()
    end)

    -- Controls: Start / Pause-Resume / Skip / Stop + reason.
    -- Everything below the plan hangs off win.lower, which the plan section
    -- moves down when it opens its list (layoutPlanSection).
    win.lower = CreateFrame("Frame", nil, win, BackdropTemplateMixin and "BackdropTemplate" or nil)
    win.lower:SetWidth(RW); win.lower:SetHeight(1)
    local lower = win.lower
    win.lower:SetPoint("TOPLEFT", win, "TOPLEFT", 0, -240)
    local ctlY = 0
    local ctl = win:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
    ctl:SetPoint("TOPLEFT", lower, "TOPLEFT", 12, ctlY)
    ctl:SetText("CONTROLS")
    TB.SetTextColor(ctl, color("title"))
    win.start = smallButton(lower, "Start", 88, 12, ctlY - 18,
        "Start", "Start the picked plan (or the plan of the lead bot's map).",
        function() TB.SendRunStart(selectedPlan) end)
    win.start.flatKind = "primary"
    TB.PaintButton(win.start)
    win.pause = smallButton(lower, "Pause", 88, 104, ctlY - 18,
        "Pause", "Pause the run; the bots hold what they do.",
        function() TB.SendRunPause() end)
    win.resume = smallButton(lower, "Resume", 88, 104, ctlY - 18,
        "Resume", "Go on with the paused run (regroups first).",
        function() TB.SendRunResume() end)
    win.skip = smallButton(lower, "Skip", 88, 196, ctlY - 18,
        "Skip", "Leave out the current step and go on.",
        function() TB.SendRunSkip() end)
    win.stop = smallButton(lower, "Stop", 88, 12, ctlY - 44,
        "Stop", "End the run; the bots stay where they are, still bound.",
        function() TB.SendRunStop(stopReason) end)
    withFeedback(win.start, "run start")
    withFeedback(win.pause, "run pause")
    withFeedback(win.resume, "run resume")
    withFeedback(win.skip, "run skip")
    withFeedback(win.stop, "run stop")
    -- Stop-before-boss: the next Start carries "until boss" (bot-led only).
    win.untilBoss = CreateFrame("CheckButton", "TortoiseBotsManagerRunUntilBoss", lower, "UICheckButtonTemplate")
    TB.StyleCheckButton(win.untilBoss)
    win.untilBoss:SetWidth(20); win.untilBoss:SetHeight(20)
    win.untilBoss:SetPoint("TOPLEFT", lower, "TOPLEFT", 108, ctlY - 44)
    win.untilBoss:SetScript("OnClick", function(self, button)
        TB.SetRunStopBeforeBoss(self:GetChecked() and true or false)
    end)
    setTooltip(win.untilBoss, "Stop before the boss", {
        "The next Start ends the run before the first boss step,",
        "so a trash walk stops at the boss stand.",
        "Bots lead only: a player-led Start never carries it.",
    })
    win.untilLabel = lower:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    win.untilLabel:SetPoint("LEFT", win.untilBoss, "RIGHT", 2, 0)
    win.untilLabel:SetWidth(110); win.untilLabel:SetJustifyH("LEFT")
    win.untilLabel:SetText("Stop before boss")
    TB.SetTextColor(win.untilLabel, color("muted"))
    win.stopBox = CreateFrame("EditBox", "TortoiseBotsManagerRunStopBox", win, "InputBoxTemplate")
    TB.StyleEditBox(win.stopBox, "Optional stop reason", true)
    win.stopBox:SetWidth(RW - 24); win.stopBox:SetHeight(20)
    win.stopBox:SetPoint("TOPLEFT", lower, "TOPLEFT", 12, ctlY - 70)
    win.stopBox:SetAutoFocus(false)
    win.stopBox:SetScript("OnEscapePressed", function(self) self:ClearFocus() end)
    win.stopBox:SetScript("OnEnterPressed", function(self) self:ClearFocus() end)
    win.stopBox:SetScript("OnTextChanged", function(self, userInput)
        stopReason = self:GetText() or ""
    end)
    setTooltip(win.stopBox, "Stop reason", { "Optional: why the run ends (shown in the note)." })
    -- What the last click did: sent, then the server's answer.
    win.feedback = win:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    win.feedback:SetPoint("TOPLEFT", lower, "TOPLEFT", 12, ctlY - 94)
    win.feedback:SetText("")

    -- Status: plan, state lamp, step x/y progress, leg, phase, note.
    local stY = ctlY - 126
    local st = win:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
    st:SetPoint("TOPLEFT", lower, "TOPLEFT", 12, stY)
    st:SetText("STATUS")
    TB.SetTextColor(st, color("title"))
    win.runLamp = win:CreateTexture(nil, "OVERLAY")
    win.runLamp:SetWidth(8); win.runLamp:SetHeight(8)
    win.runLamp:SetPoint("TOPLEFT", lower, "TOPLEFT", 12, stY - 22)
    win.runState = win:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    win.runState:SetPoint("LEFT", win.runLamp, "RIGHT", 4, 0)
    win.runState:SetWidth(112); win.runState:SetJustifyH("LEFT")
    win.runStep = win:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    win.runStep:SetPoint("TOPLEFT", lower, "TOPLEFT", 140, stY - 21)
    win.runStep:SetWidth(RW - 152); win.runStep:SetJustifyH("RIGHT")
    win.runBar = CreateFrame("Frame", nil, win, BackdropTemplateMixin and "BackdropTemplate" or nil)
    win.runBar:SetWidth(RW - 24); win.runBar:SetHeight(10)
    win.runBar:SetPoint("TOPLEFT", lower, "TOPLEFT", 12, stY - 38)
    -- A 10px bar is thinner than the 11px tooltip border edgeSize, so a
    -- plain dark backing replaces the tooltip backdrop here.
    local barBg = win.runBar:CreateTexture(nil, "BACKGROUND")
    barBg:SetAllPoints(win.runBar)
    TB.SetColorTexture(barBg, 0.14, 0.14, 0.17, 1)
    win.runFill = win.runBar:CreateTexture(nil, "ARTWORK")
    win.runFill:SetHeight(6)
    win.runLeg = win:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    win.runLeg:SetPoint("TOPLEFT", lower, "TOPLEFT", 12, stY - 52)
    win.runLeg:SetWidth(RW - 24); win.runLeg:SetJustifyH("LEFT")
    win.runPhase = win:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    win.runPhase:SetPoint("TOPLEFT", lower, "TOPLEFT", 12, stY - 66)
    win.runPhase:SetWidth(RW - 24); win.runPhase:SetJustifyH("LEFT")
    win.runNote = win:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    win.runNote:SetPoint("TOPLEFT", lower, "TOPLEFT", 12, stY - 80)
    win.runNote:SetWidth(RW - 24); win.runNote:SetJustifyH("LEFT")
    TB.SetTextColor(win.runNote, color("muted"))
    -- The stop-before-boss label gets its own line: it never wraps the
    -- phase line onto the note.
    win.runStop = win:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    win.runStop:SetPoint("TOPLEFT", lower, "TOPLEFT", 12, stY - 94)
    win.runStop:SetWidth(RW - 24); win.runStop:SetJustifyH("LEFT")
    win.runStop:SetText("")
    win.warn = win:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    win.warn:SetPoint("TOPLEFT", lower, "TOPLEFT", 12, stY - 122)
    win.warn:SetWidth(RW - 24); win.warn:SetJustifyH("LEFT")
    win.warn:SetText("Your orders pause the run until Resume.")
    TB.SetTextColor(win.warn, color("muted"))

    win:Hide()
    TB.runWindow = win
end

-- Plan names are lower_snake ("scarlet_library"); the client's zone text is
-- "Scarlet Monastery". Both compare as lower-case letters and digits with a
-- leading "the" dropped; a zone whose name differs from its plans' names
-- maps to their common prefix here.
local ZONE_PLAN_PREFIX = {
    stockade = "stormwindstockade",
    templeofatalhakkar = "sunkentemple",
    blackrockspire = "lowerblackrockspire",
    scarletmonastery = "scarlet",
}
local PLAN_TITLE = { zulfarrak = "Zul'Farrak" }

local function planKey(text)
    local key = string.lower(text or "")
    key = string.gsub(key, "^the[%s_]+", "")
    return (string.gsub(key, "[^%l%d]", ""))
end

function TB.RunPlanTitle(name)
    if PLAN_TITLE[name] then return PLAN_TITLE[name] end
    local title = string.gsub(name or "", "_", " ")
    return (string.gsub(title, "(%a)(%w*)", function(a, b) return string.upper(a) .. b end))
end

-- The plans of the zone the player stands in (a dungeon with one plan per
-- wing gives several), in the server's order.
function TB.GetZoneRunPlans()
    local zone = GetRealZoneText and GetRealZoneText() or ""
    local key = planKey(zone)
    if key == "" then return {}, zone end
    local prefix = ZONE_PLAN_PREFIX[key] or key
    local out = {}
    for _, plan in ipairs(plans) do
        if string.sub(planKey(plan.name), 1, string.len(prefix)) == prefix then table.insert(out, plan) end
    end
    return out, zone
end

-- The raid plans the server ships (the ten migrations plus UBRS and Onyxia,
-- whose rows the world data references): same "run list" reply, shown after
-- the dungeon plans so a player finds them. Anything else over 200 steps
-- groups with them: a raid-length plan by size alone.
local RAID_PLAN_NAMES = {
    molten_core = true, blackwing_lair = true, ruins_of_ahnqiraj = true,
    temple_of_ahnqiraj = true, naxxramas = true, zul_gurub = true,
    emerald_sanctum = true, timbermaw_hold = true, lower_karazhan_halls = true,
    upper_karazhan_halls = true, upper_blackrock_spire = true,
    onyxias_lair = true,
}

-- 200 steps: below every shipped plan, so only unlisted future raid-length
-- plans group by size (known dungeons stay dungeon plans whatever the size).
local RAID_PLAN_STEPS = 200

function TB.IsRaidRunPlan(name, steps)
    if RAID_PLAN_NAMES[name] then return true end
    return (tonumber(steps) or 0) > RAID_PLAN_STEPS
end
-- What the list shows: the search's matches, else the zone's plans first,
-- raid plans after dungeon plans.
local function visiblePlans()
    local here, zone = TB.GetZoneRunPlans()
    local query = planKey(planSearch)
    local out = {}
    if query ~= "" then
        for _, plan in ipairs(plans) do
            if string.find(planKey(plan.name), query, 1, true) then table.insert(out, plan) end
        end
        return out, here, zone
    end
    local seen = {}
    for _, plan in ipairs(here) do table.insert(out, plan); seen[plan.name] = true end
    local raids = {}
    for _, plan in ipairs(plans) do
        if not seen[plan.name] then
            if TB.IsRaidRunPlan(plan.name, plan.steps) then table.insert(raids, plan)
            else table.insert(out, plan) end
            seen[plan.name] = true
        end
    end
    for _, plan in ipairs(raids) do table.insert(out, plan) end
    return out, here, zone
end
-- Height of everything hung off win.lower (controls, answer, status).
local LOWER_H = 274

local function placeRows(top, count)
    for i, row in ipairs(win.planRows) do
        row:ClearAllPoints()
        row:SetPoint("TOPLEFT", win, "TOPLEFT", 12, top - (i - 1) * 22)
        if i > count then
            row.planName = nil
            row:Hide()
        end
    end
end

local function fillRow(row, plan)
    row.planName = plan.name
    -- One line per row: name + steps (+ unsupported tail). The map
    -- lives in the tooltip: even the longest plan name must fit.
    local text = TB.RunPlanTitle(plan.name) .. " · " .. tostring(plan.steps or 0) .. " steps"
    if (plan.unsupported or 0) > 0 then
        text = text .. " · " .. plan.unsupported .. " unsupported"
    end
    if plan.name == selectedPlan then text = "|cffffd200" .. text .. "|r" end
    row:SetText(text)
    setTooltip(row, TB.RunPlanTitle(plan.name), {
        plan.name .. " · map " .. tostring(plan.map or "?") .. " · " .. tostring(plan.steps or 0) .. " steps.",
        "Click: pick this plan for Start.",
    })
    row:Show()
    row:Enable()
end

local function findPlan(name)
    for _, plan in ipairs(plans) do
        if plan.name == name then return plan end
    end
    return nil
end

local function renderPlans()
    local shown, here, zone = visiblePlans()
    -- On entering a zone with plans: its one plan is picked, or a pick from
    -- elsewhere is dropped so Start never runs another dungeon's plan.
    if zone ~= planZone then
        herePlan = nil
        hereAsked = false
    end
    -- Inside an instance (or with several plans for the zone: wings) the
    -- server says which plan the player stands in; the zone name may not
    -- match a plan name, and one zone can hold several wings.
    local inInstance = IsInInstance and IsInInstance()
    if (inInstance or #here > 1) and #plans > 0 and not herePlan and not hereAsked
        and TB.HasRunCapability() then
        hereAsked = true
        TB.SendBotCommand("run here")
    end
    if herePlan then
        local one = findPlan(herePlan)
        if one then here = { one } end
    end
    if zone ~= planZone and #here > 0 then
        local keep = false
        for _, plan in ipairs(here) do
            if plan.name == selectedPlan then keep = true end
        end
        if not keep then selectedPlan = #here == 1 and here[1].name or nil end
    end
    if #plans > 0 then planZone = zone end

    local nHere = #here
    local picked = selectedPlan and findPlan(selectedPlan)
    win.planPick:SetText(picked and TB.RunPlanTitle(picked.name) or "|cffff5050none|r")
    win.planToggle:SetText(planPicker and "Done" or "Change")
    local listTop, bottom
    if planPicker then
        win.planSearch:Show()
        listTop = -254
        local count = #shown
        local pages = math.max(1, math.ceil(count / PROW))
        if planPage > pages then planPage = pages end
        if planPage < 1 then planPage = 1 end
        placeRows(listTop, PROW)
        for i, row in ipairs(win.planRows) do
            local plan = shown[(planPage - 1) * PROW + i]
            if plan then fillRow(row, plan) else row.planName = nil; row:SetText(""); row:Hide() end
        end
        win.planPageText:SetText(planPage .. " / " .. pages)
        win.planPageText:Show(); win.planPrev:Show(); win.planNext:Show(); win.plans:Show()
        if planPage > 1 then win.planPrev:Enable() else win.planPrev:Disable() end
        if planPage < pages then win.planNext:Enable() else win.planNext:Disable() end
        if plansPending then
            win.plans:SetText("Asking…")
            win.plans:Disable()
        else
            win.plans:SetText("Reload")
            win.plans:Enable()
        end
        if #plans == 0 then
            win.planEmpty:SetText("No plans yet: Reload asks the server.")
            win.planEmpty:Show()
        elseif count == 0 then
            win.planEmpty:SetText("No plan matches the search.")
            win.planEmpty:Show()
        else
            win.planEmpty:Hide()
        end
        if planKey(planSearch) ~= "" then
            win.planHint:SetText(count .. " of " .. #plans .. " plans match.")
        else
            win.planHint:SetText("Type part of a name, then click a plan.")
        end
        bottom = listTop - PROW * 22 - 26
    else
        win.planSearch:Hide()
        win.planPageText:Hide(); win.planPrev:Hide(); win.planNext:Hide(); win.plans:Hide()
        win.planEmpty:Hide()
        listTop = -228
        -- A dungeon with wings lists just its plans to pick from.
        local wings = nHere > 1 and nHere or 0
        if wings > PROW then wings = PROW end
        placeRows(listTop, wings)
        for i = 1, wings do fillRow(win.planRows[i], here[i]) end
        if #plans == 0 then
            win.planHint:SetText(plansPending and "Loading the plans..." or "No plans loaded: Change, then Reload.")
        elseif nHere == 1 and herePlan then
            win.planHint:SetText("|cff40ff40Detected from where you stand.|r Wrong? Change.")
        elseif nHere == 1 then
            win.planHint:SetText("|cff40ff40In " .. zone .. ".|r Wrong plan? Change.")
        elseif nHere > 1 then
            win.planHint:SetText("|cff40ff40In " .. zone .. ":|r pick a wing" .. (hereAsked and " (asking the server...)" or "."))
        elseif picked then
            win.planHint:SetText("Picked from the list. Change to pick another.")
        else
            win.planHint:SetText("No dungeon here: Start uses the lead bot's dungeon.")
        end
        bottom = wings > 0 and (listTop - wings * 22 - 4) or -224
    end
    win.lower:ClearAllPoints()
    win.lower:SetPoint("TOPLEFT", win, "TOPLEFT", 0, bottom - 10)
    -- At least as tall as the main window, so it reads as its extension.
    local mainH = TB.frame and TB.frame.GetHeight and TB.frame:GetHeight() or 0
    win:SetHeight(math.max(-(bottom - 10) + LOWER_H, mainH or 0))
end

function TB.SetRunPlanPicker(open)
    planPicker = open and true or false
    if TB.RefreshRunWindow then TB.RefreshRunWindow() end
end

-- ── Dungeon tab (main window): what the modes are, the run at a glance and
-- the way into the run window, which is too tall for the tab itself.
local tab

function TB.CreateRunTab(parent)
    tab = CreateFrame("Frame", nil, parent, BackdropTemplateMixin and "BackdropTemplate" or nil)
    tab:SetPoint("TOPLEFT", parent, "TOPLEFT", 0, 0)
    local tw = (TB.UI and TB.UI.Grid and TB.UI.Grid.CONTENT_W) or 552
    local th = (TB.UI and TB.UI.Grid and TB.UI.Grid.CONTENT_H) or 434
    tab:SetWidth(tw); tab:SetHeight(th)

    if TB.UI and TB.UI.CreateHeading then
        TB.UI.CreateHeading(tab, "Dungeon run", "Automated clearing by dungeon plan")
    end

    local modesCard = TB.UI.CreateCard(tab, "LEADERSHIP MODES", tw, 126, { y = -28, line = true })
    local function cardText(card, font, y, text, col)
        local fs = card:CreateFontString(nil, "OVERLAY", font)
        fs:SetPoint("TOPLEFT", card, "TOPLEFT", 10, y)
        fs:SetWidth(tw - 20); fs:SetJustifyH("LEFT")
        fs:SetText(text or "")
        if col then TB.SetTextColor(fs, color(col)) end
        return fs
    end
    local inner = tw - 20
    local modeW = math.floor((inner - 6) / 2)
    local function modeButton(label, x, mode, tip)
        local b = TB.UI.CreateButton(modesCard, label, modeW, 22, {
            x = x, y = -24,
            tip = tip,
            tipTitle = label,
            onClick = function(self, button) TB.SetRunMode(mode) end,
        })
        b.flatKind = "mode"
        TB.PaintButton(b)
        return b
    end
    tab.modeBot = modeButton("Bots lead", 10, "bot",
        "A bot tank leads and pulls; you stay in the party. Best when you heal or deal damage.")
    tab.modeYou = modeButton("I lead", 10 + modeW + 6, "player",
        "You walk where you like; bots pull the packs near you. Best when you tank.")
    tab.modeHint = cardText(modesCard, "GameFontHighlightSmall", -50, "", "muted")
    local bindW = math.floor((inner - 10) / 3)
    tab.bind = TB.UI.CreateButton(modesCard, "Bind", bindW, 22, {
        x = 10, y = -70,
        tip = "Bind your target as the lead bot, with its group beside it.",
        tipTitle = "Bind",
        onClick = function(self, button) TB.SendRunBind() end,
    })
    tab.unbind = TB.UI.CreateButton(modesCard, "Unbind", bindW, 22, {
        x = 10 + bindW + 5, y = -70,
        tip = "Release the bound party (this ends a run).",
        tipTitle = "Unbind",
        onClick = function(self, button) TB.SendRunUnbind() end,
    })
    tab.cmdStatus = TB.UI.CreateButton(modesCard, "Status", bindW, 22, {
        x = 10 + (bindW + 5) * 2, y = -70,
        tip = "Ask who the bound group is.",
        tipTitle = "Party status",
        onClick = function(self, button) TB.SendRunCommanderStatus() end,
    })
    withFeedback(tab.bind, "commander bind")
    withFeedback(tab.unbind, "commander unbind")
    withFeedback(tab.cmdStatus, "commander status")
    tab.planPick = modesCard:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    tab.planPick:SetPoint("TOPLEFT", modesCard, "TOPLEFT", 10, -101)
    tab.planPick:SetWidth(tw - 120); tab.planPick:SetJustifyH("LEFT")
    tab.planPick:SetText("Plan: Auto")
    tab.planToggle = TB.UI.CreateButton(modesCard, "Change plan", 102, 22, {
        point = "TOPRIGHT", relTo = modesCard, relPoint = "TOPRIGHT", x = -10, y = -94,
        tip = "Search every plan and pick another one.",
        tipTitle = "Change plan",
        onClick = function(self, button)
            if TB.OpenRunWindow then TB.OpenRunWindow() end
            if TB.SetRunPlanPicker then TB.SetRunPlanPicker(true) end
        end,
    })

    local runCard = TB.UI.CreateCard(tab, "CURRENT RUN", tw, 206, { y = -162, line = true })
    local lamp = runCard:CreateTexture(nil, "OVERLAY")
    lamp:SetWidth(10); lamp:SetHeight(10)
    lamp:SetPoint("TOPLEFT", runCard, "TOPLEFT", 10, -29)
    TB.SetColorTexture(lamp, 0.55, 0.55, 0.55, 1)
    tab.lamp = lamp

    local stateFs = runCard:CreateFontString(nil, "OVERLAY", "GameFontNormal")
    stateFs:SetPoint("LEFT", lamp, "RIGHT", 8, 0)
    stateFs:SetWidth(tw - 40); stateFs:SetJustifyH("LEFT")
    stateFs:SetText("No run.")
    tab.state = stateFs

    tab.note = cardText(runCard, "GameFontHighlightSmall", -48,
        "Choose a plan and mode in the run window, then Start.", "muted")

    local bar = CreateFrame("Frame", nil, runCard, BackdropTemplateMixin and "BackdropTemplate" or nil)
    bar:SetWidth(tw - 20); bar:SetHeight(8)
    bar:SetPoint("TOPLEFT", runCard, "TOPLEFT", 10, -72)
    local barBg = bar:CreateTexture(nil, "BACKGROUND")
    barBg:SetAllPoints(bar)
    TB.SetColorTexture(barBg, 0.14, 0.14, 0.17, 1)
    local barFill = bar:CreateTexture(nil, "ARTWORK")
    barFill:SetHeight(6)
    barFill:SetPoint("LEFT", bar, "LEFT", 1, 0)
    barFill:SetWidth(1)
    barFill:Hide()
    tab.bar = bar
    tab.barFill = barFill
    tab.barInner = tw - 22

    tab.step = cardText(runCard, "GameFontHighlightSmall", -88, "", "muted")

    local function quickButton(label, x, tipTitle, tip, fn)
        return TB.UI.CreateButton(runCard, label, 128, 24, {
            x = x, y = -108,
            tip = tip,
            tipTitle = tipTitle,
            onClick = function(self, button) fn() end,
        })
    end
    tab.start = quickButton("Start", 10, "Start",
        "Start the selected plan (or the lead bot's dungeon).",
        function() TB.SendRunStart(TB.GetRunSelectedPlan()) end)
    tab.start.flatKind = "primary"
    TB.PaintButton(tab.start)
    tab.pause = quickButton("Pause", 144, "Pause",
        "Pause the run; the bots hold what they do.",
        function() TB.SendRunPause() end)
    tab.resume = quickButton("Resume", 144, "Resume",
        "Go on with the paused run (regroups first).",
        function() TB.SendRunResume() end)
    tab.skip = quickButton("Skip", 278, "Skip",
        "Leave out the current step and go on.",
        function() TB.SendRunSkip() end)
    tab.stop = quickButton("Stop", 412, "Stop",
        "End the run; the bots stay where they are, still bound.",
        function() TB.SendRunStop("") end)
    withFeedback(tab.start, "run start")
    withFeedback(tab.pause, "run pause")
    withFeedback(tab.resume, "run resume")
    withFeedback(tab.skip, "run skip")
    withFeedback(tab.stop, "run stop")

    tab.hint = cardText(runCard, "GameFontHighlightSmall", -140,
        "Start uses the selected plan; point at a bot or use Bind to lead the party.", "faint")

    tab.open = TB.UI.CreateButton(runCard, "Open run window", 172, 24, {
        point = "BOTTOMLEFT",
        relTo = runCard,
        relPoint = "BOTTOMLEFT",
        x = 10, y = 14,
        onClick = function(self, button)
            if TB.GetRunWindowOpen and TB.GetRunWindowOpen() then
                TB.CloseRunWindow()
            else
                TB.OpenRunWindow()
            end
        end,
        tip = "Toggle the Dungeon Run side drawer to choose a plan, change mode and control the run.",
        tipTitle = "Run window",
    })
    tab.open.flatKind = "mode"
    TB.PaintButton(tab.open)
    tab:Hide()
    return tab
end

function TB.RefreshRunTab()
    if not tab then return end
    local st = run
    local state = st and st.state or "none"
    local r, g, b = lampColor(state)
    if tab.lamp then TB.SetColorTexture(tab.lamp, r, g, b, 1) end
    local live = state == "running" or state == "paused"
    local running = state == "running"
    if not st or state == "none" then
        tab.state:SetText("No run.")
        tab.note:SetText("Choose a plan and mode here, then Start.")
        tab.step:SetText("Idle.")
        if tab.barFill then tab.barFill:Hide() end
    else
        tab.state:SetText(TB.RunPlanTitle(st.plan) .. " · " .. string.gsub(state, "^%l", string.upper))
        tab.note:SetText(st.note or "")
        local steps = tonumber(st.steps) or 0
        local step = tonumber(st.step) or 0
        local frac = steps > 0 and step / steps or 0
        if frac < 0 then frac = 0 end
        if frac > 1 then frac = 1 end
        if tab.barFill then
            if steps > 0 then
                tab.barFill:SetPoint("LEFT", tab.bar, "LEFT", 1, 0)
                tab.barFill:SetWidth(math.max(1, math.floor((tab.barInner or 494) * frac + 0.5)))
                TB.SetColorTexture(tab.barFill, r, g, b, 1)
                tab.barFill:Show()
            else
                tab.barFill:Hide()
            end
        end
        local parts = {}
        table.insert(parts, steps > 0 and ("Step " .. step .. " of " .. steps) or "Step -")
        if st.leg and st.leg ~= "-" then table.insert(parts, "leg " .. st.leg) end
        if st.kind and st.kind ~= "-" then table.insert(parts, st.kind) end
        if st.phase and st.phase ~= "-" then table.insert(parts, st.phase) end
        tab.step:SetText(table.concat(parts, " · "))
    end
    if tab.start then
        if live then
            tab.start:Disable()
            TB.SetDisabledReason(tab.start, "A run is already in progress.")
        else
            tab.start:Enable()
            TB.SetDisabledReason(tab.start, nil)
        end
    end
    if tab.pause and tab.resume then
        if running then
            tab.pause:Show()
            tab.resume:Hide()
            tab.pause:Enable()
            TB.SetDisabledReason(tab.pause, nil)
            TB.SetDisabledReason(tab.resume, nil)
        else
            tab.pause:Hide()
            tab.resume:Show()
            if state == "paused" then
                tab.resume:Enable()
                TB.SetDisabledReason(tab.resume, nil)
            else
                tab.resume:Disable()
                TB.SetDisabledReason(tab.resume, "The run is not paused.")
            end
            TB.SetDisabledReason(tab.pause, nil)
        end
    end
    if tab.skip then
        if live then
            tab.skip:Enable()
            TB.SetDisabledReason(tab.skip, nil)
        else
            tab.skip:Disable()
            TB.SetDisabledReason(tab.skip, "Start a run first.")
        end
    end
    if tab.stop then
        if live then
            tab.stop:Enable()
            TB.SetDisabledReason(tab.stop, nil)
        else
            tab.stop:Disable()
            TB.SetDisabledReason(tab.stop, "There is no run to stop.")
        end
    end
    if tab.open then
        tab.open:SetText((TB.GetRunWindowOpen and TB.GetRunWindowOpen()) and "Hide run window" or "Open run window")
    end
    -- Leadership, Bind and Plan live on the tab too; keep them in sync with
    -- the floating run HUD and the selected plan.
    local playerLed = runMode == "player"
    if tab.modeBot then
        local offColor = live and "|cff858585" or "|cffd8d3c8"
        tab.modeBot:SetText(playerLed and (offColor .. "Bots lead|r") or "|cffffffffBots lead|r")
        tab.modeYou:SetText(playerLed and "|cffffffffI lead|r" or (offColor .. "I lead|r"))
        TB.SetButtonActive(tab.modeBot, not playerLed)
        TB.SetButtonActive(tab.modeYou, playerLed)
        if live then
            tab.modeBot:Disable(); tab.modeYou:Disable()
            TB.SetDisabledReason(tab.modeBot, "Stop the run to change leadership.")
            TB.SetDisabledReason(tab.modeYou, "Stop the run to change leadership.")
        else
            tab.modeBot:Enable(); tab.modeYou:Enable()
            TB.SetDisabledReason(tab.modeBot, nil)
            TB.SetDisabledReason(tab.modeYou, nil)
        end
    end
    if tab.modeHint then
        tab.modeHint:SetText(playerLed and "You lead; bots pull near you. Best for tanks."
            or "A bot tank leads. Best for healers and DPS.")
    end
    if tab.bind then
        if playerLed then
            tab.bind:Disable()
            TB.SetDisabledReason(tab.bind, "Your lead style has no lead bot to bind.")
        elseif live then
            tab.bind:Disable()
            TB.SetDisabledReason(tab.bind, "Stop the run before binding another party.")
        else
            tab.bind:Enable()
            TB.SetDisabledReason(tab.bind, nil)
        end
    end
    if tab.unbind then
        tab.unbind:Enable()
        TB.SetDisabledReason(tab.unbind, nil)
    end
    if tab.planPick then
        local picked = selectedPlan and TB.RunPlanTitle(selectedPlan) or "Auto (lead bot's dungeon)"
        tab.planPick:SetText("Plan: " .. picked)
    end
end

function TB.RefreshRunWindow()
    TB.RefreshRunTab()
    if not win or not win:IsVisible() then return end
    renderPlans()
    local st = run or { state = "none", plan = "-", step = 0, steps = 0,
        leg = "-", kind = "-", phase = "-", note = "no run" }
    local r, g, b = lampColor(st.state)
    TB.SetColorTexture(win.runLamp, r, g, b, 1)
    local stateWord = st.state == "none" and "No run"
        or string.gsub(st.state or "none", "^%l", string.upper)
    local planText = (st.plan and st.plan ~= "") and st.plan or "-"
    if planText ~= "-" then planText = TB.RunPlanTitle(planText) end
    win.runState:SetText(planText .. " · " .. stateWord)
    if (st.steps or 0) > 0 then
        win.runStep:SetText("Step " .. tostring(st.step or 0) .. " of " .. tostring(st.steps))
        local frac = (st.step or 0) / st.steps
        if frac < 0 then frac = 0 end
        if frac > 1 then frac = 1 end
        win.runFill:SetWidth(math.floor((RW - 28) * frac + 0.5))
        win.runFill:SetPoint("LEFT", win.runBar, "LEFT", 2, 0)
        TB.SetColorTexture(win.runFill, r, g, b, 1)
        win.runFill:Show()
    else
        win.runStep:SetText("-")
        win.runFill:Hide()
    end
    win.runLeg:SetText("Leg: " .. (st.leg or "-") .. "   Step: " .. (st.kind or "-"))
    local phase = "Phase: " .. (st.phase or "-")
    if st.left then phase = phase .. "   Left: " .. tostring(st.left) end
    if st.speed then phase = phase .. "   Speed: " .. tostring(st.speed) end
    win.runPhase:SetText(phase)
    win.runStop:SetText(st.untilStop and ("Stop: " .. st.untilStop) or "")
    win.runNote:SetText(st.note or "-")
    -- Controls follow the state: Start only with no run, Pause only while
    -- running, Resume/Skip only with a live run, Stop while one goes.
    local live = st.state == "running" or st.state == "paused"
    local running = st.state == "running"
    if live then
        win.start:Disable()
        TB.SetDisabledReason(win.start, "A run is already in progress.")
    else
        win.start:Enable()
        TB.SetDisabledReason(win.start, nil)
    end
    if running then
        win.pause:Show()
        win.resume:Hide()
        win.pause:Enable()
        TB.SetDisabledReason(win.pause, nil)
        TB.SetDisabledReason(win.resume, nil)
    else
        win.pause:Hide()
        win.resume:Show()
        if st.state == "paused" then
            win.resume:Enable()
            TB.SetDisabledReason(win.resume, nil)
        else
            win.resume:Disable()
            TB.SetDisabledReason(win.resume, "The run is not paused.")
        end
        TB.SetDisabledReason(win.pause, nil)
    end
    if live then
        win.skip:Enable()
        TB.SetDisabledReason(win.skip, nil)
    else
        win.skip:Disable()
        TB.SetDisabledReason(win.skip, "Start a run first.")
    end
    win.feedback:SetText(feedback and feedback.text or "|cff9d9d9dClick a button: the server's answer shows here.|r")
    -- The raid bind's layout: one compact line once the server applied it.
    -- (A FontString takes no tooltip: the Bind-raid button explains the line.)
    if layout and layout.warning and not layout.tanks then
        win.layout:SetText("|cffffb040" .. layout.warning .. "|r")
    elseif layout and layout.tanks then
        local text = "Main " .. shortTanks(layout)
        if layout.warning then text = text .. " · |cffffb040" .. layout.warning .. "|r" end
        win.layout:SetText(text)
    else
        win.layout:SetText("")
    end
    local playerLed = runMode == "player"
    -- Switch look: the picked mode is framed and lit, the other one muted.
    local offColor = live and "|cff858585" or "|cffd8d3c8"
    win.modeBot:SetText(playerLed and (offColor .. "Bots lead|r") or "|cffffffffBots lead|r")
    win.modeYou:SetText(playerLed and "|cffffffffI lead|r" or (offColor .. "I lead|r"))
    TB.SetButtonActive(win.modeBot, not playerLed)
    TB.SetButtonActive(win.modeYou, playerLed)
    if live then
        win.modeBot:Disable(); win.modeYou:Disable()
        TB.SetDisabledReason(win.modeBot, "Stop the run to change leadership.")
        TB.SetDisabledReason(win.modeYou, "Stop the run to change leadership.")
    else
        win.modeBot:Enable(); win.modeYou:Enable()
        TB.SetDisabledReason(win.modeBot, nil)
        TB.SetDisabledReason(win.modeYou, nil)
    end
    if playerLed then
        win.modeHint:SetText("You lead; bots pull near you. Best for tanks.")
        win.bindHint:SetText("Start binds your party. Target = puller.")
        win.bind:Disable()
        TB.SetDisabledReason(win.bind, "Your lead style has no lead bot to bind.")
        win.warn:SetText("Your orders never pause the run.")
    else
        win.modeHint:SetText("A bot tank leads. Best for healers and DPS.")
        win.bindHint:SetText("Target the tank bot, then Bind.")
        if live then
            win.bind:Disable()
            TB.SetDisabledReason(win.bind, "Stop the run before binding another party.")
        else
            win.bind:Enable()
            TB.SetDisabledReason(win.bind, nil)
        end
        win.warn:SetText("Your orders pause the run until Resume.")
    end
    -- The checkbox mirrors the flag Start reads; a live run and the player
    -- mode both lock it (the server refuses until on player-led starts).
    if win.untilBoss.SetChecked then win.untilBoss:SetChecked(stopBeforeBoss) end
    if live or playerLed then
        win.untilBoss:Disable()
        TB.SetDisabledReason(win.untilBoss, live and "Stop the run to change this." or "Not used in player-led mode.")
        win.untilLabel:SetText("|cff8a8a8aStop before boss|r")
    else
        win.untilBoss:Enable()
        TB.SetDisabledReason(win.untilBoss, nil)
        win.untilLabel:SetText(stopBeforeBoss and "Stop before boss: on" or "Stop before boss")
    end
    if live then
        win.stop:Enable()
        TB.SetDisabledReason(win.stop, nil)
    else
        win.stop:Disable()
        TB.SetDisabledReason(win.stop, "There is no run to stop.")
    end
end

function TB.OpenRunWindow()
    if not TB.HasRunCapability() then return false end
    if not win then createWindow() end
    if TB.CloseVault then TB.CloseVault() end
    if TB.CloseNpc then TB.CloseNpc() end
    if TB.CloseServerInfo then TB.CloseServerInfo() end
    if TB.CloseOrderWindow then TB.CloseOrderWindow() end
    if TB.CloseBlessings then TB.CloseBlessings() end
    if TB.SetMode then TB.SetMode("full") end
    win:ClearAllPoints()
    local anchor = (TB.botPanel and TB.botPanel.IsVisible and TB.botPanel:IsVisible()) and TB.botPanel or TB.frame
    if anchor and anchor ~= TB.frame then
        local aRight = anchor.GetRight and anchor:GetRight()
        local fLeft = TB.frame and TB.frame.GetLeft and TB.frame:GetLeft()
        local aLeft = anchor.GetLeft and anchor:GetLeft()
        if aRight and fLeft and aRight <= fLeft then
            -- The panel sits LEFT of main: anchor right of the panel would
            -- land on main, so dock left of the panel (or right of main
            -- when the panel hugs the left screen edge).
            if aLeft and aLeft - RW - 4 >= 0 then
                win:SetPoint("TOPRIGHT", anchor, "TOPLEFT", -4, 0)
            elseif TB.frame then
                win:SetPoint("TOPLEFT", TB.frame, "TOPRIGHT", 4, 0)
            else
                win:SetPoint("TOPLEFT", anchor, "TOPRIGHT", 4, 0)
            end
        else
            local right = anchor.GetRight and anchor:GetRight()
            local screen = GetScreenWidth and GetScreenWidth()
            local scale = (anchor.GetScale and anchor:GetScale()) or 1
            if right and screen and (right + RW + 4) * scale > screen then
                -- The panel sits right of main: anchoring left of the panel
                -- would land on top of main, so dock left of main instead.
                win:SetPoint("TOPRIGHT", TB.frame, "TOPLEFT", -4, 0)
            else
                win:SetPoint("TOPLEFT", anchor, "TOPRIGHT", 4, 0)
            end
        end
    elseif TB.frame then
        local right = TB.frame.GetRight and TB.frame:GetRight()
        local screen = GetScreenWidth and GetScreenWidth()
        local scale = (TB.frame.GetScale and TB.frame:GetScale()) or 1
        if right and screen and (right + RW + 4) * scale > screen then
            win:SetPoint("TOPRIGHT", TB.frame, "TOPLEFT", -4, 0)
        else
            win:SetPoint("TOPLEFT", TB.frame, "TOPRIGHT", 4, 0)
        end
    else
        win:SetPoint("CENTER", UIParent, "CENTER", 0, 0)
    end
    win:Show()
    TB.RefreshRunWindow()
    herePlan = nil
    hereAsked = false
    TB.SendRunList()
    TB.SendRunStatus()
    return true
end

function TB.CloseRunWindow()
    plansPending = false
    if win then win:Hide() end
    if TB.RefreshRunTab then TB.RefreshRunTab() end
end

-- The capability can disappear mid-session (a restart with the feature
-- off): close the window and drop the model so no stale state lingers.
function TB.NoteRunCaps()
    if TB.UpdateRaidTab then TB.UpdateRaidTab() end
    if TB.HasRunCapability() then
        if TB.RefreshRunWindow then TB.RefreshRunWindow() end
        return
    end
    run = nil
    layout = nil
    plans = {}
    plansPending = false
    selectedPlan = nil
end
