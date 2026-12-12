-- ForeverGM Panel — page "Teleport": the server's saved locations (search), your own bookmarks (exact position),
-- capitals and Forever zones, and teleporting players.

local ADDON, ns = ...
local C = ns.C
local T = function(s) return ns.T(s) end
local I = "Interface\\Icons\\"

-- game_tele names checked against ForeverCore's sql (2026-11-27). Optional 4th field: a full command instead of ".tele <name>".
local GROUPS = {
    { "ALLIANCE", C.blue, {
        { "Stormwind", "Stormwind", "Spell_Arcane_TeleportStormWind" },
        { "Ironforge", "Ironforge", "Spell_Arcane_TeleportIronForge" },
        { "Darnassus", "Darnassus", "Spell_Arcane_TeleportDarnassus" },
    } },
    { "HORDE", C.bad, {
        -- the Valley of Strength spot ForeverCore uses for Teleport: Orgrimmar (2026_11_10_98); the stock game_tele row is
        -- from the Cataclysm city and can drop you under the old one
        { "Orgrimmar",     "Orgrimmar",    "Spell_Arcane_TeleportOrgrimmar", ".go xyz 1676.21 -4315.29 61.53 1" },
        { "Thunder Bluff", "ThunderBluff", "Spell_Arcane_TeleportThunderBluff" },
        { "Undercity",     "Undercity",    "Spell_Arcane_TeleportUnderCity" },
    } },
    { "NEUTRAL", C.amber, {
        { "Moonglade", "Moonglade", "Spell_Nature_WispSplode" },
        { "GM Island", "GMIsland",  "INV_Crown_01" },
        { "Booty Bay", "BootyBay",  "INV_Misc_Coin_02" },
        { "Gadgetzan", "Gadgetzan", "INV_Gizmo_01" },
        { "Ratchet",   "Ratchet",   "INV_Misc_Coin_01" },
        { "Everlook",  "Everlook",  "Spell_Frost_FrostNova" },
    } },
    { "FOREVER ZONES", C.violet, {
        { "Zephras",            "Zephras",            "Spell_Nature_Cyclone" },
        { "Scarlet Enclave",    "ScarletEnclave",     "INV_Misc_Head_Human_01" },
        { "Hyjal Crater",       "HyjalCrater",        "Spell_Fire_Fire" },
        { "Drowned City",       "DrownedCity",        "Spell_Frost_SummonWaterElemental" },
        { "Krol'dok Stronghold", "KroldokStronghold", "INV_Axe_09" },
        -- CityOfDalaran is a recorded spot; DalaranCityForever is only a guessed middle of map 2980
        { "Dalaran",            "CityOfDalaran",      "Spell_Arcane_PortalIronForge" },
        { "Naxxramas",          "Naxx",               "Spell_Shadow_RaiseDead" },
    } },
}

ns.AddPage({
    key = "teleport", icon = I .. "Spell_Arcane_TeleportStormWind", label = "Teleport",
    tip = "Server locations, your own bookmarks, capitals, Forever zones and teleporting players.",
    build = function(f)
        local LW = 340
        -- server locations ----------------------------------------------------------------------------
        local h1 = ns.Heading(f, "SERVER LOCATIONS", C.gold, LW)
        h1:SetPoint("TOPLEFT", 0, 0)
        local box = ns.Input(f, LW - 76, 26, "Search a location, e.g. Stormwind")
        box:SetPoint("TOPLEFT", 0, -22)
        local go = ns.Button(f, 70, 26, "Search", "primary")
        go:SetPoint("LEFT", box, "RIGHT", 6, 0)
        go.tipTitle, go.tipText = "Search", "Searches the server's saved locations (game_tele). Click a result to go there."
        local teleList = ns.List(f, LW, 26 * 7 + 2, {
            rowH = 26, icon = false,
            empty = function()
                local st = ns.LookupState("tele").state
                if st == "searching" then return T("Searching ...") end
                if st == "empty" then return T("Nothing found.") end
                return T("Search the server's locations. Click a result and confirm to teleport.")
            end,
            onSelect = function(it, right)
                if right then
                    ns.SetLabel(f.status, "Location name copied into the player field.")
                    f.loc:SetText(it.rec.name)
                    return
                end
                -- a search hit can be any of the server's locations, so the GM confirms it first (like spawns)
                local cmd = ".tele " .. it.rec.name
                ns.Confirm({
                    title = T("Teleport?"),
                    text = T("You will be teleported to this location:") .. "\n|cffffffff" .. it.rec.name .. "|r",
                    cmd = cmd, icon = I .. "Spell_Arcane_TeleportStormWind", okKey = "Teleport",
                    accept = function() ns.Send(cmd) end,    -- already confirmed: no second dialog
                })
            end,
            onEnter = function(row, it) ns.Tip(row, it.rec.name, T("Left click: teleport there (you confirm first). Right click: use it for \"Teleport a Player\"."), nil, T("Command: ") .. ".tele " .. it.rec.name) end,
        })
        teleList:SetPoint("TOPLEFT", 0, -54)
        local function RefreshTele()
            local items = {}
            for _, r in ipairs(ns.LookupState("tele").results) do
                items[#items + 1] = { key = r.id, title = r.name, right = "#" .. r.id, rec = r }
            end
            teleList:SetItems(items, true)
        end
        local function Search() box:ClearFocus(); ns.Lookup("tele", box:Value()); RefreshTele() end
        box.onEnter = Search
        go.onClick = Search
        ns.On("LOOKUP", function(kind) if kind == "tele" then RefreshTele() end end)

        -- bookmarks -----------------------------------------------------------------------------------
        local by = -54 - 26 * 7 - 2 - 14
        local h2 = ns.Heading(f, "MY BOOKMARKS", C.teal, LW)
        h2:SetPoint("TOPLEFT", 0, by)
        local bmName = ns.Input(f, LW - 106, 26, "Name of this spot")
        bmName:SetPoint("TOPLEFT", 0, by - 22)
        local save = ns.Button(f, 100, 26, "Save Here", "accent", I .. "INV_Misc_Note_01", C.teal)
        save:SetPoint("LEFT", bmName, "RIGHT", 6, 0)
        save.tipTitle, save.tipText = "Save Here", "Remembers your exact position (map, coordinates, facing) under this name. Only for you, not on the server."
        local bmList
        local function RefreshBM()
            local items = {}
            for i, b in ipairs(ns.DB.bookmarks) do
                items[#items + 1] = { key = i, title = b.name, right = T("Map") .. " " .. b.map, rec = b }
            end
            bmList:SetItems(items, true)
        end
        bmList = ns.List(f, LW, ns.PAGE_H + by - 22 - 32 - 22, {
            rowH = 26, icon = false, empty = "No bookmarks yet. Stand somewhere nice, type a name and click Save Here.",
            onSelect = function(it, right)
                local b = it.rec
                if right then
                    for i, x in ipairs(ns.DB.bookmarks) do if x == b then table.remove(ns.DB.bookmarks, i) break end end
                    RefreshBM()
                    return
                end
                if not b.z or b.z == 0 then
                    -- saved without height: the server picks the ground level, but only on the map it is on
                    local _, _, _, curMap = UnitPosition("player")
                    if curMap == b.map then
                        ns.Run((".go xyz %.2f %.2f"):format(b.x, b.y))
                    else
                        ns.PrintT("This bookmark has no height. Travel to map %d first, then use it.", b.map)
                    end
                    return
                end
                ns.Run((".go xyz %.2f %.2f %.2f %d %.2f"):format(b.x, b.y, b.z, b.map, b.o or 0))
            end,
            onEnter = function(row, it)
                local b = it.rec
                ns.Tip(row, b.name, T("Left click: teleport there. Right click: delete the bookmark."), nil,
                    T("Command: ") .. (".go xyz %.2f %.2f %.2f %d"):format(b.x, b.y, b.z, b.map))
            end,
        })
        bmList:SetPoint("TOPLEFT", 0, by - 54)
        local function SaveHere()
            local name = bmName:Value()
            if name == "" then name = (GetSubZoneText and GetSubZoneText() ~= "" and GetSubZoneText()) or GetZoneText() or "?" end
            -- this client's UnitPosition reports no height, so the panel asks the server
            -- (.gps) for the real position and saves what it answers
            ns.Gps(function(pos)
                table.insert(ns.DB.bookmarks, 1, { name = name, x = pos.x, y = pos.y, z = pos.z, map = pos.map,
                                                    o = pos.o or (GetPlayerFacing and GetPlayerFacing()) or 0 })
                bmName:SetText("")
                bmName:ClearFocus()
                RefreshBM()
            end)
        end
        save.onClick = SaveHere
        bmName.onEnter = SaveHere
        RefreshBM()

        -- right: capitals and zones --------------------------------------------------------------------
        local X, W = LW + 16, ns.PAGE_W - LW - 16           -- 344
        local tw, th = math.floor((W - 8) / 2), 26        -- 26 high so the extra NEUTRAL row still fits
        local y = 0
        for _, g in ipairs(GROUPS) do
            local hd = ns.Heading(f, g[1], g[2], W)
            hd:SetPoint("TOPLEFT", X, y)
            y = y - 20
            local defs = {}
            for _, d in ipairs(g[3]) do
                defs[#defs + 1] = { icon = I .. d[3], key = d[1], cmd = d[4] or (".tele " .. d[2]), tip = "Teleports you there." }
            end
            local _, gh = ns.TileGrid(f, X, y, 2, tw, th, 6, defs, g[2])
            y = y - gh - 6
        end

        -- teleport a player
        local h3 = ns.Heading(f, "TELEPORT A PLAYER", C.green, W)
        h3:SetPoint("TOPLEFT", X, y)
        y = y - 22
        local who = ns.Input(f, 110, 24, "Player")
        who:SetPoint("TOPLEFT", X, y)
        f.loc = ns.Input(f, W - 110 - 6 - 76, 24, "Location")
        f.loc:SetPoint("LEFT", who, "RIGHT", 6, 0)
        local send = ns.Button(f, 70, 24, "Send", "accent", nil, C.green)
        send:SetPoint("LEFT", f.loc, "RIGHT", 6, 0)
        send.tipTitle, send.tipText = "Send", "Teleports the player (online or offline) to the saved location."
        local function Cmd(q)
            local n, l = ns.CleanName(who:GetText()), f.loc:Value()
            if n == "" then n = ns.TargetName() or "" end
            if n == "" or l == "" then
                if not q then ns.PrintT("Type the player and the location first.") end
                return nil
            end
            return ".tele name " .. n .. " " .. l
        end
        send.tipCmd = function() return Cmd(true) end
        send.onClick = function() local c = Cmd(); if c then ns.Run(c) end end
        f.status = ns.Text(f, 10, C.muted)
        f.status:SetPoint("TOPLEFT", who, "BOTTOMLEFT", 0, -4)
        f.status:SetWidth(W)
        ns.On("LANG", function() RefreshTele(); RefreshBM() end)
    end,
})
