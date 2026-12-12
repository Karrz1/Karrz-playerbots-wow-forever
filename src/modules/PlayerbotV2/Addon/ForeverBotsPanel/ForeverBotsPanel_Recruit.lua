local _, ns = ...
local M, Team = ns.Manager, ns.Team
local K = M.Kit
local pane, registry, state
local waiting, unavailable = false, false
local roles = {
    { key = "TANK", label = "Tank", color = "BLUE" },
    { key = "HEALER", label = "Healer", color = "GREEN" },
    { key = "DPS", label = "DPS", color = "RED" },
}
local gearLabels = { "Match", "Best", "BiS", "T1", "T2", "T3" }

local function Refresh()
    if not pane then return end
    local mode, must = state and state.mode, state and state.must
    local text
    if waiting and not state then text = "Loading..."
    elseif not state then text = "Server did not confirm hire status."
    elseif must then text = "This realm uses hired bots: hire one from a Sellsword Captain instead."
    else text = "Adding regular bots costs no gold." end
    local ui = K.UI()
    local theme = ui.THEME
    local color = state and (must and ui.AMBER or theme.ok) or theme.muted
    ui.SetTex(pane.statusAccent, color)
    pane.status:SetTextColor(color[1], color[2], color[3])
    pane.status:SetText(K.T(text))
    pane.broker:SetShown(must == true)
    pane.connection:SetText(K.T(waiting and "Checking hire status..." or (unavailable and state and "Last confirmed hire status shown." or "")))
    pane.connection:SetShown(waiting and state ~= nil or unavailable and state ~= nil)
    pane.classes:SetShown(not must)
    if pane.classButtons then
        for _, button in ipairs(pane.classButtons) do K.Enable(button, not waiting and not must) end
    end
    pane.optIn:SetShown(not waiting and not unavailable and mode == 2 and not must)
    pane.optOut:SetShown(not waiting and not unavailable and mode == 2 and must)
    for i, button in ipairs(registry.roles) do
        button.active = i == (ForeverBotsPanelDB.addRole or 3)
        ui.Paint(button)
    end
    for i, button in ipairs(registry.gear) do
        button.active = i == (ForeverBotsPanelDB.addGear or 1)
        ui.Paint(button)
    end
    pane.setup:SetHeight(must and 72 or pane.setupHeight)
    pane.gear:ClearAllPoints()
    pane.gear:SetPoint("TOPLEFT", pane.setup, "TOPLEFT", 12, must and -10 or -78)
end

local function Request()
    if waiting then return end
    waiting = true
    Refresh()
    ns.Net.Request("HIRE_REQ", {}, function(fields, response)
        local mode = fields and tonumber(fields[2])
        waiting = false
        if response == "HIRE_RESP" and mode and mode >= 0 and mode <= 2 and
            (fields[1] == "0" or fields[1] == "1") then
            state = { mode = mode, must = fields[1] == "1" }
            unavailable = false
        else
            unavailable = true
        end
        Refresh()
    end)
end

local function SetHire(on)
    if waiting or unavailable or not state or state.mode ~= 2 then return end
    if ns.ChatLocked and ns.ChatLocked() then return end
    waiting = true
    Refresh()
    Team.ServerCommand(on and ".bot hire on" or ".bot hire off", function(sent)
        local function Update()
            waiting = false
            if sent then Request() else Refresh() end
        end
        if sent and C_Timer and C_Timer.After then C_Timer.After(0.4, Update)
        else Update() end
    end)
end

local function Build(p)
    pane = p
    registry = { roles = {}, gear = {} }
    local ui = K.UI()
    local theme = ui.THEME
    local gap, inset = 8, 12
    local width = K.FULL_W - 2 * inset
    local function Card(y, height)
        local card = K.Box(p, theme.header)
        card:SetPoint("TOPLEFT", 0, y)
        card:SetPoint("TOPRIGHT", 0, y)
        card:SetHeight(height)
        return card
    end
    local function Heading(parent, label, y)
        local heading = K.Static(ui.NewText(parent, 13, theme.gold), label)
        heading:SetPoint("TOPLEFT", inset, y)
    end
    local function Text(parent, y, color, size)
        local fs = ui.NewText(parent, size, color)
        fs:SetPoint("TOPLEFT", inset, y)
        fs:SetPoint("RIGHT", parent, "RIGHT", -inset, 0)
        fs:SetJustifyH("LEFT")
        fs:SetWordWrap(true)
        return fs
    end
    local function Action(parent, column, y, w, label, icon, tip, fn, color)
        local button = K.IconButton(parent, w, 30, label, color or theme.gold, K.I .. icon, tip, fn)
        button:SetPoint("TOPLEFT", inset + (column - 1) * (w + gap), y)
        return button
    end

    local status = Card(0, 142)
    Heading(status, "Hire", -10)
    p.statusAccent = ui.Tex(status, "ARTWORK", theme.muted)
    p.statusAccent:SetWidth(3)
    p.statusAccent:SetPoint("TOPLEFT", 1, -1)
    p.statusAccent:SetPoint("BOTTOMLEFT", 1, 1)
    p.status = Text(status, -33, theme.text, 13)
    p.broker = K.Static(Text(status, -56, theme.text, 11), "Speak to a recruiter to see available contracts.")
    p.connection = Text(status, -76, theme.muted, 11)

    local actionWidth = math.floor((width - 2 * gap) / 3)
    Action(status, 1, -101, actionWidth, "Hire Prices in Chat", "INV_Misc_Coin_01", ".bot hire", function()
        Team.ServerCommand(".bot hire")
    end)
    p.optIn = Action(status, 2, -101, actionWidth, "Enable Hire", "INV_Misc_Note_02", ".bot hire on", function() SetHire(true) end)
    p.optOut = Action(status, 2, -101, actionWidth, "Disable Hire", "INV_Misc_Note_02", ".bot hire off", function() SetHire(false) end)
    Action(status, 3, -101, actionWidth, "Refresh", "INV_Misc_Spyglass_02", nil, Request)

    local setup = Card(-154, 312)
    p.setup = setup
    local classes = CreateFrame("Frame", nil, setup)
    classes:SetAllPoints(setup)
    p.classes = classes

    Heading(classes, "NEW BOT: ROLE", -10)
    for i, role in ipairs(roles) do
        local button = Action(classes, i, -33, actionWidth, role.label, "INV_Misc_GroupNeedMore", nil, function()
            ns.SetRecruitOption("addRole", i)
            Refresh()
        end, ui[role.color])
        K.SetRoleTex(button.icon, role.key)
        button.isSegment = true
        registry.roles[i] = button
    end
    local gear = CreateFrame("Frame", nil, setup)
    gear:SetSize(width, 59)
    p.gear = gear
    local gearTitle = K.Static(ui.NewText(gear, 13, theme.gold), "NEW BOT: GEAR")
    gearTitle:SetPoint("TOPLEFT")
    local gearWidth = math.floor((width - 5 * gap) / 6)
    for i, label in ipairs(gearLabels) do
        local button = K.Button(gear, gearWidth, 26, label, theme.gold, nil, function()
            ns.SetRecruitOption("addGear", i)
            Refresh()
        end)
        button:SetPoint("TOPLEFT", (i - 1) * (gearWidth + gap), -23)
        button.isSegment = true
        registry.gear[i] = button
    end

    Heading(classes, "NEW BOT: CLASS", -144)
    p.classButtons = {}
    local classCount = #Team.CLASSES
    local classColumns = 3
    local classWidth = math.floor((width - (classColumns - 1) * gap) / classColumns)
    local classRows = math.ceil(classCount / classColumns)
    p.setupHeight = math.max(190, 172 + classRows * 36 + 6)
    for i, class in ipairs(Team.CLASSES) do
        local column = (i - 1) % classColumns + 1
        local row = math.floor((i - 1) / classColumns)
        local button = Action(classes, column, -170 - row * 36, classWidth, class.label, "INV_Misc_QuestionMark",
            nil, function() Team.AddBot(class.key) end)
        p.classButtons[i] = button
        K.SetClassTex(button.icon, class.key:upper())
        button.tipFn = function(self)
            ui.ShowTip(self, K.T(class.label), Team.AddLineText(class.key), self.color)
        end
    end

    Refresh()
end

M.AddSection("recruit", { build = Build, refresh = Refresh, request = Request, every = 20 },
    "Bot Recruitment", K.I .. "INV_Misc_GroupNeedMore", "Add bots and check hire status.")

