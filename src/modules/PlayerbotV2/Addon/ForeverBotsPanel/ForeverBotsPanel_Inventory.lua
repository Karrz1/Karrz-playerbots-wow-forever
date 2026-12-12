--[[
ForeverBots Panel: the bot window's Inventory page (ForeverBots Remote, phase 2 and 3 of the server). For the bot picked on
the left: its bags, worn gear, bank and key ring as the server has them (INV_REQ): live while it is logged in as a bot, else
the saved state, read only.

  Area      Bags / Worn / Bank / Keys; a search box (item name) and a filter (gear, consumables, trade goods, quest items).
  Click     picks an item; click another place: moves it there (swap, stack, put on). Right-click: lets go.
            Shift-click: link in chat.
  Buttons   Equip / Unequip, Split (asks the amount, then click an empty place), Give (to you or a bot of your group: a trade
            window), Enchant (the bot opens a trade with you, the piece in the "will not be traded" slot: you enchant it there,
            the piece never leaves the bot).
            Upgrades / Sell Junk / Repair (the bot's own errands, CMD), the row above.
  Compare   a picked piece of gear is weighed against what the bot wears (EQUIP_CMP): upgrade, sidegrade, downgrade, later
            (level), unusable.

Every action is the server's (INV_ACT): it checks owner, place, count and state, and does each click once.
]]

local ADDON, ns = ...
local K = ns.Manager and ns.Manager.Kit
if not (K and ns.Remote and ns.Manager.AddPage) then return end
local R = ns.Remote
local T, I = K.T, K.I

local SLOT_SIZE, SLOT_STEP, COLS, ROWS = 30, 32, 15, 6
local AREAS = {
    { key = "bags", label = "Bags", bits = R.AREA_BAGS, tip = "Backpack and bags." },
    { key = "worn", label = "Equipped", bits = R.AREA_BAGS, tip = "What the bot wears." },
    { key = "bank", label = "Bank", bits = R.AREA_BANK, tip = "The bank and its bags: moving in or out needs a banker next to the bot." },
    { key = "keys", label = "Keys", bits = R.AREA_KEYS, tip = "The key ring." },
}
local FILTERS = { "all", "gear", "use", "trade", "quest", "other" }
local FILTER_LABEL = { all = "All items", gear = "Gear", use = "Consumables", trade = "Trade goods", quest = "Quest items", other = "Other" }
-- the empty worn slots' art (inventory slot id - 1), the client's paper doll
local WORN_ART = { [0] = "Head", "Neck", "Shoulder", "Shirt", "Chest", "Waist", "Legs", "Feet", "Wrists", "Hands", "Finger", "Finger",
                   "Trinket", "Trinket", "Chest", "MainHand", "SecondaryHand", "Ranged", "Tabard" }
-- Main armour and weapon slots. Off-hand and ranged slots depend on the class and loadout.
local REQUIRED_SLOTS = { [0] = true, [2] = true, [4] = true, [5] = true, [6] = true, [7] = true, [8] = true, [9] = true, [15] = true }
local VERDICT = {
    upgrade = { "Upgrade", "ok" }, side = { "Sidegrade", "gold" }, down = { "Downgrade", "bad" },
    later = { "Needs a higher level", "muted" }, unusable = { "The bot cannot use it", "muted" },
}

local inv = { data = nil, bot = nil, area = "bags", search = "", filter = "all", offset = 0, sel = nil, cmp = nil, split = nil,
              msg = nil, msgColor = nil, asking = false }

-- A single inventory grid follows the active selection, including logged-in alts in the equipment list.
local host = { frame = nil, bot = nil }
local content, home
local function Hosted() return host.frame ~= nil and host.frame:IsVisible() end
local function UI() return K.UI() end
local function Pane() return content end
local Refresh   -- below
local function Redraw()
    if Hosted() then Refresh(host.bot) else K.RefreshTab() end
end
local function AreaDef(key) for _, a in ipairs(AREAS) do if a.key == key then return a end end return AREAS[1] end

---------------------------------------------------------------------------------------------------- data
local function ItemName(entry)
    local name = C_Item and C_Item.GetItemNameByID and C_Item.GetItemNameByID(entry)
    if not name and GetItemInfo then name = GetItemInfo(entry) end
    if not name and C_Item and C_Item.RequestLoadItemDataByID then pcall(C_Item.RequestLoadItemDataByID, entry) end
    return name
end
local function ItemClass(entry)
    local fn = (C_Item and C_Item.GetItemInfoInstant) or GetItemInfoInstant
    if not fn then return nil end
    local ok, _, _, _, _, _, classID = pcall(fn, entry)
    return ok and classID or nil
end
local function FilterOf(entry)
    local c = ItemClass(entry)
    if c == 2 or c == 4 then return "gear" end
    if c == 0 then return "use" end
    if c == 7 or c == 5 then return "trade" end
    if c == 12 then return "quest" end
    return "other"
end
local function Matches(it)
    if inv.filter ~= "all" and FilterOf(it.entry) ~= inv.filter then return false end
    if inv.search ~= "" then
        local name = ItemName(it.entry)
        if not (name and name:lower():find(inv.search:lower(), 1, true)) then return false end
    end
    return true
end
local function InArea(container)
    if inv.area == "worn" then return container == R.WORN end
    if inv.area == "bank" then return container >= R.BANK and container <= R.BANK_LAST end
    if inv.area == "keys" then return container == R.KEYRING end
    return container >= 0 and container <= 4
end

-- the places the grid shows: every slot of the area's containers (empty ones too, to move onto), or only the matching items
-- while a search or filter is on
local function Cells()
    local d = inv.data
    if not d then return {} end
    local cells, byPlace = {}, {}
    for _, it in ipairs(d.items) do byPlace[it.container * 1000 + it.slot] = it end
    local filtering = inv.search ~= "" or inv.filter ~= "all"
    if filtering then
        for _, it in ipairs(d.items) do
            if InArea(it.container) and Matches(it) then cells[#cells + 1] = { container = it.container, slot = it.slot, item = it } end
        end
        table.sort(cells, function(a, b) return a.container * 1000 + a.slot < b.container * 1000 + b.slot end)
        return cells
    end
    local list = {}
    if inv.area == "worn" then
        for s = 0, 18 do cells[#cells + 1] = { container = R.WORN, slot = s, item = byPlace[R.WORN * 1000 + s], art = WORN_ART[s] } end
        return cells
    elseif inv.area == "bank" then for c = R.BANK, R.BANK_LAST do list[#list + 1] = c end
    elseif inv.area == "keys" then list = { R.KEYRING }
    else list = { 0, 1, 2, 3, 4 } end
    for _, c in ipairs(list) do
        local info = d.containers[c]
        local n = info and info.slots or 0
        if n == 0 then   -- no size known (saved state): its items only
            for _, it in ipairs(d.items) do if it.container == c then n = math.max(n, it.slot + 1) end end
        end
        for s = 0, n - 1 do cells[#cells + 1] = { container = c, slot = s, item = byPlace[c * 1000 + s] } end
    end
    return cells
end

local function Live() return inv.data and inv.data.state == "live" end
local function Bot()
    if Hosted() then return host.bot end
    return K.SelectedBot()
end

local function Say(text, color)
    inv.msg, inv.msgColor = text, color
    Redraw()
end

---------------------------------------------------------------------------------------------------- requests
local function Request(bot)
    if not bot or inv.asking then return end
    local id, bits = bot.id, AreaDef(inv.area).bits
    inv.asking = true
    R.Inventory(id, bits, function(d, why)
        inv.asking = false
        local now = Bot()
        if not now then return end
        -- another bot was picked meanwhile: ask for that one (while the page is open)
        if now.id ~= id then
            if Hosted() or ns.Manager.tab == "inventory" then Request(now) end
            return
        end
        -- the area changed while this was on its way: ask for the right one
        if AreaDef(inv.area).bits ~= bits then return Request(now) end
        if d then d.bits = bits end
        if not d then
            inv.data = nil
            inv.bot = id
            inv.fail = why
        else
            -- a refreshed view keeps the picked item when it is still where it was
            if inv.sel then
                local keep
                for _, it in ipairs(d.items) do
                    if it.guid == inv.sel.guid and it.container == inv.sel.container and it.slot == inv.sel.slot then keep = it end
                end
                inv.sel = keep
                if not keep then inv.cmp = nil end
            end
            inv.data, inv.bot, inv.fail = d, id, nil
        end
        Redraw()
    end)
end

local function Again() K.After(1.0, function() local b = Bot(); if b then Request(b) end end) end

local function Act(op, item, args, okText)
    local bot = Bot()
    if not (bot and item) then return end
    Say(T("Asking the server..."), UI().THEME.muted)
    R.Act(bot.id, op, item, args, function(answer, detail)
        if R.IsOk(answer) then
            Say(okText and T(okText) or R.AnswerText(answer), UI().THEME.ok)
        else
            Say(R.AnswerText(answer, detail), UI().THEME.bad)
        end
        if answer == "ok" or answer == "changed" then
            if op ~= "enchant" and op ~= "give" then inv.sel, inv.cmp = nil, nil end
            Again()
        end
    end)
end

local function CompareSel()
    local bot, it = Bot(), inv.sel
    inv.cmp = nil
    if not (bot and it and Live()) or it.container == R.WORN or not K.Equippable(it.entry) or FilterOf(it.entry) ~= "gear" then return end
    local guid = it.guid
    R.Compare(bot.id, bot.id, guid, function(c)
        if inv.sel and inv.sel.guid == guid then
            inv.cmp = c
            Redraw()
        end
    end)
end

local function Pick(it)
    if inv.sel and it and inv.sel.guid == it.guid then inv.sel = nil else inv.sel = it end
    inv.split = nil
    inv.cmp = nil
    inv.msg = nil
    CompareSel()
    Redraw()
end

-- a click on a place of the grid
local function ClickCell(cell)
    if not cell then return end
    if cell.item and K.LinkToChat(cell.item) then return end
    if not Live() then
        if cell.item then Pick(cell.item) end
        return
    end
    if inv.split and inv.sel then
        if cell.item then Say(T("Click an empty place for the new stack."), UI().THEME.gold) return end
        Act("split", inv.sel, { inv.split, cell.container, cell.slot })
        inv.split = nil
        return
    end
    if inv.sel and not (cell.container == inv.sel.container and cell.slot == inv.sel.slot) then
        Act("move", inv.sel, { cell.container, cell.slot })
        return
    end
    if cell.item then Pick(cell.item) end
end

---------------------------------------------------------------------------------------------------- the split amount
StaticPopupDialogs.FBPANEL_INV_SPLIT = {
    text = "%s", button1 = OKAY or "OK", button2 = CANCEL or "Cancel",
    hasEditBox = 1, maxLetters = 4,
    OnShow = function(self)
        local eb = self.editBox or (self.GetEditBox and self:GetEditBox())
        if eb then eb:SetText(""); eb:SetFocus() end
    end,
    OnAccept = function(self, data)
        local eb = self.editBox or (self.GetEditBox and self:GetEditBox())
        local n = eb and tonumber(strtrim(eb:GetText() or ""))
        if not (data and n and n >= 1 and n < data.count) then
            Say(T("Type a number from 1 to %d."):format(math.max(1, (data and data.count or 2) - 1)), UI().THEME.bad)
            return
        end
        inv.split = math.floor(n)
        Say(T("Click an empty place for the new stack."), UI().THEME.gold)
    end,
    EditBoxOnEnterPressed = function(eb)
        local parent = eb:GetParent()
        local b1 = parent.button1 or (parent.GetButton1 and parent:GetButton1())
        if b1 then b1:Click() end
    end,
    EditBoxOnEscapePressed = function(eb) eb:GetParent():Hide() end,
    timeout = 0, whileDead = true, hideOnEscape = true, preferredIndex = 3,
}

-- Give: to you, or to a bot of your group (both must be in your group: a bot-to-bot trade)
local function GiveMenu(owner)
    local bot, it = Bot(), inv.sel
    if not (bot and it) then return end
    local others = {}
    for _, b in ipairs(ns.Manager.bots or {}) do
        if b.id ~= bot.id and b.online and b.grouped then others[#others + 1] = b end
    end
    if not (MenuUtil and MenuUtil.CreateContextMenu) or #others == 0 then
        Act("give", it, { 0 }, "The bot opens a trade with you.")
        return
    end
    MenuUtil.CreateContextMenu(owner, function(_, root)
        root:CreateTitle(T("Give to"))
        root:CreateButton(T("Me"), function() Act("give", it, { 0 }, "The bot opens a trade with you.") end)
        for _, b in ipairs(others) do
            root:CreateButton(b.name, function() Act("give", it, { b.id }, "The bots trade it over.") end)
        end
    end)
end

---------------------------------------------------------------------------------------------------- page
local function Tooltip(btn)
    local cell = btn.cell
    GameTooltip:SetOwner(btn, "ANCHOR_RIGHT")
    local it = cell and cell.item
    if not it then
        GameTooltip:SetText(T("Empty"))
        if inv.sel and Live() then GameTooltip:AddLine(T("Click: put the picked item here."), 0.5, 1, 0.5, true) end
        GameTooltip:Show()
        return
    end
    local ok = pcall(GameTooltip.SetHyperlink, GameTooltip, K.ItemString(it.entry, it.ench, it.bonus))
    if not ok then GameTooltip:SetText(T("Item %s"):format(tostring(it.entry))) end
    if it.ilvl and it.ilvl > 0 then GameTooltip:AddLine(T("Item level %s on this bot"):format(it.ilvl), 0.6, 0.8, 1) end
    if it.dur and it.dur < 100 then GameTooltip:AddLine(T("Durability %s%%"):format(it.dur), 1, it.dur <= 25 and 0.3 or 1, it.dur <= 25 and 0.3 or 1) end
    if it.bound then GameTooltip:AddLine(T("Soulbound: cannot be traded."), 0.9, 0.5, 0.5) end
    if Live() then
        GameTooltip:AddLine(T("Click: pick it. Then click another place: it moves there. Right-click: let go. Shift-click: link in chat."), 0.5, 1, 0.5, true)
    else
        GameTooltip:AddLine(T("Saved state: read only."), 0.6, 0.6, 0.6, true)
    end
    GameTooltip:Show()
end

-- Upgrades / Sell Junk / Repair: an order to the bot shown (the roster's pick, or the Equipment section's bot), then its bags again.
-- A bot of the roster only: alts get no CMD orders from the panel so far (the old Gear page never had them either).
local function ErrandsAllowed(bot, d)
    return (d and d.state == "live" and bot and bot.online and K.InRoster(bot.id) ~= nil) and true or false
end
local function Errand(verb, ...)
    local bot = Bot()
    if not (bot and bot.name and ns.Net) then return end
    ns.Net.Cmd(bot.name, verb, ...)
    local id = bot.id
    K.After(1.5, function()
        local now = Bot()
        if now and now.id == id then Request(now) end
    end)
end

local function Build(p)
    local th = UI().THEME
    local W = K.PANE_W
    -- the areas
    p.areaBtns = {}
    local aw = 62
    for i, a in ipairs(AREAS) do
        local b = K.Button(p, aw, 22, a.label, th.gold, a.tip, function()
            if inv.area == a.key then return end
            inv.area, inv.offset, inv.sel, inv.cmp, inv.split, inv.msg = a.key, 0, nil, nil, nil, nil
            local bits = AreaDef(a.key).bits
            if not (inv.data and inv.data.bits == bits) then inv.data = nil end
            Redraw()
            Request(Bot())
        end)
        b.isSegment = true
        b:SetPoint("TOPLEFT", p, "TOPLEFT", (i - 1) * (aw + 2), 0)
        p.areaBtns[a.key] = b
    end
    -- search
    local sx = #AREAS * (aw + 2) + 4
    local search = K.Box(p, th.bg)
    search:SetPoint("TOPLEFT", p, "TOPLEFT", sx, 0)
    search:SetSize(116, 22)
    local eb = CreateFrame("EditBox", nil, search)
    eb:SetPoint("TOPLEFT", 6, 0)
    eb:SetPoint("BOTTOMRIGHT", -6, 0)
    eb:SetFontObject("ChatFontNormal")
    eb:SetAutoFocus(false)
    eb:SetMaxLetters(30)
    local ph = K.Static(UI().NewText(search, 10, th.muted), "Search item")
    ph:SetPoint("LEFT", search, "LEFT", 7, 0)
    eb:SetScript("OnEscapePressed", function(self) self:ClearFocus() end)
    eb:SetScript("OnEnterPressed", function(self) self:ClearFocus() end)
    eb:SetScript("OnEditFocusGained", function() UI().SetTex(search.bd, th.gold) end)
    eb:SetScript("OnEditFocusLost", function() UI().SetTex(search.bd, th.border) end)
    eb:SetScript("OnTextChanged", function(self)
        inv.search = strtrim(self:GetText() or "")
        ph:SetShown(self:GetText() == "")
        inv.offset = 0
        Redraw()
    end)
    -- filter: one button that steps through the kinds
    p.filterBtn = K.Button(p, W - sx - 116 - 4, 22, FILTER_LABEL.all, th.gold, "Which items the grid shows. Click: the next kind.", function()
        local i = 1
        for k, f in ipairs(FILTERS) do if f == inv.filter then i = k end end
        inv.filter = FILTERS[i % #FILTERS + 1]
        inv.offset = 0
        K.SetLabel(p.filterBtn, FILTER_LABEL[inv.filter])
        Redraw()
    end)
    p.filterBtn:SetPoint("TOPLEFT", search, "TOPRIGHT", 4, 0)

    -- money, free slots, state
    local tw = math.floor((W - 12) / 3)
    p.tMoney = K.Tile(p, tw, "Money", th.gold, I .. "INV_Misc_Coin_01")
    p.tMoney:SetPoint("TOPLEFT", p, "TOPLEFT", 0, -28)
    p.tFree = K.Tile(p, tw, "Free slots", UI().TEAL, I .. "INV_Misc_Bag_08")
    p.tFree:SetPoint("TOPLEFT", p.tMoney, "TOPRIGHT", 6, 0)
    p.tState = K.Tile(p, W - 2 * (tw + 6), "Shown", UI().VIOLET, I .. "INV_Misc_Spyglass_02")
    p.tState:SetPoint("TOPLEFT", p.tFree, "TOPRIGHT", 6, 0)

    -- the grid
    local area = CreateFrame("Frame", nil, p)
    area:SetPoint("TOPLEFT", p, "TOPLEFT", 0, -68)
    area:SetSize(COLS * SLOT_STEP, ROWS * SLOT_STEP)
    area:EnableMouseWheel(true)
    area:SetScript("OnMouseWheel", function(_, delta)
        inv.offset = math.max(0, inv.offset - delta)
        Redraw()
    end)
    p.grid = area
    p.cells = {}
    for i = 1, COLS * ROWS do
        local b = K.Slot(area, SLOT_SIZE)
        b:SetPoint("TOPLEFT", area, "TOPLEFT", ((i - 1) % COLS) * SLOT_STEP, -math.floor((i - 1) / COLS) * SLOT_STEP)
        b:RegisterForClicks("LeftButtonUp", "RightButtonUp")
        b.pick = UI().Tex(b, "OVERLAY", th.gold, 0.35)
        b.pick:SetPoint("TOPLEFT", 2, -2)
        b.pick:SetPoint("BOTTOMRIGHT", -2, 2)
        b.pick:Hide()
        b.missing = UI().Tex(b, "OVERLAY", th.bad, 0.26)
        b.missing:SetAllPoints()
        b.missing:Hide()
        b:SetScript("OnEnter", function(self) self.hl:Show(); Tooltip(self) end)
        b:SetScript("OnLeave", function(self) self.hl:Hide(); GameTooltip:Hide() end)
        b:SetScript("OnClick", function(self, button)
            if button == "RightButton" then
                inv.sel, inv.cmp, inv.split, inv.msg = nil, nil, nil, nil
                Redraw()
                return
            end
            ClickCell(self.cell)
        end)
        p.cells[i] = b
    end
    p.note = UI().NewText(p, 10, th.muted)
    p.note:SetPoint("TOPLEFT", area, "TOPLEFT", 0, -4)
    p.note:SetWidth(W)
    p.note:SetJustifyH("LEFT")
    p.scroll = UI().NewText(p, 9, th.muted)
    p.scroll:SetPoint("TOPRIGHT", area, "BOTTOMRIGHT", -2, -2)

    -- the picked item, the comparison, the last answer
    p.selLine = UI().NewText(p, 10, th.text)
    p.selLine:SetPoint("BOTTOMLEFT", p, "BOTTOMLEFT", 0, 50)
    p.selLine:SetWidth(W)
    p.selLine:SetJustifyH("LEFT")
    p.selLine:SetWordWrap(false)
    p.msgLine = UI().NewText(p, 9, th.muted)
    p.msgLine:SetPoint("BOTTOMLEFT", p, "BOTTOMLEFT", 0, 35)
    p.msgLine:SetWidth(W)
    p.msgLine:SetJustifyH("LEFT")
    p.msgLine:SetWordWrap(false)

    -- the bot's own errands (as the old Gear page had them): whole bags, not the picked item
    local ew = math.floor((W - 3 * 4) / 4)
    p.errands = {
        K.IconButton(p, ew, 24, "Upgrades", UI().GREEN, I .. "INV_Crown_02", "The bot wears every bag item that is better for it, and says what it changed.", function() Errand("equip", "upgrades") end),
        K.IconButton(p, ew, 24, "Sell Junk", UI().GREY, I .. "INV_Misc_Coin_01", "The bot sells eligible vendor trash to your selected vendor or the nearest friendly one. If it is farther away, the bot walks there and sells on arrival.", function() Errand("sell", "junk") end),
        K.IconButton(p, ew, 24, "Repair", UI().AMBER, I .. "INV_Hammer_20", "The bot repairs at your selected vendor, or the nearest repair vendor it sees.", function() Errand("repair") end),
    }
    local equipment = K.IconButton(p, W - 3 * (ew + 4), 24, "Equipment", th.gold, I .. "INV_Chest_Plate06",
        "Every bot of yours that is logged in as a bot, alts too: item level, durability; its bags, gear and bank on the right.",
        function() ns.Manager.OpenSection("equipment") end)
    equipment:SetPoint("BOTTOMRIGHT", p, "BOTTOMRIGHT", 0, 64)
    p.equipment = equipment
    for i, b in ipairs(p.errands) do b:SetPoint("BOTTOMLEFT", p, "BOTTOMLEFT", (i - 1) * (ew + 4), 64) end

    -- the buttons: four actions and a wider Deselect (its word is the longest in most languages)
    local bw = math.floor((W - 4 * 4 - 113) / 4)
    p.btns = {
        equip = K.IconButton(p, bw, 28, "Equip", UI().GREEN, I .. "INV_Chest_Chain_04", "The bot puts the picked piece on (the slot the game picks), or takes it off into its bags.", function()
            local it = inv.sel
            if not it then return end
            if it.container == R.WORN then Act("unequip", it, {}) else Act("equip", it, {}) end
        end),
        split = K.IconButton(p, bw, 28, "Split", UI().TEAL, I .. "INV_Misc_Bag_10", "Splits the picked stack: type the amount, then click an empty place.", function()
            local it = inv.sel
            if not (it and (it.count or 1) > 1) then return end
            StaticPopup_Show("FBPANEL_INV_SPLIT", T("How many of %d go to the new stack?"):format(it.count), nil, { count = it.count })
        end),
        give = K.IconButton(p, bw, 28, "Give", UI().AMBER, I .. "INV_Letter_15", "Hands the picked item over in a trade window: to you (stand next to the bot), or to a bot of your group.", function(self)
            GiveMenu(self)
        end),
        enchant = K.IconButton(p, bw, 28, "Enchant", UI().VIOLET, I .. "Trade_Engraving", "The bot opens a trade with you and puts the picked piece in the \"will not be traded\" slot: enchant it there. The piece never leaves the bot.", function()
            local it = inv.sel
            if it then Act("enchant", it, {}, "The bot opens a trade with you: enchant the piece in the lowest slot.") end
        end),
        clear = K.IconButton(p, W - 4 * (bw + 4), 28, "Deselect", UI().GREY, I .. "Spell_ChargeNegative", "Deselects the picked item (right-click does the same).", function()
            inv.sel, inv.cmp, inv.split, inv.msg = nil, nil, nil, nil
            Redraw()
        end),
    }
    local x = 0
    for _, k in ipairs({ "equip", "split", "give", "enchant", "clear" }) do
        p.btns[k]:SetPoint("BOTTOMLEFT", p, "BOTTOMLEFT", x, 0)
        x = x + p.btns[k]:GetWidth() + 4
    end
end

function Refresh(bot)
    local p = Pane()
    if not p then return end
    local th = UI().THEME
    if inv.bot and bot and inv.bot ~= bot.id then   -- another bot picked: nothing of the last one stays
        inv.data, inv.bot, inv.fail, inv.sel, inv.cmp, inv.split, inv.msg, inv.offset = nil, nil, nil, nil, nil, nil, nil, 0
    end
    p.equipment:SetShown(not Hosted())
    for key, b in pairs(p.areaBtns) do b.active = (key == inv.area); UI().Paint(b) end
    local d = (bot and inv.data and inv.bot == bot.id and inv.data.bits == AreaDef(inv.area).bits) and inv.data or nil

    -- tiles
    p.tMoney.value:SetText(d and K.Money(d.copper) or "-")
    p.tFree.value:SetText(d and tostring(d.free) or "-")
    p.tState.value:SetText(not d and "-" or (d.state == "live" and T("live") or T("saved, read only")) .. (d.alt and ("  ·  " .. T("alt")) or ""))

    -- grid
    local cells = d and Cells() or {}
    local maxOffset = math.max(0, math.ceil(#cells / COLS) - ROWS)
    if inv.offset > maxOffset then inv.offset = maxOffset end
    for i, b in ipairs(p.cells) do
        local cell = cells[i + inv.offset * COLS]
        b.cell = cell
        if cell then
            K.SetSlot(b, cell.item, cell.art and ("Interface\\PaperDoll\\UI-PaperDoll-Slot-" .. cell.art) or nil)
            b.missing:SetShown(cell.container == R.WORN and REQUIRED_SLOTS[cell.slot] == true and not cell.item)
            b.pick:SetShown(inv.sel ~= nil and cell.item ~= nil and cell.item.guid == inv.sel.guid)
            b:Show()
        else
            b:Hide()
        end
    end
    local note
    if not bot then note = T("Pick a bot on the left.")
    elseif not d then
        note = inv.fail and (inv.fail ~= "timeout" and R.AnswerText(inv.fail) or T("No answer from the server (%s)."):format(inv.fail)) or T("Asking the server...")
    elseif #cells == 0 then note = (inv.search ~= "" or inv.filter ~= "all") and T("No item matches.") or T("Nothing here.")
    end
    p.note:SetText(note or "")
    p.note:SetShown(note ~= nil)
    p.scroll:SetText(maxOffset > 0 and T("Scroll for more") or "")

    -- picked item and comparison
    local it = inv.sel
    if it then
        local name = ItemName(it.entry) or T("Item %s"):format(tostring(it.entry))
        local qc = K.QualityColor(it.quality) or th.text
        local line = K.Hex(qc) .. name .. "|r" .. ((it.count or 1) > 1 and (" x" .. it.count) or "")
        if inv.cmp then
            local v = VERDICT[inv.cmp.verdict]
            local c = th[v[2]] or th.text
            line = line .. "   " .. K.Hex(c) .. T(v[1]) .. "|r"
            if inv.cmp.wornIlvl and inv.cmp.candIlvl and inv.cmp.verdict ~= "unusable" then
                line = line .. "  " .. T("item level %d -> %d"):format(inv.cmp.wornIlvl, inv.cmp.candIlvl)
            end
        end
        if inv.split then line = line .. "   " .. T("split: %d"):format(inv.split) end
        p.selLine:SetText(line)
    else
        p.selLine:SetText(d and d.state == "live" and T("Click an item to pick it.") or "")
    end
    local c = inv.msgColor or th.muted
    p.msgLine:SetText(inv.msg or "")
    p.msgLine:SetTextColor(c[1], c[2], c[3])

    -- buttons
    local live = d and d.state == "live" and bot and bot.online
    local worn = it and it.container == R.WORN
    K.SetLabel(p.btns.equip, worn and "Unequip" or "Equip")
    K.Enable(p.btns.equip, live and it and (worn or K.Equippable(it.entry)))
    K.Enable(p.btns.split, live and it and (it.count or 1) > 1)
    K.Enable(p.btns.give, live and it and not it.bound)
    K.Enable(p.btns.enchant, live and it and FilterOf(it.entry) == "gear")
    K.Enable(p.btns.clear, it ~= nil)
    for _, b in ipairs(p.errands) do K.Enable(b, ErrandsAllowed(bot, d)) end

    -- nothing of this bot here yet (the other copy of the page showed another one meanwhile): ask now, not at the next tick
    if bot and not d and not inv.fail and not inv.asking then Request(bot) end
end

-- for the add-on's own checks (tools/check_remote.lua)
ns.InventoryPage = { state = inv, Cells = Cells, FilterOf = FilterOf, RequiredSlots = REQUIRED_SLOTS }

-- The equipment overview temporarily hosts the roster's inventory controls.
function ns.InventoryPage.Host(frame)
    if host.frame then return end
    host.frame = frame
    local function MoveTo(parent)
        content:ClearAllPoints()
        content:SetParent(parent)
        content:SetAllPoints(parent)
    end
    frame:SetScript("OnShow", function() MoveTo(frame) end)
    frame:SetScript("OnHide", function() MoveTo(home) end)
end
function ns.InventoryPage.Show(bot)
    if not host.frame then return end
    local changed = not (host.bot and bot and host.bot.id == bot.id)
    host.bot = bot
    Refresh(bot)
    if changed or not inv.data then Request(bot) end
end
function ns.InventoryPage.Request() if Hosted() and host.bot then Request(host.bot) end end
-- drawn again; the data of the bot shown when the page shows another bot's (the roster page had it meanwhile)
function ns.InventoryPage.Redraw()
    if not Hosted() then return end
    Refresh(host.bot)
    if host.bot and not inv.data and not inv.fail then Request(host.bot) end
end

ns.Manager.AddPage("inventory", {
    every = 15,
    build = function(parent)
        home = parent
        content = CreateFrame("Frame", nil, parent)
        content:SetAllPoints(parent)
        Build(content)
    end,
    -- Roster refreshes must not change the bot being inspected in the overview.
    refresh = function(bot) if not Hosted() then Refresh(bot) end end,
    request = function(bot) if not Hosted() then Request(bot) end end,
}, "Inventory", I .. "INV_Misc_Bag_10_Blue", 2)
