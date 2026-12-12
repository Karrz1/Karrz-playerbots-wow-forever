--[[
ForeverBots Panel: the mini bar.

  [grip] [5 categories] [full panel]    [grip] [up to 12 favourites]

  * A category icon opens a flyout with every order of that kind (Combat, Movement, CC & Tactics, Quests & Loot, Team):
    click sends it, right-click pins it to the bar or takes it off. Pinned orders are gold in the flyout.
  * Favourites: the same right-click on any button of the full panel pins it too. Key Bindings -> AddOns -> ForeverBots Panel:
    "Mini bar favourite 1-12" and direct keys for Attack, Pull, Stop, Follow, Stay, Retreat and To Me; the bound key shows on
    the icon, as on an action bar.
  * Switches carry a lamp: the stance in use, each kind of crowd control allowed (green) or not (grey).
  * An order that can't go right now is greyed (no group, no bot targeted, no enemy targeted); a sent order flashes green,
    one that could not go out flashes red.
  * Right-click the left end: the bar stands upright or lies flat. The raid marker bar docks to any of its four edges and
    takes the bar's direction (settings, or drop it at an edge).

Idea of the categories, flyouts and favourite keys: the mini bar of TortoiseBotsForeverManager (Tortoise WoW Stack
contributors, MIT). This file is the panel's own code and look.
]]

local ADDON, ns = ...
local Mini = {}
ns.Mini = Mini

local A, UI, TH                           -- the main file's API (ns.MiniAPI), ns.UI, the theme; set by Build
local function T(s) return ns.T and ns.T(s) or s end
local function PrintT(...) if ns.PrintT then ns.PrintT(...) end end
local function DB() return A.GetDB() end
local function After(sec, fn) if C_Timer and C_Timer.After then C_Timer.After(sec, fn) end end
local I = "Interface\\Icons\\"

---------------------------------------------------------------------------------------------------- layout
local SIZE, STEP = 32, 35                 -- a favourite and its step
local CAT, CSTEP = 30, 33                 -- a category icon and its step
local GRIP, EDGE = 16, 5                  -- the left end, the bar's inner margin
local MAX = 12
local FLY_COLS, FLY_W, FLY_H, FLY_HEAD, FLY_FOOT = 3, 168, 30, 32, 24

local DEFAULT_FAVS = { "g:attack", "g:pull", "g:disengage", "g:follow", "g:stay", "g:fall back", "g:resume", "g:come" }

-- the categories: their orders by pin id (the full panel's buttons, "s:" stances and "cc:" crowd control switches);
-- an id the panel does not have is left out
local CATEGORIES = {
    { key = "combat", label = "Combat", icon = I .. "Ability_SteelMelee", items = {
        "g:attack", "g:pull", "g:pull back", "g:disengage", "w:interrupt", "g:flee", "g:ignore target", "g:ignore clear",
        "g:release", "s:defensive", "s:aggressive", "s:passive" } },
    { key = "move", label = "Movement", icon = I .. "Ability_Rogue_Sprint", items = {
        "g:follow", "g:stay", "g:hold", "g:come", "g:rally here", "g:fall back", "g:resume", "g:lead on", "g:lead pause",
        "g:go", "g:lead off", "w:mount", "w:dismount" } },
    { key = "tactics", label = "CC & Tactics", icon = I .. "Spell_Nature_Polymorph", items = {
        "cc:fear", "cc:sheep", "cc:sap", "cc:trap", "cc:banish", "cc:shackle", "cc:sleep", "cc:charm", "f:CC On", "f:CC Off",
        "g:tactics: adds first", "g:tactics: boss first", "g:tactics: any order", "g:tactics: tank here", "g:tactics: no aoe",
        "g:tactics: aoe ok", "g:tactics: clear", "g:main tank" } },
    { key = "quests", label = "Quests & Loot", icon = I .. "INV_Misc_Book_08", items = {
        "f:Group Quests", "g:accept", "g:accept all", "g:turn in", "g:share", "f:Abandon All", "g:loot", "g:loot all",
        "g:repair", "g:sell junk", "g:equip upgrades", "g:use altar", "g:use brazier", "g:use lever", "g:use orb" } },
    { key = "team", label = "Team", icon = I .. "INV_Misc_GroupNeedMore", items = {
        "f:Bot Window", "f:Call Saved", "f:Quick Party", "f:Raid Ready", "f:Save Group", "f:Dismiss All", "f:Regear All",
        "f:Portal Help", "g:summon", "g:who", "g:stats", "g:gear" } },
}

-- icons: the client's own spell icon where a spell fits (crowd control), else a file under Interface\Icons
local SPELL_ICON = { ["cc:fear"] = 5782, ["cc:sheep"] = 118, ["cc:sap"] = 6770, ["cc:trap"] = 1499, ["cc:banish"] = 710,
                     ["cc:shackle"] = 9484, ["cc:sleep"] = 2637, ["cc:charm"] = 605 }
local ICONS = {
    ["g:attack"] = "Ability_SteelMelee", ["g:pull"] = "Ability_Hunter_SniperShot", ["g:pull back"] = "Ability_Hunter_Pathfinding",
    ["g:disengage"] = "Ability_Rogue_Feint", ["w:interrupt"] = "Ability_Kick", ["g:flee"] = "Ability_Rogue_Sprint",
    ["g:ignore target"] = "Ability_Stealth", ["g:ignore clear"] = "Spell_Holy_DispelMagic", ["g:release"] = "Spell_Holy_Resurrection",
    ["s:defensive"] = "Ability_Warrior_DefensiveStance", ["s:aggressive"] = "Ability_Warrior_OffensiveStance",
    ["s:passive"] = "Spell_Magic_FeatherFall",
    ["g:follow"] = "Ability_Tracking", ["g:stay"] = "Spell_Nature_TimeStop", ["g:hold"] = "Ability_Warrior_DefensiveStance",
    ["g:come"] = "Spell_Arcane_Blink", ["g:rally here"] = "INV_BannerPVP_01", ["g:fall back"] = "Ability_Rogue_Sprint",
    ["g:resume"] = "Ability_Warrior_BattleShout", ["g:lead on"] = "INV_Misc_Map_01", ["g:lead pause"] = "INV_Misc_PocketWatch_01",
    ["g:go"] = "Ability_Warrior_Challange", ["g:lead off"] = "INV_Misc_Map02", ["w:mount"] = "Ability_Mount_RidingHorse",
    ["w:dismount"] = "Spell_Frost_WindWalkOn",
    ["f:CC On"] = "Spell_Nature_Polymorph", ["f:CC Off"] = "Spell_Holy_DispelMagic",
    ["g:tactics: adds first"] = "Ability_Warrior_BattleShout", ["g:tactics: boss first"] = "INV_Misc_Head_Dragon_01",
    ["g:tactics: any order"] = "INV_Misc_Ticket_Tarot_Madness", ["g:tactics: tank here"] = "Ability_Warrior_Challange",
    ["g:tactics: no aoe"] = "Spell_Frost_FrostNova", ["g:tactics: aoe ok"] = "Spell_Fire_SelfDestruct",
    ["g:tactics: clear"] = "Spell_Holy_DispelMagic", ["g:main tank"] = "Ability_Warrior_DefensiveStance",
    ["f:Group Quests"] = "INV_Misc_Book_08", ["g:accept"] = "INV_Misc_Note_02", ["g:accept all"] = "INV_Scroll_03",
    ["g:turn in"] = "INV_Misc_Gift_02", ["g:share"] = "INV_Letter_15", ["f:Abandon All"] = "Spell_Shadow_DeathScream",
    ["g:loot"] = "INV_Misc_Bag_10", ["g:loot all"] = "INV_Misc_Bag_08", ["g:repair"] = "Trade_BlackSmithing",
    ["g:sell junk"] = "INV_Misc_Coin_01", ["g:equip upgrades"] = "INV_Chest_Chain", ["g:use altar"] = "Spell_Holy_SummonChampion",
    ["g:use brazier"] = "Spell_Fire_Fire", ["g:use lever"] = "INV_Misc_Wrench_01", ["g:use orb"] = "Spell_Nature_AstralRecal",
    ["f:Bot Window"] = "INV_Misc_Head_ClockworkGnome_01", ["f:Call Saved"] = "Spell_Shadow_Teleport",
    ["f:Quick Party"] = "INV_Misc_GroupNeedMore", ["f:Raid Ready"] = "INV_Crown_01", ["f:Save Group"] = "INV_Letter_15",
    ["f:Dismiss All"] = "Ability_Stealth", ["f:Regear All"] = "INV_Hammer_20", ["f:Portal Help"] = "Spell_Arcane_TeleportStormWind",
    ["g:summon"] = "Spell_Shadow_Twilight", ["g:who"] = "INV_Misc_Spyglass_02", ["g:stats"] = "INV_Misc_Book_09",
    ["g:gear"] = "INV_Misc_Bag_08", ["w:hearth"] = "INV_Misc_Rune_01",
    ["g:quests"] = "INV_Misc_Book_08", ["g:tactics"] = "INV_Misc_Map_01",
    ["g:clear tanks"] = "Spell_Holy_DispelMagic", ["g:assign list"] = "INV_Misc_Note_02",
    ["g:assign clear"] = "Spell_Arcane_Blink",
    ["f:Place Here"] = "INV_BannerPVP_01", ["f:At Target"] = "Ability_Hunter_MarkedForDeath",
    ["f:Follow"] = "Ability_Tracking", ["f:Recruitment"] = "INV_Misc_GroupNeedMore",
    ["f:Unsave All"] = "INV_Misc_Note_01", ["f:List"] = "INV_Misc_Book_09",
    ["f:Delete Target"] = "Spell_Shadow_DeathScream",
    ["w:sit"] = "INV_Misc_Food_15", ["w:stand"] = "Ability_Warrior_BattleShout",
    ["w:cc"] = "Spell_Nature_Polymorph", ["w:aoe on"] = "Spell_Fire_Fire",
    ["w:aoe off"] = "Spell_Frost_FrostNova", ["w:max dps"] = "Ability_Warrior_OffensiveStance",
    ["w:save mana"] = "INV_Potion_76", ["w:normal"] = "Ability_Warrior_DefensiveStance",
    ["w:craft water x20"] = "INV_Drink_09", ["w:craft food x20"] = "INV_Misc_Food_15",
    ["w:craft list"] = "INV_Misc_Book_08", ["w:train"] = "INV_Scroll_03",
    ["w:buyfood"] = "INV_Misc_Food_14", ["w:buypot"] = "INV_Potion_51", ["w:buybandage"] = "INV_Misc_Bandage_08",
    ["w:focus heal me"] = "Spell_Holy_FlashHeal", ["w:focus heal off"] = "Spell_Holy_PrayerOfHealing",
    ["w:pet off"] = "Ability_Hunter_BeastSoothe", ["w:pet on"] = "Ability_Hunter_BeastCall",
    ["w:stealth off"] = "Ability_Spy", ["w:stealth on"] = "Ability_Stealth",
    ["w:gather on"] = "Trade_Herbalism", ["w:gather off"] = "Spell_Holy_DispelMagic",
    ["w:gather_all on"] = "Trade_Mining", ["w:gather_all off"] = "Spell_Holy_DispelMagic",
    ["w:rc"] = "INV_Misc_Note_02",
    ["finder:queue"] = "INV_Misc_GroupNeedMore", ["finder:cancel"] = "Spell_Holy_DispelMagic",
    ["finder:leave"] = "Ability_Rogue_Sprint", ["finder:fill"] = "INV_Misc_GroupNeedMore",
}
-- orders that need an enemy as your target
local NEEDS_ENEMY = { ["g:attack"] = true, ["g:ignore target"] = true }
-- the direct key bindings (Bindings.xml) of single orders: their key shows on that order wherever it sits
local BIND_FOR_PIN = ns.Shortcuts.BindingForPin

local bar, favBar, fly
local LayoutFavourites, DockFavourites, FavSide
local openKey = nil
local state = { inGroup = false, bot = nil }
local pendingDock = false

---------------------------------------------------------------------------------------------------- helpers
local function Favs()
    local db = DB()
    if type(db.miniFav) ~= "table" then
        db.miniFav = {}
        for i, id in ipairs(DEFAULT_FAVS) do db.miniFav[i] = id end
    end
    -- Keep existing favorites after the canonical Sell Junk command replaced the older alias.
    local hasNewSell = false
    for _, id in ipairs(db.miniFav) do if id == "g:sell junk" then hasNewSell = true; break end end
    for i = #db.miniFav, 1, -1 do
        if db.miniFav[i] == "g:sell grey" then
            if hasNewSell then table.remove(db.miniFav, i)
            else db.miniFav[i] = "g:sell junk"; hasNewSell = true end
        end
    end
    return db.miniFav
end
local function IsFav(id)
    for _, v in ipairs(Favs()) do if v == id then return true end end
    return false
end

local function IconOf(id)
    local spell = SPELL_ICON[id]
    if spell then
        local tex = C_Spell and C_Spell.GetSpellTexture and C_Spell.GetSpellTexture(spell)
        if not tex and GetSpellTexture then tex = GetSpellTexture(spell) end
        if tex then return tex end
    end
    local file = ICONS[id] or (id and id:sub(1, 2) == "w:" and ICONS["g:" .. id:sub(3)])
    return file and (I .. file) or nil
end

-- "SHIFT-1" -> "S1", "CTRL-ALT-F" -> "CAF": the short form an action bar shows
local function ShortKey(key)
    if not key or key == "" then return nil end
    key = key:gsub("SHIFT%-", "S"):gsub("CTRL%-", "C"):gsub("ALT%-", "A"):gsub("META%-", "M")
    key = key:gsub("NUMPAD", "N"):gsub("MOUSEWHEELUP", "WU"):gsub("MOUSEWHEELDOWN", "WD"):gsub("BUTTON", "M")
    key = key:gsub("SPACE", "Sp"):gsub("BACKSPACE", "Bs"):gsub("PAGEUP", "PU"):gsub("PAGEDOWN", "PD")
    return key
end
local function BindingKey(name)
    if not GetBindingKey then return nil end
    local ok, key = pcall(GetBindingKey, name)
    return ok and key or nil
end
local function KeyForPin(id, slot)
    local k = slot and BindingKey("FBP_FAV" .. slot) or nil
    if not k and BIND_FOR_PIN[id] then k = BindingKey(BIND_FOR_PIN[id]) end
    return k
end

local function HostileTarget()
    return UnitExists and UnitExists("target") and UnitCanAttack and UnitCanAttack("player", "target") and true or false
end

-- can this order go right now? false + why ("group", "bot", "enemy")
local function Usable(id)
    local r = A.PIN[id]
    if not r then return false, "missing" end
    local inGroup = state.inGroup
    if A.HasGroup then inGroup = A.HasGroup() end
    if r.needsGroup and not inGroup then return false, "group" end
    if r.needsBot and not state.bot then return false, "bot" end
    if NEEDS_ENEMY[id] and not HostileTarget() then return false, "enemy" end
    return true
end
local WHY = { group = "Needs a group: add a bot first.", bot = "Needs one of your bots as your target.",
              enemy = "Needs an enemy as your target." }

-- a switch's lamp: true = on (green), false = off (grey), nil = no lamp
local function Lamp(id)
    local word = id:match("^cc:(.+)$")
    if word then return A.ccAllowed[word] and true or false end
    word = id:match("^s:(.+)$")
    if word then
        for i, o in ipairs(A.STANCES) do if o.word == word then return DB().stance == i end end
    end
    return nil
end

-- the stances and the crowd control switches as orders of their own, so they can be pinned like any panel button
local function RegisterSwitches()
    for i, o in ipairs(A.STANCES) do
        A.PIN["s:" .. o.word] = { label = o.label, tip = o.tip, needsGroup = true, color = o.color, word = o.word,
            run = function()
                local ok = A.Say(o.word)
                if ok then DB().stance = i; A.ApplySegments("stance") end
                return ok
            end }
    end
    for _, k in ipairs(A.CC_KINDS) do
        A.PIN["cc:" .. k.word] = { label = k.label, tip = k.tip, needsGroup = true, word = "no / yes " .. k.word,
            run = function()
                local want = not A.ccAllowed[k.word]
                local ok = A.Say((want and "yes " or "no ") .. k.word, true)
                if ok then A.ccAllowed[k.word] = want; A.PaintCc() end
                return ok
            end }
    end
end

---------------------------------------------------------------------------------------------------- icon slot
-- an icon in a 1px dark frame: hover wash, flash after a click, lamp bottom right, key top right, a star when pinned
local function Slot(parent, size)
    local b = CreateFrame("Button", nil, parent)
    b:SetSize(size, size)
    b.bd = UI.Tex(b, "BACKGROUND", { 0, 0, 0 }, 0.95)
    b.bd:SetAllPoints()
    b.edge = UI.Tex(b, "BORDER", TH.border)
    b.edge:SetPoint("TOPLEFT", 1, -1)
    b.edge:SetPoint("BOTTOMRIGHT", -1, 1)
    b.icon = b:CreateTexture(nil, "ARTWORK")
    b.icon:SetPoint("TOPLEFT", 2, -2)
    b.icon:SetPoint("BOTTOMRIGHT", -2, 2)
    b.icon:SetTexCoord(0.08, 0.92, 0.08, 0.92)
    b.text = UI.NewText(b, 9, TH.text)
    b.text:SetPoint("CENTER", 0, 0)
    b.hl = b:CreateTexture(nil, "HIGHLIGHT")
    b.hl:SetPoint("TOPLEFT", 2, -2)
    b.hl:SetPoint("BOTTOMRIGHT", -2, 2)
    b.hl:SetColorTexture(1, 1, 1, 0.16)
    b.flash = UI.Tex(b, "OVERLAY", TH.ok, 0)
    b.flash:SetPoint("TOPLEFT", 2, -2)
    b.flash:SetPoint("BOTTOMRIGHT", -2, 2)
    b.lampBd = UI.Tex(b, "OVERLAY", { 0, 0, 0 }, 1)
    b.lampBd:SetSize(9, 9)
    b.lampBd:SetPoint("BOTTOMRIGHT", -1, 1)
    b.lamp = UI.Tex(b, "OVERLAY", TH.ok)
    b.lamp:SetSize(7, 7)
    b.lamp:SetPoint("CENTER", b.lampBd, "CENTER", 0, 0)
    b.lamp:SetDrawLayer("OVERLAY", 2)
    b.lamp:Hide(); b.lampBd:Hide()       -- only switches show a lamp (PaintSlot)
    b.key = b:CreateFontString(nil, "OVERLAY", "NumberFontNormalSmallGray")
    b.key:SetPoint("TOPRIGHT", b, "TOPRIGHT", -2, -2)
    b.key:SetJustifyH("RIGHT")
    b.star = b:CreateTexture(nil, "OVERLAY", nil, 3)
    b.star:SetSize(10, 10)
    b.star:SetPoint("TOPLEFT", b, "TOPLEFT", 1, -1)
    b.star:SetTexture("Interface\\TargetingFrame\\UI-RaidTargetingIcon_1")
    b.star:Hide()
    b:RegisterForClicks("LeftButtonUp", "RightButtonUp")
    return b
end

-- the order's look in a slot: its icon (or the first letters of its name), lamp, key, usable or greyed
local function Initials(text)
    local out, n = "", 0
    for word in tostring(text):gmatch("%S+") do
        local ch = word:match("^[%z\1-\127\194-\244][\128-\191]*")
        if ch then out = out .. ch; n = n + 1 end
        if n == 2 then break end
    end
    return out
end
local function PaintSlot(b, id, slot)
    local r = A.PIN[id]
    local icon = IconOf(id)
    if icon then
        b.icon:SetTexture(icon); b.icon:SetTexCoord(0.08, 0.92, 0.08, 0.92); b.icon:Show(); b.text:SetText("")
    else
        b.icon:Hide(); b.text:SetText(r and Initials(T(r.label)) or "?")
    end
    local lamp = Lamp(id)
    b.lamp:SetShown(lamp ~= nil); b.lampBd:SetShown(lamp ~= nil)
    if lamp ~= nil then UI.SetTex(b.lamp, lamp and TH.ok or { 0.42, 0.44, 0.48 }) end
    local key = DB().miniKeys ~= false and ShortKey(KeyForPin(id, slot)) or nil
    b.key:SetText(key or "")
    local ok = Usable(id)
    b.icon:SetDesaturated(not ok)
    b.icon:SetAlpha(ok and 1 or 0.45)
    b.text:SetAlpha(ok and 1 or 0.45)
    local c = (r and r.color) or TH.border
    UI.SetTex(b.edge, c, ok and 0.55 or 0.25)
end

-- green after an order went out, red when it could not; fades back
local function Flash(b, good)
    if not b then return end
    b.flashN = (b.flashN or 0) + 1
    local n = b.flashN
    UI.SetTex(b.flash, good and TH.ok or TH.bad, 0.55)
    After(0.18, function() if b.flashN == n then b.flash:SetAlpha(0.3) end end)
    After(0.40, function() if b.flashN == n then b.flash:SetAlpha(0) end end)
end

---------------------------------------------------------------------------------------------------- running orders
function Mini.Run(id, b)
    local r = A.PIN[id]
    if not r or not r.run then return false end
    local ok, why = Usable(id)
    if not ok and why == "enemy" then
        PrintT("target an enemy first.")
        Flash(b, false)
        return false
    end
    local res = r.run()
    Flash(b, res ~= false)
    After(0.1, function() Mini.Refresh() end)
    return res ~= false
end

local function OrderTip(owner, id, slot, hint)
    local r = A.PIN[id]
    if not r then return end
    local word = type(r.word) == "function" and r.word() or r.word
    local key = KeyForPin(id, slot)
    local ok, why = Usable(id)
    local lamp = Lamp(id)
    GameTooltip:SetOwner(owner, "ANCHOR_TOP")
    local c = r.color or TH.gold
    GameTooltip:SetText(T(r.label) .. (key and ("  |cff9d9d9d(" .. key .. ")|r") or ""), c[1], c[2], c[3])
    if r.tip then GameTooltip:AddLine(T(r.tip), 1, 1, 1, true) end
    if lamp ~= nil then
        GameTooltip:AddLine(lamp and T("On") or T("Off"), lamp and 0.36 or 0.6, lamp and 0.78 or 0.6, lamp and 0.52 or 0.6)
    end
    if word then GameTooltip:AddLine(T("Order: ") .. word, 0.62, 0.83, 1) end
    if not ok and WHY[why] then GameTooltip:AddLine(T(WHY[why]), 0.88, 0.34, 0.34, true) end
    if hint then GameTooltip:AddLine(T(hint), 0.83, 0.64, 0.30, true) end
    if BIND_FOR_PIN[id] then GameTooltip:AddLine(T("Drag to place a macro on your action bar."), 0.83, 0.64, 0.30, true) end
    GameTooltip:Show()
end

---------------------------------------------------------------------------------------------------- flyout
local function CategoryByKey(key)
    for _, c in ipairs(CATEGORIES) do if c.key == key then return c end end
    return nil
end
local function ItemsOf(cat)
    local out = {}
    for _, id in ipairs(cat.items) do if A.PIN[id] then out[#out + 1] = id end end
    return out
end

local function BuildFlyout()
    fly = CreateFrame("Frame", "ForeverBotsPanelMiniFlyout", UIParent)
    fly._clickSerial = 0
    fly:SetFrameStrata(DB().onTop and "DIALOG" or "HIGH")
    fly:SetClampedToScreen(true)
    fly:EnableMouse(true)
    fly:SetWidth(FLY_COLS * FLY_W + 12)
    local bd = UI.Tex(fly, "BACKGROUND", TH.border)
    bd:SetAllPoints()
    local bg = UI.Tex(fly, "BORDER", TH.bg)
    bg:SetPoint("TOPLEFT", 1, -1)
    bg:SetPoint("BOTTOMRIGHT", -1, 1)
    -- header: dark-to-bronze like the bot window, the category's icon and name, the number of orders, close
    local head = CreateFrame("Frame", nil, fly)
    head:SetPoint("TOPLEFT", 1, -1)
    head:SetPoint("TOPRIGHT", -1, -1)
    head:SetHeight(FLY_HEAD - 1)
    local hbg = UI.Tex(head, "BACKGROUND", TH.header)
    hbg:SetAllPoints()
    if hbg.SetGradient and CreateColor then
        hbg:SetColorTexture(1, 1, 1, 1)
        pcall(hbg.SetGradient, hbg, "VERTICAL", CreateColor(0.07, 0.075, 0.095, 1), CreateColor(0.13, 0.12, 0.10, 1))
    end
    local line = UI.Tex(fly, "ARTWORK", TH.gold, 0.7)
    line:SetHeight(1)
    line:SetPoint("TOPLEFT", 1, -FLY_HEAD)
    line:SetPoint("TOPRIGHT", -1, -FLY_HEAD)
    fly.iconBd = UI.Tex(head, "ARTWORK", { 0, 0, 0 })
    fly.iconBd:SetSize(22, 22)
    fly.iconBd:SetPoint("LEFT", head, "LEFT", 7, 0)
    fly.icon = head:CreateTexture(nil, "OVERLAY")
    fly.icon:SetSize(20, 20)
    fly.icon:SetPoint("CENTER", fly.iconBd, "CENTER")
    fly.title = UI.NewText(head, 12, TH.gold)
    fly.title:SetPoint("LEFT", fly.iconBd, "RIGHT", 8, 0)
    fly.count = UI.NewText(head, 9, TH.muted)
    fly.count:SetPoint("LEFT", fly.title, "RIGHT", 8, -1)
    local close = UI.MakeIconButton(head, 20)
    close:SetPoint("RIGHT", head, "RIGHT", -5, 0)
    for _, rot in ipairs({ 45, -45 }) do
        local l = UI.Tex(close, "ARTWORK", TH.muted)
        l:SetSize(12, 2)
        l:SetPoint("CENTER")
        if l.SetRotation then pcall(l.SetRotation, l, math.rad(rot)) end
    end
    close.tipFn = function(self) UI.ShowTip(self, T("Close"), nil, TH.gold) end
    close:SetScript("OnClick", function()
        fly._clickSerial = fly._clickSerial + 1
        Mini.Open(nil)
    end)
    -- footer: what the mouse does
    fly.hint = UI.NewText(fly, 9, TH.muted)
    fly.hint:SetPoint("BOTTOMLEFT", fly, "BOTTOMLEFT", 10, 8)
    fly.hint:SetWidth(FLY_COLS * FLY_W - 8)
    fly.hint:SetJustifyH("LEFT")
    fly.hint:SetWordWrap(false)
    local fline = UI.Tex(fly, "ARTWORK", TH.border)
    fline:SetHeight(1)
    fline:SetPoint("BOTTOMLEFT", 1, FLY_FOOT)
    fline:SetPoint("BOTTOMRIGHT", -1, FLY_FOOT)
    -- the orders: icon, name, key, lamp; gold name and a star when it sits on the bar
    fly.entries = {}
    for i = 1, 18 do
        local e = CreateFrame("Button", nil, fly)
        e:SetSize(FLY_W - 4, FLY_H - 2)
        local col, row = (i - 1) % FLY_COLS, math.floor((i - 1) / FLY_COLS)
        e:SetPoint("TOPLEFT", fly, "TOPLEFT", 6 + col * FLY_W, -(FLY_HEAD + 6) - row * FLY_H)
        e:RegisterForClicks("LeftButtonUp", "RightButtonUp")
        e.wash = UI.Tex(e, "BACKGROUND", TH.btn)
        e.wash:SetAllPoints()
        e.wash:SetAlpha(0)
        e.slot = Slot(e, FLY_H - 4)
        e.slot:SetPoint("LEFT", e, "LEFT", 1, 0)
        e.slot:EnableMouse(false)
        e.label = UI.NewText(e, 10, TH.text)
        e.label:SetPoint("LEFT", e.slot, "RIGHT", 7, 0)
        e.label:SetWidth(FLY_W - FLY_H - 14)
        e.label:SetJustifyH("LEFT")
        e.label:SetWordWrap(false)
        e:SetScript("OnEnter", function(self)
            self.wash:SetAlpha(1)
            if self.id then
                OrderTip(self, self.id, nil, IsFav(self.id) and "On your mini bar: right-click takes it off."
                    or "Right-click: pin it to the mini bar.")
            end
        end)
        e:SetScript("OnLeave", function(self) self.wash:SetAlpha(0); GameTooltip:Hide() end)
        e:SetScript("OnClick", function(self, mouse)
            -- The global outside-click event runs before OnClick. Cancel its deferred close first,
            -- then let this button's actual command/pin action finish.
            fly._clickSerial = fly._clickSerial + 1
            if not self.id then return end
            if mouse == "RightButton" then Mini.TogglePin(self.id) else Mini.Run(self.id, self.slot) end
        end)
        ns.Shortcuts.EnableMacroDrag(e)
        fly.entries[i] = e
    end
    fly:SetScript("OnHide", function() openKey = nil; Mini.PaintCategories() end)
    -- Resolve the actual hovered frame (including its parents) so a click on an entry is not
    -- mistaken for an outside click, regardless of the order in which the client dispatches events.
    local function IsPointerInside(root)
        if not root then return false end
        if MouseIsOver and MouseIsOver(root) then return true end
        local function HasAncestor(frame)
            while frame do
                if frame == root then return true end
                frame = frame.GetParent and frame:GetParent() or nil
            end
            return false
        end
        if GetMouseFoci then
            local foci = { GetMouseFoci() }
            for i = 1, #foci do
                if HasAncestor(foci[i]) then return true end
            end
        end
        return GetMouseFocus and HasAncestor(GetMouseFocus()) or false
    end
    -- Mouse-up is used so a held click cannot hide the flyout before its button receives OnClick.
    -- The close is deferred one UI tick; an entry's OnClick cancels it first if focus detection misses a child frame.
    fly:RegisterEvent("GLOBAL_MOUSE_UP")
    fly:SetScript("OnEvent", function(self, event)
        if event ~= "GLOBAL_MOUSE_UP" or not self:IsShown() then return end
        -- Opening/switching a category can happen before GLOBAL_MOUSE_UP on some client builds.
        -- Ignore that same physical click so the newly opened flyout stays open.
        if self._ignoreMouseUp then self._ignoreMouseUp = nil; return end
        if IsPointerInside(self) then return end
        for _, c in ipairs(bar and bar.cats or {}) do
            if IsPointerInside(c) then return end
        end
        self._clickSerial = self._clickSerial + 1
        local token = self._clickSerial
        After(0, function()
            if fly and fly:IsShown() and fly._clickSerial == token then Mini.Open(nil) end
        end)
    end)
    if UISpecialFrames then tinsert(UISpecialFrames, "ForeverBotsPanelMiniFlyout") end   -- Esc closes it
    fly:Hide()
end

local function RenderFlyout()
    if not (fly and openKey and fly:IsShown()) then return end
    local cat = CategoryByKey(openKey)
    if not cat then return end
    local items = ItemsOf(cat)
    fly.icon:SetTexture(cat.icon)
    fly.icon:SetTexCoord(0.08, 0.92, 0.08, 0.92)
    fly.title:SetText(T(cat.label))
    fly.count:SetText(T("%d orders"):format(#items))
    fly.hint:SetText(T("Click: send  ·  Right-click: pin to the bar or take off  ·  Gold: on your bar"))
    for i, e in ipairs(fly.entries) do
        local id = items[i]
        e.id = id
        if id then
            local r = A.PIN[id]
            PaintSlot(e.slot, id)
            local fav = IsFav(id)
            e.slot.star:SetShown(fav)
            e.label:SetText(T(r.label))
            local c = fav and TH.gold or TH.text
            e.label:SetTextColor(c[1], c[2], c[3])
            e.label:SetAlpha(Usable(id) and 1 or 0.55)
            e:Show()
        else
            e:Hide()
        end
    end
    local rows = math.max(1, math.ceil(#items / FLY_COLS))
    fly:SetHeight(FLY_HEAD + 6 + rows * FLY_H + 6 + FLY_FOOT)
end

-- above the bar (below it near the top of the screen); beside an upright bar (left of it near the right edge)
-- the side the docked raid marker bar takes (nil when it is not docked there): the flyout opens on the other side
local DockedSide
local function PlaceFlyout()
    fly:ClearAllPoints()
    local s = bar:GetEffectiveScale() / UIParent:GetEffectiveScale()
    local screenH, screenW = UIParent:GetHeight(), UIParent:GetWidth()
    local taken = DockedSide and DockedSide()
    local side = FavSide()
    if DB().miniVertical and (side == "left" or side == "right") then taken = side end
    if not DB().miniVertical and (side == "top" or side == "bottom") then taken = side end
    if DB().miniVertical then
        local right = (bar:GetRight() or 0) * s
        local left = right + fly:GetWidth() + 10 > screenW or taken == "right"
        if taken == "left" then left = false end
        if left then fly:SetPoint("TOPRIGHT", bar, "TOPLEFT", -4, 0)
        else fly:SetPoint("TOPLEFT", bar, "TOPRIGHT", 4, 0) end
    else
        local top = (bar:GetTop() or 0) * s
        local below = top + fly:GetHeight() + 10 > screenH or taken == "top"
        if taken == "bottom" then below = false end
        if below then fly:SetPoint("TOPLEFT", bar, "BOTTOMLEFT", 0, -4)
        else fly:SetPoint("BOTTOMLEFT", bar, "TOPLEFT", 0, 4) end
    end
end

function Mini.Open(key)
    if not bar then return end
    if not fly then BuildFlyout() end
    if not key or key == openKey then
        openKey = nil
        fly:Hide()
    else
        openKey = key
        fly._ignoreMouseUp = true
        After(0, function() if fly then fly._ignoreMouseUp = nil end end)
        fly:SetScale(bar:GetScale())
        fly:SetFrameStrata(DB().onTop and "DIALOG" or "HIGH")
        fly:Show()
        RenderFlyout()
        PlaceFlyout()
    end
    Mini.PaintCategories()
end

function Mini.PaintCategories()
    if not bar then return end
    for _, c in ipairs(bar.cats) do
        local on = c.key == openKey
        UI.SetTex(c.under, on and TH.gold or { 1, 1, 1 }, on and 1 or 0.16)
        UI.SetTex(c.edge, on and TH.gold or TH.border, on and 0.9 or 1)
    end
end

---------------------------------------------------------------------------------------------------- the bar
function Mini.SavePos()
    if not bar then return end
    local left, top = bar:GetLeft(), bar:GetTop()
    if not (left and top) then return end
    -- kept by the top left corner: the bar grows to the right / downwards and anything docked to it stays put
    bar:ClearAllPoints()
    bar:SetPoint("TOPLEFT", UIParent, "BOTTOMLEFT", left, top)
    DB().miniPos = { pt = "TOPLEFT", rpt = "BOTTOMLEFT", x = math.floor(left + 0.5), y = math.floor(top + 0.5) }
end

local function GripTip(self)
    UI.ShowTip(self, "ForeverBots Panel " .. (A.Version or ""),
        T("Mini bar. Drag it by this end. The category icons open their orders; right-click an order to pin it here.")
        .. "\n|cff" .. "d4a34c" .. T("Right-click: stand the bar upright or lay it flat.") .. "|r", TH.gold)
end

function Mini.Layout()
    if not bar then return end
    local v = DB().miniVertical and true or false
    -- the left (top) end
    bar.grip:ClearAllPoints()
    if v then
        bar.grip:SetPoint("TOPLEFT", 1, -1); bar.grip:SetPoint("TOPRIGHT", -1, -1); bar.grip:SetHeight(GRIP)
        bar.gline:ClearAllPoints(); bar.gline:SetPoint("BOTTOMLEFT"); bar.gline:SetPoint("BOTTOMRIGHT"); bar.gline:SetHeight(1)
    else
        bar.grip:SetPoint("TOPLEFT", 1, -1); bar.grip:SetPoint("BOTTOMLEFT", 1, 1); bar.grip:SetWidth(GRIP)
        bar.gline:ClearAllPoints(); bar.gline:SetPoint("TOPRIGHT"); bar.gline:SetPoint("BOTTOMRIGHT"); bar.gline:SetWidth(1)
    end
    local cross = SIZE + 2 * EDGE                            -- the bar's thickness
    local pos = GRIP + EDGE + 2
    for _, c in ipairs(bar.cats) do
        c:ClearAllPoints()
        if v then c:SetPoint("TOP", bar, "TOP", 0, -pos) else c:SetPoint("LEFT", bar, "LEFT", pos, 0) end
        c.under:ClearAllPoints()
        if v then
            c.under:SetPoint("TOPLEFT", c, "TOPRIGHT", 2, -3); c.under:SetPoint("BOTTOMLEFT", c, "BOTTOMRIGHT", 2, 3); c.under:SetWidth(2)
        else
            c.under:SetPoint("TOPLEFT", c, "BOTTOMLEFT", 3, -2); c.under:SetPoint("TOPRIGHT", c, "BOTTOMRIGHT", -3, -2); c.under:SetHeight(2)
        end
        pos = pos + CSTEP
    end
    bar.full:ClearAllPoints()
    if v then bar.full:SetPoint("TOP", bar, "TOP", 0, -(pos + 2)) else bar.full:SetPoint("LEFT", bar, "LEFT", pos + 2, 0) end
    pos = pos + 2 + 22 + EDGE
    if v then bar:SetSize(cross, pos) else bar:SetSize(pos, cross) end
    LayoutFavourites()
    DockFavourites()
    Mini.PaintCategories()
    RenderFlyout()
    if fly and fly:IsShown() then PlaceFlyout() end
    Mini.Dock()
end

-- repaint after the group, your target or a switch changed (the main file calls it from its status refresh)
function Mini.Refresh(inGroup, bot)
    if inGroup ~= nil then state.inGroup, state.bot = inGroup, bot end
    if not bar then return end
    for _, b in ipairs(favBar.favs) do
        if b.id and b:IsShown() then PaintSlot(b, b.id, b.slot) end
    end
    RenderFlyout()
end

function Mini.Favourite(slot) return Favs()[slot] end

function Mini.MoveFavourite(slot, direction)
    local favourites = Favs()
    local nextSlot = slot + direction
    if not favourites[slot] or not favourites[nextSlot] then return end
    favourites[slot], favourites[nextSlot] = favourites[nextSlot], favourites[slot]
    Mini.Layout()
end

function Mini.CommandCategory(id)
    for _, category in ipairs(CATEGORIES) do
        for _, command in ipairs(category.items) do
            if command == id then return category.key end
        end
    end
end

function Mini.TogglePin(id)
    if not id or not A.PIN[id] then return end
    local favs = Favs()
    local label = T(A.PIN[id].label)
    for i, v in ipairs(favs) do
        if v == id then
            table.remove(favs, i)
            PrintT("removed from the mini bar: %s", label)
            Mini.Layout()
            return
        end
    end
    if #favs >= MAX then PrintT("the mini bar is full (%d buttons): right-click one on the bar to remove it.", MAX) return end
    favs[#favs + 1] = id
    PrintT("pinned to the mini bar: %s", label)
    Mini.Layout()
end

function Mini.SetVertical(on)
    if InCombatLockdown and InCombatLockdown() then
        PrintT("the panel can't be moved in combat — move it after the fight.")
        return
    end
    DB().miniVertical = on and true or false
    Mini.Layout()
    if ns.RefreshBlizzSettings then ns.RefreshBlizzSettings() end
end

---------------------------------------------------------------------------------------------------- docking the raid marker bar
-- The marker bar holds secure buttons: it may only be moved and laid out out of combat. Docked, it sits at one of the mini
-- bar's four edges (DB.markSide: bottom, top, left, right), lies flat or stands upright as the mini bar does, and moves with
-- it (the mini bar keeps its top left corner, so it never shifts it). No side stored: under a flat bar, right of an upright one.
local SIDES = { "bottom", "top", "left", "right" }
local function DockSide()
    local side = DB().markSide
    for _, s in ipairs(SIDES) do if s == side then return side end end
    return DB().miniVertical and "right" or "bottom"
end
-- where the docked marker bar hangs on the mini bar: its point, the bar's point, x, y (the same for both directions)
local DOCK_ANCHOR = {
    bottom = { "TOPLEFT", "BOTTOMLEFT", 0, -3 },
    top    = { "BOTTOMLEFT", "TOPLEFT", 0, 3 },
    left   = { "TOPRIGHT", "TOPLEFT", -3, 0 },
    right  = { "TOPLEFT", "TOPRIGHT", 3, 0 },
}
local MARK_SIZE, MARK_STEP, MARK_N = 26, 29, 8
local function LayoutMarks(m, upright)
    local long = 18 + MARK_N * MARK_STEP + 26
    local thick = MARK_SIZE + 8
    if upright then m:SetSize(thick, long) else m:SetSize(long, thick) end
    if m.grip then
        m.grip:ClearAllPoints()
        if upright then
            m.grip:SetPoint("TOPLEFT", 1, -1); m.grip:SetPoint("TOPRIGHT", -1, -1); m.grip:SetHeight(14)
        else
            m.grip:SetPoint("TOPLEFT", 1, -1); m.grip:SetPoint("BOTTOMLEFT", 1, 1); m.grip:SetWidth(14)
        end
    end
    for n, b in ipairs(m.buttons or {}) do
        b:ClearAllPoints()
        if upright then b:SetPoint("TOP", m, "TOP", 0, -(18 + (n - 1) * MARK_STEP))
        else b:SetPoint("LEFT", m, "LEFT", 18 + (n - 1) * MARK_STEP, 0) end
    end
    if m.clear then
        m.clear:ClearAllPoints()
        if upright then m.clear:SetPoint("BOTTOM", m, "BOTTOM", 0, 2) else m.clear:SetPoint("RIGHT", m, "RIGHT", -2, 0) end
    end
end

DockedSide = function()
    local db = DB()
    local m = A.MarkFrame and A.MarkFrame()
    if not (db.markDock and (db.markBar or 2) == 2 and m and m:IsShown()) then return nil end
    return DockSide()
end

function Mini.Dock()
    local m = A.MarkFrame and A.MarkFrame()
    if not (m and bar) then return end
    if InCombatLockdown and InCombatLockdown() then pendingDock = true return end
    local db = DB()
    local docked = db.markDock and (db.markBar or 2) == 2
    if docked then
        LayoutMarks(m, db.miniVertical and true or false)
        local a = DOCK_ANCHOR[DockSide()]
        m:ClearAllPoints()
        local host = (FavSide() == DockSide() and favBar and not favBar.dragging) and favBar or bar
        m:SetPoint(a[1], host, a[2], a[3], a[4])
    else
        LayoutMarks(m, false)
        m:ClearAllPoints()
        local p = db.markPos
        if p and p.pt then m:SetPoint(p.pt, UIParent, p.rpt or p.pt, p.x or 0, p.y or 0)
        else m:SetPoint("CENTER", UIParent, "CENTER", 0, -222) end
    end
end

-- Snapping: while the marker bar is dragged, the edge of the mini bar it is closest to lights gold when it is close enough
-- (any of the four, in both directions); let go there and it docks at that edge. Let go anywhere else and it stands on its own.
-- The edges are compared, not corners: the marker bar may lie flat while you drag it and stand upright once docked.
local SNAP = 28                           -- screen pixels between the facing edges
local snapWatch
local function NearDock(m)
    if not (m and bar and bar:IsVisible()) then return nil end
    local ms, bs = m:GetEffectiveScale(), bar:GetEffectiveScale()
    local ml, mr, mt, mb = m:GetLeft(), m:GetRight(), m:GetTop(), m:GetBottom()
    local bl, br, bt, bb = bar:GetLeft(), bar:GetRight(), bar:GetTop(), bar:GetBottom()
    if not (ml and mr and mt and mb and bl and br and bt and bb) then return nil end
    ml, mr, mt, mb = ml * ms, mr * ms, mt * ms, mb * ms
    bl, br, bt, bb = bl * bs, br * bs, bt * bs, bb * bs
    -- the two frames must overlap along an edge to dock on it (a little slack: a near miss at a corner still counts)
    local overlapX = math.min(mr, br) - math.max(ml, bl) > -SNAP
    local overlapY = math.min(mt, bt) - math.max(mb, bb) > -SNAP
    local gaps = {
        bottom = overlapX and math.abs(bb - mt) or nil,
        top    = overlapX and math.abs(mb - bt) or nil,
        left   = overlapY and math.abs(bl - mr) or nil,
        right  = overlapY and math.abs(ml - br) or nil,
    }
    local best, bestGap
    for _, side in ipairs(SIDES) do
        local g = gaps[side]
        if g and g <= SNAP and (not bestGap or g < bestGap) then best, bestGap = side, g end
    end
    return best
end
local SNAP_EDGE = {   -- the gold line on the edge it would dock at: two corners of the bar, then width or height
    bottom = { "BOTTOMLEFT", "BOTTOMRIGHT", "h" }, top = { "TOPLEFT", "TOPRIGHT", "h" },
    left = { "TOPLEFT", "BOTTOMLEFT", "w" }, right = { "TOPRIGHT", "BOTTOMRIGHT", "w" },
}
local function ShowSnap(side)
    if not bar then return end
    if not bar.snap then
        bar.snap = UI.Tex(bar, "OVERLAY", TH.gold, 0.95)
    end
    local e = side and SNAP_EDGE[side]
    if not e then bar.snap:Hide() return end
    bar.snap:ClearAllPoints()
    bar.snap:SetPoint(e[1], bar, e[1], 0, 0)
    bar.snap:SetPoint(e[2], bar, e[2], 0, 0)
    if e[3] == "h" then bar.snap:SetHeight(2) else bar.snap:SetWidth(2) end
    bar.snap:Show()
end
function Mini.MarkDrag(on)
    if not bar then return end
    snapWatch = snapWatch or CreateFrame("Frame")
    if on then
        snapWatch:SetScript("OnUpdate", function() ShowSnap(NearDock((DB().markBar or 2) == 2 and A.MarkFrame and A.MarkFrame())) end)
    else
        snapWatch:SetScript("OnUpdate", nil)
        ShowSnap(nil)
    end
end
-- called when the marker bar is let go: true when it docked (then the main file does not store a position of its own)
function Mini.MarkDropped()
    if not bar then return false end
    local side = NearDock((DB().markBar or 2) == 2 and A.MarkFrame and A.MarkFrame())
    if side then
        DB().markDock, DB().markSide = true, side
        Mini.Dock()
        PrintT("raid marker bar docked to the mini bar.")
        if ns.RefreshBlizzSettings then ns.RefreshBlizzSettings() end
        return true
    end
    if DB().markDock then
        DB().markDock = false
        local m = A.MarkFrame and A.MarkFrame()
        if m then LayoutMarks(m, false) end          -- on its own it lies flat again
        if ns.RefreshBlizzSettings then ns.RefreshBlizzSettings() end
    end
    return false
end

function Mini.SetDock(on)
    DB().markDock = on and true or false
    Mini.Dock()
    if ns.RefreshBlizzSettings then ns.RefreshBlizzSettings() end
end

---------------------------------------------------------------------------------------------------- favourites bar
FavSide = function()
    local side = DB().favDock
    if side == nil then return DB().miniVertical and "bottom" or "right" end
    return side
end

local function FavVertical()
    if DB().favVertical ~= nil then return DB().favVertical end
    return DB().miniVertical == true
end

LayoutFavourites = function()
    if favBar.dragging then return end
    local v = FavVertical()
    local pos = GRIP + EDGE
    local items = Favs()
    for i, button in ipairs(favBar.favs) do
        local id = items[i]
        button.id, button.slot = nil, nil
        if id and A.PIN[id] then
            button.id, button.slot = id, i
            button:ClearAllPoints()
            if v then button:SetPoint("TOP", favBar, "TOP", 0, -pos)
            else button:SetPoint("LEFT", favBar, "LEFT", pos, 0) end
            PaintSlot(button, id, i)
            button:Show()
            pos = pos + STEP
        else
            button:Hide()
        end
    end
    local cross = SIZE + 2 * EDGE
    local length = math.max(cross, pos + EDGE)
    if v then favBar:SetSize(cross, length) else favBar:SetSize(length, cross) end
end

DockFavourites = function()
    if favBar.dragging then return end
    local a = DOCK_ANCHOR[FavSide()]
    if not a then return end
    favBar:ClearAllPoints()
    favBar:SetPoint(a[1], bar, a[2], a[3], a[4])
end

function Mini.OrderIcon(id) return IconOf(id) end

function Mini.SetAppearance(strata, scale)
    for _, frame in ipairs({ bar, favBar }) do
        frame:SetFrameStrata(strata)
        frame:SetFrameLevel(60)
        frame:SetScale(scale)
    end
    if fly then fly:SetScale(scale) end
    Mini.Layout()
end

function Mini.ResetFavourites()
    DB().favDock, DB().favPos, DB().favVertical = nil, nil, nil
    Mini.Layout()
end

local function FinishFavouriteDrag()
    if not favBar.dragging then return end
    favBar:StopMovingOrSizing()
    favBar.dragging = nil
    favBar:SetScript("OnUpdate", nil)
    ShowSnap(nil)
    local side = NearDock(favBar)
    local left, top = favBar:GetLeft(), favBar:GetTop()
    DB().favDock = side or false
    if not side and left and top then
        DB().favVertical = FavVertical()
        DB().favPos = { x = left, y = top }
        favBar:ClearAllPoints()
        favBar:SetPoint("TOPLEFT", UIParent, "BOTTOMLEFT", left, top)
    end
    LayoutFavourites()
    DockFavourites()
    Mini.Dock()
end

local function FinishMiniDrag()
    if not bar.dragging then return end
    bar:StopMovingOrSizing()
    bar.dragging = nil
    bar:SetScript("OnUpdate", nil)
    ShowSnap(nil)
    local side = FavSide() == false and NearDock(favBar)
    if side then DB().favDock = side end
    Mini.SavePos()
    DockFavourites()
    Mini.Dock()
end

local function BuildFavourites()
    local f = CreateFrame("Frame", "ForeverBotsPanelFavourites", UIParent)
    favBar = f
    f:SetScale(bar:GetScale())
    f:SetMovable(true)
    f:SetClampedToScreen(true)
    local border = UI.Tex(f, "BACKGROUND", TH.border)
    border:SetAllPoints()
    local bg = UI.Tex(f, "BORDER", TH.bg)
    bg:SetPoint("TOPLEFT", 1, -1)
    bg:SetPoint("BOTTOMRIGHT", -1, 1)

    local grip = Slot(f, GRIP)
    grip:SetPoint("TOPLEFT", 2, -2)
    grip.icon:SetTexture("Interface\\TargetingFrame\\UI-RaidTargetingIcon_1")
    grip:RegisterForDrag("LeftButton")
    grip:SetScript("OnDragStart", function()
        if DB().locked or (InCombatLockdown and InCombatLockdown()) then return end
        Mini.Open(nil)
        f:StartMoving()
        f.dragging = true
        Mini.Dock()
        f:SetScript("OnUpdate", function() ShowSnap(NearDock(f)) end)
    end)
    grip:SetScript("OnDragStop", FinishFavouriteDrag)
    grip:SetScript("OnClick", function(_, mouse)
        if mouse ~= "RightButton" or (InCombatLockdown and InCombatLockdown()) then return end
        DB().favVertical = not FavVertical()
        Mini.Layout()
    end)
    grip:SetScript("OnEnter", function(self)
        UI.ShowTip(self, T("Favourites"), T("Drag to move or dock. Right-click to rotate."), TH.gold)
    end)
    grip:SetScript("OnLeave", function() GameTooltip:Hide() end)

    f.favs = {}
    for i = 1, MAX do
        local b = Slot(f, SIZE)
        b:SetScript("OnClick", function(self, mouse)
            if not self.id then return end
            if mouse == "RightButton" then Mini.TogglePin(self.id) else Mini.Run(self.id, self) end
        end)
        b:SetScript("OnEnter", function(self)
            if self.id then OrderTip(self, self.id, self.slot, "Right-click: take it off the bar.") end
        end)
        b:SetScript("OnLeave", function() GameTooltip:Hide() end)
        ns.Shortcuts.EnableMacroDrag(b)
        f.favs[i] = b
    end
    local p = DB().favPos
    if p then f:SetPoint("TOPLEFT", UIParent, "BOTTOMLEFT", p.x, p.y)
    else f:SetPoint("CENTER", UIParent, "CENTER", 0, -230) end
    f:Hide()
end

---------------------------------------------------------------------------------------------------- key bindings
-- Bindings.xml calls this: a favourite slot, a single order, the panel on / off, full panel / mini bar.
function ForeverBotsPanel_Key(kind, arg)
    if not (A and bar) then return end
    if kind == "fav" then
        local id = Favs()[tonumber(arg) or 0]
        if not id then return end
        local btn
        for _, b in ipairs(favBar.favs) do if b.slot == tonumber(arg) then btn = b end end
        Mini.Run(id, btn)
    elseif kind == "pin" then
        local btn
        for _, b in ipairs(favBar.favs) do if b.id == arg then btn = b end end
        Mini.Run(arg, btn)
    elseif kind == "toggle" then
        if SlashCmdList and SlashCmdList.FBP then SlashCmdList.FBP("") end
    elseif kind == "mode" then
        if ns.SetMode then ns.SetMode(DB().mode == "mini" and "full" or "mini") end
    end
end

-- the names in Key Bindings -> AddOns, in the panel's language
local BIND_NAMES = {
    FBP_ATTACK = "Attack", FBP_PULL = "Pull", FBP_STOP = "Stop", FBP_FOLLOW = "Follow", FBP_STAY = "Stay",
    FBP_RETREAT = "Retreat", FBP_COME = "To Me", FBP_TOGGLE = "Show / hide the panel", FBP_MODE = "Full panel / mini bar",
}
local function NameBindings()
    _G.BINDING_HEADER_FBP = "ForeverBots Panel"
    for i = 1, MAX do _G["BINDING_NAME_FBP_FAV" .. i] = T("Mini bar: favourite %d"):format(i) end
    for k, v in pairs(BIND_NAMES) do _G["BINDING_NAME_" .. k] = T(v) end
end
NameBindings()

---------------------------------------------------------------------------------------------------- build
function Mini.Build()
    A, UI = ns.MiniAPI, ns.UI
    TH = UI.THEME
    RegisterSwitches()
    NameBindings()
    local f = CreateFrame("Frame", "ForeverBotsPanelMini", UIParent)
    bar = f
    f:SetFrameStrata("MEDIUM")
    f:SetClampedToScreen(true)
    f:SetMovable(true)
    f:EnableMouse(true)
    -- frame: 1px outline, dark fill, the gold hairline of the panel's windows along the top
    local bd = UI.Tex(f, "BACKGROUND", TH.border)
    bd:SetAllPoints()
    local bg = UI.Tex(f, "BORDER", TH.bg)
    bg:SetPoint("TOPLEFT", 1, -1)
    bg:SetPoint("BOTTOMRIGHT", -1, 1)
    local rule = UI.Tex(f, "ARTWORK", TH.gold, 0.75)
    rule:SetHeight(1)
    rule:SetPoint("TOPLEFT", 1, -1)
    rule:SetPoint("TOPRIGHT", -1, -1)

    -- the grip: drag it, right-click flips the bar; the group status dot
    local grip = CreateFrame("Button", nil, f)
    grip:RegisterForClicks("RightButtonUp")
    grip:RegisterForDrag("LeftButton")
    local gbg = UI.Tex(grip, "ARTWORK", TH.header)
    gbg:SetAllPoints()
    f.gline = UI.Tex(grip, "OVERLAY", TH.gold, 0.55)
    f.dot = UI.Tex(grip, "OVERLAY", TH.bad)
    f.dot:SetSize(6, 6)
    f.dot:SetPoint("CENTER", 0, 0)
    grip:SetScript("OnDragStart", function()
        if DB().locked then return end
        if InCombatLockdown and InCombatLockdown() then PrintT("the panel can't be moved in combat — move it after the fight.") return end
        Mini.Open(nil)
        f:StartMoving()
        f.dragging = true
        if FavSide() == false then
            f:SetScript("OnUpdate", function() ShowSnap(NearDock(favBar)) end)
        end
    end)
    grip:SetScript("OnDragStop", FinishMiniDrag)
    grip:SetScript("OnClick", function(_, mouse) if mouse == "RightButton" then Mini.SetVertical(not DB().miniVertical) end end)
    grip:SetScript("OnEnter", GripTip)
    grip:SetScript("OnLeave", function() if GameTooltip then GameTooltip:Hide() end end)
    f.grip = grip

    -- the categories
    f.cats = {}
    for i, cat in ipairs(CATEGORIES) do
        local c = Slot(f, CAT)
        c.key = cat.key
        c.icon:SetTexture(cat.icon)
        c.under = UI.Tex(f, "ARTWORK", { 1, 1, 1 }, 0.16)
        c:SetScript("OnClick", function()
            if fly then fly._clickSerial = fly._clickSerial + 1 end
            Mini.Open(cat.key)
        end)
        c:SetScript("OnEnter", function(self)
            GameTooltip:SetOwner(self, "ANCHOR_TOP")
            GameTooltip:SetText(T(cat.label), TH.gold[1], TH.gold[2], TH.gold[3])
            GameTooltip:AddLine(T("Click: its orders. Right-click an order there to pin it to the bar."), 1, 1, 1, true)
            GameTooltip:Show()
        end)
        c:SetScript("OnLeave", function() GameTooltip:Hide() end)
        f.cats[i] = c
    end

    -- the right (bottom) end: the full panel
    local full = UI.MakeIconButton(f, 22)
    local fo = UI.Tex(full, "ARTWORK", TH.muted)
    fo:SetSize(12, 9)
    fo:SetPoint("CENTER")
    local fi = UI.Tex(full, "OVERLAY", TH.bg)
    fi:SetSize(10, 5)
    fi:SetPoint("CENTER", 0, -1)
    full:SetScript("OnClick", function() Mini.Open(nil); ns.SetMode("full") end)
    full.tipFn = function(self) UI.ShowTip(self, T("Full Panel"), T("Back to the full panel. Command: /fbp full."), TH.gold) end
    f.full = full

    -- where it was (an older saved point is turned into the top left corner)
    local p = DB().miniPos
    if p and p.pt then f:SetPoint(p.pt, UIParent, p.rpt or p.pt, p.x or 0, p.y or 0)
    else f:SetPoint("CENTER", UIParent, "CENTER", 0, -180) end
    f:SetScale(DB().miniScale or 1.0)
    f:SetSize(300, SIZE + 2 * EDGE)
    f:Hide()
    BuildFavourites()
    f:SetScript("OnShow", function()
        Mini.SavePos()
        favBar:Show()
        Mini.Layout()
        A.RefreshStatus()
    end)
    f:SetScript("OnHide", function()
        FinishMiniDrag()
        FinishFavouriteDrag()
        favBar:Hide()
        if fly then Mini.Open(nil) end
    end)

    -- the language, key bindings and the end of a fight
    A.LangHooks[#A.LangHooks + 1] = function()
        NameBindings()
        Mini.Layout()
    end
    local ev = CreateFrame("Frame")
    ev:RegisterEvent("UPDATE_BINDINGS")
    ev:RegisterEvent("PLAYER_REGEN_ENABLED")
    ev:SetScript("OnEvent", function(_, event)
        if event == "PLAYER_REGEN_ENABLED" then
            if pendingDock then pendingDock = false; Mini.Dock() end
        else
            Mini.Refresh()
        end
    end)
    Mini.Layout()
    return f
end
