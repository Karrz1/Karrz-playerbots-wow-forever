-- ForeverGM Panel — page "Player": works on the name in the field, otherwise on your target, otherwise on you.

local ADDON, ns = ...
local C = ns.C
local T = function(s) return ns.T(s) end
local I = "Interface\\Icons\\"

local nameBox

-- " Name" (field) or "" (the server then takes your selected target, or you)
local function NameArg()
    local n = nameBox and ns.CleanName(nameBox:GetText()) or ""
    return n ~= "" and (" " .. n) or ""
end

-- the player the page works on: field name > targeted player > nil
local function Who()
    local n = nameBox and ns.CleanName(nameBox:GetText()) or ""
    if n ~= "" then return n end
    return ns.TargetName()
end

local function NeedOther(quiet)
    local w = Who()
    if not w or w == UnitName("player") then
        if not quiet then ns.PrintT("Type a player name or target a player first.") end
        return nil
    end
    return w
end

ns.AddPage({
    key = "player", icon = I .. "INV_Misc_GroupNeedMore", label = "Players",
    tip = "Help, levels, gold, character changes and discipline for one player.",
    build = function(f)
        -- left: who ----------------------------------------------------------------------------------
        local card = ns.Card(f, 250, ns.PAGE_H)
        card:SetPoint("TOPLEFT")
        local model = ns.ModelView(card, 230, 250)
        model:SetPoint("TOP", 0, -10)
        local nameFS = ns.Text(card, 15, C.gold)
        nameFS:SetPoint("TOPLEFT", model, "BOTTOMLEFT", 2, -10)
        nameFS:SetWidth(226)
        local infoFS = ns.Text(card, 11, C.muted)
        infoFS:SetPoint("TOPLEFT", nameFS, "BOTTOMLEFT", 0, -4)
        infoFS:SetWidth(226)
        infoFS:SetJustifyV("TOP")

        local hint = ns.Text(card, 10, C.muted, "Player name (empty = your target, or you):")
        hint:SetPoint("BOTTOMLEFT", card, "BOTTOMLEFT", 10, 74)
        hint:SetWidth(230)
        nameBox = ns.Input(card, 230, 26, "Name")
        nameBox:SetPoint("BOTTOMLEFT", card, "BOTTOMLEFT", 10, 42)
        local useT = ns.Button(card, 112, 24, "Use Target", "normal")
        useT:SetPoint("BOTTOMLEFT", card, "BOTTOMLEFT", 10, 12)
        useT.tipTitle, useT.tipText = "Use Target", "Puts the name of your targeted player into the field."
        useT.onClick = function() nameBox:SetText(ns.TargetName() or "") end
        local clr = ns.Button(card, 112, 24, "Clear", "normal")
        clr:SetPoint("LEFT", useT, "RIGHT", 6, 0)
        clr.onClick = function() nameBox:SetText(""); nameBox:ClearFocus() end

        local function PaintWho()
            local typed = ns.CleanName(nameBox:GetText())
            if typed ~= "" then
                model:Clear("Typed name: no preview")
                nameFS:SetText(typed)
                infoFS:SetText(T("Commands go to this player by name. Most need the player online."))
            elseif UnitExists("target") then
                model:ShowUnit("target")
                nameFS:SetText(UnitName("target") or "?")
                local lvl = UnitLevel("target") or 0
                local race = UnitIsPlayer("target") and (UnitRace("target") or "") or T("NPC")
                local cls = UnitIsPlayer("target") and (UnitClass("target") or "") or ""
                local guild = GetGuildInfo and GetGuildInfo("target")
                infoFS:SetText(T("Level") .. " " .. (lvl > 0 and lvl or "??") .. "  " .. race .. " " .. cls
                    .. (guild and ("\n<" .. guild .. ">") or ""))
            else
                model:ShowUnit("player")
                nameFS:SetText(UnitName("player") or "")
                infoFS:SetText(T("Nothing targeted: the commands work on you."))
            end
        end
        nameBox.onChange = PaintWho
        ns.On("TARGET", function() if f:IsVisible() then PaintWho() end end)
        ns.On("LANG", PaintWho)
        f.PaintWho = PaintWho

        -- right: actions ------------------------------------------------------------------------------
        local X, W = 262, ns.PAGE_W - 262        -- 438
        local tw, th, gap = 140, 30, 9            -- 3 * 140 + 2 * 9 = 438
        local y = 0
        local function Head(key, color)
            local hd = ns.Heading(f, key, color, W)
            hd:SetPoint("TOPLEFT", X, y)
            y = y - 21
        end

        Head("HELP", C.green)
        local _, hh = ns.TileGrid(f, X, y, 3, tw, th, gap, {
            { icon = I .. "Spell_Shadow_Teleport", key = "Summon", tip = "Brings the player to you.",
              cmd = function(q) local w = NeedOther(q); return w and (".summon " .. w) end },
            { icon = I .. "Spell_Arcane_Blink", key = "Go To", tip = "Teleports you to the player (works when they are offline too).",
              cmd = function(q) local w = NeedOther(q); return w and (".appear " .. w) end },
            { icon = I .. "Spell_Nature_AstralRecal", key = "Send Back", tip = "Sends the player back to where they stood before your last teleport of them.",
              cmd = function() return ".recall" .. NameArg() end },
            { icon = I .. "Spell_Holy_Resurrection", key = "Revive", tip = "Brings the player back to life.",
              cmd = function() return ".revive" .. NameArg() end },
            { icon = I .. "INV_Hammer_20", key = "Repair All", tip = "Repairs every item of the player.",
              cmd = function() return ".repairitems" .. NameArg() end },
            { icon = I .. "Ability_Warrior_Challange", key = "End Combat", tip = "Ends combat for the player.",
              cmd = function() return ".combatstop" .. NameArg() end },
            { icon = I .. "INV_Misc_Book_09", key = "Player Info", tip = "Account, level, money, play time, IP and more (answer in chat).",
              cmd = function() return ".pinfo" .. NameArg() end },
            { icon = I .. "INV_Misc_Book_11", key = "Learn Spells", tip = "ForeverCore: the player learns every class spell up to their level.",
              cmd = function() return ".learn all mylevel" .. NameArg() end },
            { icon = I .. "INV_Misc_Map_01", key = "Reveal Map", tip = "Uncovers the whole world map for your target (a player) or you.",
              cmd = ".cheat explore 1" },
        }, C.green)
        y = y - hh - 12

        Head("LEVEL & GOLD", C.amber)
        local bw = math.floor((W - 3 * 6) / 4)
        local lv = { { "-1", "-1" }, { "+1", "1" }, { "+5", "5" }, { "+10", "10" } }
        for i, d in ipairs(lv) do
            local b = ns.Button(f, bw, 24, nil, "accent", nil, C.amber)
            b.label:SetText(T("Level") .. " " .. d[1])
            ns.On("LANG", function() b.label:SetText(T("Level") .. " " .. d[1]) end)
            b:SetPoint("TOPLEFT", X + (i - 1) * (bw + 6), y)
            b.tipTitle, b.tipText = "Level", "Changes the player's level by this many levels."
            b.tipCmd = function() return ".levelup" .. NameArg() .. " " .. d[2] end
            b.onClick = function() ns.Run(".levelup" .. NameArg() .. " " .. d[2]) end
        end
        y = y - 30
        local lvlStep = ns.Stepper(f, 120, 24, 1, 80, 60)
        lvlStep:SetPoint("TOPLEFT", X, y)
        local setLvl = ns.Button(f, bw, 24, "Set Level", "accent", nil, C.amber)
        setLvl:SetPoint("LEFT", lvlStep, "RIGHT", 6, 0)
        setLvl.tipTitle, setLvl.tipText = "Set Level", "Sets the player to exactly this level."
        setLvl.tipCmd = function() return ".character level" .. NameArg() .. " " .. lvlStep:Get() end
        setLvl.onClick = function() ns.Run(".character level" .. NameArg() .. " " .. lvlStep:Get()) end
        local gold = { { "+10", 100000 }, { "+100", 1000000 }, { "+1000", 10000000 } }
        local gx = X + 120 + 6 + bw + 10
        local gw = math.floor((X + W - gx - 2 * 5) / 3)
        for i, d in ipairs(gold) do
            local b = ns.Button(f, gw, 24, nil, "accent", I .. "INV_Misc_Coin_01", C.gold)
            b.label:SetText(d[1] .. " g")
            b:SetPoint("TOPLEFT", gx + (i - 1) * (gw + 5), y)
            b.tipTitle, b.tipText = "Gold", "Gives gold to your target (a player) or to you."
            b.tipCmd = ".modify money " .. d[2]
            b.onClick = function() ns.Run(".modify money " .. d[2]) end
        end
        y = y - 36

        Head("CHARACTER (NEXT LOGIN)", C.violet)
        local function Flag(cmd, q)
            local w = NeedOther(q)
            return w and (cmd .. " " .. w)
        end
        local _, chh = ns.TileGrid(f, X, y, 3, tw, th, gap, {
            { icon = I .. "INV_Misc_Note_06", key = "Rename", tip = "The player must choose a new name at the next login.",
              cmd = function(q) return Flag(".character rename", q) end },
            { icon = I .. "INV_Misc_Head_Human_01", key = "Change Looks", tip = "The player may change face, hair and so on at the next login.",
              cmd = function(q) return Flag(".character customize", q) end },
            { icon = I .. "Spell_Shadow_Charm", key = "Change Race", tip = "The player may choose another race at the next login.",
              cmd = function(q) return Flag(".character changerace", q) end },
            { icon = I .. "INV_BannerPVP_01", key = "Change Faction", tip = "The player may switch faction at the next login.",
              cmd = function(q) return Flag(".character changefaction", q) end },
            { icon = I .. "Spell_Holy_MindVision", key = "Reset Talents", tip = "The player gets all talent points back.",
              cmd = function() return ".reset talents" .. NameArg() end },
            { icon = I .. "INV_Misc_Book_08", key = "All Professions", tip = "The player learns every profession and secondary skill.",
              cmd = function() return ".learn all crafts" .. NameArg() end },
        }, C.violet)
        y = y - chh - 12

        Head("DISCIPLINE", C.bad)
        local _, dh = ns.TileGrid(f, X, y, 3, tw, th, gap, {
            { icon = I .. "Spell_Frost_FrostNova", key = "Freeze", tip = "The player can neither move nor act until you thaw them.",
              cmd = function(q) local w = NeedOther(q); return w and (".freeze " .. w) end },
            { icon = I .. "Spell_Fire_Fire", key = "Unfreeze", tip = "Lets the player move again.",
              cmd = function() return ".unfreeze" .. NameArg() end },
            { icon = I .. "Ability_Kick", key = "Kick", tip = "Disconnects the player from the game.",
              cmd = function(q) local w = NeedOther(q); return w and (".kick " .. w) end, opts = { danger = true } },
        }, C.bad)
        y = y - dh - 8

        -- mute and ban: duration + reason
        local MUTES = { { value = 15, key = "15 minutes" }, { value = 60, key = "1 hour" }, { value = 1440, key = "1 day" } }
        local BANS = { { value = "1h", key = "1 hour" }, { value = "1d", key = "1 day" }, { value = "7d", key = "7 days" },
                       { value = "30d", key = "30 days" }, { value = "-1", key = "Permanent" } }
        local muteV, banV = 15, "1d"
        local reason = ns.Input(f, W, 24, "Reason (shown to the player)")
        reason:SetPoint("TOPLEFT", X, y)
        y = y - 30
        local dw, bw2 = 120, 110
        local muteDD = ns.Dropdown(f, dw, 24, MUTES, function() return muteV end, function(v) muteV = v end)
        muteDD:SetPoint("TOPLEFT", X, y)
        local muteB = ns.Button(f, bw2, 24, "Mute", "danger")
        muteB:SetPoint("LEFT", muteDD, "RIGHT", 6, 0)
        muteB.tipTitle, muteB.tipText = "Mute", "The player can't chat for the chosen time."
        local function MuteCmd(q)
            local w = NeedOther(q)
            if not w then return nil end
            local r = reason:Value()
            return ".mute " .. w .. " " .. muteV .. (r ~= "" and (" " .. r) or "")
        end
        muteB.tipCmd = function() return MuteCmd(true) end
        muteB.onClick = function() local c = MuteCmd(); if c then ns.Run(c, { danger = true }) end end
        local unmute = ns.Button(f, bw2, 24, "Unmute", "normal")
        unmute:SetPoint("LEFT", muteB, "RIGHT", 6, 0)
        unmute.tipTitle, unmute.tipText = "Unmute", "The player may chat again."
        unmute.tipCmd = function() return ".unmute" .. NameArg() end
        unmute.onClick = function() ns.Run(".unmute" .. NameArg()) end
        y = y - 30

        local banDD = ns.Dropdown(f, dw, 24, BANS, function() return banV end, function(v) banV = v end)
        banDD:SetPoint("TOPLEFT", X, y)
        local banB = ns.Button(f, bw2, 24, "Ban", "danger")
        banB:SetPoint("LEFT", banDD, "RIGHT", 6, 0)
        banB.tipTitle, banB.tipText = "Ban", "Bans the character for the chosen time. A reason is required."
        local function BanCmd(q)
            local w = NeedOther(q)
            if not w then return nil end
            local r = reason:Value()
            if r == "" then
                if not q then ns.PrintT("Type a reason first.") end
                return nil
            end
            return ".ban character " .. w .. " " .. banV .. " " .. r
        end
        banB.tipCmd = function() return BanCmd(true) end
        banB.onClick = function() local c = BanCmd(); if c then ns.Run(c, { danger = true }) end end
        local unban = ns.Button(f, bw2, 24, "Unban", "normal")
        unban:SetPoint("LEFT", banB, "RIGHT", 6, 0)
        unban.tipTitle, unban.tipText = "Unban", "Lifts the character ban."
        unban.tipCmd = function() local w = Who(); return w and (".unban character " .. w) end
        unban.onClick = function() local w = NeedOther(); if w then ns.Run(".unban character " .. w) end end
    end,
    onShow = function(f) if f.PaintWho then f.PaintWho() end end,
})
