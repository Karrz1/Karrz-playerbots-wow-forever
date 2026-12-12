--[[
ForeverBots Panel: what the TEAM tab and the Positions sections do.
  * ".bot" lines (add, call saved, save, dismiss, regear, delete, quick party, dungeon finder) without chat:
    grouped as a hidden add-on message (FBOTS), alone as a whisper to yourself that the server takes as the command.
  * Add a bot with a role and a gear choice, Quick party, Raid ready.
  * The dungeon finder (status asked every 2 seconds while it is on screen).
  * Positions: "place <shape> <gap> <here|target> <who>" / "place follow <who>".

Ported from the ForeverBots add-on by Karrz (ForeverBots.lua, ForeverBots_Finder.lua, ForeverBots_Place.lua, GPL-2.0, see README).
]]

local ADDON, ns = ...
local Team = {}
ns.Team = Team

local function T(s) return ns.T and ns.T(s) or s end
local function DB() return ns.GetDB and ns.GetDB() or {} end
local function Print(s) if ns.Print then ns.Print(s) end end
local function PrintT(...) if ns.PrintT then ns.PrintT(...) end end
local function Say(word, chatOnly) return ns.Say and ns.Say(word, chatOnly) end
local function InCombat() return InCombatLockdown and InCombatLockdown() end

local ORDER_PREFIX = "FBOTS"
do
    local reg = C_ChatInfo and C_ChatInfo.RegisterAddonMessagePrefix or RegisterAddonMessagePrefix
    if reg then pcall(reg, ORDER_PREFIX) end
end

---------------------------------------------------------------------------------------------------- .bot lines
local queue, pumping = {}, false
local function SendGroupAddon(text, channel)
    local send = C_ChatInfo and C_ChatInfo.SendAddonMessage or SendAddonMessage
    if not send then return false, nil end
    local ok, res = pcall(send, ORDER_PREFIX, text, channel)
    if ok and (res == nil or res == true or res == 0 or (Enum and Enum.SendAddonMessageResult and res == Enum.SendAddonMessageResult.Success)) then
        return true
    end
    return false, ok and tonumber(res) or nil
end

-- One line after the other (the client throttles add-on messages: result 3 or 8 = wait and try again).
-- fromClick: this call runs straight from a click. Alone, a ".bot" line can only go out as a whisper to yourself, and the client
-- may block chat sent from a timer: so a later line waits (up to 10 s) for the group the first bot makes, then goes as a hidden
-- add-on message. Nothing is lost: a line that still can't go says so.
local GROUP_WAIT = 10
local function Pump(fromClick)
    local head = queue[1]
    if not head then pumping = false return end
    local channel, me = ns.Net.Channel()
    local sent, code
    if channel == "WHISPER" then
        if not fromClick and C_Timer and C_Timer.After then
            head.waited = (head.waited or 0) + 0.5
            if head.waited <= GROUP_WAIT then C_Timer.After(0.5, function() Pump(false) end) return end
            sent = false
        elseif ns.ChatLocked and ns.ChatLocked() then
            -- in combat the client blocks chat from add-on code ("Interface action failed"): the line waits in the chat box
            if ChatFrame_OpenChat then
                ChatFrame_OpenChat(head.text)
                PrintT('in combat: press Enter to send "%s".', head.text)
            end
            sent = true
        else
            sent = me and pcall(SendChatMessage, head.text, "WHISPER", nil, me) or false
        end
    else
        sent, code = SendGroupAddon(head.text, channel)
        if not sent and (code == 3 or code == 8) and C_Timer and C_Timer.After then
            C_Timer.After(1, function() Pump(false) end)
            return
        end
    end
    table.remove(queue, 1)
    if not sent then PrintT('could not send "%s": type it in chat.', head.text) end
    if queue[1] and C_Timer and C_Timer.After then C_Timer.After(0.2, function() Pump(false) end) else pumping = false end
    if head.done then head.done(sent) end
end

-- A ".bot ..." command, no chat: grouped as a hidden add-on message, alone as a whisper to yourself (the server runs it and
-- never delivers the whisper).
function Team.ServerCommand(text, done)
    queue[#queue + 1] = { text = text, done = done }
    if ns.ShowLast then ns.ShowLast(text) end
    if not pumping then
        pumping = true
        Pump(true)
    end
end
ns.ServerCommand = Team.ServerCommand

-- One ".bot" line right now, past the queue: the bot window's bulk delete paces itself (the server mutes after 10 chat
-- lines or 100 add-on messages without a pause of a second). Grouped: hidden add-on message, from a timer too. Alone: a
-- whisper to yourself, which may only go out from a click. Returns sent, code (3 / 8 = client throttle: try again), channel.
function Team.SendLineNow(text)
    local channel, me = ns.Net.Channel()
    if channel == "WHISPER" then
        if not me then return false, nil, channel end
        return pcall(SendChatMessage, text, "WHISPER", nil, me) and true or false, nil, channel
    end
    local sent, code = SendGroupAddon(text, channel)
    return sent, code, channel
end

---------------------------------------------------------------------------------------------------- add a bot
Team.ROLES = { "tank", "healer", "dps" }
Team.GEARS = { "match", "best", "bis", "t1", "t2", "t3" }
Team.CLASSES = {
    { key = "warrior", label = "Warrior", roles = { tank = true, dps = true } },
    { key = "paladin", label = "Paladin", roles = { tank = true, healer = true, dps = true } },
    { key = "shaman",  label = "Shaman",  roles = { healer = true, dps = true } },
    { key = "hunter",  label = "Hunter",  roles = { dps = true } },
    { key = "rogue",   label = "Rogue",   roles = { dps = true } },
    { key = "priest",  label = "Priest",  roles = { healer = true, dps = true } },
    { key = "mage",    label = "Mage",    roles = { dps = true } },
    { key = "warlock", label = "Warlock", roles = { dps = true } },
    { key = "druid",   label = "Druid",   roles = { tank = true, healer = true, dps = true } },
}
local CLASS_BY_KEY = {}
for _, c in ipairs(Team.CLASSES) do CLASS_BY_KEY[c.key] = c end

local gearSent = "match"             -- what the server holds for this group (its default until we say otherwise)
local function Grouped() return ns.Net.Channel() ~= "WHISPER" end

-- The gear the next bots wear goes to the group first ("gear <match|best|bis|t1|t2|t3>"); alone the server's default applies
-- to the first bot and the word follows once the group exists.
local function SendGear()
    local g = Team.GEARS[DB().addGear or 1] or "match"
    if Grouped() then
        if gearSent ~= g then
            gearSent = g
            Say("gear " .. g)
        end
        return true
    end
    return g == "match"
end

local function AddLine(class, role, anyClass)
    local sent = SendGear()
    Team.ServerCommand(".bot add " .. class .. (role and (" " .. role) or "") .. (anyClass and " anyclass" or ""))
    if not sent and C_Timer and C_Timer.After then C_Timer.After(2.5, SendGear) end
end

-- The role picked on the TEAM tab, when that class can play it; else the class's own default.
function Team.RoleFor(classKey)
    local c = CLASS_BY_KEY[classKey]
    local role = Team.ROLES[DB().addRole or 3]
    if c and role and c.roles[role] then return role end
    return nil
end
function Team.AddLineText(classKey)
    local role = Team.RoleFor(classKey)
    return ".bot add " .. classKey .. (role and (" " .. role) or "")
end
function Team.AddBot(classKey) AddLine(classKey, Team.RoleFor(classKey)) end

---------------------------------------------------------------------------------------------------- quick party
local QUICK_DPS = { "mage", "rogue", "hunter", "warlock" }
local QUICK_HEALERS = { "priest", "druid" }
local PARTY_SIZE = 5

local function MemberCount()
    if GetNumGroupMembers then return math.max(GetNumGroupMembers(), 1) end
    if GetNumRaidMembers and GetNumRaidMembers() > 0 then return GetNumRaidMembers() end
    return (GetNumPartyMembers and GetNumPartyMembers() or 0) + 1
end

-- How many players the group should hold here: five in the open world and 5-player dungeons, else what the instance holds.
local function QuickPartySize()
    local okI, inInstance, kind = pcall(IsInInstance)
    if not (okI and inInstance) or (kind ~= "party" and kind ~= "raid") then return PARTY_SIZE end
    local maxPlayers = 0
    if GetInstanceInfo then
        local okG, _, _, _, _, mp = pcall(GetInstanceInfo)
        if okG and type(mp) == "number" then maxPlayers = mp end
    end
    if maxPlayers <= 0 then maxPlayers = (kind == "raid") and 40 or PARTY_SIZE end
    return math.max(PARTY_SIZE, math.min(maxPlayers, 40))
end

-- 5: 1 tank, 1 healer, 2 damage (you are the fifth). 10: 2 tanks, 3 healers. 20: 2 and 5. 40: 4 and 10.
local function QuickPartyRoster(size, count)
    local tanks = (size <= PARTY_SIZE) and 1 or (size <= 20 and 2 or 4)
    local healers = (size <= PARTY_SIZE) and 1 or math.ceil(size / 4)
    local roster = {}
    for i = 1, count do
        if i <= tanks then
            roster[i] = { "warrior", "tank" }
        elseif i <= tanks + healers then
            roster[i] = { QUICK_HEALERS[(i - tanks - 1) % #QUICK_HEALERS + 1], "healer" }
        else
            roster[i] = { QUICK_DPS[(i - tanks - healers - 1) % #QUICK_DPS + 1], "dps" }
        end
    end
    return roster
end

function Team.QuickParty()
    local members, size = MemberCount(), QuickPartySize()
    local free = size - members
    if free <= 0 then
        PrintT("quick party: your group is full (%d of %d).", members, size)
        return
    end
    for _, r in ipairs(QuickPartyRoster(size, free)) do AddLine(r[1], r[2], true) end
end

---------------------------------------------------------------------------------------------------- raid ready
-- One click for the start of a raid night: alone it calls your saved bots, waits until the group stops growing, makes it a raid
-- when it holds more than five, sets formation and spacing, hands the fight back ("resume"), sets the Main Tank flag when you
-- target a group member, and starts a ready check once the bots have buffed. A new click or combat cancels a run.
local raidReadyRun = 0
function Team.RaidReady()
    if InCombat() then PrintT("raid ready: not in combat.") return end
    if not (C_Timer and C_Timer.After) then return end
    raidReadyRun = raidReadyRun + 1
    local run = raidReadyRun
    local function After(sec, fn)
        C_Timer.After(sec, function() if run == raidReadyRun and not InCombat() then fn() end end)
    end
    local function Orders(n)
        Say("resume")
        After(0.4, function() Say("formation circle") end)
        After(0.8, function() Say("spacing close") end)
        After(1.2, function()
            local tgt = UnitExists and UnitExists("target") and ns.SafeName and ns.SafeName("target")
            if tgt and ((UnitInRaid and UnitInRaid("target")) or (UnitInParty and UnitInParty("target"))) then Say("set main tank") end
        end)
        PrintT("raid ready: %d in the group, formation set. Ready check in 20 seconds.", n)
        After(20, function()
            local ok = pcall(function() DoReadyCheck() end)
            PrintT(ok and "raid ready: ready check sent." or "raid ready: done (only the leader can start a ready check).")
        end)
    end
    local function Finish(n)
        if n <= 1 then PrintT("raid ready: no bots joined. Save a group first (Save Group).") return end
        if n > 5 and not (IsInRaid and IsInRaid()) then
            local conv = (C_PartyInfo and C_PartyInfo.ConvertToRaid) or ConvertToRaid
            if conv then pcall(conv) end
            After(1.5, function() Orders(MemberCount()) end)
        else
            Orders(n)
        end
    end
    if MemberCount() > 1 then
        PrintT("raid ready: using your current group (%d).", MemberCount())
        Finish(MemberCount())
        return
    end
    PrintT("raid ready: calling your saved bots...")
    Team.ServerCommand(".bot summon saved")
    local lastN, stable, waited = -1, 0, 0
    local function Poll()
        local n = MemberCount()
        if n == lastN then stable = stable + 1 else stable = 0; lastN = n end
        waited = waited + 1
        if (n > 1 and stable >= 3) or waited >= 30 then Finish(n) else After(1, Poll) end
    end
    After(2, Poll)
end

---------------------------------------------------------------------------------------------------- delete target
StaticPopupDialogs.FBPANEL_DELETE_TARGET = {
    text = "%s", button1 = YES or "Yes", button2 = NO or "No",
    OnAccept = function(_, data) if data then Team.ServerCommand(".bot delete " .. data) end end,
    timeout = 0, whileDead = true, hideOnEscape = true, preferredIndex = 3,
}
function Team.DeleteTarget()
    local name = UnitExists("target") and UnitIsPlayer("target") and not UnitIsUnit("target", "player") and ns.SafeName and ns.SafeName("target")
    if not name then PrintT("target the bot you want to delete first.") return end
    StaticPopup_Show("FBPANEL_DELETE_TARGET", T("Delete %s for good? The character and its gear are gone."):format(name), nil, name)
end

---------------------------------------------------------------------------------------------------- abandon all
-- Every bot of yours in the group drops its whole quest log (a player's idea: bots on the same quests roll on your quest items).
-- "all: abandonall" goes as a real party/raid line: the server reads "abandonall" only there (the squad address "all:"), not from
-- the hidden add-on message.
StaticPopupDialogs.FBPANEL_ABANDON_ALL = {
    text = "%s", button1 = YES or "Yes", button2 = NO or "No",
    OnAccept = function() if ns.Say then ns.Say("all: abandonall", true) end end,
    timeout = 0, whileDead = true, hideOnEscape = true, preferredIndex = 3,
}
function Team.AbandonAll()
    if not ((IsInGroup and IsInGroup()) or (IsInRaid and IsInRaid())) then
        PrintT("not in a group: add a bot first (/fb).")
        return
    end
    StaticPopup_Show("FBPANEL_ABANDON_ALL", T("All your bots in the group abandon every quest in their log. Go ahead?"))
end

---------------------------------------------------------------------------------------------------- positions
Team.SHAPES = { "close", "circle", "arc", "spread", "line", "column", "spear", "arrow" }
Team.GAPS = { "tight", "normal", "wide" }
Team.WHO = { "all", "tanks", "healers", "melee", "ranged" }

function Team.PlaceLine(anchor)
    local who = Team.WHO[DB().placeWho or 1] or "all"
    if anchor == "follow" then return "place follow " .. who end
    return "place " .. (Team.SHAPES[DB().placeShape or 2] or "circle") .. " " .. (Team.GAPS[DB().placeGap or 2] or "normal") .. " " .. anchor .. " " .. who
end
function Team.Place(anchor) Say(Team.PlaceLine(anchor)) end

---------------------------------------------------------------------------------------------------- dungeon finder
-- The server's list (Playerbot.Lfg.BotGroups.Activities): word, name, level range, party size when not 5.
Team.DUNGEONS = {
    { "rfc", "Ragefire Chasm", 13, 18 }, { "hot", "Hall of Thanes", 13, 20 }, { "wc", "Wailing Caverns", 15, 24 },
    { "rol", "Ruins of Lordaeron", 15, 22 }, { "vc", "Deadmines", 17, 26 },
    { "sfk", "Shadowfang Keep", 20, 30 }, { "bfd", "Blackfathom Deeps", 24, 32 }, { "stocks", "Stormwind Stockades", 24, 32 },
    { "excav", "Excavation Site: Wetlands", 26, 33 },
    { "gnomer", "Gnomeregan", 29, 38 }, { "rfk", "Razorfen Kraul", 29, 38 }, { "smgy", "Scarlet Monastery: Graveyard", 30, 38 },
    { "smlib", "Scarlet Monastery: Library", 33, 41 }, { "drowned", "The Drowned City", 35, 42 }, { "smarm", "Scarlet Monastery: Armory", 36, 44 },
    { "smcath", "Scarlet Monastery: Cathedral", 38, 46 }, { "rfd", "Razorfen Downs", 37, 46 }, { "kroldok", "Krol'dok Stronghold", 40, 47 },
    { "ulda", "Uldaman", 41, 51 },
    { "zf", "Zul'Farrak", 44, 54 }, { "mara", "Maraudon", 46, 55 }, { "alcaz", "Alcaz Prison", 48, 55 }, { "st", "Sunken Temple", 50, 60 },
    { "brd", "Blackrock Depths", 52, 60 }, { "dme", "Dire Maul: East", 54, 60 }, { "lbrs", "Lower Blackrock Spire", 55, 60 },
    { "blackmaw", "Blackmaw Hold", 55, 60 },
    { "dmw", "Dire Maul: West", 56, 60 }, { "dmn", "Dire Maul: North", 56, 60 }, { "strat", "Stratholme", 58, 60 },
    { "scholo", "Scholomance", 58, 60 }, { "shapers", "The Shaper's Terrace", 58, 60 }, { "ubrs", "Upper Blackrock Spire", 59, 60, 10 },
}
Team.FINDER_ROLES = { false, "tank", "healer", "dps" }      -- false = Auto
local CAN = { WARRIOR = { tank = true }, DEATHKNIGHT = { tank = true }, DEMONHUNTER = { tank = true },
              PALADIN = { tank = true, healer = true }, MONK = { tank = true, healer = true }, DRUID = { tank = true, healer = true },
              PRIEST = { healer = true }, SHAMAN = { healer = true }, EVOKER = { healer = true } }

-- Your role for the finder; a pick your class cannot play (kept from another character) is Auto.
function Team.FinderRole()
    local role = Team.FINDER_ROLES[DB().finderRole or 1]
    if not role or role == "dps" then return role or nil end
    local token = UnitClass and select(2, UnitClass("player"))
    local c = CAN[token or ""]
    return (c and c[role]) and role or nil
end

-- The 5-player dungeons for your level, as the server picks "any": those whose range holds it, else the nearest.
local function DungeonsForLevel(level)
    local fit, nearest, best = {}, {}, nil
    for _, d in ipairs(Team.DUNGEONS) do
        if not d[5] then
            if level >= d[3] and level <= d[4] then
                fit[#fit + 1] = d
            else
                local off = (level < d[3]) and (d[3] - level) or (level - d[4])
                if not best or off < best then best = off; nearest = {} end
                if off == best then nearest[#nearest + 1] = d end
            end
        end
    end
    return (#fit > 0) and fit or nearest
end

-- Any for my level first, then the dungeons of your level, then every other one; Upper Blackrock Spire (10) only from 58.
local function Choices(level)
    local list = { { word = "any", name = T("Any for my level") } }
    local seen = {}
    for _, d in ipairs(DungeonsForLevel(level)) do
        list[#list + 1] = { word = d[1], name = d[2], min = d[3], max = d[4], fits = true }
        seen[d[1]] = true
    end
    for _, d in ipairs(Team.DUNGEONS) do
        if not seen[d[1]] and (not d[5] or level >= 58) then
            list[#list + 1] = { word = d[1], name = d[2] .. (d[5] and (" (" .. d[5] .. ")") or ""), min = d[3], max = d[4] }
        end
    end
    return list
end

-- LFG_RESP: phase, dungeon, waited s, form wait s, members, size, can leave.
local function ParseLfg(fields)
    fields = fields or {}
    return { phase = fields[1] or "idle", name = fields[2] or "", waited = tonumber(fields[3]) or 0, form = tonumber(fields[4]) or 90,
             members = tonumber(fields[5]) or 0, size = tonumber(fields[6]) or 0, canLeave = fields[7] == "1" }
end

local function StatusText(st)
    if not st then return "|cff9d9d9d" .. T("Asking the server...") .. "|r" end
    local name = "|cffffd100" .. st.name .. "|r"
    if st.phase == "forming" then
        return T("Queued for %s: %d of %d in the group, waiting %d s (up to %d)."):format(name, st.members, st.size, st.waited, st.form)
    elseif st.phase == "entering" then
        return T("Going into %s..."):format(name)
    elseif st.phase == "leaving" then
        return T("On the way out, your bots follow...")
    elseif st.phase == "inside" then
        return T("In %s."):format(name) .. (st.canLeave and "" or T(" No known way out: walk out or use your hearthstone."))
    end
    return T("Not queued.") .. ((st.members or 0) > 1 and T(" Your group has %d."):format(st.members) or "")
end

local finder = { state = nil, pick = 1, list = nil }

function Team.FinderRefresh()
    local ui = finder.ui
    if not ui then return end
    local level = (UnitLevel and UnitLevel("player")) or 1
    finder.list = Choices(level)
    if finder.pick > #finder.list then finder.pick = 1 end
    local c = finder.list[finder.pick]
    ui.choice:SetText(c.name)
    ui.range:SetText(c.min and (((c.fits and "|cff40ff40" or "|cff9d9d9d") .. T("Levels %d-%d"):format(c.min, c.max) .. "|r"))
                     or ("|cff9d9d9d" .. T("A dungeon for level %d"):format(level) .. "|r"))
    ui.status:SetText(StatusText(finder.state))
end

function Team.FinderRequest()
    if not (ns.Net and ns.Net.Ready()) then return end
    ns.Net.Request("LFG_REQ", {}, function(fields)
        if fields then finder.state = ParseLfg(fields) end
        Team.FinderRefresh()
    end)
end

local function Soon() if C_Timer and C_Timer.After then C_Timer.After(1, Team.FinderRequest) end end

-- Queues for `word` (a dungeon's word, "any", "leave" or "cancel"), with your own role when given. The gear choice goes first.
local function DungeonLine(word, role)
    local line = ".bot dungeon " .. word .. ((role and role ~= "") and (" " .. role) or "")
    if word == "leave" or word == "cancel" then Team.ServerCommand(line) return end
    local sent = SendGear()
    Team.ServerCommand(line)
    if not sent and C_Timer and C_Timer.After then C_Timer.After(2.5, SendGear) end
end

Team.FinderActions = {
    queue = function()
        local c = finder.list and finder.list[finder.pick]
        if c then DungeonLine(c.word, Team.FinderRole()); Soon() end
    end,
    cancel = function() DungeonLine("cancel"); Soon() end,
    leave = function() DungeonLine("leave"); Soon() end,
    fill = function()
        SendGear()
        local role = Team.FinderRole()
        Team.ServerCommand(".bot lfg" .. (role and (" " .. role) or ""))
        Soon()
    end,
}

-- The dungeon picker of the finder section: "<  name / levels  >" and the status line under the buttons. `ui` is made by the
-- panel (BuildContent, kind "finder") with the panel's own widgets.
function Team.FinderAttach(ui)
    finder.ui = ui
    ui.prev.action = function() finder.pick = (finder.pick - 2) % #finder.list + 1; Team.FinderRefresh() end
    ui.next.action = function() finder.pick = finder.pick % #finder.list + 1; Team.FinderRefresh() end
    ui.frame:HookScript("OnShow", function() Team.FinderRequest() end)
    ui.frame:HookScript("OnUpdate", function(self, elapsed)
        self.fbAsk = (self.fbAsk or 0) + elapsed
        if self.fbAsk >= 2 then self.fbAsk = 0; Team.FinderRequest() end
    end)
    Team.FinderRefresh()
end
