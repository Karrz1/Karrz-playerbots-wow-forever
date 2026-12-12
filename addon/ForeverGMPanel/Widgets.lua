-- ForeverGM Panel — building blocks: theme, fonts, buttons, tiles, fields, drop-downs, lists, 3D preview,
-- confirmation window, flags.

local ADDON, ns = ...
local T = function(s) return ns.T(s) end

---------------------------------------------------------------------------------------------------- theme
local C = {
    bg       = { 0.047, 0.051, 0.066, 0.97 },
    side     = { 0.063, 0.069, 0.088, 1 },
    card     = { 0.082, 0.090, 0.114, 1 },
    cardHi   = { 0.105, 0.115, 0.145, 1 },
    field    = { 0.035, 0.039, 0.051, 1 },
    border   = { 0.180, 0.200, 0.250, 1 },
    btn      = { 0.125, 0.137, 0.173, 1 },
    text     = { 0.925, 0.935, 0.955 },
    muted    = { 0.560, 0.600, 0.670 },
    gold     = { 0.945, 0.745, 0.310 },
    ok       = { 0.360, 0.800, 0.520 },
    bad      = { 0.900, 0.330, 0.330 },
    blue     = { 0.360, 0.620, 0.950 },
    teal     = { 0.330, 0.760, 0.800 },
    violet   = { 0.690, 0.560, 0.940 },
    amber    = { 0.960, 0.620, 0.230 },
    green    = { 0.400, 0.780, 0.540 },
    discord  = { 0.345, 0.396, 0.949 },
}
ns.C = C
ns.HEX = { gold = "f1be4f", muted = "8f99ab", ok = "5ccc85", bad = "e65454", info = "9fd4ff", text = "ecedf3" }

ns.QUALITY = {
    [0] = { 0.62, 0.62, 0.62 }, [1] = { 1, 1, 1 }, [2] = { 0.12, 1, 0 }, [3] = { 0, 0.44, 0.87 },
    [4] = { 0.64, 0.21, 0.93 }, [5] = { 1, 0.50, 0 }, [6] = { 0.90, 0.80, 0.50 }, [7] = { 0, 0.8, 1 },
}

---------------------------------------------------------------------------------------------------- fonts and translated texts
local FONT_CHAINS = {
    ruRU = { "Fonts\\FRIZQT___CYR.TTF", "Fonts\\ARIALN.TTF" },
    koKR = { "Fonts\\2002.TTF", "Fonts\\K_Damage.TTF", "Fonts\\ARIALN.TTF" },
    zhCN = { "Fonts\\ARKai_T.ttf", "Fonts\\ARHei.ttf", "Fonts\\ARKai_C.ttf" },
    zhTW = { "Fonts\\bLEI00D.ttf", "Fonts\\bKAI00M.ttf", "Fonts\\bHEI00M.ttf" },
}
local texts = {}      -- every font string we made: { fs } (fonts follow the language)
local labels = {}     -- { fs, key, fmt } texts that are re-translated on a language change

function ns.ApplyFont(fs, size)
    size = size or fs.fgSize or 11
    local code = fs.fgLang or ns.lang
    local l = ns.LANG_BY_CODE[code]
    local chain = l and l.tr and FONT_CHAINS[l.tr]
    local own = STANDARD_TEXT_FONT or "Fonts\\FRIZQT__.TTF"
    local flags = fs.fgFlags or ""
    if chain then
        if GetLocale and GetLocale() == code and fs:SetFont(own, size, flags) ~= false then return end
        for _, path in ipairs(chain) do
            if fs:SetFont(path, size, flags) ~= false then return end
        end
    end
    if fs:SetFont(own, size, flags) == false then fs:SetFont("Fonts\\FRIZQT__.TTF", size, flags) end
end

-- a font string; key = English text (translated now and after every language change)
function ns.Text(parent, size, color, key, layer)
    local fs = parent:CreateFontString(nil, layer or "OVERLAY")
    fs.fgSize = size or 11
    ns.ApplyFont(fs)
    local c = color or C.text
    fs:SetTextColor(c[1], c[2], c[3], c[4] or 1)
    fs:SetJustifyH("LEFT")
    texts[#texts + 1] = fs
    if key then ns.SetLabel(fs, key) end
    return fs
end

-- binds a font string to an English key: it is translated now and on every language change
function ns.SetLabel(fs, key, ...)
    fs.fgKey = key
    fs.fgArgs = (select("#", ...) > 0) and { ... } or nil
    if not fs.fgListed then labels[#labels + 1] = fs; fs.fgListed = true end
    if fs.fgArgs then fs:SetText(T(key):format(unpack(fs.fgArgs))) else fs:SetText(T(key)) end
    if fs.fgFit then fs.fgFit() end
end

-- language change: fonts, every bound label, then the pages (event LANG)
function ns.Relabel()
    for _, fs in ipairs(texts) do ns.ApplyFont(fs) end
    for _, fs in ipairs(labels) do
        if fs.fgKey then
            if fs.fgArgs then fs:SetText(T(fs.fgKey):format(unpack(fs.fgArgs))) else fs:SetText(T(fs.fgKey)) end
            if fs.fgFit then fs.fgFit() end
        end
    end
    ns.Fire("LANG")
end

-- smaller font until the text fits into width w (long translations)
local function FitText(fs, w, base)
    fs.fgFit = function()
        local size = base
        ns.ApplyFont(fs, size)
        while size > 8 and fs:GetStringWidth() > w do
            size = size - 1
            ns.ApplyFont(fs, size)
        end
    end
    fs.fgFit()
end
ns.FitText = FitText

---------------------------------------------------------------------------------------------------- textures
function ns.Tex(parent, layer, c, a)
    local t = parent:CreateTexture(nil, layer)
    t:SetColorTexture(c[1], c[2], c[3], a or c[4] or 1)
    return t
end
local Tex = ns.Tex

function ns.SetTex(t, c, a) t:SetColorTexture(c[1], c[2], c[3], a or c[4] or 1) end
local SetTex = ns.SetTex

function ns.Gradient(t, c1, c2)          -- vertical: c1 at the bottom, c2 at the top
    if CreateColor and t.SetGradient then
        pcall(t.SetGradient, t, "VERTICAL", CreateColor(c1[1], c1[2], c1[3], c1[4] or 1), CreateColor(c2[1], c2[2], c2[3], c2[4] or 1))
    end
end

function ns.Mix(a, b, f)
    return { b[1] + (a[1] - b[1]) * f, b[2] + (a[2] - b[2]) * f, b[3] + (a[3] - b[3]) * f, 1 }
end
local Mix = ns.Mix

-- 1px border + fill
function ns.Box(frame, fill, border)
    frame.bd = Tex(frame, "BACKGROUND", border or C.border)
    frame.bd:SetAllPoints()
    frame.fill = Tex(frame, "BORDER", fill or C.card)
    frame.fill:SetPoint("TOPLEFT", 1, -1)
    frame.fill:SetPoint("BOTTOMRIGHT", -1, 1)
end

-- icon with a fallback when the file is missing on this client
function ns.SetIcon(t, path)
    if type(path) == "number" and path <= 0 then path = nil end
    local ok = t:SetTexture(path or "Interface\\Icons\\INV_Misc_QuestionMark")
    if ok == false then t:SetTexture("Interface\\Icons\\INV_Misc_QuestionMark") end
    t:SetTexCoord(0.07, 0.93, 0.07, 0.93)
end

---------------------------------------------------------------------------------------------------- tooltips
function ns.Tip(owner, title, text, color, extra)
    if not GameTooltip then return end
    local c = color or C.gold
    GameTooltip:SetOwner(owner, "ANCHOR_RIGHT")
    GameTooltip:SetText(title or "", c[1], c[2], c[3], 1, true)
    if text and text ~= "" then GameTooltip:AddLine(text, 1, 1, 1, true) end
    if extra and extra ~= "" then GameTooltip:AddLine(extra, 0.62, 0.83, 1, true) end
    GameTooltip:Show()
end
function ns.HideTip() if GameTooltip then GameTooltip:Hide() end end

-- standard tooltip of a widget: w.tipTitle / w.tipText are English keys, w.tipCmd the command (or a function)
local function WidgetTip(self)
    if self.tipFn then return self.tipFn(self) end
    if not self.tipTitle and not self.tipText then return end
    local cmd = self.tipCmd
    if type(cmd) == "function" then cmd = cmd(true) end
    ns.Tip(self, T(self.tipTitle or ""), self.tipText and T(self.tipText) or nil, self.accent,
        cmd and (T("Command: ") .. cmd) or nil)
end
ns.WidgetTip = WidgetTip

---------------------------------------------------------------------------------------------------- buttons
-- style: "normal" | "primary" (gold) | "danger" (red) | "accent" (coloured strip, color = accent)
local STYLE = {
    normal  = { fill = C.btn, text = C.text },
    primary = { fill = { 0.55, 0.40, 0.12, 1 }, text = { 1, 0.93, 0.75 } },
    danger  = { fill = { 0.42, 0.13, 0.13, 1 }, text = { 1, 0.85, 0.85 } },
    accent  = { fill = C.btn, text = C.text },
}

local function PaintButton(b)
    local st = STYLE[b.style] or STYLE.normal
    local fill = st.fill
    if b.active then fill = Mix(b.accent, C.btn, 0.35) end
    if b.hovered and not b.disabled then fill = Mix(fill, { 1, 1, 1 }, 0.92) end
    if b.down and not b.disabled then fill = Mix(fill, { 0, 0, 0 }, 0.7) end
    SetTex(b.fill, fill)
    if b.hovered and not b.disabled then SetTex(b.bd, b.accent or C.gold, 0.8) else SetTex(b.bd, C.border) end
    local tc = b.disabled and C.muted or (b.active and C.text or st.text)
    b.label:SetTextColor(tc[1], tc[2], tc[3])
    b:SetAlpha(b.disabled and 0.55 or 1)
    if b.strip then b.strip:SetShown(b.style == "accent" or b.active) end
end
ns.PaintButton = PaintButton

function ns.Button(parent, w, h, key, style, icon, accent)
    local b = CreateFrame("Button", nil, parent)
    b:SetSize(w, h)
    b.style = style or "normal"
    b.accent = accent or C.gold
    ns.Box(b, C.btn)
    b.strip = Tex(b, "ARTWORK", b.accent)
    b.strip:SetPoint("TOPLEFT", 1, -1)
    b.strip:SetPoint("BOTTOMLEFT", 1, 1)
    b.strip:SetWidth(2)
    local textLeft = 0
    if icon then
        b.icon = b:CreateTexture(nil, "ARTWORK")
        b.icon:SetSize(h - 8, h - 8)
        b.icon:SetPoint("LEFT", b, "LEFT", 5, 0)
        ns.SetIcon(b.icon, icon)
        textLeft = h - 4
    end
    b.label = ns.Text(b, 11, C.text)
    b.label:SetJustifyH("CENTER")
    if b.label.SetWordWrap then b.label:SetWordWrap(false) end
    b.label:SetPoint("CENTER", textLeft / 2, 0)
    FitText(b.label, w - 10 - textLeft, 11)
    if key then ns.SetLabel(b.label, key) end
    b:RegisterForClicks("LeftButtonUp", "RightButtonUp")
    b:SetScript("OnEnter", function(self) self.hovered = true; PaintButton(self); WidgetTip(self) end)
    b:SetScript("OnLeave", function(self) self.hovered = false; self.down = false; PaintButton(self); ns.HideTip() end)
    b:SetScript("OnMouseDown", function(self) self.down = true; PaintButton(self) end)
    b:SetScript("OnMouseUp", function(self) self.down = false; PaintButton(self) end)
    b:SetScript("OnClick", function(self, mouse)
        if self.disabled then return end
        if PlaySound and SOUNDKIT and SOUNDKIT.IG_MAINMENU_OPTION_CHECKBOX_ON then
            pcall(PlaySound, SOUNDKIT.IG_MAINMENU_OPTION_CHECKBOX_ON)
        end
        if self.onClick then self.onClick(self, mouse) end
    end)
    function b:SetDisabled(v) self.disabled = v and true or false; PaintButton(self) end
    function b:SetActive(v) self.active = v and true or false; PaintButton(self) end
    function b:SetKey(k) ns.SetLabel(self.label, k) end
    PaintButton(b)
    return b
end

-- square icon button without text (header, list rows)
function ns.IconButton(parent, size, icon, tipTitle, tipText)
    local b = CreateFrame("Button", nil, parent)
    b:SetSize(size, size)
    b.hl = Tex(b, "BACKGROUND", C.text)
    b.hl:SetAllPoints()
    b.hl:SetAlpha(0)
    b.icon = b:CreateTexture(nil, "ARTWORK")
    b.icon:SetPoint("CENTER")
    b.icon:SetSize(size - 4, size - 4)
    if icon then b.icon:SetTexture(icon) end
    b.tipTitle, b.tipText = tipTitle, tipText
    b:RegisterForClicks("LeftButtonUp", "RightButtonUp")
    b:SetScript("OnEnter", function(self) self.hl:SetAlpha(0.10); WidgetTip(self) end)
    b:SetScript("OnLeave", function(self) self.hl:SetAlpha(0); ns.HideTip() end)
    b:SetScript("OnClick", function(self, mouse) if self.onClick then self.onClick(self, mouse) end end)
    return b
end

-- tile: spell icon left, label right, a state light (for on/off switches) — the main control of the pages
function ns.Tile(parent, w, h, icon, key, accent)
    local b = CreateFrame("Button", nil, parent)
    b:SetSize(w, h)
    b.accent = accent or C.gold
    ns.Box(b, C.btn)
    local isz = h - 8
    b.iconBd = Tex(b, "ARTWORK", { 0, 0, 0 })
    b.iconBd:SetSize(isz + 2, isz + 2)
    b.iconBd:SetPoint("LEFT", b, "LEFT", 3, 0)
    b.icon = b:CreateTexture(nil, "OVERLAY")
    b.icon:SetSize(isz, isz)
    b.icon:SetPoint("CENTER", b.iconBd, "CENTER")
    ns.SetIcon(b.icon, icon)
    b.label = ns.Text(b, 11, C.text)
    b.label:SetPoint("LEFT", b.iconBd, "RIGHT", 7, 0)
    if b.label.SetWordWrap then b.label:SetWordWrap(false) end
    FitText(b.label, w - isz - 24, 11)
    if key then ns.SetLabel(b.label, key) end
    b.light = Tex(b, "OVERLAY", C.border)
    b.light:SetSize(6, 6)
    b.light:SetPoint("RIGHT", b, "RIGHT", -6, 0)
    b.light:Hide()
    b.strip = Tex(b, "ARTWORK", b.accent)
    b.strip:SetPoint("BOTTOMLEFT", 1, 1)
    b.strip:SetPoint("BOTTOMRIGHT", -1, 1)
    b.strip:SetHeight(2)
    b.strip:Hide()
    local function Paint(self)
        local fill = C.btn
        if self.state == "on" then fill = Mix(self.accent, C.btn, 0.22) end
        if self.hovered then fill = Mix(fill, { 1, 1, 1 }, 0.92) end
        if self.down then fill = Mix(fill, { 0, 0, 0 }, 0.7) end
        SetTex(self.fill, fill)
        SetTex(self.bd, self.hovered and self.accent or (self.state == "on" and Mix(self.accent, C.border, 0.6) or C.border), self.hovered and 0.85 or 1)
        if self.isToggle then
            self.light:Show()
            SetTex(self.light, (self.state == "on" and C.ok) or (self.state == "off" and C.bad) or C.border)
        end
        self.strip:SetShown(self.state == "on")
        self.icon:SetDesaturated(self.disabled and true or false)
        self:SetAlpha(self.disabled and 0.5 or 1)
    end
    b.Paint = Paint
    b:RegisterForClicks("LeftButtonUp", "RightButtonUp")
    b:SetScript("OnEnter", function(self) self.hovered = true; Paint(self); WidgetTip(self) end)
    b:SetScript("OnLeave", function(self) self.hovered = false; self.down = false; Paint(self); ns.HideTip() end)
    b:SetScript("OnMouseDown", function(self) self.down = true; Paint(self) end)
    b:SetScript("OnMouseUp", function(self) self.down = false; Paint(self) end)
    b:SetScript("OnClick", function(self, mouse)
        if self.disabled then return end
        if self.onClick then self.onClick(self, mouse) end
    end)
    function b:SetState(s) self.state = s; Paint(self) end
    function b:SetDisabled(v) self.disabled = v and true or false; Paint(self) end
    Paint(b)
    return b
end

-- places tiles in a grid; defs = { { icon, key, tip, cmd | onClick, opts } ... }; returns the tiles and the height
function ns.TileGrid(parent, x, y, cols, w, h, gap, defs, accent)
    local tiles = {}
    for i, d in ipairs(defs) do
        local col, row = (i - 1) % cols, math.floor((i - 1) / cols)
        local t = ns.Tile(parent, w, h, d.icon, d.key, d.accent or accent)
        t:SetPoint("TOPLEFT", parent, "TOPLEFT", x + col * (w + gap), y - row * (h + gap))
        t.tipTitle, t.tipText, t.tipCmd = d.key, d.tip, d.cmd
        t.def = d
        if d.toggle then
            t.isToggle = true
            t.tipFn = function(self)
                local st = ns.toggles[d.toggle]
                local stText = (st == "on" and ("|cff" .. ns.HEX.ok .. T("on") .. "|r"))
                    or (st == "off" and ("|cff" .. ns.HEX.bad .. T("off") .. "|r")) or ("|cff" .. ns.HEX.muted .. T("unknown") .. "|r")
                ns.Tip(self, T(d.key), T(d.tip or "") .. "\n" .. T("State: ") .. stText, self.accent,
                    T("Command: ") .. d.cmd .. " on / off")
            end
            t.onClick = function()
                local want = (ns.toggles[d.toggle] == "on") and "off" or "on"
                if ns.Run(d.cmd .. " " .. want) == true then ns.SetToggle(d.toggle, want) end
            end
            t:SetState(ns.toggles[d.toggle])
            ns.On("TOGGLE", function(id, st) if id == d.toggle then t:SetState(st) end end)
        elseif d.onClick then
            t.onClick = d.onClick
        elseif d.cmd then
            t.onClick = function()
                local cmd = d.cmd
                if type(cmd) == "function" then cmd = cmd() end
                if cmd then ns.Run(cmd, d.opts) end
            end
        end
        if d.disabled then t:SetDisabled(true) end   -- greyed out and not clickable; the tooltip says why
        tiles[#tiles + 1] = t
    end
    local rows = math.ceil(#defs / cols)
    return tiles, rows * h + (rows - 1) * gap
end

---------------------------------------------------------------------------------------------------- cards and headings
function ns.Card(parent, w, h)
    local f = CreateFrame("Frame", nil, parent)
    f:SetSize(w, h)
    ns.Box(f, C.card)
    return f
end

-- section heading: coloured tick + label + hairline
function ns.Heading(parent, key, color, w)
    local f = CreateFrame("Frame", nil, parent)
    f:SetSize(w or 200, 16)
    local tick = Tex(f, "ARTWORK", color or C.gold)
    tick:SetSize(3, 10)
    tick:SetPoint("LEFT", 0, 0)
    f.text = ns.Text(f, 11, color or C.gold, key)
    f.text:SetPoint("LEFT", tick, "RIGHT", 6, 0)
    local line = Tex(f, "ARTWORK", C.border)
    line:SetHeight(1)
    line:SetPoint("LEFT", f.text, "RIGHT", 8, 0)
    line:SetPoint("RIGHT", f, "RIGHT", 0, 0)
    return f
end

---------------------------------------------------------------------------------------------------- input fields
function ns.Input(parent, w, h, placeholder, numeric)
    local box = CreateFrame("EditBox", nil, parent)
    box:SetSize(w, h)
    box:SetAutoFocus(false)
    box:SetFontObject(ChatFontNormal)
    box:SetTextInsets(8, 8, 0, 0)
    box:SetMaxLetters(240)
    if numeric then box:SetNumeric(true) end
    ns.Box(box, C.field)
    box.fgSize = 12
    ns.ApplyFont(box)
    box:SetTextColor(C.text[1], C.text[2], C.text[3])
    texts[#texts + 1] = box
    box.ph = ns.Text(box, 11, C.muted, placeholder)
    box.ph:SetPoint("LEFT", box, "LEFT", 8, 0)
    box.ph:SetPoint("RIGHT", box, "RIGHT", -8, 0)
    if box.ph.SetWordWrap then box.ph:SetWordWrap(false) end
    local function Ph(self) self.ph:SetShown(self:GetText() == "" and not self:HasFocus()) end
    box:SetScript("OnEditFocusGained", function(self) SetTex(self.bd, C.gold, 0.8); Ph(self) end)
    box:SetScript("OnEditFocusLost", function(self) SetTex(self.bd, C.border); Ph(self) end)
    box:SetScript("OnEscapePressed", function(self) self:ClearFocus() end)
    box:SetScript("OnEnterPressed", function(self)
        if self.onEnter then self.onEnter(self) else self:ClearFocus() end
    end)
    box:SetScript("OnTextChanged", function(self, user)
        Ph(self)
        if self.onChange then self.onChange(self, user) end
    end)
    function box:Value() return ns.Trim(self:GetText()) end
    return box
end

-- number field with − / + buttons
function ns.Stepper(parent, w, h, min, max, value)
    local f = CreateFrame("Frame", nil, parent)
    f:SetSize(w, h)
    local minus = ns.Button(f, h, h, nil, "normal")
    minus.label:SetText("-")
    minus:SetPoint("LEFT")
    local plus = ns.Button(f, h, h, nil, "normal")
    plus.label:SetText("+")
    plus:SetPoint("RIGHT")
    local box = ns.Input(f, w - 2 * h - 4, h, nil, true)
    box:SetPoint("LEFT", minus, "RIGHT", 2, 0)
    box:SetJustifyH("CENTER")
    f.box = box
    function f:Get() return math.max(min, math.min(max, tonumber(box:GetText()) or min)) end
    function f:Set(v) box:SetText(tostring(math.max(min, math.min(max, v)))) end
    minus.onClick = function() f:Set(f:Get() - (IsShiftKeyDown() and 10 or 1)) end
    plus.onClick = function() f:Set(f:Get() + (IsShiftKeyDown() and 10 or 1)) end
    f:Set(value or min)
    return f
end

---------------------------------------------------------------------------------------------------- drop-down
local openMenu
local menu = CreateFrame("Frame", "ForeverGMPanelMenu", UIParent)
menu:SetFrameStrata("FULLSCREEN_DIALOG")
menu:SetClampedToScreen(true)
menu:Hide()
ns.Box(menu, C.cardHi)
menu.rows = {}
menu:SetScript("OnHide", function() openMenu = nil end)

-- items = { { value = x, key = "English label" } }; get() returns the current value, set(value) is called on a choice
function ns.Dropdown(parent, w, h, items, get, set)
    local d = ns.Button(parent, w, h, nil, "normal")
    d.label:ClearAllPoints()
    d.label:SetPoint("LEFT", d, "LEFT", 8, 0)
    d.label:SetJustifyH("LEFT")
    FitText(d.label, w - 26, 11)
    local arrow = ns.Text(d, 11, C.muted)
    arrow:SetPoint("RIGHT", d, "RIGHT", -8, 0)
    arrow:SetText("v")
    d.items = items
    function d:Refresh()
        local cur = get()
        for _, it in ipairs(self.items) do
            if it.value == cur then
                if it.raw then self.label.fgKey = nil; self.label:SetText(it.key) else ns.SetLabel(self.label, it.key) end
                if it.color then self.label:SetTextColor(it.color[1], it.color[2], it.color[3]) end
                return
            end
        end
        self.label:SetText("")
    end
    d.onClick = function(self)
        if openMenu == self then menu:Hide(); return end
        for _, r in ipairs(menu.rows) do r:Hide() end
        local rowH = 20
        for i, it in ipairs(self.items) do
            local r = menu.rows[i]
            if not r then
                r = CreateFrame("Button", nil, menu)
                r:SetHeight(rowH)
                r.hl = Tex(r, "BACKGROUND", C.gold, 0.18)
                r.hl:SetAllPoints()
                r.hl:Hide()
                r.text = ns.Text(r, 11, C.text)
                r.text:SetPoint("LEFT", r, "LEFT", 8, 0)
                r:SetScript("OnEnter", function(s) s.hl:Show() end)
                r:SetScript("OnLeave", function(s) s.hl:Hide() end)
                menu.rows[i] = r
            end
            r:ClearAllPoints()
            r:SetPoint("TOPLEFT", menu, "TOPLEFT", 1, -1 - (i - 1) * rowH)
            r:SetPoint("TOPRIGHT", menu, "TOPRIGHT", -1, -1 - (i - 1) * rowH)
            r.text:SetText(it.raw and it.key or T(it.key))
            local c = it.color or ((it.value == get()) and C.gold or C.text)
            r.text:SetTextColor(c[1], c[2], c[3])
            r:SetScript("OnClick", function()
                menu:Hide()
                set(it.value)
                self:Refresh()
            end)
            r:Show()
        end
        menu:SetSize(math.max(w, 120), #self.items * rowH + 2)
        menu:ClearAllPoints()
        menu:SetPoint("TOPLEFT", self, "BOTTOMLEFT", 0, -2)
        menu:SetScale(self:GetEffectiveScale() / UIParent:GetEffectiveScale())
        menu:Show()
        openMenu = self
    end
    ns.On("LANG", function() d:Refresh() end)
    d:Refresh()
    return d
end

---------------------------------------------------------------------------------------------------- list with icons
-- opts: rowH, icon (true), onSelect(item, right), onEnter(row, item), empty (English key or function)
-- items: { key, icon, title, color, sub, right, ... }
function ns.List(parent, w, h, opts)
    opts = opts or {}
    local rowH = opts.rowH or 34
    local l = CreateFrame("Frame", nil, parent)
    l:SetSize(w, h)
    ns.Box(l, C.field)
    l.items, l.offset, l.rows = {}, 0, {}
    local n = math.floor((h - 2) / rowH)
    l.nRows = n
    -- scroll bar
    local track = Tex(l, "ARTWORK", C.border, 0.6)
    track:SetPoint("TOPRIGHT", l, "TOPRIGHT", -2, -2)
    track:SetPoint("BOTTOMRIGHT", l, "BOTTOMRIGHT", -2, 2)
    track:SetWidth(3)
    local thumb = Tex(l, "OVERLAY", C.gold, 0.7)
    thumb:SetWidth(3)
    for i = 1, n do
        local r = CreateFrame("Button", nil, l)
        r:SetSize(w - 8, rowH)
        r:SetPoint("TOPLEFT", l, "TOPLEFT", 1, -1 - (i - 1) * rowH)
        r:RegisterForClicks("LeftButtonUp", "RightButtonUp")
        r.bg = Tex(r, "BACKGROUND", C.text, 0)
        r.bg:SetAllPoints()
        r.sel = Tex(r, "BORDER", C.gold, 0.14)
        r.sel:SetAllPoints()
        r.selBar = Tex(r, "ARTWORK", C.gold)
        r.selBar:SetPoint("TOPLEFT")
        r.selBar:SetPoint("BOTTOMLEFT")
        r.selBar:SetWidth(2)
        local x = 8
        if opts.icon ~= false then
            local isz = rowH - 8
            r.iconBd = Tex(r, "ARTWORK", { 0, 0, 0 })
            r.iconBd:SetSize(isz + 2, isz + 2)
            r.iconBd:SetPoint("LEFT", r, "LEFT", 6, 0)
            r.icon = r:CreateTexture(nil, "OVERLAY")
            r.icon:SetSize(isz, isz)
            r.icon:SetPoint("CENTER", r.iconBd, "CENTER")
            x = isz + 14
        end
        r.title = ns.Text(r, 12, C.text)
        r.right = ns.Text(r, 10, C.muted)
        r.right:SetPoint("RIGHT", r, "RIGHT", -8, 0)
        r.right:SetJustifyH("RIGHT")
        if r.title.SetWordWrap then r.title:SetWordWrap(false) end
        if rowH >= 30 then
            r.title:SetPoint("TOPLEFT", r, "TOPLEFT", x, -4)
            r.sub = ns.Text(r, 10, C.muted)
            r.sub:SetPoint("BOTTOMLEFT", r, "BOTTOMLEFT", x, 4)
            r.sub:SetWidth(w - x - 20)
            if r.sub.SetWordWrap then r.sub:SetWordWrap(false) end
        else
            r.title:SetPoint("LEFT", r, "LEFT", x, 0)
        end
        r.title:SetPoint("RIGHT", r.right, "LEFT", -6, 0)
        r:SetScript("OnEnter", function(self)
            if not self.item then return end
            self.bg:SetAlpha(0.06)
            if opts.onEnter then opts.onEnter(self, self.item) end
        end)
        r:SetScript("OnLeave", function(self) self.bg:SetAlpha(0); ns.HideTip() end)
        r:SetScript("OnClick", function(self, mouse)
            if not self.item then return end
            if mouse ~= "RightButton" or opts.selectOnRight then l.selected = self.item.key; l:Refresh() end
            if opts.onSelect then opts.onSelect(self.item, mouse == "RightButton") end
        end)
        if opts.onDouble then
            r:SetScript("OnDoubleClick", function(self) if self.item then opts.onDouble(self.item) end end)
        end
        l.rows[i] = r
    end
    l.empty = ns.Text(l, 11, C.muted)
    l.empty:SetPoint("CENTER")
    l.empty:SetWidth(w - 40)
    l.empty:SetJustifyH("CENTER")
    function l:Refresh()
        local maxOff = math.max(0, #self.items - n)
        if self.offset > maxOff then self.offset = maxOff end
        for i, r in ipairs(self.rows) do
            local it = self.items[i + self.offset]
            r.item = it
            if it then
                r:Show()
                if r.icon then
                    ns.SetIcon(r.icon, it.icon or "Interface\\Icons\\INV_Misc_QuestionMark")
                    r.icon:Show(); r.iconBd:Show()
                end
                r.title:SetText(it.title or "")
                local c = it.color or C.text
                r.title:SetTextColor(c[1], c[2], c[3])
                if r.sub then r.sub:SetText(it.sub or "") end
                r.right:SetText(it.right or "")
                local on = (self.selected ~= nil and it.key == self.selected)
                r.sel:SetShown(on)
                r.selBar:SetShown(on)
            else
                r:Hide()
            end
        end
        if #self.items == 0 then
            local e = opts.empty
            if type(e) == "function" then e = e() else e = e and T(e) end
            self.empty:SetText(e or "")
            self.empty:Show()
        else
            self.empty:Hide()
        end
        if #self.items > n then
            local th = math.max(16, (h - 4) * n / #self.items)
            thumb:SetHeight(th)
            thumb:ClearAllPoints()
            thumb:SetPoint("TOPRIGHT", l, "TOPRIGHT", -2, -2 - (h - 4 - th) * (self.offset / maxOff))
            thumb:Show(); track:Show()
        else
            thumb:Hide(); track:Hide()
        end
    end
    function l:SetItems(items, keepScroll)
        self.items = items or {}
        if not keepScroll then self.offset = 0 end
        self:Refresh()
    end
    l:EnableMouseWheel(true)
    l:SetScript("OnMouseWheel", function(self, delta)
        self.offset = math.max(0, self.offset - delta * (IsShiftKeyDown() and n or 3))
        self:Refresh()
    end)
    ns.On("LANG", function() l:Refresh() end)
    return l
end

---------------------------------------------------------------------------------------------------- 3D preview
-- ShowItem(id) tries the item on your character (armour and weapons) or shows its icon; ShowCreature(entry) shows a
-- creature, ShowUnit(unit) a unit. Drag to turn it, mouse wheel to zoom.
function ns.ModelView(parent, w, h)
    local v = CreateFrame("Frame", nil, parent)
    v:SetSize(w, h)
    ns.Box(v, C.field)
    local glow = Tex(v, "BORDER", { 1, 1, 1 })
    glow:SetPoint("TOPLEFT", 1, -1)
    glow:SetPoint("BOTTOMRIGHT", -1, 1)
    ns.Gradient(glow, { 0.03, 0.035, 0.045, 1 }, { 0.12, 0.11, 0.09, 1 })
    local floor = Tex(v, "ARTWORK", C.gold, 0.25)
    floor:SetHeight(1)
    floor:SetPoint("BOTTOMLEFT", 20, 28)
    floor:SetPoint("BOTTOMRIGHT", -20, 28)

    local function NewModel(kind)
        local ok, m = pcall(CreateFrame, kind, nil, v)
        if not ok or not m then m = CreateFrame("PlayerModel", nil, v) end
        m:SetPoint("TOPLEFT", 2, -2)
        m:SetPoint("BOTTOMRIGHT", -2, 2)
        m:Hide()
        return m
    end
    v.dress = NewModel("DressUpModel")
    v.unit = NewModel("PlayerModel")
    -- objects: a model scene with one actor; the camera is placed from the model's size so small and big ones fit
    local okScene, scene = pcall(CreateFrame, "ModelScene", nil, v)
    if okScene and scene and scene.CreateActor then
        scene:SetPoint("TOPLEFT", 2, -2)
        scene:SetPoint("BOTTOMRIGHT", -2, 2)
        scene:Hide()
        pcall(scene.SetCameraFieldOfView, scene, 0.6)
        pcall(scene.SetLightVisible, scene, true)
        pcall(scene.SetLightAmbientColor, scene, 0.75, 0.75, 0.75)
        pcall(scene.SetLightDiffuseColor, scene, 0.85, 0.82, 0.75)
        pcall(scene.SetLightDirection, scene, -0.6, 0.4, -0.7)
        v.scene = scene
    end

    v.bigIconBd = Tex(v, "ARTWORK", { 0, 0, 0 })
    v.bigIconBd:SetSize(68, 68)
    v.bigIconBd:SetPoint("CENTER", 0, 10)
    v.bigIcon = v:CreateTexture(nil, "OVERLAY")
    v.bigIcon:SetSize(64, 64)
    v.bigIcon:SetPoint("CENTER", v.bigIconBd, "CENTER")
    v.msg = ns.Text(v, 11, C.muted)
    v.msg:SetPoint("CENTER", 0, -40)
    v.msg:SetWidth(w - 30)
    v.msg:SetJustifyH("CENTER")
    v.hint = ns.Text(v, 9, C.muted, "Drag: turn · Wheel: zoom")
    v.hint:SetPoint("BOTTOM", v, "BOTTOM", 0, 8)
    v.hint:SetJustifyH("CENTER")

    local cur, facing, zoom = nil, 0, 1
    local function Apply()
        if not cur then return end
        if cur == v.scene then
            -- camera on the +X axis looking back at the model in the middle; distance from its radius and the zoom
            local a, d = cur.actor, (cur.radius or 1) * 3.6 * zoom
            if a then pcall(a.SetYaw, a, facing) end
            pcall(cur.SetCameraPosition, cur, d, 0, 0)
            pcall(cur.SetCameraOrientationByYawPitchRoll, cur, math.pi, 0, 0)
            pcall(cur.SetCameraNearClip, cur, math.max(0.01, d * 0.01))
            pcall(cur.SetCameraFarClip, cur, d * 4 + 100)
            return
        end
        pcall(cur.SetFacing, cur, facing)
        if cur.SetCamDistanceScale then pcall(cur.SetCamDistanceScale, cur, zoom) end
    end
    local function Use(m)
        v.dress:Hide(); v.unit:Hide(); v.bigIcon:Hide(); v.bigIconBd:Hide()
        if v.scene then v.scene:Hide() end
        v.msg.fgKey = nil
        v.msg:SetText("")
        cur = m
        facing, zoom = 0, 1
        if m then m:Show(); v.hint:Show() else v.hint:Hide() end
    end
    function v:Clear(key)
        Use(nil)
        if key then ns.SetLabel(self.msg, key) else self.msg.fgKey = nil; self.msg:SetText("") end
    end
    function v:ShowIcon(icon, key)
        Use(nil)
        ns.SetIcon(self.bigIcon, icon)
        self.bigIcon:Show(); self.bigIconBd:Show()
        if key then ns.SetLabel(self.msg, key) end
    end
    local NOT_WORN = { [""] = true, INVTYPE_NON_EQUIP = true, INVTYPE_NON_EQUIP_IGNORE = true, INVTYPE_BAG = true,
                       INVTYPE_QUIVER = true, INVTYPE_AMMO = true, INVTYPE_TRINKET = true, INVTYPE_FINGER = true,
                       INVTYPE_NECK = true, INVTYPE_RELIC = true, INVTYPE_THROWN = true }
    function v:ShowItem(id)
        local info = ns.ItemInfo(id)
        if info and info.equipLoc and not NOT_WORN[info.equipLoc] then
            Use(self.dress)
            pcall(self.dress.SetUnit, self.dress, "player")
            if self.dress.Undress and self.undress then pcall(self.dress.Undress, self.dress) end
            pcall(self.dress.TryOn, self.dress, info.link or ("item:" .. id))
            Apply()
        else
            self:ShowIcon(info and info.icon, info and info.equipLoc == nil and "Loading item data ..." or nil)
        end
    end
    function v:ShowCreature(entry)
        Use(self.unit)
        local m = self.unit
        if m.ClearModel then m:ClearModel() end
        pcall(m.SetCreature, m, tonumber(entry))
        Apply()
        -- the server sends the creature's data first: try again a moment later
        if C_Timer and C_Timer.After then
            local want = entry
            C_Timer.After(0.6, function() if v.creature == want and cur == m then pcall(m.SetCreature, m, tonumber(want)); Apply() end end)
            C_Timer.After(1.8, function() if v.creature == want and cur == m then pcall(m.SetCreature, m, tonumber(want)); Apply() end end)
        end
        self.creature = entry
    end
    function v:ShowUnit(unit)
        Use(self.unit)
        pcall(self.unit.SetUnit, self.unit, unit)
        Apply()
    end
    -- an object's model by file ID (Data_ObjectModels.lua); returns false when the client can't show it here
    function v:ShowFile(fileID, radius)
        local s = self.scene
        if not (s and fileID) then return false end
        Use(s)
        if not s.actor then
            local ok, a = pcall(s.CreateActor, s)
            s.actor = ok and a or nil
        end
        local a = s.actor
        if not a then Use(nil); return false end
        if a.ClearModel then pcall(a.ClearModel, a) end
        local ok, set = pcall(a.SetModelByFileID, a, fileID)
        if not ok or set == false then Use(nil); return false end
        pcall(a.SetUseCenterForOrigin, a, true, true, true)
        pcall(a.SetPosition, a, 0, 0, 0)
        s.radius = math.max(0.3, math.min(radius or 1, 60))
        Apply()
        return true
    end
    function v:ShowDisplay(displayId)
        Use(self.unit)
        if self.unit.SetDisplayInfo then pcall(self.unit.SetDisplayInfo, self.unit, tonumber(displayId)) end
        Apply()
    end

    -- turning and zooming
    v:EnableMouse(true)
    v:EnableMouseWheel(true)
    v:SetScript("OnMouseDown", function(self, btn)
        if btn ~= "LeftButton" then return end
        if not cur then                       -- no model yet: the page may load one on a click (v.onIconClick)
            if self.onIconClick then self.onIconClick() end
            return
        end
        self.dragX = GetCursorPosition()
        self:SetScript("OnUpdate", function(s)
            local x = GetCursorPosition()
            facing = facing + (x - s.dragX) * 0.012
            s.dragX = x
            Apply()
        end)
    end)
    v:SetScript("OnMouseUp", function(self) self:SetScript("OnUpdate", nil) end)
    v:SetScript("OnHide", function(self) self:SetScript("OnUpdate", nil) end)
    v:SetScript("OnMouseWheel", function(_, delta)
        zoom = math.max(0.4, math.min(3, zoom - delta * 0.15))
        Apply()
    end)
    v:Clear()
    return v
end

---------------------------------------------------------------------------------------------------- confirmation window
local dlg
local function BuildDialog()
    dlg = CreateFrame("Frame", "ForeverGMPanelConfirm", UIParent)
    dlg:SetSize(430, 210)
    dlg:SetPoint("CENTER", 0, 120)
    dlg:SetFrameStrata("FULLSCREEN_DIALOG")
    dlg:SetClampedToScreen(true)
    dlg:EnableMouse(true)
    dlg:SetMovable(true)
    dlg:RegisterForDrag("LeftButton")
    dlg:SetScript("OnDragStart", dlg.StartMoving)
    dlg:SetScript("OnDragStop", dlg.StopMovingOrSizing)
    ns.Box(dlg, C.bg)
    dlg.top = Tex(dlg, "ARTWORK", C.gold)
    dlg.top:SetPoint("TOPLEFT", 1, -1)
    dlg.top:SetPoint("TOPRIGHT", -1, -1)
    dlg.top:SetHeight(2)
    dlg.iconBd = Tex(dlg, "ARTWORK", { 0, 0, 0 })
    dlg.iconBd:SetSize(42, 42)
    dlg.iconBd:SetPoint("TOPLEFT", 16, -18)
    dlg.icon = dlg:CreateTexture(nil, "OVERLAY")
    dlg.icon:SetSize(40, 40)
    dlg.icon:SetPoint("CENTER", dlg.iconBd, "CENTER")
    dlg.model = CreateFrame("PlayerModel", nil, dlg)
    dlg.model:SetSize(110, 120)
    dlg.model:SetPoint("TOPLEFT", 8, -12)
    dlg.title = ns.Text(dlg, 15, C.gold)
    dlg.text = ns.Text(dlg, 12, C.text)
    dlg.text:SetJustifyV("TOP")
    dlg.cmdBox = CreateFrame("Frame", nil, dlg)
    ns.Box(dlg.cmdBox, C.field)
    dlg.cmdBox:SetHeight(22)
    dlg.cmd = ns.Text(dlg.cmdBox, 11, { 0.62, 0.83, 1 })
    dlg.cmd:SetPoint("LEFT", 8, 0)
    dlg.cmd:SetPoint("RIGHT", -8, 0)
    if dlg.cmd.SetWordWrap then dlg.cmd:SetWordWrap(false) end
    dlg.ok = ns.Button(dlg, 150, 26, "Do it", "primary")
    dlg.ok:SetPoint("BOTTOMRIGHT", dlg, "BOTTOM", -4, 14)
    dlg.no = ns.Button(dlg, 150, 26, "Cancel", "normal")
    dlg.no:SetPoint("BOTTOMLEFT", dlg, "BOTTOM", 4, 14)
    dlg.no.onClick = function() dlg:Hide() end
    -- send first, hide after: on the Forever client the chat send needs the click's hardware event, and
    -- hiding the frame first ends it, so the command was silently blocked (report and fix by a tester)
    dlg.ok.onClick = function()
        local fn = dlg.accept
        dlg.accept = nil
        if fn then fn() end
        if not dlg.accept then dlg:Hide() end   -- fn may have opened a new confirmation: leave that one up
    end
    if UISpecialFrames then tinsert(UISpecialFrames, "ForeverGMPanelConfirm") end   -- Esc = cancel
    dlg:Hide()
end

-- opts: title, text, cmd, icon, creature (entry: shown as a model), danger (red button), accept, okKey
function ns.Confirm(opts)
    if not dlg then BuildDialog() end
    local left = 70
    if opts.creature then
        dlg.icon:Hide(); dlg.iconBd:Hide()
        dlg.model:Show()
        if dlg.model.ClearModel then dlg.model:ClearModel() end
        pcall(dlg.model.SetCreature, dlg.model, tonumber(opts.creature))
        left = 126
    else
        dlg.model:Hide()
        dlg.icon:Show(); dlg.iconBd:Show()
        ns.SetIcon(dlg.icon, opts.icon or (opts.danger and "Interface\\Icons\\Spell_Shadow_SacrificialShield"
            or "Interface\\Icons\\INV_Misc_QuestionMark"))
    end
    dlg.title:ClearAllPoints()
    dlg.title:SetPoint("TOPLEFT", dlg, "TOPLEFT", left, -18)
    dlg.title:SetPoint("RIGHT", dlg, "RIGHT", -16, 0)
    dlg.text:ClearAllPoints()
    dlg.text:SetPoint("TOPLEFT", dlg.title, "BOTTOMLEFT", 0, -8)
    dlg.text:SetPoint("RIGHT", dlg, "RIGHT", -16, 0)
    dlg.text:SetHeight(64)
    dlg.cmdBox:ClearAllPoints()
    dlg.cmdBox:SetPoint("BOTTOMLEFT", dlg, "BOTTOMLEFT", left, 52)
    dlg.cmdBox:SetPoint("RIGHT", dlg, "RIGHT", -16, 0)
    dlg.title:SetText(opts.title or T("Are you sure?"))
    dlg.text:SetText(opts.text or "")
    dlg.cmd:SetText(opts.cmd or "")
    dlg.cmdBox:SetShown(opts.cmd ~= nil)
    dlg.ok.style = opts.danger and "danger" or "primary"
    dlg.ok:SetKey(opts.okKey or "Do it")
    dlg.no:SetKey("Cancel")
    ns.PaintButton(dlg.ok)
    SetTex(dlg.top, opts.danger and C.bad or C.gold)
    dlg.accept = opts.accept
    dlg:SetScale(ns.DB and ns.DB.scale or 1)
    dlg:Show()
    if PlaySound and SOUNDKIT and SOUNDKIT.IG_MAINMENU_OPEN then pcall(PlaySound, SOUNDKIT.IG_MAINMENU_OPEN) end
end

---------------------------------------------------------------------------------------------------- flags (drawn from rectangles, no files)
local FLAG_COLORS = {
    w = { 0.96, 0.96, 0.96 }, r = { 0.80, 0.14, 0.20 }, b = { 0.12, 0.26, 0.60 }, nb = { 0.24, 0.23, 0.43 },
    k = { 0.08, 0.08, 0.08 }, y = { 0.98, 0.80, 0.12 }, g = { 0.00, 0.55, 0.27 }, br = { 0.45, 0.25, 0.12 },
}
local FLAG_PIX = {
    us = function(x, y)
        if x < 8 and y < 8 then
            if x % 2 == 1 and y % 2 == 1 and x <= 5 and y <= 5 then return "w" end
            return "nb"
        end
        return (math.floor(y / 2) % 2 == 0) and "r" or "w"
    end,
    gb = function(x, y)
        if (x >= 8 and x <= 9) or (y >= 6 and y <= 7) then return "r" end
        if (x >= 7 and x <= 10) or (y >= 5 and y <= 8) then return "w" end
        local d = math.min(math.abs(x * 13 / 17 - y), math.abs((17 - x) * 13 / 17 - y))
        if d <= 0.55 then return "r" end
        if d <= 1.5 then return "w" end
        return "b"
    end,
    de = function(x, y) if y < 5 then return "k" elseif y < 9 then return "r" end return "y" end,
    es = function(x, y) if y < 4 or y >= 10 then return "r" end return "y" end,
    mx = function(x, y)
        if x >= 8 and x <= 9 and y >= 5 and y <= 8 then return "br" end
        if x < 6 then return "g" elseif x < 12 then return "w" end
        return "r"
    end,
    fr = function(x, y) if x < 6 then return "b" elseif x < 12 then return "w" end return "r" end,
    it = function(x, y) if x < 6 then return "g" elseif x < 12 then return "w" end return "r" end,
    kr = function(x, y)
        if x >= 6 and x <= 11 and y >= 3 and y <= 10 then return (y <= 6) and "r" or "b" end
        if ((x <= 3) or (x >= 14)) and (y == 1 or y == 3 or y == 10 or y == 12) then return "k" end
        return "w"
    end,
    br = function(x, y)
        if (x - 8.5) ^ 2 + (y - 6.5) ^ 2 <= 6.2 then return "b" end
        if math.abs(x - 8.5) / 8 + math.abs(y - 6.5) / 5.5 <= 1 then return "y" end
        return "g"
    end,
    ru = function(x, y) if y < 5 then return "w" elseif y < 9 then return "b" end return "r" end,
    cn = function(x, y)
        if (x >= 3 and x <= 4 and y >= 1 and y <= 6) or (y >= 3 and y <= 4 and x >= 1 and x <= 6) then return "y" end
        if (x == 8 and (y == 1 or y == 7)) or (x == 9 and (y == 3 or y == 5)) then return "y" end
        return "r"
    end,
    tw = function(x, y)
        if x < 9 and y < 7 then
            if ((x >= 2 and x <= 5) and (y >= 2 and y <= 3)) or ((y == 1 or y == 4) and (x == 3 or x == 4)) then return "w" end
            return "b"
        end
        return "r"
    end,
}

function ns.DrawFlag(parent, code, ox, oy)
    local pix = FLAG_PIX[code]
    if not pix then return end
    for y = 0, 13 do
        local cur, start = nil, 0
        for x = 0, 18 do
            local c = (x <= 17) and pix(x, y) or nil
            if c ~= cur then
                if cur then
                    local col = FLAG_COLORS[cur]
                    local tx = parent:CreateTexture(nil, "ARTWORK")
                    tx:SetColorTexture(col[1], col[2], col[3], 1)
                    tx:SetSize(x - start, 1)
                    tx:SetPoint("TOPLEFT", parent, "TOPLEFT", ox + start, -(oy + y))
                end
                cur, start = c, x
            end
        end
    end
    local frame = parent:CreateTexture(nil, "BORDER")
    frame:SetColorTexture(0.35, 0.38, 0.45, 1)
    frame:SetSize(20, 16)
    frame:SetPoint("TOPLEFT", parent, "TOPLEFT", ox - 1, -(oy - 1))
end

---------------------------------------------------------------------------------------------------- Discord window
local discord
function ns.ShowDiscord()
    if not discord then
        local f = CreateFrame("Frame", "ForeverGMPanelDiscord", UIParent)
        f:SetSize(360, 130)
        f:SetPoint("CENTER", 0, 100)
        f:SetFrameStrata("FULLSCREEN_DIALOG")
        f:EnableMouse(true)
        ns.Box(f, C.bg)
        local top = Tex(f, "ARTWORK", C.discord)
        top:SetPoint("TOPLEFT", 1, -1)
        top:SetPoint("TOPRIGHT", -1, -1)
        top:SetHeight(2)
        local title = ns.Text(f, 14, C.discord)
        title:SetPoint("TOPLEFT", 16, -14)
        title:SetText("Discord")
        f.hint = ns.Text(f, 11, C.muted, "Press Ctrl+C to copy the link, then paste it into your browser.")
        f.hint:SetPoint("TOPLEFT", 16, -36)
        f.hint:SetWidth(328)
        local eb = ns.Input(f, 328, 26)
        eb:SetPoint("TOPLEFT", 16, -60)
        eb:SetScript("OnTextChanged", function(self)
            self.ph:Hide()
            if self:GetText() ~= ns.DISCORD_URL then self:SetText(ns.DISCORD_URL); self:HighlightText() end
        end)
        eb:SetScript("OnEditFocusGained", function(self) self:HighlightText() end)
        eb:SetScript("OnEscapePressed", function() f:Hide() end)
        eb.onEnter = function() f:Hide() end
        local close = ns.Button(f, 100, 22, "Close", "normal")
        close:SetPoint("BOTTOMRIGHT", -16, 12)
        close.onClick = function() f:Hide() end
        f:SetScript("OnShow", function() eb:SetText(ns.DISCORD_URL); eb:SetFocus(); eb:HighlightText() end)
        if UISpecialFrames then tinsert(UISpecialFrames, "ForeverGMPanelDiscord") end
        discord = f
    end
    discord:Show()
end

---------------------------------------------------------------------------------------------------- donation window (PayPal)
-- Add-ons can't open web pages, so like the Discord window it shows the link ready to copy.
local donate
function ns.ShowDonate()
    if not donate then
        local f = CreateFrame("Frame", "ForeverGMPanelDonate", UIParent)
        f:SetSize(400, 264)
        f:SetPoint("CENTER", 0, 100)
        f:SetFrameStrata("FULLSCREEN_DIALOG")
        f:EnableMouse(true)
        ns.Box(f, C.bg)
        local top = Tex(f, "ARTWORK", C.gold)
        top:SetPoint("TOPLEFT", 1, -1)
        top:SetPoint("TOPRIGHT", -1, -1)
        top:SetHeight(2)
        local iconBd = Tex(f, "ARTWORK", { 0, 0, 0 })
        iconBd:SetSize(44, 44)
        iconBd:SetPoint("TOPLEFT", 16, -16)
        local icon = f:CreateTexture(nil, "OVERLAY")
        icon:SetSize(40, 40)
        icon:SetPoint("CENTER", iconBd, "CENTER")
        ns.SetIcon(icon, "Interface\\Icons\\INV_Drink_04")
        local title = ns.Text(f, 15, C.gold, "Buy Me a Coffee")
        title:SetPoint("TOPLEFT", iconBd, "TOPRIGHT", 12, -2)
        local text = ns.Text(f, 11, C.text,
            "Built on long nights and strong coffee. If the panel saves you time, fuel my next late-night shift!")
        text:SetPoint("TOPLEFT", title, "BOTTOMLEFT", 0, -6)
        text:SetWidth(312)
        text:SetJustifyH("LEFT")
        local free = ns.Text(f, 11, C.ok, "My add-ons are free and always will be. A coffee is a thank-you, never a must.")
        free:SetPoint("TOPLEFT", 16, -110)
        free:SetWidth(368)
        free:SetJustifyH("LEFT")
        local hint = ns.Text(f, 10, C.muted, "Press Ctrl+C to copy the link, then paste it into your browser.")
        hint:SetPoint("TOPLEFT", 16, -160)
        hint:SetWidth(368)
        local eb = ns.Input(f, 368, 26)
        eb:SetPoint("TOPLEFT", 16, -180)
        eb:SetScript("OnTextChanged", function(self)
            self.ph:Hide()
            if self:GetText() ~= ns.DONATE_URL then self:SetText(ns.DONATE_URL); self:HighlightText() end
        end)
        eb:SetScript("OnEditFocusGained", function(self) self:HighlightText() end)
        eb:SetScript("OnEscapePressed", function() f:Hide() end)
        eb.onEnter = function() f:Hide() end
        local close = ns.Button(f, 100, 22, "Close", "normal")
        close:SetPoint("BOTTOMRIGHT", -16, 12)
        close.onClick = function() f:Hide() end
        f:SetScript("OnShow", function() eb:SetText(ns.DONATE_URL); eb:SetFocus(); eb:HighlightText() end)
        if UISpecialFrames then tinsert(UISpecialFrames, "ForeverGMPanelDonate") end
        donate = f
    end
    donate:SetScale(ns.DB and ns.DB.scale or 1)
    donate:Show()
end
