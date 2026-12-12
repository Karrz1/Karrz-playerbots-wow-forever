--[[
ForeverBots_Panels (1.0.0 Remastered): the two newest tabs of the window and the Discord pop-up.
  Languages: one button per language the game client supports, plus "Automatic". The choice is saved (ForeverBotsDB.lang) and
             takes effect after a reload of the interface, because every text of the add-on is read once at load.
  Style:     the window look (see ForeverBots_Theme.lua), the window size, and the Discord link.
  Discord:   a client add-on cannot open a web browser, so the link comes up in a small window with the text already selected:
             Ctrl+C copies it.
]]

local ADDON, ns = ...
local L = ns.L or setmetatable({}, { __index = function(_, k) return (k:gsub("^short:", "")) end })
local ROW_GOLD = 4   -- the add-on's "chosen button" look (see MakeSkinButton)

ns.VERSION = "1.0.1 Remastered"
ns.DISCORD_URL = "https://discord.gg/QJBM6tR3E4"

local function Print(msg) if ns.Print then ns.Print(msg) end end

-- The language lives in ForeverBotsLangDB (add-on ForeverBotsLang), the only way to read it while the files load.
function ns.GetLang()
    local v = ForeverBotsLangDB and ForeverBotsLangDB.lang
    return (v and v ~= "") and v or "auto"
end
function ns.SetLang(code)
    if not ForeverBotsLangDB then
        Print("|cffff4040The language needs the folder ForeverBotsLang next to ForeverBots in Interface\\AddOns (it is in the download).|r")
        return false
    end
    ForeverBotsLangDB.lang = code
    return true
end
local function InCombat() return InCombatLockdown and InCombatLockdown() end

------------------------------------------------------------------------------------------------------------ Discord pop-up
local D = {}
ns.Discord = D

local function BuildDiscord()
    local f = CreateFrame("Frame", "ForeverBotsDiscord", UIParent, BackdropTemplateMixin and "BackdropTemplate" or nil)
    D.frame = f
    f:SetSize(390, 150)
    f:SetPoint("CENTER", UIParent, "CENTER", 0, 80)
    f:SetFrameStrata("FULLSCREEN_DIALOG")
    f:SetClampedToScreen(true)
    f:SetMovable(true)
    f:EnableMouse(true)
    f:RegisterForDrag("LeftButton")
    f:SetScript("OnDragStart", f.StartMoving)
    f:SetScript("OnDragStop", f.StopMovingOrSizing)
    if f.SetBackdrop then
        f:SetBackdrop({ bgFile = "Interface\\DialogFrame\\UI-DialogBox-Background", edgeFile = "Interface\\DialogFrame\\UI-DialogBox-Border",
                        tile = true, tileSize = 32, edgeSize = 24, insets = { left = 6, right = 6, top = 6, bottom = 6 } })
    end

    local stripe = f:CreateTexture(nil, "ARTWORK")
    stripe:SetTexture("Interface\\Buttons\\WHITE8X8")
    stripe:SetVertexColor(0.345, 0.396, 0.949, 1)   -- Discord blurple
    stripe:SetPoint("TOPLEFT", 8, -8)
    stripe:SetPoint("TOPRIGHT", -8, -8)
    stripe:SetHeight(3)

    local title = f:CreateFontString(nil, "OVERLAY", "GameFontNormalLarge")
    title:SetPoint("TOP", 0, -20)
    title:SetText(L["Join our Discord"])

    local box = CreateFrame("EditBox", nil, f, "InputBoxTemplate")
    box:SetSize(330, 22)
    box:SetPoint("TOP", 0, -52)
    box:SetAutoFocus(false)
    box:SetFontObject("ChatFontNormal")
    box:SetScript("OnTextChanged", function(self, user)
        if user and self:GetText() ~= ns.DISCORD_URL then
            self:SetText(ns.DISCORD_URL)
            self:HighlightText()
        end
    end)
    box:SetScript("OnEditFocusGained", function(self) self:HighlightText() end)
    box:SetScript("OnEscapePressed", function() f:Hide() end)
    box:SetScript("OnEnterPressed", function() f:Hide() end)
    D.box = box

    local hint = f:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    hint:SetPoint("TOP", box, "BOTTOM", 0, -10)
    hint:SetWidth(340)
    hint:SetJustifyH("CENTER")
    hint:SetText(L["Press Ctrl+C to copy the link, then paste it into your browser."])

    local close = CreateFrame("Button", nil, f, "UIPanelButtonTemplate")
    close:SetSize(110, 22)
    close:SetPoint("BOTTOM", 0, 14)
    close:SetText(L["Close"])
    close:SetScript("OnClick", function() f:Hide() end)
    if ns.Theme then ns.Theme.Mark(close) end

    f:SetScript("OnShow", function() box:SetText(ns.DISCORD_URL); box:SetFocus(); box:HighlightText() end)
    tinsert(UISpecialFrames, "ForeverBotsDiscord")
    if ns.Theme then ns.Theme.Popup(f) end
    f:Hide()
end

function D.Show()
    if not D.frame then BuildDiscord() end
    D.frame:Show()
    D.frame:Raise()
    D.box:SetText(ns.DISCORD_URL)
    D.box:SetFocus()
    D.box:HighlightText()
end

------------------------------------------------------------------------------------------------------------ Languages tab
local function LangName(code)
    for _, lang in ipairs(ForeverBotsLanguages or {}) do
        if lang.code == code then return lang.native end
    end
    return code
end

-- h: the helpers the main file hands every tab (Btn, Section, Tip)
function ns.BuildLanguages(pane, h)
    h.Section(pane, 0, L["Language"])

    local hint = pane:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    hint:SetPoint("TOPLEFT", pane, "TOPLEFT", 2, -22)
    hint:SetWidth(234)
    hint:SetJustifyH("LEFT")
    hint:SetJustifyV("TOP")
    hint:SetHeight(34)
    hint:SetText(L["Choose the language of this add-on. Orders sent to the server always stay English."])

    local buttons = {}
    local apply

    local function Chosen() return ns.GetLang() end
    local function Refresh()
        local chosen = Chosen()
        for code, b in pairs(buttons) do b:FBSetRow(code == chosen and ROW_GOLD or 0) end
        -- the language in use now: the chosen one, or the client's own for "auto"
        local shown = (chosen == "auto") and ForeverBotsClientCode or chosen
        if shown == ForeverBotsActiveCode then
            apply:SetText(L["Active language: %s"]:format(LangName(ForeverBotsActiveCode)))
            apply:Disable()
        else
            apply:SetText(L["Apply and reload"])
            apply:Enable()
        end
        apply:FBSetRow(apply:IsEnabled() and 5 or 0)
    end

    local function Pick(code)
        if not ns.SetLang(code) then return end
        Refresh()
        local shown = (code == "auto") and ForeverBotsClientCode or code
        if shown ~= ForeverBotsActiveCode then Print(L["Selected: %s. Press Apply and reload to switch."]:format(LangName(shown))) end
    end

    local auto = h.Btn(pane, 0, 60, 238, 22, L["Automatic (client language)"])
    auto:SetScript("OnClick", function() Pick("auto") end)
    buttons.auto = auto

    local col, row = 0, 0
    for _, lang in ipairs(ForeverBotsLanguages) do
        local b = h.Btn(pane, col * 123, 86 + row * 24, 115, 22, lang.label)
        b:SetScript("OnClick", function() Pick(lang.code) end)
        b:SetScript("OnEnter", function(self)
            GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
            GameTooltip:SetText(lang.native)
            GameTooltip:AddLine(lang.code, 0.7, 0.7, 0.7)
            GameTooltip:Show()
        end)
        b:SetScript("OnLeave", function() GameTooltip:Hide() end)
        buttons[lang.code] = b
        col = col + 1
        if col == 2 then col = 0; row = row + 1 end
    end

    apply = h.Btn(pane, 0, 228, 238, 22, L["Apply and reload"])
    apply:SetScript("OnClick", function()
        if InCombat() then Print(L["this cannot be changed in combat."]); return end
        Print(L["Reloading the interface..."])
        ReloadUI()
    end)
    Refresh()
end

------------------------------------------------------------------------------------------------------------ Style tab
-- h also carries Scale (get, set) from the main file.
function ns.BuildStyle(pane, h)
    h.Section(pane, 0, L["Theme"])
    local hint = pane:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    hint:SetPoint("TOPLEFT", pane, "TOPLEFT", 2, -22)
    hint:SetWidth(234)
    hint:SetJustifyH("LEFT")
    hint:SetText(L["Choose how the window looks. Saved for all your characters."])

    local T = ns.Theme
    local themeBtns = {}
    local function Refresh()
        local cur = T and T.Get()
        for id, b in pairs(themeBtns) do b:FBSetRow(id == cur and ROW_GOLD or 0) end
    end
    if T then
        for i, id in ipairs(T.order) do
            local col, row = (i - 1) % 2, math.floor((i - 1) / 2)
            local b = h.Btn(pane, col * 123, 50 + row * 28, 115, 24, T.Name(id))
            b:SetScript("OnClick", function()
                if T.Set(id) then Print(L["Theme: %s"]:format(T.Name(id))) end
                Refresh()
            end)
            themeBtns[id] = b
        end
        T.onChange = Refresh
        Refresh()
    end

    h.Section(pane, 140, L["Window size"])
    local minus = h.Btn(pane, 0, 162, 40, 22, "-")
    local plus = h.Btn(pane, 198, 162, 40, 22, "+")
    local pct = pane:CreateFontString(nil, "OVERLAY", "GameFontHighlight")
    pct:SetPoint("TOP", pane, "TOPLEFT", 119, -167)
    local function ShowScale() pct:SetText(string.format("%d%%", math.floor(h.GetScale() * 100 + 0.5))) end
    local function Step(delta)
        h.SetScale(math.floor((h.GetScale() + delta) * 10 + 0.5) / 10)
        ShowScale()
    end
    minus:SetScript("OnClick", function() Step(-0.1) end)
    plus:SetScript("OnClick", function() Step(0.1) end)
    ShowScale()

    h.Section(pane, 190, L["Community"])
    local dc = CreateFrame("Button", nil, pane)
    dc:SetSize(238, 24)
    dc:SetPoint("TOPLEFT", pane, "TOPLEFT", 0, -210)
    dc.fbSkipWalk = true
    local bg = dc:CreateTexture(nil, "BACKGROUND")
    bg:SetAllPoints()
    bg:SetTexture("Interface\\Buttons\\WHITE8X8")
    bg:SetVertexColor(0.345, 0.396, 0.949, 1)
    local hi = dc:CreateTexture(nil, "HIGHLIGHT")
    hi:SetAllPoints()
    hi:SetTexture("Interface\\Buttons\\WHITE8X8")
    hi:SetVertexColor(1, 1, 1, 0.18)
    local fs = dc:CreateFontString(nil, "OVERLAY", "GameFontNormal")
    fs.fbSkip = true
    fs:SetPoint("CENTER")
    fs:SetTextColor(1, 1, 1)
    fs:SetText(L["Join our Discord"])
    dc:SetScript("OnClick", D.Show)
    h.Tip(dc, L["Join our Discord"], L["Help, news and bug reports. Opens a window with the link to copy."])

    -- version line, with the credits as its tooltip
    local ver = CreateFrame("Button", nil, pane)
    ver:SetSize(238, 14)
    ver:SetPoint("TOPLEFT", pane, "TOPLEFT", 0, -238)
    local vfs = ver:CreateFontString(nil, "OVERLAY", "GameFontDisableSmall")
    vfs:SetAllPoints()
    vfs:SetJustifyH("CENTER")
    vfs:SetText("WoW Forever Bots " .. ns.VERSION)
    h.Tip(ver, "WoW Forever Bots", L["Version %s"]:format(ns.VERSION) .. "\n" ..
        L["Original add-on by Karrz. Remastered interface, themes and languages."])
end
