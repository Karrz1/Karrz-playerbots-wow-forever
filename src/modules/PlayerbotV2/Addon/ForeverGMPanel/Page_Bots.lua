-- ForeverGM Panel — page "Bots": the PlayerbotV2 fleet of the server (status reports, world population, control).

local ADDON, ns = ...
local C = ns.C
local T = function(s) return ns.T(s) end
local I = "Interface\\Icons\\"

ns.AddPage({
    key = "bots", icon = I .. "INV_Misc_Head_ClockworkGnome_01", label = "Bots",
    tip = "The PlayerbotV2 fleet: reports, world population and fleet control.",
    build = function(f)
        local LW = 344
        local tw, th = math.floor((LW - 8) / 2), 30
        local h1 = ns.Heading(f, "FLEET REPORTS", C.teal, LW)
        h1:SetPoint("TOPLEFT", 0, 0)
        ns.TileGrid(f, 0, -22, 2, tw, th, 6, {
            { icon = I .. "INV_Misc_Spyglass_02",    key = "System Status",  cmd = ".playerbot status",      tip = "State of the PlayerbotV2 system (answer in chat)." },
            { icon = I .. "Ability_Rogue_Sprint",    key = "Activity",       cmd = ".playerbot activity",    tip = "What the bots of the fleet are doing right now." },
            { icon = I .. "Spell_Holy_Heal",         key = "Health",         cmd = ".playerbot health",      tip = "Health report of the bot system." },
            { icon = I .. "Spell_Holy_PrayerOfHealing", key = "Fleet Overview", cmd = ".playerbot fleethealth", tip = "The state of the whole fleet on one screen." },
            { icon = I .. "INV_Misc_Note_01",        key = "Count",          cmd = ".playerbot count",       tip = "How many bots exist and how many are online." },
            { icon = I .. "INV_Misc_Book_11",        key = "Levels",         cmd = ".playerbot levels",      tip = "How the bots are spread over the levels." },
            { icon = I .. "INV_Misc_Map_01",         key = "Maps",           cmd = ".playerbot maps",        tip = "On which maps the bots are." },
            { icon = I .. "Spell_Frost_FrostNova",   key = "Stuck Bots",     cmd = ".playerbot stuck",       tip = "Bots that seem to be stuck." },
            { icon = I .. "INV_Misc_GroupNeedMore",  key = "Population Report", cmd = ".playerbot population", tip = "Report of the world bot population." },
            { icon = I .. "INV_Misc_Book_09",        key = "Bot List",       cmd = ".playerbot list",        tip = "Lists the bots (first page)." },
        }, C.teal)

        local X, W = LW + 12, ns.PAGE_W - LW - 12
        local y = 0
        local h2 = ns.Heading(f, "WORLD POPULATION", C.violet, W)
        h2:SetPoint("TOPLEFT", X, y)
        y = y - 22
        local pop = ns.Segments(f, X, y, W, 28, {
            { key = "off",    label = "Off",    tip = "No bots roam the world.",            cmd = ".bot population off" },
            { key = "low",    label = "Low",    tip = "A few bots roam the world.",         cmd = ".bot population low" },
            { key = "medium", label = "Medium", tip = "A fair number of bots roam the world.", cmd = ".bot population medium" },
            { key = "high",   label = "High",   tip = "Lots of bots roam the world.",       cmd = ".bot population high" },
        }, function(key, d) return ns.Run(d.cmd) == true end)
        y = y - 34
        local note = ns.Text(f, 10, C.muted, "The button you pressed last stays lit; the server does not report the current setting.")
        note:SetPoint("TOPLEFT", X, y)
        note:SetWidth(W)
        y = y - 34

        local h3 = ns.Heading(f, "FLEET CONTROL", C.bad, W)
        h3:SetPoint("TOPLEFT", X, y)
        y = y - 22
        local _, ch = ns.TileGrid(f, X, y, 2, math.floor((W - 6) / 2), th, 6, {
            { icon = I .. "Spell_Holy_Resurrection",   key = "Log In All",   cmd = ".playerbot loginall",  tip = "Logs in up to 100 fleet bots." },
            { icon = I .. "Spell_Shadow_DeathScream",  key = "Log Out All",  cmd = ".playerbot logoutall", tip = "Logs out every PlayerbotV2 bot.", opts = { danger = true } },
            { icon = I .. "Spell_Shadow_Teleport",     key = "Summon All",   cmd = ".playerbot summonall", tip = "Teleports every bot of the fleet to you.",
              opts = { danger = true, text = "Every fleet bot is teleported to where you stand." } },
            { icon = I .. "INV_Misc_Gear_01",          key = "Reload Bots",  cmd = ".playerbot reload",    tip = "Reloads the PlayerbotV2 settings.", opts = { danger = true } },
        }, C.bad)
        y = y - ch - 14
        local lbl = ns.Text(f, 11, C.text, "Set every bot to level")
        lbl:SetPoint("TOPLEFT", X, y - 5)
        local lvl = ns.Stepper(f, 110, 24, 1, 80, 60)
        lvl:SetPoint("TOPLEFT", X + W - 110 - 6 - 100, y)
        local setB = ns.Button(f, 100, 24, "Set Level", "danger")
        setB:SetPoint("LEFT", lvl, "RIGHT", 6, 0)
        setB.tipTitle, setB.tipText = "Set Level", "Every bot of the fleet gets this level and fitting talents. You confirm it first."
        setB.tipCmd = function() return ".playerbot levelall " .. lvl:Get() end
        setB.onClick = function() ns.Run(".playerbot levelall " .. lvl:Get(), { danger = true }) end
        y = y - 40
        local hint = ns.Text(f, 10, C.muted, "Bot orders for your own group are in the ForeverBots Panel.")
        hint:SetPoint("TOPLEFT", X, y)
        hint:SetWidth(W)
    end,
})
