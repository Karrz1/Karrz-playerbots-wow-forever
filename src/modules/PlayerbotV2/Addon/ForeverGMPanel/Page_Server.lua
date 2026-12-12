-- ForeverGM Panel — page "Server": information, tickets, announcements, restart / shutdown, reloads, world events.

local ADDON, ns = ...
local C = ns.C
local T = function(s) return ns.T(s) end
local I = "Interface\\Icons\\"

local DELAYS = {
    { value = 1, sec = 60,   key = "in 1 minute" },
    { value = 2, sec = 300,  key = "in 5 minutes" },
    { value = 3, sec = 900,  key = "in 15 minutes" },
    { value = 4, sec = 1800, key = "in 30 minutes" },
}

ns.AddPage({
    key = "server", icon = I .. "INV_Misc_Gear_01", label = "Server",
    tip = "Server information, tickets, announcements, restart and world events.",
    build = function(f)
        local LW = 344
        local tw, th = math.floor((LW - 8) / 2), 30
        local y = 0
        local h1 = ns.Heading(f, "INFORMATION", C.teal, LW)
        h1:SetPoint("TOPLEFT", 0, y)
        y = y - 22
        local _, ih = ns.TileGrid(f, 0, y, 2, tw, th, 6, {
            { icon = I .. "INV_Misc_Gear_02",        key = "Server Info",  cmd = ".server info",   tip = "Version, uptime and players online (answer in chat)." },
            { icon = I .. "INV_Scroll_03",           key = "Message of the Day", cmd = ".server motd", tip = "Shows the message of the day." },
            { icon = I .. "INV_Crown_01",            key = "GMs Online",   cmd = ".gm ingame",     tip = "Lists the GMs who are in the game." },
            { icon = I .. "INV_Misc_Book_09",        key = "Save All",     cmd = ".saveall",       tip = "Saves every character that is online." },
            { icon = I .. "INV_Misc_Bomb_04",        key = "Bug Tickets",  cmd = ".ticket bug list", tip = "Open bug reports of the players." },
            { icon = I .. "INV_Misc_Note_06",        key = "Complaints",   cmd = ".ticket complaint list", tip = "Open complaints of the players." },
            { icon = I .. "INV_Misc_Note_02",        key = "Suggestions",  cmd = ".ticket suggestion list", tip = "Open suggestions of the players." },
            { icon = I .. "INV_Misc_PocketWatch_01", key = "Server Time",  cmd = ".time",          tip = "Shows the game time of the server." },
        }, C.teal)
        y = y - ih - 14

        local h2 = ns.Heading(f, "ANNOUNCEMENT", C.amber, LW)
        h2:SetPoint("TOPLEFT", 0, y)
        y = y - 22
        local msg = ns.Input(f, LW, 26, "Your message to the players")
        msg:SetPoint("TOPLEFT", 0, y)
        y = y - 32
        local function Need(cmd)
            return function(q)
                local m = msg:Value()
                if m == "" then if not q then ns.PrintT("Type the message first.") end; return nil end
                return cmd .. " " .. m
            end
        end
        local _, ah = ns.TileGrid(f, 0, y, 2, tw, th, 6, {
            { icon = I .. "Ability_Warrior_BattleShout", key = "Announce",  cmd = Need(".announce"),   tip = "Every player sees the message in the chat." },
            { icon = I .. "Spell_Holy_PrayerOfHealing",  key = "On Screen", cmd = Need(".notify"),     tip = "The message appears in the middle of every player's screen." },
            { icon = I .. "INV_Crown_01",                key = "To GMs",    cmd = Need(".gmannounce"), tip = "Only the GMs who are online see it in the chat." },
            { icon = I .. "INV_Crown_02",                key = "GMs on Screen", cmd = Need(".gmnotify"), tip = "Only the GMs who are online see it on screen." },
        }, C.amber)
        y = y - ah - 14

        local h3 = ns.Heading(f, "RELOAD", C.violet, LW)
        h3:SetPoint("TOPLEFT", 0, y)
        y = y - 22
        ns.TileGrid(f, 0, y, 2, tw, th, 6, {
            { icon = I .. "INV_Misc_Gear_01",  key = "Reload Config",   cmd = ".reload config", tip = "Reads worldserver.conf again without a restart.", opts = { danger = true } },
            { icon = I .. "Spell_Arcane_TeleportStormWind", key = "Reload Locations", cmd = ".reload game_tele", tip = "Reads the teleport locations (game_tele) again." },
        }, C.violet)

        -- right column ---------------------------------------------------------------------------------
        local X, W = LW + 12, ns.PAGE_W - LW - 12
        y = 0
        local h4 = ns.Heading(f, "RESTART & SHUTDOWN", C.bad, W)
        h4:SetPoint("TOPLEFT", X, y)
        y = y - 22
        local dd = ns.Dropdown(f, W, 26, DELAYS, function() return ns.DB.delay end, function(v) ns.DB.delay = v end)
        dd:SetPoint("TOPLEFT", X, y)
        dd.tipTitle, dd.tipText = "Delay", "Players get a countdown during this time."
        y = y - 32
        local function Sec() for _, d in ipairs(DELAYS) do if d.value == ns.DB.delay then return d.sec end end return 300 end
        local hw = math.floor((W - 6) / 2)
        local rs = ns.Button(f, hw, 30, "Restart", "danger", I .. "Spell_Nature_TimeStop")
        rs:SetPoint("TOPLEFT", X, y)
        rs.tipTitle, rs.tipText = "Restart", "Restarts the server after the delay. You confirm it first."
        rs.tipCmd = function() return ".server restart " .. Sec() end
        rs.onClick = function() ns.Run(".server restart " .. Sec(), { danger = true, text = T("Every player is disconnected when the countdown ends.") }) end
        local sd = ns.Button(f, hw, 30, "Shut Down", "danger", I .. "Spell_Shadow_DeathScream")
        sd:SetPoint("LEFT", rs, "RIGHT", 6, 0)
        sd.tipTitle, sd.tipText = "Shut Down", "Shuts the server down after the delay. You confirm it first."
        sd.tipCmd = function() return ".server shutdown " .. Sec() end
        sd.onClick = function() ns.Run(".server shutdown " .. Sec(), { danger = true, text = T("The server stays off until someone starts it again.") }) end
        y = y - 36
        local cancel = ns.Button(f, W, 26, "Cancel Restart / Shutdown", "normal")
        cancel:SetPoint("TOPLEFT", X, y)
        cancel.tipTitle, cancel.tipText, cancel.tipCmd = "Cancel Restart / Shutdown", "Stops a countdown that is running.", ".server shutdown cancel"
        cancel.onClick = function() ns.Run(".server shutdown cancel") end
        y = y - 40

        -- world events: search, start / stop
        local h5 = ns.Heading(f, "WORLD EVENTS", C.green, W)
        h5:SetPoint("TOPLEFT", X, y)
        y = y - 22
        local ev = ns.Input(f, W - 76, 26, "Event, e.g. Darkmoon")
        ev:SetPoint("TOPLEFT", X, y)
        local evGo = ns.Button(f, 70, 26, "Search", "primary")
        evGo:SetPoint("LEFT", ev, "RIGHT", 6, 0)
        y = y - 32
        local active = ns.Button(f, W, 24, "Show Active Events", "normal")
        active:SetPoint("TOPLEFT", X, y)
        active.tipTitle, active.tipText, active.tipCmd = "Show Active Events", "Lists the events running right now (answer in chat).", ".event activelist"
        active.onClick = function() ns.Run(".event activelist") end
        y = y - 30
        local evList = ns.List(f, W, ns.PAGE_H + y - 2, {
            rowH = 26, icon = false,
            empty = function()
                local st = ns.LookupState("event").state
                if st == "searching" then return T("Searching ...") end
                if st == "empty" then return T("Nothing found.") end
                return T("Search an event. Left click starts it, right click stops it.")
            end,
            onSelect = function(it, right)
                local r = it.rec
                ns.Run((right and ".event stop " or ".event start ") .. r.id, { danger = true,
                    title = T(right and "Stop this event?" or "Start this event?"), text = r.name,
                    icon = I .. "INV_Misc_Ticket_Tarot_Madness" })
            end,
            onEnter = function(row, it)
                ns.Tip(row, it.rec.name, T("Left click: start. Right click: stop."), nil, ".event start / stop " .. it.rec.id)
            end,
        })
        evList:SetPoint("TOPLEFT", X, y)
        local function RefreshEv()
            local items = {}
            for _, r in ipairs(ns.LookupState("event").results) do
                items[#items + 1] = { key = r.id, title = r.name, right = "#" .. r.id, rec = r }
            end
            evList:SetItems(items, true)
        end
        local function SearchEv() ev:ClearFocus(); ns.Lookup("event", ev:Value()); RefreshEv() end
        ev.onEnter = SearchEv
        evGo.onClick = SearchEv
        ns.On("LOOKUP", function(kind) if kind == "event" then RefreshEv() end end)
    end,
})
