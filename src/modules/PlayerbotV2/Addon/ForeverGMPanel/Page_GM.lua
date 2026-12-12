-- ForeverGM Panel — page "GM": your own GM mode, cheats, speed, size and quick actions.

local ADDON, ns = ...
local C = ns.C
local T = function(s) return ns.T(s) end
local I = "Interface\\Icons\\"

ns.AddPage({
    key = "gm", icon = I .. "INV_Crown_01", label = "GM Tools",
    tip = "Your GM mode, cheats, speed and quick actions.",
    build = function(f)
        local W = ns.PAGE_W
        local tw, th, gap = 169, 38, 8          -- 4 tiles per row: 4 * 169 + 3 * 8 = 700

        local y = 0
        local h1 = ns.Heading(f, "GM STATUS", C.gold, W)
        h1:SetPoint("TOPLEFT", 0, y)
        y = y - 22
        local _, gh = ns.TileGrid(f, 0, y, 4, tw, th, gap, {
            { icon = I .. "INV_Crown_01",                key = "GM Mode",  toggle = "gm",      cmd = ".gm",
              tip = "GM mode: the GM tag, monsters ignore you, players can't attack you." },
            { icon = I .. "Ability_Stealth",             key = "Visible",  toggle = "visible", cmd = ".gm visible",
              tip = "Whether players can see you. Off = invisible to everybody below your GM level." },
            { icon = I .. "Spell_Magic_FeatherFall",     key = "Fly",      toggle = "fly",     cmd = ".gm fly",
              tip = "Fly freely, no mount needed." },
            { icon = I .. "INV_Misc_Note_02",            key = "GM Badge", toggle = "gmchat",  cmd = ".gm chat",
              tip = "Shows the Blizzard GM badge in front of your chat messages." },
        }, C.gold)
        y = y - gh - 16

        local h2 = ns.Heading(f, "CHEATS", C.bad, W)
        h2:SetPoint("TOPLEFT", 0, y)
        y = y - 22
        local _, ch = ns.TileGrid(f, 0, y, 4, tw, th, gap, {
            { icon = I .. "Spell_Holy_DivineIntervention", key = "God Mode",      toggle = "god",       cmd = ".cheat god",
              tip = "You take no damage." },
            { icon = I .. "Spell_Nature_Lightning",        key = "No Cast Time",  toggle = "casttime",  cmd = ".cheat casttime",
              tip = "Every spell is cast instantly." },
            { icon = I .. "INV_Misc_PocketWatch_01",       key = "No Cooldowns",  toggle = "cooldown",  cmd = ".cheat cooldown",
              tip = "Your spells have no cooldown." },
            { icon = I .. "Spell_Shadow_ManaBurn",         key = "No Mana Cost",  toggle = "power",     cmd = ".cheat power",
              tip = "Your spells cost no mana, rage or energy." },
            { icon = I .. "Spell_Frost_WindWalkOn",        key = "Water Walking", toggle = "waterwalk", cmd = ".cheat waterwalk",
              tip = "Walk on water (your target or you)." },
            { icon = I .. "INV_Misc_Map_01",               key = "All Flight Paths", toggle = "taxi",   cmd = ".cheat taxi",
              tip = "Every flight path is open until you log out (your target or you)." },
            { icon = I .. "INV_Misc_Note_01",              key = "Whispers",      toggle = "whispers",  cmd = ".whispers",
              tip = "Whether players may whisper you while GM mode is on." },
            { icon = I .. "INV_Misc_Spyglass_02",          key = "Cheat Status",  cmd = ".cheat status",
              tip = "The server lists which cheats are on (answer in chat)." },
        }, C.bad)
        y = y - ch - 16

        -- speed and size: a slider each, sent when you let go
        local h3 = ns.Heading(f, "SPEED & SIZE", C.blue, W)
        h3:SetPoint("TOPLEFT", 0, y)
        y = y - 26
        local function Slider(xx, labelKey, tipKey, lo, hi, step, cur, fmt, cmdFn, presets)
            local lbl = ns.Text(f, 11, C.text, labelKey)
            lbl:SetPoint("TOPLEFT", xx, y)
            local val = ns.Text(f, 11, C.gold)
            val:SetPoint("TOPLEFT", xx + 250, y)
            local s = CreateFrame("Slider", nil, f)
            s:SetOrientation("HORIZONTAL")
            s:SetSize(290, 16)
            s:SetPoint("TOPLEFT", xx, y - 18)
            local track = ns.Tex(s, "BACKGROUND", C.border)
            track:SetHeight(4)
            track:SetPoint("LEFT"); track:SetPoint("RIGHT")
            local fill = ns.Tex(s, "BORDER", C.blue)
            fill:SetHeight(4)
            fill:SetPoint("LEFT")
            s:SetThumbTexture("Interface\\Buttons\\WHITE8X8")
            local thumb = s:GetThumbTexture()
            thumb:SetSize(10, 16)
            thumb:SetVertexColor(C.gold[1], C.gold[2], C.gold[3])
            s:SetMinMaxValues(lo, hi)
            s:SetValueStep(step)
            if s.SetObeyStepOnDrag then s:SetObeyStepOnDrag(true) end
            local function Snap(v) return math.floor(v / step + 0.5) * step end
            s:SetScript("OnValueChanged", function(_, v)
                v = Snap(v)
                val:SetText(fmt:format(v))
                fill:SetWidth(math.max(1, (v - lo) / (hi - lo) * 290))
            end)
            s:SetScript("OnMouseUp", function(self) ns.Run(cmdFn(Snap(self:GetValue()))) end)
            s:SetScript("OnEnter", function(self)
                ns.Tip(self, T(labelKey), T(tipKey), C.blue, T("Command: ") .. cmdFn(Snap(self:GetValue())))
            end)
            s:SetScript("OnLeave", ns.HideTip)
            s:SetValue(cur)
            -- quick values
            for i, p in ipairs(presets) do
                local b = ns.Button(f, 52, 20, nil, "normal")
                b.label:SetText(fmt:format(p))
                b:SetPoint("TOPLEFT", f, "TOPLEFT", xx + (i - 1) * 56, y - 40)
                b.tipTitle, b.tipText, b.tipCmd = labelKey, tipKey, cmdFn(p)
                b.onClick = function() s:SetValue(p); ns.Run(cmdFn(p)) end
            end
            return s
        end
        Slider(0, "Movement speed", "Run, swim and fly speed of your target (a player) or you. Sent when you let go.",
            1, 10, 0.5, ns.DB.speed or 1, "%.1fx", function(v) ns.DB.speed = v; return (".modify speed all %g"):format(v) end,
            { 1, 2, 3, 5, 10 })
        Slider(360, "Size", "Size of your target or you. Sent when you let go.",
            0.5, 3, 0.1, 1, "%.1fx", function(v) return (".modify scale %g"):format(v) end,
            { 0.5, 1, 1.5, 2, 3 })
        y = y - 72

        local h4 = ns.Heading(f, "QUICK ACTIONS", C.teal, W)
        h4:SetPoint("TOPLEFT", 0, y)
        y = y - 22
        ns.TileGrid(f, 0, y, 4, tw, 32, 8, {
            -- .bank and .mailbox do nothing on the Forever client yet (no window, no error): greyed out until the server
            -- side is fixed; then remove "disabled"
            { icon = I .. "INV_Misc_Bag_08",            key = "Bank",          cmd = ".bank",        disabled = true,
              tip = "Opens your bank wherever you are. Disabled for now: on WoW Forever the command opens no window yet. The server developer has to fix it first." },
            { icon = I .. "INV_Letter_15",              key = "Mailbox",       cmd = ".mailbox",     disabled = true,
              tip = "Opens your mailbox wherever you are. Disabled for now: on WoW Forever the command opens no window yet. The server developer has to fix it first." },
            { icon = I .. "INV_Hammer_20",              key = "Repair All",    cmd = ".repairitems", tip = "Repairs every item (your target or you)." },
            { icon = I .. "Spell_Holy_Resurrection",    key = "Revive",        cmd = ".revive",      tip = "Revives your target or you." },
            { icon = I .. "INV_Misc_Map02",             key = "Position (GPS)", cmd = ".gps",        tip = "Map, zone, area and coordinates of your target or you (answer in chat)." },
            { icon = I .. "INV_Misc_Book_11",           key = "Learn Spells",  cmd = ".learn all mylevel", tip = "ForeverCore: learns every class spell up to your level." },
            { icon = I .. "INV_Misc_Map_01",            key = "Reveal Map",    cmd = ".cheat explore 1", tip = "Uncovers the whole world map (your target or you)." },
            { icon = I .. "Ability_Warrior_Challange",  key = "End Combat",    cmd = ".combatstop",  tip = "Ends combat (your target or you)." },
            -- checked against ForeverCore 0.1.40 (cs_misc, cs_list)
            { icon = I .. "Spell_Shadow_DeathScream",   key = "Kill",          cmd = ".die",         accent = C.bad,
              tip = "Kills your target (a creature or a player). You confirm it first." },
            { icon = I .. "Spell_Holy_Restoration",     key = "Respawn",       cmd = ".respawn",
              tip = "Respawns your dead target, or without a target every dead creature around you." },
            { icon = I .. "Spell_Nature_TimeStop",      key = "Reset Cooldowns", cmd = ".cooldown",
              tip = "Resets every spell cooldown (your target or you)." },
            { icon = I .. "Spell_Holy_DispelMagic",     key = "Remove Auras",
              cmd = function() return UnitExists("target") and ".unaura all" or ".unaura self all" end,
              tip = "Removes every buff and debuff (your target or you)." },
            { icon = I .. "Spell_Holy_MindVision",      key = "List Auras",    cmd = ".list auras",
              tip = "Lists the buffs and debuffs of your target or you (answer in chat)." },
            { icon = I .. "Ability_Mount_RidingHorse",  key = "Dismount",      cmd = ".dismount",
              tip = "Takes your target (a player) or you off the mount." },
            { icon = I .. "Spell_Nature_Earthbind",     key = "Unstuck",
              cmd = function() return ".unstuck " .. (UnitName("player") or "") .. " inn" end,
              tip = "Teleports you to your hearthstone location. Not in combat or in flight." },
            { icon = I .. "INV_Misc_Book_09",           key = "Save Character", cmd = ".save",
              tip = "Saves your character (or your target, a player) right now." },
        }, C.teal)
    end,
})
