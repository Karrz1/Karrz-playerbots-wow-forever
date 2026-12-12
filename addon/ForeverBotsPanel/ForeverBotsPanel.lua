-- ForeverBots Panel — movable bot orders panel, v2.11.0 (formerly FBPanelEN).
-- Companion addon for ForeverBots on WoW Forever servers (PlayerbotV2).
-- Credits: Tempritscher
--
-- How it works:
--   * Group orders (pull, follow, formation ...) go out as a hidden addon message with the
--     "FBOTS" prefix on the party/raid channel, like ForeverBots does (nothing appears in
--     chat; addon messages are NOT blocked in combat).
--   * If the addon message could not be sent, the order goes as a regular line to
--     party/raid chat. In combat the client blocks chat sent from addon code, so the line
--     is placed into the chat box — just press Enter (no order lost).
--   * "Whisper" orders (mount, sit, interrupt ...) are whispered to your TARGET, which must
--     be a member of your group (so you never whisper a stranger by accident).
--   * The panel is a normal (non-secure) frame: it can be moved and pinned any time.
--   * The panel does not spam chat: the last order is quietly shown in the header.
--     Chat confirmations can be enabled separately: /fbp echo on (off by default).
--
-- Languages: the last tab (flag / code on the right) lists every language of the WoW client:
--   enUS, enGB, deDE, esES, esMX, frFR, itIT, koKR, ptBR, ruRU, zhCN, zhTW. Click one and the whole
--   panel switches. Only the TEXT changes: the words sent to the server (pull, follow, ...) are always
--   the English ones. The first start uses the client's own language (English if it is not supported);
--   the choice is saved. The translations live in ForeverBotsPanel_Locales.lua (key = the English text).
--
-- Discord: the Discord button in the header (and in the language tab) opens a small window with the
--   invite link; press Ctrl+C to copy it (an addon cannot open a web page by itself).
--
-- UI: flat dark panel, six tabs (ORDERS / UTILITY / GROUP / TANKS / BOT / language), colour-coded
-- sections, stance / formation / spacing switches, follow-distance slider, raid-icon assign
-- row. Colours, sections and buttons live in THEME / PAGES below — easy to tweak.
--
-- Commands: /fbp — show/hide; /fbp lock | unlock; /fbp collapse; /fbp reset;
--           /fbp scale 0.6-1.5; /fbp echo on|off; /fbp lang <code>; /fbp help

local ADDON_NAME, ns = ...
ns = ns or {}

local PREFIX  = "FBOTS"          -- same prefix as ForeverBots (ForeverBots.lua:300)
local VERSION = (C_AddOns and C_AddOns.GetAddOnMetadata or GetAddOnMetadata)(ADDON_NAME, "Version") or "2.11.0"   -- from the .toc, so every window shows the same
ns.VERSION = VERSION
local CREDITS = "Tempritscher"

local DB
local DEFAULTS = {
    locked = false, scale = 0.9, echo = false, shown = true, collapsed = false,
    stance = 1, page = 1, distance = 8, markRole = 1, pos = nil, lang = nil,
    addRole = 3, addGear = 1, finderRole = 1, placeShape = 2, placeGap = 2, placeWho = 1,
    mode = "full", miniPos = nil, minimapHide = false, minimapAngle = 215, miniScale = 1.0, onTop = false,
    markBar = 2, markPos = nil,     -- raid marker bar: 1 off, 2 with the mini bar, 3 always
    miniFav = nil,              -- the mini bar's buttons (ids, see Pin); nil = the default set
    miniVertical = false, markDock = true, miniKeys = true,   -- mini bar: upright, marker bar docked (markSide: its edge), key names on icons
    -- formation / spacing start empty: the panel can't know the server-side state
}

---------------------------------------------------------------------------------------------------- theme
local THEME = {
    bg      = { 0.055, 0.063, 0.082, 0.95 },   -- panel background
    border  = { 0.170, 0.190, 0.240, 1 },      -- 1px outlines
    header  = { 0.085, 0.095, 0.125, 1 },      -- title bar
    btn     = { 0.115, 0.130, 0.165, 1 },      -- button fill
    text    = { 0.900, 0.920, 0.950 },
    muted   = { 0.520, 0.560, 0.630 },
    gold    = { 0.830, 0.640, 0.300 },
    ok      = { 0.360, 0.780, 0.520 },
    bad     = { 0.880, 0.340, 0.340 },
    info    = "9fd4ff",                        -- colour of order hints / last order (hex)
}

local RED    = { 0.880, 0.360, 0.330 }
local BLUE   = { 0.330, 0.600, 0.920 }
local AMBER  = { 0.940, 0.640, 0.240 }
local GREEN  = { 0.380, 0.760, 0.550 }
local VIOLET = { 0.690, 0.560, 0.920 }
local TEAL   = { 0.330, 0.750, 0.800 }
local GREY   = { 0.620, 0.650, 0.720 }
local DISCORD = { 0.345, 0.396, 0.949 }
local DISCORD_URL = "https://discord.gg/QJBM6tR3E4"
local DISCORD_TIP = "Join the project Discord. A window opens with the invite link: press Ctrl+C to copy it, then paste it into your browser."
local LANG_TIP = "Choose the language of the panel. Only the panel's text changes: the orders sent to the server stay in English."

---------------------------------------------------------------------------------------------------- languages
-- Every text of the panel is written in English in this file. For another language the English text is looked up in
-- FBP_LOCALES[<translation>] (file ForeverBotsPanel_Locales.lua, key = the English text); a text that is missing there is
-- simply shown in English. The words that are SENT to the server (pull, follow, ...) never go through T().
-- The translations are first drafts made without a native proofreader: please correct them in that file.
local LANGS = {   -- order = order in the language tab. code = WoW client locale; tr = translation table it uses
    { code = "enUS", name = "English (US)",   short = "EN", flag = "us" },
    { code = "enGB", name = "English (UK)",   short = "GB", flag = "gb" },
    { code = "deDE", name = "Deutsch",        short = "DE", flag = "de", tr = "deDE" },
    { code = "esES", name = "Español (ES)",   short = "ES", flag = "es", tr = "esES" },
    { code = "esMX", name = "Español (MX)",   short = "MX", flag = "mx", tr = "esES" },
    { code = "frFR", name = "Français",       short = "FR", flag = "fr", tr = "frFR" },
    { code = "itIT", name = "Italiano",       short = "IT", flag = "it", tr = "itIT" },
    { code = "koKR", name = "한국어",          short = "KO", flag = "kr", tr = "koKR" },
    { code = "ptBR", name = "Português (BR)", short = "BR", flag = "br", tr = "ptBR" },
    { code = "ruRU", name = "Русский",        short = "RU", flag = "ru", tr = "ruRU" },
    { code = "zhCN", name = "简体中文",        short = "CN", flag = "cn", tr = "zhCN" },
    { code = "zhTW", name = "繁體中文",        short = "TW", flag = "tw", tr = "zhTW" },
}
local LANG_BY_CODE = {}
for _, l in ipairs(LANGS) do LANG_BY_CODE[l.code] = l end

local lang = "enUS"                   -- current language code (DB.lang)
local LOCALES = FBP_LOCALES or {}

local function T(s)
    local l = LANG_BY_CODE[lang]
    local tbl = l and l.tr and LOCALES[l.tr]
    return (tbl and tbl[s]) or s
end

-- /fbp lang <x>: x may be a full code (dede), a short code (de, mx, br, cn ...) or a common name
local LANG_ALIASES = {
    us = "enUS", en = "enUS", english = "enUS", uk = "enGB", gb = "enGB",
    de = "deDE", german = "deDE", deutsch = "deDE", es = "esES", spanish = "esES", mx = "esMX",
    fr = "frFR", french = "frFR", it = "itIT", italian = "itIT", ko = "koKR", kr = "koKR", korean = "koKR",
    pt = "ptBR", br = "ptBR", ru = "ruRU", russian = "ruRU", cn = "zhCN", zh = "zhCN", chinese = "zhCN", tw = "zhTW",
}
local function FindLang(s)
    if not s or s == "" then return nil end
    s = s:lower()
    if LANG_ALIASES[s] then return LANG_ALIASES[s] end
    for _, l in ipairs(LANGS) do
        if l.code:lower() == s then return l.code end
    end
    return nil
end

---------------------------------------------------------------------------------------------------- content
-- O(word, label, tip [, span [, whisper]])
--   word    the exact word sent (see the Bot Commands Cheat Sheet) — never translated
--   label   button text (English; translated through RU)
--   span    grid columns the button takes (default 1, grid has 4 columns)
--   whisper true = whispered to your targeted bot instead of sent to the group
--   chat    true = sent as a normal party/raid chat line (words the server does not take as an addon message)
local function O(word, label, tip, span, whisper, chat)
    return { word = word, label = label, tip = tip, span = span, whisper = whisper, chat = chat }
end

-- F(label, tip, fn [, span [, wordFn [, needsGroup]]]): a button with its own action (TEAM tab, Positions).
--   wordFn  returns what is sent, for the tooltip; needsGroup = the button is dimmed without a group
local function F(label, tip, fn, span, wordFn, needsGroup)
    return { label = label, tip = tip, fn = fn, span = span, wordFn = wordFn, needsGroup = needsGroup }
end

-- crowd control kinds (the server's CcDeny words), in the order of the TANKS tab; Fear starts forbidden as on the server
local CC_KINDS = {
    { word = "fear",    label = "Fear",    tip = "Fear, Howl of Terror, Death Coil, Psychic Scream, Intimidating Shout, Scare Beast, Turn Undead. Off by default: a feared mob can run into the next pack." },
    { word = "sheep",   label = "Sheep",   tip = "Polymorph (sheep, pig, turtle)." },
    { word = "sap",     label = "Sap",     tip = "Sap (rogues, out of combat)." },
    { word = "trap",    label = "Trap",    tip = "Freezing Trap." },
    { word = "banish",  label = "Banish",  tip = "Banish (demons and elementals)." },
    { word = "shackle", label = "Shackle", tip = "Shackle Undead." },
    { word = "sleep",   label = "Sleep",   tip = "Hibernate (beasts, dragonkin) and Wyvern Sting." },
    { word = "charm",   label = "Charm",   tip = "Seduction, Enslave Demon, Mind Control." },
}
local ccAllowed = { fear = false, sheep = true, sap = true, trap = true, banish = true, shackle = true, sleep = true, charm = true }
local ccButtons = {}

local PIN_REGISTRY = {}          -- pin id -> { label, tip, run, needsGroup, needsBot, word, color } of every order button
local FINDER_TIPS = {
    queue  = "Your bots fill the missing tank, healer and damage places at your level (with the gear picked on the TEAM tab) and the group is put inside the dungeon. Only the group leader can queue.",
    cancel = "Stops a queue that is still forming. The bots that joined stay in your group.",
    leave  = "Back to where you queued (else the dungeon's way out); your bots follow. Not in combat or while dead.",
    fill   = "Fills the missing tank, healer and damage places of your group here and now (1 tank, 1 healer, 3 damage), without going anywhere.",
}

-- three-way stance switch
local STANCES = {
    { word = "defensive",  label = "Defensive",  color = BLUE, tip = "Defensive (normal): bots don't start fights — they fight what you pull and whatever attacks the group." },
    { word = "aggressive", label = "Aggressive", color = RED,  tip = "Aggressive: bots also attack any enemy within about 10 yd of you." },
    { word = "passive",    label = "Passive",    color = GREY, tip = "Passive: bots start nothing and only defend themselves. For taming beasts and crowd control." },
}

local MARK_ROLES = {
    { word = "tank", label = "Tank", tip = "Assign the icon as a tank mark." },
    { word = "cc",   label = "CC",   tip = "Assign the icon as a crowd-control mark." },
    { word = "kill", label = "Kill", tip = "Assign the icon as a kill mark." },
}
local ICONS       = { "star", "circle", "diamond", "triangle", "moon", "square", "cross", "skull" }
local ICON_LABELS = { "Star", "Circle", "Diamond", "Triangle", "Moon", "Square", "Cross", "Skull" }

-- Tabs → sections → content.  kind: nil/"buttons" | "segments" | "slider" | "icons" | "target" | "languages" | "discord"
local PAGES = {
    { label = "ORDERS", sections = {
        { name = "COMBAT", color = RED, items = {
            O("pull",      "Pull",      "Tanks open the fight on your target; with nothing targeted they pull the skull (else the cross). The rest join in once it starts."),
            O("pull back", "Pull Back", "Tanks open the fight on your target and pull it back to the rally point; the rest join in."),
            O("attack",    "Attack",    "Bots attack your current target."),
            O("disengage", "Stop",      "Stop attacking and return to normal mode."),
        } },
        { name = "POSITION", color = BLUE, items = {
            O("follow", "Follow", "Bots follow you and only defend themselves; they don't attack on their own until you press Resume."),
            O("stay",   "Stay",   "Bots hold the spot where they stand."),
            O("hold",   "Hold",   "Like Stay, but the bots still fight whatever attacks them."),
            O("come",   "To Me",  "Bots teleport to you."),
        } },
        { name = "REGROUP", color = AMBER, items = {
            O("rally here", "Rally",   "Set a rally point where you stand (Retreat and pulling back are based on it)."),
            O("fall back",  "Retreat", "Everyone drops combat and runs to the rally point, then regroups (tanks in front, healers behind)."),
            O("resume",     "Resume",  "Bots act on their own again (after Follow, Stay or Retreat)."),
            O("flee",       "Flee",    "Drop combat and run to you."),
            O("release",    "Release (after a wipe)", "After a wipe: dead bots release, run to their bodies and rejoin the fight. Living bots ignore it.", 4),
        } },
        { name = "DUNGEON LEAD", color = GREEN, items = {
            O("lead on",    "Tank Leads", "Your tank bot leads the dungeon: it walks the route, pulls pack by pack and waits for mana and for you. In a raid it stops before every boss. Also picks the lead up again after Pause."),
            O("lead pause", "Pause",      "The leading tank holds where it stands (it still fights what comes)."),
            O("go",         "Go",         "The tank waits before a raid boss or the lead is paused: go on (the tank pulls the boss).", nil, nil, true),
            O("lead off",   "Lead Off",   "You lead again; the bots follow you."),
        } },
        { name = "IGNORE", color = GREY, items = {
            O("ignore target", "Ignore Target", "None of your bots attacks your selected mob, even when it attacks (e.g. a beast you tame). Press again on the same mob to undo. Up to 8 mobs, each for 30 minutes.", 2),
            O("ignore clear",  "Clear Ignore",  "Empties the ignore list: your bots attack those mobs again.", 2),
        } },
        { name = "STANCE", color = THEME.gold, kind = "segments", key = "stance", tipPrefix = "Stance: ", options = STANCES },
    } },

    { label = "UTILITY", sections = {
        { name = "LOOT & VENDOR", color = GREEN, items = {
            O("repair",    "Repair",    "Bots repair their armor & weapons at a vendor. If the vendor is far away the bot walks over — say it again."),
            O("sell junk", "Sell Junk", "Bots sell vendor trash (grey items, unusable gear and other eligible junk) to your selected or the nearest friendly vendor. If it is farther away, they walk there and sell on arrival."),
            O("loot",      "Loot",      "Bots loot (need before greed)."),
            O("loot all",  "Loot All",  "Bot rolls for itself and takes everything, greys included. Kept across relog and Call."),
        } },
        { name = "QUESTS", color = VIOLET, items = {
            O("quests",     "Quests",     "Quest command: the bots report on their quests (answers arrive as whispers)."),
            O("accept",     "Accept",     "The bot takes the quests the quest givers next to it offer (for the next 45 seconds)."),
            O("accept all", "Accept All", "Bots accept all quests on offer."),
            O("turn in",    "Turn In",    "The bot hands in its finished quests at the quest giver in reach."),
            O("share",      "Share Quest", "Share quests within the group.", 4),
            F("Abandon All", "Every bot of yours in the group abandons ALL quests in its log (asks first), so it no longer rolls on your quest items. Your own quests stay.", function() ns.Team.AbandonAll() end, 4, function() return "all: abandonall" end, true),
            F("Group Quests", "Opens the bot window on Group Quests: every quest of you and your bots side by side, how far each bot is, who is done; share, accept, turn in, use the quest item.", function() if ns.Manager and ns.Manager.OpenSection then ns.Manager.OpenSection("gquests") end end, 4),
        } },
        { name = "BOT INFO", color = TEAL, items = {
            O("who",    "Who",    "The bots introduce themselves (answers arrive as whispers)."),
            O("stats",  "Stats",  "The bots whisper their stats."),
            O("gear",   "Gear",   "The bots whisper what they wear."),
            O("summon", "Summon", "Bring the bot to you."),
        } },
        { name = "DUNGEON OBJECTS", color = TEAL, items = {
            O("use altar",   "Altar",   "Your bots near an altar use it (Blackrock Altar, Altar of Archaedas ...). For an altar that needs several people, just click it yourself: the bots fill the missing places."),
            O("use brazier", "Brazier", "Your bots near a brazier use it."),
            O("use lever",   "Lever",   "Your bots near a lever pull it."),
            O("use orb",     "Orb",     "Your bots near an orb use it."),
        } },
        { name = "DUNGEON FINDER: YOUR ROLE", color = AMBER, kind = "segments", key = "finderRole", localOnly = true, tipPrefix = "Your role: ", options = {
            { label = "Auto",   tip = "Your role is left to the server: the bots fill what your group is missing around you." },
            { label = "Tank",   tip = "You tank: the bots bring a healer and damage." },
            { label = "Healer", tip = "You heal: the bots bring a tank and damage." },
            { label = "DPS",    tip = "You deal damage: the bots bring a tank, a healer and the rest." },
        } },
        { name = "DUNGEON FINDER", color = AMBER, kind = "finder" },
    } },

    { label = "GROUP", sections = {
        { name = "FORMATION", color = TEAL, kind = "segments", key = "formation", perRow = 3, tipPrefix = "Formation: ", options = {
            { word = "formation circle", label = "Circle", tip = "Bots stand around you in a circle." },
            { word = "formation arrow",  label = "Arrow",  tip = "Bots form an arrow." },
            { word = "formation line",   label = "Line",   tip = "Bots line up." },
            { word = "formation wedge",  label = "Wedge",  tip = "Bots form a wedge behind you, tanks at the front." },
            { word = "formation column", label = "Column", tip = "Bots follow you in single file." },
            { word = "formation none",   label = "None",   tip = "No formation." },
        } },
        { name = "SPACING", color = TEAL, kind = "segments", key = "spacing", tipPrefix = "Spacing: ", options = {
            { word = "spacing tight",  label = "Tight",  tip = "Bots stay very close together." },
            { word = "spacing close",  label = "Close",  tip = "Bots stay close." },
            { word = "spacing spread", label = "Spread", tip = "Bots spread out." },
        } },
        { name = "FOLLOW DISTANCE", color = TEAL, kind = "slider" },
        { name = "POSITIONS: SHAPE", color = VIOLET, kind = "segments", key = "placeShape", localOnly = true, perRow = 4, tipPrefix = "Shape: ", options = {
            { label = "Clump",     tip = "A tight clump round the spot." },
            { label = "Circle",    tip = "One ring round the spot." },
            { label = "Arc",       tip = "Half a ring on the front side: round a boss you target, or ahead of you." },
            { label = "Far Apart", tip = "A wide grid, about 10 yards between bots on a normal gap: for fights where bots must spread out." },
            { label = "Line",      tip = "Side by side across the way you face (a second row past 10 bots)." },
            { label = "Column",    tip = "Single file the way you face (two or three abreast for many bots)." },
            { label = "Spear",     tip = "A point, a head of three, then a shaft (wider for many bots). Tanks at the point." },
            { label = "Arrow",     tip = "A V pointing the way you face. Tanks at the tip." },
        } },
        { name = "POSITIONS: GAP", color = VIOLET, kind = "segments", key = "placeGap", localOnly = true, tipPrefix = "Gap: ", options = {
            { label = "Tight",  tip = "About 2.5 yards between bots." },
            { label = "Normal", tip = "About 4 yards between bots." },
            { label = "Wide",   tip = "About 8 yards between bots." },
        } },
        { name = "POSITIONS: WHO", color = VIOLET, kind = "segments", key = "placeWho", localOnly = true, tipPrefix = "Who: ", options = {
            { label = "All",     tip = "Every bot of yours in the group." },
            { label = "Tanks",   tip = "Only your tank bots." },
            { label = "Healers", tip = "Only your healer bots." },
            { label = "Melee",   tip = "Only your melee damage dealers." },
            { label = "Ranged",  tip = "Only your ranged damage dealers." },
        } },
        { name = "POSITIONS", color = VIOLET, items = {
            F("Place Here", "The bots stand in the shape just in front of you, pointing the way you face (Circle and Arc go round you), and stay there. After a fight they walk back to their spot.",
              function() ns.Team.Place("here") end, 2, function() return ns.Team.PlaceLine("here") end, true),
            F("At Target", "The same at your target (a mob or an NPC, not one of your group), facing you. No bot stands inside it; Arc and Circle keep out of a boss's reach.",
              function() ns.Team.Place("target") end, 1, function() return ns.Team.PlaceLine("target") end, true),
            F("Follow", "The bots leave their spots and follow you again.",
              function() ns.Team.Place("follow") end, 1, function() return ns.Team.PlaceLine("follow") end, true),
        } },
    } },

    { label = "TANKS", sections = {
        { name = "TARGET", color = THEME.gold, kind = "target" },
        { name = "TANK ROLE", color = BLUE, items = {
            O("main tank",    "Main Tank",    "Set the main tank. Without a name it is your target (raids only).", 2),
            O("clear tanks",  "Clear Tanks",  "Remove all tank assignments.", 2),
            O("assign list",  "Assign List",  "Show who has which raid icon.", 2),
            O("assign clear", "Assign Clear", "Remove the raid-icon assignments.", 2),
        } },
        { name = "ASSIGN: ROLE", color = RED, kind = "segments", key = "markRole", localOnly = true, tipPrefix = "Role: ", options = MARK_ROLES },
        { name = "ASSIGN: ICON (TARGET)", color = RED, kind = "icons" },
        { name = "CROWD CONTROL", color = VIOLET, items = {
            F("CC On",  "All your bots may use crowd control again, Fear included.",
              function() ns.SetAllCc(true) end, 2, function() return "cc on" end, true),
            F("CC Off", "None of your bots uses crowd control (sheep, sap, trap, fear ...). Stuns and interrupts stay.",
              function() ns.SetAllCc(false) end, 2, function() return "cc off" end, true),
        } },
        { name = "CC TYPES", color = VIOLET, kind = "cctoggle" },
        { name = "BOSS TACTICS (YOUR TARGET)", color = AMBER, items = {
            O("tactics: adds first", "Adds First", "Target the boss: during his fight the damage dealers kill his adds first and leave him to the tanks while an add is up. Kept per boss, also after a restart.", nil, nil, true),
            O("tactics: boss first", "Boss First", "Target the boss: the damage dealers stay on him; the tanks keep his adds. Kept per boss.", nil, nil, true),
            O("tactics: any order", "Any Order", "Target the boss: back to the raid rules' own kill order for this fight.", nil, nil, true),
            O("tactics: tank here", "Tank Here", "Target the boss and stand where he should be tanked: the tank holding him drags him to this spot every time. Say it inside the raid.", nil, nil, true),
            O("tactics: no aoe", "No AoE", "Target the boss: no spell that hits more than one enemy during his fight (for adds that must not be hit).", nil, nil, true),
            O("tactics: aoe ok", "AoE OK", "Target the boss: area spells are allowed again in his fight.", nil, nil, true),
            O("tactics: clear", "Clear Plan", "Target the boss: forget the whole plan for him.", nil, nil, true),
            O("tactics", "Show Plans", "Lists every boss you have a plan for, with the plan.", nil, nil, true),
        } },
    } },

    { label = "BOT", sections = {
        { name = "TARGET", color = THEME.gold, kind = "target" },
        { name = "MOVE", color = BLUE, items = {
            O("mount",    "Mount",    "Your targeted bot mounts up.", nil, true),
            O("dismount", "Dismount", "Your targeted bot dismounts.", nil, true),
            O("sit",      "Sit",      "Your targeted bot sits down.", nil, true),
            O("stand",    "Stand",    "Your targeted bot stands up.", nil, true),
        } },
        { name = "FIGHT", color = RED, items = {
            O("interrupt", "Interrupt", "Your targeted bot interrupts.", nil, true),
            O("cc",        "CC",        "Your targeted bot uses crowd control.", nil, true),
            O("aoe on",    "AoE On",    "Allow area-of-effect abilities for your targeted bot.", nil, true),
            O("aoe off",   "AoE Off",   "Forbid area-of-effect abilities for your targeted bot.", nil, true),
        } },
        { name = "PLAY STYLE", color = AMBER, items = {
            O("max dps",   "Max DPS",   "Burn mode: your targeted bot uses its big cooldowns in every fight.", nil, true),
            O("save mana", "Save Mana", "Your targeted bot saves mana; healers use efficient heals.", nil, true),
            O("normal",    "Normal",    "Back to normal (ends Max DPS and Save Mana).", nil, true),
        } },
        { name = "CRAFT & SHOP", color = AMBER, items = {
            O("craft water x20", "Water x20", "Your targeted mage conjures 20 water with its best rank (a trade window opens: conjured items can't be mailed).", nil, true),
            O("craft food x20",  "Food x20",  "Your targeted mage conjures 20 food with its best rank.", nil, true),
            O("craft list",      "Recipes",   "Your targeted bot whispers what it can craft. Then whisper it: craft <item> [x5]; the result comes by mail.", nil, true),
            O("train",           "Train",     "Your targeted bot learns its new spells at the trainer you have selected.", nil, true),
            O("buyfood",         "Buy Food",  "Your targeted bot buys food and drink at the vendor you have selected.", nil, true),
            O("buypot",          "Buy Pots",  "Your targeted bot buys potions at the vendor you have selected.", nil, true),
            O("buybandage",      "Bandages",  "Your targeted bot buys bandages at the vendor you have selected.", 2, true),
        } },
        { name = "SUPPORT", color = TEAL, items = {
            O("focus heal me",  "Heal Me",    "Your targeted healer heals only you (and itself) until Heal All.", 2, true),
            O("focus heal off", "Heal All",   "Your targeted healer heals the whole group again.", 2, true),
            O("pet off",        "Pet Away",   "Your targeted hunter or warlock dismisses its pet and keeps it away.", nil, true),
            O("pet on",         "Pet Back",   "Your targeted hunter or warlock calls its pet again.", nil, true),
            O("stealth off",    "No Stealth", "Your targeted rogue does not open from stealth (and does not sap).", nil, true),
            O("stealth on",     "Stealth",    "Your targeted rogue opens from stealth again.", nil, true),
        } },
        { name = "GATHER", color = GREEN, items = {
            O("gather on",      "Gather On",  "Your targeted bot picks herbs and ore near it while it follows you (with its own Herbalism / Mining) and skins what the group kills once you have looted it.", nil, true),
            O("gather off",     "Gather Off", "Your targeted bot leaves herbs, ore and skins to you again (the default).", nil, true),
            O("gather_all on",  "All On",     "Gathering on for every bot in your group (sent through your targeted bot).", nil, true),
            O("gather_all off", "All Off",    "Gathering off for every bot in your group (sent through your targeted bot).", nil, true),
        } },
        { name = "MISC", color = GREEN, items = {
            O("hearth", "Hearth", "Your targeted bot goes home.", nil, true),
            O("rc",     "Ready",  "Ready check.", nil, true),
            O("gear",   "Gear",   "Your targeted bot whispers what it wears.", nil, true),
            O("stats",  "Stats",  "Your targeted bot whispers its stats.", nil, true),
        } },
    } },

    -- your bots as a team: add, call, save, the bot window (ForeverBotsPanel_Team.lua / _Manager.lua)
    { label = "TEAM", sections = {
        { name = "PARTY", color = GREEN, items = {
            { label = "Bot Recruitment", tip = "Add bots and check hire status.", span = 4,
              pinId = "f:Recruitment", fn = function() ns.Manager.OpenSection("recruit") end },
            F("Quick Party", "Fills your group with bots at your level. Uses the gear selected in Recruitment.",
              function() ns.Team.QuickParty() end, 2),
            F("Raid Ready", "Alone: calls your saved bots. Already in a group: uses that group and never changes it. Makes the group a raid if it needs one, sets the formation and spacing, and starts a ready check once the bots have buffed. Target your main tank first to set the Main Tank flag too. Not in combat.",
              function() ns.Team.RaidReady() end, 2),
        } },
        { name = "SAVED BOTS", color = TEAL, items = {
            F("Call Saved", "Calls your saved bots (logs them in) and every bot in your group.", function() ns.Team.ServerCommand(".bot summon saved") end, 1, function() return ".bot summon saved" end),
            F("Save Group", "Puts every bot with you on your saved list.", function() ns.Team.ServerCommand(".bot save all") end, 1, function() return ".bot save all" end),
            F("Unsave All", "Empties your saved list.", function() ns.Team.ServerCommand(".bot unsave all") end, 1, function() return ".bot unsave all" end),
            F("List", "Lists your bots in chat (saved ones are marked).", function() ns.Team.ServerCommand(".bot list") end, 1, function() return ".bot list" end),
            F("Dismiss All", "Takes every bot out of your group and logs it out. Gear is kept.", function() ns.Team.ServerCommand(".bot dismiss all") end, 1, function() return ".bot dismiss all" end),
            F("Regear All", "Re-rolls the gear of your bots so they do not all wear the same pieces. Better pieces they already wear stay.", function() ns.Team.ServerCommand(".bot regear all") end, 1, function() return ".bot regear all" end),
            O("equip upgrades", "Equip Upgrades", "Every bot in your group wears the better pieces from its own bags (loot, gifts by trade) and whispers what it changed. One click for the whole group, also for 40 bots.", 2),
            F("Delete Target", "Deletes the targeted bot's character for good (asks first).", function() ns.Team.DeleteTarget() end, 2, function() return ".bot delete <target>" end),
        } },
        { name = "MORE", color = THEME.gold, items = {
            F("Bot Window", "Opens the bot window: every bot you own with its details, what it wears and carries in its bags, its quests and its spec (/fbp bots).",
              function() ns.Manager.Toggle() end, 2),
            F("Portal Help", "Your bots near a warlock's summoning portal click it (a summon needs two helpers).",
              function() ns.Say("use summoning") end, 2, function() return "use summoning" end, true),
        } },
    } },

}

-- Keep saved class macros and favourites usable now that their buttons live in Recruitment.
for _, class in ipairs(ns.Team.CLASSES) do
    PIN_REGISTRY["f:" .. class.label] = {
        label = class.label, tip = "A new bot of this class joins you at your level, with the role and gear picked above. A role the class can't play: its own default.",
        word = function() return ns.Team.AddLineText(class.key) end,
        run = function() ns.Team.AddBot(class.key) end, color = BLUE, category = "team",
    }
end

for _, page in ipairs(PAGES) do
    for _, section in ipairs(page.sections) do
        if page.label == "TEAM" then section.category = "team"
        elseif page.label == "TANKS" or section.name == "COMBAT" then section.category = "combat"
        elseif page.label == "GROUP" or section.name == "POSITION" or section.name == "REGROUP" then section.category = "move" end
    end
end

-- The settings window (gear icon in the header, right-click on the minimap button, /fbp settings): what has no room on the panel.
-- Built from the same sections as a tab. The switches only change a setting (localOnly); onChange applies it (ns.* are set further down).
local SETTINGS = {
    { name = "LANGUAGE", color = THEME.gold, kind = "languages" },
    { name = "PANEL SIZE", color = TEAL, kind = "scale" },
    { name = "MINI BAR SIZE", color = TEAL, kind = "scale", mini = true },
    { name = "MARKER BAR SIZE", color = TEAL, kind = "scale", mark = true },
    { name = "MODE", color = AMBER, kind = "segments", key = "setMode", localOnly = true, onChange = function(i) ns.SetMode(i == 2 and "mini" or "full") end, options = {
        { label = "Full Panel", tip = "All tabs and buttons." },
        { label = "Mini Bar",   tip = "A small bar with your favourite orders. Right-click a button of the full panel to add it to the bar." },
    } },
    { name = "PANEL LOCK", color = BLUE, kind = "segments", key = "setLock", localOnly = true, onChange = function(i) ns.SetLocked(i == 1) end, options = {
        { label = "On",  tip = "The panel and the mini bar can't be dragged." },
        { label = "Off", tip = "Drag the panel by its top bar, the mini bar by its left end." },
    } },
    { name = "CHAT CONFIRMATIONS", color = BLUE, kind = "segments", key = "setEcho", localOnly = true, onChange = function(i) DB.echo = (i == 1) end, options = {
        { label = "On",  tip = "Every order you send is also confirmed in your chat." },
        { label = "Off", tip = "Only the panel's header shows the last order." },
    } },
    { name = "RAID MARKER BAR", color = AMBER, kind = "segments", key = "setMarkBar", localOnly = true, onChange = function(i) ns.SetMarkBar(i) end, options = {
        { label = "Off",           tip = "No raid marker bar." },
        { label = "With Mini Bar", tip = "The raid marker bar shows together with the mini bar." },
        { label = "Always",        tip = "The raid marker bar is always on screen, also with the full panel." },
    } },
    { name = "ALWAYS ON TOP", color = BLUE, kind = "segments", key = "setOnTop", localOnly = true, onChange = function(i) ns.SetOnTop(i == 1) end, options = {
        { label = "On",  tip = "Panel and mini bar stay over every window of the game (bags, character ...)." },
        { label = "Off", tip = "Over the raid and party frames, under opened windows." },
    } },
    { name = "MINIMAP BUTTON", color = TEAL, kind = "segments", key = "setMinimap", localOnly = true, onChange = function(i) ns.SetMinimapShown(i == 1) end, options = {
        { label = "Show", tip = "Left-click: panel on / off. Shift-click: full panel / mini bar. Right-click: settings. Drag it round the minimap." },
        { label = "Hide", tip = "Without the button the settings open with /fbp settings." },
    } },
    { name = "COMMUNITY", color = DISCORD, kind = "discord" },
}

-- Layout constants (pixels, before panel scale).
local COLS, BTN_W, BTN_H, GAP = 4, 63, 24, 3        -- BTN_W is set again by SizeLayout() before the panel is built
local PAD, HEAD_H, TAB_H, LABEL_H, SEC_GAP, SEG_H = 9, 24, 22, 10, 9, 22
local INNER_W = COLS * BTN_W + (COLS - 1) * GAP     -- 261
local PANEL_W = INNER_W + 2 * PAD                    -- 279

-- panel frames and state (declared here so Say(), RefreshStatus() etc. see them as upvalues)
local panel, body, tabBar
local miniFrame, settingsFrame, mmButton   -- mini bar, settings window, minimap button
local markFrame                           -- raid marker bar
local titleFS, lastFS
local lastWord                 -- last order sent (shown in the header)
local pages, tabs = {}, {}
local allButtons   = {}        -- every button, for dimming when an order can't be sent
local segs         = {}        -- segment buttons by state key (stance, formation, spacing, markRole)
local targetLabels = {}        -- "Target: ..." texts
local texts        = {}        -- every font string: its font follows the language (Cyrillic needs another font)
local sectionTexts = {}        -- { fs, englishKey } of every section heading
local langHooks    = {}        -- extra functions to run when the language changes
local langCells    = {}        -- the buttons of the language tab
local discordFrame         -- the small window with the invite link

---------------------------------------------------------------------------------------------------- helpers
local function Print(msg)
    if DEFAULT_CHAT_FRAME then
        DEFAULT_CHAT_FRAME:AddMessage("|cffd4a24eForeverBots Panel:|r " .. tostring(msg))
    end
end

-- translated chat line; extra arguments go into the format
local function PrintT(key, ...)
    if select("#", ...) > 0 then Print(T(key):format(...)) else Print(T(key)) end
end

local function Channel()
    if IsInRaid and IsInRaid() then return "RAID" end
    if (IsInGroup and IsInGroup()) or (GetNumPartyMembers and GetNumPartyMembers() > 0) then return "PARTY" end
    return nil
end

-- name of your target if it is a member of your group (= one of your bots), else nil
local function ValidBotName()
    if UnitExists and UnitExists("target") and not UnitIsUnit("target", "player")
        and (UnitInParty("target") or UnitInRaid("target")) then
        return ns.SafeName and ns.SafeName("target") or nil   -- nil when the client hides the name (secret value)
    end
    return nil
end

-- header status + dimming of buttons that can't be used right now
local function RefreshStatus()
    if not panel then return end
    local inGroup = Channel() ~= nil
    local bot = ValidBotName()
    if not inGroup then lastWord = nil end
    if panel.dot then
        local c = inGroup and THEME.ok or THEME.bad
        panel.dot:SetColorTexture(c[1], c[2], c[3], 1)
        if miniFrame and miniFrame.dot then miniFrame.dot:SetColorTexture(c[1], c[2], c[3], 1) end
    end
    if lastFS then
        if lastWord then
            lastFS:SetText("|cff4b5563/|r  |cff" .. THEME.info .. lastWord .. "|r")
        elseif inGroup then
            lastFS:SetText("|cff6b7280" .. T("ready") .. "|r")
        else
            lastFS:SetText("|cffe05555" .. T("no group") .. "|r")
        end
    end
    for _, b in ipairs(allButtons) do
        local usable = true
        if b.needsGroup then usable = inGroup
        elseif b.needsBot then usable = bot ~= nil end
        b.label:SetAlpha(usable and 1 or 0.5)
        if b.icon then b.icon:SetAlpha(usable and 1 or 0.45) end
    end
    for _, fs in ipairs(targetLabels) do
        if bot then fs:SetText("|cff5cc78a" .. bot .. "|r")
        else fs:SetText("|cffe05555" .. T("no bot targeted") .. "|r") end
    end
    if ns.Mini and ns.Mini.Refresh then ns.Mini.Refresh(inGroup, bot) end
end

-- quiet feedback: the last order goes to the panel header, not to chat
local function ShowLast(word)
    lastWord = word
    RefreshStatus()
end

-- group order. Returns true when it went out (or was placed in the chat box in combat).
-- chatOnly: skip the addon message. The server reads addon messages through a fixed word list; a few owner words
-- ("yes fear", "no fear", "go") are only understood as a real party/raid chat line.
-- Chat sent by add-on code is blocked in combat, and on this client also while a fight's chat lockdown runs: the client then
-- reports "Interface action failed" (UNKNOWN()). Such a line goes into the chat box instead, Enter sends it as your own.
local function ChatLocked()
    if InCombatLockdown and InCombatLockdown() then return true end
    if C_ChatInfo and C_ChatInfo.InChatMessagingLockdown then
        local ok, locked = pcall(C_ChatInfo.InChatMessagingLockdown)
        if ok and locked then return true end
    end
    return false
end
ns.ChatLocked = ChatLocked

-- results of SendAddonMessage that mean "too many at once, try again": AddonMessageThrottle, ChannelThrottle
local ADDON_THROTTLED = { [3] = true, [8] = true }
local said = { word = nil, at = 0, retry = {} }

local function Say(word, chatOnly, tries)
    local ch = Channel()
    if not ch then
        Print("|cffff4040" .. T("not in a group: add a bot first (/fb).") .. "|r")
        return false
    end
    -- the same order again within half a second (a double click, a fast hand in combat): the first one is on its way
    local now = GetTime and GetTime() or 0
    if not tries and word == said.word and now - said.at < 0.5 then return true end
    said.word, said.at = word, now
    -- 1) hidden addon message (the same path ForeverBots uses for group orders).
    --    Not blocked in combat, invisible in chat.
    local send = not chatOnly and (C_ChatInfo and C_ChatInfo.SendAddonMessage or SendAddonMessage)
    if send then
        local ok, res = pcall(send, PREFIX, word, ch)
        local sent = ok and (res == nil or res == true or res == 0
            or (Enum and Enum.SendAddonMessageResult and res == Enum.SendAddonMessageResult.Success))
        if sent then
            ShowLast(word)
            if DB.echo then PrintT('order "%s" sent.', word) end
            return true
        end
        -- throttled after many clicks: the hidden message goes again a moment later. Never as chat: from a click in combat
        -- that is the blocked action.
        if ok and ADDON_THROTTLED[tonumber(res) or -1] then
            if not said.retry[word] and (tries or 0) < 5 and C_Timer and C_Timer.After then
                said.retry[word] = true
                C_Timer.After(1, function() said.retry[word] = nil; Say(word, chatOnly, (tries or 0) + 1) end)
            end
            return true
        end
    end
    -- 2) regular chat. In combat (or the client's chat lockdown) SendChatMessage from addon code is blocked: the line
    --    is placed into the chat box, Enter will send it as your own (as ForeverBots does too).
    if ChatLocked() then
        if ChatFrame_OpenChat then
            ChatFrame_OpenChat((ch == "RAID" and "/raid " or "/party ") .. word)
            PrintT('in combat: press Enter to send "%s".', word)
        else
            PrintT("in combat, type the order in %s: %s", T(ch == "RAID" and "raid chat" or "party chat"), word)
        end
        return true
    end
    SendChatMessage(word, ch)
    ShowLast(word)
    if DB.echo then PrintT('order "%s" sent.', word) end
    return true
end

-- target must be one of your group members; warns otherwise
local function TargetBot()
    local name = ValidBotName()
    if not name then
        Print("|cffff4040" .. T("target one of your bots first.") .. "|r")
    end
    return name
end

-- whisper order to your targeted bot. Returns true when sent / placed in the chat box.
local function Whisper(word)
    local name = TargetBot()
    if not name then return false end
    if ChatLocked() then
        if ChatFrame_OpenChat then
            ChatFrame_OpenChat("/w " .. name .. " " .. word)
            PrintT('in combat: press Enter to whisper "%s" to %s.', word, name)
        else
            PrintT("in combat, whisper it yourself: /w %s %s", name, word)
        end
        return true
    end
    SendChatMessage(word, "WHISPER", nil, name)
    ShowLast(word)
    if DB.echo then PrintT('whispered "%s" to %s.', word, name) end
    return true
end

-- shared with the other files of the add-on (bot window, TEAM tab, network)
ns.T, ns.Print, ns.PrintT, ns.Say, ns.ShowLast = T, Print, PrintT, Say, ShowLast
ns.GetLang = function() return lang end      -- the panel's language code (enUS, deDE ...)
ns.GetDB = function() return DB end
---------------------------------------------------------------------------------------------------- widgets
-- Fonts: the normal game font lacks Cyrillic, Korean and Chinese letters on most clients, so a language that needs them uses the
-- font the client ships for it. The first font file that loads wins (SetFont returns false for a missing file); on a client whose
-- own language is the wanted one, the game's standard font is tried first.
local FONT_CHAINS = {
    ruRU = { "Fonts\\FRIZQT___CYR.TTF", "Fonts\\ARIALN.TTF" },
    koKR = { "Fonts\\2002.TTF", "Fonts\\K_Damage.TTF", "Fonts\\ARIALN.TTF" },
    zhCN = { "Fonts\\ARKai_T.ttf", "Fonts\\ARHei.ttf", "Fonts\\ARKai_C.ttf" },
    zhTW = { "Fonts\\bLEI00D.ttf", "Fonts\\bKAI00M.ttf", "Fonts\\bHEI00M.ttf" },
}

local function ApplyFont(fs)
    local size = fs.fbSize or 10
    local code = fs.fbLang or lang          -- fbLang: a text that always shows one language (the names in the language tab)
    local l = LANG_BY_CODE[code]
    local chain = l and l.tr and FONT_CHAINS[l.tr]
    local own = STANDARD_TEXT_FONT or "Fonts\\FRIZQT__.TTF"
    if chain then
        if GetLocale and GetLocale() == code and fs:SetFont(own, size, "") ~= false then return end
        for _, path in ipairs(chain) do
            if fs:SetFont(path, size, "") ~= false then return end
        end
    end
    if fs:SetFont(own, size, "") == false then fs:SetFont("Fonts\\FRIZQT__.TTF", size, "") end
end

local function Tex(parent, layer, c, a)
    local t = parent:CreateTexture(nil, layer)
    t:SetColorTexture(c[1], c[2], c[3], a or c[4] or 1)
    return t
end

local function SetTex(t, c, a)
    t:SetColorTexture(c[1], c[2], c[3], a or c[4] or 1)
end

-- base + (target - base) * t
local function Mix(target, base, t)
    return {
        base[1] + (target[1] - base[1]) * t,
        base[2] + (target[2] - base[2]) * t,
        base[3] + (target[3] - base[3]) * t,
        1,
    }
end

local function NewText(parent, size, c)
    local fs = parent:CreateFontString(nil, "OVERLAY")
    fs.fbSize = size
    ApplyFont(fs)
    fs:SetTextColor(c[1], c[2], c[3])
    texts[#texts + 1] = fs
    return fs
end

local function ShowTip(owner, title, text, color)
    if not GameTooltip then return end
    local c = color or THEME.gold
    GameTooltip:SetOwner(owner, "ANCHOR_RIGHT")
    GameTooltip:SetText(title, c[1], c[2], c[3], 1, true)
    if text then GameTooltip:AddLine(text, 1, 1, 1, true) end
    GameTooltip:Show()
end

local function SavePos()
    if not panel then return end
    local pt, rel, rpt, x, y = panel:GetPoint(1)
    local relName = (type(rel) == "table" and rel.GetName and rel:GetName()) or "UIParent"
    DB.pos = { pt = pt, rel = relName, rpt = rpt, x = math.floor(x + 0.5), y = math.floor(y + 0.5) }
end

-- repaint a flat button according to its state (hover is a separate overlay)
local function Paint(b)
    local fill = THEME.btn
    if b.active then fill = Mix(b.color, THEME.btn, 0.30) end
    if b.down then fill = Mix(fill, { 0, 0, 0 }, 0.70) end
    SetTex(b.fill, fill)
    if b.isSegment then
        b.strip:SetAlpha(b.active and 1 or 0)
        local lc = b.active and THEME.text or THEME.muted
        b.label:SetTextColor(lc[1], lc[2], lc[3])
    elseif b.noStrip then
        b.strip:SetAlpha(0)
    else
        b.strip:SetAlpha(0.9)
    end
    b.label:ClearAllPoints()
    if b.centerIconLabel then
        local gap = 6
        local textWidth = math.min(b.label:GetWidth(), b.label:GetStringWidth())
        local groupWidth = b.icon:GetWidth() + gap + textWidth
        b.icon:ClearAllPoints()
        b.icon:SetPoint("LEFT", b, "CENTER", -groupWidth / 2, b.down and -1 or 0)
        b.label:SetPoint("LEFT", b.icon, "RIGHT", gap, 0)
    elseif b.orderIcon then
        b.label:SetPoint("LEFT", b, "LEFT", 23, b.down and -1 or 0)
    elseif b.leftLabel then
        b.label:SetPoint("LEFT", b, "LEFT", 32, b.down and -1 or 0)
    else
        b.label:SetPoint("CENTER", (b.isSegment or b.noStrip) and 0 or 1, b.down and -1 or 0)
    end
end

-- short accent flash after a click
local function Flash(b)
    b.flashT = 0
    b.flash:SetAlpha(0.55)
    b:SetScript("OnUpdate", function(self, elapsed)
        self.flashT = self.flashT + elapsed
        local a = 0.55 * (1 - self.flashT / 0.30)
        if a <= 0 then
            self.flash:SetAlpha(0)
            self:SetScript("OnUpdate", nil)
        else
            self.flash:SetAlpha(a)
        end
    end)
end

-- flat button: 1px outline, accent strip on the left, hover tint, press + flash feedback.
-- Set b.action (function) for the click, b.tipFn (or b.tipTitle / b.tipText) for the tooltip,
-- b.labelKey = the English label (re-translated on a language change).
local function MakeButton(parent, w, h, text, color)
    local b = CreateFrame("Button", nil, parent)
    b:SetSize(w, h)
    b.color = color

    b.bd = Tex(b, "BACKGROUND", THEME.border)
    b.bd:SetAllPoints()
    b.fill = Tex(b, "BORDER", THEME.btn)
    b.fill:SetPoint("TOPLEFT", 1, -1)
    b.fill:SetPoint("BOTTOMRIGHT", -1, 1)
    b.hover = Tex(b, "ARTWORK", color)
    b.hover:SetAllPoints(b.fill)
    b.hover:SetAlpha(0)
    b.flash = Tex(b, "ARTWORK", color)
    b.flash:SetAllPoints(b.fill)
    b.flash:SetAlpha(0)
    b.strip = Tex(b, "ARTWORK", color)
    b.strip:SetPoint("TOPLEFT", 1, -1)
    b.strip:SetPoint("BOTTOMLEFT", 1, 1)
    b.strip:SetWidth(2)

    b.label = NewText(b, 10, THEME.text)
    b.labelKey = text
    b.label:SetText(T(text))
    Paint(b)

    b:SetScript("OnEnter", function(self)
        self.hover:SetAlpha(0.15)
        SetTex(self.bd, self.color, 0.75)
        if self.tipFn then self.tipFn(self)
        elseif self.tipTitle then ShowTip(self, self.tipTitle, self.tipText, self.color) end
    end)
    b:SetScript("OnLeave", function(self)
        self.hover:SetAlpha(0)
        SetTex(self.bd, THEME.border)
        self.down = false
        Paint(self)
        if GameTooltip then GameTooltip:Hide() end
    end)
    b:SetScript("OnMouseDown", function(self) self.down = true; Paint(self) end)
    b:SetScript("OnMouseUp",   function(self) self.down = false; Paint(self) end)
    b:SetScript("OnClick", function(self, mouse)
        if mouse == "RightButton" then
            if self.pinId and ns.TogglePin then ns.TogglePin(self.pinId) end
            return
        end
        Flash(self)
        if self.action then self.action(self) end
    end)
    return b
end

-- small square header button (lock / collapse); caller adds its icon and tooltip
local function MakeIconButton(parent, size)
    local b = CreateFrame("Button", nil, parent)
    b:SetSize(size, size)
    b.hl = Tex(b, "BACKGROUND", THEME.text)
    b.hl:SetAllPoints()
    b.hl:SetAlpha(0)
    b:SetScript("OnEnter", function(self)
        self.hl:SetAlpha(0.10)
        if self.tipFn then self.tipFn(self) end
    end)
    b:SetScript("OnLeave", function(self)
        self.hl:SetAlpha(0)
        if GameTooltip then GameTooltip:Hide() end
    end)
    return b
end

-- section heading: coloured tick + small caps label + hairline to the right edge
local function MakeSection(parent, y, name, color)
    local sec = CreateFrame("Frame", nil, parent)
    sec:SetHeight(LABEL_H)
    sec:SetPoint("TOPLEFT", parent, "TOPLEFT", PAD, y)
    sec:SetPoint("TOPRIGHT", parent, "TOPRIGHT", -PAD, y)
    local tick = Tex(sec, "ARTWORK", color)
    tick:SetSize(3, 8)
    tick:SetPoint("LEFT", sec, "LEFT", 0, 0)
    local fs = NewText(sec, 9, THEME.muted)
    fs:SetPoint("LEFT", tick, "RIGHT", 5, 0)
    fs:SetText(T(name))
    sectionTexts[#sectionTexts + 1] = { fs = fs, key = name }
    local line = Tex(sec, "ARTWORK", THEME.border)
    line:SetHeight(1)
    line:SetPoint("LEFT", fs, "RIGHT", 6, 0)
    line:SetPoint("RIGHT", sec, "RIGHT", 0, 0)
    return sec
end

-- the panel's look for the bot window (ForeverBotsPanel_Manager.lua): same colours, fonts, buttons and headings
ns.UI = {
    THEME = THEME, RED = RED, BLUE = BLUE, AMBER = AMBER, GREEN = GREEN, VIOLET = VIOLET, TEAL = TEAL, GREY = GREY,
    Tex = Tex, SetTex = SetTex, Mix = Mix, NewText = NewText, ShowTip = ShowTip, Paint = Paint,
    MakeButton = MakeButton, MakeIconButton = MakeIconButton, MakeSection = MakeSection,
    -- a button of the window: its label follows a language change like the panel's own buttons
    Register = function(b) allButtons[#allButtons + 1] = b end,
}

-- Flags drawn from coloured rectangles (no texture files). Each flag is a function pix(x, y) -> colour key on an 18 x 14
-- grid; DrawFlag turns the rows into as few rectangles as possible.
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
        local d1 = math.abs(x * 13 / 17 - y)
        local d2 = math.abs((17 - x) * 13 / 17 - y)
        local d = math.min(d1, d2)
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
        local cx = (x <= 3) or (x >= 14)
        if cx and (y == 1 or y == 3 or y == 10 or y == 12) then return "k" end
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
            if ((x == 3 or x == 4) and (y >= 2 and y <= 3)) or ((x == 2 or x == 5) and (y >= 2 and y <= 3))
                or ((y == 1 or y == 4) and (x == 3 or x == 4)) then return "w" end
            return "b"
        end
        return "r"
    end,
}

local function DrawFlag(parent, code, ox, oy)
    local pix = FLAG_PIX[code]
    if not pix then return end
    local function Rect(col, x, y, w, h)
        local c = FLAG_COLORS[col]
        local tx = parent:CreateTexture(nil, "ARTWORK")
        tx:SetColorTexture(c[1], c[2], c[3], 1)
        tx:SetSize(w, h)
        tx:SetPoint("TOPLEFT", parent, "TOPLEFT", ox + x, -(oy + y))
    end
    local rows = {}
    for y = 0, 13 do
        local runs, cur, start = {}, nil, 0
        for x = 0, 17 do
            local c = pix(x, y)
            if c ~= cur then
                if cur then runs[#runs + 1] = { cur, start, x - start } end
                cur, start = c, x
            end
        end
        runs[#runs + 1] = { cur, start, 18 - start }
        local sig = {}
        for _, r in ipairs(runs) do sig[#sig + 1] = r[1] .. ":" .. r[2] .. ":" .. r[3] end
        rows[y] = { runs = runs, sig = table.concat(sig, ",") }
    end
    local y = 0
    while y <= 13 do
        local y2 = y
        while y2 < 13 and rows[y2 + 1].sig == rows[y].sig do y2 = y2 + 1 end
        for _, r in ipairs(rows[y].runs) do Rect(r[1], r[2], y, r[3], y2 - y + 1) end
        y = y2 + 1
    end
    -- thin outline around the flag
    local function Line(x, y, w, h)
        local tx = parent:CreateTexture(nil, "ARTWORK")
        tx:SetColorTexture(0.35, 0.38, 0.45, 1)
        tx:SetSize(w, h)
        tx:SetPoint("TOPLEFT", parent, "TOPLEFT", ox + x, -(oy + y))
    end
    Line(-1, -1, 20, 1)
    Line(-1, 14, 20, 1)
    Line(-1, 0, 1, 14)
    Line(18, 0, 1, 14)
end

-- small window with the invite link: an addon can't open a web page, so the link is in a text box, already selected
local function ShowDiscord()
    if not discordFrame then
        local f = CreateFrame("Frame", "ForeverBotsPanelDiscord", UIParent)
        f:SetSize(330, 124)
        f:SetPoint("CENTER", UIParent, "CENTER", 0, 80)
        f:SetFrameStrata("DIALOG")
        f:SetClampedToScreen(true)
        f:SetMovable(true)
        f:EnableMouse(true)
        f:RegisterForDrag("LeftButton")
        f:SetScript("OnDragStart", f.StartMoving)
        f:SetScript("OnDragStop", f.StopMovingOrSizing)
        local bd = Tex(f, "BACKGROUND", THEME.border)
        bd:SetAllPoints()
        local bg = Tex(f, "BORDER", THEME.bg)
        bg:SetPoint("TOPLEFT", 1, -1)
        bg:SetPoint("BOTTOMRIGHT", -1, 1)
        local bar = Tex(f, "ARTWORK", THEME.header)
        bar:SetPoint("TOPLEFT", 1, -1)
        bar:SetPoint("TOPRIGHT", -1, -1)
        bar:SetHeight(24)
        local line = Tex(f, "OVERLAY", DISCORD, 0.8)
        line:SetHeight(1)
        line:SetPoint("TOPLEFT", 1, -25)
        line:SetPoint("TOPRIGHT", -1, -25)
        local title = NewText(f, 11, DISCORD)
        title:SetPoint("TOPLEFT", f, "TOPLEFT", 12, -8)
        title:SetText("Discord")
        local hint = NewText(f, 10, THEME.muted)
        hint:SetPoint("TOPLEFT", f, "TOPLEFT", 12, -36)
        hint:SetWidth(306)
        hint:SetJustifyH("LEFT")
        f.hint = hint
        local ebBg = Tex(f, "ARTWORK", THEME.btn)
        ebBg:SetPoint("TOPLEFT", f, "TOPLEFT", 12, -62)
        ebBg:SetSize(306, 24)
        local eb = CreateFrame("EditBox", nil, f)
        eb:SetPoint("TOPLEFT", f, "TOPLEFT", 12, -62)
        eb:SetSize(306, 24)
        eb:SetFontObject("ChatFontNormal")
        eb:SetTextInsets(7, 7, 0, 0)
        eb:SetAutoFocus(false)
        eb:SetText(DISCORD_URL)
        eb:SetScript("OnEscapePressed", function() f:Hide() end)
        eb:SetScript("OnEnterPressed", function() f:Hide() end)
        eb:SetScript("OnEditFocusGained", function(self) self:HighlightText() end)
        eb:SetScript("OnTextChanged", function(self)       -- the link can't be edited by accident
            if self:GetText() ~= DISCORD_URL then
                self:SetText(DISCORD_URL)
                self:HighlightText()
            end
        end)
        f.edit = eb
        local close = MakeButton(f, 90, 22, "Close", THEME.gold)
        close:SetPoint("BOTTOMRIGHT", f, "BOTTOMRIGHT", -12, 10)
        close.action = function() f:Hide() end
        allButtons[#allButtons + 1] = close
        f:SetScript("OnShow", function(self)
            self.edit:SetText(DISCORD_URL)
            self.edit:SetFocus()
            self.edit:HighlightText()
        end)
        if UISpecialFrames then tinsert(UISpecialFrames, "ForeverBotsPanelDiscord") end   -- Esc closes it
        discordFrame = f
    end
    discordFrame.hint:SetText(T("Press Ctrl+C to copy the link, then paste it into your browser."))
    discordFrame:Show()
end

-- round-ish chat-bubble icon for the header
local function MakeDiscordIcon(parent)
    local b = MakeIconButton(parent, 18)
    local face = Tex(b, "ARTWORK", DISCORD)
    face:SetSize(14, 10)
    face:SetPoint("CENTER", 0, 1)
    local tail = Tex(b, "ARTWORK", DISCORD)
    tail:SetSize(4, 2)
    tail:SetPoint("TOP", face, "BOTTOM", 0, 0)
    local e1 = Tex(b, "OVERLAY", { 1, 1, 1 })
    e1:SetSize(2, 3)
    e1:SetPoint("CENTER", -2, 2)
    local e2 = Tex(b, "OVERLAY", { 1, 1, 1 })
    e2:SetSize(2, 3)
    e2:SetPoint("CENTER", 2, 2)
    b.tipFn = function(self) ShowTip(self, "Discord", T(DISCORD_TIP), DISCORD) end
    b:SetScript("OnClick", function() ShowDiscord() end)
    return b
end

local function ApplyLock()
    if not (panel and panel.lockTex) then return end
    panel.lockTex:SetTexture(DB.locked
        and "Interface\\Buttons\\LockButton-Locked-Up"
        or "Interface\\Buttons\\LockButton-Unlocked-Up")
    local c = DB.locked and THEME.gold or THEME.muted
    panel.lockTex:SetVertexColor(c[1], c[2], c[3])
end

-- highlight the active option of a segment switch (DB[key] = index of the active segment)
local function ApplySegments(key)
    local list = segs[key]
    if not list then return end
    for _, b in ipairs(list) do
        b.active = (DB[key] == b.index)
        Paint(b)
    end
end

function ns.SetRecruitOption(key, index)
    DB[key] = index
    ApplySegments(key)
end

local function ApplyAllSegments()
    for key in pairs(segs) do ApplySegments(key) end
end

-- collapse = header only. keepTop: re-anchor so the top edge stays where it is.
local function ApplyCollapse(keepTop)
    if not (panel and body) then return end
    local c = DB.collapsed
    if c then body:Hide(); tabBar:Hide() else body:Show(); tabBar:Show() end
    if panel.vbar then
        if c then panel.vbar:Show() else panel.vbar:Hide() end
    end
    local newH = c and (HEAD_H + 2) or panel.fullH
    if keepTop then
        local oldH = panel:GetHeight()
        local pt, rel, rpt, x, y = panel:GetPoint(1)
        if pt then
            local dh = oldH - newH
            local shift = 0
            if pt:find("BOTTOM") then shift = dh
            elseif not pt:find("TOP") then shift = dh / 2 end
            panel:SetHeight(newH)
            panel:ClearAllPoints()
            panel:SetPoint(pt, rel or UIParent, rpt or pt, x or 0, (y or 0) + shift)
            SavePos()
            return
        end
    end
    panel:SetHeight(newH)
end

-- switch tab: shows that page, fits the panel height to it
local function SetPage(i, keepTop)
    if not pages[i] then i = 1 end
    DB.page = i
    for k, f in ipairs(pages) do
        if k == i then f:Show() else f:Hide() end
    end
    for k, t in ipairs(tabs) do
        local on = (k == i)
        t.ul:SetAlpha(on and 1 or 0)
        local c = on and THEME.text or THEME.muted
        t.label:SetTextColor(c[1], c[2], c[3])
    end
    panel.fullH = pages[i].fullH
    ApplyCollapse(keepTop)
    RefreshStatus()
end

-- Width of a text at a font size, estimated from its letters. Used to size the panel at load, when the client can't measure
-- text yet (fonts not loaded), and whenever a measurement comes back as 0.
local function EstimateWidth(text, size)
    local w = 0
    for ch in tostring(text or ""):gmatch("[%z\1-\127\194-\244][\128-\191]*") do
        local n = #ch
        if n >= 3 then w = w + size * 1.0            -- Chinese, Korean
        elseif n == 2 then w = w + size * 0.6        -- Cyrillic, accented letters
        elseif ch == " " then w = w + size * 0.3
        elseif ch:match("%u") then w = w + size * 0.7
        else w = w + size * 0.56 end
    end
    return w
end

-- a text in a given language (the panel's own T() is for the language in use)
local function TFor(code, s)
    local l = LANG_BY_CODE[code]
    local tbl = l and l.tr and LOCALES[l.tr]
    return (tbl and tbl[s]) or s
end

local function TextWidth(fs)
    local w = fs:GetStringWidth() or 0
    if w <= 0 then w = EstimateWidth(fs:GetText(), fs.fbSize or 10) end
    return w
end

-- the biggest of the sizes at which the text fits into maxW
local function FitLabel(fs, maxW, sizes)
    for _, size in ipairs(sizes) do
        fs.fbSize = size
        ApplyFont(fs)
        if TextWidth(fs) <= maxW then return end
    end
end

-- a tab label that is wider than its tab gets a smaller font (9 -> 8 -> 7)
local function FitTabLabel(t)
    FitLabel(t.label, t:GetWidth() - 4, { 9, 8, 7 })
end

-- a button label that is wider than its button gets a smaller font (10 -> 9 -> 8)
local function FitButton(b)
    if b.leftLabel or not b.labelKey or b.labelKey == "" then return end
    local inset = b.orderIcon and 27 or (b.isSegment and 8 or 12)
    if b.orderIcon then b.label:SetWidth(b:GetWidth() - inset) end
    FitLabel(b.label, b:GetWidth() - inset, b.orderIcon and { 10, 9, 8, 7 } or { 10, 9, 8 })
    if b.centerIconLabel then Paint(b) end
end

-- after the world is loaded the client measures real text: every label is fitted again
local function FitAll()
    for _, t in ipairs(tabs) do FitTabLabel(t) end
    for _, b in ipairs(allButtons) do FitButton(b) end
end
ns.FitButton = FitButton
-- the bot window fits its icon buttons and tabs itself (their label starts right of the icon)
ns.UI.FitLabel = FitLabel

-- re-applies the language to everything that shows text: fonts first, then every label
local function ApplyLanguage()
    for _, fs in ipairs(texts) do ApplyFont(fs) end
    for _, b in ipairs(allButtons) do
        if b.labelKey then b.label:SetText(T(b.labelKey)) end
        FitButton(b)
    end
    for _, s in ipairs(sectionTexts) do s.fs:SetText(T(s.key)) end
    for i, t in ipairs(tabs) do
        t.label:SetText(PAGES[i].isLang and LANG_BY_CODE[lang].short or T(PAGES[i].label))
        FitTabLabel(t)
    end
    if ns.Manager and ns.Manager.Relabel then ns.Manager.Relabel() end
    if titleFS then titleFS:SetText(T("BOT ORDERS")) end
    for _, fn in ipairs(langHooks) do fn() end
    for _, b in ipairs(langCells) do
        b.active = (b.code == lang)
        Paint(b)
    end
    RefreshStatus()
end

local function SetLang(code, quiet)
    if not LANG_BY_CODE[code] then return end
    lang = code
    DB.lang = code
    ApplyLanguage()
    if not quiet then PrintT("language: %s", LANG_BY_CODE[code].name) end
end

---------------------------------------------------------------------------------------------------- build the panel
local CENTERED_ORDERS = {
    ["g:share"] = true,
    ["g:release"] = true,
    ["w:focus heal me"] = true,
    ["w:focus heal off"] = true,
    ["f:Abandon All"] = true,
    ["f:Group Quests"] = true,
    ["f:Recruitment"] = true,
}
local function AddOrderIcon(button, id, fallback)
    local texture = ns.Mini.OrderIcon(id) or (fallback and ("Interface\\Icons\\" .. fallback))
    if not texture then return end
    button.orderIcon = true
    button.centerIconLabel = CENTERED_ORDERS[id]
    button.icon = button:CreateTexture(nil, "OVERLAY")
    button.icon:SetSize(13, 13)
    button.icon:SetPoint("LEFT", 6, 0)
    button.icon:SetTexture(texture)
    button.icon:SetTexCoord(0.08, 0.92, 0.08, 0.92)
    button.label:SetJustifyH("LEFT")
    button.label:SetWordWrap(false)
    if not button.centerIconLabel then Paint(button) end
    FitButton(button)
end

-- builds one section's content at offset y inside page frame f; returns the height it used
local function BuildContent(f, y, sec)
    local kind = sec.kind or "buttons"

    if kind == "buttons" then
        local col, row = 0, 0
        for _, d in ipairs(sec.items) do
            local span = d.span or 1
            if col + span > COLS then col = 0; row = row + 1 end
            local w = span * BTN_W + (span - 1) * GAP
            local b = MakeButton(f, w, BTN_H, d.label, sec.color)
            b:SetPoint("TOPLEFT", f, "TOPLEFT", PAD + col * (BTN_W + GAP), y - row * (BTN_H + GAP))
            b.tipFn = function(self)
                local word = d.wordFn and d.wordFn() or d.word
                ShowTip(self, T(d.label), T(d.tip) .. (word and ("\n|cff" .. THEME.info .. T("Order: ") .. word
                    .. (d.whisper and ("  (" .. T("whisper to your target") .. ")") or "") .. "|r") or ""), self.color)
            end
            if d.fn then
                -- a button with its own action (TEAM tab, Positions): usable alone unless it says otherwise
                b.needsGroup = d.needsGroup or false
                b.action = function() return d.fn() end
            else
                b.needsGroup = not d.whisper
                b.needsBot = d.whisper and true or false
                b.action = function()
                    if d.whisper then return Whisper(d.word) end
                    return Say(d.word, d.chat)
                end
            end
            -- mini bar: every order button can be pinned (right-click); its id survives a reload
            b.pinId = d.pinId or (d.fn and ("f:" .. d.label) or ((d.whisper and "w:" or "g:") .. d.word))
            AddOrderIcon(b, b.pinId, "INV_Misc_Note_02")
            PIN_REGISTRY[b.pinId] = { label = d.label, tip = d.tip, run = b.action, needsGroup = b.needsGroup, needsBot = b.needsBot,
                                      word = d.wordFn or d.word, whisper = d.whisper, color = sec.color, category = sec.category }
            b:RegisterForClicks("LeftButtonUp", "RightButtonUp")
            allButtons[#allButtons + 1] = b
            col = col + span
        end
        return (row + 1) * BTN_H + row * GAP

    elseif kind == "segments" then
        -- sec.perRow: more options than fit in one row go on to the next row(s)
        local n = sec.perRow or #sec.options
        local rows = math.ceil(#sec.options / n)
        local segW = math.floor((INNER_W - (n - 1) * GAP) / n)
        segs[sec.key] = segs[sec.key] or {}
        for i, o in ipairs(sec.options) do
            local c, r = (i - 1) % n, math.floor((i - 1) / n)
            local w = (c == n - 1) and (INNER_W - (n - 1) * (segW + GAP)) or segW
            local b = MakeButton(f, w, SEG_H, o.label, o.color or sec.color)
            b.isSegment = true
            b.index = i
            b:SetPoint("TOPLEFT", f, "TOPLEFT", PAD + c * (segW + GAP), y - r * (SEG_H + GAP))
            b.tipFn = function(self)
                local extra = sec.localOnly and "" or ("\n|cff" .. THEME.info .. T("Order: ") .. o.word .. "|r")
                ShowTip(self, T(sec.tipPrefix or "") .. T(o.label), T(o.tip) .. extra, self.color)
            end
            b.needsGroup = not sec.localOnly
            b.action = function()
                if sec.localOnly then
                    DB[sec.key] = i
                    ApplySegments(sec.key)
                    if sec.onChange then sec.onChange(i) end
                elseif Say(o.word) then   -- only switch the highlight when the order really went out
                    DB[sec.key] = i
                    ApplySegments(sec.key)
                end
            end
            allButtons[#allButtons + 1] = b
            if not sec.localOnly and sec.key ~= "stance" then
                PIN_REGISTRY["g:" .. o.word] = { label = o.label, word = o.word, tip = o.tip, run = b.action, needsGroup = true, color = sec.color, category = sec.category }
            end
            if o.word then
                local prefix = sec.key == "stance" and "s:" or "g:"
                AddOrderIcon(b, prefix .. o.word, "INV_Misc_Map_01")
            end
            segs[sec.key][#segs[sec.key] + 1] = b
            Paint(b)
        end
        return rows * SEG_H + (rows - 1) * GAP

    elseif kind == "slider" then
        -- follow distance 1-20 yd; the order is sent when you let go of the slider
        local trackW = INNER_W - 52
        local s = CreateFrame("Slider", nil, f)
        s:SetOrientation("HORIZONTAL")
        s:SetSize(trackW, 22)
        s:SetPoint("TOPLEFT", f, "TOPLEFT", PAD, y)
        s:EnableMouse(true)
        local track = Tex(s, "BACKGROUND", THEME.border)
        track:SetHeight(4)
        track:SetPoint("LEFT", s, "LEFT", 0, 0)
        track:SetPoint("RIGHT", s, "RIGHT", 0, 0)
        local fill = Tex(s, "BORDER", sec.color)
        fill:SetHeight(4)
        fill:SetPoint("LEFT", s, "LEFT", 0, 0)
        s:SetThumbTexture("Interface\\Buttons\\WHITE8X8")
        local thumb = s:GetThumbTexture()
        thumb:SetSize(8, 16)
        thumb:SetVertexColor(THEME.text[1], THEME.text[2], THEME.text[3])
        local val = NewText(f, 10, THEME.text)
        val:SetPoint("TOPLEFT", f, "TOPLEFT", PAD + trackW + 10, y - 5)
        s:SetMinMaxValues(1, 20)
        s:SetValueStep(1)
        if s.SetObeyStepOnDrag then s:SetObeyStepOnDrag(true) end
        local shown = DB.distance
        local function ShowVal(v)
            v = math.floor(v + 0.5)
            shown = v
            val:SetText(T("%d yd"):format(v))
            fill:SetWidth(math.max(1, (v - 1) / 19 * trackW))
        end
        langHooks[#langHooks + 1] = function() ShowVal(shown) end
        s:SetScript("OnValueChanged", function(_, v) ShowVal(v) end)
        local function SetDistance(v)
            if Say("distance " .. v) then DB.distance = v end
            s:SetValue(DB.distance)
        end
        for distance = 1, 20 do
            local word = "distance " .. distance
            PIN_REGISTRY["g:" .. word] = { label = "Follow distance", word = word, tip = "Follow distance", needsGroup = true,
                run = function() SetDistance(distance) end, color = sec.color }
        end
        s:SetScript("OnMouseUp", function(self) SetDistance(math.floor(self:GetValue() + 0.5)) end)
        s:SetScript("OnEnter", function(self)
            ShowTip(self, T("Follow distance"),
                T("How many yards the bots follow you (1-20). Drag, the order is sent when you let go.")
                .. "\n|cff" .. THEME.info .. T("Order: ") .. "distance <1-20>|r", sec.color)
        end)
        s:SetScript("OnLeave", function() if GameTooltip then GameTooltip:Hide() end end)
        s:SetValue(DB.distance)
        ShowVal(DB.distance)
        return 22

    elseif kind == "icons" then
        -- eight raid icons; a click assigns the icon (with the chosen role) to your targeted bot
        local iw = math.floor((INNER_W - 7 * GAP) / 8)    -- 30
        for i = 1, 8 do
            local b = MakeButton(f, iw, 26, "", sec.color)
            b.noStrip = true
            b.labelKey = nil
            b:SetPoint("TOPLEFT", f, "TOPLEFT", PAD + (i - 1) * (iw + GAP), y)
            local ic = b:CreateTexture(nil, "OVERLAY")
            ic:SetTexture("Interface\\TargetingFrame\\UI-RaidTargetingIcons")
            local c, r = (i - 1) % 4, math.floor((i - 1) / 4)
            ic:SetTexCoord(c * 0.25, (c + 1) * 0.25, r * 0.25, (r + 1) * 0.25)
            ic:SetSize(18, 18)
            ic:SetPoint("CENTER")
            b.icon = ic
            b.needsBot = true
            b.tipFn = function(self)
                local role = MARK_ROLES[DB.markRole]
                ShowTip(self, T("Assign %s"):format(T(ICON_LABELS[i])),
                    T("Gives your targeted bot this raid icon with the role '%s'."):format(T(role.label))
                    .. "\n|cff" .. THEME.info .. T("Order: ") .. "assign <target> " .. ICONS[i] .. " " .. role.word .. "|r",
                    self.color)
            end
            b.action = function()
                local name = TargetBot()
                if name then Say("assign " .. name .. " " .. ICONS[i] .. " " .. MARK_ROLES[DB.markRole].word) end
            end
            PIN_REGISTRY["mark:" .. ICONS[i]] = { label = ICON_LABELS[i], tip = sec.name, run = b.action, needsBot = true, color = sec.color, category = sec.category }
            allButtons[#allButtons + 1] = b
            Paint(b)
        end
        return 26

    elseif kind == "target" then
        local fs = NewText(f, 10, THEME.text)
        fs:SetPoint("TOPLEFT", f, "TOPLEFT", PAD + 2, y - 1)
        targetLabels[#targetLabels + 1] = fs
        return 14

    elseif kind == "languages" then
        -- every client language: flag + its own name; the one in use is lit. Two columns.
        local cw = math.floor((INNER_W - GAP) / 2)
        for i, l in ipairs(LANGS) do
            local col, row = (i - 1) % 2, math.floor((i - 1) / 2)
            local w = (col == 1) and (INNER_W - cw - GAP) or cw
            local b = MakeButton(f, w, BTN_H, "", sec.color)
            b.isSegment, b.leftLabel, b.code = true, true, l.code
            b.labelKey = nil
            b.label.fbLang = l.code              -- the name always uses the font of its own language
            ApplyFont(b.label)
            b.label:SetText(l.name)
            b:SetPoint("TOPLEFT", f, "TOPLEFT", PAD + col * (cw + GAP), y - row * (BTN_H + GAP))
            DrawFlag(b, l.flag, 7, 5)
            b.tipFn = function(self) ShowTip(self, l.name .. "  (" .. l.code .. ")", T(LANG_TIP), self.color) end
            b.action = function() SetLang(l.code) end
            langCells[#langCells + 1] = b
            allButtons[#allButtons + 1] = b
            Paint(b)
        end
        return 6 * BTN_H + 5 * GAP

    elseif kind == "scale" then
        -- panel size 0.6 - 1.5, or the mini bar's (sec.mini) 0.6 - 2.0; applied when you let go
        local lo, hi = 0.6, (sec.mini or sec.mark) and 2.0 or 1.5
        local function Get()
            if sec.mark then return DB.markScale or DB.miniScale or 1.0 end
            return sec.mini and (DB.miniScale or 1.0) or (DB.scale or 0.9)
        end
        local trackW = INNER_W - 52
        local sl = CreateFrame("Slider", nil, f)
        sl:SetOrientation("HORIZONTAL")
        sl:SetSize(trackW, 22)
        sl:SetPoint("TOPLEFT", f, "TOPLEFT", PAD, y)
        sl:EnableMouse(true)
        local track = Tex(sl, "BACKGROUND", THEME.border)
        track:SetHeight(4)
        track:SetPoint("LEFT", sl, "LEFT", 0, 0)
        track:SetPoint("RIGHT", sl, "RIGHT", 0, 0)
        local fill = Tex(sl, "BORDER", sec.color)
        fill:SetHeight(4)
        fill:SetPoint("LEFT", sl, "LEFT", 0, 0)
        sl:SetThumbTexture("Interface\\Buttons\\WHITE8X8")
        local thumb = sl:GetThumbTexture()
        thumb:SetSize(8, 16)
        thumb:SetVertexColor(THEME.text[1], THEME.text[2], THEME.text[3])
        local val = NewText(f, 10, THEME.text)
        val:SetPoint("TOPLEFT", f, "TOPLEFT", PAD + trackW + 10, y - 5)
        sl:SetMinMaxValues(lo, hi)
        sl:SetValueStep(0.05)
        if sl.SetObeyStepOnDrag then sl:SetObeyStepOnDrag(true) end
        local function ShowVal(v)
            val:SetText(string.format("%.2f", v))
            fill:SetWidth(math.max(1, (v - lo) / (hi - lo) * trackW))
        end
        sl:SetScript("OnValueChanged", function(_, v) ShowVal(v) end)
        sl:SetScript("OnMouseUp", function(self)
            local v = math.floor(self:GetValue() * 20 + 0.5) / 20
            if sec.mark then ns.SetMarkScale(v) elseif sec.mini then ns.SetMiniScale(v) else ns.SetScale(v) end
        end)
        sl:SetScript("OnEnter", function(self)
            if sec.mark then
                ShowTip(self, T("Marker Bar Size"), T("Size of the raid marker bar. Drag, it changes when you let go."), sec.color)
                return
            end
            ShowTip(self, T(sec.mini and "Mini Bar Size" or "Panel Size"),
                T(sec.mini and "Size of the mini bar. Drag, it changes when you let go." or "Size of the panel. Drag, it changes when you let go."), sec.color)
        end)
        sl:SetScript("OnLeave", function() if GameTooltip then GameTooltip:Hide() end end)
        sl:SetValue(Get())
        ShowVal(Get())
        if sec.mark then f.markScaleSlider = sl elseif sec.mini then f.miniScaleSlider = sl else f.scaleSlider = sl end
        return 22

    elseif kind == "cctoggle" then
        -- one switch per kind of crowd control: lit = your bots may use it. "no <kind>" / "yes <kind>" as a party line (the
        -- server takes these only from the chat). The server keeps the setting until a restart; this shows what you set here.
        local per = 4
        local w = math.floor((INNER_W - (per - 1) * GAP) / per)
        for n, k in ipairs(CC_KINDS) do
            local col, row = (n - 1) % per, math.floor((n - 1) / per)
            local b = MakeButton(f, (col == per - 1) and (INNER_W - (per - 1) * (w + GAP)) or w, SEG_H, k.label, sec.color)
            b.isSegment = true
            b:SetPoint("TOPLEFT", f, "TOPLEFT", PAD + col * (w + GAP), y - row * (SEG_H + GAP))
            b.tipFn = function(self)
                local on = ccAllowed[k.word]
                ShowTip(self, T(k.label), T(k.tip) .. "\n|cff" .. THEME.info .. T(on and "Allowed. Click: forbid it." or "Forbidden. Click: allow it.")
                    .. "  " .. T("Order: ") .. (on and "no " or "yes ") .. k.word .. "|r", self.color)
            end
            b.needsGroup = true
            b.action = function()
                local want = not ccAllowed[k.word]
                if Say((want and "yes " or "no ") .. k.word, true) then
                    ccAllowed[k.word] = want
                    ns.PaintCc()
                end
            end
            AddOrderIcon(b, "cc:" .. k.word, "Spell_Nature_Polymorph")
            b.ccWord = k.word
            ccButtons[#ccButtons + 1] = b
            allButtons[#allButtons + 1] = b
        end
        ns.PaintCc()
        local rows = math.ceil(#CC_KINDS / per)
        return rows * SEG_H + (rows - 1) * GAP

    elseif kind == "finder" then
        -- dungeon finder (ForeverBotsPanel_Team.lua): "<  dungeon / levels  >", Queue / Cancel / Leave / Fill, status line
        local ui = { frame = f }
        ui.prev = MakeButton(f, 28, BTN_H, "<", sec.color)
        ui.prev.noStrip, ui.prev.labelKey = true, nil
        ui.prev:SetPoint("TOPLEFT", f, "TOPLEFT", PAD, y)
        ui.next = MakeButton(f, 28, BTN_H, ">", sec.color)
        ui.next.noStrip, ui.next.labelKey = true, nil
        ui.next:SetPoint("TOPLEFT", f, "TOPLEFT", PAD + INNER_W - 28, y)
        ui.choice = NewText(f, 10, THEME.text)
        ui.choice:SetPoint("TOP", f, "TOPLEFT", PAD + INNER_W / 2, y - 1)
        ui.choice:SetWidth(INNER_W - 64)
        ui.choice:SetWordWrap(false)
        ui.range = NewText(f, 9, THEME.muted)
        ui.range:SetPoint("TOP", ui.choice, "BOTTOM", 0, -1)
        ui.range:SetWidth(INNER_W - 64)
        local acts = { { "queue", "Queue" }, { "cancel", "Cancel" }, { "leave", "Leave" }, { "fill", "Fill Group" } }
        for i, a in ipairs(acts) do
            local b = MakeButton(f, BTN_W, BTN_H, a[2], sec.color)
            b:SetPoint("TOPLEFT", f, "TOPLEFT", PAD + (i - 1) * (BTN_W + GAP), y - BTN_H - GAP)
            b.tipFn = function(self) ShowTip(self, T(a[2]), T(FINDER_TIPS[a[1]]), self.color) end
            b.action = function() ns.Team.FinderActions[a[1]]() end
            AddOrderIcon(b, "finder:" .. a[1])
            PIN_REGISTRY["finder:" .. a[1]] = { label = a[2], tip = FINDER_TIPS[a[1]], run = b.action, color = sec.color }
            allButtons[#allButtons + 1] = b
        end
        ui.status = NewText(f, 9, THEME.muted)
        ui.status:SetPoint("TOPLEFT", f, "TOPLEFT", PAD + 2, y - 2 * (BTN_H + GAP) - 1)
        ui.status:SetWidth(INNER_W - 4)
        ui.status:SetJustifyH("LEFT")
        ui.status:SetJustifyV("TOP")
        allButtons[#allButtons + 1] = ui.prev
        allButtons[#allButtons + 1] = ui.next
        ns.Team.FinderAttach(ui)
        langHooks[#langHooks + 1] = ns.Team.FinderRefresh
        return 2 * (BTN_H + GAP) + 24

    elseif kind == "discord" then
        local b = MakeButton(f, INNER_W, BTN_H, "Join Discord", sec.color)
        b:SetPoint("TOPLEFT", f, "TOPLEFT", PAD, y)
        b.tipFn = function(self) ShowTip(self, "Discord", T(DISCORD_TIP), DISCORD) end
        b.action = function() ShowDiscord() end
        allButtons[#allButtons + 1] = b
        return BTN_H
    end
    return 0
end

-- The button width follows the longest label of ALL languages, so the panel keeps its width when the language changes:
-- one-column buttons, wide buttons (per column), segment rows and the tab bar are all checked. At most 96 px a button;
-- a label still wider than that gets a smaller font (FitButton).
local function SizeLayout()
    local need = 63
    local tabNeed = 0
    for _, l in ipairs(LANGS) do
        local code = l.code
        local function W(key, size) return EstimateWidth(TFor(code, key), size or 10) end
        local all = {}
        for _, pg in ipairs(PAGES) do all[#all + 1] = pg end
        all[#all + 1] = { label = "", isLang = true, sections = SETTINGS }    -- the settings window has the panel's width too
        for _, pg in ipairs(all) do
            if not pg.isLang then tabNeed = math.max(tabNeed, W(pg.label, 8) + 6) end
            for _, sec in ipairs(pg.sections) do
                local kind = sec.kind or "buttons"
                if kind == "buttons" then
                    for _, d in ipairs(sec.items) do
                        local span = d.span or 1
                        need = math.max(need, (W(d.label) + 29 - (span - 1) * GAP) / span)
                    end
                elseif kind == "segments" then
                    local n = sec.perRow or #sec.options
                    for _, o in ipairs(sec.options) do
                        local inner = n * (W(o.label) + (o.word and 27 or 10)) + (n - 1) * GAP
                        need = math.max(need, (inner - (COLS - 1) * GAP) / COLS)
                    end
                elseif kind == "finder" then
                    for _, k in ipairs({ "Queue", "Cancel", "Leave", "Fill Group" }) do need = math.max(need, W(k) + 29) end
                end
            end
        end
    end
    -- the tabs side by side (at 8 pt at the least)
    local panelForTabs = #PAGES * tabNeed + 2
    need = math.max(need, (panelForTabs - 2 * PAD - (COLS - 1) * GAP) / COLS)
    BTN_W = math.min(96, math.ceil(need))
    INNER_W = COLS * BTN_W + (COLS - 1) * GAP
    PANEL_W = INNER_W + 2 * PAD
end

local function Build()
    if panel then return end
    SizeLayout()
    panel = CreateFrame("Frame", "ForeverBotsPanelFrame", UIParent)
    -- the layer is set by ApplyStrata(): over the raid and party frames, under opened windows (or over everything)
    panel:SetFrameStrata("MEDIUM")
    panel:SetClampedToScreen(true)
    panel:SetMovable(true)
    panel:EnableMouse(true)
    panel:RegisterForDrag("LeftButton")
    panel:SetScript("OnDragStart", function(self)
        if DB.locked then return end
        if InCombatLockdown and InCombatLockdown() then
            PrintT("the panel can't be moved in combat — move it after the fight.")
            return
        end
        self:StartMoving()
    end)
    panel:SetScript("OnDragStop", function(self)
        self:StopMovingOrSizing()
        SavePos()
    end)
    panel:SetWidth(PANEL_W)

    -- frame: 1px outline + background
    local bd = Tex(panel, "BACKGROUND", THEME.border)
    bd:SetAllPoints()
    local bg = Tex(panel, "BORDER", THEME.bg)
    bg:SetPoint("TOPLEFT", 1, -1)
    bg:SetPoint("BOTTOMRIGHT", -1, 1)

    -- header
    local head = CreateFrame("Frame", nil, panel)
    head:SetHeight(HEAD_H)
    head:SetPoint("TOPLEFT", panel, "TOPLEFT", 1, -1)
    head:SetPoint("TOPRIGHT", panel, "TOPRIGHT", -1, -1)
    local headBg = Tex(head, "BACKGROUND", THEME.header)
    headBg:SetAllPoints()
    local headLine = Tex(head, "BORDER", THEME.gold, 0.55)
    headLine:SetHeight(1)
    headLine:SetPoint("BOTTOMLEFT", head, "BOTTOMLEFT", 0, 0)
    headLine:SetPoint("BOTTOMRIGHT", head, "BOTTOMRIGHT", 0, 0)

    panel.dot = Tex(head, "ARTWORK", THEME.bad)
    panel.dot:SetSize(6, 6)
    panel.dot:SetPoint("LEFT", head, "LEFT", 9, 0)

    titleFS = NewText(head, 10, THEME.gold)
    titleFS:SetPoint("LEFT", panel.dot, "RIGHT", 7, 0)
    titleFS:SetText(T("BOT ORDERS"))
    lastFS = NewText(head, 10, THEME.muted)
    lastFS:SetPoint("LEFT", titleFS, "RIGHT", 6, 0)
    lastFS:SetJustifyH("LEFT")
    if lastFS.SetWordWrap then lastFS:SetWordWrap(false) end

    -- invisible hit area over dot + title: tooltip with version and credits; still drags the panel
    local titleHit = CreateFrame("Button", nil, head)
    titleHit:SetPoint("TOPLEFT", panel.dot, "TOPLEFT", -4, 9)
    titleHit:SetPoint("BOTTOMRIGHT", titleFS, "BOTTOMRIGHT", 4, -9)
    titleHit:RegisterForDrag("LeftButton")
    titleHit:SetScript("OnDragStart", function() panel:GetScript("OnDragStart")(panel) end)
    titleHit:SetScript("OnDragStop",  function() panel:GetScript("OnDragStop")(panel) end)
    titleHit:SetScript("OnEnter", function(self)
        ShowTip(self, "ForeverBots Panel " .. VERSION,
            T("Bot orders panel for ForeverBots / PlayerbotV2.\nGreen dot: you are in a group. Red: no group.")
            .. "\n|cff" .. THEME.info .. T("Credits: ") .. CREDITS .. "|r")
    end)
    titleHit:SetScript("OnLeave", function() if GameTooltip then GameTooltip:Hide() end end)

    -- lock button: pin/unpin
    local lock = MakeIconButton(head, 18)
    lock:SetPoint("RIGHT", head, "RIGHT", -5, 0)
    panel.lockTex = lock:CreateTexture(nil, "ARTWORK")
    panel.lockTex:SetSize(13, 13)
    panel.lockTex:SetPoint("CENTER")
    lock:SetScript("OnClick", function()
        DB.locked = not DB.locked
        ApplyLock()
        PrintT(DB.locked and "panel locked (dragging disabled)." or "panel unlocked: drag it by the top bar.")
    end)
    lock.tipFn = function(self)
        ShowTip(self, T(DB.locked and "Panel locked" or "Panel unlocked"),
            T("Click: lock / unlock.\nDrag by the top bar (when unlocked).\nCommands: /fbp lock, /fbp unlock."))
    end
    ApplyLock()

    -- collapse button: a minus that turns into a plus while collapsed
    local colBtn = MakeIconButton(head, 18)
    colBtn:SetPoint("RIGHT", lock, "LEFT", -2, 0)
    local hbar = Tex(colBtn, "ARTWORK", THEME.muted)
    hbar:SetSize(8, 2)
    hbar:SetPoint("CENTER")
    panel.vbar = Tex(colBtn, "ARTWORK", THEME.muted)
    panel.vbar:SetSize(2, 8)
    panel.vbar:SetPoint("CENTER")
    panel.vbar:Hide()
    colBtn:SetScript("OnClick", function()
        DB.collapsed = not DB.collapsed
        ApplyCollapse(true)
    end)
    colBtn.tipFn = function(self)
        ShowTip(self, T(DB.collapsed and "Expand" or "Collapse"),
            T("Show / hide the buttons, keep only the header.\nCommand: /fbp collapse."))
    end

    -- mini bar: three small squares, a bar
    local miniBtn = MakeIconButton(head, 18)
    miniBtn:SetPoint("RIGHT", colBtn, "LEFT", -2, 0)
    for i = -1, 1 do
        local sq = Tex(miniBtn, "ARTWORK", THEME.muted)
        sq:SetSize(3, 3)
        sq:SetPoint("CENTER", i * 4, 0)
    end
    miniBtn:SetScript("OnClick", function() ns.SetMode("mini") end)
    miniBtn.tipFn = function(self)
        ShowTip(self, T("Mini Bar"), T("Switch to the small bar with your favourite orders. Right-click any button of the panel to add it to the bar. Command: /fbp mini."))
    end

    -- settings: language, size, mode, minimap button, Discord
    local gear = MakeIconButton(head, 18)
    gear:SetPoint("RIGHT", miniBtn, "LEFT", -2, 0)
    local gi = gear:CreateTexture(nil, "ARTWORK")
    gi:SetSize(13, 13)
    gi:SetPoint("CENTER")
    gi:SetTexture("Interface\\Icons\\INV_Misc_Gear_01")
    gi:SetTexCoord(0.08, 0.92, 0.08, 0.92)
    gi:SetDesaturated(true)
    gear:SetScript("OnClick", function() ns.ToggleSettings() end)
    gear.tipFn = function(self)
        ShowTip(self, T("Settings"), T("Language, size, mini bar, minimap button and Discord. Command: /fbp settings."))
    end
    lastFS:SetPoint("RIGHT", gear, "LEFT", -6, 0)

    -- tab bar
    tabBar = CreateFrame("Frame", nil, panel)
    tabBar:SetHeight(TAB_H)
    tabBar:SetPoint("TOPLEFT", panel, "TOPLEFT", 1, -(1 + HEAD_H))
    tabBar:SetPoint("TOPRIGHT", panel, "TOPRIGHT", -1, -(1 + HEAD_H))
    local tabLine = Tex(tabBar, "BORDER", THEME.border)
    tabLine:SetHeight(1)
    tabLine:SetPoint("BOTTOMLEFT", tabBar, "BOTTOMLEFT", 0, 0)
    tabLine:SetPoint("BOTTOMRIGHT", tabBar, "BOTTOMRIGHT", 0, 0)
    local nTabs = #PAGES
    local tabW = math.floor((PANEL_W - 2) / nTabs)                   -- equal tabs; the last one takes the odd pixels
    for i, pg in ipairs(PAGES) do
        local t = CreateFrame("Button", nil, tabBar)
        t:SetSize((i == nTabs) and (PANEL_W - 2 - (nTabs - 1) * tabW) or tabW, TAB_H)
        t:SetPoint("TOPLEFT", tabBar, "TOPLEFT", (i - 1) * tabW, 0)
        t.hl = Tex(t, "BACKGROUND", THEME.text)
        t.hl:SetAllPoints()
        t.hl:SetAlpha(0)
        t.ul = Tex(t, "ARTWORK", THEME.gold)
        t.ul:SetHeight(2)
        t.ul:SetPoint("BOTTOMLEFT", t, "BOTTOMLEFT", 0, 0)
        t.ul:SetPoint("BOTTOMRIGHT", t, "BOTTOMRIGHT", 0, 0)
        t.ul:SetAlpha(0)
        t.label = NewText(t, 9, THEME.muted)
        t.label:SetPoint("CENTER", 0, 1)
        t.label:SetText(pg.isLang and LANG_BY_CODE[lang].short or T(pg.label))
        FitTabLabel(t)
        t:SetScript("OnEnter", function(self)
            self.hl:SetAlpha(0.06)
            if pg.isLang then ShowTip(self, T("Language"), T(LANG_TIP)) end
        end)
        t:SetScript("OnLeave", function(self)
            self.hl:SetAlpha(0)
            if GameTooltip then GameTooltip:Hide() end
        end)
        t:SetScript("OnClick", function()
            if GameTooltip then GameTooltip:Hide() end
            SetPage(i, true)
        end)
        tabs[i] = t
    end

    -- body: one frame per tab
    body = CreateFrame("Frame", nil, panel)
    body:SetPoint("TOPLEFT", panel, "TOPLEFT", 0, -(1 + HEAD_H + TAB_H))
    body:SetPoint("BOTTOMRIGHT", panel, "BOTTOMRIGHT", 0, 0)
    for pi, pg in ipairs(PAGES) do
        local f = CreateFrame("Frame", nil, body)
        f:SetAllPoints(body)
        f:Hide()
        local y = -PAD
        for si, sec in ipairs(pg.sections) do
            if si > 1 then y = y - SEC_GAP end
            MakeSection(f, y, sec.name, sec.color)
            y = y - LABEL_H - 4
            y = y - BuildContent(f, y, sec)
        end
        f.fullH = 2 + HEAD_H + TAB_H + (-y) + PAD
        pages[pi] = f
    end
end

local function Restore()
    if not panel then return end
    panel:ClearAllPoints()
    local p = DB.pos
    if p and p.pt then
        local rel = (p.rel and _G[p.rel]) or UIParent
        panel:SetPoint(p.pt, rel, p.rpt or "CENTER", p.x or 0, p.y or 0)
    else
        panel:SetPoint("CENTER", UIParent, "CENTER", 0, 220)
    end
    panel:SetScale(DB.scale or 0.9)
    SetPage(DB.page, false)
    if DB.shown then panel:Show() else panel:Hide() end   -- ApplyMode() decides between panel and mini bar after both exist
end

local function Toggle()
    if not panel then return end
    local cur = (DB.mode == "mini" and miniFrame) or panel
    DB.shown = not cur:IsShown()
    if DB.shown then cur:Show() else cur:Hide() end
    if ns.ApplyMarkBar then ns.ApplyMarkBar() end
end


---------------------------------------------------------------------------------------------------- crowd control switches
function ns.PaintCc()
    for _, b in ipairs(ccButtons) do
        b.active = ccAllowed[b.ccWord] and true or false
        Paint(b)
    end
end

-- CC On / CC Off: every kind at once ("cc on" also allows Fear)
function ns.SetAllCc(on)
    if Say(on and "cc on" or "cc off") then
        for k in pairs(ccAllowed) do ccAllowed[k] = on and true or false end
        ns.PaintCc()
    end
end

---------------------------------------------------------------------------------------------------- settings window
-- a small header bar with a title and a drawn close cross, the panel's look
local function WindowHeader(f, titleKey, onClose)
    local head = CreateFrame("Frame", nil, f)
    head:SetHeight(HEAD_H)
    head:SetPoint("TOPLEFT", f, "TOPLEFT", 1, -1)
    head:SetPoint("TOPRIGHT", f, "TOPRIGHT", -1, -1)
    local bg = Tex(head, "BACKGROUND", THEME.header)
    bg:SetAllPoints()
    local line = Tex(head, "BORDER", THEME.gold, 0.55)
    line:SetHeight(1)
    line:SetPoint("BOTTOMLEFT", head, "BOTTOMLEFT", 0, 0)
    line:SetPoint("BOTTOMRIGHT", head, "BOTTOMRIGHT", 0, 0)
    local title = NewText(head, 10, THEME.gold)
    title:SetPoint("LEFT", head, "LEFT", 10, 0)
    title:SetText(T(titleKey))
    sectionTexts[#sectionTexts + 1] = { fs = title, key = titleKey }
    local close = MakeIconButton(head, 18)
    close:SetPoint("RIGHT", head, "RIGHT", -5, 0)
    for _, rot in ipairs({ 45, -45 }) do
        local l = Tex(close, "ARTWORK", THEME.muted)
        l:SetSize(11, 2)
        l:SetPoint("CENTER")
        if l.SetRotation then pcall(l.SetRotation, l, math.rad(rot)) end
    end
    close:SetScript("OnClick", onClose)
    close.tipFn = function(self) ShowTip(self, T("Close")) end
    head:EnableMouse(true)
    head:RegisterForDrag("LeftButton")
    head:SetScript("OnDragStart", function() f:StartMoving() end)
    head:SetScript("OnDragStop", function() f:StopMovingOrSizing() end)
    return head
end

-- the switches of the settings window show the settings as they are now
local function SyncSettings()
    DB.setMode = (DB.mode == "mini") and 2 or 1
    DB.setLock = DB.locked and 1 or 2
    DB.setEcho = DB.echo and 1 or 2
    DB.setMinimap = DB.minimapHide and 2 or 1
    DB.setOnTop = DB.onTop and 1 or 2
    DB.setMarkBar = DB.markBar or 2
    for _, k in ipairs({ "setMode", "setLock", "setEcho", "setMinimap", "setOnTop", "setMarkBar" }) do ApplySegments(k) end
    if settingsFrame and settingsFrame.body.scaleSlider then settingsFrame.body.scaleSlider:SetValue(DB.scale or 0.9) end
    if settingsFrame and settingsFrame.body.miniScaleSlider then settingsFrame.body.miniScaleSlider:SetValue(DB.miniScale or 1.0) end
    if settingsFrame and settingsFrame.body.markScaleSlider then settingsFrame.body.markScaleSlider:SetValue(DB.markScale or DB.miniScale or 1.0) end
end

local function BuildSettings()
    local f = CreateFrame("Frame", "ForeverBotsPanelSettings", UIParent)
    f:SetFrameStrata("DIALOG")
    f:SetClampedToScreen(true)
    f:SetMovable(true)
    f:EnableMouse(true)
    f:SetWidth(PANEL_W)
    local bd = Tex(f, "BACKGROUND", THEME.border)
    bd:SetAllPoints()
    local bg = Tex(f, "BORDER", THEME.bg)
    bg:SetPoint("TOPLEFT", 1, -1)
    bg:SetPoint("BOTTOMRIGHT", -1, 1)
    WindowHeader(f, "SETTINGS", function() f:Hide() end)
    local body = CreateFrame("Frame", nil, f)
    body:SetPoint("TOPLEFT", f, "TOPLEFT", 0, -(1 + HEAD_H))
    body:SetPoint("BOTTOMRIGHT", f, "BOTTOMRIGHT", 0, 0)
    f.body = body
    local y = -PAD
    for si, sec in ipairs(SETTINGS) do
        if si > 1 then y = y - SEC_GAP end
        MakeSection(body, y, sec.name, sec.color)
        y = y - LABEL_H - 4
        y = y - BuildContent(body, y, sec)
    end
    local ver = NewText(body, 9, THEME.muted)
    ver:SetPoint("BOTTOMRIGHT", body, "BOTTOMRIGHT", -PAD, 6)
    ver:SetText("v" .. VERSION .. "  ·  " .. CREDITS)
    f:SetHeight(2 + HEAD_H + (-y) + PAD + 14)
    f:SetPoint("CENTER", UIParent, "CENTER", 0, 60)
    f:SetScale(DB.scale or 0.9)
    f:SetScript("OnShow", SyncSettings)
    if UISpecialFrames then tinsert(UISpecialFrames, "ForeverBotsPanelSettings") end   -- Esc closes it
    f:Hide()
    return f
end

function ns.ToggleSettings()
    if ns.OpenBlizzSettings and ns.OpenBlizzSettings() then return end
    if not settingsFrame then settingsFrame = BuildSettings(); ApplyLanguage() end
    if settingsFrame:IsShown() then settingsFrame:Hide() else settingsFrame:Show() end
end

---------------------------------------------------------------------------------------------------- mini bar
-- The bar itself is ForeverBotsPanel_Mini.lua (categories with flyouts, favourites, key bindings, lamps). What it needs
-- from here: the registry of every order button, the saved settings, the crowd control and stance switches, Say.
ns.MiniAPI = {
    PIN = PIN_REGISTRY, CC_KINDS = CC_KINDS, ccAllowed = ccAllowed, STANCES = STANCES,
    GetDB = function() return DB end,
    HasGroup = function() return Channel() ~= nil end,
    Say = function(...) return Say(...) end,
    ApplySegments = function(key) ApplySegments(key) end,
    PaintCc = function() if ns.PaintCc then ns.PaintCc() end end,
    RefreshStatus = function() RefreshStatus() end,
    MarkFrame = function() return markFrame end,
    LangHooks = langHooks,
    Version = VERSION,
}

local function BuildMini()
    if ns.Mini and ns.Mini.Build then miniFrame = ns.Mini.Build() end
end

-- right-click: a panel button joins the bar, a bar button leaves it
function ns.TogglePin(id)
    if ns.Mini and ns.Mini.TogglePin then ns.Mini.TogglePin(id) end
end

---------------------------------------------------------------------------------------------------- modes, size, lock
local function ApplyMode()
    if not panel then return end
    local mini = DB.mode == "mini"
    if mini then
        panel:Hide()
        if DB.shown then miniFrame:Show() else miniFrame:Hide() end
    else
        miniFrame:Hide()
        if DB.shown then panel:Show() else panel:Hide() end
    end
    if ns.ApplyMarkBar then ns.ApplyMarkBar() end
end

function ns.SetMode(m)
    DB.mode = (m == "mini") and "mini" or "full"
    DB.shown = true
    ApplyMode()
    if settingsFrame and settingsFrame:IsShown() then SyncSettings() end
    if ns.RefreshBlizzSettings then ns.RefreshBlizzSettings() end
end

function ns.SetScale(v)
    DB.scale = math.max(0.6, math.min(1.5, v))
    if panel then panel:SetScale(DB.scale); SavePos() end
    if settingsFrame then settingsFrame:SetScale(DB.scale) end
end

-- The layer of the panel and the mini bar. The raid and party frames sit on the MEDIUM layer: in it, high up (level 60),
-- the panel stays over them, while an opened window (character, bags ...) raises itself above it as before.
-- "Always on top": the HIGH layer, over the game's windows too.
local function ApplyStrata()
    local strata = DB.onTop and "HIGH" or "MEDIUM"
    if panel then
        panel:SetFrameStrata(strata)
        panel:SetFrameLevel(60)
    end
    if miniFrame then ns.Mini.SetAppearance(strata, DB.miniScale) end
    -- the marker bar holds secure buttons: its layer changes out of combat only
    if markFrame and ns.MarkSafe then
        ns.MarkSafe(function() markFrame:SetFrameStrata(strata); markFrame:SetFrameLevel(60) end)
    end
end

function ns.SetOnTop(on)
    DB.onTop = on and true or false
    ApplyStrata()
end

-- the mini bar has a size of its own (it is small by nature)
function ns.SetMiniScale(v)
    DB.miniScale = math.max(0.6, math.min(2.0, v))
    if miniFrame then ns.Mini.SetAppearance(DB.onTop and "HIGH" or "MEDIUM", DB.miniScale) end
    if not DB.markScale and markFrame and ns.MarkSafe then ns.MarkSafe(function() markFrame:SetScale(DB.miniScale) end) end
end

-- the raid marker bar's own size (secure buttons: in combat it changes after the fight)
function ns.SetMarkScale(v)
    DB.markScale = math.max(0.6, math.min(2.0, v))
    if markFrame and ns.MarkSafe then ns.MarkSafe(function() markFrame:SetScale(DB.markScale) end) end
    if ns.RefreshBlizzSettings then ns.RefreshBlizzSettings() end
end

function ns.SetLocked(on)
    DB.locked = on and true or false
    ApplyLock()
end


---------------------------------------------------------------------------------------------------- raid marker bar
-- Eight raid target icons. A click puts that icon on your target, a click on the icon it already carries takes it off, a
-- right-click (or the cross at the right end) clears your target's icon. SetRaidTarget() is protected on this client, so the
-- icons are secure action buttons (SecureActionButtonTemplate, type "raidtarget"): the game sets the icon itself. In a raid only
-- the leader and the assistants may mark (the bar says so). Shown with the mini bar, always, or never (DB.markBar 2 / 3 / 1); the
-- mini bar's size. A frame with secure buttons can't be shown, hidden, scaled or moved in combat: that waits for the fight's end.
local MARK_ORDER = { 8, 7, 6, 5, 4, 3, 2, 1 }      -- skull first, star last
local MARK_SIZE, MARK_STEP = 26, 29

local function CanMark()
    if IsInRaid and IsInRaid() then
        return (UnitIsGroupLeader and UnitIsGroupLeader("player")) or (UnitIsGroupAssistant and UnitIsGroupAssistant("player"))
    end
    return true
end

-- runs before the game's own click: only says why nothing will happen (it can't stop or change the secure click)
local function MarkHint()
    if not (UnitExists and UnitExists("target")) then PrintT("target something first.")
    elseif not CanMark() then PrintT("only the raid leader or an assistant can set marks.") end
end

-- changes to the bar that combat forbids, done once the fight is over
local markPending = false
local function MarkSafe(fn)
    if InCombatLockdown and InCombatLockdown() then markPending = true; return false end
    fn()
    return true
end

local function SaveMarkPos()
    local pt, _, rpt, x, y = markFrame:GetPoint(1)
    DB.markPos = { pt = pt, rpt = rpt, x = math.floor(x + 0.5), y = math.floor(y + 0.5) }
end

-- a secure button in the bar's look: its click is the game's, our scripts only draw hover and tooltip
local function SecureMarkButton(parent, size)
    local b = CreateFrame("Button", nil, parent, "SecureActionButtonTemplate")
    b:SetSize(size, size)
    b:RegisterForClicks("AnyUp", "AnyDown")     -- the template acts on up or down, as the client's key-down setting says
    b:SetAttribute("unit", "target")
    b.hl = Tex(b, "OVERLAY", THEME.text, 0.15)
    b.hl:SetPoint("TOPLEFT", 1, -1)
    b.hl:SetPoint("BOTTOMRIGHT", -1, 1)
    b.hl:Hide()
    b:HookScript("OnLeave", function(self) self.hl:Hide(); if GameTooltip then GameTooltip:Hide() end end)
    b:SetScript("PreClick", function(_, _, down) if not down then MarkHint() end end)
    return b
end

local function BuildMarkBar()
    local f = CreateFrame("Frame", "ForeverBotsPanelMarks", UIParent)
    markFrame = f
    f:SetFrameStrata("MEDIUM")
    f:SetClampedToScreen(true)
    f:SetMovable(true)
    f:EnableMouse(true)
    f:SetSize(18 + #MARK_ORDER * MARK_STEP + 26, MARK_SIZE + 8)
    local bd = Tex(f, "BACKGROUND", THEME.border)
    bd:SetAllPoints()
    local bg = Tex(f, "BORDER", THEME.bg)
    bg:SetPoint("TOPLEFT", 1, -1)
    bg:SetPoint("BOTTOMRIGHT", -1, 1)
    -- the left end: grip for dragging, in the mini bar's look
    local grip = CreateFrame("Frame", nil, f)
    grip:SetPoint("TOPLEFT", 1, -1)
    grip:SetPoint("BOTTOMLEFT", 1, 1)
    grip:SetWidth(14)
    local gbg = Tex(grip, "ARTWORK", THEME.header)
    gbg:SetAllPoints()
    local gline = Tex(grip, "OVERLAY", THEME.gold, 0.55)
    gline:SetWidth(1)
    gline:SetPoint("TOPRIGHT")
    gline:SetPoint("BOTTOMRIGHT")
    for i = -1, 1 do
        local d = Tex(grip, "OVERLAY", THEME.muted)
        d:SetSize(2, 2)
        d:SetPoint("CENTER", 0, i * 4)
    end
    f.grip = grip
    grip:EnableMouse(true)
    grip:RegisterForDrag("LeftButton")
    -- moved on its own, docked or not; let go next to the mini bar's edge it snaps on (ForeverBotsPanel_Mini.lua)
    grip:SetScript("OnDragStart", function()
        if DB.locked then return end
        if InCombatLockdown and InCombatLockdown() then PrintT("the panel can't be moved in combat — move it after the fight.") return end
        f:StartMoving()
        if ns.Mini and ns.Mini.MarkDrag then ns.Mini.MarkDrag(true) end
    end)
    grip:SetScript("OnDragStop", function()
        f:StopMovingOrSizing()
        if ns.Mini and ns.Mini.MarkDrag then ns.Mini.MarkDrag(false) end
        if not (ns.Mini and ns.Mini.MarkDropped and ns.Mini.MarkDropped()) then SaveMarkPos() end
    end)
    grip:SetScript("OnEnter", function(self)
        ShowTip(self, T("Raid Markers"), T("Raid marker bar. Drag it by this end. Click an icon: it goes on your target; click it again or right-click: it comes off.")
            .. "\n|cffd4a34c" .. T("Drop it at any edge of the mini bar: it snaps on, turns with the bar and moves with it. Drag it away: it stands on its own.") .. "|r")
    end)
    grip:SetScript("OnLeave", function() if GameTooltip then GameTooltip:Hide() end end)

    f.buttons = {}
    for n, i in ipairs(MARK_ORDER) do
        local b = SecureMarkButton(f, MARK_SIZE)
        b:SetPoint("LEFT", f, "LEFT", 18 + (n - 1) * MARK_STEP, 0)
        -- left click: this icon on / off (the game toggles), right click: the target's icon off
        b:SetAttribute("type", "raidtarget")
        b:SetAttribute("action", "toggle")
        b:SetAttribute("marker", i)
        b:SetAttribute("type2", "raidtarget")
        b:SetAttribute("action2", "clear")
        b.bd = Tex(b, "BACKGROUND", THEME.border)
        b.bd:SetAllPoints()
        b.bg = Tex(b, "BORDER", THEME.btn)
        b.bg:SetPoint("TOPLEFT", 1, -1)
        b.bg:SetPoint("BOTTOMRIGHT", -1, 1)
        local ic = b:CreateTexture(nil, "ARTWORK")
        ic:SetPoint("TOPLEFT", 3, -3)
        ic:SetPoint("BOTTOMRIGHT", -3, 3)
        ic:SetTexture("Interface\\TargetingFrame\\UI-RaidTargetingIcons")
        local c, r = (i - 1) % 4, math.floor((i - 1) / 4)
        ic:SetTexCoord(c * 0.25, (c + 1) * 0.25, r * 0.25, (r + 1) * 0.25)
        b.index = i
        b:HookScript("OnEnter", function(self)
            self.hl:Show()
            local name = _G["RAID_TARGET_" .. self.index] or T(ICON_LABELS[self.index])
            ShowTip(self, name, T("Click: put this mark on your target. Right-click or click again: remove it."))
        end)
        f.buttons[n] = b
    end
    -- the right end: take the mark off your target
    local clear = SecureMarkButton(f, 22)
    f.clear = clear
    clear:SetPoint("RIGHT", f, "RIGHT", -2, 0)
    clear:SetAttribute("type", "raidtarget")
    clear:SetAttribute("action", "clear")
    for _, rot in ipairs({ 45, -45 }) do
        local l = Tex(clear, "ARTWORK", THEME.muted)
        l:SetSize(11, 2)
        l:SetPoint("CENTER")
        if l.SetRotation then pcall(l.SetRotation, l, math.rad(rot)) end
    end
    clear:HookScript("OnEnter", function(self) self.hl:Show(); ShowTip(self, T("Remove Mark"), T("Remove the mark from your target.")) end)

    -- the icon your target carries now is lit; after a fight the waiting changes are made
    -- In combat the client may hand the target's icon out as a "secret" value, which add-on code may not compare: then no icon
    -- is lit until the value can be read again.
    local function Lit()
        local cur = UnitExists and UnitExists("target") and GetRaidTargetIndex and GetRaidTargetIndex("target")
        if cur ~= nil and issecretvalue and issecretvalue(cur) then cur = nil end
        for _, b in ipairs(f.buttons) do
            SetTex(b.bd, (cur == b.index) and THEME.gold or THEME.border)
        end
    end
    f:RegisterEvent("PLAYER_TARGET_CHANGED")
    f:RegisterEvent("RAID_TARGET_UPDATE")
    f:RegisterEvent("PLAYER_REGEN_ENABLED")
    f:SetScript("OnEvent", function(_, event)
        if event == "PLAYER_REGEN_ENABLED" then
            if markPending then
                markPending = false
                f:SetScale(DB.markScale or DB.miniScale or 1.0)
                f:SetFrameStrata(DB.onTop and "HIGH" or "MEDIUM")
                f:SetFrameLevel(60)
                ns.ApplyMarkBar()
            end
            return
        end
        Lit()
    end)
    f:SetScript("OnShow", Lit)

    local p = DB.markPos
    if p and p.pt then f:SetPoint(p.pt, UIParent, p.rpt or p.pt, p.x or 0, p.y or 0)
    else f:SetPoint("CENTER", UIParent, "CENTER", 0, -222) end
    f:SetScale(DB.markScale or DB.miniScale or 1.0)
    f:Hide()
end

-- shown with the mini bar (2), always (3) or never (1); in combat: after the fight
function ns.ApplyMarkBar()
    if not markFrame then return end
    MarkSafe(function()
        local m = DB.markBar or 2
        local show = (m == 3 and DB.shown) or (m == 2 and DB.mode == "mini" and DB.shown)
        markFrame:SetShown(show and true or false)
    end)
end

function ns.SetMarkBar(m)
    DB.markBar = math.max(1, math.min(3, tonumber(m) or 2))
    ns.ApplyMarkBar()
    if ns.RefreshBlizzSettings then ns.RefreshBlizzSettings() end
end
ns.MarkSafe = MarkSafe

---------------------------------------------------------------------------------------------------- minimap button
local function PlaceMinimap()
    local a = math.rad(DB.minimapAngle or 215)
    local r = (Minimap:GetWidth() / 2) + 5
    mmButton:ClearAllPoints()
    mmButton:SetPoint("CENTER", Minimap, "CENTER", math.cos(a) * r, math.sin(a) * r)
end

local function BuildMinimap()
    if not Minimap then return end
    local b = CreateFrame("Button", "ForeverBotsPanelMinimapButton", Minimap)
    mmButton = b
    b:SetSize(31, 31)
    b:SetFrameStrata("MEDIUM")
    b:SetFrameLevel((Minimap:GetFrameLevel() or 1) + 8)
    b:RegisterForClicks("LeftButtonUp", "RightButtonUp")
    b:RegisterForDrag("LeftButton")
    local icon = b:CreateTexture(nil, "BACKGROUND")
    icon:SetSize(20, 20)
    icon:SetPoint("CENTER", 0, 1)
    icon:SetTexture("Interface\\Icons\\INV_Misc_GroupNeedMore")
    icon:SetTexCoord(0.08, 0.92, 0.08, 0.92)
    local border = b:CreateTexture(nil, "OVERLAY")
    border:SetSize(53, 53)
    border:SetPoint("TOPLEFT")
    border:SetTexture("Interface\\Minimap\\MiniMap-TrackingBorder")
    b:SetHighlightTexture("Interface\\Minimap\\UI-Minimap-ZoomButton-Highlight")
    b:SetScript("OnClick", function(_, mouse)
        if mouse == "RightButton" then ns.ToggleSettings()
        elseif IsShiftKeyDown and IsShiftKeyDown() then ns.SetMode(DB.mode == "mini" and "full" or "mini")
        else Toggle() end
    end)
    b:SetScript("OnDragStart", function(self)
        self:SetScript("OnUpdate", function()
            local mx, my = Minimap:GetCenter()
            local cx, cy = GetCursorPosition()
            local sc = Minimap:GetEffectiveScale()
            DB.minimapAngle = math.deg(math.atan2(cy / sc - my, cx / sc - mx))
            PlaceMinimap()
        end)
    end)
    b:SetScript("OnDragStop", function(self) self:SetScript("OnUpdate", nil) end)
    b:SetScript("OnEnter", function(self)
        if not GameTooltip then return end
        GameTooltip:SetOwner(self, "ANCHOR_LEFT")
        GameTooltip:SetText("ForeverBots Panel " .. VERSION, THEME.gold[1], THEME.gold[2], THEME.gold[3])
        GameTooltip:AddLine(T("Left-click: panel on / off"), 1, 1, 1)
        GameTooltip:AddLine(T("Shift-click: full panel / mini bar"), 1, 1, 1)
        GameTooltip:AddLine(T("Right-click: settings"), 1, 1, 1)
        GameTooltip:AddLine(T("Drag: move round the minimap"), 0.6, 0.6, 0.6)
        GameTooltip:Show()
    end)
    b:SetScript("OnLeave", function() if GameTooltip then GameTooltip:Hide() end end)
    PlaceMinimap()
    if DB.minimapHide then b:Hide() end
end

function ns.SetMinimapShown(on)
    DB.minimapHide = not on
    if mmButton then mmButton:SetShown(on and true or false) end
end

---------------------------------------------------------------------------------------------------- the game's Options window
-- Options -> AddOns -> ForeverBots Panel. A canvas page (Settings.RegisterCanvasLayoutCategory, the way Questie and other add-ons
-- on this client do it), drawn with the game's own templates: checkboxes (SettingsCheckboxTemplate), the size slider
-- (OptionsSliderTemplate) and buttons (UIPanelButtonTemplate). Every text uses the panel's font for its language, so a
-- Russian or Chinese panel on a German client shows its letters. Not available (an older client) or in combat: our own window.
local blizzCategory
local blizz = { checks = {}, texts = {} }

local function BText(parent, size, color, key)
    local fs = NewText(parent, size, color)
    if key then fs:SetText(T(key)); blizz.texts[#blizz.texts + 1] = { fs = fs, key = key } end
    return fs
end

local function BTip(frame, titleKey, tipKey)
    frame:HookScript("OnEnter", function(self)
        if not GameTooltip then return end
        GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
        GameTooltip:SetText(T(titleKey), 1, 0.82, 0, 1, true)
        if tipKey then GameTooltip:AddLine(T(tipKey), 1, 1, 1, true) end
        GameTooltip:Show()
    end)
    frame:HookScript("OnLeave", function() if GameTooltip then GameTooltip:Hide() end end)
end

-- a game checkbox with a label right of it; the label is part of the click area
local function BCheck(parent, x, y, labelKey, tipKey, get, set, fontLang)
    local cb = CreateFrame("CheckButton", nil, parent, "SettingsCheckboxTemplate")
    cb:SetPoint("TOPLEFT", parent, "TOPLEFT", x, y)
    local fs = NewText(parent, 12, { 1, 1, 1 })
    if fontLang then fs.fbLang = fontLang; ApplyFont(fs) end
    fs:SetPoint("LEFT", cb, "RIGHT", 4, 0)
    if labelKey then fs:SetText(T(labelKey)); blizz.texts[#blizz.texts + 1] = { fs = fs, key = labelKey } end
    cb.label = fs
    cb:SetHitRectInsets(0, -170, 0, 0)
    cb.get = get
    cb:SetScript("OnClick", function(self)
        set(self:GetChecked() and true or false)
        ns.RefreshBlizzSettings()
    end)
    if labelKey then BTip(cb, labelKey, tipKey) end
    blizz.checks[#blizz.checks + 1] = cb
    return cb
end

local function BSection(parent, y, key)
    local fs = BText(parent, 13, THEME.gold, key)
    fs:SetPoint("TOPLEFT", parent, "TOPLEFT", 16, y)
    local line = parent:CreateTexture(nil, "ARTWORK")
    line:SetColorTexture(1, 1, 1, 0.12)
    line:SetHeight(1)
    line:SetPoint("LEFT", fs, "RIGHT", 8, 0)
    line:SetPoint("RIGHT", parent, "RIGHT", -24, 0)
    return fs
end

function ns.RefreshBlizzSettings()
    if not blizz.canvas then return end
    for _, cb in ipairs(blizz.checks) do cb:SetChecked(cb.get() and true or false) end
    if blizz.slider then blizz.slider:SetValue(DB.scale or 0.9) end
    if blizz.miniSlider then blizz.miniSlider:SetValue(DB.miniScale or 1.0) end
    if blizz.markSlider then blizz.markSlider:SetValue(DB.markScale or DB.miniScale or 1.0) end
end

local function BuildBlizzCanvas()
    local c = CreateFrame("Frame")
    blizz.canvas = c
    local title = BText(c, 16, THEME.gold, nil)
    title:SetPoint("TOPLEFT", c, "TOPLEFT", 16, -16)
    title:SetText("ForeverBots Panel")
    local sub = BText(c, 12, { 0.8, 0.8, 0.8 }, nil)
    sub:SetPoint("BOTTOMLEFT", title, "BOTTOMRIGHT", 8, 1)
    sub:SetText("v" .. VERSION .. "  ·  " .. CREDITS)

    -- language: one checkbox per language, its name in its own font, with the flag
    local y = -52
    BSection(c, y, "LANGUAGE")
    y = y - 24
    for i, l in ipairs(LANGS) do
        local col, row = (i - 1) % 3, math.floor((i - 1) / 3)
        local x = 16 + col * 200
        local cy = y - row * 30
        local cb = BCheck(c, x, cy, nil, nil, function() return lang == l.code end, function() SetLang(l.code) end, l.code)
        cb.label:SetText(l.name)
        cb.label:ClearAllPoints()
        cb.label:SetPoint("LEFT", cb, "RIGHT", 28, 0)
        local flag = CreateFrame("Frame", nil, c)
        flag:SetSize(20, 16)
        flag:SetPoint("LEFT", cb, "RIGHT", 4, 0)
        DrawFlag(flag, l.flag, 1, 1)
        BTip(cb, "Language", LANG_TIP)
    end
    y = y - 4 * 30 - 14

    -- display: size and mode
    BSection(c, y, "DISPLAY")
    y = y - 40
    -- two sizes side by side: the panel (0.6 - 1.5) and the mini bar (0.6 - 2.0)
    local function SizeSlider(x, labelKey, tipKey, hi, apply)
        local sl = CreateFrame("Slider", nil, c, "OptionsSliderTemplate")
        sl:SetPoint("TOPLEFT", c, "TOPLEFT", x, y)
        sl:SetWidth(220)
        sl:SetMinMaxValues(0.6, hi)
        sl:SetValueStep(0.05)
        if sl.SetObeyStepOnDrag then sl:SetObeyStepOnDrag(true) end
        if sl.Low then sl.Low:SetText("0.6") end
        if sl.High then sl.High:SetText(string.format("%.1f", hi)) end
        if sl.Text then
            sl.Text:SetText(T(labelKey))
            blizz.texts[#blizz.texts + 1] = { fs = sl.Text, key = labelKey }
        end
        local val = c:CreateFontString(nil, "OVERLAY", "GameFontHighlight")
        val:SetPoint("TOP", sl, "BOTTOM", 0, -2)
        sl:SetScript("OnValueChanged", function(_, v) val:SetText(string.format("%.2f", v)) end)
        sl:HookScript("OnMouseUp", function(self) apply(math.floor(self:GetValue() * 20 + 0.5) / 20) end)
        BTip(sl, labelKey, tipKey)
        return sl
    end
    blizz.slider = SizeSlider(24, "Panel Size", "Size of the panel. Drag, it changes when you let go.", 1.5, function(v) ns.SetScale(v) end)
    blizz.miniSlider = SizeSlider(304, "Mini Bar Size", "Size of the mini bar. Drag, it changes when you let go.", 2.0, function(v) ns.SetMiniScale(v) end)
    y = y - 48
    blizz.markSlider = SizeSlider(24, "Marker Bar Size", "Size of the raid marker bar. Drag, it changes when you let go.", 2.0, function(v) ns.SetMarkScale(v) end)
    y = y - 48
    local modeLbl = BText(c, 12, { 1, 1, 1 }, "Panel Mode")
    modeLbl:SetPoint("TOPLEFT", c, "TOPLEFT", 20, y - 6)
    BCheck(c, 180, y, "Full Panel", "All tabs and buttons.", function() return DB.mode ~= "mini" end, function() ns.SetMode("full") end)
    BCheck(c, 380, y, "Mini Bar", "A small bar with your favourite orders. Right-click a button of the full panel to add it to the bar.",
        function() return DB.mode == "mini" end, function() ns.SetMode("mini") end)
    y = y - 32
    local markLbl = BText(c, 12, { 1, 1, 1 }, "Marker Bar")
    markLbl:SetPoint("TOPLEFT", c, "TOPLEFT", 20, y - 6)
    local mopts = { { "Off", "No raid marker bar." }, { "With Mini Bar", "The raid marker bar shows together with the mini bar." },
                    { "Always", "The raid marker bar is always on screen, also with the full panel." } }
    for k, o in ipairs(mopts) do
        local cb = BCheck(c, 180 + (k - 1) * 140, y, o[1], o[2], function() return (DB.markBar or 2) == k end, function() ns.SetMarkBar(k) end)
        cb:SetHitRectInsets(0, -100, 0, 0)
    end
    y = y - 32
    -- the mini bar's look: upright, the marker bar docked to it, the bound keys on its icons
    local mbLbl = BText(c, 12, { 1, 1, 1 }, "Mini Bar")
    mbLbl:SetPoint("TOPLEFT", c, "TOPLEFT", 20, y - 6)
    local mbopts = {
        { "Upright", "The mini bar stands upright: categories and favourites from top to bottom. Also: right-click its left end.",
          function() return DB.miniVertical end, function(v) if ns.Mini then ns.Mini.SetVertical(v) end end },
        { "Dock Markers", "The raid marker bar sits right at the mini bar and moves with it (when it shows with the mini bar).",
          function() return DB.markDock end, function(v) if ns.Mini then ns.Mini.SetDock(v) end end },
        { "Show Keys", "The keys you bound to the mini bar (Key Bindings -> AddOns -> ForeverBots Panel) show on its icons.",
          function() return DB.miniKeys end, function(v) DB.miniKeys = v; if ns.Mini then ns.Mini.Layout() end end },
    }
    for k, o in ipairs(mbopts) do
        local cb = BCheck(c, 180 + (k - 1) * 140, y, o[1], o[2], o[3], o[4])
        cb:SetHitRectInsets(0, -100, 0, 0)
    end
    y = y - 44

    -- panel switches
    BSection(c, y, "PANEL")
    y = y - 24
    BCheck(c, 16, y, "Lock the panel", "The panel and the mini bar can't be dragged.", function() return DB.locked end, function(v) ns.SetLocked(v) end)
    BCheck(c, 16, y - 30, "Chat confirmations", "Every order you send is also confirmed in your chat.", function() return DB.echo end, function(v) DB.echo = v end)
    BCheck(c, 16, y - 60, "Show the minimap button", "Left-click: panel on / off. Shift-click: full panel / mini bar. Right-click: settings. Drag it round the minimap.",
        function() return not DB.minimapHide end, function(v) ns.SetMinimapShown(v) end)
    BCheck(c, 16, y - 90, "Always on top", "Panel and mini bar stay over every window of the game (bags, character ...). Off: over the raid and party frames, under opened windows.",
        function() return DB.onTop end, function(v) ns.SetOnTop(v) end)
    y = y - 90 - 44

    -- more: the bot window, the position, Discord
    BSection(c, y, "MORE")
    y = y - 26
    local defs = {
        { "Bot Window", "Opens the bot window: every bot you own with its details, what it wears and carries in its bags, its quests and its spec (/fbp bots).", function() ns.Manager.Toggle() end },
        { "Reset Position", "Moves the panel and the mini bar back to the middle of the screen.", function() ns.ResetPos() end },
        { "Join Discord", DISCORD_TIP, function() ShowDiscord() end },
    }
    for i, d in ipairs(defs) do
        local b = CreateFrame("Button", nil, c, "UIPanelButtonTemplate")
        b:SetSize(170, 24)
        b:SetPoint("TOPLEFT", c, "TOPLEFT", 16 + (i - 1) * 180, y)
        b:SetText(T(d[1]))
        b.fbKey = d[1]
        local fs = b:GetFontString()
        if fs then fs.fbSize = 11; texts[#texts + 1] = fs; ApplyFont(fs) end
        b:SetScript("OnClick", d[3])
        BTip(b, d[1], d[2])
        blizz.buttons = blizz.buttons or {}
        blizz.buttons[#blizz.buttons + 1] = b
    end

    c:SetScript("OnShow", ns.RefreshBlizzSettings)
    -- a language change relabels the page at once
    langHooks[#langHooks + 1] = function()
        for _, t in ipairs(blizz.texts) do t.fs:SetText(T(t.key)) end
        for _, b in ipairs(blizz.buttons or {}) do b:SetText(T(b.fbKey)) end
        ns.RefreshBlizzSettings()
    end
    return c
end

local function RegisterBlizzSettings()
    if not (Settings and Settings.RegisterCanvasLayoutCategory and Settings.RegisterAddOnCategory) then return end
    local ok, err = pcall(function()
        local canvas = BuildBlizzCanvas()
        blizzCategory = Settings.RegisterCanvasLayoutCategory(canvas, "ForeverBots Panel")
        Settings.RegisterAddOnCategory(blizzCategory)
    end)
    if not ok then blizzCategory = nil; Print("settings page: " .. tostring(err)) end
end

-- the game's Options window at our page; false when it can't open (no page, or in combat: the game keeps it closed then)
local function OpenBlizzSettings()   -- also ns.OpenBlizzSettings (the gear icon is built before this file part)
    if not blizzCategory or (InCombatLockdown and InCombatLockdown()) then return false end
    if SettingsPanel and SettingsPanel:IsShown() and SettingsPanel.GetCurrentCategory
        and SettingsPanel:GetCurrentCategory() == blizzCategory then
        pcall(HideUIPanel, SettingsPanel)
        return true
    end
    local id = blizzCategory.GetID and blizzCategory:GetID()
    if id and pcall(Settings.OpenToCategory, id) then return true end
    return pcall(Settings.OpenToCategory, blizzCategory) and true or false
end
ns.OpenBlizzSettings = OpenBlizzSettings

function ns.ResetPos()
    if panel then
        panel:ClearAllPoints()
        panel:SetPoint("CENTER", UIParent, "CENTER", 0, 220)
        SavePos()
    end
    if miniFrame then
        miniFrame:ClearAllPoints()
        miniFrame:SetPoint("CENTER", UIParent, "CENTER", 0, -180)
        DB.miniPos = nil
        ns.Mini.SavePos()
        ns.Mini.ResetFavourites()
    end
    PrintT("position reset to the center.")
end


---------------------------------------------------------------------------------------------------- loading and commands
local function Clamp(v, lo, hi, def)
    if type(v) ~= "number" or v < lo or v > hi then return def end
    return math.floor(v)
end

local loader = CreateFrame("Frame")
loader:RegisterEvent("ADDON_LOADED")
loader:SetScript("OnEvent", function(self, event, name)
    if event ~= "ADDON_LOADED" then
        if event == "PLAYER_ENTERING_WORLD" and panel then
            FitAll()
            if C_Timer and C_Timer.After then C_Timer.After(1, FitAll) end
        end
        RefreshStatus()          -- group or target changed: update dot, dimming, target texts
        return
    end
    if name ~= ADDON_NAME then return end
    self:UnregisterEvent("ADDON_LOADED")
    DB = ForeverBotsPanelDB
    if type(DB) ~= "table" then
        -- settings of the old FBPanelEN addon are taken over once
        DB = {}
        if type(FBPanelENDB) == "table" then
            for k, v in pairs(FBPanelENDB) do DB[k] = v end
        end
        ForeverBotsPanelDB = DB
    end
    for k, v in pairs(DEFAULTS) do
        if DB[k] == nil then DB[k] = v end
    end
    DB.stance    = Clamp(DB.stance, 1, #STANCES, 1)
    DB.page      = Clamp(DB.page, 1, #PAGES, 1)
    DB.markRole  = Clamp(DB.markRole, 1, #MARK_ROLES, 1)
    DB.distance  = Clamp(DB.distance, 1, 20, 8)
    DB.formation = Clamp(DB.formation, 1, 6, nil)
    DB.spacing   = Clamp(DB.spacing, 1, 3, nil)
    DB.addRole    = Clamp(DB.addRole, 1, 3, 3)
    DB.addGear    = Clamp(DB.addGear, 1, 6, 1)
    DB.finderRole = Clamp(DB.finderRole, 1, 4, 1)
    DB.placeShape = Clamp(DB.placeShape, 1, 8, 2)
    DB.placeGap   = Clamp(DB.placeGap, 1, 3, 2)
    DB.placeWho   = Clamp(DB.placeWho, 1, 5, 1)
    -- first start: the client's own language if the panel has it, English otherwise; afterwards the saved choice
    if DB.lang == "en" then DB.lang = "enUS" elseif DB.lang == "ru" then DB.lang = "ruRU" end   -- values of FBPanelEN 2.x
    if not LANG_BY_CODE[DB.lang] then
        local loc = GetLocale and GetLocale() or ""
        DB.lang = LANG_BY_CODE[loc] and loc or "enUS"
    end
    lang = DB.lang
    Build()
    Restore()
    BuildMini()
    BuildMarkBar()
    BuildMinimap()
    ApplyStrata()
    ApplyMode()
    RegisterBlizzSettings()
    ApplyAllSegments()
    ApplyLanguage()
    -- group / target events differ between client versions: ignore the ones that don't exist
    for _, ev in ipairs({ "GROUP_ROSTER_UPDATE", "PARTY_MEMBERS_CHANGED", "RAID_ROSTER_UPDATE",
                          "PLAYER_TARGET_CHANGED", "PLAYER_ENTERING_WORLD" }) do
        pcall(self.RegisterEvent, self, ev)
    end
    RefreshStatus()
    Print("|cff" .. THEME.info .. "v" .. VERSION .. "|r " .. T("bot orders panel ready: /fbp to show/hide, /fbp lock to pin, /fbp help for help."))
end)

SLASH_FBP1 = "/fbp"
SLASH_FBP2 = "/foreverbotspanel"
SlashCmdList.FBP = function(msg)
    msg = strtrim(msg or "")
    local verb, arg = strsplit(" ", strlower(msg))
    if verb == "lock" then
        DB.locked = true
        ApplyLock()
        PrintT("panel locked.")
    elseif verb == "unlock" then
        DB.locked = false
        ApplyLock()
        PrintT("panel unlocked: drag it by the top bar.")
    elseif verb == "collapse" then
        DB.collapsed = not DB.collapsed
        ApplyCollapse(true)
    elseif verb == "reset" then
        ns.ResetPos()
    elseif verb == "marks" or verb == "markers" then
        local m = (arg == "off" and 1) or (arg == "mini" and 2) or (arg == "always" and 3)
        if not m then m = ((DB.markBar or 2) == 1) and 3 or 1 end
        ns.SetMarkBar(m)
    elseif verb == "markscale" then
        local n = tonumber(arg)
        if n then ns.SetMarkScale(n) end
        PrintT("marker bar size: %.2f  (/fbp markscale 0.6-2.0)", DB.markScale or DB.miniScale or 1.0)
    elseif verb == "minilayout" then
        if ns.Mini then ns.Mini.SetVertical(not DB.miniVertical) end
    elseif verb == "miniscale" then
        local n = tonumber(arg)
        if n then ns.SetMiniScale(n) end
        PrintT("mini bar size: %.2f  (/fbp miniscale 0.6-2.0)", DB.miniScale or 1.0)
    elseif verb == "scale" then
        local n = tonumber(arg)
        if n and panel then
            DB.scale = math.max(0.6, math.min(1.5, n))
            panel:SetScale(DB.scale)
            SavePos()
        end
        PrintT("scale: %.2f  (/fbp scale 0.6-1.5)", DB.scale or 0.9)
    elseif verb == "echo" then
        if arg == "on" then DB.echo = true
        elseif arg == "off" then DB.echo = false
        else DB.echo = not DB.echo end
        PrintT("chat confirmations: %s  (/fbp echo on|off)", T(DB.echo and "on" or "off"))
    elseif verb == "lang" or verb == "language" then
        local want = FindLang(arg)
        if want then
            SetLang(want)
        else
            PrintT("language: %s", LANG_BY_CODE[lang].name)
            Print("/fbp lang  en | gb | de | es | mx | fr | it | ko | br | ru | cn | tw")
        end
    elseif verb == "settings" or verb == "options" or verb == "config" then
        ns.ToggleSettings()
    elseif verb == "keys" or verb == "macros" then
        ns.Shortcuts.Open()
    elseif verb == "run" then
        local id = msg:match("^%S+%s+(.+)$")
        if id and PIN_REGISTRY[id] then ns.Mini.Run(id) end
    elseif verb == "order" then
        ns.Shortcuts.Run(arg)
    elseif verb == "hire" then
        ns.Manager.OpenSection("recruit")
    elseif verb == "mini" then
        ns.SetMode("mini")
    elseif verb == "full" then
        ns.SetMode("full")
    elseif verb == "minimap" then
        ns.SetMinimapShown(DB.minimapHide)
    elseif verb == "bots" or verb == "window" then
        ns.Manager.Toggle()
    elseif verb == "create" or verb == "new" or verb == "creator" then
        if ns.Creator then ns.Creator.Toggle() end
    elseif verb == "help" then
        PrintT("ForeverBots Panel %s — six tabs: ORDERS (combat, position, regroup, stance), UTILITY (loot, vendor, quests, info, dungeon finder), GROUP (formation, spacing, distance, positions), TANKS (tank / raid icons, crowd control), BOT (whisper orders to your targeted bot) and TEAM (add, call and save bots, the bot window). Language, size, mini bar and Discord: the gear icon or the minimap button.", VERSION)
        PrintT("/fbp — show/hide;  /fbp settings;  /fbp mini | full;  /fbp minimap;  /fbp lock | unlock;  /fbp collapse;  /fbp bots — bot window;  /fbp reset;  /fbp scale 0.6-1.5;  /fbp echo on|off;  /fbp lang <code>.")
        PrintT("Credits: %s", CREDITS)
    else
        Toggle()
    end
end
