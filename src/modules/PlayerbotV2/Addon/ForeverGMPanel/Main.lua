-- ForeverGM Panel — the main window: header with GM status, side bar with the sections, footer, page registry.

local ADDON, ns = ...
local C = ns.C
local T = function(s) return ns.T(s) end

local WIN_W, WIN_H = 900, 600
local HEAD_H, SIDE_W, FOOT_H = 46, 172, 26
ns.PAGE_W = WIN_W - SIDE_W - 28          -- 700: usable width of a page
ns.PAGE_H = WIN_H - HEAD_H - FOOT_H - 26 -- 502: usable height of a page

ns.pages = {}
local byKey = {}
local win, content, navButtons = nil, nil, {}

-- pages call this when their file loads: { key, icon, label (English), build(frame), onShow(frame) }
function ns.AddPage(def)
    ns.pages[#ns.pages + 1] = def
    byKey[def.key] = def
end

---------------------------------------------------------------------------------------------------- window state
local function SavePos()
    local pt, _, rpt, x, y = win:GetPoint(1)
    if pt then ns.DB.pos = { pt = pt, rpt = rpt, x = math.floor(x + 0.5), y = math.floor(y + 0.5) } end
end

function ns.ApplyStrata()
    if win then win:SetFrameStrata(ns.DB.onTop and "DIALOG" or "HIGH") end
end

function ns.SetScale(v)
    ns.DB.scale = math.max(0.6, math.min(1.5, v))
    if win then win:SetScale(ns.DB.scale) end
    ns.Fire("SETTINGS")
end

function ns.ResetPos()
    if not win then return end
    win:ClearAllPoints()
    win:SetPoint("CENTER", UIParent, "CENTER", 0, 30)
    SavePos()
    ns.PrintT("Position reset to the middle of the screen.")
end

function ns.ShowPage(key)
    local def = byKey[key] or ns.pages[1]
    if not def then return end
    if not def.frame then
        local f = CreateFrame("Frame", nil, content)
        f:SetPoint("TOPLEFT", content, "TOPLEFT", 14, -12)
        f:SetSize(ns.PAGE_W, ns.PAGE_H)
        def.frame = f
        def.build(f)
    end
    for _, d in ipairs(ns.pages) do
        if d.frame then d.frame:SetShown(d == def) end
    end
    for _, b in ipairs(navButtons) do b:SetSelected(b.def == def) end
    ns.DB.page = def.key
    if def.onShow then def.onShow(def.frame) end
end

function ns.Toggle(show)
    if not win then return end
    if show == nil then show = not win:IsShown() end
    if show then
        win:Show()
        ns.ShowPage(ns.DB.page)
        ns.FlushStateQuery()
    else
        win:Hide()
    end
end

---------------------------------------------------------------------------------------------------- side bar button
local function NavButton(parent, def, i)
    local b = CreateFrame("Button", nil, parent)
    b:SetSize(SIDE_W - 16, 36)
    b:SetPoint("TOPLEFT", parent, "TOPLEFT", 8, -12 - (i - 1) * 39)
    b.def = def
    b.bg = ns.Tex(b, "BACKGROUND", C.cardHi)
    b.bg:SetAllPoints()
    b.bg:SetAlpha(0)
    b.bar = ns.Tex(b, "ARTWORK", C.gold)
    b.bar:SetPoint("TOPLEFT")
    b.bar:SetPoint("BOTTOMLEFT")
    b.bar:SetWidth(3)
    b.iconBd = ns.Tex(b, "ARTWORK", { 0, 0, 0 })
    b.iconBd:SetSize(28, 28)
    b.iconBd:SetPoint("LEFT", 10, 0)
    b.icon = b:CreateTexture(nil, "OVERLAY")
    b.icon:SetSize(26, 26)
    b.icon:SetPoint("CENTER", b.iconBd, "CENTER")
    ns.SetIcon(b.icon, def.icon)
    b.label = ns.Text(b, 12, C.text)
    b.label:SetPoint("LEFT", b.iconBd, "RIGHT", 10, 0)
    ns.FitText(b.label, SIDE_W - 70, 12)
    ns.SetLabel(b.label, def.label)
    function b:SetSelected(on)
        self.selected = on
        self.bg:SetAlpha(on and 1 or (self.hover and 0.5 or 0))
        self.bar:SetShown(on)
        local c = on and C.gold or C.text
        self.label:SetTextColor(c[1], c[2], c[3])
        self.icon:SetDesaturated(not on and not self.hover)
        self.icon:SetAlpha((on or self.hover) and 1 or 0.75)
    end
    b:SetScript("OnEnter", function(self)
        self.hover = true; self:SetSelected(self.selected)
        if def.tip then ns.Tip(self, T(def.label), T(def.tip)) end
    end)
    b:SetScript("OnLeave", function(self) self.hover = false; self:SetSelected(self.selected); ns.HideTip() end)
    b:SetScript("OnClick", function() ns.ShowPage(def.key) end)
    b:SetSelected(false)
    return b
end

---------------------------------------------------------------------------------------------------- build
local function Build()
    win = CreateFrame("Frame", "ForeverGMPanelFrame", UIParent)
    win:SetSize(WIN_W, WIN_H)
    win:SetClampedToScreen(true)
    win:SetMovable(true)
    win:EnableMouse(true)
    win:SetToplevel(true)
    win:Hide()
    ns.Box(win, C.bg)
    ns.ApplyStrata()
    win:SetScale(ns.DB.scale)
    local p = ns.DB.pos
    if p and p.pt then win:SetPoint(p.pt, UIParent, p.rpt or p.pt, p.x or 0, p.y or 0)
    else win:SetPoint("CENTER", UIParent, "CENTER", 0, 30) end
    win:SetScript("OnShow", function()
        ns.DB.shown = true
        if PlaySound and SOUNDKIT and SOUNDKIT.IG_CHARACTER_INFO_OPEN then pcall(PlaySound, SOUNDKIT.IG_CHARACTER_INFO_OPEN) end
    end)
    win:SetScript("OnHide", function()
        ns.DB.shown = false
        if PlaySound and SOUNDKIT and SOUNDKIT.IG_CHARACTER_INFO_CLOSE then pcall(PlaySound, SOUNDKIT.IG_CHARACTER_INFO_CLOSE) end
    end)
    if UISpecialFrames then tinsert(UISpecialFrames, "ForeverGMPanelFrame") end   -- Esc closes it

    -- header -------------------------------------------------------------------------------------
    local head = CreateFrame("Frame", nil, win)
    head:SetPoint("TOPLEFT", 1, -1)
    head:SetPoint("TOPRIGHT", -1, -1)
    head:SetHeight(HEAD_H)
    local hbg = ns.Tex(head, "BACKGROUND", { 1, 1, 1 })
    hbg:SetAllPoints()
    ns.Gradient(hbg, { 0.07, 0.075, 0.095, 1 }, { 0.13, 0.12, 0.10, 1 })
    local hline = ns.Tex(head, "ARTWORK", C.gold, 0.6)
    hline:SetPoint("BOTTOMLEFT")
    hline:SetPoint("BOTTOMRIGHT")
    hline:SetHeight(1)
    head:EnableMouse(true)
    head:RegisterForDrag("LeftButton")
    head:SetScript("OnDragStart", function() if not ns.DB.locked then win:StartMoving() end end)
    head:SetScript("OnDragStop", function() win:StopMovingOrSizing(); SavePos() end)

    local logo = head:CreateTexture(nil, "ARTWORK")
    logo:SetTexture("Interface\\ChatFrame\\UI-ChatIcon-Blizz")
    logo:SetSize(36, 18)
    logo:SetPoint("LEFT", 14, 0)
    local title = ns.Text(head, 17, C.gold)
    title:SetPoint("LEFT", logo, "RIGHT", 8, 1)
    title:SetText("ForeverGM Panel")
    local ver = ns.Text(head, 10, C.muted)
    ver:SetPoint("BOTTOMLEFT", title, "BOTTOMRIGHT", 8, 1)
    ver:SetText("v" .. ns.VERSION)

    -- GM status pill: shows what the server last reported, click switches GM mode
    local pill = CreateFrame("Button", nil, head)
    pill:SetSize(124, 24)
    pill:SetPoint("LEFT", ver, "RIGHT", 20, 0)
    ns.Box(pill, C.field)
    pill.dot = ns.Tex(pill, "OVERLAY", C.muted)
    pill.dot:SetSize(8, 8)
    pill.dot:SetPoint("LEFT", 9, 0)
    pill.text = ns.Text(pill, 11, C.text)
    pill.text:SetPoint("LEFT", pill.dot, "RIGHT", 7, 0)
    local function PaintPill()
        local st = ns.toggles.gm
        local c = (st == "on" and C.ok) or (st == "off" and C.bad) or C.muted
        ns.SetTex(pill.dot, c)
        ns.SetLabel(pill.text, (st == "on" and "GM mode on") or (st == "off" and "GM mode off") or "GM mode ?")
    end
    pill:SetScript("OnClick", function()
        local want = (ns.toggles.gm == "on") and "off" or "on"
        if ns.Run(".gm " .. want) == true then ns.SetToggle("gm", want) end
    end)
    pill:SetScript("OnEnter", function(self)
        ns.SetTex(self.bd, C.gold, 0.8)
        ns.Tip(self, T("GM mode"), T("Green: on, red: off, grey: not known yet. The server reports it after a GM command. Click to switch."),
            nil, T("Command: ") .. ".gm on / off")
    end)
    pill:SetScript("OnLeave", function(self) ns.SetTex(self.bd, C.border); ns.HideTip() end)
    ns.On("TOGGLE", function(id) if id == "gm" then PaintPill() end end)
    PaintPill()

    local close = ns.IconButton(head, 24, nil, "Close", "Closes the panel (Esc). /fgm opens it again.")
    close:SetPoint("RIGHT", -10, 0)
    local x1 = ns.Tex(close, "OVERLAY", C.muted); x1:SetSize(14, 2); x1:SetPoint("CENTER")
    local x2 = ns.Tex(close, "OVERLAY", C.muted); x2:SetSize(14, 2); x2:SetPoint("CENTER")
    if x1.SetRotation then x1:SetRotation(math.rad(45)); x2:SetRotation(math.rad(-45)) end
    close.onClick = function() win:Hide() end

    local gear = ns.IconButton(head, 24, "Interface\\Buttons\\UI-OptionsButton", "Settings",
        "Opens this panel's page in the game's Options (Options > AddOns > ForeverGM Panel).")
    gear:SetPoint("RIGHT", close, "LEFT", -6, 0)
    gear.onClick = function() ns.OpenSettings() end

    local lock = ns.IconButton(head, 24, nil, "Lock", "Locks or unlocks the window position.")
    lock:SetPoint("RIGHT", gear, "LEFT", -6, 0)
    local function PaintLock()
        lock.icon:SetTexture(ns.DB.locked and "Interface\\Buttons\\LockButton-Locked-Up" or "Interface\\Buttons\\LockButton-Unlocked-Up")
        local c = ns.DB.locked and C.gold or C.muted
        lock.icon:SetVertexColor(c[1], c[2], c[3])
    end
    lock.onClick = function() ns.DB.locked = not ns.DB.locked; PaintLock(); ns.Fire("SETTINGS") end
    ns.On("SETTINGS", PaintLock)
    PaintLock()

    -- side bar -----------------------------------------------------------------------------------
    local side = CreateFrame("Frame", nil, win)
    side:SetPoint("TOPLEFT", 1, -(HEAD_H + 1))
    side:SetPoint("BOTTOMLEFT", 1, FOOT_H + 1)
    side:SetWidth(SIDE_W)
    ns.Tex(side, "BACKGROUND", C.side):SetAllPoints()
    local sline = ns.Tex(side, "ARTWORK", C.border)
    sline:SetPoint("TOPRIGHT")
    sline:SetPoint("BOTTOMRIGHT")
    sline:SetWidth(1)
    for i, def in ipairs(ns.pages) do
        navButtons[#navButtons + 1] = NavButton(side, def, i)
    end
    local coffee = ns.Button(side, SIDE_W - 16, 24, "Buy Me a Coffee", "accent", "Interface\\Icons\\INV_Drink_04", C.gold)
    coffee:SetPoint("BOTTOMLEFT", 8, 10)
    coffee.tipTitle, coffee.tipText = "Buy Me a Coffee", "My add-ons stay free. If you like the panel, you can support it via PayPal. A window opens with the link to copy."
    coffee.onClick = function() ns.ShowDonate() end
    local disc = ns.Button(side, SIDE_W - 16, 24, "Discord", "accent", nil, C.discord)
    disc:SetPoint("BOTTOMLEFT", coffee, "TOPLEFT", 0, 6)
    disc.tipTitle, disc.tipText = "Discord", "Join the project Discord. A window opens with the invite link to copy."
    disc.onClick = function() ns.ShowDiscord() end
    local credit = ns.Text(side, 9, C.muted)
    credit:SetPoint("BOTTOM", disc, "TOP", 0, 6)
    ns.SetLabel(credit, "by %s", ns.CREDITS)

    -- content ------------------------------------------------------------------------------------
    content = CreateFrame("Frame", nil, win)
    content:SetPoint("TOPLEFT", side, "TOPRIGHT", 0, 0)
    content:SetPoint("BOTTOMRIGHT", win, "BOTTOMRIGHT", -1, FOOT_H + 1)

    -- footer: last command, target -------------------------------------------------------------------
    local foot = CreateFrame("Frame", nil, win)
    foot:SetPoint("BOTTOMLEFT", 1, 1)
    foot:SetPoint("BOTTOMRIGHT", -1, 1)
    foot:SetHeight(FOOT_H)
    ns.Tex(foot, "BACKGROUND", C.side):SetAllPoints()
    local fline = ns.Tex(foot, "ARTWORK", C.border)
    fline:SetPoint("TOPLEFT")
    fline:SetPoint("TOPRIGHT")
    fline:SetHeight(1)
    local lastFS = ns.Text(foot, 11, C.muted)
    lastFS:SetPoint("LEFT", 12, 0)
    lastFS:SetWidth(520)
    if lastFS.SetWordWrap then lastFS:SetWordWrap(false) end
    local targetFS = ns.Text(foot, 11, C.muted)
    targetFS:SetPoint("RIGHT", -12, 0)
    targetFS:SetJustifyH("RIGHT")
    local function PaintFoot()
        if ns.lastCmd then
            lastFS:SetText(T("Last command: ") .. "|cff" .. ns.HEX.info .. ns.lastCmd .. "|r")
        else
            lastFS:SetText(T("Ready. Hover any button to see the command it sends."))
        end
        if UnitExists("target") then
            local lvl = UnitLevel("target") or 0
            local what = UnitIsPlayer("target") and (UnitClass("target") or "") or T("NPC")
            targetFS:SetText(T("Target: ") .. "|cff" .. ns.HEX.text .. (UnitName("target") or "?") .. "|r  "
                .. (lvl > 0 and lvl or "??") .. " " .. what)
        else
            targetFS:SetText(T("No target"))
        end
    end
    ns.On("SENT", PaintFoot)
    ns.On("TARGET", PaintFoot)
    ns.On("LANG", PaintFoot)
    PaintFoot()
end

ns.On("READY", function()
    Build()
    if ns.DB.shown then ns.Toggle(true) end
end)

-- for a key binding or macro: /run ForeverGMPanel_Toggle()
function ForeverGMPanel_Toggle() ns.Toggle() end
