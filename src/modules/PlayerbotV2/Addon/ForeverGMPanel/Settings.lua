-- ForeverGM Panel — settings page in the game's Options window (Options > AddOns > ForeverGM Panel), drawn with the
-- game's own templates like the ForeverBots Panel; minimap button; slash commands.

local ADDON, ns = ...
local C = ns.C
local T = function(s) return ns.T(s) end

local category
local page = { checks = {}, buttons = {} }

---------------------------------------------------------------------------------------------------- language
function ns.SetLang(code, quiet)
    if not ns.LANG_BY_CODE[code] then return end
    ns.lang = code
    ns.DB.lang = code
    ns.Relabel()
    if not quiet then ns.PrintT("Language: %s", ns.LANG_BY_CODE[code].name) end
    ns.Fire("SETTINGS")
end

---------------------------------------------------------------------------------------------------- page helpers
local function Tip(frame, titleKey, tipKey)
    frame:HookScript("OnEnter", function(self)
        GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
        GameTooltip:SetText(T(titleKey), 1, 0.82, 0, 1, true)
        if tipKey then GameTooltip:AddLine(T(tipKey), 1, 1, 1, true) end
        GameTooltip:Show()
    end)
    frame:HookScript("OnLeave", function() GameTooltip:Hide() end)
end

local function Check(parent, x, y, key, tipKey, get, set, fontLang)
    local cb = CreateFrame("CheckButton", nil, parent, "SettingsCheckboxTemplate")
    cb:SetPoint("TOPLEFT", parent, "TOPLEFT", x, y)
    local fs = ns.Text(parent, 12, { 1, 1, 1 })
    if fontLang then fs.fgLang = fontLang; ns.ApplyFont(fs) end
    fs:SetPoint("LEFT", cb, "RIGHT", 4, 0)
    if key then ns.SetLabel(fs, key) end
    cb.label = fs
    cb:SetHitRectInsets(0, -180, 0, 0)
    cb.get = get
    cb:SetScript("OnClick", function(self)
        set(self:GetChecked() and true or false)
        ns.RefreshSettings()
    end)
    if key then Tip(cb, key, tipKey) end
    page.checks[#page.checks + 1] = cb
    return cb
end

local function Section(parent, y, key)
    local fs = ns.Text(parent, 13, C.gold, key)
    fs:SetPoint("TOPLEFT", parent, "TOPLEFT", 16, y)
    local line = parent:CreateTexture(nil, "ARTWORK")
    line:SetColorTexture(1, 1, 1, 0.12)
    line:SetHeight(1)
    line:SetPoint("LEFT", fs, "RIGHT", 8, 0)
    line:SetPoint("RIGHT", parent, "RIGHT", -24, 0)
end

function ns.RefreshSettings()
    for _, cb in ipairs(page.checks) do cb:SetChecked(cb.get() and true or false) end
    if page.slider then page.slider:SetValue(ns.DB.scale) end
end

local function Build()
    local c = CreateFrame("Frame")
    page.canvas = c
    local title = ns.Text(c, 16, C.gold)
    title:SetPoint("TOPLEFT", 16, -16)
    title:SetText("ForeverGM Panel")
    local sub = ns.Text(c, 12, { 0.8, 0.8, 0.8 })
    sub:SetPoint("BOTTOMLEFT", title, "BOTTOMRIGHT", 8, 1)
    sub:SetText("v" .. ns.VERSION .. "  ·  " .. ns.CREDITS)

    -- language
    local y = -52
    Section(c, y, "LANGUAGE")
    y = y - 24
    for i, l in ipairs(ns.LANGS) do
        local col, row = (i - 1) % 3, math.floor((i - 1) / 3)
        local cb = Check(c, 16 + col * 200, y - row * 30, nil, nil,
            function() return ns.lang == l.code end, function() ns.SetLang(l.code) end, l.code)
        cb.label:SetText(l.name)
        cb.label:ClearAllPoints()
        cb.label:SetPoint("LEFT", cb, "RIGHT", 28, 0)
        local flag = CreateFrame("Frame", nil, c)
        flag:SetSize(20, 16)
        flag:SetPoint("LEFT", cb, "RIGHT", 4, 0)
        ns.DrawFlag(flag, l.flag, 1, 1)
        Tip(cb, "Language", "Language of the panel. Only the panel's texts change; the commands sent to the server stay the same.")
    end
    y = y - 4 * 30 - 14

    -- display
    Section(c, y, "DISPLAY")
    y = y - 40
    local sl = CreateFrame("Slider", nil, c, "OptionsSliderTemplate")
    sl:SetPoint("TOPLEFT", 24, y)
    sl:SetWidth(240)
    sl:SetMinMaxValues(0.6, 1.5)
    sl:SetValueStep(0.05)
    if sl.SetObeyStepOnDrag then sl:SetObeyStepOnDrag(true) end
    if sl.Low then sl.Low:SetText("0.6") end
    if sl.High then sl.High:SetText("1.5") end
    if sl.Text then
        sl.Text.fgSize = 12
        ns.ApplyFont(sl.Text)
        ns.SetLabel(sl.Text, "Window Size")
        ns.On("LANG", function() ns.ApplyFont(sl.Text) end)
    end
    local val = c:CreateFontString(nil, "OVERLAY", "GameFontHighlight")
    val:SetPoint("TOP", sl, "BOTTOM", 0, -2)
    sl:SetScript("OnValueChanged", function(_, v) val:SetText(("%.2f"):format(v)) end)
    sl:HookScript("OnMouseUp", function(self) ns.SetScale(math.floor(self:GetValue() * 20 + 0.5) / 20) end)
    Tip(sl, "Window Size", "Size of the GM window. Drag; it changes when you let go.")
    page.slider = sl
    Check(c, 320, y + 4, "Always on top", "The window stays above every other window of the game.",
        function() return ns.DB.onTop end, function(v) ns.DB.onTop = v; ns.ApplyStrata() end)
    y = y - 50

    -- safety
    Section(c, y, "SAFETY")
    y = y - 24
    Check(c, 16, y, "Confirm dangerous commands", "Kick, ban, kill, delete, restart, shutdown and the like open a confirmation window first.",
        function() return ns.DB.confirmDanger end, function(v) ns.DB.confirmDanger = v end)
    Check(c, 320, y, "Confirm spawns", "Spawning creatures and placing objects open a confirmation window first.",
        function() return ns.DB.confirmSpawn end, function(v) ns.DB.confirmSpawn = v end)
    y = y - 44

    -- window
    Section(c, y, "WINDOW")
    y = y - 24
    Check(c, 16, y, "Lock the window", "The window can't be dragged.",
        function() return ns.DB.locked end, function(v) ns.DB.locked = v; ns.Fire("SETTINGS") end)
    Check(c, 320, y, "Show the minimap button", "Left click: window on / off. Right click: these settings. Drag it around the minimap.",
        function() return ns.DB.minimap end, function(v) ns.DB.minimap = v; if ns.mmButton then ns.mmButton:SetShown(v) end end)
    Check(c, 16, y - 30, "Echo commands in chat", "Every command you send is also written into your chat window.",
        function() return ns.DB.echo end, function(v) ns.DB.echo = v end)
    y = y - 30 - 44

    -- more
    Section(c, y, "MORE")
    y = y - 26
    local defs = {
        { "Open the Panel", "Opens the GM window (/fgm).", function() ns.Toggle(true) end },
        { "Reset Position", "Moves the window back to the middle of the screen.", function() ns.ResetPos() end },
        { "Join Discord", "Opens a window with the invite link of the project Discord.", function() ns.ShowDiscord() end },
        { "Buy Me a Coffee", "My add-ons stay free. If you like the panel, you can support it via PayPal. A window opens with the link to copy.", function() ns.ShowDonate() end },
    }
    for i, d in ipairs(defs) do
        local b = CreateFrame("Button", nil, c, "UIPanelButtonTemplate")
        b:SetSize(170, 24)
        b:SetPoint("TOPLEFT", 16 + ((i - 1) % 3) * 180, y - math.floor((i - 1) / 3) * 30)   -- three per row
        b:SetText(T(d[1]))
        b.key = d[1]
        local fs = b:GetFontString()
        if fs then fs.fgSize = 11; ns.ApplyFont(fs) end
        b:SetScript("OnClick", d[3])
        Tip(b, d[1], d[2])
        page.buttons[#page.buttons + 1] = b
    end

    c:SetScript("OnShow", ns.RefreshSettings)
    ns.On("LANG", function()
        for _, b in ipairs(page.buttons) do
            b:SetText(T(b.key))
            local fs = b:GetFontString()
            if fs then ns.ApplyFont(fs, 11) end
        end
        ns.RefreshSettings()
    end)
    ns.On("SETTINGS", ns.RefreshSettings)
    return c
end

local function Register()
    if not (Settings and Settings.RegisterCanvasLayoutCategory and Settings.RegisterAddOnCategory) then return end
    local ok, err = pcall(function()
        category = Settings.RegisterCanvasLayoutCategory(Build(), "ForeverGM Panel")
        Settings.RegisterAddOnCategory(category)
    end)
    if not ok then category = nil; ns.Print("settings page: " .. tostring(err)) end
end

function ns.OpenSettings()
    if not category then ns.PrintT("This client has no AddOns page in its Options."); return end
    if InCombatLockdown and InCombatLockdown() then ns.PrintT("The Options can't be opened in combat."); return end
    if SettingsPanel and SettingsPanel:IsShown() and SettingsPanel.GetCurrentCategory
        and SettingsPanel:GetCurrentCategory() == category then
        pcall(HideUIPanel, SettingsPanel)
        return
    end
    local id = category.GetID and category:GetID()
    if not (id and pcall(Settings.OpenToCategory, id)) then pcall(Settings.OpenToCategory, category) end
end

---------------------------------------------------------------------------------------------------- minimap button
local function PlaceMM()
    local a = math.rad(ns.DB.mmAngle or 200)
    local r = (Minimap:GetWidth() / 2) + 6
    ns.mmButton:ClearAllPoints()
    ns.mmButton:SetPoint("CENTER", Minimap, "CENTER", math.cos(a) * r, math.sin(a) * r)
end

local function BuildMM()
    if not Minimap then return end
    local b = CreateFrame("Button", "ForeverGMPanelMinimapButton", Minimap)
    b:SetSize(31, 31)
    b:SetFrameStrata("MEDIUM")
    b:SetFrameLevel(8)
    b:SetHighlightTexture("Interface\\Minimap\\UI-Minimap-ZoomButton-Highlight")
    local bg = b:CreateTexture(nil, "BACKGROUND")
    bg:SetSize(20, 20)
    bg:SetTexture("Interface\\Minimap\\UI-Minimap-Background")
    bg:SetPoint("TOPLEFT", 7, -5)
    local icon = b:CreateTexture(nil, "ARTWORK")
    icon:SetSize(18, 10)
    icon:SetTexture("Interface\\ChatFrame\\UI-ChatIcon-Blizz")
    icon:SetPoint("TOPLEFT", 7, -10)
    local border = b:CreateTexture(nil, "OVERLAY")
    border:SetSize(53, 53)
    border:SetTexture("Interface\\Minimap\\MiniMap-TrackingBorder")
    border:SetPoint("TOPLEFT")
    b:RegisterForClicks("LeftButtonUp", "RightButtonUp")
    b:RegisterForDrag("LeftButton")
    b:SetScript("OnClick", function(_, mouse)
        if mouse == "RightButton" then ns.OpenSettings() else ns.Toggle() end
    end)
    b:SetScript("OnDragStart", function(self)
        self:SetScript("OnUpdate", function()
            local mx, my = Minimap:GetCenter()
            local cx, cy = GetCursorPosition()
            local s = Minimap:GetEffectiveScale()
            ns.DB.mmAngle = math.deg(math.atan2(cy / s - my, cx / s - mx))
            PlaceMM()
        end)
    end)
    b:SetScript("OnDragStop", function(self) self:SetScript("OnUpdate", nil) end)
    b:SetScript("OnEnter", function(self)
        ns.Tip(self, "ForeverGM Panel", T("Left click: open / close the window.\nRight click: settings.\nDrag: move the button."))
    end)
    b:SetScript("OnLeave", ns.HideTip)
    ns.mmButton = b
    -- GM mode on: tint the icon green and pulse the button so it is noticed at a glance
    local flash = b:CreateAnimationGroup()
    flash:SetLooping("BOUNCE")
    local fa = flash:CreateAnimation("Alpha")
    fa:SetFromAlpha(1); fa:SetToAlpha(0.25); fa:SetDuration(0.55)
    local function PaintMM()
        if ns.toggles.gm == "on" then
            icon:SetVertexColor(C.ok[1], C.ok[2], C.ok[3])
            if not flash:IsPlaying() then flash:Play() end
        else
            icon:SetVertexColor(1, 1, 1)
            if flash:IsPlaying() then flash:Stop() end
            b:SetAlpha(1)
        end
    end
    ns.On("TOGGLE", function(id) if id == "gm" then PaintMM() end end)
    PaintMM()
    PlaceMM()
    b:SetShown(ns.DB.minimap)
end

ns.On("READY", function()
    Register()
    BuildMM()
end)

---------------------------------------------------------------------------------------------------- slash commands
SLASH_FOREVERGM1 = "/fgm"
SLASH_FOREVERGM2 = "/forevergm"
SlashCmdList.FOREVERGM = function(msg)
    local verb, arg = strsplit(" ", strlower(strtrim(msg or "")), 2)
    if verb == "settings" or verb == "options" or verb == "config" then
        ns.OpenSettings()
    elseif verb == "reset" then
        ns.ResetPos(); ns.Toggle(true)
    elseif verb == "lang" or verb == "language" then
        local code = arg and (ns.LANG_ALIASES[arg] or (ns.LANG_BY_CODE[arg] and arg))
        if not code and arg then
            for _, l in ipairs(ns.LANGS) do if l.code:lower() == arg then code = l.code end end
        end
        if code then ns.SetLang(code) else ns.Print("/fgm lang en | gb | de | es | mx | fr | it | ko | br | ru | cn | tw") end
    elseif verb == "minimap" then
        ns.DB.minimap = not ns.DB.minimap
        if ns.mmButton then ns.mmButton:SetShown(ns.DB.minimap) end
        ns.Fire("SETTINGS")
    elseif verb == "help" then
        ns.PrintT("ForeverGM Panel %s — /fgm opens the window.", ns.VERSION)
        ns.Print("/fgm settings  ·  /fgm reset  ·  /fgm lang <code>  ·  /fgm minimap")
        ns.PrintT("The server decides what your account may use; the panel only sends the commands.")
    elseif verb ~= "" and ns.pages then
        for _, p in ipairs(ns.pages) do
            if p.key == verb then ns.Toggle(true); ns.ShowPage(p.key); return end
        end
        ns.Toggle()
    else
        ns.Toggle()
    end
end
