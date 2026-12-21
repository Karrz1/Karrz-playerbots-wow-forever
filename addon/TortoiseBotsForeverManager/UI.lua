-- TortoiseBotsManager/UI.lua
--
-- Two independent surfaces:
--   Actions — compact gameplay intents.  Every click sends exactly one
--             `.bot action ...` command and never inspects roster selection.
--   Roster  — server snapshot rows with checkbox multi-select and a contextual
--             lifecycle/group bar.  Selection is used only by that bar.
--
-- The panel uses only Vanilla 1.12 widgets and keeps command construction in
-- Comms.lua for callers that still use the legacy raw command API.

local TB = TortoiseBots
local C  = TB.C or {}
local W, H = C.PANEL_W or 700, C.PANEL_H or 520
local NAV_W = C.NAV_W or 112
local NAV_COLLAPSED_W = C.NAV_COLLAPSED_W or 40
local NAV_ROW_H = C.NAV_ROW_H or 22
local PAD = C.PAD or 12
local CONTENT_W = W - PAD * 3 - NAV_W
local CONTENT_H = H - 58 - 28
local ROW_H, ROW_N = C.ROW_H or 28, C.ROW_N or 9
local GUILD_ROW_H, GUILD_ROW_N = 44, 6
local COL = C.COLOR or {}

-- Card controls sit inside an 8 px inset on each side. Widths derive from
-- CONTENT_W so every grid ends flush with the card's right edge.
local CARD_INSET = 8
local function gridWidth(count, gap)
    return math.floor((CONTENT_W - CARD_INSET * 2 - gap * (count - 1)) / count)
end
local function gridX(index, count, gap)
    return CARD_INSET + (index - 1) * (gridWidth(count, gap) + gap)
end

local CreateHeader, CreateFilterRow, CreateScroll, CreateRow
local CreateRosterBar, CreateActions, CreateStatusBar
local RefreshCounts, RefreshRows, RefreshRosterSelection

local function color(name, fallback)
    return COL[name] or fallback or { 1, 1, 1 }
end

local function hasCurrentTarget()
    if UnitExists and not UnitExists("target") then return false end
    if UnitIsDead and UnitIsDead("target") then return false end
    return true
end
local function targetIsPlayer()
    return not UnitIsPlayer or UnitIsPlayer("target")
end

local function targetName()
    if UnitExists and not UnitExists("target") then return nil end
    if not UnitName then return nil end
    local name = UnitName("target")
    return name and TB.NormalizeName(name) or nil
end

local function hasValidEnemyTarget()
    if not hasCurrentTarget() then return false end
    if UnitIsFriend and UnitExists and UnitExists("target") and UnitIsFriend("player", "target") then
        return false
    end
    if not targetIsPlayer() then return true end
    local name = targetName()
    if name and TB.GetRosterEntry then
        local entry = TB.GetRosterEntry(name)
        if entry and entry.source == "snapshot" and entry.serverState ~= "offline" then
            return false
        end
    end
    -- Hired companions are not roster rows, but the server reports them.
    if name and TB.GetBotState and TB.GetBotState(name) then return false end
    return true
end

local function targetScope()
    local name = targetName()
    if targetIsPlayer() and name and TB.GetRosterEntry then
        local entry = TB.GetRosterEntry(name)
        local serverState = entry and (entry.serverState or (entry.st and entry.st.serverState))
        if entry and serverState == "online" then
            return "bot:" .. (entry.name or name), entry.name or name
        end
        if TB.GetBotState and TB.GetBotState(name) then
            return "bot:" .. name, name
        end
    end
    return "party", nil
end

function TB.HasEnemyTarget()
    return hasValidEnemyTarget()
end

function TB.GetActionScope()
    local scope = targetScope()
    return scope
end

-- Expose both pieces for small UI controls that need to explain where an
-- action will land. Gameplay still resolves the authoritative scope server-side.
function TB.GetTargetScope()
    return targetScope()
end

local function scopeHasBots()
    if (TB.PartyCount and TB.PartyCount() > 0) or (TB.RaidCount and TB.RaidCount() > 0) then
        return true
    end
    local states = TB.GetBotStates and TB.GetBotStates() or nil
    if states then
        for _ in pairs(states) do return true end
    end
    local rows = TB.GetDisplayRows and TB.GetDisplayRows("") or {}
    for _, row in ipairs(rows) do
        local st = row.st or row.state
        if (row.serverState or (st and st.serverState)) == "online" then return true end
    end
    return false
end

function TB.GetActionScopeHint()
    local scope, name = targetScope()
    if scope ~= "party" then return "This bot" end
    if scopeHasBots() then return "Whole party" end
    return "No bots in scope"
end

-- Newer server features are advertised in the roster's TBM:CAPS trailer.
local function serverHasCap(name)
    return TB.HasServerCapability and TB.HasServerCapability(name) or false
end

local function serverSupports(command)
    if not TB.ServerCapabilitiesKnown or not TB.ServerCapabilitiesKnown() then return true end
    return TB.HasServerCommand and TB.HasServerCommand(command) or false
end

local ACTION_TOOLTIPS = {
    attack   = "Bots attack your target. Healers keep healing. Needs an enemy target.",
    stop     = "Bots stop fighting and drop their target (heals still run).",
    pull     = "The tank pulls your target and fights it where it stands. The others wait for the timer below, then join.",
    follow   = "Bots follow you in the chosen formation.",
    stay     = "Bots hold their current position.",
    come     = "Bots run to where you stand and stay there (good for corner pulls).",
    hold     = "Bots run to where you stand and stay there (good for corner pulls).",
    guard    = "Bots plant themselves where they stand and fight anything close.",
    free     = "Bots leave their guard posts and move freely again.",
    ["stance near"]     = "Default scrum: melee crowds close around the target.",
    ["stance tank"]     = "Tank goes toe-to-toe, turning the target away from the party.",
    ["stance turnback"] = "Melee holds the far side of the target, away from your casters.",
    ["stance behind"]   = "Melee works the target's rear, clear of frontal cleaves.",
    ["focus skull"] = "Marks your target with Skull (or uses the existing Skull) and every DPS bot focuses it.",
    ["cc moon"]     = "Opens the Marks panel: give each raid icon to one bot, which keeps that mob crowd-controlled.",
    aoe      = "Area-of-effect spells for DPS bots.",
    ready    = "Ready check: bots report health, mana and drinks.",
    interrupt = "The best bot with a ready interrupt stops your target's cast.",
    flee     = "Get out: bots stop fighting and run after you without attacking. Attack, Pull, Follow or Stay brings them back.",
    ["strategy ~kite"]     = "Bots keep their distance from enemies while fighting.",
    ["strategy ~mark rti"] = "Bots mark the next target with Skull on their own when the fight starts.",
    ["strategy ~focus"]    = "Every DPS bot burns down one target instead of spreading damage.",
    ["strategy ~aoe fear"] = "Bots may use fear effects against groups. Held back inside instances.",
    sell     = "Bots sell their grey junk to a vendor near you.",
    learn    = "Target a class trainer first: bots of that class learn every spell they can pay for (with their own gold).",
    release  = "Dead bots release their spirit; once they are ghosts this button turns into Corpse run.",
    rebuff   = "Bots re-cast missing group buffs.",
    ["totem party drop"] = "Shaman bots drop totems.",
    downtime = "Send this alt to its class trainer, vendor and repair, then back to you.",
    ["strategy +grind"] = "Bots grind on their own.",
    ["strategy reset"] = "Strategy changes back to defaults.",
    ["raid ready"]     = "Invite online owned bots, convert party to raid, summon far bots, apply formation/layout, and run a ready check.",
}

function TB.ActionTooltip(intent)
    return ACTION_TOOLTIPS[intent]
end

-- Title line (the button label) plus a wrapped description.
local function setButtonTooltip(button, text, title)
    button._tbTipText = text
    button._tbTipTitle = title
    button:SetScript("OnEnter", function(self, motion)
        GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
        local reason = TB.DisabledReason and TB.DisabledReason(self) or nil
        if reason then
            GameTooltip:SetText(reason, 1, 0.82, 0)
            if text and text ~= "" then GameTooltip:AddLine(text, 0.65, 0.65, 0.65, true) end
            if self.tooltipExtra then
                local extra = self.tooltipExtra(self)
                if extra then GameTooltip:AddLine(extra, COL.muted[1], COL.muted[2], COL.muted[3], 1) end
            end
            GameTooltip:Show()
            return
        end
        local binding = self.bindingIntent and TB.BindingText and TB.BindingText(self.bindingIntent) or nil
        if title then
            GameTooltip:SetText(binding and (title .. " (" .. binding .. ")") or title)
            GameTooltip:AddLine(text, 0.9, 0.9, 0.9, 1)
        else
            local shown = binding and (text .. " (" .. binding .. ")") or text
            GameTooltip:SetText(shown)
        end
        if self.tooltipExtra then
            local extra = self.tooltipExtra(self)
            if extra then GameTooltip:AddLine(extra, COL.muted[1], COL.muted[2], COL.muted[3], 1) end
        end
        GameTooltip:Show()
    end)
    button:SetScript("OnLeave", function(self) GameTooltip:Hide() end)
end

-- Row right-click menus: rare and destructive actions live here; the row
-- keeps only the everyday buttons. Builders stay testable without the
-- DropDownList frames; the openers need the 1.12 dropdown API. Picking
-- keeps the confirmations the buttons use today (Cancel, Move, Release)
-- and sends the same wires.
local function openRowMenu(menuName, build)
    if not UIDropDownMenu_Initialize or not ToggleDropDownMenu then return false end
    if not TB[menuName] then
        TB[menuName] = CreateFrame("Frame", "TortoiseBotsManager" .. menuName, UIParent, "UIDropDownMenuTemplate")
    end
    local menu = TB[menuName]
    UIDropDownMenu_Initialize(menu, function()
        build(UIDropDownMenu_AddButton)
    end, "MENU")
    ToggleDropDownMenu(1, nil, menu, "cursor")
    if not TB._menuCatcher then
        -- The 1.12 menu only closes on its own timer; this invisible layer
        -- under the menu takes the next click anywhere else and closes it.
        local catcher = CreateFrame("Frame", nil, UIParent, BackdropTemplateMixin and "BackdropTemplate" or nil)
        catcher:SetAllPoints(UIParent)
        catcher:SetFrameStrata("FULLSCREEN")
        catcher:EnableMouse(true)
        catcher:Hide()
        catcher:SetScript("OnMouseDown", function(self, button)
            CloseDropDownMenus()
            self:Hide()
        end)
        catcher:SetScript("OnUpdate", function(self, elapsed)
            if not (DropDownList1 and DropDownList1.IsVisible and DropDownList1:IsVisible()) then self:Hide() end
        end)
        TB._menuCatcher = catcher
    end
    TB._menuCatcher:Show()
    return true
end

function TB.BuildGuildRowMenu(name, addButton)
    name = TB.NormalizeName and TB.NormalizeName(name) or name
    if not name or name == "" then return 0 end
    local count = 0
    local F = TB.Forever
    local orderCap = TB.HasOrderCapability and TB.HasOrderCapability() or false
    local order = orderCap and TB.GetBotOrder and TB.GetBotOrder(name) or nil
    local orderAvailable, orderReason = true, nil
    if F then
        orderAvailable = F.Available("order " .. name .. " cancel") and true or false
        if not orderAvailable then orderReason = F.UnavailableReason() end
    end
    local mayOrder = orderCap and orderAvailable and TB.CanGiveOrders and TB.CanGiveOrders() or false
    if order and TB.ConfirmOrderCancel then
        addButton({ text = "Cancel order", notCheckable = 1, disabled = not mayOrder,
            tooltipTitle = (not orderAvailable) and orderReason or nil,
            tooltipText = (not orderAvailable) and orderReason or nil,
            func = function() TB.ConfirmOrderCancel(name) end })
        count = count + 1
    end
    if order and order.parent and TB.OpenOrderReassignMenu then
        addButton({ text = "Move sub-order", notCheckable = 1, disabled = not mayOrder,
            tooltipTitle = (not orderAvailable) and orderReason or nil,
            tooltipText = (not orderAvailable) and orderReason or nil,
            func = function() TB.OpenOrderReassignMenu(name, nil) end })
        count = count + 1
    end
    local claimed = TB.GetClaimedEntry and TB.GetClaimedEntry(name)
    if TB.ConfirmReleaseClaimedBot and not (claimed and claimed.alt) then
        addButton({ text = "Release", notCheckable = 1,
            func = function() TB.ConfirmReleaseClaimedBot(name) end })
        count = count + 1
    end
    return count
end

function TB.OpenGuildRowMenu(name)
    name = TB.NormalizeName and TB.NormalizeName(name) or name
    if not name or name == "" then return false end
    if TB.BuildGuildRowMenu(name, function() end) == 0 then return false end
    local bot = name
    return openRowMenu("_guildRowMenu", function(addButton)
        TB.BuildGuildRowMenu(bot, addButton)
    end)
end

function TB.BuildRosterRowMenu(name, addButton)
    name = TB.NormalizeName and TB.NormalizeName(name) or name
    if not name or name == "" then return 0 end
    local count = 0
    local pairs = {
        { action = "login", label = "Login", verb = "add" },
        { action = "logout", label = "Logout", verb = "logout" },
        { action = "invite", label = "Invite to group", verb = "invite" },
        { action = "kick", label = "Kick from group", verb = "uninvite" },
        { action = "summon", label = "Summon", verb = "summon" },
    }
    local F = TB.Forever
    for _, pair in ipairs(pairs) do
        if TB.IsRosterActionEligible and TB.IsRosterActionEligible(name, pair.action) then
            local verb, bot = pair.verb, name
            local cmd = TB.BuildCommand(verb, bot)
            local avail = not F or F.Available(cmd)
            local reason = (not avail) and F and F.UnavailableReason() or nil
            addButton({
                text = pair.label,
                notCheckable = 1,
                disabled = not avail and 1 or nil,
                tooltipTitle = reason,
                tooltipText = reason,
                func = function()
                    if TB.QueueRosterBatch and pair.action == "invite" then
                        TB.QueueRosterBatch(verb, { bot })
                    elseif TB.SendBotCommand then
                        TB.SendBotCommand(cmd)
                    end
                end
            })
            count = count + 1
        end
    end
    return count
end

function TB.OpenRosterRowMenu(name)
    name = TB.NormalizeName and TB.NormalizeName(name) or name
    if not name or name == "" then return false end
    if TB.BuildRosterRowMenu(name, function() end) == 0 then return false end
    local bot = name
    return openRowMenu("_rosterRowMenu", function(addButton)
        TB.BuildRosterRowMenu(bot, addButton)
    end)
end

local function addRaidIcon(button, iconIndex)
    if button and not button.raidIcon then
        local icon = button:CreateTexture(nil, "ARTWORK")
        icon:SetWidth(16); icon:SetHeight(16)
        icon:SetPoint("LEFT", button, "LEFT", 5, 0)
        icon:SetTexture("Interface\\TargetingFrame\\UI-RaidTargetingIcon_" .. iconIndex)
        icon:SetTexCoord(0.08, 0.92, 0.08, 0.92)
        button.raidIcon = icon
    end
end

-- ── Component kit and layout grid ──────────────────────────────────────────
TB.UI = TB.UI or {}

TB.UI.Grid = {
    CONTENT_W     = CONTENT_W,
    CONTENT_H     = CONTENT_H,
    NAV_W         = NAV_W,
    NAV_COLLAPSED_W = NAV_COLLAPSED_W,
    PAD           = PAD,
    GAP_LG        = 12,
    GAP_MD        = C.GAP_S or 8,
    GAP_BTN       = C.GAP_BTN or 4,
    BTN_H         = 26,
    BTN_H_MD      = 22,
    BTN_H_SM      = 20,
    ROW_H         = ROW_H,
    CARD_ENGAGE_H = 56,
    CARD_PULL_H   = 84,
    CARD_MOVE_H   = 82,
    CARD_SWITCH_H = 56,
    CARD_TACTIC_H = 56,
    CARD_REST_H   = 152,
    CARD_FORM_H   = 104,
}

TB.UI.SetTooltip  = setButtonTooltip
TB.UI.AddRaidIcon = addRaidIcon

function TB.UI.CreateCard(parent, titleText, width, height, opts)
    opts = opts or {}
    width = width or TB.UI.Grid.CONTENT_W
    local card = CreateFrame("Frame", nil, parent, BackdropTemplateMixin and "BackdropTemplate" or nil)
    card:SetPoint(opts.point or "TOPLEFT", opts.relTo or parent, opts.relPoint or "TOPLEFT", opts.x or 0, opts.y or 0)
    card:SetWidth(width)
    card:SetHeight(height or 58)
    TB.ApplySurface(card, "card")

    if titleText then
        local title = card:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
        title:SetPoint("TOPLEFT", card, "TOPLEFT", 8, -6)
        title:SetText(titleText)
        TB.SetTextColor(title, opts.titleColor or color("title"))
        card.title = title
    end

    if opts.line then
        local line = card:CreateTexture(nil, "ARTWORK")
        TB.SetColorTexture(line, 1, 1, 1, 0.06)
        line:SetPoint("TOPLEFT", card, "TOPLEFT", 6, -19)
        line:SetPoint("TOPRIGHT", card, "TOPRIGHT", -6, -19)
        line:SetHeight(1)
        card.line = line
    end

    return card
end

local function intentToForeverCmd(intent)
    if not intent or intent == "" then return "" end
    if intent == "downtime"
        or string.sub(intent, 1, 9) == "strategy "
        or string.sub(intent, 1, 6) == "totem "
        or string.sub(intent, 1, 10) == "formation "
        or string.sub(intent, 1, 9) == "behavior " then
        return intent
    end
    return "action " .. intent
end

function TB.UI.CreateButton(parent, label, width, height, opts)
    opts = opts or {}
    local button = CreateFrame("Button", nil, parent, opts.template or "UIPanelButtonTemplate")
    if not opts.template then TB.StyleButton(button) end
    button:SetWidth(width or 110)
    button:SetHeight(height or 26)
    if opts.x or opts.y or opts.point or opts.relTo then
        button:SetPoint(opts.point or "TOPLEFT", opts.relTo or parent, opts.relPoint or "TOPLEFT", opts.x or 0, opts.y or 0)
    end
    if label then
        button:SetText(label)
    end
    if opts.intent then button.bindingIntent = opts.intent end
    if opts.foreverCmd ~= nil then
        button.foreverCmd = opts.foreverCmd
    elseif opts.intent then
        button.foreverCmd = intentToForeverCmd(opts.intent)
    end

    if opts.icon then
        local icon = button:CreateTexture(nil, "OVERLAY")
        icon:SetWidth(16); icon:SetHeight(16)
        icon:SetPoint("LEFT", button, "LEFT", 5, 0)
        icon:SetTexture(opts.icon)
        if opts.texCoord then
            icon:SetTexCoord(opts.texCoord[1], opts.texCoord[2], opts.texCoord[3], opts.texCoord[4])
        elseif opts.intent ~= "focus skull" and opts.intent ~= "cc moon" then
            icon:SetTexCoord(0.08, 0.92, 0.08, 0.92)
        end
        button.icon = icon
    end

    if opts.raidIcon then
        addRaidIcon(button, opts.raidIcon)
    end

    -- With an icon at the left, centre the label in the space beside it.
    if (opts.icon or opts.raidIcon) and button.GetFontString and (width or 110) >= 70 then
        local fs = button:GetFontString()
        if fs then
            fs:ClearAllPoints()
            fs:SetPoint("CENTER", button, "CENTER", 9, 0)
        end
    end

    if opts.lamp then
        local lamp = button:CreateTexture(nil, "OVERLAY")
        lamp:SetWidth(8); lamp:SetHeight(8)
        lamp:SetPoint("RIGHT", button, "RIGHT", -9, 0)
        button.lamp = lamp
    end

    if opts.tip then
        setButtonTooltip(button, opts.tip, opts.tipTitle or label)
    end

    if opts.onClick then
        button:SetScript("OnClick", opts.onClick)
    elseif opts.intent then
        button:SetScript("OnClick", function(self, button)
            TB.SendActionIntent(opts.intent)
        end)
    end

    return button
end

function TB.UI.CreateTogglePill(parent, label, width, height, opts)
    opts = opts or {}
    local pill = TB.UI.CreateButton(parent, label, width or 74, height or 20, opts)
    -- A mode: outlined, and the picked one filled gold (still clickable,
    -- so it never looks like a disabled action).
    pill.flatKind = "mode"
    pill.baseLabel = label
    TB.PaintButton(pill)
    function pill:SetActive(active)
        TB.SetButtonActive(self, active)
        if self.baseLabel then
            self:SetText(active and ("|cffffffff" .. self.baseLabel .. "|r") or self.baseLabel)
        end
    end
    return pill
end

function TB.UI.CreateStepper(parent, opts)
    opts = opts or {}
    local row = CreateFrame("Frame", nil, parent, BackdropTemplateMixin and "BackdropTemplate" or nil)
    if opts.relTo or opts.x or opts.y or opts.point then
        row:SetPoint(opts.point or "TOPLEFT", opts.relTo or parent, opts.relPoint or "TOPLEFT", opts.x or 0, opts.y or 0)
    end
    row:SetWidth(opts.width or 108)
    row:SetHeight(opts.height or 18)

    local minus = TB.StyleButton(CreateFrame("Button", nil, row, "UIPanelButtonTemplate"))
    minus:SetWidth(22); minus:SetHeight(opts.height or 18)
    minus:SetPoint("LEFT", row, "LEFT", 0, 0)
    minus:SetText("-")

    local label = row:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    label:SetPoint("LEFT", minus, "RIGHT", 2, 0)
    label:SetWidth(opts.labelWidth or 60)
    label:SetJustifyH("CENTER")

    local plus = TB.StyleButton(CreateFrame("Button", nil, row, "UIPanelButtonTemplate"))
    plus:SetWidth(22); plus:SetHeight(opts.height or 18)
    plus:SetPoint("LEFT", label, "RIGHT", 2, 0)
    plus:SetText("+")

    local function getVal()
        if opts.get then return opts.get() end
        return 0
    end

    local function paint()
        local v = getVal()
        if opts.format then
            label:SetText(opts.format(v))
        else
            label:SetText(tostring(v))
        end
    end

    local function bump(delta)
        if opts.set then
            opts.set(getVal() + delta)
        end
        paint()
    end

    local step = opts.step or 1
    local shiftStep = opts.shiftStep or 5
    minus:SetScript("OnClick", function(self, button)
        if IsShiftKeyDown and IsShiftKeyDown() then bump(-shiftStep) else bump(-step) end
    end)
    plus:SetScript("OnClick", function(self, button)
        if IsShiftKeyDown and IsShiftKeyDown() then bump(shiftStep) else bump(step) end
    end)

    if opts.tip then
        setButtonTooltip(minus, opts.tip, opts.tipTitle)
        setButtonTooltip(plus, opts.tip, opts.tipTitle)
    end
    row.minus = minus
    row.plus = plus

    paint()
    row.label = label
    row.repaint = paint
    row.minus = minus
    row.plus = plus
    row.bump = bump
    return row
end

function TB.UI.CreateRow(parent, width, height, opts)
    opts = opts or {}
    local row = CreateFrame("Frame", nil, parent, BackdropTemplateMixin and "BackdropTemplate" or nil)
    if opts.relTo or opts.x or opts.y or opts.point then
        row:SetPoint(opts.point or "TOPLEFT", opts.relTo or parent, opts.relPoint or "TOPLEFT", opts.x or 0, opts.y or 0)
    end
    row:SetWidth(width or TB.UI.Grid.CONTENT_W)
    row:SetHeight(height or TB.UI.Grid.ROW_H)
    return row
end

-- A list line's zebra stripe: every other row a shade lighter.
function TB.UI.StripeRow(row, index)
    local bg = row:CreateTexture(nil, "BACKGROUND")
    bg:SetAllPoints(row)
    TB.SetColorTexture(bg, 1, 1, 1, math.fmod(index, 2) == 1 and 0.035 or 0.012)
    row.stripe = bg
    return bg
end

-- A tab's heading: a small uppercase title in the section gold, with an
-- optional muted note after it.
function TB.UI.CreateHeading(parent, text, note, x, y)
    local title = parent:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
    title:SetPoint("TOPLEFT", parent, "TOPLEFT", x or 2, y or -3)
    title:SetText(string.upper(text))
    TB.SetTextColor(title, color("title"))
    local sub
    if note then
        sub = parent:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
        sub:SetPoint("LEFT", title, "RIGHT", 8, 0)
        sub:SetText(note)
        TB.SetTextColor(sub, color("faint"))
    end
    return title, sub
end

function TB.UI.CreateIconButton(parent, size, opts)
    opts = opts or {}
    size = size or 20
    local btn = CreateFrame("Button", nil, parent, BackdropTemplateMixin and "BackdropTemplate" or nil)
    btn:SetWidth(opts.width or size)
    btn:SetHeight(opts.height or size)
    if opts.relTo or opts.x or opts.y or opts.point then
        btn:SetPoint(opts.point or "TOPLEFT", opts.relTo or parent, opts.relPoint or "TOPLEFT", opts.x or 0, opts.y or 0)
    end
    btn:RegisterForClicks("LeftButtonUp")

    if opts.icon then
        local icon = btn:CreateTexture(nil, "ARTWORK")
        icon:SetAllPoints(btn)
        icon:SetTexture(opts.icon)
        if opts.texCoord then
            icon:SetTexCoord(opts.texCoord[1], opts.texCoord[2], opts.texCoord[3], opts.texCoord[4])
        end
        btn.icon = icon
    end

    if opts.highlight ~= false then
        local hl = btn:CreateTexture(nil, "HIGHLIGHT")
        hl:SetAllPoints(btn)
        TB.SetColorTexture(hl, 1, 1, 1, 0.2)
        btn.highlight = hl
    end

    if opts.onClick then
        btn:SetScript("OnClick", opts.onClick)
    end

    if opts.onEnter then
        btn:SetScript("OnEnter", opts.onEnter)
    elseif opts.tip then
        btn:SetScript("OnEnter", function(self, motion)
            GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
            if opts.tipTitle then
                GameTooltip:SetText(opts.tipTitle)
                local tipText = type(opts.tip) == "function" and opts.tip() or opts.tip
                GameTooltip:AddLine(tipText, 0.9, 0.9, 0.9, 1)
            else
                local tipText = type(opts.tip) == "function" and opts.tip() or opts.tip
                GameTooltip:SetText(tipText, 1, 1, 1, 1)
            end
            GameTooltip:Show()
        end)
    end
    if opts.onLeave then
        btn:SetScript("OnLeave", opts.onLeave)
    elseif opts.tip then
        btn:SetScript("OnLeave", function(self) GameTooltip:Hide() end)
    end

    return btn
end

-- ── section factories ───────────────────────────────────────────────────────
CreateHeader = function(parent)
    local db = TortoiseBotsDB or {}
    local frameDB = db.frame or {}
    parent:SetWidth(W)
    parent:SetHeight(H)
    parent:SetPoint(frameDB.point or "CENTER", UIParent, frameDB.rpoint or "CENTER",
        frameDB.x or 0, frameDB.y or 15)
    parent:SetFrameStrata("DIALOG")
    parent:SetMovable(true)
    parent:SetClampedToScreen(true)
    -- Dedicated drag header bar across the top.
    -- Moving dragging to a dedicated header prevents clicks on child action buttons
    -- (Attack, Stop, etc.) from inadvertently triggering drag events on the main dialog.
    -- Crucially: in the WoW 1.12 client, calling GetPoint() after StopMovingOrSizing()
    -- triggers a fatal C++ access violation (0x007A2452) because StopMovingOrSizing()
    -- anchors to the root screen layout (CSimpleTop) which lacks a Lua CScriptObject.
    -- Instead, we re-anchor safely to UIParent using GetLeft() / GetTop().
    local dragBar = CreateFrame("Frame", "TortoiseBotsManagerDragHeader", parent, BackdropTemplateMixin and "BackdropTemplate" or nil)
    dragBar:SetPoint("TOPLEFT", parent, "TOPLEFT", 0, 0)
    dragBar:SetPoint("TOPRIGHT", parent, "TOPRIGHT", -30, 0)
    dragBar:SetHeight(32)
    dragBar:EnableMouse(true)
    dragBar:RegisterForDrag("LeftButton")
    dragBar:SetScript("OnDragStart", function(self, button) parent:StartMoving() end)
    dragBar:SetScript("OnDragStop", function(self)
        parent:StopMovingOrSizing()
        local left, top = parent:GetLeft(), parent:GetTop()
        if left and top then
            parent:ClearAllPoints()
            parent:SetPoint("TOPLEFT", UIParent, "BOTTOMLEFT", left, top)
            local live = _G.TortoiseBotsDB or db
            live.frame = live.frame or {}
            live.frame.point = "TOPLEFT"
            live.frame.rpoint = "BOTTOMLEFT"
            live.frame.x = left
            live.frame.y = top
        end
    end)
    TB.dragHeader = dragBar
    TB.ApplySurface(parent, "window")
    -- Two header rows: title and buttons, then the full-width status line.
    TB.AddWindowHeader(parent, 52)
    if UISpecialFrames then table.insert(UISpecialFrames, "TortoiseBotsManagerFrame") end

    local icon = parent:CreateTexture(nil, "ARTWORK")
    icon:SetWidth(36); icon:SetHeight(36)
    icon:SetPoint("TOPLEFT", parent, "TOPLEFT", PAD, -8)
    icon:SetTexture("Interface\\Icons\\Ability_Hunter_Pet_Turtle")
    icon:SetTexCoord(0.08, 0.92, 0.08, 0.92)

    local title = parent:CreateFontString(nil, "OVERLAY", "GameFontNormalLarge")
    title:SetPoint("TOPLEFT", icon, "TOPRIGHT", 10, -2)
    TB.StyleTitle(title, 14)
    TB.versionTitle = title
    if TB.RefreshVersionLine then TB.RefreshVersionLine() else
        title:SetText("|cffd8a657Tortoise|r|cff4ecb5aBots|r |cfffff2ccForever Manager|r  |cffffd200v"
            .. (TB.version or "?") .. "|r")
    end

    local versionLine = parent:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    versionLine:SetPoint("TOPLEFT", parent, "TOPLEFT", PAD + 46, -32)
    versionLine:SetWidth(W - PAD * 2 - 210)
    versionLine:SetJustifyH("LEFT")
    if versionLine.SetWordWrap then versionLine:SetWordWrap(false) end
    TB.SetTextColor(versionLine, color("faint"))
    TB.versionLine = versionLine
    if TB.RefreshVersionLine then TB.RefreshVersionLine() end

    -- A warm glow behind the title, fading down the header band.
    local glow = parent:CreateTexture(nil, "BORDER")
    if not TB.SetMediaTexture(glow, "gradient") then TB.SetColorTexture(glow, 1, 1, 1, 0) end
    glow:SetVertexColor(0.78, 0.53, 0.14, 0.10)
    glow:SetPoint("TOPLEFT", parent, "TOPLEFT", 1, -2)
    glow:SetPoint("TOPRIGHT", parent, "TOPRIGHT", -1, -2)
    glow:SetHeight(51)

    local close = CreateFrame("Button", nil, parent, "UIPanelCloseButton")
    TB.StyleCloseButton(close, -10, -10, 20)

    -- Mini mode: swap this window for the small fight bar.
    local mini = TB.StyleButton(CreateFrame("Button", nil, parent, "UIPanelButtonTemplate"), "mode")
    mini:SetWidth(44); mini:SetHeight(20)
    mini:SetPoint("RIGHT", close, "LEFT", -4, 0)
    mini:SetText("Mini")
    setButtonTooltip(mini, "Swap this window for a small bar with the fight buttons. Its + button brings the window back. Also /tbfm mini.", "Mini mode")
    mini:SetScript("OnClick", function(self, button) TB.RequestMode("mini") end)
    TB.miniButton = mini
    -- Info: the server's version and switches (ServerInfo.lua).
    local info = TB.StyleButton(CreateFrame("Button", nil, parent, "UIPanelButtonTemplate"), "mode")
    info:SetWidth(44); info:SetHeight(20)
    info:SetPoint("RIGHT", mini, "LEFT", -4, 0)
    info:SetText("Info")
    setButtonTooltip(info, "What this server has switched on: dungeon runs, hiring, world buffs and more.", "Server info")
    info:SetScript("OnClick", function(self, button) if TB.ToggleServerInfo then TB.ToggleServerInfo() end end)
    TB.infoButton = info
    -- Settings: window size, minimap button, mini bar (Settings.lua).
    local gear = TB.StyleButton(CreateFrame("Button", nil, parent, "UIPanelButtonTemplate"), "mode")
    gear:SetWidth(24); gear:SetHeight(20)
    gear:SetPoint("RIGHT", info, "LEFT", -4, 0)
    local gearIcon = gear:CreateTexture(nil, "ARTWORK")
    gearIcon:SetTexture("Interface\\Icons\\INV_Misc_Gear_01")
    gearIcon:SetTexCoord(0.08, 0.92, 0.08, 0.92)
    gearIcon:SetWidth(14); gearIcon:SetHeight(14)
    gearIcon:SetPoint("CENTER", gear, "CENTER", 0, 0)
    setButtonTooltip(gear, "Window size, minimap button and mini bar options. Also /tbfm settings.", "Settings")
    gear:SetScript("OnClick", function(self, button) if TB.ToggleSettings then TB.ToggleSettings() end end)
    TB.settingsButton = gear
    -- End the drag bar left of Settings so top-right clicks stay crisp.
    dragBar:ClearAllPoints()
    dragBar:SetPoint("TOPLEFT", parent, "TOPLEFT", 0, 0)
    dragBar:SetPoint("BOTTOMRIGHT", gear, "BOTTOMLEFT", -6, 0)
    close:SetFrameLevel(dragBar:GetFrameLevel() + 2)
    mini:SetFrameLevel(dragBar:GetFrameLevel() + 2)
    info:SetFrameLevel(dragBar:GetFrameLevel() + 2)
    gear:SetFrameLevel(dragBar:GetFrameLevel() + 2)

end
-- Class filter: two compact rows of 5 small chips on their own row under the
-- search box (roster frame is 480 wide: 5 x (88 + 4) + 6 + 6 = 472).
local CLASS_CHIP_IDS = { nil, 1, 2, 3, 4, 5, 7, 8, 9, 11 }

local function classChipLabel(classId)
    if classId == nil then return "All" end
    if classId == 6 then return "DK" end
    local name = (C.CLASS_NAMES and C.CLASS_NAMES[classId]) or ("#" .. tostring(classId))
    return name
end

function TB.PaintClassChips()
    for _, chip in ipairs(TB.classChips or {}) do
        if chip.SetActive then chip:SetActive(TB.classFilter == chip.classId) end
    end
end

-- Class filter: "All" plus one icon chip per class on a single row under
-- the search box; the picked chip is filled gold, the rest dimmed.
local function createRosterClassChips(parent)
    local chips = {}
    local x = 0
    for i = 1, #CLASS_CHIP_IDS do
        local id = CLASS_CHIP_IDS[i]
        local width = (id == nil) and 36 or 26
        local chip = TB.UI.CreateTogglePill(parent, (id == nil) and "All" or nil, width, 20, {
            point = "TOPLEFT",
            x = x,
            y = -28,
            tip = (id == nil) and "Show every class" or ("Show only " .. ((C.CLASS_NAMES and C.CLASS_NAMES[id]) or "this class") .. " bots"),
            tipTitle = classChipLabel(id),
            onClick = function(self, button)
                TB.classFilter = id
                TB.PaintClassChips()
                TB.Refresh()
            end,
        })
        if id ~= nil then
            local icon = chip:CreateTexture(nil, "ARTWORK")
            icon:SetWidth(16); icon:SetHeight(16)
            icon:SetPoint("CENTER", chip, "CENTER", 0, 0)
            TB.SetClassIcon(icon, id)
            chip.icon = icon
            local setActive = chip.SetActive
            function chip:SetActive(active)
                setActive(self, active)
                if self.icon and self.icon.SetAlpha then self.icon:SetAlpha(active and 1 or 0.6) end
            end
        end
        chip.classId = id
        table.insert(chips, chip)
        x = x + width + 3
    end
    local caption = parent:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    caption:SetPoint("LEFT", chips[#chips], "RIGHT", 8, 0)
    caption:SetText("Filter by class")
    TB.SetTextColor(caption, color("faint"))
    TB.classChips = chips
    TB.PaintClassChips()
    return chips
end

CreateFilterRow = function(parent)
    local search = CreateFrame("EditBox", "TortoiseBotsManagerSearch", parent, "InputBoxTemplate")
    search:SetWidth(190); search:SetHeight(22)
    search:SetPoint("TOPLEFT", parent, "TOPLEFT", 0, 0)
    search:SetAutoFocus(false)
    search:SetScript("OnEscapePressed", function(self) self:ClearFocus() end)
    search:SetScript("OnEnterPressed", function(self) self:ClearFocus() end)
    search:SetScript("OnTextChanged", function(self, userInput)
        TB.filterText = self:GetText() or ""
        TB.Refresh()
    end)
    TB.searchBox = search
    TB.StyleEditBox(search, "Search by name")

    local clear = TB.StyleButton(CreateFrame("Button", nil, parent, "UIPanelButtonTemplate"), "mode")
    clear:SetWidth(52); clear:SetHeight(22)
    clear:SetPoint("LEFT", search, "RIGHT", 4, 0)
    clear:SetText("Clear")
    clear:SetScript("OnClick", function(self, button)
        search:SetText("")
        search:ClearFocus()
        TB.filterText = ""
        TB.Refresh()
    end)
    TB.searchClear = clear

    local count = parent:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
    count:SetPoint("TOPRIGHT", parent, "TOPRIGHT", -2, -6)
    count:SetWidth(220)
    count:SetJustifyH("RIGHT")
    TB.SetTextColor(count, color("muted"))
    TB.countLabel = count
    createRosterClassChips(parent)
end

-- Clickable roster header: each button sorts by its column, clicking again
-- reverses. The marker shows the active column and direction.
local function paintRosterHeaders(parent)
    local sort = TB.rosterSort or { key = "status", dir = 1 }
    for _, btn in ipairs(parent.headerBtns or {}) do
        local fs = btn.headerLabel
        if fs then
            if sort.key == btn.sortKey then
                fs:SetText(string.upper(btn.headerText) .. (sort.dir == 1 and " ^" or " v"))
                TB.SetTextColor(fs, color("gold"))
            else
                fs:SetText(string.upper(btn.headerText))
                TB.SetTextColor(fs, color("faint"))
            end
        end
    end
end

function TB.PaintRosterHeaders()
    if TB.rosterFrame then paintRosterHeaders(TB.rosterFrame) end
end

local function createRosterColumnHeaders(parent)
    local checkAll = CreateFrame("CheckButton", "TortoiseBotsManagerCheckAll", parent, "UICheckButtonTemplate")
    checkAll:SetWidth(20); checkAll:SetHeight(20)
    checkAll:SetPoint("TOPLEFT", parent, "TOPLEFT", 5, -54)
    TB.StyleCheckButton(checkAll)
    setButtonTooltip(checkAll, "Select or deselect all bots")
    checkAll:SetScript("OnClick", function(self, button)
        local isChecked = self:GetChecked() and true or false
        TB.SelectAllRoster(isChecked)
    end)
    TB.checkAll = checkAll

    local left = 46
    local headers = {
        { text = "Name", width = (C.ROSTER_NAME_W or 114) - 17, sortKey = "name" },
        { text = "Class", width = C.ROSTER_CLASS_W or 72, sortKey = "class" },
        { text = "Status", width = C.ROSTER_STATUS_W or 144, sortKey = "status" },
        { text = "Last location", width = C.ROSTER_LOC_W or 114, sortKey = nil },
    }
    parent.headerBtns = {}
    local x = left
    for _, header in ipairs(headers) do
        local btn = CreateFrame("Button", nil, parent, BackdropTemplateMixin and "BackdropTemplate" or nil)
        btn:SetPoint("TOPLEFT", parent, "TOPLEFT", x, -54)
        btn:SetWidth(header.width)
        btn:SetHeight(16)
        btn:RegisterForClicks("LeftButtonUp")
        btn:EnableMouse(true)
        local fs = btn:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
        fs:SetPoint("TOPLEFT", btn, "TOPLEFT", 0, 0)
        fs:SetWidth(header.width)
        fs:SetJustifyH("LEFT")
        if header.sortKey then
            btn.sortKey = header.sortKey
            setButtonTooltip(btn, "Sort by " .. string.lower(header.text))
            btn:SetScript("OnClick", function(self, button)
                if TB.SetRosterSort then TB.SetRosterSort(self.sortKey) end
            end)
        else
            btn:EnableMouse(false)
        end
        table.insert(parent.headerBtns, btn)
        btn.headerText = header.text
        btn.headerLabel = fs
        x = x + header.width + (C.GAP_BTN or 4)
    end
    paintRosterHeaders(parent)
end

CreateScroll = function(parent)
    createRosterColumnHeaders(parent)
    local scroll = CreateFrame("ScrollFrame", "TortoiseBotsManagerScroll", parent, "FauxScrollFrameTemplate")
    scroll:SetPoint("TOPLEFT", parent, "TOPLEFT", 0, -74)
    scroll:SetWidth(CONTENT_W - 24)
    scroll:SetHeight(ROW_N * ROW_H + 2)
    scroll:SetScript("OnVerticalScroll", function(self, offset) FauxScrollFrame_OnVerticalScroll(self, offset, ROW_H, TB.Refresh) end)
    TB.scroll = scroll

    local rows = {}
    for i = 1, ROW_N do table.insert(rows, CreateRow(parent, scroll, i)) end
    TB.rows = rows
end

CreateRow = function(parent, scroll, index)
    local row = CreateFrame("Frame", nil, parent, BackdropTemplateMixin and "BackdropTemplate" or nil)
    row:SetWidth(CONTENT_W - 24)
    row:SetHeight(ROW_H - 2)
    row:SetPoint("TOPLEFT", scroll, "TOPLEFT", 0, -(index - 1) * ROW_H)
    TB.ApplySurface(row, "row")
    row:EnableMouse(true)

    row.accent = row:CreateTexture(nil, "ARTWORK")
    row.accent:SetWidth(2)
    row.accent:SetPoint("TOPLEFT", row, "TOPLEFT", 1, -1)
    row.accent:SetPoint("BOTTOMLEFT", row, "BOTTOMLEFT", 1, 1)
    TB.SetColorTexture(row.accent, COL.accent[1], COL.accent[2], COL.accent[3], 0.95)

    row.check = CreateFrame("CheckButton", nil, row, "UICheckButtonTemplate")
    row.check:SetWidth(20); row.check:SetHeight(20)
    row.check:SetPoint("LEFT", row, "LEFT", 5, 0)
    TB.StyleCheckButton(row.check)
    row.check:SetScript("OnClick", function(self, button)
        local entry = self:GetParent().entry
        if entry then TB.ToggleRosterSelection(entry.name, self:GetChecked() and true or false) end
    end)

    row.classIcon = row:CreateTexture(nil, "ARTWORK")
    row.classIcon:SetWidth(16); row.classIcon:SetHeight(16)
    row.classIcon:SetPoint("LEFT", row.check, "RIGHT", 2, 0)

    local nameWidth = (C.ROSTER_NAME_W or 114) - 17
    local classWidth = C.ROSTER_CLASS_W or 72
    local statusWidth = C.ROSTER_STATUS_W or 144
    local locWidth = C.ROSTER_LOC_W or 114
    row.name = row:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
    row.name:SetPoint("LEFT", row.classIcon, "RIGHT", 3, 0)
    row.name:SetWidth(nameWidth)
    row.name:SetJustifyH("LEFT")

    row.class = row:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    row.class:SetPoint("LEFT", row.name, "RIGHT", C.GAP_BTN or 4, 0)
    row.class:SetWidth(classWidth)
    row.class:SetJustifyH("LEFT")

    row.status = row:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    row.status:SetPoint("LEFT", row.class, "RIGHT", C.GAP_BTN or 4, 0)
    row.status:SetWidth(statusWidth)
    row.status:SetJustifyH("LEFT")

    row.location = row:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    row.location:SetPoint("LEFT", row.status, "RIGHT", C.GAP_BTN or 4, 0)
    row.location:SetWidth(locWidth)
    row.location:SetJustifyH("LEFT")
    TB.SetTextColor(row.location, color("muted"))

    local hl = row:CreateTexture(nil, "HIGHLIGHT")
    hl:SetAllPoints(row)
    TB.SetColorTexture(hl, 1, 1, 1, 0.04)

    row:SetScript("OnEnter", function(self, motion)
        local entry = self.entry
        if not entry then return end
        GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
        GameTooltip:SetText(entry.name)
        GameTooltip:AddLine(TB.StatusText(entry.st, entry.inGroup), 1, 1, 1)
        if entry.st and entry.st.altBot then
            GameTooltip:AddLine("Login takes it back as your companion, Logout logs it out.", COL.muted[1], COL.muted[2], COL.muted[3], true)
        end
        if TB.BuildRosterRowMenu and TB.BuildRosterRowMenu(entry.name, function() end) > 0 then
            GameTooltip:AddLine("Right-click for more actions.", COL.muted[1], COL.muted[2], COL.muted[3])
        end
        if entry.location then GameTooltip:AddLine("Last: " .. entry.location, COL.muted[1], COL.muted[2], COL.muted[3]) end
        GameTooltip:Show()
    end)
    row:SetScript("OnLeave", function(self) GameTooltip:Hide() end)
    row:SetScript("OnMouseUp", function(self, button)
        if button ~= "RightButton" then return end
        local entry = self.entry
        if entry and TB.OpenRosterRowMenu then TB.OpenRosterRowMenu(entry.name) end
    end)
    return row
end

local function lifecycleCommand(action, verb)
    local names = TB.GetEligibleRosterNames and TB.GetEligibleRosterNames(action) or {}
    if #names > 0 and action == "invite" and TB.QueueRosterBatch then
        TB.QueueRosterBatch(verb, names)
    else
        for _, name in ipairs(names) do
            TB.SendBotCommand(TB.BuildCommand(verb, name))
        end
    end
    if #names == 0 and TB.SetStatus then
        TB.SetStatus("No eligible selected bots.", "muted")
    end
end

CreateRosterBar = function(parent)
    local bar = CreateFrame("Frame", nil, parent, BackdropTemplateMixin and "BackdropTemplate" or nil)
    bar:SetPoint("TOPLEFT", TB.scroll, "BOTTOMLEFT", 0, -8)
    bar:SetWidth(CONTENT_W)
    bar:SetHeight(56)

    local selection = bar:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
    selection:SetPoint("LEFT", bar, "LEFT", 2, 15)
    selection:SetWidth(160)
    selection:SetJustifyH("LEFT")
    TB.selectionLabel = selection
    TB.SetTextColor(selection, color("muted"))

    local function button(label, width, action, verb, tip, kind)
        local b = TB.UI.CreateButton(bar, label, width, 24, {
            onClick = function(self, button) lifecycleCommand(action, verb) end,
            tip = tip,
        })
        if kind then b.flatKind = kind; TB.PaintButton(b) end
        return b
    end

    local GAP = 4
    local BW = math.floor((CONTENT_W - GAP * 4) / 5)
    local login  = button("Login", BW, "login", "add", "Log in selected offline owned bots; on an alt-bot playing alone, take it back as your companion")
    login:SetPoint("LEFT", bar, "LEFT", 0, -13)
    local logout = button("Logout", BW, "logout", "logout", "Log out selected online owned bots")
    logout:SetPoint("LEFT", login, "RIGHT", GAP, 0)
    local invite = button("Invite", BW, "invite", "invite", "Invite selected online bots not in your group")
    invite:SetPoint("LEFT", logout, "RIGHT", GAP, 0)
    local kick   = button("Kick", BW, "kick", "uninvite", "Kick selected online bots from your group", "danger")
    kick:SetPoint("LEFT", invite, "RIGHT", GAP, 0)
    local summon = button("Summon", BW, "summon", "summon", "Summon selected online bots")
    summon:SetPoint("LEFT", kick, "RIGHT", GAP, 0)
    local altsummary = TB.UI.CreateButton(bar, "Alt summary", 96, 20, {
        onClick = function(self, button)
            if TB.RequestAltSummary then TB.RequestAltSummary() end
        end,
        tip = "Ask each alt-bot playing on its own what it did while you were away. The answers appear in the Log tab, one line per alt-bot.",
    })
    altsummary.flatKind = "mode"; TB.PaintButton(altsummary)
    altsummary:SetPoint("LEFT", bar, "LEFT", CONTENT_W - 96, 15)
    local fill = TB.UI.CreateButton(bar, "Fill party", 86, 20, {
        onClick = function(self, button)
            local names = TB.GetFillPartyNames and TB.GetFillPartyNames() or {}
            if #names > 0 and TB.QueueRosterBatch then
                TB.QueueRosterBatch("invite", names)
            elseif TB.SetStatus then
                TB.SetStatus("No bots to fill the party.", "muted")
            end
        end,
        tip = "Invite online bots until the party is full (5). Needs no selection.",
    })
    fill.flatKind = "mode"; TB.PaintButton(fill)
    fill:SetPoint("LEFT", bar, "LEFT", CONTENT_W - 96 - GAP - 86, 15)

    TB.lifecycleButtons = { login = login, logout = logout, invite = invite, kick = kick, summon = summon, fill = fill, altsummary = altsummary }
    TB.rosterBar = bar
    return bar
end

-- One click, whatever the view (Fight/Camp buttons, the mini bar): toggles,
-- strategies, timed pulls and the other special intents go their own way.
function TB.RunActionIntent(intent)
    if TB.PartyToggleKey and TB.PartyToggleKey(intent) then
        TB.SendPartyToggle(TB.PartyToggleKey(intent))
    elseif intent == "strategy +grind" or intent == "strategy -grind" then
        TB.SendGrindToggle()
    elseif intent == "strategy reset" then
        TB.SendStrategyCommand("reset")
    elseif string.sub(intent, 1, 9) == "strategy " and TB.SendStrategy then
        TB.SendStrategy(string.sub(intent, 10))
    elseif intent == "release" then
        TB.SendActionIntent(TB.DeathIntent and TB.DeathIntent() or "release")
    elseif intent == "pull" or intent == "pullback" then
        TB.SendActionIntent(TB.PullIntent and TB.PullIntent(intent) or intent)
    elseif string.sub(intent, 1, 7) == "stance " then
        TB.SetStance(string.sub(intent, 8))
    elseif intent == "ready" then
        TB.SendReadyCheck()
    elseif intent == "raid ready" then
        if TB.StartRaidReady then TB.StartRaidReady() end
    elseif intent == "totem party drop" then
        TB.SendTotemDrop()
    elseif intent == "downtime" then
        TB.SendDowntime()
    else
        TB.SendActionIntent(intent)
    end
end

local function makeActionButton(parent, intent, width, x, y)
    local def = TB.GetActionDefinition and (TB.GetActionDefinition(intent) or (TB.C and TB.C.ACTIONS_BY_INTENT and TB.C.ACTIONS_BY_INTENT[intent]))
    local labels = C.ACTION_LABELS or {}
    local label = (def and def.label) or labels[intent] or intent
    local icons = (C and C.ACTION_ICONS) or {}
    local icon = (def and def.icon) or icons[intent]
    local raidIcon = def and def.raidIcon

    local button = TB.UI.CreateButton(parent, label, width, 26, {
        x = x,
        y = y,
        intent = intent,
        icon = icon,
        raidIcon = raidIcon,
        tip = ((def and def.tip) or ACTION_TOOLTIPS[intent] or ("Send .bot action " .. intent))
            .. (def and " Right-click: pin it to the mini bar." or ""),
        tipTitle = label,
        onClick = function(self, button)
            if button == "RightButton" and def and TB.ToggleMiniFavorite then
                TB.ToggleMiniFavorite(intent)
            else
                TB.RunActionIntent(intent)
            end
        end,
    })
    -- Right-click pins the action to the mini bar's favourites.
    if def then button:RegisterForClicks("LeftButtonUp", "RightButtonUp") end
    button.actionIntent = intent
    TB.SetButtonFeedback(button, TB.ActionFeedbackState and TB.ActionFeedbackState(intent) or nil)
    return button
end

TB.UI.CreateActionButton = makeActionButton

-- ── Per-card builders for Actions (Fight & Camp) ───────────────────────────

local function applyScopeGearButton(button)
    local hasInventory = serverHasCap("inventory")
    if not button or button._scopeGearCap == hasInventory then return end
    button._scopeGearCap = hasInventory
    if hasInventory then
        button:SetText("Gear & bags")
        setButtonTooltip(button, "Open the targeted bot's gear, bags and behaviour.", "Gear & bags")
    else
        button:SetText("Bot controls")
        setButtonTooltip(button, "Open the targeted bot's behaviour, spells and errands.", "Bot controls")
    end
end

local function BuildScopeCard(parent, isPrimary, scopeKind)
    local scopeCard = CreateFrame("Frame", nil, parent, BackdropTemplateMixin and "BackdropTemplate" or nil)
    scopeCard:SetPoint("TOPLEFT", parent, "TOPLEFT", 0, 0)
    scopeCard:SetWidth(CONTENT_W)
    scopeCard:SetHeight(34)
    TB.ApplySurface(scopeCard, "card")
    -- Who gets the orders: a gold edge on the left, the scope in bright text
    -- and a muted line on how to change it.
    local edge = scopeCard:CreateTexture(nil, "ARTWORK")
    TB.SetColorTexture(edge, COL.accent[1], COL.accent[2], COL.accent[3], 0.9)
    edge:SetPoint("TOPLEFT", scopeCard, "TOPLEFT", 1, -1)
    edge:SetPoint("BOTTOMLEFT", scopeCard, "BOTTOMLEFT", 1, 1)
    edge:SetWidth(2)

    local scopeIcon = scopeCard:CreateTexture(nil, "ARTWORK")
    scopeIcon:SetWidth(20); scopeIcon:SetHeight(20)
    scopeIcon:SetPoint("LEFT", scopeCard, "LEFT", 9, 0)
    scopeIcon:SetTexture("Interface\\Icons\\INV_Misc_GroupNeedMore")
    scopeIcon:SetTexCoord(0.08, 0.92, 0.08, 0.92)

    local hint = scopeCard:CreateFontString(nil, "OVERLAY", "GameFontHighlight")
    hint:SetPoint("LEFT", scopeIcon, "RIGHT", 8, 0)
    hint:SetJustifyH("LEFT")
    TB.SetTextColor(hint, color("text"))

    local note = scopeCard:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    note:SetPoint("LEFT", hint, "RIGHT", 8, 0)
    note:SetJustifyH("LEFT")
    TB.SetTextColor(note, color("faint"))

    -- Shown while one of your bots is targeted: opens its gear/bags panel.
    local gearButton = TB.UI.CreateButton(scopeCard, "Gear & bags", 104, 22, {
        point = "RIGHT",
        relTo = scopeCard,
        relPoint = "RIGHT",
        x = -8,
        y = 0,
        tip = "Open the targeted bot's gear, bags and behaviour.",
        tipTitle = "Gear & bags",
        onClick = function(self, button)
            local _, name = targetScope()
            if name and TB.OpenBotPanel then
                TB.OpenBotPanel(name, serverHasCap("inventory") and "gear" or "behavior")
            end
        end,
    })
    applyScopeGearButton(gearButton)
    gearButton:Hide()

    if isPrimary ~= false then
        TB.scopeIcon = scopeIcon
        TB.scopeHint = hint
        TB.scopeNote = note
        TB.scopeGearButton = gearButton
    end
    TB.scopeCards = TB.scopeCards or {}
    table.insert(TB.scopeCards, {
        card = scopeCard,
        icon = scopeIcon,
        hint = hint,
        note = note,
        gearButton = gearButton,
        kind = scopeKind,
    })

    return scopeCard
end

local function ccPlacedMark(markId)
    local owner = TB.GetCcOwner and TB.GetCcOwner(markId) or nil
    if owner then return true end
    local icon = C.CC_MARK_ICONS and C.CC_MARK_ICONS[markId]
    if not icon or not GetRaidTargetIndex then return false end
    local units = { "target", "player" }
    for i = 1, (TB.PartyCount and TB.PartyCount() or 0) do table.insert(units, "party" .. i) end
    for i = 1, (TB.RaidCount and TB.RaidCount() or 0) do table.insert(units, "raid" .. i) end
    for _, unit in ipairs(units) do
        if (unit == "player" or not UnitExists or UnitExists(unit)) then
            local ok, index = pcall(GetRaidTargetIndex, unit)
            if ok and index == icon then return true end
        end
    end
    return false
end

function TB.CcMarkReady(markId)
    if hasValidEnemyTarget() then return true end
    return ccPlacedMark(markId)
end

local function BuildCcMenu(parent, buttons)
    -- Marks panel: one row per raid icon. Each row shows the current owner
    -- (server-owned CC assignment, "-" when none), a cycler that assigns the
    -- next online bot by explicit name ("cc <mark> <Bot>"), and a clear button
    -- ("cc clear <Owner>"). No WoW targeting is needed: the server resolves
    -- names directly. Opened by the Actions "CC Mark" button; stays open so
    -- several marks can be assigned in one go.
    local ccMenu = CreateFrame("Frame", "TortoiseBotsManagerCcMenu", parent, BackdropTemplateMixin and "BackdropTemplate" or nil)
    ccMenu:SetWidth(300)
    ccMenu:SetHeight(280)
    ccMenu:SetFrameStrata("FULLSCREEN_DIALOG")
    ccMenu:EnableMouse(true)
    TB.ApplyBackdrop(ccMenu, 0.98, 1.0)

    TB.AddWindowHeader(ccMenu, 20)
    local ccTitle = ccMenu:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
    ccTitle:SetPoint("TOPLEFT", ccMenu, "TOPLEFT", 8, -6)
    ccTitle:SetText("CC MARKS")
    TB.SetTextColor(ccTitle, color("title"))

    local ccHint = ccMenu:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    ccHint:SetPoint("TOPLEFT", ccMenu, "TOPLEFT", 8, -24)
    ccHint:SetWidth(254)
    ccHint:SetJustifyH("LEFT")
    ccHint:SetText("Assign each mark to one bot by name.")
    TB.SetTextColor(ccHint, color("muted"))
    ccMenu.hint = ccHint

    local ccButtons = {}
    local ccRows = {}
    for i, mark in ipairs(C.CC_MARKS or {}) do
        local markId = mark.id
        local row = TB.UI.CreateRow(ccMenu, 284, 24, { x = 8, y = -40 - (i - 1) * 26 })

        local markIcon = row:CreateTexture(nil, "OVERLAY")
        markIcon:SetWidth(16); markIcon:SetHeight(16)
        markIcon:SetPoint("LEFT", row, "LEFT", 0, 0)
        markIcon:SetTexture("Interface\\TargetingFrame\\UI-RaidTargetingIcon_" .. mark.icon)
        markIcon:SetTexCoord(0.08, 0.92, 0.08, 0.92)

        local markLabel = row:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
        markLabel:SetPoint("LEFT", row, "LEFT", 20, 0)
        markLabel:SetWidth(62)
        markLabel:SetJustifyH("LEFT")
        markLabel:SetText(mark.label)
        TB.SetTextColor(markLabel, color("gold"))

        local ownerText = row:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
        ownerText:SetPoint("LEFT", row, "LEFT", 84, 0)
        ownerText:SetWidth(78)
        ownerText:SetJustifyH("LEFT")
        ownerText:SetText("-")
        TB.SetTextColor(ownerText, color("muted"))

        local cycleButton = TB.UI.CreateButton(row, "Next", 64, 20, {
            point = "LEFT",
            relTo = row,
            relPoint = "LEFT",
            x = 164,
            y = 0,
            tip = "Assign " .. mark.label .. " to the next online bot by name (needs an enemy target or a placed mark)",
            onClick = function(self, button)
                if not TB.CcMarkReady(markId) then return end
                local cands = TB.GetCcCandidates and TB.GetCcCandidates() or {}
                if #cands == 0 then return end
                local current = TB.GetCcOwner and TB.GetCcOwner(markId) or nil
                local idx = 0
                for j, name in ipairs(cands) do
                    if name == current then idx = j break end
                end
                idx = math.fmod(idx, #cands) + 1
                TB.SendActionIntent("cc " .. markId .. " " .. cands[idx])
            end,
        })
        cycleButton.mark = markId

        local clearButton = TB.UI.CreateButton(row, "Clear", 46, 20, {
            point = "LEFT",
            relTo = row,
            relPoint = "LEFT",
            x = 230,
            y = 0,
            tip = "Clear " .. mark.label .. " from its current owner",
            onClick = function(self, button)
                local owner = TB.GetCcOwner and TB.GetCcOwner(markId) or nil
                if owner then
                    TB.SendActionIntent("cc clear " .. owner)
                end
            end,
        })
        clearButton.mark = markId

        ccRows[markId] = { ownerText = ownerText, cycle = cycleButton, clear = clearButton }
        ccButtons[markId] = cycleButton
    end
    ccMenu.buttons = ccButtons
    ccMenu.rows = ccRows

    local closeBtn = CreateFrame("Button", nil, ccMenu, "UIPanelCloseButton")
    TB.StyleCloseButton(closeBtn, -3, -3, 16)
    closeBtn:SetScript("OnClick", function(self, button) TB.ToggleCcMenu() end)
    ccMenu.closeButton = closeBtn

    local clearAllButton = TB.UI.CreateButton(ccMenu, "Clear all", 120, 22, {
        x = 8,
        y = -250,
        tip = "Clear every CC mark from every bot",
        onClick = function(self, button)
            TB.SendActionIntent("cc clear")
        end,
    })
    ccMenu.clearAll = clearAllButton
    ccMenu:Hide()

    ccMenu.Update = function()
        for _, mark in ipairs(C.CC_MARKS or {}) do
            local row = ccRows[mark.id]
            if row then
                local owner = TB.GetCcOwner and TB.GetCcOwner(mark.id) or nil
                row.ownerText:SetText(owner or "-")
                local ready = TB.CcMarkReady(mark.id)
                row.cycle.ready = ready
                if ready then
                    row.cycle:Enable()
                    TB.SetDisabledReason(row.cycle, nil)
                else
                    row.cycle:Disable()
                    TB.SetDisabledReason(row.cycle, "Needs an enemy target or a placed mark.")
                end
            end
        end
    end

    TB.ToggleCcMenu = function()
        if ccMenu:IsVisible() then
            ccMenu:Hide()
        else
            ccMenu:Show()
            ccMenu:ClearAllPoints()
            if buttons and buttons.ccMoon then
                ccMenu:SetPoint("TOPRIGHT", buttons.ccMoon, "BOTTOMRIGHT", 0, -4)
            end
            ccMenu:Update()
        end
    end
    TB.ccMenu = ccMenu
    return ccMenu
end

local function BuildEngageCard(parent, buttons)
    -- Fight: Combat (attack, stop, interrupt, flee)
    local card = TB.UI.CreateCard(parent, "COMBAT", CONTENT_W, 56, { y = -42, line = true })
    local btnY = -24
    local w4 = gridWidth(4, 6)
    buttons.attack    = makeActionButton(card, "attack", w4, gridX(1, 4, 6), btnY)
    buttons.stop      = makeActionButton(card, "stop", w4, gridX(2, 4, 6), btnY)
    buttons.interrupt = makeActionButton(card, "interrupt", w4, gridX(3, 4, 6), btnY)
    buttons.flee      = makeActionButton(card, "flee", w4, gridX(4, 4, 6), btnY)
    buttons.attack:SetHeight(24); buttons.stop:SetHeight(24)
    buttons.interrupt:SetHeight(24); buttons.flee:SetHeight(24)
    return card
end

local function BuildPullCard(parent, buttons)
    -- Pull & Focus: pull, pullback with timers, focus skull, cc mark cover
    -- the button row; End pull and Self pull sit in the timer row.
    local card = TB.UI.CreateCard(parent, "PULL & FOCUS", CONTENT_W, 84, { y = -106, line = true })
    local btnY = -24
    local w4 = gridWidth(4, 6)
    buttons.pull      = makeActionButton(card, "pull", w4, gridX(1, 4, 6), btnY)
    buttons.pullback  = makeActionButton(card, "pullback", w4, gridX(2, 4, 6), btnY)

    buttons.pullTimer = TB.UI.CreateStepper(card, {
        relTo = buttons.pull,
        point = "TOPLEFT",
        relPoint = "BOTTOMLEFT",
        x = 6,
        y = -6,
        tip = "Seconds the other bots wait before joining a Pull (0-60, shift-click = 5).",
        tipTitle = "Pull timer",
        get = function()
            local dbNow = TortoiseBotsDB or {}
            return TB.ClampPullSeconds(dbNow.pullDelay)
        end,
        set = function(val)
            TortoiseBotsDB = TortoiseBotsDB or {}
            TortoiseBotsDB.pullDelay = TB.ClampPullSeconds(val)
        end,
        format = function(val)
            return val .. " s"
        end,
    })

    buttons.pullbackTimer = TB.UI.CreateStepper(card, {
        relTo = buttons.pullback,
        point = "TOPLEFT",
        relPoint = "BOTTOMLEFT",
        x = 6,
        y = -6,
        tip = "Seconds the other bots wait after the tank is back from a Pull back (0-60, shift-click = 5).",
        tipTitle = "Pull timer",
        get = function()
            local dbNow = TortoiseBotsDB or {}
            return TB.ClampPullSeconds(dbNow.pullbackDelay)
        end,
        set = function(val)
            TortoiseBotsDB = TortoiseBotsDB or {}
            TortoiseBotsDB.pullbackDelay = TB.ClampPullSeconds(val)
        end,
        format = function(val)
            return val .. " s"
        end,
    })

    TB.pullTimers = { pull = buttons.pullTimer, pullback = buttons.pullbackTimer }

    buttons.endPull = makeActionButton(card, "end pull", w4, gridX(3, 4, 6), -54)
    buttons.endPull:SetHeight(22)
    if buttons.endPull.icon then
        buttons.endPull.icon:SetWidth(14); buttons.endPull.icon:SetHeight(14)
    end
    buttons.engage = makeActionButton(card, "engage", w4, gridX(4, 4, 6), -54)
    buttons.engage:SetHeight(22)
    if buttons.engage.icon then
        buttons.engage.icon:SetWidth(14); buttons.engage.icon:SetHeight(14)
    end
    buttons.focusSkull = makeActionButton(card, "focus skull", w4, gridX(3, 4, 6), btnY)
    buttons.ccMoon     = makeActionButton(card, "cc moon", w4, gridX(4, 4, 6), btnY)
    buttons.pull:SetHeight(24); buttons.pullback:SetHeight(24)
    buttons.focusSkull:SetHeight(24); buttons.ccMoon:SetHeight(24)
    buttons.ccMoon:SetText("CC Mark")
    buttons.ccMoon:SetScript("OnClick", function(self, button) TB.ToggleCcMenu() end)
    buttons.ccMark     = buttons.ccMoon
    addRaidIcon(buttons.focusSkull, 8)
    return card
end

local function BuildMoveCard(parent, buttons)
    -- Move: six orders plus melee stance pills cleanly separated in two rows.
    local card = TB.UI.CreateCard(parent, "MOVE & STANCE", CONTENT_W, TB.UI.Grid.CARD_MOVE_H or 82, { y = -198, line = true })
    local btnY = -24
    local w6 = gridWidth(6, 4)
    buttons.follow   = makeActionButton(card, "follow", w6, gridX(1, 6, 4), btnY)
    buttons.stay     = makeActionButton(card, "stay", w6, gridX(2, 6, 4), btnY)
    buttons.come     = makeActionButton(card, "come", w6, gridX(3, 6, 4), btnY)
    buttons.hold     = buttons.come
    buttons.guard    = makeActionButton(card, "guard", w6, gridX(4, 6, 4), btnY)
    buttons.free     = makeActionButton(card, "free", w6, gridX(5, 6, 4), btnY)
    buttons.use      = makeActionButton(card, "use", w6, gridX(6, 6, 4), btnY)
    for _, key in ipairs({ "follow", "stay", "come", "guard", "free", "use" }) do
        local b = buttons[key]
        if b then
            b:SetHeight(22)
            if b.icon then b.icon:SetWidth(14); b.icon:SetHeight(14) end
        end
    end
    TB.stancePills = {}
    local stanceIds = { "near", "tank", "turnback", "behind" }
    local stanceLabels = { near = "Near", tank = "Tank", turnback = "Turnback", behind = "Behind" }
    local stanceCaption = card:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    stanceCaption:SetPoint("TOPLEFT", card, "TOPLEFT", 10, -57)
    stanceCaption:SetWidth(52)
    stanceCaption:SetJustifyH("LEFT")
    stanceCaption:SetText("Melee")
    TB.SetTextColor(stanceCaption, color("muted"))
    card.stanceCaption = stanceCaption
    local stanceW = math.floor(((CONTENT_W - CARD_INSET) - 68 - 3 * 5) / 4)
    for i, id in ipairs(stanceIds) do
        local def = TB.GetActionDefinition and TB.GetActionDefinition("stance " .. id)
        local label = stanceLabels[id] or id
        local btn = TB.UI.CreateTogglePill(card, label, stanceW, 20, {
            x = 68 + (i - 1) * (stanceW + 5),
            y = -53,
            intent = "stance " .. id,
            tip = ((def and def.tip) or (TB.ActionTooltip and TB.ActionTooltip("stance " .. id)) or "")
                .. " Right-click: pin it to the mini bar.",
            tipTitle = (label .. " stance"),
            onClick = function(self, button)
                if button == "RightButton" and TB.ToggleMiniFavorite then
                    TB.ToggleMiniFavorite("stance " .. id)
                else
                    TB.SetStance(id)
                end
            end,
        })
        btn.actionIntent = "stance " .. id
        btn:RegisterForClicks("LeftButtonUp", "RightButtonUp")
        TB.stancePills[id] = btn
    end
    TB.UpdateStancePills()
    return card
end

local function BuildSwitchesCard(parent, buttons)
    local card = TB.UI.CreateCard(parent, "PARTY SWITCHES", CONTENT_W, TB.UI.Grid.CARD_SWITCH_H or 56, { y = -288, line = true })
    local btnY = -24
    TB.toggleButtons = {}
    local switchIdx = 1
    for _, def in ipairs(C.ACTION_DEFINITIONS or {}) do
        if def.section == "switch" then
            local btn = makeActionButton(card, def.intent, 103, 8 + (switchIdx - 1) * 108, btnY)
            btn:SetHeight(24)
            if btn.icon then btn.icon:Show() end
            -- Status lamp mirrors the BotPanel chips: green on, grey off,
            -- amber mixed/unknown. Enabled-off stays bright; grey text is
            -- reserved for controls that cannot be clicked.
            local lamp = btn:CreateTexture(nil, "OVERLAY")
            lamp:SetWidth(5); lamp:SetHeight(5)
            lamp:SetPoint("RIGHT", btn, "RIGHT", -6, 0)
            TB.SetColorTexture(lamp, 0.45, 0.45, 0.45, 1)
            btn.lamp = lamp
            local fs = btn.GetFontString and btn:GetFontString()
            if fs and fs.SetPoint then
                fs:ClearAllPoints()
                fs:SetPoint("CENTER", btn, "CENTER", 0, 0)
            end
            btn.toggle = { key = def.toggle, intent = def.intent, send = def.send, label = def.label, tip = def.tip }
            btn:SetScript("OnEnter", function(self, motion)
                if not GameTooltip then return end
                GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
                local reason = TB.DisabledReason and TB.DisabledReason(self) or nil
                if reason then
                    GameTooltip:SetText(reason, 1, 0.82, 0)
                    GameTooltip:AddLine(self.toggle.tip, 0.65, 0.65, 0.65, 1)
                    GameTooltip:Show()
                    return
                end
                GameTooltip:SetText(self.toggle.label, 1, 0.82, 0)
                GameTooltip:AddLine(self.toggle.tip, 1, 1, 1, 1)
                local st = self.switchState
                local stateWord = st == "on" and "On"
                    or (st == "off" and "Off"
                    or (st == "mixed" and "Mixed (~, bots differ)" or "Not yet known"))
                GameTooltip:AddLine("State: " .. stateWord, 0.9, 0.9, 0.9, 1)
                GameTooltip:AddLine("Click to switch for the whole party (or only the targeted bot).", 0.85, 0.85, 0.85, 1)
                GameTooltip:Show()
            end)
            btn:SetScript("OnLeave", function(self) if GameTooltip then GameTooltip:Hide() end end)
            TB.toggleButtons[def.toggle] = btn
            switchIdx = switchIdx + 1
        end
    end
    buttons.aoe = TB.toggleButtons.aoe
    buttons.autoCc = TB.toggleButtons.autocc
    buttons.loot = TB.toggleButtons.loot
    buttons.sap = TB.toggleButtons.sap
    buttons.spread = TB.toggleButtons.spread
    return card
end

local function BuildTacticsCard(parent, buttons)
    local card = TB.UI.CreateCard(parent, "TACTICS", CONTENT_W, TB.UI.Grid.CARD_TACTIC_H or 56, { y = -352, line = true })
    local w4 = gridWidth(4, 6)
    buttons.tacticKite = makeActionButton(card, "strategy ~kite", w4, gridX(1, 4, 6), -24)
    buttons.tacticMark = makeActionButton(card, "strategy ~mark rti", w4, gridX(2, 4, 6), -24)
    buttons.tacticFocus = makeActionButton(card, "strategy ~focus", w4, gridX(3, 4, 6), -24)
    buttons.tacticAoeFear = makeActionButton(card, "strategy ~aoe fear", w4, gridX(4, 4, 6), -24)
    buttons.tacticKite:SetHeight(24)
    buttons.tacticMark:SetHeight(24)
    buttons.tacticFocus:SetHeight(24)
    buttons.tacticAoeFear:SetHeight(24)
    return card
end

local function BuildRestCard(campFrame, buttons)
    local card = TB.UI.CreateCard(campFrame, "REST, REPAIR & TRAIN", CONTENT_W,
        TB.UI.Grid.CARD_REST_H or 152, { y = -42, line = true })
    local btnY = -24
    local w3 = gridWidth(3, 7)
    buttons.rest    = makeActionButton(card, "rest", w3, gridX(1, 3, 7), btnY)
    buttons.ready   = makeActionButton(card, "ready", w3, gridX(2, 3, 7), btnY)
    buttons.rebuff  = makeActionButton(card, "rebuff", w3, gridX(3, 3, 7), btnY)
    buttons.repair  = makeActionButton(card, "repair", w3, gridX(1, 3, 7), -52)
    buttons.sell    = makeActionButton(card, "sell", w3, gridX(2, 3, 7), -52)
    buttons.learn   = makeActionButton(card, "learn", w3, gridX(3, 3, 7), -52)
    buttons.release = makeActionButton(card, "release", w3, gridX(1, 3, 7), -80)
    buttons.release.tooltipExtra = function(self)
        if TB.DeathIntent and TB.DeathIntent() == "corpse run" then
            return "Now: ghosts run back to their corpses."
        end
        return nil
    end
    buttons.resetTactics = makeActionButton(card, "strategy reset", w3, gridX(2, 3, 7), -80)
    buttons.totem = makeActionButton(card, "totem party drop", w3, gridX(3, 3, 7), -80)
    buttons.downtime = makeActionButton(card, "downtime", w3, gridX(1, 3, 7), -108)
    buttons.raidReady = makeActionButton(card, "raid ready", w3, gridX(2, 3, 7), -108)
    local downtimeNote = card:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    downtimeNote:SetPoint("TOPLEFT", card, "TOPLEFT", gridX(3, 3, 7), -110)
    downtimeNote:SetWidth(w3)
    downtimeNote:SetJustifyH("LEFT")
    downtimeNote:SetText("Downtime: alts train, repair and return.")
    TB.SetTextColor(downtimeNote, color("faint"))
    card.downtimeNote = downtimeNote
    TB.downtimeNote = downtimeNote
    return card
end

local function BuildFormationCard(campFrame)
    local card = TB.UI.CreateCard(campFrame, "FORMATION", CONTENT_W, 104, { y = -202, line = true })
    local pills = {}
    local formationTips = {}
    local formW = gridWidth(5, 6)
    for i, def in ipairs(C.FORMATIONS or {}) do
        local id = def.id
        local row = (i > 5) and 1 or 0
        local col = (i > 5) and (i - 6) or (i - 1)
        formationTips[id] = def.label .. ": " .. def.tip
        local btn = TB.UI.CreateTogglePill(card, def.label, formW, 20, {
            x = gridX(col + 1, 5, 6),
            y = -26 - row * 24,
            intent = "formation " .. id,
            tip = def.tip .. " Applies to the whole party, or only the targeted bot.",
            tipTitle = def.label,
            onClick = function(self, button)
                TB.SetFormation(id)
            end,
        })
        btn.actionIntent = "formation " .. id
        pills[id] = btn
    end
    local formDesc = card:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    formDesc:SetPoint("TOPLEFT", card, "TOPLEFT", 10, -80)
    formDesc:SetWidth(CONTENT_W - 20); formDesc:SetJustifyH("LEFT")
    TB.SetTextColor(formDesc, color("muted"))

    TB.formationPills = pills
    TB.UpdateFormationPills = function()
        local active = TB.currentFormation or "shield"
        for id, btn in pairs(pills) do
            btn:SetActive(id == active)
        end
        formDesc:SetText(formationTips[active] or "")
    end
    TB.UpdateFormationPills()
    return card
end

local function BuildQuestsCard(campFrame, buttons)
    local card = TB.UI.CreateCard(campFrame, "QUESTS", CONTENT_W, 60, { y = -314, line = true })
    local w3 = gridWidth(3, 7)
    buttons.acceptQuest = TB.UI.CreateButton(card, "Accept", w3, 26, {
        x = gridX(1, 3, 7), y = -24,
        icon = "Interface\\Icons\\INV_Misc_Book_08",
        tip = "Accept the quest you were offered on every grouped bot.",
        tipTitle = "Accept",
        onClick = function(self, button)
            TB.SendQuestOrders("accept")
        end,
    })
    buttons.acceptQuest.feedbackKey = "quest:accept"
    buttons.shareQuest = TB.UI.CreateButton(card, "Share", w3, 26, {
        x = gridX(2, 3, 7), y = -24,
        icon = "Interface\\Icons\\INV_Letter_15",
        tip = "Share your tracked quests with every grouped bot.",
        tipTitle = "Share",
        onClick = function(self, button)
            TB.SendQuestOrders("share")
        end,
    })
    buttons.shareQuest.feedbackKey = "quest:share"
    buttons.grind = makeActionButton(card, "strategy +grind", w3, gridX(3, 3, 7), -24)
    local grindLamp = buttons.grind:CreateTexture(nil, "OVERLAY")
    grindLamp:SetWidth(5); grindLamp:SetHeight(5)
    grindLamp:SetPoint("RIGHT", buttons.grind, "RIGHT", -6, 0)
    TB.SetColorTexture(grindLamp, 0.45, 0.45, 0.45, 1)
    buttons.grind.lamp = grindLamp
    return card
end

TB.UI.BuildScopeCard     = BuildScopeCard
TB.UI.BuildCcMenu        = BuildCcMenu
TB.UI.BuildEngageCard    = BuildEngageCard
TB.UI.BuildPullCard      = BuildPullCard
TB.UI.BuildMoveCard      = BuildMoveCard
TB.UI.BuildSwitchesCard  = BuildSwitchesCard
TB.UI.BuildTacticsCard   = BuildTacticsCard
TB.UI.BuildRestCard      = BuildRestCard
TB.UI.BuildFormationCard = BuildFormationCard
TB.UI.BuildQuestsCard    = BuildQuestsCard

CreateActions = function(parent)
    TB.scopeCards = {}
    local frame = CreateFrame("Frame", nil, parent, BackdropTemplateMixin and "BackdropTemplate" or nil)
    frame:SetPoint("TOPLEFT", parent, "TOPLEFT", 0, 0)
    frame:SetWidth(CONTENT_W)
    frame:SetHeight(CONTENT_H)

    BuildScopeCard(frame, true)

    -- Camp: the between-fights view, a sibling of the Fight view.
    local campFrame = CreateFrame("Frame", nil, parent, BackdropTemplateMixin and "BackdropTemplate" or nil)
    campFrame:SetPoint("TOPLEFT", parent, "TOPLEFT", 0, 0)
    campFrame:SetWidth(CONTENT_W)
    campFrame:SetHeight(CONTENT_H)
    BuildScopeCard(campFrame, false)

    local buttons = {}

    BuildCcMenu(frame, buttons)
    TB.fightCards = {
        engage = BuildEngageCard(frame, buttons),
        pull = BuildPullCard(frame, buttons),
        move = BuildMoveCard(frame, buttons),
        switches = BuildSwitchesCard(frame, buttons),
        tactics = BuildTacticsCard(frame, buttons),
    }

    BuildRestCard(campFrame, buttons)
    BuildFormationCard(campFrame)
    BuildQuestsCard(campFrame, buttons)

    local campTip = campFrame:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    campTip:SetPoint("TOPLEFT", campFrame, "TOPLEFT", 6, -384)
    campTip:SetWidth(CONTENT_W - 12); campTip:SetJustifyH("LEFT")
    campTip:SetText("Gear, bags & per-bot habits: bag icon on Party, or target a bot above for Gear & bags.")
    TB.SetTextColor(campTip, color("muted"))
    TB.campTip = campTip
    TB.campFrame = campFrame
    TB.actionButtons = buttons
    TB.actions = buttons
    return frame
end

CreateStatusBar = function(parent)
    -- Footer: a darker strip under a hairline, the last reply on the left.
    local strip = parent:CreateTexture(nil, "BACKGROUND")
    TB.SetColorTexture(strip, 0, 0, 0, 0.28)
    strip:SetPoint("BOTTOMLEFT", parent, "BOTTOMLEFT", 1, 1)
    strip:SetPoint("BOTTOMRIGHT", parent, "BOTTOMRIGHT", -1, 1)
    strip:SetHeight(25)
    local line = parent:CreateTexture(nil, "BORDER")
    local hl = TB.Theme("hairline")
    TB.SetColorTexture(line, hl[1], hl[2], hl[3], hl[4])
    line:SetPoint("BOTTOMLEFT", strip, "TOPLEFT", 0, 0)
    line:SetPoint("BOTTOMRIGHT", strip, "TOPRIGHT", 0, 0)
    line:SetHeight(1)
    local dot = parent:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
    dot:SetPoint("BOTTOMLEFT", parent, "BOTTOMLEFT", PAD, 8)
    dot:SetText("|cff757575○|r")
    TB.statusDot = dot

    local fs = parent:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    fs:SetPoint("LEFT", dot, "RIGHT", 5, 0)
    fs:SetWidth(W - PAD * 2 - 20 - 80)
    fs:SetJustifyH("LEFT")
    TB.SetTextColor(fs, color("muted"))
    fs:SetText("Ready.")
    TB.statusText = fs

    local sync = TB.StyleButton(CreateFrame("Button", nil, parent, "UIPanelButtonTemplate"), "mode")
    sync:SetWidth(54); sync:SetHeight(20)
    sync:SetPoint("BOTTOMRIGHT", parent, "BOTTOMRIGHT", -PAD, 3)
    sync:SetText("Sync")
    setButtonTooltip(sync, "Re-run the server handshake and refresh the roster.", "Sync with server")
    sync:SetScript("OnClick", function()
        if TB.SyncHandshake then TB.SyncHandshake() end
    end)
    TB.syncButton = sync
    TB.handshakeSyncButton = sync
end

-- ── public ──────────────────────────────────────────────────────────────────
function TB.InitUI()
    if TB.uiReady then return end
    TB.uiReady = false
    TB.filterText = TB.filterText or ""
    TB.aoeEnabled = false

    local main = CreateFrame("Frame", "TortoiseBotsManagerFrame", UIParent, BackdropTemplateMixin and "BackdropTemplate" or nil)
    CreateHeader(main)
    if main.SetScale then
        if TB.GetWindowScale then main:SetScale(TB.GetWindowScale())
        else
            local sh = (GetScreenHeight and GetScreenHeight()) or 768
            if sh < 700 then main:SetScale(0.82)
            elseif sh < 860 then main:SetScale(0.90)
            else main:SetScale(1) end
        end
    end

    CreateStatusBar(main)

    -- Left navigation rail: four task-oriented sections separated by a crisp
    -- vertical hairline from the main content canvas.
    local navBar = CreateFrame("Frame", nil, main, BackdropTemplateMixin and "BackdropTemplate" or nil)
    navBar:SetPoint("TOPLEFT", main, "TOPLEFT", PAD, -58)
    navBar:SetWidth(NAV_W)
    navBar:SetHeight(CONTENT_H)
    local navLine = navBar:CreateTexture(nil, "BORDER")
    local hl = TB.Theme("hairline")
    TB.SetColorTexture(navLine, hl[1], hl[2], hl[3], hl[4])
    navLine:SetPoint("TOPRIGHT", navBar, "TOPRIGHT", 0, 0)
    navLine:SetPoint("BOTTOMRIGHT", navBar, "BOTTOMRIGHT", 0, 0)
    navLine:SetWidth(1)

    local navCollapsed = (TortoiseBotsDB and TortoiseBotsDB.navCollapsed) and true or false

    local function makeNavHeader(label)
        local fs = navBar:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
        fs:SetWidth(NAV_W - 12)
        fs:SetHeight(14)
        fs:SetJustifyH("LEFT")
        fs:SetText(label)
        TB.SetTextColor(fs, color("title"))
        return fs
    end

    local NAV_DESC = {
        actions = "Combat orders, pulls, movement and party switches",
        camp = "Rest, repair, train, formations and quests",
        raid = "Encounter helpers and bot raid tactics",
        party = "Party roles, vitals and bot shortcuts",
        armory = "Gear readiness, stats and equipped slots",
        hire = "Hire a companion or a raid roster",
        roster = "Owned bots and alts, invites and grouping",
        guild = "Claimed guild bots, orders and bank access",
        dungeon = "Automated dungeon runs and live run controls",
        loot = "Group loot and roll history",
        log = "Chronological bot and server activity",
    }

    local function makeNavItem(label, iconPath, key)
        local button = CreateFrame("Button", nil, navBar, BackdropTemplateMixin and "BackdropTemplate" or nil)
        button:SetWidth(NAV_W - 8)
        button:SetHeight(NAV_ROW_H)
        button:EnableMouse(true)
        button:RegisterForClicks("LeftButtonUp")
        TB.StyleNavItem(button, iconPath, label)
        local desc = NAV_DESC[key] or ""
        button.navTitle = label
        button.navDesc = desc
        if button.SetMotionScriptsWhileDisabled then button:SetMotionScriptsWhileDisabled(true) end
        button:SetScript("OnEnter", function(self, motion)
            if not GameTooltip then return end
            GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
            local reason = self.contextReason or (TB.DisabledReason and TB.DisabledReason(self)) or nil
            if reason then
                GameTooltip:SetText(reason)
                if desc ~= "" then GameTooltip:AddLine(desc, 0.65, 0.65, 0.65, 1) end
            else
                GameTooltip:SetText(label)
                if desc ~= "" then GameTooltip:AddLine(desc, 0.9, 0.9, 0.9, 1) end
            end
            GameTooltip:Show()
        end)
        button:SetScript("OnLeave", function(self) if GameTooltip then GameTooltip:Hide() end end)
        return button
    end

    local navSections = {
        { header = makeNavHeader("COMMAND"), items = { "actions", "camp", "raid" } },
        { header = makeNavHeader("GROUP"),   items = { "party", "armory", "hire" } },
        { header = makeNavHeader("BOTS & GUILD"), items = { "roster", "guild" } },
        { header = makeNavHeader("ACTIVITIES"),     items = { "dungeon", "loot", "log" } },
    }

    local tabActions = makeNavItem("Fight", "Interface\\Icons\\Ability_Warrior_OffensiveStance", "actions")
    local tabCamp    = makeNavItem("Camp", "Interface\\Icons\\INV_Misc_Food_15", "camp")
    local tabParty   = makeNavItem("Party", "Interface\\Icons\\INV_Misc_GroupNeedMore", "party")
    local tabHire    = makeNavItem("Hire", "Interface\\Icons\\INV_Misc_Coin_02", "hire")
    local tabGuild   = makeNavItem("Guild", "Interface\\Icons\\INV_Shirt_GuildTabard_01", "guild")
    local tabArmory  = makeNavItem("Armory", "Interface\\Icons\\INV_Chest_Plate06", "armory")
    local tabRoster  = makeNavItem("Roster", "Interface\\Icons\\INV_Letter_18", "roster")
    local tabRaid    = makeNavItem("Raid", "Interface\\Icons\\INV_Misc_Head_Dragon_01", "raid")
    local tabDungeon = makeNavItem("Dungeon", "Interface\\Icons\\INV_Misc_Key_14", "dungeon")
    local tabLoot    = makeNavItem("Loot", "Interface\\Icons\\INV_Box_01", "loot")
    local tabLog     = makeNavItem("Log", "Interface\\Icons\\INV_Misc_Book_09", "log")

    local navToggle = TB.StyleButton(CreateFrame("Button", nil, navBar, "UIPanelButtonTemplate"), "mode")
    navToggle:SetWidth(24); navToggle:SetHeight(20)
    navToggle:SetPoint("BOTTOMLEFT", navBar, "BOTTOMLEFT", 4, 4)
    navToggle:SetText("<")
    navToggle:SetScript("OnClick", function(self, button)
        if TB.SetNavCollapsed then TB.SetNavCollapsed(not navCollapsed) end
    end)
    navToggle:SetScript("OnEnter", function(self, motion)
        if not GameTooltip then return end
        GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
        GameTooltip:SetText(navCollapsed and "Expand navigation" or "Collapse navigation")
        GameTooltip:AddLine(navCollapsed and "Show the tab names again." or "Show icons only to give the content more room.",
            0.9, 0.9, 0.9, 1)
        GameTooltip:Show()
    end)
    navToggle:SetScript("OnLeave", function(self) if GameTooltip then GameTooltip:Hide() end end)
    TB.navToggle = navToggle

    local content = CreateFrame("Frame", nil, main, BackdropTemplateMixin and "BackdropTemplate" or nil)
    content:SetPoint("TOPLEFT", navBar, "TOPRIGHT", PAD, 0)
    content:SetWidth(CONTENT_W)
    content:SetHeight(CONTENT_H)
    main.navBar = navBar
    main.content = content
    TB.mainContent = content

    local actionsFrame = CreateActions(content)
    local campFrame = TB.campFrame
    local rosterFrame = CreateFrame("Frame", nil, content, BackdropTemplateMixin and "BackdropTemplate" or nil)
    rosterFrame:SetPoint("TOPLEFT", content, "TOPLEFT", 0, 0)
    rosterFrame:SetWidth(CONTENT_W)
    rosterFrame:SetHeight(CONTENT_H)
    CreateFilterRow(rosterFrame)
    CreateScroll(rosterFrame)
    CreateRosterBar(rosterFrame)
    TB.rosterFrame = rosterFrame

    local function CreatePartyView(parent)
        local partyFrame = CreateFrame("Frame", nil, parent, BackdropTemplateMixin and "BackdropTemplate" or nil)
        partyFrame:SetPoint("TOPLEFT", parent, "TOPLEFT", 0, 0)
        partyFrame:SetWidth(CONTENT_W)
        partyFrame:SetHeight(CONTENT_H)

        local title = partyFrame:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
        title:SetPoint("TOPLEFT", partyFrame, "TOPLEFT", 4, -3)
        title:SetText("PARTY ROLES")
        TB.SetTextColor(title, color("title"))

        local subtitle = partyFrame:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
        subtitle:SetPoint("LEFT", title, "RIGHT", 8, 0)
        subtitle:SetWidth(CONTENT_W - 104)
        subtitle:SetJustifyH("LEFT")
        subtitle:SetText("Pick each bot's role · click a row to target it")
        TB.SetTextColor(subtitle, color("faint"))
        partyFrame.title = title
        partyFrame.subtitle = subtitle

        local emptyMsg = partyFrame:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
        emptyMsg:SetPoint("CENTER", partyFrame, "CENTER", 0, -20)
        emptyMsg:SetWidth(420)
        emptyMsg:SetJustifyH("CENTER")
        emptyMsg:SetText("|cff888888No other party members.\nInvite your bots from the Roster tab to manage party roles.|r")
        partyFrame.emptyMsg = emptyMsg

        local inviteBtn = TB.UI.CreateButton(partyFrame, "Invite from Roster", 148, 24, {
            tip = "Open the Roster tab to invite your bots into the party.",
            tipTitle = "Invite from Roster",
            onClick = function(self, button)
                if TB.ShowTab then TB.ShowTab("roster") end
            end,
        })
        inviteBtn:SetPoint("CENTER", partyFrame, "CENTER", 0, -64)
        partyFrame.inviteButton = inviteBtn

        -- Row: class icon, name and level on the left; role picker above the
        -- vitals bars; CC mark, Summon and Gear & bags on the right.
        local rows = {}
        for i = 1, 5 do
            local row = CreateFrame("Frame", nil, partyFrame, BackdropTemplateMixin and "BackdropTemplate" or nil)
            row:SetWidth(CONTENT_W)
            row:SetHeight(60)
            row:SetPoint("TOPLEFT", partyFrame, "TOPLEFT", 0, -(i - 1) * 64 - 22)
            row:EnableMouse(true)
            TB.ApplySurface(row, "row")

            row.accent = row:CreateTexture(nil, "ARTWORK")
            row.accent:SetWidth(2)
            row.accent:SetPoint("TOPLEFT", row, "TOPLEFT", 1, -1)
            row.accent:SetPoint("BOTTOMLEFT", row, "BOTTOMLEFT", 1, 1)
            TB.SetColorTexture(row.accent, COL.accent[1], COL.accent[2], COL.accent[3], 0.95)

            local classIcon = row:CreateTexture(nil, "ARTWORK")
            classIcon:SetWidth(32); classIcon:SetHeight(32)
            classIcon:SetPoint("LEFT", row, "LEFT", 10, 0)
            row.classIcon = classIcon

            local nameText = row:CreateFontString(nil, "OVERLAY", "GameFontNormal")
            nameText:SetPoint("TOPLEFT", row, "TOPLEFT", 50, -12)
            nameText:SetWidth(110)
            nameText:SetJustifyH("LEFT")
            row.nameText = nameText

            local descText = row:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
            descText:SetPoint("BOTTOMLEFT", row, "BOTTOMLEFT", 50, 12)
            descText:SetWidth(110)
            descText:SetJustifyH("LEFT")
            TB.SetTextColor(descText, color("muted"))
            row.descText = descText

            -- Vitals from the client alone (the server never sends them):
            -- thin HP and mana bars along the row bottom, clear of the role
            -- picker above. Mana hides for classes without any.
            local hpBar = CreateFrame("StatusBar", nil, row, BackdropTemplateMixin and "BackdropTemplate" or nil)
            hpBar:SetWidth(172); hpBar:SetHeight(6)
            hpBar:SetPoint("BOTTOMLEFT", row, "BOTTOMLEFT", 166, 10)
            hpBar:SetStatusBarTexture("Interface\\TargetingFrame\\UI-StatusBar")
            hpBar:SetMinMaxValues(0, 100)
            hpBar:SetValue(100)
            row.hpBar = hpBar

            local manaBar = CreateFrame("StatusBar", nil, row, BackdropTemplateMixin and "BackdropTemplate" or nil)
            manaBar:SetWidth(172); manaBar:SetHeight(5)
            manaBar:SetPoint("BOTTOMLEFT", row, "BOTTOMLEFT", 166, 3)
            manaBar:SetStatusBarTexture("Interface\\TargetingFrame\\UI-StatusBar")
            manaBar:SetStatusBarColor(COL.blue[1], COL.blue[2], COL.blue[3])
            manaBar:SetMinMaxValues(0, 100)
            manaBar:SetValue(100)
            row.manaBar = manaBar

            local bagButton = TB.UI.CreateIconButton(row, 22, {
                point = "RIGHT",
                relTo = row,
                relPoint = "RIGHT",
                x = -10,
                y = 0,
                icon = "Interface\\Buttons\\Button-Backpack-Up",
                onClick = function(self, button)
                    if row.partyName and TB.OpenBotPanel then
                        if serverHasCap("inventory") then
                            TB.OpenBotPanel(row.partyName)
                        else
                            TB.OpenBotPanel(row.partyName, "behavior")
                        end
                    end
                end,
                onEnter = function(self, motion)
                    local hasInventory = serverHasCap("inventory")
                    local botName = row.partyName or "this bot"
                    GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
                    if hasInventory then
                        GameTooltip:SetText("Gear & bags")
                        GameTooltip:AddLine("Open " .. botName .. "'s gear, bags and behaviour.",
                            0.9, 0.9, 0.9, 1)
                    else
                        GameTooltip:SetText("Bot controls")
                        GameTooltip:AddLine("Open " .. botName .. "'s behaviour, spells and errands.",
                            0.9, 0.9, 0.9, 1)
                    end
                    GameTooltip:Show()
                end,
                onLeave = function(self) GameTooltip:Hide() end,
            })
            bagButton:Hide()
            row.bagButton = bagButton

            local summonButton = TB.UI.CreateIconButton(row, 22, {
                point = "RIGHT",
                relTo = row,
                relPoint = "RIGHT",
                x = -36,
                y = 0,
                icon = "Interface\\Icons\\Spell_Shadow_Twilight",
                texCoord = { 0.08, 0.92, 0.08, 0.92 },
                onClick = function(self, button)
                    if row.partyName and row.partyUnit ~= "player" then
                        TB.SendBotCommand(TB.BuildCommand("summon", row.partyName))
                    end
                end,
                tipTitle = "Summon",
                tip = "Summon this bot to you. Works out of combat and takes 3 seconds.",
            })
            summonButton:Hide()
            row.summonButton = summonButton

            local ccIcon = row:CreateTexture(nil, "ARTWORK")
            ccIcon:SetWidth(18); ccIcon:SetHeight(18)
            -- The CC mark keeps its own slot left of Summon, so no role
            -- picker (four-role Druids included) can cover it.
            ccIcon:SetPoint("RIGHT", row, "RIGHT", -66, 0)
            ccIcon:SetTexCoord(0.08, 0.92, 0.08, 0.92)
            ccIcon:Hide()
            row.ccIcon = ccIcon

            -- Kept for older callers; the mark icon speaks for itself.
            local ccLabel = row:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
            ccLabel:SetPoint("RIGHT", ccIcon, "LEFT", -2, 0)
            ccLabel:SetText("CC")
            TB.SetTextColor(ccLabel, color("muted"))
            ccLabel:Hide()
            row.ccLabel = ccLabel

            local playerLabel = row:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
            playerLabel:SetPoint("RIGHT", row, "RIGHT", -12, 0)
            playerLabel:SetText("|cffd8a657You|r")
            row.playerLabel = playerLabel

            local roleButtons = {}
            for b = 1, 4 do
                local btn = CreateFrame("Button", nil, row, "UIPanelButtonTemplate")
                btn.smallLabel = true
                TB.StyleButton(btn)
                btn:SetWidth(74)
                btn:SetHeight(22)
                btn:SetPoint("LEFT", row, "LEFT", 166 + (b - 1) * 76, 7)
                -- Roles are a choice: outlined, the picked one filled gold.
                btn.flatKind = "mode"
                TB.PaintButton(btn)
                roleButtons[b] = btn
            end
            row.roleButtons = roleButtons

            row:SetScript("OnMouseUp", function(self, button)
                if button and button ~= "LeftButton" then return end
                if not row.partyUnit or row.partyUnit == "player" then return end
                if InCombatLockdown and InCombatLockdown() then
                    if TB.SetStatus then TB.SetStatus("Cannot target from the party list in combat.", "warn") end
                    return
                end
                if TargetUnit then
                    pcall(TargetUnit, row.partyUnit)
                elseif TargetByName and row.partyName then
                    pcall(TargetByName, row.partyName, true)
                end
                if TB.Refresh then TB.Refresh() end
            end)
            row:SetScript("OnEnter", function(self, motion)
                if not row.partyName then return end
                GameTooltip:SetOwner(row, "ANCHOR_RIGHT")
                GameTooltip:SetText(row.partyName)
                local mark = row.ccMark and C.CC_MARK_LABELS and C.CC_MARK_LABELS[row.ccMark]
                if mark then
                    GameTooltip:AddLine("CC mark: " .. mark, 0.9, 0.9, 0.9, 1)
                elseif row.partyUnit ~= "player" then
                    GameTooltip:AddLine("CC mark: not reported", COL.muted[1], COL.muted[2], COL.muted[3])
                end
                if row.partyState then
                    local stateTip = row.partyState == "OOR" and "Out of range" or row.partyState
                    GameTooltip:AddLine(stateTip, COL.muted[1], COL.muted[2], COL.muted[3])
                end
                if row.partyUnit ~= "player" then
                    GameTooltip:AddLine("Click row to target this bot for CC assignment.", COL.muted[1], COL.muted[2], COL.muted[3])
                end
                GameTooltip:Show()
            end)
            row:SetScript("OnLeave", function(self) GameTooltip:Hide() end)

            table.insert(rows, row)
        end
        partyFrame.rows = rows

        partyFrame.summonPartyBtn = TB.UI.CreateButton(partyFrame, "Summon Party", 116, 24, {
            point = "TOPLEFT",
            x = 0,
            y = -348,
            onClick = function(self, button)
                local names = {}
                local count = TB.PartyCount()
                for i = 1, count do
                    local name = UnitName and UnitName("party" .. i)
                    if name then table.insert(names, name) end
                end
                if #names > 0 and TB.QueueRosterBatch then
                    TB.QueueRosterBatch("summon", names)
                elseif TB.SetStatus then
                    TB.SetStatus("No bots in your party to summon.", "muted")
                end
            end,
            tip = "Summon every bot in your party to you. Works out of combat.",
        })

        partyFrame.blessingBtn = TB.UI.CreateButton(partyFrame, "Blessings", 116, 24, {
            point = "TOPLEFT",
            x = 0,
            y = -348,
            onClick = function(self, button) TB.ToggleBlessings() end,
            tip = "Set which blessing each paladin bot gives each class in your group.",
        })
        partyFrame.blessingBtn:Hide()
        partyFrame.summonRaidBtn = TB.UI.CreateButton(partyFrame, "Summon Raid", 116, 24, {
            point = "TOPLEFT",
            x = 0,
            y = -348,
            onClick = function(self, button)
                local names = {}
                local count = TB.RaidCount()
                for i = 1, count do
                    local name = UnitName and UnitName("raid" .. i)
                    if name and TB.GetBotState and TB.GetBotState(name) then table.insert(names, name) end
                end
                if #names > 0 and TB.QueueRosterBatch then
                    TB.QueueRosterBatch("summon", names)
                elseif TB.SetStatus then
                    TB.SetStatus("No bots in your raid to summon.", "muted")
                end
            end,
            tip = "Summon every bot in your raid to you. Works out of combat.",
        })
        partyFrame.summonRaidBtn:Disable()
        TB.SetDisabledReason(partyFrame.summonRaidBtn, "Join a raid to summon the raid.")
        partyFrame.dungeonBtn = TB.UI.CreateButton(partyFrame, "Dungeon", 116, 24, {
            point = "TOPLEFT",
            x = 0,
            y = -348,
            onClick = function(self, button)
                if TB.ToggleDungeonTeleportMenu then TB.ToggleDungeonTeleportMenu(self) end
            end,
            tip = "Teleport you and every bot in your party to a dungeon's meeting stone or entrance. Needs a full group of 5.",
            tipTitle = "Dungeon teleport",
        })
        -- Flag-gated: hidden until the server advertises dungeon-teleport.
        partyFrame.dungeonBtn:Hide()
        partyFrame.dungeonBtn:Disable()
        TB.SetDisabledReason(partyFrame.dungeonBtn, nil)
        return partyFrame
    end

    local function layoutPartyBar(frame)
        if not frame then return end
        local x = 0
        for _, btn in ipairs({ frame.summonPartyBtn, frame.summonRaidBtn, frame.blessingBtn, frame.dungeonBtn }) do
            if btn and ((btn.IsShown and btn:IsShown()) or btn:IsVisible()) then
                btn:ClearAllPoints()
                btn:SetPoint("TOPLEFT", frame, "TOPLEFT", x, -348)
                x = x + (btn.width or 116) + 6
            end
        end
    end
    TB.LayoutPartyBar = function()
        if TB.partyFrame then layoutPartyBar(TB.partyFrame) end
    end

    local partyFrame = CreatePartyView(content)

    local function CreateRaidView(parent)
        local raidFrame = CreateFrame("Frame", nil, parent, BackdropTemplateMixin and "BackdropTemplate" or nil)
        raidFrame:SetPoint("TOPLEFT", parent, "TOPLEFT", 0, 0)
        raidFrame:SetWidth(CONTENT_W)
        raidFrame:SetHeight(CONTENT_H)

        BuildScopeCard(raidFrame, false, "raid")

        local function card(titleText, y, height)
            return TB.UI.CreateCard(raidFrame, titleText, CONTENT_W, height, { y = y, line = true })
        end
        local function button(parent, label, width, x, y, intent, tip)
            local b = TB.UI.CreateButton(parent, label, width, 24, { x = x, y = y, intent = intent, tip = tip })
            b.actionIntent = intent
            return b
        end
        local function note(parent, text, y)
            local fs = parent:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
            fs:SetPoint("TOPLEFT", parent, "TOPLEFT", 8, y)
            fs:SetWidth(CONTENT_W - 16); fs:SetJustifyH("LEFT")
            fs:SetText(text)
            TB.SetTextColor(fs, color("muted"))
            return fs
        end

        local encounters = card("ENCOUNTER HELPERS", -42, 84)
        local raidCol = gridWidth(2, 8)
        raidFrame.tankface = button(encounters, "Tank face away", raidCol, gridX(1, 2, 8), -24, "raid tankface",
            "Target the dragon (Onyxia and other dragons): tank bots turn it away so breath and cleave miss the raid.")
        raidFrame.douse = button(encounters, "Douse runes", raidCol, gridX(2, 2, 8), -24, "raid douse",
            "Molten Core: bots douse the nearby runes with Aqual or Eternal Quintessence (they must carry one).")
        note(encounters, "Bots switch to boss tactics on their own in supported raids; these are the manual extras.", -56)

        local status = card("BOT RAID TACTICS", -134, CONTENT_H - 134 - 4)
        raidFrame.statusButton = button(status, "Check bots", gridWidth(2, 8), gridX(1, 2, 8), -24, nil,
            "List the boss tactics each bot has loaded for this raid.")
        raidFrame.statusButton.actionIntent = "raid status"
        raidFrame.statusButton:SetScript("OnClick", function(self, button)
            if TB.ClearRaidStatus then TB.ClearRaidStatus() end
            TB.SendActionIntent("raid status")
        end)
        local list = status:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
        list:SetPoint("TOPLEFT", status, "TOPLEFT", 10, -54)
        list:SetWidth(CONTENT_W - 20); list:SetJustifyH("LEFT")
        if list.SetJustifyV then list:SetJustifyV("TOP") end
        list:SetText("")
        raidFrame.statusList = list
        return raidFrame
    end

    local raidFrame = CreateRaidView(content)

-- Clickable guild headers mirror the roster ones: the marker shows the
-- active column and direction.
local function paintGuildHeaders(parent)
    local sort = TB.guildSort or { key = "level", dir = -1 }
    for _, btn in ipairs(parent.headerBtns or {}) do
        local fs = btn.headerLabel
        if fs then
            if sort.key == btn.sortKey then
                fs:SetText(string.upper(btn.headerText) .. (sort.dir == 1 and " ^" or " v"))
                TB.SetTextColor(fs, color("gold"))
            else
                fs:SetText(string.upper(btn.headerText))
                TB.SetTextColor(fs, color("faint"))
            end
        end
    end
end

function TB.PaintGuildHeaders()
    if TB.guildFrame and TB.guildFrame.headerBtns then paintGuildHeaders(TB.guildFrame) end
end

    local function CreateGuildView(parent)
        local guildFrame = CreateFrame("Frame", nil, parent, BackdropTemplateMixin and "BackdropTemplate" or nil)
        guildFrame:SetPoint("TOPLEFT", parent, "TOPLEFT", 0, 0)
        guildFrame:SetWidth(CONTENT_W)
        guildFrame:SetHeight(CONTENT_H)

        -- Top search / count row
        local search = CreateFrame("EditBox", "TortoiseBotsManagerGuildSearch", guildFrame, "InputBoxTemplate")
        search:SetWidth(180); search:SetHeight(22)
        search:SetPoint("TOPLEFT", guildFrame, "TOPLEFT", 0, 0)
        search:SetAutoFocus(false)
        search:SetScript("OnEscapePressed", function(self) self:ClearFocus() end)
        search:SetScript("OnEnterPressed", function(self) self:ClearFocus() end)
        search:SetScript("OnTextChanged", function(self, userInput)
            TB.guildFilterText = self:GetText() or ""
            if TB.RefreshGuildView then TB.RefreshGuildView() end
        end)
        guildFrame.searchBox = search
        TB.StyleEditBox(search, "Search guild bots")

        local clear = TB.StyleButton(CreateFrame("Button", nil, guildFrame, "UIPanelButtonTemplate"), "mode")
        clear:SetWidth(48); clear:SetHeight(22)
        clear:SetPoint("LEFT", search, "RIGHT", 6, 0)
        clear:SetText("Clear")
        clear:SetScript("OnClick", function(self, button)
            search:SetText("")
            search:ClearFocus()
            TB.guildFilterText = ""
            if TB.RefreshGuildView then TB.RefreshGuildView() end
        end)

        local count = guildFrame:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
        count:SetPoint("TOPRIGHT", guildFrame, "TOPRIGHT", -2, -5)
        count:SetWidth(260)
        count:SetJustifyH("RIGHT")
        TB.SetTextColor(count, color("muted"))
        guildFrame.countLabel = count

        -- Column headers
        local checkAll = CreateFrame("CheckButton", "TortoiseBotsManagerGuildCheckAll", guildFrame, "UICheckButtonTemplate")
        checkAll:SetWidth(20); checkAll:SetHeight(20)
        checkAll:SetPoint("TOPLEFT", guildFrame, "TOPLEFT", 4, -50)
        TB.StyleCheckButton(checkAll)
        setButtonTooltip(checkAll, "Select or deselect all claimed bots")
        checkAll:SetScript("OnClick", function(self, button)
            local isChecked = self:GetChecked() and true or false
            TB.SelectAllClaimed(isChecked)
        end)
        guildFrame.checkAll = checkAll

        local GUILD_NAME_X, GUILD_NAME_W = 46, 86
        local GUILD_LVL_X, GUILD_LVL_W = 136, 66
        local GUILD_GEAR_X, GUILD_GEAR_W = 206, 54
        local GUILD_STATUS_X, GUILD_STATUS_W = 264, 76
        local GUILD_ROLE_W, GUILD_ORD_W, GUILD_MORE_W = 84, 50, 32
        local GUILD_GAP, GUILD_RIGHT_PAD = 4, 6
        local GUILD_MORE_RIGHT = -GUILD_RIGHT_PAD
        local GUILD_ORD_RIGHT = -(GUILD_RIGHT_PAD + GUILD_MORE_W + GUILD_GAP)
        local GUILD_ROLE_RIGHT = -(GUILD_RIGHT_PAD + GUILD_MORE_W + GUILD_GAP
            + GUILD_ORD_W + GUILD_GAP)
        local function layoutGuildHeaders(rowWidth)
            rowWidth = rowWidth or CONTENT_W
            local roleX = rowWidth + GUILD_ROLE_RIGHT - GUILD_ROLE_W
            local orderX = rowWidth + GUILD_ORD_RIGHT - GUILD_ORD_W
            local xs = {
                name = GUILD_NAME_X, level = GUILD_LVL_X, gear = GUILD_GEAR_X,
                status = GUILD_STATUS_X, role = roleX, order = orderX,
            }
            for _, btn in ipairs(guildFrame.headerBtns or {}) do
                local x = xs[btn.headerKey]
                if x then
                    btn:ClearAllPoints()
                    btn:SetPoint("TOPLEFT", guildFrame, "TOPLEFT", x, -50)
                end
            end
        end
        guildFrame.layoutHeaders = layoutGuildHeaders

        local headers = {
            { key = "name", text = "Name", width = GUILD_NAME_W, x = GUILD_NAME_X, sortKey = "name" },
            { key = "level", text = "Level", width = GUILD_LVL_W, x = GUILD_LVL_X, sortKey = "level" },
            { key = "gear", text = "Gear", width = GUILD_GEAR_W, x = GUILD_GEAR_X, sortKey = nil },
            { key = "status", text = "Status", width = GUILD_STATUS_W, x = GUILD_STATUS_X, sortKey = "status" },
            { key = "role", text = "Role", width = GUILD_ROLE_W,
                x = CONTENT_W + GUILD_ROLE_RIGHT - GUILD_ROLE_W, sortKey = nil, center = true },
            { key = "order", text = "Order", width = GUILD_ORD_W,
                x = CONTENT_W + GUILD_ORD_RIGHT - GUILD_ORD_W, sortKey = nil, center = true },
        }
        guildFrame.headerBtns = {}
        for _, h in ipairs(headers) do
            local btn = CreateFrame("Button", nil, guildFrame, BackdropTemplateMixin and "BackdropTemplate" or nil)
            btn:SetPoint("TOPLEFT", guildFrame, "TOPLEFT", h.x, -50)
            btn:SetWidth(h.width)
            btn:SetHeight(16)
            btn:RegisterForClicks("LeftButtonUp")
            local fs = btn:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
            fs:SetPoint("TOPLEFT", btn, "TOPLEFT", 0, -4)
            fs:SetWidth(h.width)
            fs:SetJustifyH(h.center and "CENTER" or "LEFT")
            btn.headerText = h.text
            btn.headerKey = h.key
            btn.headerLabel = fs
            if h.sortKey then
                btn.sortKey = h.sortKey
                setButtonTooltip(btn, "Sort by " .. string.lower(h.text))
                btn:SetScript("OnClick", function(self, button)
                    if TB.SetGuildSort then TB.SetGuildSort(self.sortKey) end
                end)
            else
                btn:EnableMouse(false)
            end
            table.insert(guildFrame.headerBtns, btn)
        end
        layoutGuildHeaders(CONTENT_W)
        paintGuildHeaders(guildFrame)

        -- Guild bank access bots can reach: rank, bank tabs, gold. Red when
        -- a bank tab is denied or gold is off; grey when the server leaves
        -- ranks alone or no bank is unlocked yet.
        local access = guildFrame:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
        access:SetPoint("TOPLEFT", guildFrame, "TOPLEFT", 2, -31)
        access:SetWidth(CONTENT_W - 88)
        access:SetJustifyH("LEFT")
        TB.SetTextColor(access, color("muted"))
        guildFrame.accessLine = access

        local rankBtn = TB.StyleButton(CreateFrame("Button", nil, guildFrame, "UIPanelButtonTemplate"), "mode")
        rankBtn:SetWidth(72); rankBtn:SetHeight(20)
        rankBtn:SetPoint("TOPRIGHT", guildFrame, "TOPRIGHT", 0, -27)
        rankBtn:SetText("Bot rank")
        setButtonTooltip(rankBtn, "Change the guild rank bots get", "Bots' rank")
        rankBtn:SetScript("OnClick", function(self, button)
            if TB.OpenOrderRankMenu then TB.OpenOrderRankMenu(self) end
        end)
        guildFrame.rankBtn = rankBtn
        local scroll = CreateFrame("ScrollFrame", "TortoiseBotsManagerGuildScroll", guildFrame, "FauxScrollFrameTemplate")
        scroll:SetPoint("TOPLEFT", guildFrame, "TOPLEFT", 0, -70)
        scroll:SetWidth(CONTENT_W - 24)
        scroll:SetHeight(GUILD_ROW_N * GUILD_ROW_H + 4)
        scroll:SetScript("OnVerticalScroll", function(self, offset)
            FauxScrollFrame_OnVerticalScroll(self, offset, GUILD_ROW_H, TB.RefreshGuildView)
        end)
        guildFrame.scroll = scroll

        -- The row tooltip body lives in one function so a late professions
        -- snapshot can redraw the tooltip of the row under the cursor.
        -- The bot's zone from the game's own guild roster (online members
        -- only). A hover asks the client to refresh it; the client throttles.
        local function guildRosterZone(name)
            if not (GetNumGuildMembers and GetGuildRosterInfo) then return nil end
            if GuildRoster then GuildRoster() end
            local want = TB.NormalizeName and TB.NormalizeName(name) or name
            for i = 1, GetNumGuildMembers(true) or 0 do
                local member, _, _, _, _, zone, _, _, online = GetGuildRosterInfo(i)
                if member and (TB.NormalizeName and TB.NormalizeName(member) or member) == want then
                    if online and zone and zone ~= "" then return zone end
                    return nil
                end
            end
            return nil
        end

        function TB.ShowGuildRowTooltip(row)
            local entry = row and row.entry
            if not entry then return end
            TB._guildTipRow = row
            TB._guildTipOwner = row
            GameTooltip:SetOwner(row, "ANCHOR_RIGHT")
            GameTooltip:SetText(entry.name)
            GameTooltip:AddLine("Level " .. entry.level .. " " .. (entry.className or "") .. " · " .. (entry.status or "Unknown"), 1, 1, 1)
            local zone = guildRosterZone(entry.name)
            if zone then GameTooltip:AddLine("Location: " .. zone, 1, 1, 1) end
            -- Row professions from the CLAIMED snapshot ride the row itself;
            -- the cached Professions snapshot stays the fallback (it carries
            -- skill max). A hover never sends a request.
            local profText = TB.ClaimedProfsLine and TB.ClaimedProfsLine(entry) or nil
            if not profText and TB.HasProfessionsCapability and TB.HasProfessionsCapability() and TB.GetProfessions then
                profText = TB.ProfessionTooltipLine and TB.ProfessionTooltipLine(entry.name) or nil
            end
            if profText then
                GameTooltip:AddLine(profText, 1, 1, 1)
            end
            -- The order is one line here; state, steps and difficulty live in
            -- the Orders window.
            local order = TB.GetBotOrder and TB.GetBotOrder(entry.name) or nil
            if order and TB.OrderRowText then
                GameTooltip:AddLine("Order: " .. TB.OrderRowText(order), 1, 1, 1)
            end
            if TB.BuildGuildRowMenu and TB.BuildGuildRowMenu(entry.name, function() end) > 0 then
                GameTooltip:AddLine("Right-click for more actions.", COL.muted[1], COL.muted[2], COL.muted[3])
            end
            GameTooltip:Show()
        end

        -- A late snapshot redraws the tooltip only while it still shows that
        -- bot's row; every other case is left alone.
        function TB.RepaintGuildRowTooltip(bot)
            local row = TB._guildTipRow
            if not row or not row.entry then return end
            if TB.NormalizeName(row.entry.name) ~= bot then return end
            if not row:IsVisible() then return end
            if GameTooltip.IsOwned then
                if not GameTooltip:IsOwned(row) then return end
            elseif TB._guildTipOwner ~= row then
                return
            end
            TB.ShowGuildRowTooltip(row)
        end

        local rows = {}
        for i = 1, GUILD_ROW_N do
            local row = CreateFrame("Frame", nil, guildFrame, BackdropTemplateMixin and "BackdropTemplate" or nil)
            row:SetWidth(CONTENT_W - 24)
            row:SetHeight(GUILD_ROW_H - 2)
            row:SetPoint("TOPLEFT", scroll, "TOPLEFT", 0, -(i - 1) * GUILD_ROW_H)
            TB.ApplySurface(row, "row")
            row:EnableMouse(true)

            -- One line per bot, two while it has an order: who it is on top, its order below; the
            -- buttons sit in a right-hand column, two per line.
            row.accent = row:CreateTexture(nil, "ARTWORK")
            row.accent:SetWidth(2)
            row.accent:SetPoint("TOPLEFT", row, "TOPLEFT", 1, -1)
            row.accent:SetPoint("BOTTOMLEFT", row, "BOTTOMLEFT", 1, 1)
            TB.SetColorTexture(row.accent, COL.accent[1], COL.accent[2], COL.accent[3], 0.95)

            row.check = CreateFrame("CheckButton", nil, row, "UICheckButtonTemplate")
            row.check:SetWidth(20); row.check:SetHeight(20)
            row.check:SetPoint("LEFT", row, "LEFT", 4, 0)
            TB.StyleCheckButton(row.check)
            row.check:SetScript("OnClick", function(self, button)
                local entry = self:GetParent().entry
                if entry then TB.ToggleClaimedSelection(entry.name, self:GetChecked() and true or false) end
            end)

            row.name = row:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
            row.name:SetPoint("LEFT", row, "LEFT", GUILD_NAME_X, 10)
            row.name:SetWidth(GUILD_NAME_W)
            row.name:SetJustifyH("LEFT")

            row.lvlClass = row:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
            row.lvlClass:SetPoint("LEFT", row, "LEFT", GUILD_LVL_X, 10)
            row.lvlClass:SetWidth(GUILD_LVL_W)
            row.lvlClass:SetJustifyH("LEFT")

            row.gearBadge = row:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
            row.gearBadge:SetPoint("LEFT", row, "LEFT", GUILD_GEAR_X, 10)
            row.gearBadge:SetWidth(GUILD_GEAR_W)
            row.gearBadge:SetJustifyH("LEFT")

            row.status = row:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
            row.status:SetPoint("LEFT", row, "LEFT", GUILD_STATUS_X, 10)
            row.status:SetWidth(GUILD_STATUS_W); row.status:SetHeight(12)
            row.status:SetJustifyH("LEFT")

            -- Guild order line: the bot's current order and its progress
            -- (TB.OrderRowText); the Order/Cancel buttons sit at its right.
            row.orderLine = row:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
            row.orderLine:SetPoint("LEFT", row, "LEFT", 46, -11)
            row.orderLine:SetWidth(352)
            row.orderLine:SetJustifyH("LEFT")

            local bagBtn = TB.UI.CreateIconButton(row, 18, {
                point = "LEFT",
                relTo = row,
                relPoint = "LEFT",
                x = 25,
                y = 0,
                icon = "Interface\\Buttons\\Button-Backpack-Up",
                onClick = function(self, button)
                    local entry = self:GetParent().entry
                    if entry and TB.OpenBotPanel then
                        TB.OpenBotPanel(entry.name, serverHasCap("inventory") and "gear" or "behavior")
                    end
                end,
                onEnter = function(self, motion)
                    local entry = self:GetParent().entry
                    local botName = entry and entry.name or "this bot"
                    GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
                    if serverHasCap("inventory") then
                        GameTooltip:SetText("Gear & Bags")
                        GameTooltip:AddLine("Open " .. botName .. "'s gear, bags and paperdoll.", 0.9, 0.9, 0.9, 1)
                    else
                        GameTooltip:SetText("Bot controls")
                        GameTooltip:AddLine("Open " .. botName .. "'s behaviour, spells and errands.", 0.9, 0.9, 0.9, 1)
                    end
                    GameTooltip:Show()
                end,
                onLeave = function(self) GameTooltip:Hide() end,
            })
            row.bagBtn = bagBtn

            -- Combat role picker: guild bots outside the party have no other
            -- place to change role, so the row cycles it here.
            local roleBtn = TB.StyleButton(CreateFrame("Button", nil, row, "UIPanelButtonTemplate"))
            roleBtn.flatKind = "mode"
            roleBtn:SetWidth(GUILD_ROLE_W); roleBtn:SetHeight(18)
            roleBtn:SetPoint("RIGHT", row, "RIGHT", GUILD_ROLE_RIGHT, 10)
            roleBtn:SetText("—")
            roleBtn:SetScript("OnClick", function(self, button)
                local entry = self:GetParent().entry
                if not entry then return end
                local roles = TB.Roles.GetClassRoles(entry.classId) or {}
                if #roles == 0 then return end
                TB.Roles.CycleBotRole(entry.name, entry.classId)
                if TB.RefreshGuildView then TB.RefreshGuildView() end
            end)
            roleBtn:SetScript("OnEnter", function(self, motion)
                local entry = self:GetParent().entry
                if not entry then return end
                GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
                local reason = TB.DisabledReason and TB.DisabledReason(self) or nil
                if reason then
                    GameTooltip:SetText(reason, 1, 0.82, 0)
                    GameTooltip:AddLine("A spec change resets the bot's behaviour switches to the spec's defaults.",
                        0.65, 0.65, 0.65, 1)
                    GameTooltip:Show()
                    return
                end
                local _, current = TB.Roles.GetBotRole(entry.name, entry.classId)
                local curLabel = current and current.label or "Default"
                GameTooltip:SetText("Combat Role: " .. curLabel)
                GameTooltip:AddLine("Click to cycle to the next combat role.", 0.9, 0.9, 0.9, 1)
                GameTooltip:AddLine("A spec change resets the bot's behaviour switches to the spec's defaults.", 0.9, 0.9, 0.9, 1)
                GameTooltip:Show()
            end)
            roleBtn:SetScript("OnLeave", function(self) GameTooltip:Hide() end)
            row.roleBtn = roleBtn

            local ordBtn = TB.StyleButton(CreateFrame("Button", nil, row, "UIPanelButtonTemplate"))
            ordBtn:SetWidth(GUILD_ORD_W); ordBtn:SetHeight(18)
            ordBtn:SetPoint("RIGHT", row, "RIGHT", GUILD_ORD_RIGHT, 10)
            ordBtn:SetText("Order")
            ordBtn:SetScript("OnClick", function(self, button)
                local entry = self:GetParent().entry
                if entry and TB.OpenOrderWindow then TB.OpenOrderWindow(entry.name) end
            end)
            setButtonTooltip(ordBtn, "Open the order window for this bot.", "Order")
            row.ordBtn = ordBtn

            -- The "..." button opens the row's right-click menu for mouse
            -- users; the same actions stay one right-click away on the row.
            local moreBtn = TB.StyleButton(CreateFrame("Button", nil, row, "UIPanelButtonTemplate"))
            moreBtn:SetWidth(GUILD_MORE_W); moreBtn:SetHeight(18)
            moreBtn:SetPoint("RIGHT", row, "RIGHT", GUILD_MORE_RIGHT, 10)
            moreBtn:SetText("...")
            moreBtn:SetScript("OnClick", function(self, button)
                local entry = self:GetParent().entry
                if entry and TB.OpenGuildRowMenu then TB.OpenGuildRowMenu(entry.name) end
            end)
            setButtonTooltip(moreBtn, "Cancel or move this bot's order, or release the bot from the guild. Right-clicking the row opens this menu too.", "Bot menu")
            row.moreBtn = moreBtn

            -- Enchant Meet: the giver's own order row shows it until the
            -- order finishes; the
            -- click sends "order <bot> meet" like the other order commands.
            local meetBtn = TB.StyleButton(CreateFrame("Button", nil, row, "UIPanelButtonTemplate"))
            meetBtn.flatKind = "primary"
            meetBtn:SetWidth(120); meetBtn:SetHeight(18)
            meetBtn:SetPoint("RIGHT", row, "RIGHT", -GUILD_RIGHT_PAD, -11)
            meetBtn:SetText("Meet")
            meetBtn:SetScript("OnClick", function(self, button)
                local entry = self:GetParent().entry
                if entry and TB.SendOrderMeet then TB.SendOrderMeet(entry.name) end
            end)
            setButtonTooltip(meetBtn, "Ask the bot to walk to you for the enchant trade.", "Meet")
            meetBtn.tooltipExtra = function(self)
                local why = self and self.meetWhy or nil
                if why then return why end
                if self and not self.enabled and TB.OrderMeetState and self:GetParent() then
                    local entry = self:GetParent().entry
                    local order = entry and TB.GetBotOrder and TB.GetBotOrder(entry.name) or nil
                    if order then
                        local _, reason = TB.OrderMeetState(order)
                        return reason
                    end
                end
                return nil
            end
            row.meetBtn = meetBtn
            row.lineItems = { { row.name, GUILD_NAME_X }, { row.lvlClass, GUILD_LVL_X },
                { row.gearBadge, GUILD_GEAR_X }, { row.status, GUILD_STATUS_X } }
            row.actionItems = { { row.roleBtn, GUILD_ROLE_RIGHT }, { row.ordBtn, GUILD_ORD_RIGHT },
                { row.moreBtn, GUILD_MORE_RIGHT } }

            local hl = row:CreateTexture(nil, "HIGHLIGHT")
            hl:SetAllPoints(row)
            TB.SetColorTexture(hl, 1, 1, 1, 0.04)

            row:SetScript("OnEnter", function(self, motion) TB.ShowGuildRowTooltip(self) end)
            row:SetScript("OnLeave", function(self)
                TB._guildTipRow = nil
                TB._guildTipOwner = nil
                GameTooltip:Hide()
            end)

            row:SetScript("OnMouseUp", function(self, button)
                if button ~= "RightButton" then return end
                local entry = self.entry
                if entry and TB.OpenGuildRowMenu then TB.OpenGuildRowMenu(entry.name) end
            end)
            table.insert(rows, row)
        end
        guildFrame.rows = rows

        -- Empty state message
        local emptyMsg = guildFrame:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
        emptyMsg:SetPoint("CENTER", guildFrame, "CENTER", 0, -10)
        emptyMsg:SetWidth(420)
        emptyMsg:SetJustifyH("CENTER")
        emptyMsg:SetText("|cffd8a657No Claimed Guild Bots|r\n\n|cffffffffYou can claim autonomous wandering bots in the world as your personal raid roster alt-bots!|r\n\n|cff888888Invite any unguilded bot to your guild using:|r\n|cff4ecb5a/ginvite <BotName>|r\n\n|cff888888Claimed bots preserve the gear you give them, never auto-vendor at 60, and can be inspected, geared, and summoned here.|r")
        guildFrame.emptyMsg = emptyMsg

        -- Bottom Guild Action Bar
        local bar = CreateFrame("Frame", nil, guildFrame, BackdropTemplateMixin and "BackdropTemplate" or nil)
        bar:SetPoint("TOPLEFT", guildFrame, "TOPLEFT", 0, -(70 + GUILD_ROW_N * GUILD_ROW_H + 8))
        bar:SetWidth(CONTENT_W)
        bar:SetHeight(26)

        local selection = bar:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
        selection:SetPoint("LEFT", bar, "LEFT", 2, 0)
        selection:SetWidth(66)
        selection:SetJustifyH("LEFT")
        TB.SetTextColor(selection, color("muted"))
        guildFrame.selectionLabel = selection

        local inviteBtn = TB.StyleButton(CreateFrame("Button", nil, bar, "UIPanelButtonTemplate"))
        inviteBtn:SetWidth(64); inviteBtn:SetHeight(24)
        inviteBtn:SetPoint("LEFT", bar, "LEFT", 70, 0)
        inviteBtn:SetText("Invite")
        setButtonTooltip(inviteBtn, "Invite selected online claimed bots to your party. A full party becomes a raid.")
        inviteBtn:SetScript("OnClick", function(self, button)
            local names = TB.GetEligibleClaimedNames and TB.GetEligibleClaimedNames("invite") or {}
            if #names > 0 then
                if TB.QueueRosterBatch then
                    TB.QueueRosterBatch("invite", names)
                else
                    for _, n in ipairs(names) do TB.SendBotCommand("invite " .. n) end
                end
            elseif TB.SetStatus then
                TB.SetStatus("No eligible selected bots to invite.", "muted")
            end
        end)
        guildFrame.inviteBtn = inviteBtn

        local summonBtn = TB.StyleButton(CreateFrame("Button", nil, bar, "UIPanelButtonTemplate"))
        summonBtn:SetWidth(68); summonBtn:SetHeight(24)
        summonBtn:SetPoint("LEFT", inviteBtn, "RIGHT", 5, 0)
        summonBtn:SetText("Summon")
        setButtonTooltip(summonBtn, "Summon selected online claimed bots to your position")
        summonBtn:SetScript("OnClick", function(self, button)
            local names = TB.GetEligibleClaimedNames and TB.GetEligibleClaimedNames("summon") or {}
            if #names > 0 then
                for _, n in ipairs(names) do TB.SendBotCommand("summon " .. n) end
            elseif TB.SetStatus then
                TB.SetStatus("No eligible selected bots to summon.", "muted")
            end
        end)
        guildFrame.summonBtn = summonBtn

        local syncBtn = TB.StyleButton(CreateFrame("Button", nil, bar, "UIPanelButtonTemplate"))
        syncBtn:SetWidth(64); syncBtn:SetHeight(24)
        syncBtn:SetPoint("LEFT", summonBtn, "RIGHT", 5, 0)
        syncBtn:SetText("Refresh")
        setButtonTooltip(syncBtn, "Refresh claimed guild bots and roster from the server.")
        syncBtn:SetScript("OnClick", function(self, button)
            if TB.PollList then TB.PollList(true) end
        end)
        guildFrame.syncBtn = syncBtn

        local fillBtn = TB.StyleButton(CreateFrame("Button", nil, bar, "UIPanelButtonTemplate"))
        fillBtn:SetWidth(70); fillBtn:SetHeight(24)
        fillBtn:SetPoint("LEFT", syncBtn, "RIGHT", 5, 0)
        fillBtn:SetText("Fill raid")
        setButtonTooltip(fillBtn, "Invite online claimed bots until the raid is full (40). Needs no selection.")
        fillBtn:SetScript("OnClick", function(self, button)
            local names = TB.GetFillRaidNames and TB.GetFillRaidNames() or {}
            if #names > 0 then
                if TB.QueueRosterBatch then
                    TB.QueueRosterBatch("invite", names)
                else
                    for _, n in ipairs(names) do TB.SendBotCommand("invite " .. n) end
                end
            elseif TB.SetStatus then
                TB.SetStatus("No bots to fill the raid.", "muted")
            end
        end)
        guildFrame.fillBtn = fillBtn

        local activeBtn = TB.StyleButton(CreateFrame("Button", nil, bar, "UIPanelButtonTemplate"))
        activeBtn:SetWidth(62); activeBtn:SetHeight(24)
        activeBtn:SetPoint("LEFT", fillBtn, "RIGHT", 5, 0)
        activeBtn:SetText("Orders")
        setButtonTooltip(activeBtn, "See every order the guild bots are working on, and what each one is doing now.\n\n" .. (TB.EXPERIMENTAL_TIP or ""), "Active orders (experimental)")
        activeBtn:SetScript("OnClick", function(self, button)
            if TB.ToggleActiveOrders then
                TB.ToggleActiveOrders()
            elseif TB.Print then
                TB.Print("The Orders window is new: quit the game fully and start it again (/reload does not load new files).")
            end
        end)
        guildFrame.activeBtn = activeBtn

        local orderBtn = TB.StyleButton(CreateFrame("Button", nil, bar, "UIPanelButtonTemplate"))
        orderBtn.flatKind = "primary"
        orderBtn:SetWidth(90); orderBtn:SetHeight(24)
        orderBtn:SetPoint("LEFT", activeBtn, "RIGHT", 5, 0)
        orderBtn:SetText("Guild order")
        setButtonTooltip(orderBtn, "Pick a recipe, see which guild bots know it, then order.\n\n" .. (TB.EXPERIMENTAL_TIP or ""), "Guild order (experimental)")
        orderBtn:SetScript("OnClick", function(self, button)
            if TB.OpenGuildOrderWindow then TB.OpenGuildOrderWindow() end
        end)
        guildFrame.orderBtn = orderBtn
        guildFrame.guildBar = bar
        local function layoutGuildBar()
            local buttons = {}
            for _, b in ipairs({ guildFrame.inviteBtn, guildFrame.summonBtn, guildFrame.syncBtn,
                guildFrame.fillBtn, guildFrame.activeBtn, guildFrame.orderBtn }) do
                if b and ((b.IsShown and b:IsShown()) or b:IsVisible()) then
                    table.insert(buttons, b)
                end
            end
            local available = CONTENT_W - 70
            local baseTotal, gaps = 0, math.max(0, #buttons - 1) * 5
            for _, b in ipairs(buttons) do
                if not b.baseWidth then b.baseWidth = b.width or 60 end
                baseTotal = baseTotal + b.baseWidth
            end
            local extra = available - baseTotal - gaps
            if extra < 0 then extra = 0 end
            local each = #buttons > 0 and math.floor(extra / #buttons) or 0
            local rem = #buttons > 0 and (extra - each * #buttons) or 0
            local prev
            for i, b in ipairs(buttons) do
                b:SetWidth(b.baseWidth + each + (i <= rem and 1 or 0))
                b:ClearAllPoints()
                if prev then
                    b:SetPoint("LEFT", prev, "RIGHT", 5, 0)
                else
                    b:SetPoint("LEFT", bar, "LEFT", 70, 0)
                end
                prev = b
            end
        end
        guildFrame.layoutBar = layoutGuildBar
        layoutGuildBar()
        return guildFrame
    end

    local guildFrame = CreateGuildView(content)
    local armoryFrame = TB.CreateArmoryFrame and TB.CreateArmoryFrame(content) or nil

    local function CreateLogView(parent)
        local logFrame = CreateFrame("Frame", nil, parent, BackdropTemplateMixin and "BackdropTemplate" or nil)
        logFrame:SetPoint("TOPLEFT", parent, "TOPLEFT", 0, 0)
        logFrame:SetWidth(CONTENT_W)
        logFrame:SetHeight(CONTENT_H)

        TB.UI.CreateHeading(logFrame, "Bot activity", "Bot messages and server replies, newest first")

        local clearBtn = TB.StyleButton(CreateFrame("Button", nil, logFrame, "UIPanelButtonTemplate"), "mode")
        clearBtn:SetWidth(60); clearBtn:SetHeight(20)
        clearBtn:SetPoint("TOPRIGHT", logFrame, "TOPRIGHT", 0, 2)
        clearBtn:SetText("Clear")
        setButtonTooltip(clearBtn, "Clear recorded activity history")
        clearBtn:SetScript("OnClick", function(self, button)
            if TB.ClearLogHistory then TB.ClearLogHistory() end
            if TB.RefreshLogView then TB.RefreshLogView() end
            if TB.SetStatus then TB.SetStatus("Activity log cleared.", "ok") end
        end)


        local LOG_ROW_H = 20
        local LOG_ROW_N = 18
        local scroll = CreateFrame("ScrollFrame", "TortoiseBotsManagerLogScroll", logFrame, "FauxScrollFrameTemplate")
        scroll:SetPoint("TOPLEFT", logFrame, "TOPLEFT", 0, -24)
        scroll:SetWidth(CONTENT_W - 24)
        scroll:SetHeight(LOG_ROW_N * LOG_ROW_H + 4)
        scroll:SetScript("OnVerticalScroll", function(self, offset)
            FauxScrollFrame_OnVerticalScroll(self, offset, LOG_ROW_H, TB.RefreshLogView)
        end)
        TB.logScroll = scroll

        local rows = {}
        for i = 1, LOG_ROW_N do
            local row = CreateFrame("Frame", nil, logFrame, BackdropTemplateMixin and "BackdropTemplate" or nil)
            row:SetWidth(CONTENT_W - 24)
            row:SetHeight(LOG_ROW_H)
            row:SetPoint("TOPLEFT", scroll, "TOPLEFT", 0, -(i - 1) * LOG_ROW_H)
            TB.UI.StripeRow(row, i)

            local timeText = row:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
            timeText:SetPoint("TOPLEFT", row, "TOPLEFT", 6, -4)
            timeText:SetWidth(42)
            timeText:SetJustifyH("LEFT")
            TB.SetTextColor(timeText, color("faint"))
            row.timeText = timeText

            local tagText = row:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
            tagText:SetPoint("LEFT", timeText, "RIGHT", 4, 0)
            tagText:SetWidth(32)
            tagText:SetJustifyH("LEFT")
            tagText:SetText("|cffb08a48Bot|r")
            row.tagText = tagText

            local msgText = row:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
            msgText:SetPoint("LEFT", tagText, "RIGHT", 4, 0)
            msgText:SetPoint("RIGHT", row, "RIGHT", -6, 0)
            msgText:SetJustifyH("LEFT")
            msgText:SetHeight(14)
            row.msgText = msgText

            table.insert(rows, row)
        end
        TB.logRows = rows

        local emptyMsg = logFrame:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
        emptyMsg:SetPoint("CENTER", scroll, "CENTER", 0, 0)
        emptyMsg:SetWidth(CONTENT_W - 40)
        emptyMsg:SetJustifyH("CENTER")
        emptyMsg:SetText("No activity yet. Bot messages and server replies land here.")
        TB.SetTextColor(emptyMsg, color("muted"))
        logFrame.emptyMsg = emptyMsg

        return logFrame
    end

    local logFrame = CreateLogView(content)
    local dungeonFrame = TB.CreateRunTab(content)
    local lootFrame = TB.CreateLootTab and TB.CreateLootTab(content) or nil
    local hireFrame = TB.CreateHireTab and TB.CreateHireTab(content) or nil

    function TB.RefreshLogView()
        if not TB.logScroll or not TB.logRows then return end
        local history = TB.GetLogHistory and TB.GetLogHistory() or {}
        local total = #history
        local LOG_ROW_H = 20
        local LOG_ROW_N = 18
        local listW = total <= LOG_ROW_N and CONTENT_W or (CONTENT_W - 24)
        TB.logScroll:SetWidth(listW)
        for _, row in ipairs(TB.logRows) do row:SetWidth(listW) end
        FauxScrollFrame_Update(TB.logScroll, total, LOG_ROW_N, LOG_ROW_H)
        local offset = (FauxScrollFrame_GetOffset and FauxScrollFrame_GetOffset(TB.logScroll)) or 0
        for i = 1, LOG_ROW_N do
            local row = TB.logRows[i]
            local idx = total - (offset + i - 1)
            if idx >= 1 and idx <= total then
                local item = history[idx]
                row.timeText:SetText(item.time or "")
                row.msgText:SetText(item.msg or "")
                row:Show()
            else
                row:Hide()
            end
        end
        if TB.logFrame and TB.logFrame.emptyMsg then
            if total == 0 then TB.logFrame.emptyMsg:Show() else TB.logFrame.emptyMsg:Hide() end
        end
    end

    function TB.RefreshPartyView()
        if not TB.partyFrame or not TB.partyFrame.rows then return end
        local partyCount = TB.PartyCount()
        local units = { "player" }
        for i = 1, partyCount do
            table.insert(units, "party" .. i)
        end

        local dbRoles = (TortoiseBotsDB and TortoiseBotsDB.botRoles) or {}

        for i = 1, 5 do
            local row = TB.partyFrame.rows[i]
            local unit = units[i]
            if unit and (unit == "player" or (UnitExists and UnitExists(unit))) then
                local name = (UnitName and UnitName(unit)) or (unit == "player" and "Player" or ("Party " .. i))
                row.partyUnit = unit
                row.partyName = name
                local level = (UnitLevel and UnitLevel(unit)) or 0
                local lvlText = (level and level > 0 and ("Lvl " .. level)) or "Lvl ??"
                local className, classFileName = (UnitClass and UnitClass(unit)) or "Unknown", "UNKNOWN"
                local classId = (classFileName and TB.C.CLASS_NAME_TO_ID and TB.C.CLASS_NAME_TO_ID[classFileName])
                    or (className and TB.C.CLASS_NAME_TO_ID and TB.C.CLASS_NAME_TO_ID[className])
                if not classId then
                    local entry = (TB.GetRosterEntry and TB.GetRosterEntry(name))
                        or (TB.GetClaimedEntry and TB.GetClaimedEntry(name))
                    classId = entry and entry.classId or nil
                end
                local col = (TB.GetClassColor and TB.GetClassColor(classId)) or COL.gold

                row.nameText:SetText(name)
                row.nameText:SetTextColor(col[1], col[2], col[3])
                TB.SetClassIcon(row.classIcon, classId)
                -- Dead/ghost from the corpse events, drinking from the aura,
                -- range from the interact check. Dead wins over the rest.
                local dead = UnitIsDead and UnitIsDead(unit) and true or false
                local ghost = not dead and UnitIsGhost and UnitIsGhost(unit) and true or false
                local range = true
                if not dead and not ghost and unit ~= "player" and CheckInteractDistance then
                    range = CheckInteractDistance(unit, 4)
                end
                local drinkBuff = nil
                if not dead and not ghost and TB.BuffIcon then
                    for b = 1, 32 do
                        local buff = TB.BuffIcon(unit, b)
                        if not buff then break end
                        if string.find(buff, "Drink") or string.find(buff, "drink") then drinkBuff = buff break end
                    end
                end
                local state = nil
                if dead then state = "Dead"
                elseif ghost then state = "Ghost"
                elseif not range then state = "OOR"
                elseif drinkBuff then state = "Drinking" end
                row.partyState = state
                local hp = (UnitHealth and UnitHealth(unit)) or 0
                local hpMax = (UnitHealthMax and UnitHealthMax(unit)) or 0
                local mp, mpMax = (TB.UnitMana and TB.UnitMana(unit)) or 0, (TB.UnitManaMax and TB.UnitManaMax(unit)) or 0
                local plainHp, plainHpMax = TB.PlainNumber(hp), TB.PlainNumber(hpMax)
                if row.hpBar then
                    row.hpBar:SetMinMaxValues(0, hpMax)
                    row.hpBar:SetValue(hp)
                    if dead or ghost or (plainHp and plainHp <= 0) then
                        row.hpBar:SetStatusBarColor(COL.muted[1], COL.muted[2], COL.muted[3])
                    elseif plainHp and plainHpMax and plainHpMax > 0 and plainHp / plainHpMax < 0.35 then
                        row.hpBar:SetStatusBarColor(COL.red[1], COL.red[2], COL.red[3])
                    else
                        row.hpBar:SetStatusBarColor(COL.green[1], COL.green[2], COL.green[3])
                    end
                end
                if row.manaBar then
                    if (TB.PlainNumber(mpMax) or 1) > 0 then
                        row.manaBar:SetMinMaxValues(0, mpMax)
                        row.manaBar:SetValue(mp)
                        row.manaBar:Show()
                    else
                        row.manaBar:Hide()
                    end
                end
                local movement = unit ~= "player" and TB.MovementLabel and TB.MovementLabel(name) or nil
                row.descText:SetText(lvlText .. (state and (" · " .. state) or (movement and (" · " .. movement) or (" " .. (className or "")))))
                if unit ~= "player" and TB.GetBotState and TB.GetBotState(name) then
                    row.bagButton:Show()
                else
                    row.bagButton:Hide()
                end
                if unit ~= "player" then
                    row.summonButton:Show()
                else
                    row.summonButton:Hide()
                end
                TB.SetColorTexture(row.accent, col[1], col[2], col[3], 0.95)
                local targeted = false
                if UnitExists and UnitExists("target") and UnitName then
                    local targetName = UnitName("target")
                    if TB.PlainString then targetName = TB.PlainString(targetName) end
                    targeted = targetName and targetName == name or false
                end
                if targeted then
                    local sel, selEdge = TB.Theme("rowSel"), TB.Theme("rowSelEdge")
                    row:SetBackdropColor(sel[1], sel[2], sel[3], sel[4])
                    row:SetBackdropBorderColor(selEdge[1], selEdge[2], selEdge[3], selEdge[4])
                elseif unit == "player" then
                    row:SetBackdropColor(0.10, 0.09, 0.07, 0.96)
                else
                    local rc = TB.Theme("row")
                    row:SetBackdropColor(rc[1], rc[2], rc[3], rc[4])
                end

                local ccMark = unit ~= "player" and TB.GetCcAssignment and TB.GetCcAssignment(name) or nil
                row.ccMark = ccMark
                local ccIconId = ccMark and C.CC_MARK_ICONS and C.CC_MARK_ICONS[ccMark]
                if ccIconId then
                    row.ccIcon:SetTexture("Interface\\TargetingFrame\\UI-RaidTargetingIcon_" .. ccIconId)
                    row.ccIcon:Show()
                else
                    row.ccIcon:Hide()
                end

                local isPlayer = unit == "player"
                if isPlayer then
                    row.playerLabel:Show()
                else
                    row.playerLabel:Hide()
                end

                local roles = isPlayer and TB.Roles.PLAYER_ROLES or TB.Roles.GetClassRoles(classId)
                local currentRole
                if isPlayer then
                    currentRole = TB.Roles.GetPlayerRole()
                else
                    currentRole = TB.Roles.GetBotRole(name, classId)
                end
                -- One segmented control: buttons 2px apart, four-role rows
                -- narrower so the CC mark column on the right stays free.
                local roleCount = #roles
                local roleWidth = roleCount >= 4 and 60 or 78
                local roleStep = roleWidth + 2

                for b = 1, 4 do
                    local btn = row.roleButtons[b]
                    local role = roles[b]
                    btn:ClearAllPoints()
                    btn:SetWidth(roleWidth)
                    btn:SetPoint("LEFT", row, "LEFT", 166 + (b - 1) * roleStep, 7)
                    if role then
                        local isSelected = currentRole == role.id
                        local shown = TB.Roles.ShortLabel and TB.Roles.ShortLabel(role.label) or role.label
                        if isSelected then
                            btn:SetText("|cffffffff" .. shown .. "|r")
                        else
                            btn:SetText("|cff9a978f" .. shown .. "|r")
                        end
                        TB.SetButtonActive(btn, isSelected)

                        local capturedRole = role
                        local capturedName = name
                        local playerRoleToken = TB.Roles.GetPlayerRoleToken(capturedRole.id)
                        btn:SetScript("OnClick", function(self, button)
                            if isPlayer then
                                TB.Roles.SetPlayerRole(capturedRole)
                            else
                                TB.Roles.SetBotRole(capturedName, capturedRole, classId)
                            end
                            TB.RefreshPartyView()
                        end)

                        if isPlayer then
                            setButtonTooltip(btn, "Tell your bots you play as " .. capturedRole.label ..
                                " (bots use " .. playerRoleToken .. "). Your own spec does not change.")
                        else
                            setButtonTooltip(btn, "Set " .. capturedName .. " to " .. capturedRole.label ..
                                ". The server rebuilds the bot's kit: its behaviour switches go back to the spec's defaults.")
                        end
                        local roleTarget = isPlayer and "self"
                            or (TB.NormalizeName(capturedName) or capturedName)
                        local sentToken = TB.Roles.GetSentRoleToken
                            and TB.Roles.GetSentRoleToken(isPlayer and "self" or capturedName, capturedRole)
                        btn.feedbackKey = sentToken
                            and ("role:" .. roleTarget .. ":" .. string.lower(sentToken))
                            or ("role:" .. roleTarget)
                        if TB.Forever then
                            local roleCmd = "role " .. (isPlayer and "self" or capturedName) .. " " .. playerRoleToken
                            TB.Forever.GateControl(btn, roleCmd)
                        end
                        if TB.SetButtonFeedback and TB.ActionFeedbackState then
                            TB.SetButtonFeedback(btn, TB.ActionFeedbackState(btn.feedbackKey))
                        end
                        btn:Show()
                    else
                        btn:Hide()
                    end
                end

                row:Show()
            else
                row:Hide()
                row.partyUnit = nil
                row.partyName = nil
                row.ccMark = nil
                row.partyState = nil
                row.ccIcon:Hide()
                row.bagButton:Hide()
            end
        end

        if partyCount == 0 then
            TB.partyFrame.emptyMsg:Show()
            if TB.partyFrame.inviteButton then TB.partyFrame.inviteButton:Show() end
        else
            TB.partyFrame.emptyMsg:Hide()
            if TB.partyFrame.inviteButton then TB.partyFrame.inviteButton:Hide() end
        end
        if TB.partyFrame.summonPartyBtn then
            local btn = TB.partyFrame.summonPartyBtn
            if partyCount > 0 then
                btn:Enable()
                TB.SetDisabledReason(btn, nil)
            else
                btn:Disable()
                TB.SetDisabledReason(btn, "No bots in your party.")
            end
        end
        if TB.partyFrame.summonRaidBtn then
            local btn = TB.partyFrame.summonRaidBtn
            btn:Show()
            if (TB.RaidCount and TB.RaidCount() or 0) > 0 then
                btn:Enable()
                TB.SetDisabledReason(btn, nil)
            else
                btn:Disable()
                TB.SetDisabledReason(btn, "Join a raid to summon the raid.")
            end
        end
        if TB.UpdateBlessingButton then TB.UpdateBlessingButton() end
        if TB.UpdateDungeonTeleportButton then TB.UpdateDungeonTeleportButton() end
        if TB.LayoutPartyBar then TB.LayoutPartyBar() end
    end

    function TB.RefreshGuildView()
        if not TB.guildFrame or not TB.guildFrame.rows then return end
        local frame = TB.guildFrame
        if frame.headerBtns then paintGuildHeaders(frame) end
        local allBots = TB.GetClaimedBots and TB.GetClaimedBots(TB.guildFilterText) or {}
        local total = #allBots
        local onlineCount = 0
        local lockedCount = 0
        local altCount = 0
        for _, b in ipairs(allBots) do
            if b.online then onlineCount = onlineCount + 1 end
            if b.alt then altCount = altCount + 1
            elseif b.gearLocked then lockedCount = lockedCount + 1 end
        end

        if frame.countLabel then
            local altText = altCount > 0 and (", |cff42a5f5" .. altCount .. " alts|r") or ""
            frame.countLabel:SetText("Claimed: " .. (total - altCount) .. altText .. "  (|cff4ecb5a" .. onlineCount
                .. " online|r, |cffffd200" .. lockedCount .. " locked|r)")
        end

        if frame.accessLine then
            local orderCap = TB.HasOrderCapability and TB.HasOrderCapability() or false
            local accessText = orderCap and TB.OrderAccessText and TB.OrderAccessText() or nil
            if orderCap and accessText then
                frame.accessLine:SetText(accessText.text)
                if accessText.bad then frame.accessLine:SetTextColor(1, 0.34, 0.28)
                else frame.accessLine:SetTextColor(0.62, 0.60, 0.56) end
                frame.accessLine:Show()
            elseif orderCap then
                frame.accessLine:SetText("Bank access: waiting for the server...")
                frame.accessLine:SetTextColor(0.62, 0.60, 0.56)
                frame.accessLine:Show()
            else
                frame.accessLine:Hide()
            end
        end
        if frame.rankBtn then
            local orderCap = TB.HasOrderCapability and TB.HasOrderCapability() or false
            local access = orderCap and TB.GetOrderAccess and TB.GetOrderAccess() or nil
            local mayOrder = orderCap and TB.CanGiveOrders and TB.CanGiveOrders() or false
            if orderCap then
                frame.rankBtn:Show()
                if access and access.canSetRank and access.rankIndex and mayOrder then
                    frame.rankBtn:Enable()
                    TB.SetDisabledReason(frame.rankBtn, nil)
                else
                    frame.rankBtn:Disable()
                    local why
                    if not mayOrder then why = "Needs guild officer-note permission."
                    elseif not access then why = "Waiting for the server..."
                    elseif not access.canSetRank then why = "You cannot change the bots' guild rank."
                    elseif not access.rankIndex then why = "No bot rank is set." end
                    TB.SetDisabledReason(frame.rankBtn, why)
                end
            else
                frame.rankBtn:Hide()
                frame.rankBtn:Disable()
                TB.SetDisabledReason(frame.rankBtn, nil)
            end
        end

        if total == 0 then
            if frame.emptyMsg then frame.emptyMsg:Show() end
            if frame.scroll then frame.scroll:Hide() end
            if frame.guildBar then frame.guildBar:Hide() end
            for _, row in ipairs(frame.rows) do row:Hide() end
            return
        end

        if frame.emptyMsg then frame.emptyMsg:Hide() end
        if frame.scroll then frame.scroll:Show() end
        if frame.guildBar then frame.guildBar:Show() end

        local listW = total <= GUILD_ROW_N and CONTENT_W or (CONTENT_W - 24)
        if frame.scroll then frame.scroll:SetWidth(listW) end
        if frame.layoutHeaders then frame.layoutHeaders(listW) end
        FauxScrollFrame_Update(frame.scroll, total, GUILD_ROW_N, GUILD_ROW_H)
        local offset = (FauxScrollFrame_GetOffset and FauxScrollFrame_GetOffset(frame.scroll)) or 0

        local allSelected = total > 0
        for i = 1, 6 do
            local row = frame.rows[i]
            local idx = offset + i
            if idx <= total then
                local entry = allBots[idx]
                row.entry = entry
                row.claimedName = entry.name
                row:SetWidth(listW)
                if row.orderLine then row.orderLine:SetWidth(math.max(160, listW - 176)) end
                local isSelected = TB.IsClaimedSelected and TB.IsClaimedSelected(entry.name) or false
                if not isSelected then allSelected = false end
                row.check:SetChecked(isSelected)

                local classColor = (TB.GetClassColor and TB.GetClassColor(entry.classId)) or COL.gold
                row.name:SetText(entry.name)
                row.name:SetTextColor(classColor[1], classColor[2], classColor[3])
                TB.SetColorTexture(row.accent, classColor[1], classColor[2], classColor[3], entry.online and 0.95 or 0.45)
                if isSelected then
                    local sel, selEdge = TB.Theme("rowSel"), TB.Theme("rowSelEdge")
                    row:SetBackdropColor(sel[1], sel[2], sel[3], sel[4])
                    row:SetBackdropBorderColor(selEdge[1], selEdge[2], selEdge[3], selEdge[4])
                else
                    local rc, re = TB.Theme("row"), TB.Theme("rowEdge")
                    row:SetBackdropColor(rc[1], rc[2], rc[3], rc[4])
                    row:SetBackdropBorderColor(re[1], re[2], re[3], re[4])
                end

                local className = TB.GetClassName and TB.GetClassName(entry.classId, entry.serverClassName, entry.name) or entry.className or ""
                row.lvlClass:SetText(entry.level .. " " .. className)
                if entry.alt then
                    row.gearBadge:SetText("|cff42a5f5Your alt|r")
                elseif entry.gearLocked then
                    row.gearBadge:SetText("|cffffd200Locked|r")
                else
                    row.gearBadge:SetText("|cff4ecb5aLeveling|r")
                end

                local statusColor = entry.online and "|cff4ecb5a" or "|cff757575"
                local statusStr = entry.status or (entry.online and "Online" or "Offline")
                statusStr = string.upper(string.sub(statusStr, 1, 1)) .. string.sub(statusStr, 2)
                if entry.group then statusColor, statusStr = "|cff42a5f5", "Group" end
                row.status:SetText(statusColor .. (entry.online and "● " or "○ ") .. statusStr .. "|r")

                -- Guild order line: hidden with no capability, greyed with no
                -- officer-note right (TB.CanGiveOrders), else order + buttons.
                -- Sub-order rows indent under their parent and show a Move
                -- button to hand them to another guild bot.
                local orderCap = TB.HasOrderCapability and TB.HasOrderCapability() or false
                local order = orderCap and TB.GetBotOrder and TB.GetBotOrder(entry.name) or nil
                local mayOrder = orderCap and TB.CanGiveOrders and TB.CanGiveOrders() or false
                -- No order: one centred line. An order adds its progress line
                -- below and lifts the rest of the row to make room.
                local hasOrderLine = orderCap and order and TB.OrderRowText and true or false
                local lineY = hasOrderLine and 10 or 0
                if row.lineItems and row.lineY ~= lineY then
                    row.lineY = lineY
                    for _, item in ipairs(row.lineItems) do
                        item[1]:ClearAllPoints()
                        item[1]:SetPoint("LEFT", row, "LEFT", item[2], lineY)
                    end
                    for _, item in ipairs(row.actionItems or {}) do
                        item[1]:ClearAllPoints()
                        item[1]:SetPoint("RIGHT", row, "RIGHT", item[2], lineY)
                    end
                end
                if row.orderLine then
                    if hasOrderLine then
                        local working = string.lower(order.state or "") == "working"
                        row.orderLine:SetText(working and ("Working on guild order - " .. TB.OrderItemLink(order) .. " " .. TB.OrderProgress(order)) or TB.OrderRowText(order, true))
                        row.orderLine:Show()
                    else
                        row.orderLine:Hide()
                    end
                end
                if row.ordBtn then
                    if orderCap then
                        row.ordBtn:Show()
                        if mayOrder then
                            row.ordBtn:Enable()
                            TB.SetDisabledReason(row.ordBtn, nil)
                        else
                            row.ordBtn:Disable()
                            TB.SetDisabledReason(row.ordBtn, "Needs guild officer-note permission.")
                        end
                    else
                        row.ordBtn:Hide()
                        row.ordBtn:Disable()
                        TB.SetDisabledReason(row.ordBtn, nil)
                    end
                end
                if row.moreBtn then
                    if TB.BuildGuildRowMenu and TB.BuildGuildRowMenu(entry.name, function() end) > 1 then
                        row.moreBtn:Show()
                        if orderCap and order and not mayOrder then
                            row.moreBtn:Disable()
                            TB.SetDisabledReason(row.moreBtn, "Needs guild officer-note permission.")
                        else
                            row.moreBtn:Enable()
                            TB.SetDisabledReason(row.moreBtn, nil)
                        end
                    else
                        row.moreBtn:Hide()
                        row.moreBtn:Disable()
                        TB.SetDisabledReason(row.moreBtn, nil)
                    end
                end
                local showMeet = orderCap and order and TB.OrderNeedsMeet
                    and TB.OrderNeedsMeet(order) or false
                local meetOk, meetWhy = false, nil
                if showMeet and TB.OrderMeetState then
                    meetOk, meetWhy = TB.OrderMeetState(order)
                end
                if row.meetBtn then
                    if showMeet then
                        row.meetBtn:Show()
                        if mayOrder and meetOk then
                            row.meetBtn:Enable()
                            TB.SetDisabledReason(row.meetBtn, nil)
                        else
                            row.meetBtn:Disable()
                            TB.SetDisabledReason(row.meetBtn, (not mayOrder)
                                and "Needs guild officer-note permission." or meetWhy)
                        end
                        row.meetBtn.meetWhy = meetWhy
                    else
                        row.meetBtn:Hide()
                        TB.SetDisabledReason(row.meetBtn, nil)
                    end
                end

                -- Role button label: empty roles read as an em dash, never "Role".
                local classRoles = TB.Roles.GetClassRoles(entry.classId) or {}
                local _, currentRole = TB.Roles.GetBotRole(entry.name, entry.classId)
                local roleLabel = currentRole and (TB.Roles.ShortLabel and TB.Roles.ShortLabel(currentRole.label) or currentRole.label) or "—"
                row.roleBtn:SetText(roleLabel)
                local roleTarget = TB.NormalizeName(entry.name) or entry.name
                local sentToken = currentRole and TB.Roles.GetSentRoleToken
                    and TB.Roles.GetSentRoleToken(entry.name, currentRole) or nil
                if currentRole then
                    row.roleBtn.feedbackKey = sentToken
                        and ("role:" .. roleTarget .. ":" .. string.lower(sentToken))
                        or ("role:" .. roleTarget)
                else
                    row.roleBtn.feedbackKey = nil
                end
                if TB.Forever and TB.Forever.GateControl then
                    TB.Forever.GateControl(row.roleBtn, "role " .. entry.name .. " tank")
                end
                if #classRoles == 0 then
                    row.roleBtn:Disable()
                    TB.SetDisabledReason(row.roleBtn, "No combat roles for this class.")
                elseif not row.roleBtn._foreverMarked then
                    row.roleBtn:Enable()
                    TB.SetDisabledReason(row.roleBtn, nil)
                else
                    TB.SetDisabledReason(row.roleBtn, nil)
                end
                if TB.SetButtonFeedback and TB.ActionFeedbackState then
                    TB.SetButtonFeedback(row.roleBtn, row.roleBtn.feedbackKey
                        and TB.ActionFeedbackState(row.roleBtn.feedbackKey) or nil)
                end
                if row.bagBtn then row.bagBtn:Show() end

                row:Show()
            else
                row:Hide()
            end
        end

        if frame.checkAll then
            frame.checkAll:SetChecked(allSelected)
        end

        local selCount = TB.GetClaimedSelectionCount and TB.GetClaimedSelectionCount() or 0
        if frame.selectionLabel then
            frame.selectionLabel:SetText(selCount .. " selected")
        end
        if frame.inviteBtn then
            if selCount > 0 then
                frame.inviteBtn:Enable()
                TB.SetDisabledReason(frame.inviteBtn, nil)
            else
                frame.inviteBtn:Disable()
                local eligible = TB.GetEligibleClaimedNames and TB.GetEligibleClaimedNames("invite") or {}
                TB.SetDisabledReason(frame.inviteBtn, #eligible > 0 and "Select a guild bot first." or "No online bot is ready to invite.")
            end
        end
        if frame.summonBtn then
            if selCount > 0 then
                frame.summonBtn:Enable()
                TB.SetDisabledReason(frame.summonBtn, nil)
            else
                frame.summonBtn:Disable()
                TB.SetDisabledReason(frame.summonBtn, "Select a guild bot first.")
            end
        end
        if frame.fillBtn then
            local fillable = TB.GetFillRaidNames and TB.GetFillRaidNames() or {}
            if #fillable > 0 then
                frame.fillBtn:Enable()
                TB.SetDisabledReason(frame.fillBtn, nil)
            else
                frame.fillBtn:Disable()
                TB.SetDisabledReason(frame.fillBtn, "No online bot needs an invite.")
            end
        end
        if frame.activeBtn then
            local orderCap = TB.HasOrderCapability and TB.HasOrderCapability() or false
            if orderCap then frame.activeBtn:Show() else frame.activeBtn:Hide() end
        end
        if frame.orderBtn then
            local orderCap = TB.HasOrderCapability and TB.HasOrderCapability() or false
            local mayOrder = orderCap and TB.CanGiveOrders and TB.CanGiveOrders() or false
            if orderCap then
                frame.orderBtn:Show()
                if mayOrder then
                    frame.orderBtn:Enable()
                    TB.SetDisabledReason(frame.orderBtn, nil)
                else
                    frame.orderBtn:Disable()
                    TB.SetDisabledReason(frame.orderBtn, "Needs guild officer-note permission.")
                end
            else
                frame.orderBtn:Hide()
                frame.orderBtn:Disable()
                TB.SetDisabledReason(frame.orderBtn, nil)
            end
        end
        if frame.layoutBar then frame.layoutBar() end
    end

    local tabs = {
        { name = "actions", tab = tabActions, frame = actionsFrame },
        { name = "camp",    tab = tabCamp,    frame = campFrame },
        { name = "party",   tab = tabParty,   frame = partyFrame },
        { name = "hire",    tab = tabHire,    frame = hireFrame },
        { name = "guild",   tab = tabGuild,   frame = guildFrame },
        { name = "armory",  tab = tabArmory,  frame = armoryFrame },
        { name = "roster",  tab = tabRoster,  frame = rosterFrame },
        { name = "raid",    tab = tabRaid,    frame = raidFrame },
        { name = "dungeon", tab = tabDungeon, frame = dungeonFrame },
        { name = "loot",    tab = tabLoot,    frame = lootFrame },
        { name = "log",     tab = tabLog,     frame = logFrame },
    }
    local tabByName = {}
    for _, t in ipairs(tabs) do
        tabByName[t.name] = t
    end

    local function inRaid()
        return (TB.RaidCount()) > 0
    end

    -- Flag-gated tabs are hidden and listed in the Server features panel.
    local function tabShown(name)
        if name == "dungeon" then return serverHasCap("dungeon-run") end
        if name == "loot" then return serverHasCap("loot-log") end
        -- The Armory tab exists only while the server answers its snapshot.
        if name == "armory" then return armoryFrame ~= nil and serverHasCap("armory") end
        if name == "hire" then
            if TB.HasHiringTabCapability then return TB.HasHiringTabCapability() end
            return serverHasCap("hiring") or serverHasCap("hire-anywhere")
        end
        return true
    end

    -- Context-gated tabs stay visible; they are disabled with an explanation
    -- when the player's situation does not allow them.
    local function tabAvailable(name)
        if name == "raid" then return inRaid() end
        return true
    end

    -- Stack visible sections and nav buttons vertically inside the left rail;
    -- sections with zero visible destinations collapse cleanly.
    local function layoutTabs()
        local collapsed = navCollapsed
        local activeName = TortoiseBotsDB and TortoiseBotsDB.activeTab
        local y = -2
        for _, section in ipairs(navSections) do
            local visible = {}
            for _, itemName in ipairs(section.items) do
                local t = tabByName[itemName]
                if t and tabShown(t.name) then
                    table.insert(visible, t)
                elseif t then
                    t.tab:Hide()
                end
            end
            if #visible > 0 then
                if collapsed then
                    section.header:Hide()
                else
                    section.header:ClearAllPoints()
                    section.header:SetPoint("TOPLEFT", navBar, "TOPLEFT", 6, y)
                    section.header:Show()
                    y = y - 14
                end
                for _, t in ipairs(visible) do
                    t.tab:ClearAllPoints()
                    t.tab:SetPoint("TOPLEFT", navBar, "TOPLEFT", collapsed and 4 or 0, y)
                    t.tab:SetWidth(collapsed and (NAV_COLLAPSED_W - 8) or (NAV_W - 8))
                    if t.tab.navLabel then
                        if collapsed then t.tab.navLabel:Hide() else t.tab.navLabel:Show() end
                    end
                    local avail = tabAvailable(t.name)
                    local reason = nil
                    if t.name == "raid" and not avail then
                        reason = "Join a raid to use the Raid tab."
                    end
                    local isActive = t.name == activeName and avail
                    if isActive then
                        t.tab.contextReason = nil
                        t.tab.contextDisabled = false
                        if TB.SetDisabledReason then TB.SetDisabledReason(t.tab, nil) end
                        t.tab:Disable()
                        if TB.SetButtonActive then TB.SetButtonActive(t.tab, true) end
                    else
                        t.tab.contextReason = reason
                        t.tab.contextDisabled = not avail
                        if TB.SetDisabledReason then TB.SetDisabledReason(t.tab, reason) end
                        if avail then t.tab:Enable() else t.tab:Disable() end
                    end
                    t.tab:Show()
                    y = y - NAV_ROW_H
                end
                y = y - 6
            else
                section.header:Hide()
            end
        end
    end

    local function applyNavState()
        local railW = navCollapsed and NAV_COLLAPSED_W or NAV_W
        local mainW = W - (NAV_W - railW)
        navBar:SetWidth(railW)
        if main.SetWidth then main:SetWidth(mainW) end
        if TB.versionLine and TB.versionLine.SetWidth then
            TB.versionLine:SetWidth(mainW - PAD * 2 - 210)
        end
        if TB.statusText and TB.statusText.SetWidth then
            TB.statusText:SetWidth(mainW - PAD * 2 - 20 - 80)
        end
        navToggle:ClearAllPoints()
        navToggle:SetPoint("BOTTOMLEFT", navBar, "BOTTOMLEFT", 4, 4)
        navToggle:SetWidth(navCollapsed and (NAV_COLLAPSED_W - 8) or 24)
        navToggle:SetText(navCollapsed and ">" or "<")
        if navLine and navLine.SetWidth then navLine:SetWidth(1) end
        layoutTabs()
    end

    local function showTab(name)
        if not tabShown(name) or not tabAvailable(name) then name = "actions" end
        local known = false
        for _, t in ipairs(tabs) do
            if t.name == name then known = true end
        end
        if not known then name = "actions" end
        layoutTabs()
        for _, t in ipairs(tabs) do
            if t.name == name then
                t.frame:Show()
                t.tab.contextDisabled = false
                if TB.SetButtonActive then TB.SetButtonActive(t.tab, true) end
                t.tab:Disable()
            else
                t.frame:Hide()
                t.tab.contextDisabled = not tabAvailable(t.name)
                if TB.SetButtonActive then TB.SetButtonActive(t.tab, false) end
                if tabAvailable(t.name) then t.tab:Enable() else t.tab:Disable() end
            end
        end
        if name == "roster" then
            TB.Refresh()
            if not TB.HasRosterSnapshot or not TB.HasRosterSnapshot() then
                TB.PollList(true)
            end
        elseif name == "guild" then
            if TB.RefreshGuildView then TB.RefreshGuildView() end
            if not TB.claimedSnapshotReady then
                TB.PollList(true)
            end
            if TB.RequestOrderList then TB.RequestOrderList() end
        elseif name == "party" then
            if TB.RefreshPartyView then TB.RefreshPartyView() end
        elseif name == "armory" then
            if TB.RefreshArmoryView then TB.RefreshArmoryView() end
            if TB.RequestArmory then TB.RequestArmory() end
        elseif name == "hire" then
            if TB.RefreshHireTab then TB.RefreshHireTab() end
        elseif name == "log" then
            if TB.RefreshLogView then TB.RefreshLogView() end
        elseif name == "loot" then
            if TB.NoteLootViewOpened then TB.NoteLootViewOpened() end
            if TB.RefreshLootView then TB.RefreshLootView() end
        elseif name == "raid" then
            if TB.RefreshRaidView then TB.RefreshRaidView() end
        elseif name == "dungeon" then
            if TB.RefreshRunTab then TB.RefreshRunTab() end
        else
            TB.Refresh()
        end
        TortoiseBotsDB.activeTab = name
    end

    TB.SetNavCollapsed = function(collapsed)
        navCollapsed = collapsed and true or false
        TortoiseBotsDB = TortoiseBotsDB or {}
        TortoiseBotsDB.navCollapsed = navCollapsed
        applyNavState()
    end
    TB.GetNavCollapsed = function() return navCollapsed end

    applyNavState()
    local initial = (TortoiseBotsDB and TortoiseBotsDB.activeTab) or "actions"
    showTab(initial)
    for _, t in ipairs(tabs) do
        local tabName = t.name
        t.tab:SetScript("OnClick", function(self, button) showTab(tabName) end)
    end

    -- The Raid tab stays visible and is disabled (with an explanation) while
    -- outside a raid. The server's dungeon-run, loot-log, hiring and armory
    -- capabilities hide and show their tabs instead.
    TB.UpdateRaidTab = function()
        local current = TortoiseBotsDB and TortoiseBotsDB.activeTab
        if current and (not tabShown(current) or (current == "raid" and not inRaid())) then
            showTab("actions")
        else
            layoutTabs()
        end
        if current then
            -- Keep the active tab's open state after layoutTabs.
            local active = nil
            for _, t in ipairs(tabs) do
                if t.name == current and tabShown(current) and tabAvailable(current) then active = t end
            end
            if active then
                active.tab.contextDisabled = false
                active.tab:Disable()
                if TB.SetButtonActive then TB.SetButtonActive(active.tab, true) end
            end
        end
    end

    TB.ShowTab = showTab
    TB.tabActions, TB.tabParty, TB.tabRoster, TB.tabLog = tabActions, tabParty, tabRoster, tabLog
    TB.tabDungeon, TB.dungeonFrame = tabDungeon, dungeonFrame
    TB.tabLoot, TB.lootFrame = tabLoot, lootFrame
    TB.tabHire, TB.hireFrame = tabHire, hireFrame
    TB.tabGuild, TB.guildFrame = tabGuild, guildFrame
    TB.tabArmory, TB.armoryFrame = tabArmory, armoryFrame
    TB.tabRaid, TB.raidFrame = tabRaid, raidFrame
    TB.tabCamp = tabCamp
    TB.actionsFrame, TB.partyFrame, TB.rosterFrame, TB.logFrame = actionsFrame, partyFrame, rosterFrame, logFrame

    local targetWatcher = CreateFrame("Frame", "TortoiseBotsManagerTargetWatcher", nil, BackdropTemplateMixin and "BackdropTemplate" or nil)
    targetWatcher:RegisterEvent("PLAYER_TARGET_CHANGED")
    TB.RegisterGroupEvents(targetWatcher)
    targetWatcher:RegisterEvent("UNIT_HEALTH")
    -- UNIT_MANA is the 1.12 name; the modern client knows only UNIT_POWER_UPDATE.
    pcall(targetWatcher.RegisterEvent, targetWatcher, "UNIT_MANA")
    pcall(targetWatcher.RegisterEvent, targetWatcher, "UNIT_POWER_UPDATE")
    targetWatcher:RegisterEvent("UNIT_AURA")
    targetWatcher:SetScript("OnEvent", function(self, event, ...)
local arg1 = ...
        if event == "UNIT_HEALTH" or event == "UNIT_MANA" or event == "UNIT_POWER_UPDATE" or event == "UNIT_AURA" then
            -- Party vitals and auras (dead, drinking) live on the Party tab.
            if arg1 and (string.find(arg1, "^party") or arg1 == "player")
                and TB.partyFrame and TB.partyFrame:IsVisible() and TB.RefreshPartyView then
                TB.RefreshPartyView()
            end
            if event == "UNIT_HEALTH" then
                -- Only party deaths/resurrections matter (Release/Corpse run).
                if arg1 and string.find(arg1, "^party") and TB.RefreshDeathButton then TB.RefreshDeathButton() end
            end
            return
        end
        if TB.GROUP_EVENTS[event] and TB.UpdateRaidTab then
            TB.UpdateRaidTab()
        end
        -- The Marks panel assigns by explicit bot name, so targeting no
        -- longer affects it: refresh owners instead of hiding it.
        if TB.ccMenu and TB.ccMenu:IsVisible() and TB.ccMenu.Update then TB.ccMenu:Update() end
        TB.Refresh()
    end)
    main:Hide()
    TB.frame = main
    TB.uiReady = true
    if TB.RefreshForeverGating then TB.RefreshForeverGating() end
    if TB.InitTargetButton then TB.InitTargetButton() end
    -- Mini mode survives a reload: the login events fire before InitUI on
    -- first load, so restore the bar view here as well.
    if TB.GetMode and TB.GetMode() == "mini" and TB.SetMode then
        TB.SetMode("mini")
    end
end

function TB.SetStatus(msg, kind)
    if not TB.statusText then return end
    msg = msg or ""
    if string.len(msg) > 120 then msg = string.sub(msg, 1, 120) .. "…" end
    local c = color("muted")
    local dot = "|cff757575○|r"
    if kind == "ok" then
        c = color("green")
        dot = "|cff4ecb5a●|r"
    elseif kind == "warn" then
        c = color("red")
        dot = "|cffff5555!|r"
    elseif kind == "pending" then
        c = color("yellow")
        dot = "|cffffb300...|r"
    end
    if TB.statusDot then TB.statusDot:SetText(dot) end
    TB.statusText:SetText(msg)
    TB.SetTextColor(TB.statusText, c)
end
RefreshCounts = function()
    local allState = (TB.GetAllState and TB.GetAllState()) or {}
    local total = 0
    local online = 0
    for name, st in pairs(allState) do
        if st.source == "snapshot" then
            total = total + 1
            if st.serverState == "online" or st.online then online = online + 1 end
        end
    end
    if total == 0 then
        local rows = TB.GetDisplayRows("")
        total = #rows
        for _, entry in ipairs(rows) do
            if entry.st and (entry.st.serverState == "online" or entry.st.online) then
                online = online + 1
            end
        end
    end
    if TB.countLabel then
        TB.countLabel:SetText(string.format("%d owned · %d online", total, online))
    end
end

RefreshRows = function(rows)
    local listW = #rows <= ROW_N and CONTENT_W or (CONTENT_W - 24)
    if TB.scroll then TB.scroll:SetWidth(listW) end
    for _, row in ipairs(TB.rows or {}) do row:SetWidth(listW) end
    FauxScrollFrame_Update(TB.scroll, #rows, ROW_N, ROW_H)
    local offset = FauxScrollFrame_GetOffset(TB.scroll) or 0
    for i = 1, ROW_N do
        local row = TB.rows[i]
        if not row then break end
        local entry = rows[i + offset]
        row.entry = entry
        if entry then
            row:Show()
            local classCol = TB.GetClassColor and TB.GetClassColor(entry.classId)
            TB.SetClassIcon(row.classIcon, entry.classId)
            if row.classIcon.SetAlpha then row.classIcon:SetAlpha((entry.st and entry.st.online) and 1 or 0.45) end
            row.name:SetText(entry.name or "")
            if entry.st and entry.st.online and classCol then
                TB.SetTextColor(row.name, classCol)
            else
                TB.SetTextColor(row.name, color("muted"))
            end
            local className = TB.GetClassName and TB.GetClassName(entry.classId, entry.serverClassName, entry.name)
                or entry.className or "Unknown class"
            row.class:SetText(className)
            if classCol then
                TB.SetTextColor(row.class, classCol)
            end
            if TB.StatusBadge then
                row.status:SetText(TB.StatusBadge(entry.st, entry.inGroup))
            else
                row.status:SetText(TB.StatusText(entry.st, entry.inGroup))
                TB.SetTextColor(row.status, TB.StatusColor(entry.st))
            end
            row.location:SetText(entry.location or "-")
            row.check:SetChecked(TB.IsRosterSelected(entry.name))
            if TB.IsRosterSelected(entry.name) then
                local sel, selEdge = TB.Theme("rowSel"), TB.Theme("rowSelEdge")
                row:SetBackdropColor(sel[1], sel[2], sel[3], sel[4])
                row:SetBackdropBorderColor(selEdge[1], selEdge[2], selEdge[3], selEdge[4])
                TB.SetColorTexture(row.accent, COL.accentHi[1], COL.accentHi[2], COL.accentHi[3], 1)
            else
                local rc, re = TB.Theme("row"), TB.Theme("rowEdge")
                row:SetBackdropColor(rc[1], rc[2], rc[3], rc[4])
                row:SetBackdropBorderColor(re[1], re[2], re[3], re[4])
                if classCol and entry.st and entry.st.online then
                    TB.SetColorTexture(row.accent, classCol[1], classCol[2], classCol[3], 0.95)
                else
                    TB.SetColorTexture(row.accent, COL.accent[1], COL.accent[2], COL.accent[3], 0.60)
                end
            end
        else
            row:Hide()
            row.entry = nil
        end
    end
    if TB.rosterFrame then paintRosterHeaders(TB.rosterFrame) end
end

RefreshRosterSelection = function()
    if TB.checkAll then
        local rows = (TB.GetDisplayRows and TB.GetDisplayRows(TB.filterText or "")) or {}
        local count = #rows
        local allSelected = count > 0
        if count == 0 then
            allSelected = false
        else
            for _, r in ipairs(rows) do
                if not TB.IsRosterSelected(r.name) then
                    allSelected = false
                    break
                end
            end
        end
        TB.checkAll:SetChecked(allSelected)
    end
    if TB.selectionLabel then
        local names = TB.GetSelectedRosterNames and TB.GetSelectedRosterNames() or {}
        TB.selectionLabel:SetText(#names .. " selected")
        TB.SetTextColor(TB.selectionLabel, #names > 0 and color("text") or color("muted"))
    end
    if TB.lifecycleButtons then
        local actions = { "login", "logout", "invite", "kick", "summon" }
        for _, action in ipairs(actions) do
            local button = TB.lifecycleButtons[action]
            local eligible = TB.GetEligibleRosterNames and TB.GetEligibleRosterNames(action) or {}
            local command = action
            if action == "login" then command = "add"
            elseif action == "kick" then command = "uninvite" end
            local busy = TB.IsRosterBatchActive and TB.IsRosterBatchActive(command)
            local allowed = not TB.Forever
                or (TB.Forever.Available and TB.Forever.Available(command))
                or (TB.Forever.Native and TB.Forever.Native(command))
            if not busy and allowed and not button._foreverMarked
                and serverSupports(command) and #eligible > 0 then
                button:Enable()
                TB.SetDisabledReason(button, nil)
            else
                button:Disable()
                if not button._foreverMarked then
                    if busy then TB.SetDisabledReason(button, "Waiting for the server...")
                    elseif #eligible == 0 then TB.SetDisabledReason(button, "Select an eligible bot first.")
                    else TB.SetDisabledReason(button, nil) end
                end
            end
        end
        local fillBtn = TB.lifecycleButtons.fill
        if fillBtn then
            local fillable = TB.GetFillPartyNames and TB.GetFillPartyNames() or {}
            local busy = TB.IsRosterBatchActive and TB.IsRosterBatchActive("invite")
            local allowed = not TB.Forever
                or (TB.Forever.Available and TB.Forever.Available("invite Alpha"))
                or (TB.Forever.Native and TB.Forever.Native("invite Alpha"))
            if not busy and allowed and not fillBtn._foreverMarked
                and serverSupports("invite") and #fillable > 0 then
                fillBtn:Enable()
                TB.SetDisabledReason(fillBtn, nil)
            else
                fillBtn:Disable()
                if not fillBtn._foreverMarked then
                    if busy then TB.SetDisabledReason(fillBtn, "Waiting for the server...")
                    elseif #fillable == 0 then TB.SetDisabledReason(fillBtn, "No online bot outside the party.")
                    else TB.SetDisabledReason(fillBtn, nil) end
                end
            end
        end
    end
end

local function gateControl(F, control, cmd)
    if not control then return end
    F.GateControl(control, cmd or "")
end

local function toggleForeverCmd(key, btn)
    local toggle = btn and btn.toggle
    if toggle and toggle.send == "behavior" then
        return "behavior party " .. toggle.key .. " on"
    end
    if toggle and toggle.intent then
        return "action " .. toggle.intent
    end
    return "behavior party " .. tostring(key) .. " on"
end

function TB.RefreshForeverGating()
    local F = TB.Forever
    if not F then return end
    local ready = F.HandshakeReady and F.HandshakeReady() or (F.Native and F.Native()) or false

    for _, btn in pairs(TB.actionButtons or {}) do
        if btn.Enable and btn.Disable then
            if btn.actionIntent == "raid ready" then
                local extra = "Needs invite, summon, formation, or ready check support from the server."
                if not ready then
                    F.SetUnavailable(btn, F.UnavailableReason and F.UnavailableReason() or F.WAIT_TEXT or "Waiting for server…", extra)
                elseif TB.RaidReadyAvailable and not TB.RaidReadyAvailable() then
                    F.SetUnavailable(btn, F.UNSUPPORTED_TEXT or "Not supported by this server", extra)
                else
                    F.RestoreAvailable(btn)
                end
            else
                local cmd = btn.foreverCmd or (btn.actionIntent and intentToForeverCmd(btn.actionIntent)) or ""
                F.GateControl(btn, cmd)
            end
        end
    end
    for key, btn in pairs(TB.toggleButtons or {}) do
        gateControl(F, btn, toggleForeverCmd(key, btn))
    end
    for id, btn in pairs(TB.stancePills or {}) do
        gateControl(F, btn, "action stance " .. tostring(id))
    end
    for id, btn in pairs(TB.formationPills or {}) do
        gateControl(F, btn, "formation " .. tostring(id))
    end
    for _, stepper in pairs(TB.pullTimers or {}) do
        gateControl(F, stepper.minus, "action pull 5")
        gateControl(F, stepper.plus, "action pull 5")
    end
    if TB.lifecycleButtons then
        local lifecycleCmds = { invite = "invite Alpha", fill = "invite Alpha", altsummary = "alts" }
        for key, cmd in pairs(lifecycleCmds) do
            gateControl(F, TB.lifecycleButtons[key], cmd)
        end
    end
    gateControl(F, TB.infoButton, "features")
    if TB.raidFrame then
        gateControl(F, TB.raidFrame.tankface, "action raid tankface")
        gateControl(F, TB.raidFrame.douse, "action raid douse")
        gateControl(F, TB.raidFrame.statusButton, "action raid status")
    end
    if TB.guildFrame then
        gateControl(F, TB.guildFrame.rankBtn, "order rank 1")
        gateControl(F, TB.guildFrame.orderBtn, "order Alpha craft 1 1")
        gateControl(F, TB.guildFrame.activeBtn, "order list")
        for _, row in ipairs(TB.guildFrame.rows or {}) do
            gateControl(F, row.ordBtn, "order " .. (row.claimedName or "Alpha") .. " craft 1 1")
            gateControl(F, row.meetBtn, "order " .. (row.claimedName or "Alpha") .. " meet")
        end
    end
    if TB.ccMenu then
        gateControl(F, TB.ccMenu.clearAll, "action cc clear")
    end
end

function TB.RefreshActionControls()
    if not TB.actionButtons then return end
    if TB.RefreshForeverGating then TB.RefreshForeverGating() end
    RefreshRosterSelection()
    local hasEnemyTarget = hasValidEnemyTarget()
    local targetOnly = { "attack", "pull", "pullback", "interrupt" }
    for _, key in ipairs(targetOnly) do
        local btn = TB.actionButtons[key]
        if hasEnemyTarget and not btn._foreverMarked then
            btn:Enable()
            TB.SetDisabledReason(btn, nil)
        else
            btn:Disable()
            if not btn._foreverMarked then
                TB.SetDisabledReason(btn, "Select a living enemy target first.")
            end
        end
    end
    TB.RefreshToggleButtons()
    TB.RefreshDeathButton()
    if TB.RefreshCampControls then TB.RefreshCampControls() end
    -- Feature flags hide their controls entirely and are listed in the
    -- Server features panel; they are never shown disabled.
    if TB.actionButtons.flee then
        if serverHasCap("flee") then
            TB.actionButtons.flee:Show()
            if not TB.actionButtons.flee._foreverMarked then
                TB.actionButtons.flee:Enable()
                TB.SetDisabledReason(TB.actionButtons.flee, nil)
            end
        else
            TB.actionButtons.flee:Hide()
            TB.actionButtons.flee:Disable()
        end
    end
    if TB.actionButtons.engage then
        if serverHasCap("engage") then
            TB.actionButtons.engage:Show()
            if not TB.actionButtons.engage._foreverMarked then
                TB.actionButtons.engage:Enable()
                TB.SetDisabledReason(TB.actionButtons.engage, nil)
            end
        else
            TB.actionButtons.engage:Hide()
            TB.actionButtons.engage:Disable()
        end
    end
    if TB.actionButtons.downtime then
        local hasDowntime = serverHasCap("downtime")
        if hasDowntime then
            TB.actionButtons.downtime:Show()
            if not TB.actionButtons.downtime._foreverMarked then
                TB.actionButtons.downtime:Enable()
                TB.SetDisabledReason(TB.actionButtons.downtime, nil)
            else
                TB.actionButtons.downtime:Disable()
            end
        else
            TB.actionButtons.downtime:Hide()
            TB.actionButtons.downtime:Disable()
        end
        local note = TB.downtimeNote
            or (TB.actionButtons.downtime.GetParent and TB.actionButtons.downtime:GetParent()
                and TB.actionButtons.downtime:GetParent().downtimeNote)
        if note then
            if hasDowntime then note:Show() else note:Hide() end
        end
        local raidReady = TB.actionButtons.raidReady
        if raidReady then
            local card = note and note.GetParent and note:GetParent() or nil
            if card then
                raidReady:ClearAllPoints()
                raidReady:SetPoint("TOPLEFT", card, "TOPLEFT",
                    hasDowntime and gridX(2, 3, 7) or gridX(1, 3, 7), -108)
            end
        end
    end
    if TB.actionButtons.totem then
        local totemBtn = TB.actionButtons.totem
        if serverHasCap("totem") then
            totemBtn:Show()
            if not totemBtn._foreverMarked then
                totemBtn:Enable()
                TB.SetDisabledReason(totemBtn, nil)
            end
        else
            totemBtn:Hide()
            totemBtn:Disable()
            TB.SetDisabledReason(totemBtn, nil)
        end
    end
    if TB.actionButtons.use then
        local useFuture = TB.Forever and TB.Forever.Future and TB.Forever.Future.use
        if serverHasCap("use-object") or (useFuture and useFuture.on) then
            TB.actionButtons.use:Show()
        else
            TB.actionButtons.use:Hide()
            TB.actionButtons.use:Disable()
        end
    end
    local hasPullTimers = serverHasCap("pull-seconds")
    for _, stepper in pairs(TB.pullTimers or {}) do
        if stepper.Show then
            if hasPullTimers then stepper:Show() else stepper:Hide() end
        end
        for _, part in ipairs({ stepper.minus, stepper.plus, stepper.label }) do
            if part and part.Show then
                if hasPullTimers then part:Show() else part:Hide() end
            end
        end
    end
    if TB.UpdateFormationPills then TB.UpdateFormationPills() end
    if TB.UpdateStancePills then TB.UpdateStancePills() end
    if TB.PaintActionFeedback then TB.PaintActionFeedback() end

    local scope, botName = targetScope()
    local partyHint = TB.GetActionScopeHint()
    local showGear = botName and true or false
    if TB.campTip then
        if serverHasCap("inventory") then
            TB.campTip:SetText("Gear, bags & per-bot habits: bag icon on Party, or target a bot above for Gear & bags.")
        else
            TB.campTip:SetText("Per-bot habits: bag icon on Party, or target a bot above for Bot controls.")
        end
    end
    for _, sc in ipairs(TB.scopeCards or {}) do
        local hintText, noteText, iconTex
        if scope ~= "party" then
            iconTex = "Interface\\Icons\\INV_Misc_Head_Human_01"
            hintText = "Target: " .. tostring(botName)
            noteText = "Only this bot gets the orders below."
        elseif sc.kind == "raid" then
            iconTex = "Interface\\Icons\\INV_Misc_GroupNeedMore"
            if TB.RaidCount and TB.RaidCount() > 0 then
                hintText = "Raid actions"
                noteText = "Orders go to your bots in this raid. Target one of your bots to command it alone."
            else
                hintText = partyHint
                noteText = partyHint == "No bots in scope" and "Invite or summon a bot to give orders."
                    or "Target one of your bots to command it alone."
            end
        else
            iconTex = "Interface\\Icons\\INV_Misc_GroupNeedMore"
            hintText = partyHint
            if hintText == "No bots in scope" then
                noteText = "Invite or summon a bot to give orders."
            else
                noteText = "Target one of your bots to command it alone."
            end
        end
        if sc.icon then sc.icon:SetTexture(iconTex) end
        if sc.hint then
            sc.hint:SetText(hintText)
            TB.SetTextColor(sc.hint, color("text"))
        end
        if sc.note then
            sc.note:SetText(noteText)
            sc.note:ClearAllPoints()
            sc.note:SetPoint("LEFT", sc.hint, "RIGHT", 8, 0)
            if showGear and sc.gearButton then
                sc.note:SetPoint("RIGHT", sc.gearButton, "LEFT", -8, 0)
            elseif sc.card then
                sc.note:SetPoint("RIGHT", sc.card, "RIGHT", -10, 0)
            end
        end
        if sc.gearButton then
            applyScopeGearButton(sc.gearButton)
            if showGear then sc.gearButton:Show() else sc.gearButton:Hide() end
        end
    end
    if TB.ccMenu and TB.ccMenu.Update then TB.ccMenu.Update() end
    if TB.RefreshMiniBar then TB.RefreshMiniBar() end
end

local function normalizeFeedbackKey(key)
    if not key then return nil end
    return TB.ActionFeedbackKey and (TB.ActionFeedbackKey(key) or key) or key
end

local function paintButtonListFeedback(map, onlyKey)
    if not map then return end
    for _, btn in pairs(map) do
        local key = normalizeFeedbackKey(btn.actionIntent or btn.feedbackKey)
        if key and (not onlyKey or key == onlyKey) then
            TB.SetButtonFeedback(btn, TB.ActionFeedbackState(key))
        end
    end
end

-- Repaints the waiting / answer state onto every order button across the
-- main window, floating drawers, and mini bar. An optional intent repaints
-- just matching controls between full refreshes.
function TB.PaintActionFeedback(onlyIntent)
    if not TB.SetButtonFeedback or not TB.ActionFeedbackState then return end
    local onlyKey = normalizeFeedbackKey(onlyIntent)
    paintButtonListFeedback(TB.actionButtons, onlyKey)
    paintButtonListFeedback(TB.toggleButtons, onlyKey)
    paintButtonListFeedback(TB.stancePills, onlyKey)
    paintButtonListFeedback(TB.formationPills, onlyKey)
    if TB.raidFrame then
        for _, key in ipairs({ "tankface", "douse", "statusButton" }) do
            local btn = TB.raidFrame[key]
            local intent = normalizeFeedbackKey(btn and (btn.actionIntent or btn.feedbackKey))
            if intent and (not onlyKey or intent == onlyKey) then
                TB.SetButtonFeedback(btn, TB.ActionFeedbackState(intent))
            end
        end
    end
    if TB.hireFrame and TB.hireFrame.hireBtn then
        if not onlyKey or onlyKey == "hire" then
            TB.SetButtonFeedback(TB.hireFrame.hireBtn, TB.ActionFeedbackState("hire"))
        end
    end
    if TB.hireFrame and TB.hireFrame.raidView and TB.hireFrame.raidView.hireRaidBtn then
        local raidHire = TB.hireFrame.raidView.hireRaidBtn
        local key = normalizeFeedbackKey(raidHire.feedbackKey or "hire")
        if not onlyKey or onlyKey == key then
            TB.SetButtonFeedback(raidHire, TB.ActionFeedbackState(key))
        end
    end
    if TB.partyFrame and TB.partyFrame.rows then
        for _, row in ipairs(TB.partyFrame.rows) do
            for _, btn in ipairs(row.roleButtons or {}) do
                local key = normalizeFeedbackKey(btn.feedbackKey)
                if key and (not onlyKey or key == onlyKey) then
                    TB.SetButtonFeedback(btn, TB.ActionFeedbackState(key))
                end
            end
        end
    end
    if TB.guildFrame and TB.guildFrame.rows then
        for _, row in ipairs(TB.guildFrame.rows) do
            local btn = row.roleBtn
            local key = btn and normalizeFeedbackKey(btn.feedbackKey)
            if key and (not onlyKey or key == onlyKey) then
                TB.SetButtonFeedback(btn, TB.ActionFeedbackState(key))
            end
        end
    end
    for _, btn in ipairs(TB.runFeedbackButtons or {}) do
        local key = normalizeFeedbackKey(btn.feedbackKey)
        if key and (not onlyKey or key == onlyKey) then
            TB.SetButtonFeedback(btn, TB.ActionFeedbackState(key))
        end
    end
    if TB.PaintBotPanelFeedback then TB.PaintBotPanelFeedback(onlyKey) end
end

-- An on/off button's look: gold fill when on, bright text off, gold text
-- with "~" when mixed, plus a status lamp. Muted grey text means disabled.
local function paintSwitch(btn, label, state, cmd)
    btn.switchState = state
    if TB.Forever and not TB.Forever.Available(cmd or "") then
        btn:SetText("|cff5a5a5a" .. label .. "|r")
        if btn.lamp then TB.SetColorTexture(btn.lamp, 0.30, 0.30, 0.31, 1) end
        TB.SetButtonActive(btn, false)
        return
    end
    if state == "on" then
        btn:SetText("|cffffffff" .. label .. "|r")
        if btn.lamp then TB.SetColorTexture(btn.lamp, 0.30, 0.90, 0.45, 1) end
    elseif state == "mixed" then
        btn:SetText("|cffffd200" .. label .. " ~|r")
        if btn.lamp then TB.SetColorTexture(btn.lamp, 0.95, 0.72, 0.28, 1) end
    else
        btn:SetText("|cffd8d3c8" .. label .. "|r")
        if btn.lamp then TB.SetColorTexture(btn.lamp, 0.45, 0.45, 0.45, 1) end
    end
    TB.SetButtonActive(btn, state == "on")
end

-- Party switch buttons follow the server's state (TBM:BOTSTATE).
function TB.RefreshToggleButtons()
    for key, btn in pairs(TB.toggleButtons or {}) do
        local cmd = toggleForeverCmd(key, btn)
        local state = TB.GetPartyToggleState and TB.GetPartyToggleState(key) or nil
        if key == "aoe" and not state and TB.aoeEnabled then state = "on" end
        paintSwitch(btn, btn.toggle.label, state, cmd)
        local unavailable = (TB.Forever and not TB.Forever.Available(cmd)) or btn._foreverMarked
        if unavailable or (TB.togglePending and TB.togglePending[key]) then
            btn:Disable()
            if not btn._foreverMarked and TB.togglePending and TB.togglePending[key] then
                TB.SetDisabledReason(btn, "Waiting for the server...")
            end
        else
            btn:Enable()
            TB.SetDisabledReason(btn, nil)
        end
        if btn.actionIntent and TB.SetButtonFeedback and TB.ActionFeedbackState then
            TB.SetButtonFeedback(btn, TB.ActionFeedbackState(btn.actionIntent))
        end
    end
    local moveMode = TB.GetPartyMoveMode and TB.GetPartyMoveMode() or nil
    for _, mode in ipairs({ "follow", "stay", "guard", "free" }) do
        local btn = TB.actionButtons and TB.actionButtons[mode]
        if btn then
            TB.SetButtonActive(btn, moveMode == mode)
            if btn.actionIntent and TB.SetButtonFeedback and TB.ActionFeedbackState then
                TB.SetButtonFeedback(btn, TB.ActionFeedbackState(btn.actionIntent))
            end
        end
    end
end

-- Camp toggle labels: grind follows the last "Strategy change" reply.
function TB.RefreshCampControls()
    if not TB.actionButtons then return end
    if TB.actionButtons.grind then
        local state = TB.GetGrindState and TB.GetGrindState() or nil
        paintSwitch(TB.actionButtons.grind, "Grind", state == "on" and "on" or "off", "strategy +grind")
        if TB.actionButtons.grind.actionIntent and TB.SetButtonFeedback and TB.ActionFeedbackState then
            TB.SetButtonFeedback(TB.actionButtons.grind, TB.ActionFeedbackState(TB.actionButtons.grind.actionIntent))
        end
    end
end

-- Release while a party bot lies dead, Corpse run once they are ghosts.
function TB.DeathIntent()
    local dead, ghost = false, false
    local count = TB.PartyCount()
    for i = 1, count do
        local unit = "party" .. i
        if UnitIsGhost and UnitIsGhost(unit) then
            ghost = true
        elseif UnitIsDead and UnitIsDead(unit) then
            dead = true
        end
    end
    if dead then return "release" end
    if ghost then return "corpse run" end
    return nil
end

function TB.RefreshDeathButton()
    local btn = TB.actionButtons and TB.actionButtons.release
    if not btn then return end
    local intent = TB.DeathIntent()
    btn:SetText(intent == "corpse run" and "Corpse run" or "Release")
    if intent and not btn._foreverMarked then
        btn:Enable()
        TB.SetDisabledReason(btn, nil)
    else
        btn:Disable()
        if not btn._foreverMarked then
            TB.SetDisabledReason(btn, "No party bot is dead or a ghost.")
        end
    end
end

-- ── raid tab model ──────────────────────────────────────────────────────────
local raidStatus = {}     -- [bot] = "molten core,onyxia" | "outdoor"

function TB.ClearRaidStatus()
    for key in pairs(raidStatus) do raidStatus[key] = nil end
    if TB.RefreshRaidView then TB.RefreshRaidView() end
end

-- ACK routing from Comms.ParseActionMessage for the raid-only intents.
function TB.OnRaidAck(packet)
    local intent = packet.intent or ""
    local _, _, botName = string.find(packet.scope or "", "^bot:(.+)$")
    if intent == "raid status" and botName then
        raidStatus[TB.NormalizeName(botName)] = packet.executor
        local n = 0
        for _ in pairs(raidStatus) do n = n + 1 end
        if TB.SetStatus then TB.SetStatus("Raid tactics reported by " .. n .. " bot(s).", "ok") end
        if TB.RefreshRaidView then TB.RefreshRaidView() end
        return true
    end
    return false
end

function TB.RefreshRaidView()
    local frame = TB.raidFrame
    if not frame then return end
    local names = {}
    for name in pairs(raidStatus) do table.insert(names, name) end
    table.sort(names)
    local lines = {}
    for i, name in ipairs(names) do
        if i > 15 then
            table.insert(lines, "|cff9d9d9d… and " .. (#names - 15) .. " more|r")
            break
        end
        local tactics = raidStatus[name]
        if tactics == "outdoor" then tactics = "|cff9d9d9dno boss tactics loaded|r" end
        table.insert(lines, "|cffd8a657" .. name .. "|r  " .. tactics)
    end
    if #lines == 0 then
        lines = { "|cff9d9d9dClick Check bots to see which boss tactics each bot has loaded.|r" }
    end
    frame.statusList:SetText(table.concat(lines, "\n"))
end

function TB.Refresh()
    if not TB.uiReady or not TB.frame or not TB.scroll or not TB.rows then return end
    local rows = TB.GetDisplayRows(TB.filterText or "")
    RefreshCounts()
    RefreshRows(rows)
    RefreshRosterSelection()
    TB.RefreshActionControls()
    if TB.partyFrame and TB.partyFrame:IsVisible() and TB.RefreshPartyView then
        TB.RefreshPartyView()
    end
    if TB.guildFrame and TB.guildFrame:IsVisible() and TB.RefreshGuildView then
        TB.RefreshGuildView()
    end
    if TB.RefreshRunTab then TB.RefreshRunTab() end
    if TB.RefreshServerInfo then TB.RefreshServerInfo() end
end

function TB.Toggle()
    if not TB.uiReady or not TB.frame then return end
    if TB.GetMode and TB.GetMode() == "mini" and TB.ToggleMiniBar then
        TB.ToggleMiniBar()
        return
    end
    if TB.frame:IsVisible() then
        TB.frame:Hide()
    else
        TB.frame:Show()
        TB.Refresh()
        TB.PollList(true)
    end
end
