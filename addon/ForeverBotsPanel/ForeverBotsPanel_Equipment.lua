-- ForeverBots Panel: the Equipment section of the bot window (ForeverBots Remote, phase 3 on the server).
--
-- Left: every bot of yours that is logged in as a bot, alts too (EQUIP_REQ): class, level, average item level (no shirt, no
-- tabard), lowest durability. Right: the picked bot's bags, gear and bank, the shared Inventory page
-- (ForeverBotsPanel_Inventory.lua, ns.InventoryPage.Host): alts are not in the roster, so this is their way to it.
-- A bot of the roster also opens in My Bots.

local ADDON, ns = ...
local K = ns.Manager and ns.Manager.Kit
if not (K and ns.Remote and ns.Manager.AddSection and ns.InventoryPage) then return end
local R = ns.Remote
local T, I = K.T, K.I

local ROW_H, LIST_TOP = 30, 76
local SORTS = { { key = "name", label = "Name" }, { key = "ilvl", label = "iLvl" }, { key = "dur", label = "Durability" } }

local REPAIR_THRESHOLD = 25
local function MissingSlots(bot)
    local missing = 0
    for _, slot in pairs(ns.InventoryPage.RequiredSlots) do
        if not bot.worn[slot] then missing = missing + 1 end
    end
    return missing
end

local eq = { repairOnly = false, data = nil, fail = nil, asking = false, sel = nil, sort = "ilvl", offset = 0, tick = 0 }

local function UI() return K.UI() end
local function Frame() local w = K.Win(); return w and w.full and w.full.equipment end
local function LeftW() return K.FULL_W - K.PANE_W - 12 end
local function Rows() return math.floor((K.FULL_H - LIST_TOP - 18) / ROW_H) end

local function DurColor(d)
    local th = UI().THEME
    if d <= REPAIR_THRESHOLD then return th.bad end
    if d <= 50 then return UI().AMBER end
    return th.ok
end

local function Sorted()
    local list = {}
    for _, b in ipairs(eq.data and eq.data.bots or {}) do
        if not eq.repairOnly or b.minDur <= REPAIR_THRESHOLD then list[#list + 1] = b end
    end
    table.sort(list, function(a, b)
        if eq.sort == "ilvl" and a.avg ~= b.avg then return a.avg > b.avg end
        if eq.sort == "dur" and a.minDur ~= b.minDur then return a.minDur < b.minDur end
        return (a.name or "") < (b.name or "")
    end)
    return list
end

local function Picked()
    for _, b in ipairs(eq.data and eq.data.bots or {}) do
        if b.bot == eq.sel and (not eq.repairOnly or b.minDur <= REPAIR_THRESHOLD) then return b end
    end
    return nil
end

local Refresh   -- below

-- the picked bot on the right (the hosted Inventory page)
local function ShowPicked()
    local b = Picked()
    ns.InventoryPage.Show(b and { id = b.bot, name = b.name, online = true, alt = b.alt } or nil)
end

local function Pick(id)
    eq.sel = id
    Refresh()
    ShowPicked()
end

local function Request()
    if eq.asking then return end
    eq.asking = true
    R.Equipment(function(d, why)
        eq.asking = false
        if d then eq.data, eq.fail = d, nil else eq.fail = why end
        local repick = eq.data and not Picked()
        if repick then
            local first = Sorted()[1]
            eq.sel = first and first.bot or nil
        end
        Refresh()        -- first: the right side must be on screen before the hosted page draws there
        if ns.Manager.section == "equipment" then ShowPicked() end
    end)
end

local function Build(p)
    local th = UI().THEME
    local lw = LeftW()

    -- left: the bots
    local left = CreateFrame("Frame", nil, p)
    left:SetPoint("TOPLEFT", p, "TOPLEFT", 0, 0)
    left:SetSize(lw, K.FULL_H)
    K.Section(left, 0, "YOUR BOTS IN THE WORLD", th.gold)
    p.sortBtns = {}
    local sw = math.floor((lw - 4) / 3)
    for i, s in ipairs(SORTS) do
        local b = K.Button(left, (i == 3) and (lw - 2 * (sw + 2)) or sw, 22, s.label, th.gold, "Sorts the list.", function()
            eq.sort, eq.offset = s.key, 0
            Refresh()
        end)
        b.isSegment = true
        b:SetPoint("TOPLEFT", left, "TOPLEFT", (i - 1) * (sw + 2), -20)
        p.sortBtns[s.key] = b
    end
    p.repair = K.Button(left, lw, 22, "Needs repair", th.gold, "Shows bots at 25 percent durability or lower.", function()
        eq.repairOnly, eq.offset = not eq.repairOnly, 0
        local first = Sorted()[1]
        local current = Picked()
        if not current then
            eq.sel = first and first.bot or nil
        end
        Refresh()
        ShowPicked()
    end)
    p.repair.isSegment = true
    p.repair:SetPoint("TOPLEFT", left, "TOPLEFT", 0, -46)
    left:EnableMouseWheel(true)
    left:SetScript("OnMouseWheel", function(_, delta)
        eq.offset = math.max(0, eq.offset - delta)
        Refresh()
    end)
    p.rows = {}
    for i = 1, Rows() do
        local r = CreateFrame("Button", nil, left)
        r:SetSize(lw, ROW_H - 2)
        r:SetPoint("TOPLEFT", left, "TOPLEFT", 0, -LIST_TOP - (i - 1) * ROW_H)
        r.bg = UI().Tex(r, "BACKGROUND", th.btn)
        r.bg:SetAllPoints()
        r.bg:SetAlpha(0)
        r.strip = UI().Tex(r, "ARTWORK", th.gold)
        r.strip:SetPoint("TOPLEFT")
        r.strip:SetPoint("BOTTOMLEFT")
        r.strip:SetWidth(3)
        r.icon = r:CreateTexture(nil, "ARTWORK")
        r.icon:SetSize(20, 20)
        r.icon:SetPoint("LEFT", r, "LEFT", 7, 0)
        r.name = UI().NewText(r, 10, th.text)
        r.name:SetPoint("TOPLEFT", r.icon, "TOPRIGHT", 7, 2)
        r.name:SetWidth(lw - 90)
        r.name:SetJustifyH("LEFT")
        r.name:SetWordWrap(false)
        r.sub = UI().NewText(r, 8, th.muted)
        r.sub:SetPoint("BOTTOMLEFT", r.icon, "BOTTOMRIGHT", 7, -2)
        r.sub:SetWidth(lw - 90)
        r.sub:SetJustifyH("LEFT")
        r.sub:SetWordWrap(false)
        r.ilvl = UI().NewText(r, 12, th.gold)
        r.ilvl:SetPoint("RIGHT", r, "RIGHT", -8, 0)
        r:SetScript("OnClick", function(self) if self.bot then Pick(self.bot.bot) end end)
        r:SetScript("OnEnter", function(self)
            if self.bot and self.bot.bot ~= eq.sel then self.bg:SetAlpha(0.5) end
            UI().ShowTip(self, self.bot and self.bot.name or "", T("Click: its bags, gear and bank on the right."), th.gold)
        end)
        r:SetScript("OnLeave", function(self)
            self.bg:SetAlpha(self.bot and self.bot.bot == eq.sel and 1 or 0)
            if GameTooltip then GameTooltip:Hide() end
        end)
        p.rows[i] = r
    end
    p.count = UI().NewText(left, 9, th.muted)
    p.count:SetPoint("BOTTOMLEFT", left, "BOTTOMLEFT", 0, 0)
    p.empty = UI().NewText(left, 10, th.muted)
    p.empty:SetPoint("TOPLEFT", left, "TOPLEFT", 0, -LIST_TOP - 4)
    p.empty:SetWidth(lw)
    p.empty:SetJustifyH("LEFT")

    local line = UI().Tex(p, "ARTWORK", th.border)
    line:SetWidth(1)
    line:SetPoint("TOPLEFT", left, "TOPRIGHT", 5, 0)
    line:SetPoint("BOTTOMLEFT", left, "BOTTOMRIGHT", 5, 0)

    -- right: the picked bot, then its inventory
    local right = CreateFrame("Frame", nil, p)
    right:SetPoint("TOPLEFT", left, "TOPRIGHT", 12, 0)
    right:SetSize(K.PANE_W, K.FULL_H)
    p.right = right
    p.icon = right:CreateTexture(nil, "ARTWORK")
    p.icon:SetSize(30, 30)
    p.icon:SetPoint("TOPLEFT", right, "TOPLEFT", 0, -2)
    p.name = UI().NewText(right, 14, th.text)
    p.name:SetPoint("TOPLEFT", p.icon, "TOPRIGHT", 8, 0)
    p.pIlvl, p.pDur, p.pAlt = K.Pill(right), K.Pill(right), K.Pill(right)
    p.pIlvl:SetPoint("TOPLEFT", p.name, "BOTTOMLEFT", 0, -4)
    p.pDur:SetPoint("LEFT", p.pIlvl, "RIGHT", 4, 0)
    p.pAlt:SetPoint("LEFT", p.pDur, "RIGHT", 4, 0)
    p.pMissing = K.Pill(right)
    p.pMissing:SetPoint("TOPLEFT", p.pIlvl, "BOTTOMLEFT", 0, -4)
    p.open = K.IconButton(right, 150, 24, "Show in My Bots", th.gold, I .. "INV_Misc_Head_ClockworkGnome_01",
        "Opens this bot in My Bots, on its Inventory page.", function()
            if eq.sel then K.OpenBot(eq.sel, "inventory") end
        end)
    p.open:SetPoint("TOPRIGHT", right, "TOPRIGHT", 0, -4)

    local inv = CreateFrame("Frame", nil, right)
    inv:SetPoint("BOTTOMLEFT", right, "BOTTOMLEFT", 0, 0)
    inv:SetSize(K.PANE_W, K.PANE_H)
    ns.InventoryPage.Host(inv)
    p.inv = inv
end

function Refresh()
    local p = Frame()
    if not p or ns.Manager.section ~= "equipment" then return end
    local th = UI().THEME
    for key, b in pairs(p.sortBtns) do b.active = (key == eq.sort); UI().Paint(b) end

    p.repair.active = eq.repairOnly
    UI().Paint(p.repair)
    local list = Sorted()
    local rows = Rows()
    local max = math.max(0, #list - rows)
    if eq.offset > max then eq.offset = max end
    for i, r in ipairs(p.rows) do
        local b = list[i + eq.offset]
        r.bot = b
        if b then
            local cc = K.ClassColor(b.class)
            K.SetClassTex(r.icon, b.class)
            r.name:SetText(b.name or "?")
            r.name:SetTextColor(cc[1], cc[2], cc[3])
            local dc = DurColor(b.minDur)
            r.sub:SetText(T("Level %d"):format(b.level) .. "  ·  " .. K.Hex(dc) .. T("Durability %s%%"):format(b.minDur) .. "|r"
                .. (b.alt and ("  ·  " .. T("alt")) or ""))
            r.ilvl:SetText(b.avg > 0 and tostring(b.avg) or "-")
            local on = b.bot == eq.sel
            r.bg:SetAlpha(on and 1 or 0)
            r.strip:SetShown(on)
            r:Show()
        else
            r:Hide()
        end
    end
    local empty
    if not eq.data then
        empty = eq.fail and (eq.fail ~= "timeout" and R.AnswerText(eq.fail) or T("No answer from the server (%s)."):format(eq.fail))
            or T("Asking the server...")
    elseif #list == 0 then
        empty = T(eq.repairOnly and #eq.data.bots > 0 and "No bots need repair." or "None of your bots is logged in as a bot.")
    end
    p.empty:SetText(empty or "")
    p.empty:SetShown(empty ~= nil)
    p.count:SetText(#list > rows and ((eq.offset + 1) .. "-" .. math.min(#list, eq.offset + rows) .. " / " .. #list) or tostring(#list))

    local b = Picked()
    p.right:SetShown(b ~= nil)
    if b then
        local cc = K.ClassColor(b.class)
        K.SetClassTex(p.icon, b.class)
        p.name:SetText(b.name or "?")
        p.name:SetTextColor(cc[1], cc[2], cc[3])
        p.pIlvl:Set(T("Item level %s"):format(b.avg > 0 and b.avg or "-"), th.gold)
        p.pDur:Set(T("Durability %s%%"):format(b.minDur), DurColor(b.minDur))
        p.pAlt:Set(b.alt and T("alt") or nil, UI().VIOLET)
        local missing = MissingSlots(b)
        p.pMissing:Set(missing > 0 and T("Empty gear slots: %d"):format(missing) or nil, UI().AMBER)
        p.open:SetShown(K.InRoster(b.bot) ~= nil)
        ns.InventoryPage.Redraw()
    end
end

ns.Manager.AddSection("equipment", {
    every = 10,
    build = Build,
    enter = function(bot)
        eq.sel = bot and bot.id or nil
        ShowPicked()
    end,
    refresh = function() Refresh() end,
    request = function()
        Request()
        -- the bags of the picked bot every other time (20 s), as the Inventory page does it every 15
        eq.tick = eq.tick + 1
        if eq.tick % 2 == 0 then ns.InventoryPage.Request() end
    end,
}, "Equipment", I .. "INV_Chest_Plate06",
    "Every bot of yours that is logged in as a bot, alts too: item level, durability; its bags, gear and bank on the right.", "bots")
