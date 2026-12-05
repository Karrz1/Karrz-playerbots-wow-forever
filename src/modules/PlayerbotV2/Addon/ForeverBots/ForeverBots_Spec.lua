-- SPDX-License-Identifier: GPL-2.0-or-later
--[[
ForeverBots_Spec: the Spec page of the bot manager. The picked bot's spec and role, buttons to give it another role (its
talents follow the role) or to hand the role back to its talents, a button per spec of its class (Elemental or Enhancement
for a damage shaman, Fire or Frost for a mage), and Re-pick talents (the starter build of its spec).
The bot's own orders setrole, setspec and talents apply, sent hidden.
]]

local ADDON, ns = ...
local Net, W = ns.Net, ns.Windows
local L = ns.L or setmetatable({}, { __index = function(_, k) return (k:gsub("^short:", "")) end })   -- text by client language

-- The module keys roles and rotations on the retail spec ids (Api/ClassicSpec.h), also for the Forever client's one spec per class.
local SPEC_NAME = {
    [71] = "Arms", [72] = "Fury", [73] = "Protection",
    [65] = "Holy", [66] = "Protection", [70] = "Retribution",
    [253] = "Beast Mastery", [254] = "Marksmanship", [255] = "Survival",
    [259] = "Assassination", [260] = "Combat", [261] = "Subtlety",
    [256] = "Discipline", [257] = "Holy", [258] = "Shadow",
    [262] = "Elemental", [263] = "Enhancement", [264] = "Restoration",
    [62] = "Arcane", [63] = "Fire", [64] = "Frost",
    [265] = "Affliction", [266] = "Demonology", [267] = "Destruction",
    [102] = "Balance", [103] = "Feral", [104] = "Feral (bear)", [105] = "Restoration",
}
for k, v in pairs(SPEC_NAME) do SPEC_NAME[k] = L[v] end
local CLASS_ROLES = {
    WARRIOR = { "tank", "dps" }, PALADIN = { "tank", "healer", "dps" }, SHAMAN = { "healer", "dps" }, HUNTER = { "dps" },
    ROGUE = { "dps" }, PRIEST = { "healer", "dps" }, MAGE = { "dps" }, WARLOCK = { "dps" }, DRUID = { "tank", "healer", "dps" },
}
-- The specs of each class, in talent tab order: "setspec <id>" plays that spec and re-learns its talents. "Damage" alone keeps
-- the damage spec the bot plays, Enhancement for a new shaman; Elemental was only a whisper away (row 286).
local CLASS_SPECS = {
    WARRIOR = { 71, 72, 73 }, PALADIN = { 65, 66, 70 }, HUNTER = { 253, 254, 255 }, ROGUE = { 259, 260, 261 },
    PRIEST = { 256, 257, 258 }, SHAMAN = { 262, 263, 264 }, MAGE = { 62, 63, 64 }, WARLOCK = { 265, 266, 267 },
    DRUID = { 102, 103, 104, 105 },
}
local ROLE_LABEL = { tank = L["Tank"], healer = L["Healer"], dps = L["Damage"] }
local ROLE_TOKEN = { TANK = "tank", HEALER = "healer", DPS = "dps" }

local pane

local function Order(verb, ...)
    local bot = W.SelectedBot()
    if not (bot and bot.online) then return end
    Net.Cmd(bot.name, verb, ...)
    -- the roster carries spec and role: ask for it again once the bot has changed
    if C_Timer and C_Timer.After then C_Timer.After(1.5, W.RequestRoster) end
end

local function Refresh(bot)
    if not pane then return end
    if not bot then
        pane.text:SetText("")
    else
        local spec = SPEC_NAME[bot.specId or 0]
        local role = ROLE_TOKEN[bot.role or ""]
        local lines = {
            W.ClassColorText(bot.class, bot.name),
            L["Spec: %s"]:format(spec or L["unknown"]),
            L["Role: %s"]:format(role and ROLE_LABEL[role] or L["unknown"]),
        }
        if not bot.online then lines[#lines + 1] = "|cff9d9d9d" .. L["Offline: call the bot to change it."] .. "|r" end
        pane.text:SetText(table.concat(lines, "\n"))
    end
    local roles = bot and CLASS_ROLES[bot.class] or {}
    for i, b in ipairs(pane.roleButtons) do
        local r = roles[i]
        b.role = r
        if r then
            b:SetText(ROLE_LABEL[r])
            b:SetEnabled(bot.online and true or false)
            if ROLE_TOKEN[bot.role or ""] == r then b:LockHighlight() else b:UnlockHighlight() end
            b:Show()
        else
            b:Hide()
        end
    end
    local specs = bot and CLASS_SPECS[bot.class] or {}
    for i, b in ipairs(pane.specButtons) do
        local s = specs[i]
        b.spec = s
        if s then
            b:SetText(SPEC_NAME[s] or tostring(s))
            b:SetEnabled(bot.online and true or false)
            if bot.specId == s then b:LockHighlight() else b:UnlockHighlight() end
            b:Show()
        else
            b:Hide()
        end
    end
    local online = bot and bot.online or false
    pane.auto:SetEnabled(online)
    pane.talents:SetEnabled(online)
end

local function Build(p)
    pane = p
    p.text = p:CreateFontString(nil, "OVERLAY", "GameFontHighlight")
    p.text:SetPoint("TOPLEFT", 0, 0)
    p.text:SetWidth(288)
    p.text:SetJustifyH("LEFT")
    p.text:SetSpacing(4)
    local head = p:CreateFontString(nil, "OVERLAY", "GameFontNormal")
    head:SetPoint("TOPLEFT", 0, -84)
    head:SetText(L["Give it a role"])
    p.roleButtons = {}
    for i = 1, 3 do
        local b = W.MakeButton(p, "", 90)
        b:SetPoint("TOPLEFT", p, "TOPLEFT", (i - 1) * 96, -102)
        b:SetScript("OnClick", function(self) if self.role then Order("setrole", self.role) end end)
        W.Tip(b, L["Role"], L["The bot plays this role from now on and picks the talents for it. Kept across relog and Call."])
        p.roleButtons[i] = b
    end
    p.auto = W.MakeButton(p, L["From talents"], 112)
    p.auto:SetPoint("TOPLEFT", p, "TOPLEFT", 0, -134)
    p.auto:SetScript("OnClick", function() Order("setrole", "clear") end)
    W.Tip(p.auto, L["From talents"], L["Drops the role you gave it: the bot's talents decide its role again."])
    p.talents = W.MakeButton(p, L["Re-pick talents"], 112)
    p.talents:SetPoint("TOPLEFT", p, "TOPLEFT", 118, -134)
    p.talents:SetScript("OnClick", function() Order("talents", "apply") end)
    W.Tip(p.talents, L["Re-pick talents"], L["The bot takes the starter talent build of its spec again (not in combat)."])
    local shead = p:CreateFontString(nil, "OVERLAY", "GameFontNormal")
    shead:SetPoint("TOPLEFT", 0, -170)
    shead:SetText(L["Pick a spec"])
    p.specButtons = {}
    for i = 1, 4 do
        local b = W.MakeButton(p, "", 68)
        b:SetPoint("TOPLEFT", p, "TOPLEFT", (i - 1) * 72, -188)
        b:SetScript("OnClick", function(self) if self.spec then Order("setspec", self.spec) end end)
        W.Tip(b, L["Pick a spec"], L["The bot plays this spec from now on (its role follows) and re-learns its talents for it. Kept across relog and Call."])
        p.specButtons[i] = b
    end
end

W.AddTab({
    key = "spec", label = L["Spec"], every = 5, build = Build,
    request = function(bot) Refresh(bot) end,
    refresh = Refresh,
})

-- Scoon 2026-11-29: the raid fill's spec pass. ".bot add <class> dps" gives every damage bot its class's default spec, so a raid
-- of them had one damage spec per class: no Elemental, Feral, Frost or Combat. After a raid-sized Quick party (ForeverBots.lua) this
-- reads the roster and gives the grouped damage bots of each class the mix below, with hidden "setspec" orders. A bot that already
-- plays a spec still wanted keeps it, so a second pass does not swap specs around.
local RAID_DPS_SPECS = {
    SHAMAN = { 263, 262 },          -- Enhancement (Windfury), Elemental
    DRUID = { 102, 103 },           -- Balance (Moonkin Aura, Faerie Fire), Feral (Leader of the Pack)
    MAGE = { 63, 64 },              -- Fire (Improved Scorch), Frost (Winter's Chill)
    PRIEST = { 258 },               -- Shadow (Shadow Weaving)
    PALADIN = { 70 },               -- Retribution
    ROGUE = { 259, 260 },           -- Assassination, Combat
    WARLOCK = { 265, 266 },         -- Affliction, Demonology
    WARRIOR = { 72 },               -- Fury
    HUNTER = { 254 },               -- Marksmanship (Trueshot Aura)
}

function ns.RaidSpecPass()
    if not (Net and Net.Request and W and W.ParseRoster) then return end
    Net.Request("ROSTER_REQ", { "1" }, function(fields)
        if not fields then return end
        local byClass = {}
        for _, b in ipairs(W.ParseRoster(fields)) do
            if b.grouped and b.online and (b.role == "DPS" or b.role == "dps") and RAID_DPS_SPECS[b.class or ""] then
                local list = byClass[b.class] or {}
                list[#list + 1] = b
                byClass[b.class] = list
            end
        end
        for cls, bots in pairs(byClass) do
            local cycle = RAID_DPS_SPECS[cls]
            local need = {}
            for i = 1, #bots do
                local s = cycle[(i - 1) % #cycle + 1]
                need[s] = (need[s] or 0) + 1
            end
            local todo = {}
            for _, b in ipairs(bots) do
                if b.specId and (need[b.specId] or 0) > 0 then need[b.specId] = need[b.specId] - 1
                else todo[#todo + 1] = b end
            end
            for _, b in ipairs(todo) do
                for _, s in ipairs(cycle) do
                    if (need[s] or 0) > 0 then
                        need[s] = need[s] - 1
                        Net.Cmd(b.name, "setspec", s)
                        break
                    end
                end
            end
        end
    end)
end
