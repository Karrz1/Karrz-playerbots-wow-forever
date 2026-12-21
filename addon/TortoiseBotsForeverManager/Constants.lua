-- TortoiseBotsManager/Constants.lua
-- Single source of truth for dimensions, colors, timings, and UX strings.
-- Ported to the WoW Forever client for ForeverCore; see PORT-NOTES.md.

TortoiseBots = TortoiseBots or {}
local TB = TortoiseBots
TB.C = TB.C or {}

TB.C.VERSION = "1.2.0"

-- Author credit shown in the window header, the load message and /tbfm help.
-- Forks and repacks must keep it (see README "Credit").
TB.C.AUTHOR = "Sagiroth"
TB.C.SOURCE_URL = "https://gitlab.com/tortoisebots/TortoiseBotsForeverManager"

-- Addon/module protocol levels, separate from release numbers. PROTOCOL is
-- the level this addon understands; MIN_MODULE_PROTOCOL is the oldest module
-- level it works with (modules without TBM:PROTO count as 0). Raise them only
-- when a change truly needs the other side updated.
TB.C.PROTOCOL = 1
TB.C.MIN_MODULE_PROTOCOL = 0

-- Panel geometry — spacious control plane with left navigation rail.
TB.C.PANEL_W = 700
TB.C.PANEL_H = 520
TB.C.BOT_PANEL_W = 364
TB.C.NAV_W   = 112
TB.C.NAV_COLLAPSED_W = 40
TB.C.NAV_ROW_H = 22
TB.C.ROW_H   = 28
TB.C.ROW_N   = 9
TB.C.PAD     = 12  -- outer margin
TB.C.GAP_S   = 8   -- section gap
TB.C.GAP_BTN = 4   -- button gap

-- Column widths for the snapshot roster. The last-location column expands
-- inside the wider content pane so zone names stay legible.
TB.C.ROSTER_NAME_W = 114
TB.C.ROSTER_CLASS_W = 72
TB.C.ROSTER_STATUS_W = 144
TB.C.ROSTER_LOC_W = 114

TB.C.CLASS_NAMES = {
    [1] = "Warrior",
    [2] = "Paladin",
    [3] = "Hunter",
    [4] = "Rogue",
    [5] = "Priest",
    [6] = "Death Knight",
    [7] = "Shaman",
    [8] = "Mage",
    [9] = "Warlock",
    [11] = "Druid",
}

TB.C.CLASS_COLORS = {
    [1]  = { 0.78, 0.61, 0.43, hex = "ffc79c6e" }, -- Warrior (Tan)
    [2]  = { 0.96, 0.55, 0.73, hex = "fff58cba" }, -- Paladin (Pink)
    [3]  = { 0.67, 0.83, 0.45, hex = "ffabd473" }, -- Hunter (Green)
    [4]  = { 1.00, 0.96, 0.41, hex = "fffff569" }, -- Rogue (Yellow)
    [5]  = { 1.00, 1.00, 1.00, hex = "ffffffff" }, -- Priest (White)
    [6]  = { 0.77, 0.12, 0.23, hex = "ffc41f3b" }, -- Death Knight (Red)
    [7]  = { 0.00, 0.44, 0.87, hex = "ff0070de" }, -- Shaman (Blue)
    [8]  = { 0.41, 0.80, 0.94, hex = "ff69ccf0" }, -- Mage (Light Blue)
    [9]  = { 0.58, 0.51, 0.79, hex = "ff9482c9" }, -- Warlock (Purple)
    [11] = { 1.00, 0.49, 0.04, hex = "ffff7d0a" }, -- Druid (Orange)
}

-- Class icons from the character-creation art (4x4 grid), by class id.
TB.C.CLASS_ICON_FILE = "Interface\\Glues\\CharacterCreate\\UI-CharacterCreate-Classes"
TB.C.CLASS_ICON_TCOORDS = {
    [1]  = { 0, 0.25, 0, 0.25 },                -- Warrior
    [2]  = { 0, 0.25, 0.5, 0.75 },              -- Paladin
    [3]  = { 0, 0.25, 0.25, 0.5 },              -- Hunter
    [4]  = { 0.49609375, 0.7421875, 0, 0.25 },  -- Rogue
    [5]  = { 0.49609375, 0.7421875, 0.25, 0.5 },-- Priest
    [7]  = { 0.25, 0.49609375, 0.25, 0.5 },     -- Shaman
    [8]  = { 0.25, 0.49609375, 0, 0.25 },       -- Mage
    [9]  = { 0.7421875, 0.98828125, 0.25, 0.5 },-- Warlock
    [11] = { 0.7421875, 0.98828125, 0, 0.25 },  -- Druid
}

TB.C.CLASS_NAME_TO_ID = {
    Warrior = 1, WARRIOR = 1,
    Paladin = 2, PALADIN = 2,
    Hunter = 3, HUNTER = 3,
    Rogue = 4, ROGUE = 4,
    Priest = 5, PRIEST = 5,
    ["Death Knight"] = 6, DEATHKNIGHT = 6,
    Shaman = 7, SHAMAN = 7,
    Mage = 8, MAGE = 8,
    Warlock = 9, WARLOCK = 9,
    Druid = 11, DRUID = 11,
}

-- Single authoritative action definition table driving Actions tab and MiniBar.
TB.C.ACTION_DEFINITIONS = {
    -- Engage
    {
        id = "attack",
        intent = "attack",
        label = "Attack",
        section = "engage",
        needsEnemy = true,
        icon = "Interface\\Icons\\Ability_SteelMelee",
        tip = "Send your bots to attack your target (or you, if none selected).",
        mini = 1,
    },
    {
        id = "stop",
        intent = "stop",
        label = "Stop",
        section = "engage",
        icon = "Interface\\Icons\\Ability_Defend",
        tip = "Stop attacking, clear targets and return to formation.",
        mini = 2,
    },
    {
        id = "interrupt",
        intent = "interrupt",
        label = "Interrupt",
        section = "engage",
        needsEnemy = true,
        icon = "Interface\\Icons\\Ability_Kick",
        tip = "Order capable bots (Rogue Kick, Warrior Pummel, Mage Counterspell, etc.) to interrupt the target's current cast.",
        mini = 3,
    },
    {
        id = "flee",
        intent = "flee",
        label = "Flee",
        section = "engage",
        cap = "flee",
        icon = "Interface\\Icons\\Ability_Rogue_Sprint",
        tip = "Disengage immediately and run behind you, dropping combat priorities until commanded again.",
        mini = 4,
    },

    -- Pull & Focus
    {
        id = "pull",
        intent = "pull",
        label = "Pull",
        section = "pull",
        needsEnemy = true,
        pull = true,
        icon = "Interface\\Icons\\Ability_TrueShot",
        tip = "Tank body-pulls your target while other bots hold back.",
        mini = 5,
    },
    {
        id = "engage",
        intent = "engage",
        label = "Self pull",
        section = "pull",
        cap = "engage",
        icon = "Interface\\Icons\\Ability_Warrior_Charge",
        tip = "You pull the mob yourself: bots hold fire until your pull reaches them (or a few seconds after you enter combat).",
    },
    {
        id = "pullback",
        intent = "pullback",
        label = "Pullback",
        section = "pull",
        needsEnemy = true,
        pull = true,
        icon = "Interface\\Icons\\Ability_Hunter_AimedShot",
        tip = "Tank pulls your target and runs back to you before the party engages.",
        mini = 6,
    },
    {
        id = "focusSkull",
        intent = "focus skull",
        label = "Focus Skull",
        section = "pull",
        raidIcon = 8,
        tip = "All bots switch to and burn down the target marked with Skull.",
        mini = 7,
    },
    {
        id = "ccMoon",
        intent = "cc moon",
        label = "CC Mark",
        section = "pull",
        raidIcon = 5,
        custom = true,
        tip = "Assign crowd-control raid marks (Moon, Circle, Square, etc.) to specific bots by name.",
    },
    {
        id = "endPull",
        intent = "end pull",
        label = "End pull",
        section = "pull",
        icon = "Interface\\Icons\\INV_Misc_Note_01",
        tip = "Call off the current pull. The tank stops pulling and the party stands down.",
    },
    {
        id = "follow",
        intent = "follow",
        label = "Follow",
        section = "move",
        icon = "Interface\\Icons\\Ability_Tracking",
        tip = "Bots follow you in formation.",
        mini = 8,
    },
    {
        id = "stay",
        intent = "stay",
        label = "Stay",
        section = "move",
        icon = "Interface\\Icons\\Spell_Nature_TimeStop",
        tip = "Bots hold their current positions until ordered to move.",
        mini = 9,
    },
    {
        id = "come",
        intent = "come",
        label = "Come",
        section = "move",
        icon = "Interface\\Icons\\Spell_Arcane_PortalIronForge",
        tip = "Bots rush to your position and hold there.",
        mini = 10,
    },
    {
        id = "guard",
        intent = "guard",
        label = "Guard",
        section = "move",
        icon = "Interface\\Icons\\Ability_Warrior_DefensiveStance",
        tip = "Bots plant themselves where they stand and fight anything close.",
    },
    {
        id = "free",
        intent = "free",
        label = "Roam",
        section = "move",
        icon = "Interface\\Icons\\Spell_Nature_Swiftness",
        tip = "Bots leave their guard posts and move freely again.",
    },
    {
        id = "use",
        intent = "use",
        label = "Interact",
        section = "move",
        cap = "use-object",
        icon = "Interface\\Icons\\INV_Misc_Gear_01",
        tip = "Stand next to a lever, door, or chest: the bot walks over and interacts with it.",
    },

    -- Combat stances (Fight MOVE card pills)
    {
        id = "stanceNear",
        intent = "stance near",
        label = "Near",
        section = "stance",
        tip = "Default scrum: melee crowds close around the target.",
    },
    {
        id = "stanceTank",
        intent = "stance tank",
        label = "Tank",
        section = "stance",
        tip = "Tank goes toe-to-toe, turning the target away from the party.",
    },
    {
        id = "stanceTurnback",
        intent = "stance turnback",
        label = "Turnback",
        section = "stance",
        tip = "Melee holds the far side of the target, away from your casters.",
    },
    {
        id = "stanceBehind",
        intent = "stance behind",
        label = "Behind",
        section = "stance",
        tip = "Melee works the target's rear, clear of frontal cleaves.",
    },

    -- Party Switches
    {
        id = "aoe",
        intent = "aoe",
        label = "AoE",
        section = "switch",
        toggle = "aoe",
        icon = "Interface\\Icons\\Spell_Fire_FlameBlades",
        tip = "Area-of-effect spells for DPS bots. They still hold AoE next to a crowd-controlled mob.",
        mini = 11,
    },
    {
        id = "autocc",
        intent = "auto cc",
        label = "Auto CC",
        section = "switch",
        toggle = "autocc",
        icon = "Interface\\Icons\\Spell_Nature_Polymorph",
        tip = "Bots sheep/sap a loose add that hits your healer, on their own. Your CC marks always win.",
    },
    {
        id = "sap",
        intent = "sap",
        label = "Sap",
        section = "switch",
        toggle = "sap",
        icon = "Interface\\Icons\\Ability_Sap",
        tip = "Rogues open with Sap on the pull target while everyone else holds back. Needs a rogue in the party.",
    },
    {
        id = "spread",
        intent = "behavior spread",
        label = "Spread",
        section = "switch",
        toggle = "spread",
        send = "behavior",
        icon = "Interface\\Icons\\INV_Misc_GroupNeedMore",
        tip = "Bots keep their distance from each other to dodge enemy area damage.",
    },
    {
        id = "loot",
        intent = "loot",
        label = "Loot",
        section = "switch",
        toggle = "loot",
        icon = "Interface\\Icons\\INV_Misc_Bag_10",
        tip = "Bots loot corpses after a fight.",
    },

    -- Combat tactics (one-shot strategy orders)
    {
        id = "tacticKite",
        intent = "strategy ~kite",
        label = "Kite",
        section = "tactic",
        strategy = "~kite",
        icon = "Interface\\Icons\\Ability_Rogue_FleetFooted",
        tip = "Bots keep their distance from enemies while fighting.",
    },
    {
        id = "tacticMark",
        intent = "strategy ~mark rti",
        label = "Auto Mark",
        section = "tactic",
        strategy = "~mark rti",
        icon = "Interface\\Icons\\Ability_Hunter_SniperShot",
        tip = "Bots mark the next target with Skull on their own when the fight starts.",
    },
    {
        id = "tacticFocus",
        intent = "strategy ~focus",
        label = "Focus Fire",
        section = "tactic",
        strategy = "~focus",
        icon = "Interface\\Icons\\Ability_Hunter_AimedShot",
        tip = "Every DPS bot burns down one target instead of spreading damage.",
    },
    {
        id = "tacticAoeFear",
        intent = "strategy ~aoe fear",
        label = "AoE Fear",
        section = "tactic",
        strategy = "~aoe fear",
        icon = "Interface\\Icons\\Spell_Shadow_DeathScream",
        tip = "Bots may use fear effects against groups. Held back inside instances.",
    },
    -- Rest, Repair & Train (Camp)
    {
        id = "rest",
        intent = "rest",
        label = "Rest",
        section = "rest",
        icon = "Interface\\Icons\\INV_Drink_07",
        tip = "Order bots to eat and drink until full.",
    },
    {
        id = "ready",
        intent = "ready",
        label = "Ready Check",
        section = "rest",
        icon = "Interface\\Icons\\Spell_Holy_PrayerOfFortitude",
        tip = "Check if bots have sufficient health, mana, and no critical debuffs.",
    },
    {
        id = "repair",
        intent = "repair",
        label = "Repair",
        section = "rest",
        icon = "Interface\\Icons\\Trade_BlackSmithing",
        tip = "Bots repair their gear at a nearby repair npc, including a field repair bot.",
    },
    {
        id = "sell",
        intent = "sell",
        label = "Sell junk",
        section = "rest",
        icon = "Interface\\Icons\\INV_Misc_Coin_02",
        tip = "Bots vendor grey quality items and junk in their bags.",
    },
    {
        id = "learn",
        intent = "learn",
        label = "Train",
        section = "rest",
        icon = "Interface\\Icons\\INV_Misc_Book_09",
        tip = "Bots learn available class spells and skills from your targeted trainer.",
    },
    {
        id = "downtime",
        intent = "downtime",
        label = "Downtime",
        section = "rest",
        cap = "downtime",
        icon = "Interface\\Icons\\INV_Misc_Rune_01",
        tip = "Send this alt to its class trainer, vendor and repair, then back to you.",
    },
    {
        id = "release",
        intent = "release",
        label = "Release",
        section = "rest",
        death = true,
        icon = "Interface\\Icons\\Spell_Holy_Resurrection",
        tip = "Order dead bots to release spirit, or ghosts to run back to their corpses.",
    },
    {
        id = "rebuff",
        intent = "rebuff",
        label = "Rebuff",
        section = "rest",
        icon = "Interface\\Icons\\Spell_Holy_GreaterBlessingofKings",
        tip = "Bots re-cast missing group buffs out of combat.",
    },
    {
        id = "resetTactics",
        intent = "strategy reset",
        label = "Reset tactics",
        section = "rest",
        strategy = true,
        icon = "Interface\\Icons\\INV_Misc_Note_01",
        tip = "Clear custom combat and non-combat strategy changes back to defaults.",
    },
    {
        id = "totem",
        intent = "totem party drop",
        label = "Drop totems",
        section = "rest",
        totem = true,
        cap = "totem",
        icon = "Interface\\Icons\\Spell_Nature_StoneClawTotem",
        tip = "Shaman bots drop their configured totems now.",
    },
    {
        id = "raidReady",
        intent = "raid ready",
        label = "Raid ready",
        section = "rest",
        custom = true,
        icon = "Interface\\Icons\\INV_Misc_Horn_02",
        tip = "Prepare your own bots for a raid: invite online bots, convert party to raid, summon far bots, apply formation/layout, and run a ready check. Click again while running to cancel.",
    },
    {
        id = "grind",
        intent = "strategy +grind",
        label = "Grind",
        section = "quests",
        strategy = true,
        icon = "Interface\\Icons\\Ability_MeleeDamage",
        tip = "Bots roam and grind mobs on their own. Click again to stop.",
    },
}

TB.C.ACTIONS_BY_ID = {}
TB.C.ACTIONS_BY_INTENT = {}
for _, def in ipairs(TB.C.ACTION_DEFINITIONS) do
    TB.C.ACTIONS_BY_ID[def.id] = def
    TB.C.ACTIONS_BY_INTENT[def.intent] = def
end

function TB.GetActionDefinition(idOrIntent)
    return (TB.C and TB.C.ACTIONS_BY_ID and TB.C.ACTIONS_BY_ID[idOrIntent])
        or (TB.C and TB.C.ACTIONS_BY_INTENT and TB.C.ACTIONS_BY_INTENT[idOrIntent])
end


-- Derived tables for backwards compatibility with tests and external callers.
-- All data is driven directly by TB.C.ACTION_DEFINITIONS above.
TB.C.ACTION_ICONS = {}
for _, def in ipairs(TB.C.ACTION_DEFINITIONS) do
    if def.icon then
        TB.C.ACTION_ICONS[def.intent] = def.icon
    elseif def.raidIcon then
        TB.C.ACTION_ICONS[def.intent] = "Interface\\TargetingFrame\\UI-RaidTargetingIcon_" .. def.raidIcon
    end
end
TB.C.ACTION_ICONS.hold = "Interface\\Icons\\Spell_Nature_Slow"

TB.C.ACTION_LABELS = {
    ["corpse run"]         = "Corpse run",
    ["focus"]              = "Focus mark",
    ["focus status"]       = "Focus mark",
    ["raid status"]        = "Raid status",
    ["raid tankface"]      = "Tank face",
    ["raid douse"]         = "Douse runes",
    ["item equip"]         = "Equip",
    ["item unequip"]       = "Unequip",
    ["item give"]          = "Give",
    ["item trade"]         = "Trade",
    ["service portal"]     = "Portal",
    ["blessing"]           = "Blessing",
    ["blessing status"]    = "Blessings",
    ["cast Disenchant"]    = "Disenchant",
    ["sendmail"]           = "Send by mail",
    ["bank"]               = "Put to bank",
    ["destroy"]            = "Destroy",
    inv                    = "Bags",
    lootlog                = "Loot history",
    order                  = "Order",
    stance                 = "Stance",
    hold                   = "Come",
    ["strategy +grind"]    = "Grind",
    ["strategy -grind"]    = "Grind",
    ["strategy reset"]     = "Reset tactics",
    ["commander bind"]     = "Bind party",
    ["commander unbind"]   = "Unbind party",
    ["commander status"]   = "Party status",
    ["run list"]           = "Dungeon plans",
    ["run start"]          = "Run start",
    ["run pause"]          = "Run pause",
    ["run resume"]         = "Run resume",
    ["run skip"]           = "Run skip",
    ["run stop"]           = "Run stop",
    ["run status"]         = "Run status",
}
for _, def in ipairs(TB.C.ACTION_DEFINITIONS) do
    TB.C.ACTION_LABELS[def.intent] = def.label
end

TB.C.PARTY_TOGGLES = {}
for _, def in ipairs(TB.C.ACTION_DEFINITIONS) do
    if def.toggle then
        table.insert(TB.C.PARTY_TOGGLES, {
            key    = def.toggle,
            intent = def.intent,
            label  = def.label,
            tip    = def.tip,
            send   = def.send,
        })
    end
end

-- Per-bot behaviour toggles in the bot panel (`.bot behavior <bot> <key>`).
-- `mana` limits a toggle to classes that use mana, `class` to one class id.
-- `optional` hides it until the server reports the key (older servers do not).
-- `spec` shows it only while the bot fights in that kind of spec ("heal" or
-- "dps", read from the BOTSTATE specs; see TB.BotSpecKind).
TB.C.BEHAVIORS = {
    { key = "loot",     label = "Loot corpses", tip = "Loot corpses after a fight." },
    { key = "aoe",      label = "AoE spells",   tip = "Use area-of-effect abilities (held back next to crowd-controlled mobs)." },
    { key = "autocc",   label = "Auto CC",      tip = "Crowd-control a loose add that hits your healer, on its own. Your CC marks always win." },
    { key = "savemana", label = "Save mana",    tip = "Wait longer between repeated casts to stretch mana on long fights.", mana = true },
    { key = "boost",    label = "Cooldowns",    tip = "Use big offensive cooldowns during fights." },
    { key = "threat",   label = "Watch threat", tip = "Ease off damage when close to pulling aggro from the tank." },
    { key = "potions",  label = "Potions",    tip = "Drink healing and mana potions when low." },
    { key = "mimic",    label = "Mimic",      tip = "Copy your consumable use (food, drink, potions) on this bot." },
    { key = "spread",   label = "Spread out", tip = "Keep distance from nearby party members instead of stacking." },
    { key = "hold",     label = "Hold position", tip = "Keep following and fighting, but never run from enemies on its own: no fleeing, kiting or stepping back for casting room. Still steps out of ground effects.", optional = true },
    { key = "offheal",  label = "Off-heal", tip = "Damage spec: stop attacking and heal an ally who drops low. A spec change sets the spec's default again.", optional = true, spec = "dps" },
    { key = "offdps",   label = "Off-DPS",  tip = "Healer: attack while nobody needs healing; healing always wins. A spec change sets the spec's default again.", optional = true, spec = "heal" },
    { key = "noblink",  label = "No dungeon Blink", tip = "Never cast Blink inside dungeons and raids, where it can land in the next pack. Blink still works outdoors.", optional = true, class = 8 },
}
TB.C.NO_MANA_CLASSES = { [1] = true, [4] = true } -- Warrior, Rogue

-- Shaman totems (`.bot totem <bot> <slot> <totem>`): the slots, each slot's
-- totems in the server's order, and the drop modes.
TB.C.TOTEM_SLOTS = { "earth", "fire", "water", "air" }
TB.C.TOTEM_SLOT_LABELS = { earth = "Earth", fire = "Fire", water = "Water", air = "Air" }
TB.C.TOTEMS = {
    earth = { "stoneclaw totem", "stoneskin totem", "earthbind totem", "strength of earth totem", "tremor totem" },
    fire  = { "searing totem", "magma totem", "fire nova totem", "flametongue totem", "fire resistance totem",
              "frost resistance totem" },
    water = { "healing stream totem", "mana spring totem", "mana tide totem", "poison cleansing totem",
              "disease cleansing totem", "fire resistance totem" },
    air   = { "windfury totem", "grace of air totem", "tranquil air totem", "grounding totem", "windwall totem",
              "nature resistance totem" },
}
TB.C.TOTEM_MODES = { "auto", "prepull", "manual" }
TB.C.TOTEM_MODE_LABELS = { auto = "Auto", prepull = "Before the pull", manual = "Only on order" }
-- Presets a fresh install starts with; the player can overwrite or delete them.
TB.C.TOTEM_PRESETS_DEFAULT = {
    { name = "Melee group", earth = "strength of earth totem", fire = "searing totem",
      water = "mana spring totem", air = "windfury totem" },
    { name = "Caster group", earth = "stoneskin totem", fire = "searing totem",
      water = "mana spring totem", air = "grace of air totem" },
}

-- Paladin blessings (`.bot blessing <bot> <class> <blessing|auto>`): the
-- blessings, their icons, and the class words in grid order.
TB.C.BLESSINGS = { "might", "wisdom", "kings", "salvation", "sanctuary", "light" }
TB.C.BLESSING_LABELS = { might = "Might", wisdom = "Wisdom", kings = "Kings", salvation = "Salvation",
    sanctuary = "Sanctuary", light = "Light" }
TB.C.BLESSING_ICONS = {
    might = "Interface\\Icons\\Spell_Holy_FistOfJustice",
    wisdom = "Interface\\Icons\\Spell_Holy_SealOfWisdom",
    kings = "Interface\\Icons\\Spell_Magic_MageArmor",
    salvation = "Interface\\Icons\\Spell_Holy_SealOfSalvation",
    sanctuary = "Interface\\Icons\\Spell_Nature_LightningShield",
    light = "Interface\\Icons\\Spell_Holy_PrayerOfHealing02",
}
TB.C.BLESSING_CLASSES = {
    { word = "warrior", id = 1 }, { word = "paladin", id = 2 }, { word = "hunter", id = 3 },
    { word = "rogue", id = 4 }, { word = "priest", id = 5 }, { word = "shaman", id = 7 },
    { word = "mage", id = 8 }, { word = "warlock", id = 9 }, { word = "druid", id = 11 },
}

-- Movement labels for the TBM:BOTSTATE "move" field.
TB.C.MOVEMENT_LABELS = {
    follow = "Following",
    stay = "Staying",
    guard = "Guarding",
    free = "Free",
    flee = "Fleeing (passive)",
}

-- Paper-doll layout for the bot panel. Numbers are server equipment slots
-- (EQUIPMENT_SLOT_*); `empty` is the client's empty-slot texture name.
TB.C.GEAR_LEFT = {
    { slot = 0,  label = "Head",      empty = "Head" },
    { slot = 1,  label = "Neck",      empty = "Neck" },
    { slot = 2,  label = "Shoulder",  empty = "Shoulder" },
    { slot = 14, label = "Back",      empty = "Chest" },
    { slot = 4,  label = "Chest",     empty = "Chest" },
    { slot = 3,  label = "Shirt",     empty = "Shirt" },
    { slot = 18, label = "Tabard",    empty = "Tabard" },
    { slot = 8,  label = "Wrist",     empty = "Wrists" },
}
TB.C.GEAR_RIGHT = {
    { slot = 9,  label = "Hands",     empty = "Hands" },
    { slot = 5,  label = "Waist",     empty = "Waist" },
    { slot = 6,  label = "Legs",      empty = "Legs" },
    { slot = 7,  label = "Feet",      empty = "Feet" },
    { slot = 10, label = "Ring",      empty = "Finger" },
    { slot = 11, label = "Ring",      empty = "Finger" },
    { slot = 12, label = "Trinket",   empty = "Trinket" },
    { slot = 13, label = "Trinket",   empty = "Trinket" },
}
TB.C.GEAR_BOTTOM = {
    { slot = 15, label = "Main hand", empty = "MainHand" },
    { slot = 16, label = "Off hand",  empty = "SecondaryHand" },
    { slot = 17, label = "Ranged",    empty = "Ranged" },
}

-- Raid icons use the client's 1-based texture numbering. The server stores
-- the matching lowercase name as each bot's CC preference.
TB.C.CC_MARKS = {
    { id = "moon",    label = "Moon",    icon = 5 },
    { id = "circle",  label = "Circle",  icon = 2 },
    { id = "square",  label = "Square",  icon = 6 },
    { id = "cross",   label = "Cross",   icon = 7 },
    { id = "triangle",label = "Triangle",icon = 4 },
    { id = "diamond", label = "Diamond", icon = 3 },
    { id = "star",    label = "Star",    icon = 1 },
    { id = "skull",   label = "Skull",   icon = 8 },
}
TB.C.CC_MARK_LABELS = {}
TB.C.CC_MARK_ICONS = {}
for _, mark in ipairs(TB.C.CC_MARKS or {}) do
    TB.C.CC_MARK_LABELS[mark.id] = mark.label
    TB.C.CC_MARK_ICONS[mark.id] = mark.icon
end

TB.C.FORMATIONS = {
    { id = "shield", label = "Shield", tip = "Dungeon standard: tank in front, melee on the flanks, healers behind." },
    { id = "near",   label = "Near",   tip = "Tight stack close to you, for narrow corridors and sneaking past patrols." },
    { id = "queue",  label = "Queue",  tip = "Single file behind you, for bridges and ledges." },
    { id = "arrow",  label = "Arrow",  tip = "V-shaped wedge pointing forward, for open ground." },
    { id = "circle", label = "Circle", tip = "Ring around you, facing out." },
    { id = "line",    label = "Line",    tip = "Side by side in one line with you in the middle, for open ground." },
    { id = "far",     label = "Far",     tip = "Loose spread at maximum leash range, for open-world pulling." },
    { id = "melee",   label = "Melee",   tip = "Melee stack on the tank's target, ranged hang back." },
    { id = "chaos",   label = "Chaos",   tip = "Scattered skirmish spread with no fixed shape." },
    { id = "default", label = "Default", tip = "Server default spacing, before any formation order." },
}

-- Addon command transport (server side: host/BotAddonAdapter.cpp).
-- The prefix carries both directions; the channel is what SendAddonMessage
-- takes while the server advertises TBM:TRANSPORT|party.
TB.C.ADDON_PREFIX    = "TBM"
TB.C.ADDON_TRANSPORT = "PARTY"

-- Throttle / poll
TB.C.SEND_DELAY      = 0.35  -- min seconds between requests ("addon" or ".bot …")
TB.C.HANDSHAKE_RETRIES = { 2, 5, 15, 60 } -- seconds between handshake retries
TB.C.HANDSHAKE_TIMEOUT = 15 -- seconds before the status line says the server is not answering
TB.C.HANDSHAKE_GROUP_DEBOUNCE = 0.5 -- seconds to coalesce group roster updates
TB.C.HANDSHAKE_CHECK_TIMEOUT = 3 -- seconds without a reply before a periodic poll triggers a resync
TB.C.POLL_QUEUE_TIMEOUT = 3 -- seconds a queued roster poll waits for the send queue
TB.C.POLL_RETRY = 2 -- seconds before a failed roster poll is tried again
TB.C.LIST_THROTTLE   = 5     -- hard throttle for .bot roster
TB.C.ROSTER_THROTTLE = TB.C.LIST_THROTTLE
TB.C.POLL_PANEL_IV   = 8     -- poll every N sec while panel open
TB.C.POLL_HIDDEN_IV  = 20    -- while hidden, if autoPoll
TB.C.POLL_AFTER_CMD  = 1.4   -- poll soon after any lifecycle command
TB.C.POLL_AFTER_ADD  = 2.0
TB.C.ADD_TIMEOUT     = 30    -- seconds without login confirmation
TB.C.REMOVE_TIMEOUT  = 15    -- seconds without removal confirmation
TB.C.ACTION_TIMEOUT  = 8     -- seconds for a named action acknowledgement
TB.C.ACTION_FLASH    = 1.5   -- seconds a green/red answer flash stays on a button

-- Adjustable pull timers: DPS delay before pull, join delay before
-- pullback. Persisted per character in SavedVariables, 0-60 s step 1.
TB.C.PULL_DELAY_DEFAULT = 10
TB.C.PULLBACK_DELAY_DEFAULT = 3
TB.C.PULL_DELAY_MIN = 0
TB.C.PULL_DELAY_MAX = 60
TB.C.INVITE_ACCEPT_TIMEOUT = 20 -- seconds for a sent native invite to become group membership
TB.C.SUMMON_SETTLE   = 15    -- accepted summon stays visibly pending while teleport completes
TB.C.RAID_READY_SETTLE = 4   -- seconds to wait after summons before running ready check
TB.C.POLL_WAIT       = 1.2   -- seconds before reconciling a list snapshot
TB.C.POLL_NO_REPLY_LIMIT = 2 -- consecutive silent polls before Unknown

-- Minimap
TB.C.MINIMAP_DEFAULT = { x = 52, y = 52 }

-- Colors (r,g,b) — Tortoise palette
TB.C.COLOR = {
    gold   = { 0.95, 0.72, 0.28 },
    text   = { 0.92, 0.90, 0.84 },
    muted  = { 0.62, 0.60, 0.56 },
    green  = { 0.30, 0.90, 0.45 },
    red    = { 1.00, 0.34, 0.28 },
    yellow = { 1.00, 0.82, 0.10 },
    blue   = { 0.42, 0.76, 1.00 },
    bg     = { 0.025, 0.032, 0.045 },
    accent = { 0.78, 0.53, 0.14 },
    accentHi = { 0.95, 0.72, 0.28 },
    faint  = { 0.42, 0.41, 0.39 },
    title  = { 0.86, 0.69, 0.36 },  -- section titles: a quieter gold
}

-- Shipped glyph textures (white, tinted with SetVertexColor); see tools/make_media.py.
TB.C.MEDIA = "Interface\\AddOns\\TortoiseBotsForeverManager\\Media\\"

-- Surfaces of the flat theme: one 1px frame on a solid fill, a lighter step
-- per depth (window, header band, card, row). { r, g, b, a }.
TB.C.THEME = {
    window     = { 0.051, 0.055, 0.063, 0.97 },
    windowEdge = { 0.22, 0.20, 0.17, 1 },
    header     = { 0.082, 0.086, 0.098, 1 },
    card       = { 0.078, 0.082, 0.094, 0.94 },
    cardEdge   = { 0.155, 0.155, 0.165, 1 },
    row        = { 0.082, 0.086, 0.098, 0.96 },
    rowEdge    = { 0.13, 0.13, 0.14, 1 },
    rowSel     = { 0.20, 0.155, 0.07, 0.96 },
    rowSelEdge = { 0.70, 0.53, 0.20, 1 },
    hairline   = { 1, 1, 1, 0.07 },
    input      = { 0.035, 0.038, 0.045, 1 },
    inputEdge  = { 0.22, 0.22, 0.24, 1 },
}

-- Status
TB.C.STATUS = {
    OFFLINE        = "offline",
    OFFLINE_PENDING= "offline-pending",
    UNKNOWN        = "unknown",
    FAILED         = "failed",
    QUEUED         = "queued",
    STARTING       = "starting",
    ONLINE         = "online",
    COMMANDING     = "commanding",
    SUMMONING      = "summoning",
    INVITING       = "inviting",
    KICKING        = "kicking",
    REMOVING       = "removing",
}

-- Full server-supported formation IDs (the pill row exposes the structured
-- subset above). Kept under a separate key so it never clobbers
-- TB.C.FORMATIONS metadata ({ id, label, tip }).
TB.C.FORMATION_IDS = {
    "default", "melee", "queue", "chaos", "circle",
    "line", "shield", "arrow", "near", "far",
}

-- Server feature flags shown in the Server features panel. Each entry is a
-- capability the addon gates UI on: when the server does not advertise it
-- (or its switch is off), the controls are hidden and named here with a
-- short description and the server setting that enables it.
TB.C.SERVER_FEATURES = {
    { id = "hiring", label = "Companion hiring",
      desc = "Hire temporary companions to fill your party.",
      unlock = "Turn on: AiPlayerbot.HireEnabled = 1" },
    { id = "hire-anywhere", label = "Hire anywhere",
      desc = "Hire companions from anywhere, not only at an inn.",
      unlock = "Turn on: AiPlayerbot.HireAnywhere = 1" },
    { id = "hire-raid", label = "Raid hire",
      desc = "Hire a whole raid of companions in one go.",
      unlock = "Turn on: TortoiseBots.Raid.Enable = 1 (and HireAnywhere)" },
    { id = "downtime", label = "Downtime errands",
      desc = "Send your own alt to train, sell junk and repair.",
      unlock = "Turn on: TortoiseBots.World.Downtime = 1" },
    { id = "autogear", label = "AutoGear",
      desc = "Upgrade your bots' gear from bags and the gear pool.",
      unlock = "Turn on: AiPlayerbot.OwnedBotAutogearEnabled = 1" },
    { id = "upkeep", label = "Upkeep",
      desc = "Restock a bot with food, drink, reagents and repairs.",
      unlock = "Turn on: AiPlayerbot.OwnedBotMaintenanceEnabled = 1" },
    { id = "armory", label = "Armory",
      desc = "See each bot's spec, role, hit, defense and enchant gaps.",
      unlock = "Ask the server admin." },
    { id = "loot-log", label = "Loot history",
      desc = "See what your bots looted and how they rolled.",
      unlock = "Ask the server admin." },
    { id = "dungeon-run", label = "Dungeon runs",
      desc = "Let a bot party clear a dungeon plan on its own.",
      unlock = "Turn on: AiPlayerbot.DungeonSelfClear = 1" },
    { id = "dungeon-teleport", label = "Dungeon teleport",
      desc = "Teleport you and your bots to a dungeon's meeting stone.",
      unlock = "Turn on: TortoiseBots.Player.DungeonTeleport = 1" },
    { id = "focus-mark", label = "Focus mark",
      desc = "Pick the raid mark each bot attacks first.",
      unlock = "Ask the server admin." },
    { id = "engage", label = "Engage",
      desc = "Hold the party while the tank pulls and runs back.",
      unlock = "Ask the server admin." },
    { id = "flee", label = "Flee",
      desc = "Order the party to stop fighting and run after you.",
      unlock = "Ask the server admin." },
    { id = "use-object", label = "Use object",
      desc = "Send a bot to use a nearby quest object.",
      unlock = "Ask the server admin." },
    { id = "guild-orders", label = "Guild orders",
      desc = "Send guild bots to farm, craft or buy items.",
      unlock = "Ask the server admin." },
    { id = "professions", label = "Professions",
      desc = "See each bot's trade skills and recipes.",
      unlock = "Ask the server admin." },
    { id = "inventory", label = "Inventory",
      desc = "See and manage what each bot wears and carries.",
      unlock = "Ask the server admin." },
    { id = "choice", label = "Class choices",
      desc = "Pick a paladin aura, hunter aspect or weapon poison.",
      unlock = "Ask the server admin." },
    { id = "totem", label = "Totem sets",
      desc = "Pick which totems a shaman bot drops.",
      unlock = "Ask the server admin." },
    { id = "blessing", label = "Blessings",
      desc = "Pick paladin blessings for each class and player.",
      unlock = "Ask the server admin." },
    { id = "blessing-player", label = "Player blessings",
      desc = "Set personal blessings for one player.",
      unlock = "Ask the server admin." },
    { id = "service", label = "Conjured goods",
      desc = "Ask a mage or warlock for conjured goods and portals.",
      unlock = "Ask the server admin." },
    { id = "pull-seconds", label = "Pull timers",
      desc = "Set how long the party waits before joining a pull.",
      unlock = "Ask the server admin." },
}
