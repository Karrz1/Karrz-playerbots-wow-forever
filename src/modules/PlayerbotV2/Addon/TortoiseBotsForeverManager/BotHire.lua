-- TortoiseBotsForeverManager/BotHire.lua
-- Hire tab: hire a companion from anywhere, for servers that allow it.
--
-- Hiring is normally a <Mercenary Hire> recruiter inside an inn. The server
-- only allows the fast path `.bot hire` when AiPlayerbot.HireAnywhere is on,
-- and then advertises the `hire-anywhere` capability in TBM:CAPS. No
-- capability means no tab at all (not a grey tab): the recruiter is the
-- normal way to hire.
--
-- Wire (the server's `.bot hire` grammar, tokens in any order):
--   hire <class> <race> <male|female> <spec|role> [t0..t7] [level=<1-60>]
-- Class, race, gender and spec are the recruiter's own choices:
--   * class: the faction's hireable classes;
--   * race: the faction's races that can be that class;
--   * spec: the recruiter menu's per-class build list, which also picks the
--     role (see runtime/HireSpecPolicy.h on the server);
--   * tier 0 is the levelled kit; tiers 1..6 are gear kits, unlocked per
--     character at level 60. The server refuses a locked tier with
--     `TBM:ACTION_ERR|hire|tier-locked|<highest available>`;
--   * level defaults to the player's own level and the server clamps it to
--     the hirer's level plus AiPlayerbot.HireMaxLevelAboveHirer.
-- Replies ride the generic action ACK/ERR (Comms.lua):
--   TBM:ACTION_ACK|hire|bot:<Name>|1|tier <n>, fee <copper> copper
--   TBM:ACTION_ERR|hire|<code>|<message>
-- The fee is only known after the server charges it; the tab shows what the
-- server reported. A hire is not a roster row (the server filters it).

local TB = TortoiseBots
local C = TB.C or {}
local COL = C.COLOR or {}

local function color(name) return COL[name] or { 1, 1, 1 } end
local function trim(text) return TB.Trim(text or "") end

local CAP = "hire-anywhere"

-- ── the recruiter's choices ─────────────────────────────────────────────────
-- Class ids are the core ids (SharedDefines.h); 6 (Death Knight) and 10
-- (custom) are not hireable.
local CLASS_ORDER = { 1, 2, 3, 4, 5, 7, 8, 9, 11 }
local CLASS_NAMES = {
    [1] = "Warrior", [2] = "Paladin", [3] = "Hunter", [4] = "Rogue", [5] = "Priest",
    [6] = "Death Knight", [7] = "Shaman", [8] = "Mage", [9] = "Warlock", [11] = "Druid",
}
local CLASS_WORDS = {
    [1] = "warrior", [2] = "paladin", [3] = "hunter", [4] = "rogue", [5] = "priest",
    [7] = "shaman", [8] = "mage", [9] = "warlock", [11] = "druid",
}

-- The Forever race/class pairs, filtered again by the player's faction
-- (forever/data/forever-race-class-pairs.csv: 56 rows, 28 per faction). The
-- two Skyborne races share the `.bot hire` word "skyborne": the server picks
-- 95 (Alliance) or 96 (Horde) from the hirer's team.
local RACES = {
    { id = 1,  word = "human",    name = "Human",     faction = "Alliance",
      classes = { 1, 2, 3, 4, 5, 8, 9 } },
    { id = 2,  word = "orc",      name = "Orc",       faction = "Horde",
      classes = { 1, 3, 4, 7, 8, 9 } },
    { id = 3,  word = "dwarf",    name = "Dwarf",     faction = "Alliance",
      classes = { 1, 2, 3, 4, 5, 7 } },
    { id = 4,  word = "nightelf", name = "Night Elf", faction = "Alliance",
      classes = { 1, 3, 4, 5, 11 } },
    { id = 5,  word = "undead",   name = "Undead",    faction = "Horde",
      classes = { 1, 2, 4, 5, 8, 9 } },
    { id = 6,  word = "tauren",   name = "Tauren",    faction = "Horde",
      classes = { 1, 3, 7, 11 } },
    { id = 7,  word = "gnome",    name = "Gnome",     faction = "Alliance",
      classes = { 1, 4, 5, 8, 9 } },
    { id = 8,  word = "troll",    name = "Troll",     faction = "Horde",
      classes = { 1, 3, 4, 5, 7, 8, 9 } },
    { id = 95, word = "skyborne", name = "Skyborne",  faction = "Alliance",
      classes = { 1, 3, 4, 8, 11 } },
    { id = 96, word = "skyborne", name = "Skyborne",  faction = "Horde",
      classes = { 1, 3, 4, 7, 11 } },
}

local RACE_BY_ID, CLASS_BY_TOKEN = {}, {}
for _, race in ipairs(RACES) do
    RACE_BY_ID[race.id] = race
    local set = {}
    for _, id in ipairs(race.classes) do set[id] = true end
    race.classSet = set
end
for id, word in pairs(CLASS_WORDS) do CLASS_BY_TOKEN[word] = id end
for id, name in pairs(CLASS_NAMES) do CLASS_BY_TOKEN[string.lower(name)] = id end

-- The recruiter's spec rows (runtime/HireSpecPolicy.h), in menu order, with
-- the `.bot hire` words that select the same build. `minLevel` is the
-- shaman tank's Earthshaker Slam requirement (level 10).
local SPECS = {
    [1] = {
        { label = "Protection (Tank)", short = "Prot", role = "tank", words = "protection" },
        { label = "Arms (DPS)", short = "Arms", role = "dps", words = "arms" },
        { label = "Fury (DPS)", short = "Fury", role = "dps", words = "fury" },
    },
    [2] = {
        { label = "Protection (Tank)", short = "Prot", role = "tank", words = "protection" },
        { label = "Holy (Healer)", short = "Holy", role = "healer", words = "holy" },
        { label = "Retribution (DPS)", short = "Ret", role = "dps", words = "retribution" },
    },
    [3] = {
        { label = "Beast Mastery (DPS)", short = "BM", role = "dps", words = "beastmastery" },
        { label = "Marksmanship (DPS)", short = "MM", role = "dps", words = "marksmanship" },
        { label = "Survival (DPS)", short = "Surv", role = "dps", words = "survival" },
    },
    [4] = {
        { label = "Assassination (DPS)", short = "Assa", role = "dps", words = "assassination" },
        { label = "Combat (DPS)", short = "Combat", role = "dps", words = "combat" },
        { label = "Subtlety (DPS)", short = "Sub", role = "dps", words = "subtlety" },
    },
    [5] = {
        { label = "Holy (Healer)", short = "Holy", role = "healer", words = "holy" },
        { label = "Discipline (Healer)", short = "Disc", role = "healer", words = "discipline" },
        { label = "Shadow (DPS)", short = "Shadow", role = "dps", words = "shadow" },
    },
    [7] = {
        { label = "Restoration (Healer)", short = "Resto", role = "healer", words = "restoration" },
        { label = "Elemental (DPS)", short = "Ele", role = "dps", words = "elemental" },
        { label = "Enhancement (DPS)", short = "Enh", role = "dps", words = "enhancement" },
        { label = "Enhancement (Tank) (experimental)", short = "Enh Tank", role = "tank", words = "enhancement tank", minLevel = 10 },
    },
    [8] = {
        { label = "Frost (DPS)", short = "Frost", role = "dps", words = "frost" },
        { label = "Fire (DPS)", short = "Fire", role = "dps", words = "fire" },
        { label = "Arcane (DPS)", short = "Arcane", role = "dps", words = "arcane" },
    },
    [9] = {
        { label = "Affliction (DPS)", short = "Affli", role = "dps", words = "affliction" },
        { label = "Demonology (DPS)", short = "Demo", role = "dps", words = "demonology" },
        { label = "Destruction (DPS)", short = "Destro", role = "dps", words = "destruction" },
    },
    [11] = {
        { label = "Feral Bear (Tank)", short = "Bear", role = "tank", words = "feral tank" },
        { label = "Restoration (Healer)", short = "Resto", role = "healer", words = "restoration" },
        { label = "Balance (DPS)", short = "Balance", role = "dps", words = "balance" },
        { label = "Feral Cat (DPS)", short = "Cat", role = "dps", words = "feral dps" },
    },
}

-- HireTierName in runtime/HireTierRequestPolicy.h.
local TIERS = {
    { value = 0, name = "Standard" },
    { value = 1, name = "Pre-raid" },
    { value = 2, name = "Zul'Gurub" },
    { value = 3, name = "Molten Core" },
    { value = 4, name = "Blackwing Lair" },
    { value = 5, name = "Ahn'Qiraj" },
    { value = 6, name = "Naxxramas" },
}

TB.HIRE_CLASS_ORDER = CLASS_ORDER
TB.HIRE_CLASS_NAMES = CLASS_NAMES
TB.HIRE_CLASS_WORDS = CLASS_WORDS
TB.HIRE_RACES = RACES
TB.HIRE_SPECS = SPECS
TB.HIRE_TIERS = TIERS

local state = { classId = nil, raceId = nil, gender = 0, spec = 1, tier = 0, level = nil }
local hireMode = "single"
local frame
local lastFeeText

local function faction()
    if UnitFactionGroup then
        local value = UnitFactionGroup("player")
        if value and string.lower(value) == "horde" then return "Horde" end
    end
    return "Alliance"
end

local function playerLevel()
    local level = UnitLevel and UnitLevel("player") or 60
    level = tonumber(level) or 60
    if level < 1 then return 1 end
    if level > 60 then return 60 end
    return level
end

local function playerClassId()
    if not UnitClass then return nil end
    local _, token = UnitClass("player")
    local id = token and (CLASS_BY_TOKEN[string.lower(token)] or CLASS_BY_TOKEN[token])
    return id
end

local function playerRaceId()
    if not UnitRace then return nil end
    local _, token = UnitRace("player")
    if not token then return nil end
    local byToken = {
        HUMAN = 1, ORC = 2, DWARF = 3, NIGHTELF = 4, SCOURGE = 5, UNDEAD = 5,
        TAUREN = 6, GNOME = 7, TROLL = 8,
    }
    return byToken[string.upper(token)]
end

local function playerGender()
    if not UnitSex then return 0 end
    local sex = UnitSex("player")
    return sex == 3 and 1 or 0
end

function TB.HasHireCapability()
    return TB.HasServerCapability and TB.HasServerCapability(CAP) or false
end

function TB.HasHiringTabCapability()
    return (TB.HasServerCapability and TB.HasServerCapability("hiring") or false) or TB.HasHireCapability()
end

function TB.HasHireRaidCapability()
    return TB.HasServerCapability and TB.HasServerCapability("hire-raid") or false
end

function TB.GetHireMode()
    return hireMode
end

function TB.SetHireMode(mode)
    mode = string.lower(trim(mode))
    if mode == "raid" then
        if not TB.HasHireCapability() or not TB.HasHireRaidCapability() then return false end
        hireMode = "raid"
    elseif mode == "single" then
        hireMode = "single"
    else
        return false
    end
    if TB.RefreshHireTab then TB.RefreshHireTab() end
    return true
end

-- ── selection helpers ───────────────────────────────────────────────────────
function TB.HireFaction()
    return faction()
end

function TB.HireClasses()
    local wanted = faction()
    local out = {}
    for _, classId in ipairs(CLASS_ORDER) do
        for _, race in ipairs(RACES) do
            if race.faction == wanted and race.classSet[classId] then
                table.insert(out, classId)
                break
            end
        end
    end
    return out
end

function TB.HireRaces(classId)
    classId = tonumber(classId) or (state.classId or playerClassId())
    local out = {}
    if not classId then return out end
    for _, race in ipairs(RACES) do
        if race.faction == faction() and race.classSet[classId] then
            table.insert(out, race)
        end
    end
    return out
end

function TB.HireSpecs(classId)
    classId = tonumber(classId) or state.classId
    local out = {}
    for _, spec in ipairs(SPECS[classId] or {}) do
        if not spec.minLevel or playerLevel() >= spec.minLevel then
            table.insert(out, spec)
        end
    end
    return out
end

-- Gear tiers matter only at level 60. The server has a `hire-tier` switch;
-- unknown (features not requested yet) counts as on, so the tab never hides
-- a choice the server would accept. The unlocked maximum is character state
-- the server never sends: the tab starts at Standard and the server refuses
-- a locked tier with its own message.
local function tiersUsable(level)
    level = level or state.level or playerLevel()
    if level ~= 60 then return false end
    local features = TB.GetServerFeatures and TB.GetServerFeatures() or {}
    for _, feature in ipairs(features) do
        if feature.key == "hire-tier" then return feature.value == "on" end
    end
    return true
end

TB.HireTiersUsable = tiersUsable

function TB.HireTiers()
    local out = {}
    for _, tier in ipairs(TIERS) do
        if tier.value == 0 or tiersUsable() then
            table.insert(out, tier)
        end
    end
    return out
end

function TB.HireTierName(value)
    for _, tier in ipairs(TIERS) do
        if tier.value == value then return tier.name end
    end
    return "Standard"
end

local function clampLevel(value)
    value = math.floor(tonumber(value) or playerLevel())
    if value < 1 then return 1 end
    if value > 60 then return 60 end
    return value
end

local function firstClass()
    local own = playerClassId()
    for _, id in ipairs(TB.HireClasses()) do
        if id == own then return id end
    end
    return TB.HireClasses()[1] or 1
end

local function firstRace(classId)
    local own = playerRaceId()
    local races = TB.HireRaces(classId)
    for _, race in ipairs(races) do
        if race.id == own then return race.id end
    end
    return races[1] and races[1].id or 1
end

local function normalize()
    if not state.classId then
        state.classId = firstClass()
    end
    local classes = TB.HireClasses()
    local classOk = false
    for _, id in ipairs(classes) do
        if id == state.classId then classOk = true end
    end
    if not classOk then state.classId = firstClass() end

    local raceOk = false
    for _, race in ipairs(TB.HireRaces(state.classId)) do
        if race.id == state.raceId then raceOk = true end
    end
    if not raceOk then state.raceId = firstRace(state.classId) end

    if state.gender ~= 0 and state.gender ~= 1 then state.gender = 0 end
    local specs = TB.HireSpecs(state.classId)
    if not specs[state.spec] then state.spec = 1 end
    if not tiersUsable() then state.tier = 0 end
    local tierOk = false
    for _, tier in ipairs(TB.HireTiers()) do
        if tier.value == state.tier then tierOk = true end
    end
    if not tierOk then state.tier = 0 end
    if state.level ~= nil then state.level = clampLevel(state.level) end
    return state
end

function TB.GetHireChoice(kind)
    normalize()
    if kind == "class" then return state.classId end
    if kind == "race" then return state.raceId end
    if kind == "gender" then return state.gender end
    if kind == "spec" then return state.spec end
    if kind == "tier" then return state.tier end
    if kind == "level" then return state.level or playerLevel() end
    return nil
end

function TB.SetHireChoice(kind, value)
    kind = string.lower(trim(kind))
    if kind == "class" then
        local id = tonumber(value) or CLASS_BY_TOKEN[string.lower(trim(value))]
        if not id then return false end
        local ok = false
        for _, available in ipairs(TB.HireClasses()) do
            if available == id then ok = true end
        end
        if not ok then return false end
        state.classId = id
        state.spec = 1
        state.raceId = nil
    elseif kind == "race" then
        local race = nil
        local id = tonumber(value)
        if id then
            race = RACE_BY_ID[id]
        else
            local word = string.lower(trim(value))
            for _, candidate in ipairs(RACES) do
                if candidate.word == word and candidate.faction == faction() then
                    race = candidate
                    break
                end
            end
        end
        if not race then return false end
        local ok = false
        for _, available in ipairs(TB.HireRaces(state.classId)) do
            if available.id == race.id then ok = true end
        end
        if not ok then return false end
        state.raceId = race.id
    elseif kind == "gender" then
        local word = string.lower(trim(value))
        if word == "female" or value == 1 then
            state.gender = 1
        elseif word == "male" or value == 0 then
            state.gender = 0
        else
            return false
        end
    elseif kind == "spec" then
        local index = tonumber(value)
        if not index then return false end
        if not TB.HireSpecs(state.classId)[index] then return false end
        state.spec = index
    elseif kind == "tier" then
        local tier = tonumber(value)
        if not tier then return false end
        local ok = false
        for _, available in ipairs(TB.HireTiers()) do
            if available.value == tier then ok = true end
        end
        if not ok then return false end
        state.tier = tier
    elseif kind == "level" then
        local level = tonumber(value)
        if not level then return false end
        state.level = clampLevel(level)
    else
        return false
    end
    normalize()
    if TB.RefreshHireTab then TB.RefreshHireTab() end
    return true
end

TB.HireTiersUsable = tiersUsable

-- The exact `.bot` payload (without the `.bot ` prefix).
function TB.GetHireCommand()
    normalize()
    local classWord = CLASS_WORDS[state.classId]
    local race = RACE_BY_ID[state.raceId]
    local spec = TB.HireSpecs(state.classId)[state.spec]
    if not classWord or not race or not spec then return nil end
    local gender = state.gender == 1 and "female" or "male"
    local level = state.level or playerLevel()
    local tier = tiersUsable(level) and state.tier or 0
    return string.format("hire %s %s %s %s t%d level=%d",
        classWord, race.word, gender, spec.words, tier, level)
end

function TB.SendHire()
    if not TB.HasHireCapability() then return false end
    local cmd = TB.GetHireCommand()
    if not cmd then return false end
    lastFeeText = "Fee: quoted when the server hires."
    if frame and frame.feeText then frame.feeText:SetText(lastFeeText) end
    return TB.SendBotCommand(cmd)
end

-- The ACK detail is "tier <n>, fee <copper> copper"; a server that gives no
-- fee simply leaves the line as it was. ERR keeps the refusal in the status
-- line and says nothing was charged here.
function TB.OnHireReply(packet, ok)
    if not packet or packet.intent ~= "hire" then return false end
    if ok then
        local detail = packet.executor or ""
        local fee = tonumber(string.match(detail, "fee%s+(%d+)%s+copper"))
        local tier = tonumber(string.match(detail, "tier%s+(%d+)"))
        if fee then
            lastFeeText = "Fee paid: " .. (TB.FormatMoney and TB.FormatMoney(fee) or (fee .. "c"))
            if tier then lastFeeText = lastFeeText .. " (tier " .. tier .. ")" end
        else
            lastFeeText = "Hired; the server reported no fee."
        end
    else
        lastFeeText = "Fee: not charged."
    end
    if frame and frame.feeText then frame.feeText:SetText(lastFeeText) end
    return true
end

TB.HireTiersUsable = tiersUsable

-- ── menus ───────────────────────────────────────────────────────────────────
-- Builders stay testable without the DropDownList frames, like the other
-- menu builders in the addon.
function TB.BuildHireMenu(kind, addButton)
    kind = string.lower(trim(kind))
    local count = 0
    local function add(info)
        count = count + 1
        addButton(info)
    end
    if kind == "class" then
        local current = TB.GetHireChoice("class")
        for _, id in ipairs(TB.HireClasses()) do
            local choice = id
            add({ text = CLASS_NAMES[id] or ("Class " .. id),
                checked = current == id and 1 or nil,
                func = function() TB.SetHireChoice("class", choice) end })
        end
    elseif kind == "race" then
        local current = TB.GetHireChoice("race")
        for _, race in ipairs(TB.HireRaces(TB.GetHireChoice("class"))) do
            local choice = race
            add({ text = race.name,
                checked = current == race.id and 1 or nil,
                func = function() TB.SetHireChoice("race", choice.id) end })
        end
    elseif kind == "gender" then
        local current = TB.GetHireChoice("gender")
        add({ text = "Male", checked = current == 0 and 1 or nil,
            func = function() TB.SetHireChoice("gender", 0) end })
        add({ text = "Female", checked = current == 1 and 1 or nil,
            func = function() TB.SetHireChoice("gender", 1) end })
    elseif kind == "spec" then
        local current = TB.GetHireChoice("spec")
        for index, spec in ipairs(TB.HireSpecs(TB.GetHireChoice("class"))) do
            local choice = index
            add({ text = spec.label,
                checked = current == index and 1 or nil,
                func = function() TB.SetHireChoice("spec", choice) end })
        end
    elseif kind == "tier" then
        local current = TB.GetHireChoice("tier")
        for _, tier in ipairs(TB.HireTiers()) do
            local choice = tier.value
            add({ text = tier.name,
                checked = current == tier.value and 1 or nil,
                func = function() TB.SetHireChoice("tier", choice) end })
        end
    else
        return 0
    end
    return count
end

local hireMenu
function TB.OpenHireMenu(kind)
    kind = string.lower(trim(kind))
    if not kind or kind == "" then return false end
    if not UIDropDownMenu_Initialize or not ToggleDropDownMenu then return false end
    if not hireMenu then
        hireMenu = CreateFrame("Frame", "TortoiseBotsManagerHireMenu", UIParent, "UIDropDownMenuTemplate")
    end
    UIDropDownMenu_Initialize(hireMenu, function()
        TB.BuildHireMenu(kind, UIDropDownMenu_AddButton)
    end, "MENU")
    ToggleDropDownMenu(1, nil, hireMenu, "cursor")
    return true
end

TB.HireTiersUsable = tiersUsable

-- ── the tab ─────────────────────────────────────────────────────────────────
local function setTooltip(button, title, text)
    button:SetScript("OnEnter", function(self)
        GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
        local reason = TB.DisabledReason and TB.DisabledReason(self) or nil
        if reason then
            GameTooltip:SetText(reason)
            if text then GameTooltip:AddLine(text, 0.65, 0.65, 0.65, 1) end
        else
            GameTooltip:SetText(title)
            if text then GameTooltip:AddLine(text, 0.9, 0.9, 0.9, 1) end
        end
        GameTooltip:Show()
    end)
    button:SetScript("OnLeave", function() GameTooltip:Hide() end)
end

local function fieldButton(card, kind, title, tip, width, x, y)
    local button = TB.UI.CreateButton(card, "", width, 26, {
        x = x, y = y,
        onClick = function() TB.OpenHireMenu(kind) end,
    })
    setTooltip(button, title, tip)
    return button
end

function TB.CreateHireTab(parent)
    local cw = (TB.UI and TB.UI.Grid and TB.UI.Grid.CONTENT_W) or 552
    local ch = (TB.UI and TB.UI.Grid and TB.UI.Grid.CONTENT_H) or 434
    local page = CreateFrame("Frame", nil, parent, BackdropTemplateMixin and "BackdropTemplate" or nil)
    page:SetPoint("TOPLEFT", parent, "TOPLEFT", 0, 0)
    page:SetWidth(cw)
    page:SetHeight(ch)
    frame = page

    local heading, headingNote = TB.UI.CreateHeading(page, "Hire a companion", "from anywhere on this server")
    page.heading = heading
    page.headingNote = headingNote

    page.singleModeBtn = TB.UI.CreateTogglePill(page, "Single", 56, 20, {
        point = "TOPRIGHT", relTo = page, relPoint = "TOPRIGHT", x = -58, y = -1,
        tip = "Hire one companion at a time.",
        tipTitle = "Single hire",
        onClick = function() TB.SetHireMode("single") end,
    })
    page.raidModeBtn = TB.UI.CreateTogglePill(page, "Raid", 56, 20, {
        point = "TOPRIGHT", relTo = page, relPoint = "TOPRIGHT", x = 0, y = -1,
        tip = "Build or pick a 20- or 40-player raid setup and hire all free seats in one command.",
        tipTitle = "Raid hire",
        onClick = function() TB.SetHireMode("raid") end,
    })

    local singleView = CreateFrame("Frame", nil, page, BackdropTemplateMixin and "BackdropTemplate" or nil)
    singleView:SetPoint("TOPLEFT", page, "TOPLEFT", 0, -26)
    singleView:SetWidth(cw)
    singleView:SetHeight(ch - 26)
    page.singleView = singleView

    local hint = singleView:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    hint:SetPoint("TOPLEFT", singleView, "TOPLEFT", 4, 0)
    hint:SetWidth(cw - 8)
    hint:SetJustifyH("LEFT")
    hint:SetText("Normally companions are hired at <Mercenary Hire> NPCs in inns; this server allows hiring anywhere.")
    TB.SetTextColor(hint, color("muted"))
    page.hint = hint

    local card = TB.UI.CreateCard(singleView, "COMPANION", cw, 130, { y = -22, line = true })
    local gap = 7
    local w3 = math.floor((cw - 16 - gap * 2) / 3)
    local x2 = 8 + w3 + gap
    local x3 = 8 + (w3 + gap) * 2
    local span2 = w3 * 2 + gap

    page.classBtn = fieldButton(card, "class", "Class",
        "The companion's class. Only your faction's hireable classes are listed.", w3, 8, -26)
    page.raceBtn = fieldButton(card, "race", "Race",
        "Your faction's races that can be that class.", w3, x2, -26)
    page.genderBtn = fieldButton(card, "gender", "Gender",
        "The companion's gender.", w3, x3, -26)
    page.specBtn = fieldButton(card, "spec", "Spec",
        "The same premade builds the recruiter offers for this class; the build also sets the role.", span2, 8, -58)
    page.tierBtn = fieldButton(card, "tier", "Gear tier",
        "Standard is the levelled kit. Higher gear tiers need level 60 and the unlock on this character; the server refuses a locked tier.", w3, x3, -58)

    page.levelStep = TB.UI.CreateStepper(card, {
        point = "TOPLEFT", relTo = card, x = 8, y = -92, width = 120, labelWidth = 66,
        get = function() return state.level or playerLevel() end,
        set = function(value) TB.SetHireChoice("level", value) end,
        format = function(value) return "Level " .. value end,
        tip = "The companion's level. It starts at your own level; the server clamps it to your level plus its allowance.",
        tipTitle = "Level",
    })

    local fee = card:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    fee:SetPoint("TOPLEFT", card, "TOPLEFT", 136, -98)
    fee:SetWidth(x3 - gap - 136)
    fee:SetJustifyH("LEFT")
    fee:SetText("Fee: quoted when the server hires.")
    TB.SetTextColor(fee, color("muted"))
    page.feeText = fee

    page.hireBtn = TB.UI.CreateButton(card, "Hire", w3, 26, {
        x = x3, y = -92,
        tip = "Hire this companion. The server charges its fee and answers in the status line.",
        tipTitle = "Hire",
        onClick = function() TB.SendHire() end,
    })
    page.hireBtn.flatKind = "primary"
    page.hireBtn.feedbackKey = "hire"
    TB.PaintButton(page.hireBtn)

    local summary = singleView:CreateFontString(nil, "OVERLAY", "GameFontHighlight")
    summary:SetPoint("TOPLEFT", singleView, "TOPLEFT", 4, -162)
    summary:SetWidth(cw - 8)
    summary:SetJustifyH("LEFT")
    TB.SetTextColor(summary, color("text"))
    page.summary = summary

    local note = singleView:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    note:SetPoint("TOPLEFT", singleView, "TOPLEFT", 4, -182)
    note:SetWidth(cw - 8)
    note:SetJustifyH("LEFT")
    note:SetText("The server picks the name and sets the fee; it refuses a locked tier, a full party or an empty purse in the status line.")
    TB.SetTextColor(note, color("faint"))
    page.note = note

    -- Note when `hiring` is enabled on the server, but `hire-anywhere` is off:
    -- the anywhere controls are hidden and listed in Server features instead.
    local recruiterNote = page:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    recruiterNote:SetPoint("TOPLEFT", page, "TOPLEFT", 4, -28)
    recruiterNote:SetWidth(cw - 8)
    recruiterNote:SetJustifyH("LEFT")
    recruiterNote:SetText("Hiring is at <Mercenary Hire> NPCs in inns on this server.")
    TB.SetTextColor(recruiterNote, color("muted"))
    recruiterNote:Hide()
    page.recruiterNote = recruiterNote

    local disabledView = CreateFrame("Frame", nil, page, BackdropTemplateMixin and "BackdropTemplate" or nil)
    disabledView:SetPoint("TOPLEFT", page, "TOPLEFT", 0, -26)
    disabledView:SetWidth(cw)
    disabledView:SetHeight(ch - 26)
    page.disabledView = disabledView

    local disCard = TB.UI.CreateCard(disabledView, "COMPANION HIRING", cw, 162, { y = -4, line = true })
    local disBadge = disCard:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
    disBadge:SetPoint("TOPRIGHT", disCard, "TOPRIGHT", -10, -8)
    disBadge:SetText("HIRE ANYWHERE OFF")
    TB.SetTextColor(disBadge, color("red"))

    local disText = disCard:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    disText:SetPoint("TOPLEFT", disCard, "TOPLEFT", 10, -26)
    disText:SetWidth(cw - 20)
    disText:SetJustifyH("LEFT")
    disText:SetText("Companions are hired at <Mercenary Hire> NPCs in inns.\nHiring from anywhere, and hiring whole raids, is off on this server.")
    TB.SetTextColor(disText, color("text"))
    page.disabledText = disText

    local well = CreateFrame("Frame", nil, disCard, BackdropTemplateMixin and "BackdropTemplate" or nil)
    well:SetPoint("TOPLEFT", disCard, "TOPLEFT", 10, -64)
    well:SetWidth(cw - 20)
    well:SetHeight(84)
    if TB.ApplySurface then TB.ApplySurface(well, "input") end
    local cfgText = well:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    cfgText:SetPoint("TOPLEFT", well, "TOPLEFT", 8, -8)
    cfgText:SetWidth(cw - 36)
    cfgText:SetJustifyH("LEFT")
    TB.SetTextColor(cfgText, color("muted"))
    page.disabledConfigText = cfgText

    if TB.CreateHireRaidView then
        page.raidView = TB.CreateHireRaidView(page)
    end

    page:Hide()
    if TB.RefreshHireTab then TB.RefreshHireTab() end
    return page
end

function TB.RefreshHireTab()
    if not frame then return end
    normalize()
    local classId = state.classId
    local race = RACE_BY_ID[state.raceId]
    local spec = TB.HireSpecs(classId)[state.spec]
    local level = state.level or playerLevel()
    local tier = tiersUsable(level) and state.tier or 0
    local info = TB.GetHireInfo and TB.GetHireInfo() or {}

    frame.classBtn:SetText("Class: " .. (CLASS_NAMES[classId] or "?"))
    frame.raceBtn:SetText("Race: " .. (race and race.name or "?"))
    frame.genderBtn:SetText("Gender: " .. (state.gender == 1 and "Female" or "Male"))
    frame.specBtn:SetText("Spec: " .. (spec and spec.label or "?"))
    frame.tierBtn:SetText("Tier: " .. TB.HireTierName(tier))
    if frame.levelStep and frame.levelStep.repaint then frame.levelStep.repaint() end
    frame.summary:SetText(string.format("Will hire: level %d %s %s - %s - %s kit.",
        level, race and race.name or "?", CLASS_NAMES[classId] or "?",
        spec and spec.label or "?", TB.HireTierName(tier)))
    if info.free then
        frame.feeText:SetText("Fee: Free")
    elseif lastFeeText then
        frame.feeText:SetText(lastFeeText)
    else
        frame.feeText:SetText("Fee: quoted when the server hires.")
    end

    local hasAnywhere = TB.HasHireCapability()
    local hasRaid = TB.HasHireRaidCapability()
    if frame.headingNote then
        frame.headingNote:SetText(hasAnywhere and "from anywhere on this server"
            or "at <Mercenary Hire> NPCs in inns")
    end
    if not hasAnywhere then
        if frame.singleModeBtn then
            frame.singleModeBtn:SetActive(false)
            frame.singleModeBtn:Disable()
            frame.singleModeBtn:Hide()
        end
        if frame.raidModeBtn then
            frame.raidModeBtn:SetActive(false)
            frame.raidModeBtn:Disable()
            frame.raidModeBtn:Hide()
        end
        if frame.singleView then frame.singleView:Hide() end
        if frame.raidView then frame.raidView:Hide() end
        if frame.disabledView then frame.disabledView:Hide() end
        if frame.recruiterNote then frame.recruiterNote:Show() end
        frame.hireBtn:Disable()
        return
    end

    if frame.recruiterNote then frame.recruiterNote:Hide() end
    if frame.disabledView then frame.disabledView:Hide() end
    if frame.singleModeBtn then
        frame.singleModeBtn:Enable()
        if hasRaid then frame.singleModeBtn:Show() else frame.singleModeBtn:Hide() end
    end
    if frame.raidModeBtn then
        if hasRaid then
            frame.raidModeBtn:Enable()
            frame.raidModeBtn:Show()
        else
            frame.raidModeBtn:Disable()
            frame.raidModeBtn:Hide()
        end
    end
    if hireMode == "raid" and hasRaid and frame.raidView then
        if frame.singleView then frame.singleView:Hide() end
        frame.raidView:Show()
        if frame.singleModeBtn then frame.singleModeBtn:SetActive(false) end
        if frame.raidModeBtn then frame.raidModeBtn:SetActive(true) end
        if TB.RefreshHireRaidView then TB.RefreshHireRaidView() end
    else
        hireMode = "single"
        if frame.raidView then frame.raidView:Hide() end
        if frame.singleView then frame.singleView:Show() end
        if frame.singleModeBtn then frame.singleModeBtn:SetActive(true) end
        if frame.raidModeBtn then frame.raidModeBtn:SetActive(false) end
    end
    frame.hireBtn:Enable()
end

function TB.NoteHireCaps()
    if TB.UpdateRaidTab then TB.UpdateRaidTab() end
    if TB.RefreshHireTab then TB.RefreshHireTab() end
    if TB.RefreshForeverGating then TB.RefreshForeverGating() end
end
