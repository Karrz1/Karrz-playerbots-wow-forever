-- ForeverGM Panel — page "Objects" (builder): find objects, try them in the world for 30 seconds, place them for good,
-- and move / turn / activate / delete a placed object.
--
-- 3D view: the server reports the object's display ID (.gobject info, Core ns.ObjectModel) and Data_ObjectModels.lua
-- gives the model file, which a model scene draws. Objects the client can't draw in a window keep the icon; for them,
-- "Try in the World" puts a temporary copy where you stand for 30 seconds (.gobject add temp <id> 30).

local ADDON, ns = ...
local C = ns.C
local T = function(s) return ns.T(s) end
local I = "Interface\\Icons\\"
local ICON = I .. "INV_Box_01"

ns.AddPage({
    key = "objects", icon = I .. "Trade_Engineering", label = "Objects",
    tip = "Builder: find objects, try them in the world, place, move, turn and delete them.",
    build = function(f)
        local LW = 372
        local sel                     -- { id, name } object entry
        local mode = "object"
        local pane = {}

        local br = ns.Browser(f, {
            kind = "object", favKey = "favObjects", x = 0, y = 0, w = LW, h = ns.PAGE_H,
            placeholder = "Object name or ID",
            tabs = {
                { key = "search", label = "Search", icon = I .. "INV_Misc_Spyglass_02" },
                { key = "fav", label = "Favourites", icon = I .. "INV_Jewelry_Talisman_04",
                  empty = "No favourites yet. Select an object and click the star." },
                { key = "near", label = "Near Me", icon = I .. "Ability_Hunter_SniperShot",
                  tip = "Asks the server for the object spawns around you.",
                  empty = "Click the tab again to ask the server for the objects around you." },
            },
            extra = function() return ns.near.object end,
            onTab = function(key) if key == "near" then ns.Near("object") end end,
            toItem = function(rec, tab)
                if tab == "near" then
                    local selKey = ns.selObject and ns.selObject.guid == rec.guid
                    return { key = "g" .. rec.guid, icon = ICON, title = rec.name or "?",
                             sub = T("Spawn") .. " " .. rec.guid .. (rec.entry and ("  ·  ID " .. rec.entry) or ""),
                             right = selKey and ("|cff" .. ns.HEX.ok .. T("selected") .. "|r") or T("select") }
                end
                return { key = rec.id, icon = ICON, title = rec.name or ("#" .. rec.id), sub = "ID " .. rec.id,
                         right = ns.IsFav("favObjects", rec.id) and "|cffffd100*|r" or nil }
            end,
            onSelect = function(rec)
                if rec.guid then                         -- a placed object near you: work on it
                    ns.SelectObject(rec.guid, rec.entry, rec.name)
                    pane.seg:Set("placed"); mode = "placed"; pane.Show()
                    br:Refresh(true)
                    return
                end
                sel = { id = rec.id, name = rec.name }
                pane.seg:Set("object"); mode = "object"; pane.Show()
            end,
        })
        ns.On("NEAR", function(kind) if kind == "object" and br.tab == "near" then br:Refresh(true) end end)

        -- detail -------------------------------------------------------------------------------------
        local X, W = LW + 12, ns.PAGE_W - LW - 12
        local card = ns.Card(f, W, ns.PAGE_H)
        card:SetPoint("TOPLEFT", X, 0)
        pane.seg = ns.Segments(card, 8, -8, W - 16, 24, {
            { key = "object", label = "Object", icon = ICON, tip = "The object chosen on the left: try it, place it." },
            { key = "placed", label = "Placed Object", icon = I .. "INV_Misc_Wrench_01",
              tip = "An object standing in the world: move, turn, activate or delete it." },
        }, function(key) mode = key; pane.Show() end)
        pane.seg:Set("object")

        local view = ns.ModelView(card, W - 16, 170)
        view:SetPoint("TOP", 0, -38)
        view.hint:Hide()
        local nameFS = ns.Text(card, 14, C.gold)
        nameFS:SetPoint("TOPLEFT", view, "BOTTOMLEFT", 2, -8)
        nameFS:SetWidth(W - 50)
        if nameFS.SetWordWrap then nameFS:SetWordWrap(false) end
        local subFS = ns.Text(card, 11, C.muted)
        subFS:SetPoint("TOPLEFT", nameFS, "BOTTOMLEFT", 0, -3)
        subFS:SetWidth(W - 20)
        subFS:SetJustifyV("TOP")
        local star = ns.IconButton(card, 22, I .. "INV_Jewelry_Talisman_04", "Favourite", "Adds the object to your favourites or removes it.")
        star:SetPoint("TOPRIGHT", view, "BOTTOMRIGHT", 0, -6)

        local hw = math.floor((W - 16 - 6) / 2)
        -- object actions
        local O = CreateFrame("Frame", nil, card)
        O:SetPoint("TOPLEFT", 8, -278)
        O:SetPoint("BOTTOMRIGHT", -8, 8)
        local tryB = ns.Button(O, W - 16, 30, "Try in the World (30 s)", "primary", I .. "Spell_Nature_Sleep")
        tryB:SetPoint("TOPLEFT", 0, 0)
        tryB.tipTitle, tryB.tipText = "Try in the World (30 s)",
            "Puts a temporary copy where you stand. It vanishes after 30 seconds and is not saved. You confirm it first."
        tryB.tipCmd = function() return sel and (".gobject add temp " .. sel.id .. " 30") end
        tryB.onClick = function()
            if not sel then return end
            ns.Run(".gobject add temp " .. sel.id .. " 30", { spawn = true, icon = ICON,
                title = T("Try this object for 30 seconds?"),
                text = (sel.name or "") .. "\n" .. T("A temporary copy appears where you stand and vanishes after 30 seconds.") })
        end
        local placeB = ns.Button(O, W - 16, 30, "Place Here (saved)", "normal", I .. "INV_Misc_Wrench_01")
        placeB:SetPoint("TOPLEFT", 0, -36)
        placeB.tipTitle, placeB.tipText = "Place Here (saved)",
            "Places the object for good where you stand, facing your direction. You confirm it first; afterwards it is selected under Placed Object."
        placeB.tipCmd = function() return sel and (".gobject add " .. sel.id) end
        placeB.onClick = function()
            if not sel then return end
            ns.Run(".gobject add " .. sel.id, { spawn = true, icon = ICON,
                title = T("Place this object for good?"),
                text = (sel.name or "") .. "\n" .. T("It is saved in the database and stays after a restart."),
                after = function()
                    C_Timer.After(0.8, function() pane.seg:Set("placed"); mode = "placed"; pane.Show() end)
                end })
        end
        local goB = ns.Button(O, hw, 26, "Go There", "normal", I .. "Spell_Arcane_Blink")
        goB:SetPoint("TOPLEFT", 0, -72)
        goB.tipTitle, goB.tipText = "Go There", "Teleports you to the first spawn of this object."
        goB.tipCmd = function() return sel and (".go gameobject id " .. sel.id) end
        goB.onClick = function() if sel then ns.Run(".go gameobject id " .. sel.id) end end
        local listB = ns.Button(O, hw, 26, "All Spawns", "normal", I .. "INV_Misc_Map_01")
        listB:SetPoint("LEFT", goB, "RIGHT", 6, 0)
        listB.tipTitle, listB.tipText = "All Spawns", "Lists where this object is spawned (answer in chat)."
        listB.tipCmd = function() return sel and (".list object " .. sel.id) end
        listB.onClick = function() if sel then ns.Run(".list object " .. sel.id) end end
        local note = ns.Text(O, 10, C.muted, "Drag to turn, mouse wheel to zoom. \"Try in the World\" shows the object at full size for 30 seconds.")
        note:SetPoint("TOPLEFT", 0, -108)
        note:SetWidth(W - 16)
        local objButtons = { tryB, placeB, goB, listB }

        -- placed object actions
        local Pl = CreateFrame("Frame", nil, card)
        Pl:SetPoint("TOPLEFT", 8, -278)
        Pl:SetPoint("BOTTOMRIGHT", -8, 8)
        local nearest = ns.Button(Pl, W - 16, 28, "Select Nearest Object", "primary", I .. "Ability_Hunter_SniperShot")
        nearest:SetPoint("TOPLEFT", 0, 0)
        nearest.tipTitle, nearest.tipText = "Select Nearest Object", "Asks the server for the object closest to you and selects it."
        nearest.tipCmd = ".gobject target"
        nearest.onClick = function() ns.Run(".gobject target") end
        local function G(q)
            if ns.selObject then return ns.selObject.guid end
            if not q then ns.PrintT("Select an object first (nearest, Near Me or one you placed).") end
            return nil
        end
        local pdefs = {
            { "Move Here",     function(g) return ".gobject move " .. g end, "Moves the object to where you stand (saved).", true, I .. "Ability_Rogue_Sprint" },
            { "Face My Way",   function(g) return ".gobject turn " .. g end, "Turns the object to the direction you face (saved).", true, I .. "INV_Misc_PocketWatch_01" },
            { "Activate",      function(g) return ".gobject activate " .. g end, "Uses the object: opens a door, a chest, pulls a lever ...", false, I .. "INV_Misc_Key_03" },
            { "Go There",      function(g) return ".go gameobject " .. g end, "Teleports you to this object.", false, I .. "Spell_Arcane_Blink" },
            { "Info",          function(g) return ".gobject info guid " .. g end, "Entry, type, display ID, size, position (answer in chat).", false, I .. "INV_Misc_Book_09" },
            { "Delete",        function(g) return ".gobject delete " .. g end, "Deletes the object from the world and the database for good.", true, I .. "Spell_Fire_SelfDestruct" },
        }
        for i, d in ipairs(pdefs) do
            local col, row = (i - 1) % 2, math.floor((i - 1) / 2)
            local b = ns.Button(Pl, hw, 26, d[1], (i == #pdefs) and "danger" or "normal", d[5])
            b:SetPoint("TOPLEFT", col * (hw + 6), -34 - row * 31)
            b.tipTitle, b.tipText = d[1], d[3]
            b.tipCmd = function() local g = G(true); return g and d[2](g) end
            b.onClick = function() local g = G(); if g then ns.Run(d[2](g), { danger = d[4] }) end end
        end

        -- 3D model of an object entry; the icon stays while the server answers or when there is no model to show
        -- The query is a chat command, which the client only lets through during a click. A selection that came from a
        -- server reply (Select Nearest Object, Place Here) can't ask, so the view waits for a click on it instead.
        local shownEntry, fromReply = nil, false
        local function ShowModel(entry, icon, base)
            shownEntry = entry
            view.onIconClick = nil
            if not entry then view:ShowIcon(icon); return end
            if fromReply and ns.goDisplay[entry] == nil then
                view:ShowIcon(icon, "Click here to load the 3D model.")
                view.onIconClick = function() fromReply = false; ShowModel(entry, icon, base) end
                return
            end
            view:ShowIcon(icon, "Loading the 3D model ...")
            ns.ObjectModel(entry, function(display, model)
                if shownEntry ~= entry then return end          -- another object was chosen meanwhile
                if display then subFS:SetText(base .. "  ·  " .. T("Display ID") .. " " .. display) end
                if model and view:ShowFile(model[1], model[2]) then return end
                if display then
                    view:ShowIcon(icon, "No 3D view for this object. \"Try in the World\" shows it.")
                else
                    -- no answer (blocked, in combat, unknown object): a click on the view asks again
                    view:ShowIcon(icon, "No answer from the server. Click here to try again.")
                    view.onIconClick = function() ShowModel(entry, icon, base) end
                end
            end)
        end

        function pane.Show()
            O:SetShown(mode == "object")
            Pl:SetShown(mode == "placed")
            star:SetShown(mode == "object")
            if mode == "placed" then
                local o = ns.selObject
                if o then
                    nameFS:SetText(o.name or "?")
                    local base = T("Spawn") .. " " .. o.guid .. (o.entry and ("  ·  ID " .. o.entry) or "")
                    subFS:SetText(base)
                    ShowModel(o.entry and tonumber(o.entry), I .. "INV_Misc_Wrench_01", base)
                else
                    nameFS:SetText(T("No object selected"))
                    subFS:SetText(T("Use Select Nearest Object, pick one under Near Me, or place one."))
                end
                return
            end
            for _, b in ipairs(objButtons) do b:SetDisabled(sel == nil) end
            if not sel then
                view:ShowIcon(ICON)
                nameFS:SetText(""); subFS:SetText(T("Choose an object on the left."))
                return
            end
            nameFS:SetText(sel.name or ("#" .. sel.id))
            subFS:SetText("ID " .. sel.id)
            star.icon:SetDesaturated(not ns.IsFav("favObjects", sel.id))
            ShowModel(tonumber(sel.id), ICON, "ID " .. sel.id)
        end
        star.onClick = function()
            if not sel then return end
            ns.ToggleFav("favObjects", sel.id, sel.name)
            star.icon:SetDesaturated(not ns.IsFav("favObjects", sel.id))   -- the 3D view keeps its turn and zoom
            br:Refresh(true)
        end
        ns.On("OBJSEL", function()
            -- fired inside a click (Near Me) or by a server reply (nearest, placed): only a click may ask the server
            fromReply = not (GetMouseButtonClicked and GetMouseButtonClicked())
            if mode == "placed" then pane.Show() end
            fromReply = false
            if br.tab == "near" then br:Refresh(true) end
        end)
        ns.On("LANG", function() pane.Show() end)
        br:Refresh()
        pane.Show()
    end,
})
