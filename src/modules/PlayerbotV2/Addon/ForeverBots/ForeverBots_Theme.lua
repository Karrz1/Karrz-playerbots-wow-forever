--[[
ForeverBots_Theme (1.0.0 Remastered): the look of every window of the add-on.

Six looks: Warcraft (gold dialog border, the game's red buttons), Dark, Light, Horde, Alliance and "Game default" (the client's own
portrait window, exactly as before 1.0.0). The choice is saved in ForeverBotsDB.theme for all characters.

How it works, so it stays safe in a client that cannot be tested here:
  * Nothing of the add-on's logic is touched. A window keeps its secure buttons and tabs; the theme only draws a skin frame
    underneath (backdrop, header, title) and sets the client's own window art to alpha 0 (alpha, never Hide: a protected frame
    cannot be hidden in a fight).
  * Buttons keep their client template. The skin is a plain backdrop frame behind the button; the template's textures go to alpha 0.
  * Every call goes through pcall: if the client refuses one, that piece keeps the game's look instead of raising an error.
  * "Game default" puts every alpha back and hides every skin.
Changing the theme is refused in combat (the windows hold secure buttons).
]]

local ADDON, ns = ...
local L = ns.L or setmetatable({}, { __index = function(_, k) return (k:gsub("^short:", "")) end })
local T = {}
ns.Theme = T

local WHITE = "Interface\\Buttons\\WHITE8X8"
local TEXDIR = "Interface\\AddOns\\" .. tostring(ADDON) .. "\\Textures\\"

local function rgb(r, g, b, a) return { r, g, b, a or 1 } end

-- Colours of each look. bg/border: window; header/headerLine: the title band; title/sect/body: text; btn*: buttons; sel*: a lit
-- (chosen) button; line: the thin rules under the section headings. "flat" looks draw their own box; "nativeButtons" keep the
-- client's red buttons.
local THEMES = {
    warcraft = {
        name = "Warcraft", nativeButtons = true,
        bg = rgb(1, 1, 1, 1), border = rgb(1, 1, 1, 1), header = rgb(0, 0, 0, 0.35), headerLine = rgb(0.75, 0.6, 0.2, 0.9),
        title = rgb(1, 0.82, 0), sect = rgb(1, 0.82, 0), body = rgb(1, 1, 1), line = rgb(0.55, 0.47, 0.25, 0.7),
    },
    dark = {
        name = "Dark", flat = true,
        bg = rgb(0.075, 0.082, 0.098, 0.97), border = rgb(0.22, 0.25, 0.30), header = rgb(0.105, 0.115, 0.145), headerLine = rgb(0.30, 0.62, 1.0),
        title = rgb(0.95, 0.96, 0.98), sect = rgb(0.45, 0.72, 1.0), body = rgb(0.84, 0.86, 0.90), line = rgb(0.26, 0.30, 0.37, 0.9),
        btn = rgb(0.14, 0.155, 0.19), btnHover = rgb(0.20, 0.23, 0.29), btnDown = rgb(0.10, 0.11, 0.14), btnEdge = rgb(0.26, 0.30, 0.37),
        btnText = rgb(0.92, 0.94, 0.97), btnDis = rgb(0.45, 0.47, 0.52), sel = rgb(0.17, 0.36, 0.62), selEdge = rgb(0.30, 0.62, 1.0),
    },
    light = {
        name = "Light", flat = true,
        bg = rgb(0.945, 0.95, 0.96, 0.98), border = rgb(0.62, 0.65, 0.70), header = rgb(0.88, 0.90, 0.93), headerLine = rgb(0.15, 0.42, 0.85),
        title = rgb(0.10, 0.12, 0.16), sect = rgb(0.10, 0.35, 0.75), body = rgb(0.15, 0.17, 0.21), line = rgb(0.72, 0.75, 0.80, 0.9),
        btn = rgb(0.99, 0.99, 1.0), btnHover = rgb(0.90, 0.94, 1.0), btnDown = rgb(0.80, 0.86, 0.95), btnEdge = rgb(0.70, 0.73, 0.78),
        btnText = rgb(0.12, 0.14, 0.18), btnDis = rgb(0.58, 0.60, 0.65), sel = rgb(0.72, 0.83, 0.98), selEdge = rgb(0.15, 0.42, 0.85),
    },
    horde = {
        name = "Horde", flat = true,
        bg = rgb(0.095, 0.045, 0.04, 0.97), border = rgb(0.62, 0.14, 0.10), header = rgb(0.30, 0.06, 0.05), headerLine = rgb(0.95, 0.70, 0.20),
        title = rgb(1, 0.85, 0.45), sect = rgb(1, 0.78, 0.30), body = rgb(0.93, 0.86, 0.80), line = rgb(0.50, 0.16, 0.12, 0.9),
        btn = rgb(0.20, 0.08, 0.07), btnHover = rgb(0.34, 0.11, 0.09), btnDown = rgb(0.12, 0.05, 0.04), btnEdge = rgb(0.50, 0.16, 0.12),
        btnText = rgb(1, 0.88, 0.60), btnDis = rgb(0.50, 0.40, 0.36), sel = rgb(0.55, 0.13, 0.09), selEdge = rgb(1, 0.75, 0.30),
    },
    alliance = {
        name = "Alliance", flat = true,
        bg = rgb(0.04, 0.07, 0.13, 0.97), border = rgb(0.22, 0.45, 0.85), header = rgb(0.07, 0.17, 0.38), headerLine = rgb(0.95, 0.78, 0.25),
        title = rgb(1, 0.90, 0.55), sect = rgb(0.95, 0.80, 0.35), body = rgb(0.85, 0.90, 0.97), line = rgb(0.20, 0.38, 0.70, 0.9),
        btn = rgb(0.07, 0.12, 0.24), btnHover = rgb(0.11, 0.20, 0.40), btnDown = rgb(0.05, 0.08, 0.17), btnEdge = rgb(0.20, 0.38, 0.70),
        btnText = rgb(0.95, 0.92, 0.78), btnDis = rgb(0.40, 0.45, 0.55), sel = rgb(0.14, 0.32, 0.65), selEdge = rgb(0.95, 0.78, 0.25),
    },
    client = {
        name = "Game default", nativeButtons = true, native = true,
        bg = rgb(1, 1, 1, 1), border = rgb(1, 1, 1, 1), header = rgb(0, 0, 0, 0), headerLine = rgb(0, 0, 0, 0),
        title = rgb(1, 0.82, 0), sect = rgb(1, 0.82, 0), body = rgb(1, 1, 1), line = rgb(0.55, 0.47, 0.25, 0.7),
    },
}
T.order = { "warcraft", "dark", "light", "horde", "alliance", "client" }
for id, t in pairs(THEMES) do t.id = id end

local DEFAULT = "dark"
local function Cur()
    local id = ForeverBotsDB and ForeverBotsDB.theme
    return THEMES[id] or THEMES[DEFAULT]
end
function T.Get() return Cur().id end
function T.Name(id) local t = THEMES[id]; return t and L[t.name] or tostring(id) end
function T.Exists(id) return THEMES[id] ~= nil end

local function InCombat() return InCombatLockdown and InCombatLockdown() end

------------------------------------------------------------------------------------------------------------------ buttons
local buttons = setmetatable({}, { __mode = "k" })   -- buttons made by the add-on (UIPanelButtonTemplate)
local ART_KEYS = { "Left", "Middle", "Right", "Center", "TopLeft", "TopRight", "BottomLeft", "BottomRight", "Top", "Bottom",
                   "LeftSeparator", "RightSeparator", "Background" }
local ART_GETTERS = { "GetNormalTexture", "GetPushedTexture", "GetDisabledTexture", "GetHighlightTexture" }

local function SetArtAlpha(b, a)
    for _, k in ipairs(ART_KEYS) do
        local r = rawget(b, k)
        if type(r) == "table" and r.SetAlpha and r.GetObjectType and r:GetObjectType() == "Texture" then pcall(r.SetAlpha, r, a) end
    end
    for _, g in ipairs(ART_GETTERS) do
        local fn = b[g]
        if fn then
            local ok, tex = pcall(fn, b)
            if ok and tex and tex.SetAlpha then pcall(tex.SetAlpha, tex, a) end
        end
    end
end

local function Paint(b)
    local t = Cur()
    local fb = b.fbSkin
    if t.nativeButtons or not fb then return end
    local bg, edge = t.btn, t.btnEdge
    local enabled = true
    if b.IsEnabled then enabled = b:IsEnabled() and true or false end
    if not enabled then
        bg = t.btn
    elseif b.fbLocked then
        bg, edge = t.sel, t.selEdge
    elseif b.fbDown then
        bg = t.btnDown
    elseif b.fbOver then
        bg = t.btnHover
    end
    if fb.SetBackdropColor then
        pcall(fb.SetBackdropColor, fb, bg[1], bg[2], bg[3], 1)
        pcall(fb.SetBackdropBorderColor, fb, edge[1], edge[2], edge[3], 1)
    end
    local fs = b.GetFontString and b:GetFontString()
    if fs then
        local c = (not enabled and t.btnDis) or b.fbTint or t.btnText
        pcall(fs.SetTextColor, fs, c[1], c[2], c[3])
    end
end
T.Paint = Paint

local function Skin(b)
    local t = Cur()
    local fb = b.fbSkin
    if t.nativeButtons then
        if fb then fb:Hide() end
        SetArtAlpha(b, 1)
        -- the add-on's own default text colour (gold, or its blue / red / green rows)
        local fs = b.GetFontString and b:GetFontString()
        if fs then
            local c = b.fbTint or { 1, 0.82, 0 }
            if b.IsEnabled and not b:IsEnabled() then c = { 0.5, 0.5, 0.5 } end
            pcall(fs.SetTextColor, fs, c[1], c[2], c[3])
        end
        return
    end
    if not fb then
        local ok, f = pcall(CreateFrame, "Frame", nil, b, "BackdropTemplate")
        if not (ok and f) then return end
        fb = f
        b.fbSkin = fb
        fb:SetAllPoints(b)
        fb:SetFrameLevel(math.max(0, b:GetFrameLevel() - 1))
        fb:EnableMouse(false)
        pcall(fb.SetBackdrop, fb, { bgFile = WHITE, edgeFile = WHITE, edgeSize = 1, insets = { left = 1, right = 1, top = 1, bottom = 1 } })
        b:HookScript("OnEnter", function(self) self.fbOver = true; Paint(self) end)
        b:HookScript("OnLeave", function(self) self.fbOver = false; self.fbDown = false; Paint(self) end)
        b:HookScript("OnMouseDown", function(self) self.fbDown = true; Paint(self) end)
        b:HookScript("OnMouseUp", function(self) self.fbDown = false; Paint(self) end)
        for _, name in ipairs({ "LockHighlight", "UnlockHighlight", "Enable", "Disable", "SetEnabled" }) do
            if b[name] then
                pcall(hooksecurefunc, b, name, function(self)
                    if name == "LockHighlight" then self.fbLocked = true elseif name == "UnlockHighlight" then self.fbLocked = false end
                    Paint(self)
                end)
            end
        end
    end
    SetArtAlpha(b, 0)
    fb:Show()
    Paint(b)
end

-- Called by the add-on for every button it makes from the client's button template.
function T.Mark(b)
    if not b or buttons[b] then return b end
    buttons[b] = true
    b.fbPanel = true
    pcall(Skin, b)
    return b
end

------------------------------------------------------------------------------------------------------------------ text
local function Near(a, b) return math.abs(a - b) < 0.03 end
local function ClassOf(r, g, b)
    if r > 0.8 and g > 0.62 and g < 0.95 and b < 0.35 then return "gold" end
    if r > 0.8 and g > 0.8 and b > 0.8 then return "white" end
    return nil
end

local langFont   -- font file of the chosen language when the client's own font would draw boxes
do
    local active, client = ForeverBotsActiveCode, ForeverBotsClientCode
    if active and client and active ~= client and ForeverBotsLanguages then
        for _, lang in ipairs(ForeverBotsLanguages) do
            if lang.code == active then langFont = lang.font end
        end
    end
end

local function DoText(fs, t)
    if fs.fbSkip then return end
    if fs.fbLine then
        pcall(fs.SetVertexColor, fs, t.line[1], t.line[2], t.line[3], t.line[4])
        return
    end
    local parent = fs.GetParent and fs:GetParent()
    if parent and parent.fbPanel and parent.GetFontString and parent:GetFontString() == fs then
        if langFont and fs.fbFont ~= langFont then
            local f, s, fl = fs:GetFont()
            if s and pcall(fs.SetFont, fs, langFont, s, fl) then fs.fbFont = langFont end
        end
        return
    end
    if langFont and fs.fbFont ~= langFont then
        local f, s, fl = fs:GetFont()
        if s and pcall(fs.SetFont, fs, langFont, s, fl) then fs.fbFont = langFont end
    end
    local r, g, b = fs:GetTextColor()
    if not r then return end
    local cls
    local ap = fs.fbApplied
    if ap and Near(r, ap[1]) and Near(g, ap[2]) and Near(b, ap[3]) then cls = fs.fbClass else cls = ClassOf(r, g, b) end
    if not cls then fs.fbClass = nil; fs.fbApplied = nil; return end
    local c = (cls == "gold") and t.sect or t.body
    fs.fbClass, fs.fbApplied = cls, { c[1], c[2], c[3] }
    pcall(fs.SetTextColor, fs, c[1], c[2], c[3])
end

local function Walk(f, t, depth)
    if depth > 8 or f.fbSkipWalk then return end
    local regions = { f:GetRegions() }
    for i = 1, #regions do
        local r = regions[i]
        local ot = r.GetObjectType and r:GetObjectType()
        if ot == "FontString" then DoText(r, t)
        elseif ot == "Texture" and r.fbLine then DoText(r, t) end
    end
    local kids = { f:GetChildren() }
    for i = 1, #kids do Walk(kids[i], t, depth + 1) end
end

------------------------------------------------------------------------------------------------------------------ windows
local windows, popups = {}, {}
local NATIVE_CHILD = { "NineSlice", "Inset", "fbInset", "PortraitContainer", "TitleContainer", "Bg", "TitleBg", "TopTileStreaks",
                       "portrait", "Portrait", "TitleText", "Border", "Shadow" }

local function SetNativeAlpha(f, a)
    for _, k in ipairs(NATIVE_CHILD) do
        local o = rawget(f, k)
        if type(o) == "table" and o.SetAlpha and o ~= f.CloseButton then pcall(o.SetAlpha, o, a) end
    end
    local regions = { f:GetRegions() }
    for i = 1, #regions do
        local r = regions[i]
        if r.GetObjectType and r:GetObjectType() == "Texture" and not r.fbKeep then pcall(r.SetAlpha, r, a) end
    end
end

local function NewFS(parent, layer, template)
    local fs = parent:CreateFontString(nil, layer or "OVERLAY", template or "GameFontNormal")
    fs.fbSkip = true
    return fs
end

local function BuildSkin(w)
    local f = w.frame
    local ok, sk = pcall(CreateFrame, "Frame", nil, f, "BackdropTemplate")
    if not (ok and sk) then return end
    w.skin = sk
    sk:SetAllPoints(f)
    sk:SetFrameLevel(f:GetFrameLevel())
    sk:EnableMouse(false)

    sk.band = sk:CreateTexture(nil, "BACKGROUND")
    sk.band:SetTexture(WHITE)
    sk.band:SetPoint("TOPLEFT", sk, "TOPLEFT", 2, -2)
    sk.band:SetPoint("TOPRIGHT", sk, "TOPRIGHT", -2, -2)
    sk.band:SetHeight(26)
    sk.line = sk:CreateTexture(nil, "BORDER")
    sk.line:SetTexture(WHITE)
    sk.line:SetPoint("TOPLEFT", sk.band, "BOTTOMLEFT", 0, 0)
    sk.line:SetPoint("TOPRIGHT", sk.band, "BOTTOMRIGHT", 0, 0)
    sk.line:SetHeight(2)

    sk.logo = sk:CreateTexture(nil, "ARTWORK")
    sk.logo:SetTexture(TEXDIR .. "mono_fb64")
    sk.logo:SetSize(18, 18)
    sk.logo:SetPoint("TOPLEFT", sk, "TOPLEFT", 9, -6)
    sk.title = NewFS(sk, "OVERLAY", "GameFontNormal")
    sk.title:SetPoint("LEFT", sk.logo, "RIGHT", 5, 0)
    sk.title:SetText(w.opts.title or "WoW Forever Bots")
    if w.opts.main then
        sk.ver = NewFS(sk, "OVERLAY", "GameFontNormalSmall")
        sk.ver:SetPoint("LEFT", sk.title, "RIGHT", 5, -1)
        sk.ver:SetText("1.0.0")
    end
end

local function BuildDiscordButton(w)
    local f = w.frame
    local b = CreateFrame("Button", nil, f)
    b:SetSize(58, 18)
    b:SetPoint("TOPRIGHT", f, "TOPRIGHT", -32, -6)
    b.fbSkipWalk = true
    local bg = b:CreateTexture(nil, "BACKGROUND")
    bg:SetAllPoints()
    bg:SetTexture(WHITE)
    bg:SetVertexColor(0.345, 0.396, 0.949, 1)   -- the Discord blurple
    local hi = b:CreateTexture(nil, "HIGHLIGHT")
    hi:SetAllPoints()
    hi:SetTexture(WHITE)
    hi:SetVertexColor(1, 1, 1, 0.18)
    local fs = b:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
    fs.fbSkip = true
    fs:SetPoint("CENTER", 0, 0)
    fs:SetText("Discord")
    fs:SetTextColor(1, 1, 1)
    b:SetScript("OnClick", function() if ns.Discord then ns.Discord.Show() end end)
    b:SetScript("OnEnter", function(self)
        GameTooltip:SetOwner(self, "ANCHOR_BOTTOM")
        GameTooltip:SetText(L["Join our Discord"])
        GameTooltip:AddLine(L["Help, news and bug reports. Opens a window with the link to copy."], 1, 1, 1, true)
        GameTooltip:Show()
    end)
    b:SetScript("OnLeave", function() GameTooltip:Hide() end)
    w.discord = b
end

local function ApplyWindow(w)
    local t = Cur()
    local f, sk = w.frame, w.skin
    if not sk then return end
    if t.native then
        SetNativeAlpha(f, 1)
        sk:Hide()
        return
    end
    SetNativeAlpha(f, 0)
    sk:Show()
    if t.flat then
        pcall(sk.SetBackdrop, sk, { bgFile = WHITE, edgeFile = WHITE, edgeSize = 1, insets = { left = 1, right = 1, top = 1, bottom = 1 } })
        sk.band:SetVertexColor(t.header[1], t.header[2], t.header[3], 1)
        sk.line:SetVertexColor(t.headerLine[1], t.headerLine[2], t.headerLine[3], 1)
        sk.line:SetHeight(2)
    else   -- Warcraft: the game's gold dialog border on dark parchment
        pcall(sk.SetBackdrop, sk, { bgFile = "Interface\\DialogFrame\\UI-DialogBox-Background",
            edgeFile = "Interface\\DialogFrame\\UI-DialogBox-Gold-Border", tile = true, tileSize = 32, edgeSize = 20,
            insets = { left = 5, right = 5, top = 5, bottom = 5 } })
        sk.band:SetVertexColor(t.header[1], t.header[2], t.header[3], t.header[4])
        sk.line:SetVertexColor(t.headerLine[1], t.headerLine[2], t.headerLine[3], t.headerLine[4])
        sk.line:SetHeight(1)
    end
    pcall(sk.SetBackdropColor, sk, t.bg[1], t.bg[2], t.bg[3], t.bg[4])
    pcall(sk.SetBackdropBorderColor, sk, t.border[1], t.border[2], t.border[3], t.border[4])
    sk.title:SetTextColor(t.title[1], t.title[2], t.title[3])
    if sk.ver then sk.ver:SetTextColor(t.sect[1], t.sect[2], t.sect[3], 0.8) end
end

-- Registers a window (a frame built from the client's portrait template): main = the bot window, with the version and the
-- Discord button in its title bar.
function T.Register(frame, opts)
    if not frame then return end
    for _, w in ipairs(windows) do if w.frame == frame then return end end
    local w = { frame = frame, opts = opts or {} }
    windows[#windows + 1] = w
    local ok = pcall(BuildSkin, w)
    if ok and w.opts.main then pcall(BuildDiscordButton, w) end
    pcall(ApplyWindow, w)
    pcall(Walk, frame, Cur(), 0)
    -- text made later (other tabs, lists) is picked up when the window opens
    frame:HookScript("OnShow", function() pcall(Walk, frame, Cur(), 0) end)
end

-- Registers a small plain-backdrop frame (menu, bot panel, pop-up): flat looks give it a flat box, the others keep its own art.
local function ApplyPopup(f)
    local t = Cur()
    if not f.SetBackdrop then return end
    if t.flat then
        pcall(f.SetBackdrop, f, { bgFile = WHITE, edgeFile = WHITE, edgeSize = 1, insets = { left = 1, right = 1, top = 1, bottom = 1 } })
        pcall(f.SetBackdropColor, f, t.bg[1], t.bg[2], t.bg[3], 1)
        pcall(f.SetBackdropBorderColor, f, t.border[1], t.border[2], t.border[3], 1)
    else
        if f.fbOrigBackdrop then pcall(f.SetBackdrop, f, f.fbOrigBackdrop) end
        pcall(f.SetBackdropColor, f, 1, 1, 1, 1)
        pcall(f.SetBackdropBorderColor, f, 1, 1, 1, 1)
    end
end
function T.Popup(f)
    if not f or popups[f] then return end
    popups[f] = true
    if f.GetBackdrop then
        local ok, bd = pcall(f.GetBackdrop, f)
        if ok and type(bd) == "table" then f.fbOrigBackdrop = bd end
    end
    pcall(ApplyPopup, f)
    f:HookScript("OnShow", function(self) pcall(Walk, self, Cur(), 0) end)
end

------------------------------------------------------------------------------------------------------------------ apply
function T.Apply()
    local t = Cur()
    for _, w in ipairs(windows) do
        pcall(ApplyWindow, w)
        pcall(Walk, w.frame, t, 0)
    end
    for f in pairs(popups) do pcall(ApplyPopup, f); pcall(Walk, f, t, 0) end
    for b in pairs(buttons) do pcall(Skin, b) end
    if T.onChange then pcall(T.onChange) end
end

function T.Set(id)
    if not THEMES[id] then return false end
    if InCombat() then
        if ns.Print then ns.Print(L["this cannot be changed in combat."]) end
        return false
    end
    ForeverBotsDB.theme = id
    T.Apply()
    return true
end

-- Text that appears after the first pass (status lines, lists) is recoloured every few seconds while a window is open.
local driver = CreateFrame("Frame")
driver.acc = 0
driver:SetScript("OnUpdate", function(self, elapsed)
    self.acc = self.acc + elapsed
    if self.acc < 2.5 then return end
    self.acc = 0
    local t = Cur()
    for _, w in ipairs(windows) do
        if w.frame:IsVisible() then pcall(Walk, w.frame, t, 0) end
    end
    for f in pairs(popups) do
        if f:IsVisible() then pcall(Walk, f, t, 0) end
    end
end)

-- Tooltips on a client that does not carry the glyphs of the chosen language: the language's own client font on their lines.
if langFont and GameTooltip and GameTooltip.HookScript then
    GameTooltip:HookScript("OnShow", function(tip)
        local name = tip:GetName()
        if not name then return end
        for i = 1, tip:NumLines() do
            local fs = _G[name .. "TextLeft" .. i]
            if fs then
                local _, s, fl = fs:GetFont()
                if s then pcall(fs.SetFont, fs, langFont, s, fl) end
            end
        end
    end)
end
