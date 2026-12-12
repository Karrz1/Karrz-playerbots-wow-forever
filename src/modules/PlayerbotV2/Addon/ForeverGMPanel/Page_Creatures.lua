-- ForeverGM Panel — page "Creatures": search (server), favourites, spawns near you; 3D preview, spawning with a
-- confirmation, and tools for the NPC you have targeted.

local ADDON, ns = ...
local C = ns.C
local T = function(s) return ns.T(s) end
local I = "Interface\\Icons\\"
local ICON = I .. "Ability_Tracking"

ns.AddPage({
    key = "creatures", icon = I .. "INV_Misc_Head_Dragon_01", label = "Creatures",
    tip = "Find any creature of the server, see it in 3D, spawn it, and edit the NPC you target.",
    build = function(f)
        local LW = 372
        local sel                    -- { id, name } creature entry
        local mode = "preview"
        local pane = {}

        local br = ns.Browser(f, {
            kind = "creature", favKey = "favCreatures", x = 0, y = 0, w = LW, h = ns.PAGE_H,
            placeholder = "Creature name or ID",
            tabs = {
                { key = "search", label = "Search", icon = I .. "INV_Misc_Spyglass_02" },
                { key = "fav", label = "Favourites", icon = I .. "INV_Jewelry_Talisman_04",
                  empty = "No favourites yet. Select a creature and click the star." },
                { key = "near", label = "Near Me", icon = I .. "Ability_Hunter_SniperShot",
                  tip = "Asks the server for the creature spawns around you.",
                  empty = "Click the tab again to ask the server for the spawns around you." },
            },
            extra = function() return ns.near.creature end,
            onTab = function(key) if key == "near" then ns.Near("creature") end end,
            toItem = function(rec, tab)
                if tab == "near" then
                    return { key = "g" .. rec.guid, icon = ICON, title = rec.name or "?",
                             sub = T("Spawn") .. " " .. rec.guid .. (rec.entry and ("  ·  ID " .. rec.entry) or ""),
                             right = T("go to") }
                end
                return { key = rec.id, icon = ICON, title = rec.name or ("#" .. rec.id), sub = "ID " .. rec.id,
                         right = ns.IsFav("favCreatures", rec.id) and "|cffffd100*|r" or nil }
            end,
            onSelect = function(rec, item, right)
                if rec.guid then                       -- a spawn near you: teleport to it
                    ns.Run(".go creature " .. rec.guid)
                    if rec.entry then sel = { id = rec.entry, name = rec.name }; pane.Show() end
                    return
                end
                sel = { id = rec.id, name = rec.name }
                if mode ~= "preview" then pane.seg:Set("preview"); mode = "preview" end
                pane.Show()
            end,
        })
        ns.On("NEAR", function(kind) if kind == "creature" and br.tab == "near" then br:Refresh(true) end end)

        -- detail ------------------------------------------------------------------------------------
        local X, W = LW + 12, ns.PAGE_W - LW - 12          -- 316
        local card = ns.Card(f, W, ns.PAGE_H)
        card:SetPoint("TOPLEFT", X, 0)
        pane.seg = ns.Segments(card, 8, -8, W - 16, 24, {
            { key = "preview", label = "Preview", icon = I .. "INV_Misc_Spyglass_02",
              tip = "The creature chosen on the left: 3D view and spawning." },
            { key = "target", label = "Targeted NPC", icon = I .. "Ability_Hunter_MarkedForDeath",
              tip = "Tools for the NPC you have targeted in the world." },
        }, function(key) mode = key; pane.Show() end)
        pane.seg:Set("preview")

        local model = ns.ModelView(card, W - 16, 230)
        model:SetPoint("TOP", 0, -38)
        local nameFS = ns.Text(card, 14, C.gold)
        nameFS:SetPoint("TOPLEFT", model, "BOTTOMLEFT", 2, -8)
        nameFS:SetWidth(W - 50)
        if nameFS.SetWordWrap then nameFS:SetWordWrap(false) end
        local subFS = ns.Text(card, 11, C.muted)
        subFS:SetPoint("TOPLEFT", nameFS, "BOTTOMLEFT", 0, -3)
        subFS:SetWidth(W - 20)
        local star = ns.IconButton(card, 22, I .. "INV_Jewelry_Talisman_04", "Favourite", "Adds the creature to your favourites or removes it.")
        star:SetPoint("TOPRIGHT", model, "BOTTOMRIGHT", 0, -6)

        -- preview actions
        local P = CreateFrame("Frame", nil, card)
        P:SetPoint("TOPLEFT", 8, -322)
        P:SetPoint("BOTTOMRIGHT", -8, 8)
        local hw = math.floor((W - 16 - 6) / 2)
        local function SpawnOpts(perm)
            return {
                spawn = true, creature = sel and sel.id,
                title = T(perm and "Spawn this creature for good?" or "Spawn this creature for now?"),
                text = (sel and sel.name or "") .. "\n" .. T(perm and "It is saved in the database and stays after a restart. Delete it again with \"Delete Spawn\"."
                    or "It is not saved and disappears when it dies or the server restarts."),
            }
        end
        local spawnP = ns.Button(P, W - 16, 30, "Spawn Here (saved)", "primary", I .. "Spell_Holy_SummonChampion")
        spawnP:SetPoint("TOPLEFT", 0, 0)
        spawnP.tipTitle, spawnP.tipText = "Spawn Here (saved)", "Creates a permanent spawn of this creature where you stand. You confirm it first."
        spawnP.tipCmd = function() return sel and (".npc add " .. sel.id) end
        spawnP.onClick = function() if sel then ns.Run(".npc add " .. sel.id, SpawnOpts(true)) end end
        local spawnT = ns.Button(P, hw, 26, "Spawn for Now", "normal", I .. "Spell_Shadow_SummonVoidWalker")
        spawnT:SetPoint("TOPLEFT", 0, -36)
        spawnT.tipTitle, spawnT.tipText = "Spawn for Now", "A temporary copy at your position, not saved. You confirm it first."
        spawnT.tipCmd = function() return sel and (".npc add temp " .. sel.id) end
        spawnT.onClick = function() if sel then ns.Run(".npc add temp " .. sel.id, SpawnOpts(false)) end end
        local goTo = ns.Button(P, hw, 26, "Go There", "normal", I .. "Spell_Arcane_Blink")
        goTo:SetPoint("LEFT", spawnT, "RIGHT", 6, 0)
        goTo.tipTitle, goTo.tipText = "Go There", "Teleports to a matching creature loaded on your current map; if none is loaded, it uses the first saved spawn."
        goTo.tipCmd = function() return sel and (".go creature id " .. sel.id) end
        goTo.onClick = function() if sel then ns.Run(".go creature id " .. sel.id) end end
        local list = ns.Button(P, hw, 26, "All Spawns", "normal", I .. "INV_Misc_Map_01")
        list:SetPoint("TOPLEFT", 0, -68)
        list.tipTitle, list.tipText = "All Spawns", "Lists where this creature is spawned (answer in chat)."
        list.tipCmd = function() return sel and (".list creature " .. sel.id) end
        list.onClick = function() if sel then ns.Run(".list creature " .. sel.id) end end
        local demorph = ns.Button(P, hw, 26, "Demorph", "normal", I .. "Spell_Nature_Polymorph")
        demorph:SetPoint("LEFT", list, "RIGHT", 6, 0)
        demorph.tipTitle, demorph.tipText = "Demorph", "Gives you (or your target) the normal look back after a morph."
        demorph.tipCmd = ".demorph"
        demorph.onClick = function() ns.Run(".demorph") end
        local previewButtons = { spawnP, spawnT, goTo, list }

        -- targeted NPC tools
        local Tt = CreateFrame("Frame", nil, card)
        Tt:SetPoint("TOPLEFT", 8, -322)
        Tt:SetPoint("BOTTOMRIGHT", -8, 8)
        local tw3 = math.floor((W - 16 - 2 * 5) / 3)
        local function NeedNPC(q)
            if ns.TargetIsNPC() then return true end
            if not q then ns.PrintT("Target an NPC first.") end
            return false
        end
        local tdefs = {
            { "Info",        ".npc info",     "Entry, spawn, faction, level, AI and script of the NPC (answer in chat)." },
            { "Come Here",   ".cometome",     "The NPC walks to you (not saved)." },
            { "Move Here",   ".npc move",     "Moves the NPC's saved spawn point to where you stand.", true },
            { "Follow Me",   ".npc follow",   "The NPC follows you." },
            { "Stop Follow", ".npc follow stop", "The NPC stops following you." },
            { "Respawn",     ".respawn",      "Respawns the NPC (or the dead ones around you)." },
            { "GUID",        ".guid",         "Shows the full GUID of the NPC (answer in chat)." },
            { "Kill",        ".die",          "Kills the NPC.", true },
            { "Delete Spawn", ".npc delete",  "Deletes the NPC's spawn from the database for good.", true },
        }
        for i, d in ipairs(tdefs) do
            local col, row = (i - 1) % 3, math.floor((i - 1) / 3)
            local b = ns.Button(Tt, tw3, 24, d[1], d[4] and "danger" or "normal")
            b:SetPoint("TOPLEFT", col * (tw3 + 5), -row * 29)
            b.tipTitle, b.tipText = d[1], d[3]
            b.tipCmd = d[2]
            b.onClick = function() if NeedNPC() then ns.Run(d[2], { danger = d[4] }) end end
        end
        local ty = -3 * 29 - 6
        local lvl = ns.Stepper(Tt, 100, 24, 1, 83, 60)
        lvl:SetPoint("TOPLEFT", 0, ty)
        local setL = ns.Button(Tt, tw3, 24, "Set Level", "normal")
        setL:SetPoint("LEFT", lvl, "RIGHT", 5, 0)
        setL.tipTitle, setL.tipText = "Set Level", "Sets the NPC's level (saved)."
        setL.tipCmd = function() return ".npc set level " .. lvl:Get() end
        setL.onClick = function() if NeedNPC() then ns.Run(".npc set level " .. lvl:Get()) end end
        local disp = ns.Input(Tt, 0, 24, "Display ID", true)
        disp:SetPoint("LEFT", setL, "RIGHT", 5, 0)
        disp:SetPoint("RIGHT", Tt, "RIGHT", 0, 0)
        ty = ty - 29
        local say = ns.Input(Tt, W - 16, 24, "Text the NPC says")
        say:SetPoint("TOPLEFT", 0, ty)
        ty = ty - 29
        local sayB = ns.Button(Tt, tw3, 24, "Say", "normal")
        sayB:SetPoint("TOPLEFT", 0, ty)
        sayB.tipTitle, sayB.tipText = "Say", "The NPC says the text."
        sayB.onClick = function() if NeedNPC() and say:Value() ~= "" then ns.Run(".npc say " .. say:Value()) end end
        local yellB = ns.Button(Tt, tw3, 24, "Yell", "normal")
        yellB:SetPoint("LEFT", sayB, "RIGHT", 5, 0)
        yellB.tipTitle, yellB.tipText = "Yell", "The NPC yells the text."
        yellB.onClick = function() if NeedNPC() and say:Value() ~= "" then ns.Run(".npc yell " .. say:Value()) end end
        local morphB = ns.Button(Tt, tw3, 24, "Morph", "normal")
        morphB:SetPoint("LEFT", yellB, "RIGHT", 5, 0)
        morphB.tipTitle, morphB.tipText = "Morph", "You (or your target) take on the look with the display ID from the field. Demorph: the GM page or .demorph."
        morphB.tipCmd = function() local d = disp:Value(); return d ~= "" and (".morph " .. d) or ".morph <ID>" end
        morphB.onClick = function()
            local d = disp:Value()
            if d == "" then ns.PrintT("Type a display ID first (Info shows it).") return end
            ns.Run(".morph " .. d)
        end

        function pane.Show()
            P:SetShown(mode == "preview")
            Tt:SetShown(mode == "target")
            star:SetShown(mode == "preview")
            if mode == "target" then
                if ns.TargetIsNPC() then
                    model:ShowUnit("target")
                    nameFS:SetText(UnitName("target") or "?")
                    subFS:SetText(T("Level") .. " " .. (UnitLevel("target") or "?") .. "  ·  " .. (UnitCreatureType and UnitCreatureType("target") or ""))
                else
                    model:Clear("Target an NPC in the world.")
                    nameFS:SetText("")
                    subFS:SetText("")
                end
                return
            end
            for _, b in ipairs(previewButtons) do b:SetDisabled(sel == nil) end
            if not sel then
                model:Clear("Choose a creature on the left.")
                nameFS:SetText(""); subFS:SetText("")
                return
            end
            model:ShowCreature(sel.id)
            nameFS:SetText(sel.name or ("#" .. sel.id))
            subFS:SetText("ID " .. sel.id)
            star.icon:SetDesaturated(not ns.IsFav("favCreatures", sel.id))
        end
        star.onClick = function()
            if not sel then return end
            ns.ToggleFav("favCreatures", sel.id, sel.name)
            pane.Show(); br:Refresh(true)
        end
        ns.On("TARGET", function() if f:IsVisible() and mode == "target" then pane.Show() end end)
        ns.On("LANG", function() pane.Show() end)
        br:Refresh()
        pane.Show()
    end,
})
