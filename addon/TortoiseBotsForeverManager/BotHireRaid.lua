-- TortoiseBotsForeverManager/BotHireRaid.lua
-- Raid Hire sub-view inside the Hire tab: build or pick a 20/40-player raid
-- setup, subtract real players & existing bots in the group, and hire all
-- remaining seats with one `.bot hire raid` command.

local TB = TortoiseBots
local C = TB.C or {}
local COL = C.COLOR or {}
local THEME = C.THEME or {}

local function color(name) return COL[name] or { 1, 1, 1 } end
local function trim(text) return TB.Trim and TB.Trim(text or "") or (text or "") end

local ROLES = { "tank", "healer", "dps" }
local ROLE_LABELS = { tank = "Tank", healer = "Healer", dps = "DPS" }
local ROLE_TITLES = { tank = "TANKS", healer = "HEALERS", dps = "DPS" }
local DEFAULT_SPREAD =
    "tank=warrior,druid,paladin;"
    .. "healer=priest,priest,paladin,shaman,druid;"
    .. "dps=mage,warlock,rogue,hunter,warrior,mage,warlock,rogue,hunter,shaman"

local CLASS_BY_WORD = {}
local RACE_BY_ID = {}
local function initLookups()
    if next(CLASS_BY_WORD) then return end
    for id, word in pairs(TB.HIRE_CLASS_WORDS or {}) do
        CLASS_BY_WORD[word] = id
    end
    for id, name in pairs(TB.HIRE_CLASS_NAMES or {}) do
        CLASS_BY_WORD[string.lower(name)] = id
    end
    for _, race in ipairs(TB.HIRE_RACES or {}) do
        RACE_BY_ID[race.id] = race
    end
end

local serverInfo = {
    maxCompanions = 4,
    free = false,
    feesEnabled = true,
    highestUnlockedTier = 6,
    raidsEnabled = true,
    default20 = "2t 4h 13d",
    default40 = "3t 10h 26d",
    spread = DEFAULT_SPREAD,
    received = false,
}

local raidState = {
    size = 40,
    tier = 0,
    setupName = "Default 40",
    dirty = false,
    rows = { tank = {}, healer = {}, dps = {} },
    playerRoles = {},
    quote = nil,       -- { planned, feeCopper, free, reason }
    hiring = false,
    hiredCount = 0,
    plannedCount = 0,
    paidCopper = 0,
    lastStatus = nil,
    lastError = nil,
}

local view

local function split(text, sep)
    local out = {}
    local pattern = "([^" .. sep .. "]*)" .. sep .. "?"
    local pos = 1
    local len = string.len(text or "")
    if len == 0 then return out end
    while pos <= len + 1 do
        local s, e, cap = string.find(text, "^" .. pattern, pos)
        if not s then break end
        table.insert(out, cap)
        if e < pos then
            pos = pos + 1
        else
            pos = e + 1
        end
        if e == len and string.sub(text, len, len) ~= sep then break end
    end
    return out
end

local function charKey()
    local realm = GetRealmName and GetRealmName() or "Realm"
    local name = UnitName and UnitName("player") or "Player"
    return tostring(realm) .. "-" .. tostring(name)
end

local function setupStore()
    TortoiseBotsDB = TortoiseBotsDB or {}
    TortoiseBotsDB.raidSetups = TortoiseBotsDB.raidSetups or {}
    local key = charKey()
    TortoiseBotsDB.raidSetups[key] = TortoiseBotsDB.raidSetups[key] or {}
    return TortoiseBotsDB.raidSetups[key]
end

local function factionClassSet()
    local set = {}
    if TB.HireClasses then
        for _, id in ipairs(TB.HireClasses()) do set[id] = true end
    end
    return set
end

local function defaultSpecIndexForRole(classId, role)
    local specs = TB.HireSpecs and TB.HireSpecs(classId) or {}
    for idx, spec in ipairs(specs) do
        if spec.role == role then return idx end
    end
    return 1
end

local function specsForClassAndRole(classId, role)
    local specs = TB.HireSpecs and TB.HireSpecs(classId) or {}
    local out = {}
    for idx, spec in ipairs(specs) do
        if spec.role == role then
            table.insert(out, { index = idx, spec = spec })
        end
    end
    return out
end

function TB.HireClassesForRole(role)
    local out = {}
    if not TB.HireClasses then return out end
    for _, classId in ipairs(TB.HireClasses()) do
        if #specsForClassAndRole(classId, role) > 0 then
            table.insert(out, classId)
        end
    end
    return out
end

local function parseRoleCounts(specStr)
    local counts = { tank = 0, healer = 0, dps = 0 }
    for numStr, tag in string.gmatch(string.lower(specStr or ""), "(%d+)%s*([thd])") do
        local n = tonumber(numStr) or 0
        if tag == "t" then counts.tank = counts.tank + n
        elseif tag == "h" then counts.healer = counts.healer + n
        elseif tag == "d" then counts.dps = counts.dps + n end
    end
    return counts
end

local function parseSpread(spreadStr)
    initLookups()
    local allowed = factionClassSet()
    local out = { tank = {}, healer = {}, dps = {} }
    for _, part in ipairs(split(spreadStr or DEFAULT_SPREAD, ";")) do
        local role, list = string.match(trim(part), "^(%a+)%s*=%s*(.+)$")
        if role and out[string.lower(role)] then
            local bucket = out[string.lower(role)]
            for _, word in ipairs(split(list, ",")) do
                local id = CLASS_BY_WORD[string.lower(trim(word))]
                if id and allowed[id] then
                    table.insert(bucket, id)
                end
            end
        end
    end
    for _, role in ipairs(ROLES) do
        if #out[role] == 0 then
            out[role] = TB.HireClassesForRole(role)
        end
    end
    return out
end

local function addCoalesced(bucket, classId, specIdx, count)
    for _, row in ipairs(bucket) do
        if row.classId == classId and row.specIdx == specIdx and not row.raceId and row.gender == nil then
            row.count = row.count + count
            return
        end
    end
    table.insert(bucket, {
        count = count,
        classId = classId,
        specIdx = specIdx,
        raceId = nil,
        gender = nil,
        hired = 0,
    })
end

local function buildDefaultRows(size)
    local info = TB.GetHireInfo()
    local specStr = size == 20 and info.default20 or info.default40
    local counts = parseRoleCounts(specStr)
    local maxBots = (size == 20) and 19 or 39
    local total = counts.tank + counts.healer + counts.dps
    if total == 0 then
        counts = size == 20 and { tank = 2, healer = 4, dps = 13 } or { tank = 3, healer = 10, dps = 26 }
    elseif total > maxBots then
        counts.dps = math.max(0, counts.dps - (total - maxBots))
    end

    local spread = parseSpread(info.spread)
    local rows = { tank = {}, healer = {}, dps = {} }
    for _, role in ipairs(ROLES) do
        local pool = spread[role]
        local n = counts[role]
        if n > 0 and #pool > 0 then
            for i = 1, n do
                local classId = pool[((i - 1) % #pool) + 1]
                local specIdx = defaultSpecIndexForRole(classId, role)
                addCoalesced(rows[role], classId, specIdx, 1)
            end
        end
    end
    return rows
end

local function cloneRows(src)
    local copy = { tank = {}, healer = {}, dps = {} }
    for _, role in ipairs(ROLES) do
        for _, row in ipairs(src[role] or {}) do
            table.insert(copy[role], {
                count = row.count,
                classId = row.classId,
                specIdx = row.specIdx,
                raceId = row.raceId,
                gender = row.gender,
                hired = 0,
            })
        end
    end
    return copy
end

local function totalConfiguredSeats(rows)
    local n = 0
    for _, role in ipairs(ROLES) do
        for _, row in ipairs((rows or raidState.rows)[role] or {}) do
            n = n + (tonumber(row.count) or 0)
        end
    end
    return n
end

local function trimExcessRows(maxBots)
    local total = totalConfiguredSeats()
    if total <= maxBots then return end
    local over = total - maxBots
    for _, role in ipairs({ "dps", "healer", "tank" }) do
        local bucket = raidState.rows[role]
        local i = #bucket
        while i >= 1 and over > 0 do
            if bucket[i].count <= over then
                over = over - bucket[i].count
                table.remove(bucket, i)
            else
                bucket[i].count = bucket[i].count - over
                over = 0
            end
            i = i - 1
        end
    end
end

local function ensureInitialized()
    if #raidState.rows.tank == 0 and #raidState.rows.healer == 0
        and #raidState.rows.dps == 0 and not raidState.dirty then
        raidState.rows = buildDefaultRows(raidState.size)
    end
end

function TB.GetHireInfo()
    if not serverInfo.received and TB.GetServerFeatures then
        for _, f in ipairs(TB.GetServerFeatures()) do
            if f.key == "hire-max" then
                local n = tonumber(f.value)
                if n then serverInfo.maxCompanions = n end
            end
        end
    end
    return serverInfo
end

function TB.GetRaidState()
    ensureInitialized()
    return raidState
end

function TB.ResetRaidSetup()
    raidState.setupName = raidState.size == 20 and "Default 20" or "Default 40"
    raidState.rows = buildDefaultRows(raidState.size)
    raidState.dirty = false
    raidState.quote = nil
    if TB.RefreshHireRaidView then TB.RefreshHireRaidView() end
    return true
end

function TB.SetRaidSize(size)
    size = tonumber(size)
    if size ~= 20 and size ~= 40 then return false end
    if raidState.hiring then return false end
    raidState.size = size
    if not raidState.dirty and (raidState.setupName == "Default 20" or raidState.setupName == "Default 40") then
        raidState.setupName = size == 20 and "Default 20" or "Default 40"
        raidState.rows = buildDefaultRows(size)
    else
        trimExcessRows(size - 1)
        raidState.dirty = true
    end
    raidState.quote = nil
    if TB.RefreshHireRaidView then TB.RefreshHireRaidView() end
    return true
end

function TB.SetRaidTier(tier)
    tier = tonumber(tier)
    if not tier then return false end
    local usable = TB.HireTiersUsable and TB.HireTiersUsable(60)
    if tier > 0 and not usable then return false end
    local info = TB.GetHireInfo()
    if tier > (info.highestUnlockedTier or 6) then return false end
    raidState.tier = tier
    raidState.dirty = true
    raidState.quote = nil
    if TB.RefreshHireRaidView then TB.RefreshHireRaidView() end
    return true
end

-- ── saved setups (TortoiseBotsDB.raidSetups) ─────────────────────────────────
function TB.GetRaidSetupNames()
    local names = { "Default 20", "Default 40" }
    local saved = setupStore()
    local custom = {}
    for k in pairs(saved) do table.insert(custom, k) end
    table.sort(custom)
    for _, k in ipairs(custom) do table.insert(names, k) end
    return names
end

function TB.SaveRaidSetup(name)
    name = trim(name)
    if name == "" or name == "Default 20" or name == "Default 40" then return false end
    ensureInitialized()
    local saved = setupStore()
    saved[name] = {
        size = raidState.size,
        tier = raidState.tier,
        rows = cloneRows(raidState.rows),
    }
    raidState.setupName = name
    raidState.dirty = false
    if TB.RefreshHireRaidView then TB.RefreshHireRaidView() end
    return true
end

function TB.LoadRaidSetup(name)
    name = trim(name)
    if name == "Default 20" then
        raidState.size = 20
        return TB.ResetRaidSetup()
    elseif name == "Default 40" then
        raidState.size = 40
        return TB.ResetRaidSetup()
    end
    local saved = setupStore()
    local entry = saved[name]
    if not entry then return false end
    raidState.size = entry.size == 20 and 20 or 40
    raidState.tier = tonumber(entry.tier) or 0
    raidState.rows = cloneRows(entry.rows)
    raidState.setupName = name
    raidState.dirty = false
    raidState.quote = nil
    if TB.RefreshHireRaidView then TB.RefreshHireRaidView() end
    return true
end

function TB.DeleteRaidSetup(name)
    name = trim(name ~= "" and name or raidState.setupName)
    if name == "Default 20" or name == "Default 40" then return false end
    local saved = setupStore()
    if not saved[name] then return false end
    saved[name] = nil
    if raidState.setupName == name then
        return TB.ResetRaidSetup()
    end
    if TB.RefreshHireRaidView then TB.RefreshHireRaidView() end
    return true
end

-- ── row editing ──────────────────────────────────────────────────────────────
function TB.AddRaidRow(role, classId, specIdx, count, raceId, gender)
    role = string.lower(trim(role))
    if not raidState.rows[role] then return false end
    ensureInitialized()
    local classes = TB.HireClassesForRole(role)
    if #classes == 0 then return false end
    classId = tonumber(classId) or classes[1]
    local validClass = false
    for _, c in ipairs(classes) do if c == classId then validClass = true end end
    if not validClass then return false end
    specIdx = tonumber(specIdx) or defaultSpecIndexForRole(classId, role)
    local specs = TB.HireSpecs(classId)
    if not specs[specIdx] or specs[specIdx].role ~= role then
        specIdx = defaultSpecIndexForRole(classId, role)
    end
    count = math.max(1, math.floor(tonumber(count) or 1))
    local maxBots = raidState.size - 1
    local room = maxBots - totalConfiguredSeats()
    if room <= 0 then return false end
    if count > room then count = room end
    table.insert(raidState.rows[role], {
        count = count,
        classId = classId,
        specIdx = specIdx,
        raceId = raceId and tonumber(raceId) or nil,
        gender = (gender == 0 or gender == 1) and gender or nil,
        hired = 0,
    })
    raidState.dirty = true
    raidState.quote = nil
    if TB.RefreshHireRaidView then TB.RefreshHireRaidView() end
    return true
end

function TB.UpdateRaidRow(role, idx, patch)
    role = string.lower(trim(role))
    local bucket = raidState.rows[role]
    local row = bucket and bucket[idx]
    if not row or type(patch) ~= "table" then return false end
    if patch.count ~= nil then
        local target = math.floor(tonumber(patch.count) or row.count)
        if target < 1 then return TB.RemoveRaidRow(role, idx) end
        local others = totalConfiguredSeats() - row.count
        local maxForRow = (raidState.size - 1) - others
        if maxForRow < 1 then maxForRow = 1 end
        if target > maxForRow then target = maxForRow end
        row.count = target
    end
    if patch.classId ~= nil then
        local cid = tonumber(patch.classId)
        local ok = false
        for _, c in ipairs(TB.HireClassesForRole(role)) do if c == cid then ok = true end end
        if not ok then return false end
        row.classId = cid
        row.specIdx = defaultSpecIndexForRole(cid, role)
        if row.raceId then
            local raceOk = false
            for _, r in ipairs(TB.HireRaces(cid)) do if r.id == row.raceId then raceOk = true end end
            if not raceOk then row.raceId = nil end
        end
    end
    if patch.specIdx ~= nil then
        local sidx = tonumber(patch.specIdx)
        local spec = TB.HireSpecs(row.classId)[sidx]
        if not spec or spec.role ~= role then return false end
        row.specIdx = sidx
    end
    if patch.raceId ~= nil then
        if patch.raceId == false or patch.raceId == 0 then
            row.raceId = nil
        else
            local rid = tonumber(patch.raceId)
            local ok = false
            for _, r in ipairs(TB.HireRaces(row.classId)) do if r.id == rid then ok = true end end
            if not ok then return false end
            row.raceId = rid
        end
    end
    if patch.gender ~= nil then
        if patch.gender == false or patch.gender == -1 then
            row.gender = nil
        elseif patch.gender == 0 or patch.gender == 1 then
            row.gender = patch.gender
        else
            return false
        end
    end
    raidState.dirty = true
    raidState.quote = nil
    if TB.RefreshHireRaidView then TB.RefreshHireRaidView() end
    return true
end

function TB.RemoveRaidRow(role, idx)
    role = string.lower(trim(role))
    local bucket = raidState.rows[role]
    if not bucket or not bucket[idx] then return false end
    table.remove(bucket, idx)
    raidState.dirty = true
    raidState.quote = nil
    if TB.RefreshHireRaidView then TB.RefreshHireRaidView() end
    return true
end

function TB.FillMissingRaidSeats()
    ensureInitialized()
    local maxBots = raidState.size - 1
    local missing = maxBots - totalConfiguredSeats()
    if missing <= 0 then return false end
    local defaults = parseRoleCounts(raidState.size == 20 and serverInfo.default20 or serverInfo.default40)
    local spread = parseSpread(serverInfo.spread)
    local cur = { tank = 0, healer = 0, dps = 0 }
    for _, role in ipairs(ROLES) do
        for _, row in ipairs(raidState.rows[role]) do cur[role] = cur[role] + row.count end
    end
    for _, role in ipairs(ROLES) do
        local need = math.min(missing, math.max(0, defaults[role] - cur[role]))
        local pool = spread[role]
        for i = 1, need do
            local classId = pool[((i - 1) % #pool) + 1]
            addCoalesced(raidState.rows[role], classId, defaultSpecIndexForRole(classId, role), 1)
        end
        missing = missing - need
    end
    if missing > 0 then
        local pool = spread.dps
        for i = 1, missing do
            local classId = pool[((i - 1) % #pool) + 1]
            addCoalesced(raidState.rows.dps, classId, defaultSpecIndexForRole(classId, "dps"), 1)
        end
    end
    raidState.dirty = true
    raidState.quote = nil
    if TB.RefreshHireRaidView then TB.RefreshHireRaidView() end
    return true
end

-- ── in-raid occupants & subtraction ──────────────────────────────────────────
local function guessRoleFromClass(classId)
    if classId == 5 then return "healer" end
    if classId == 1 then return "tank" end
    return "dps"
end

local function isKnownBot(name)
    if not name then return false end
    if TB.GetState and TB.GetState(name) then return true end
    if TB.GetRosterEntry and TB.GetRosterEntry(name) then return true end
    return false
end

local function botRole(name, classId)
    local st = TB.GetState and TB.GetState(name)
    if st and st.role then
        local r = string.lower(st.role)
        if r == "tank" or r == "healer" or r == "dps" then return r end
    end
    return guessRoleFromClass(classId)
end

local function classIdFromToken(token)
    if not token then return nil end
    return CLASS_BY_WORD[string.lower(token)] or (C.CLASS_NAME_TO_ID and C.CLASS_NAME_TO_ID[token])
end

function TB.GetRaidOccupants()
    initLookups()
    local players = {}
    local bots = { tank = 0, healer = 0, dps = 0, total = 0 }
    local playerName = UnitName and UnitName("player") or nil

    local members = TB.GetRaidMembers and TB.GetRaidMembers() or nil
    if not members then
        members = {}
        local nRaid = TB.RaidCount()
        if nRaid > 0 then
            for i = 1, nRaid do
                local unit = "raid" .. i
                local name = UnitName and UnitName(unit)
                if name and name ~= playerName then
                    local _, tok = UnitClass and UnitClass(unit)
                    table.insert(members, { name = name, classId = classIdFromToken(tok) or 1 })
                end
            end
        else
            local nParty = TB.PartyCount()
            for i = 1, nParty do
                local unit = "party" .. i
                local name = UnitName and UnitName(unit)
                if name and name ~= playerName then
                    local _, tok = UnitClass and UnitClass(unit)
                    table.insert(members, { name = name, classId = classIdFromToken(tok) or 1 })
                end
            end
        end
    end

    for _, m in ipairs(members) do
        local name = m.name
        if name and name ~= playerName then
            local classId = tonumber(m.classId) or classIdFromToken(m.classToken) or 1
            if m.isBot or isKnownBot(name) then
                local r = m.role or botRole(name, classId)
                if not bots[r] then r = "dps" end
                bots[r] = bots[r] + 1
                bots.total = bots.total + 1
            else
                local r = raidState.playerRoles[name] or m.role or guessRoleFromClass(classId)
                raidState.playerRoles[name] = r
                table.insert(players, { name = name, classId = classId, role = r })
            end
        end
    end

    return { players = players, bots = bots }
end

function TB.CycleRaidPlayerRole(name)
    local cur = raidState.playerRoles[name] or "dps"
    if cur == "tank" then raidState.playerRoles[name] = "healer"
    elseif cur == "healer" then raidState.playerRoles[name] = "dps"
    else raidState.playerRoles[name] = "tank" end
    raidState.quote = nil
    if TB.RefreshHireRaidView then TB.RefreshHireRaidView() end
    return raidState.playerRoles[name]
end

function TB.ComputeRaidToHire()
    ensureInitialized()
    local occ = TB.GetRaidOccupants()
    local subtract = { tank = occ.bots.tank, healer = occ.bots.healer, dps = occ.bots.dps }
    for _, p in ipairs(occ.players) do
        subtract[p.role] = (subtract[p.role] or 0) + 1
    end

    local outRows = { tank = {}, healer = {}, dps = {} }
    local toHire = 0
    for _, role in ipairs(ROLES) do
        local remSub = subtract[role] or 0
        for _, row in ipairs(raidState.rows[role]) do
            local take = row.count
            if remSub > 0 then
                local drop = math.min(take, remSub)
                take = take - drop
                remSub = remSub - drop
            end
            if take > 0 then
                table.insert(outRows[role], {
                    count = take,
                    classId = row.classId,
                    specIdx = row.specIdx,
                    raceId = row.raceId,
                    gender = row.gender,
                })
                toHire = toHire + take
            end
        end
    end

    local totalPlayers = 1 + #occ.players
    return {
        rows = outRows,
        totalToHire = toHire,
        totalPlayers = totalPlayers,
        totalBots = occ.bots.total,
        totalSeats = toHire + totalPlayers + occ.bots.total,
        occupants = occ,
    }
end

-- ── wire command & actions ───────────────────────────────────────────────────
local function specToken(spec)
    if not spec or not spec.words then return nil end
    return string.gsub(spec.words, "%s+", "-")
end

function TB.GetHireRaidCommand(mode)
    initLookups()
    local plan = TB.ComputeRaidToHire()
    if plan.totalToHire == 0 then return nil end
    local parts = { "hire", "raid" }
    if mode == "quote" then table.insert(parts, "quote") end

    for _, role in ipairs(ROLES) do
        for _, row in ipairs(plan.rows[role]) do
            local classWord = (TB.HIRE_CLASS_WORDS or {})[row.classId]
            local spec = TB.HireSpecs and TB.HireSpecs(row.classId)[row.specIdx]
            local sTok = specToken(spec)
            if classWord then
                local entry = tostring(row.count) .. " " .. classWord .. ":" .. role
                if sTok then entry = entry .. ":" .. sTok end
                if row.raceId and RACE_BY_ID[row.raceId] then
                    entry = entry .. ":" .. RACE_BY_ID[row.raceId].word
                end
                if row.gender == 0 then
                    entry = entry .. ":male"
                elseif row.gender == 1 then
                    entry = entry .. ":female"
                end
                table.insert(parts, entry)
            end
        end
    end

    local usable = TB.HireTiersUsable and TB.HireTiersUsable(60)
    local tier = usable and raidState.tier or 0
    table.insert(parts, "t" .. tostring(tier))
    return table.concat(parts, " ")
end

function TB.SendHireRaid()
    if not (TB.HasHireCapability and TB.HasHireCapability()) then return false end
    if not (TB.HasHireRaidCapability and TB.HasHireRaidCapability()) then return false end
    if raidState.hiring then return false end
    local info = TB.GetHireInfo()
    if info.raidsEnabled == false then return false end
    local plan = TB.ComputeRaidToHire()
    if plan.totalToHire <= 0 then return false end
    if plan.totalToHire > (info.maxCompanions or 4) then return false end

    local cmd = TB.GetHireRaidCommand()
    if not cmd then return false end
    raidState.hiring = true
    raidState.hiredCount = 0
    raidState.plannedCount = plan.totalToHire
    raidState.paidCopper = 0
    raidState.lastError = nil
    raidState.lastStatus = "Starting raid hire…"
    for _, role in ipairs(ROLES) do
        for _, row in ipairs(raidState.rows[role]) do row.hired = 0 end
    end
    if TB.RefreshHireRaidView then TB.RefreshHireRaidView() end
    return TB.SendBotCommand(cmd)
end

function TB.StopHireRaid()
    if not raidState.hiring then return false end
    return TB.SendBotCommand("hire raid stop")
end

function TB.RequestHireRaidQuote()
    local info = TB.GetHireInfo()
    if info.free then return false end
    if not (TB.HasHireRaidCapability and TB.HasHireRaidCapability()) then return false end
    local cmd = TB.GetHireRaidCommand("quote")
    if not cmd then return false end
    return TB.SendBotCommand(cmd)
end

-- ── protocol parser ──────────────────────────────────────────────────────────
local function matchRowForStep(classTok, roleTok, specTok)
    initLookups()
    local cid = CLASS_BY_WORD[string.lower(trim(classTok or ""))]
    local role = string.lower(trim(roleTok or ""))
    local bucket = raidState.rows[role]
    if not bucket then return nil end
    local normSpec = string.lower(trim(specTok or ""))
    if normSpec ~= "" then
        for _, row in ipairs(bucket) do
            if (not cid or row.classId == cid) and (row.hired or 0) < row.count then
                local sp = TB.HireSpecs and TB.HireSpecs(row.classId)[row.specIdx]
                if sp and (specToken(sp) == normSpec or string.lower(sp.short or "") == normSpec) then
                    return row
                end
            end
        end
    end
    for _, row in ipairs(bucket) do
        if (not cid or row.classId == cid) and (row.hired or 0) < row.count then
            return row
        end
    end
    return nil
end

function TB.ParseHireMessage(msg)
    if type(msg) ~= "string" then return false end
    do
        local _, _, body = string.find(msg, "^TBM:HIRE_INFO|(.*)$")
        if body then
            local f = split(body, "|")
            serverInfo.maxCompanions = tonumber(f[1]) or serverInfo.maxCompanions
            serverInfo.free = (f[2] == "1")
            serverInfo.feesEnabled = (f[3] ~= "0")
            serverInfo.highestUnlockedTier = tonumber(f[4]) or 6
            serverInfo.raidsEnabled = (f[5] ~= "0")
            if f[6] and f[6] ~= "" then serverInfo.default20 = f[6] end
            if f[7] and f[7] ~= "" then serverInfo.default40 = f[7] end
            if f[8] and f[8] ~= "" then serverInfo.spread = f[8] end
            serverInfo.received = true
            if not raidState.dirty and (raidState.setupName == "Default 20" or raidState.setupName == "Default 40") then
                raidState.rows = buildDefaultRows(raidState.size)
            end
            if TB.RefreshHireTab then TB.RefreshHireTab() end
            return true
        end
    end

    do
        local _, _, body = string.find(msg, "^TBM:HIRE_RAID_QUOTE|(.*)$")
        if body then
            local f = split(body, "|")
            raidState.quote = {
                planned = tonumber(f[1]) or 0,
                feeCopper = tonumber(f[2]) or 0,
                free = (f[3] == "1"),
                reason = trim(f[4] or ""),
            }
            if TB.RefreshHireRaidView then TB.RefreshHireRaidView() end
            return true
        end
    end

    do
        local _, _, body = string.find(msg, "^TBM:HIRE_RAID_STEP|(.*)$")
        if body then
            local f = split(body, "|")
            local n = tonumber(f[1]) or 0
            local planned = tonumber(f[2]) or raidState.plannedCount
            local classTok, roleTok, specTok = f[3] or "", f[4] or "", f[5] or ""
            local status, reason = f[6] or "ok", trim(f[7] or "")
            raidState.hiring = true
            raidState.hiredCount = n
            raidState.plannedCount = planned
            if status == "ok" then
                local row = matchRowForStep(classTok, roleTok, specTok)
                if row then row.hired = (row.hired or 0) + 1 end
                raidState.lastStatus = string.format("Hiring %s: %d / %d (%s)",
                    raidState.setupName, n, planned, classTok)
                if TB.SetStatus then TB.SetStatus(raidState.lastStatus, "pending") end
            else
                raidState.lastError = reason ~= "" and reason or "Hire failed."
                if TB.SetStatus then TB.SetStatus("Raid hire: " .. raidState.lastError, "warn") end
            end
            if TB.RefreshHireRaidView then TB.RefreshHireRaidView() end
            return true
        end
    end

    do
        local _, _, body = string.find(msg, "^TBM:HIRE_RAID|(.*)$")
        if body then
            local f = split(body, "|")
            local status = f[1] or "ok"
            local hired = tonumber(f[2]) or 0
            local planned = tonumber(f[3]) or 0
            local fee = tonumber(f[8]) or 0
            local stopped = trim(f[9] or "")
            raidState.hiring = false
            raidState.hiredCount = hired
            raidState.plannedCount = planned
            raidState.paidCopper = fee
            if status == "ok" then
                raidState.lastError = nil
                raidState.lastStatus = string.format("Hired %d / %d companions.", hired, planned)
                if TB.SetStatus then TB.SetStatus(raidState.lastStatus, "ok") end
            else
                raidState.lastError = stopped ~= "" and stopped or status
                raidState.lastStatus = string.format("Raid hire %s (%d / %d): %s",
                    status, hired, planned, raidState.lastError)
                if TB.SetStatus then TB.SetStatus(raidState.lastStatus, "warn") end
            end
            if TB.RefreshHireRaidView then TB.RefreshHireRaidView() end
            return true
        end
    end

    return false
end

-- ── testable menu builders ───────────────────────────────────────────────────
function TB.BuildRaidSetupMenu(addButton)
    local count = 0
    for _, name in ipairs(TB.GetRaidSetupNames()) do
        local choice = name
        count = count + 1
        addButton({
            text = choice,
            checked = (raidState.setupName == choice) and 1 or nil,
            func = function() TB.LoadRaidSetup(choice) end,
        })
    end
    return count
end

function TB.BuildRaidTierMenu(addButton)
    local info = TB.GetHireInfo()
    local highest = info.highestUnlockedTier or 6
    local count = 0
    for _, tier in ipairs(TB.HireTiers and TB.HireTiers() or {}) do
        local locked = tier.value > highest
        count = count + 1
        local choice = tier.value
        addButton({
            text = locked and (tier.name .. " (locked)") or tier.name,
            disabled = locked and 1 or nil,
            checked = (raidState.tier == choice) and 1 or nil,
            func = function() if not locked then TB.SetRaidTier(choice) end end,
        })
    end
    return count
end

function TB.BuildRaidRowMenu(role, idx, addButton)
    role = string.lower(trim(role))
    local row = idx and raidState.rows[role] and raidState.rows[role][idx] or nil
    local count = 0
    local function add(info)
        count = count + 1
        addButton(info)
    end
    if not row then
        -- "+ Add <role>" quick-pick menu
        for _, cid in ipairs(TB.HireClassesForRole(role)) do
            local classId = cid
            for _, sp in ipairs(specsForClassAndRole(classId, role)) do
                local specIdx = sp.index
                local cname = (TB.HIRE_CLASS_NAMES or {})[classId] or "?"
                add({
                    text = cname .. " · " .. (sp.spec.short or sp.spec.label),
                    notCheckable = 1,
                    func = function() TB.AddRaidRow(role, classId, specIdx, 1) end,
                })
            end
        end
        return count
    end

    local cname = (TB.HIRE_CLASS_NAMES or {})[row.classId] or "?"
    local sp = TB.HireSpecs(row.classId)[row.specIdx]
    add({ text = cname .. " · " .. (sp and sp.short or "?") .. " (" .. ROLE_LABELS[role] .. ")", isTitle = 1, notCheckable = 1 })
    add({ text = "Count +1", notCheckable = 1, func = function() TB.UpdateRaidRow(role, idx, { count = row.count + 1 }) end })
    add({ text = "Count -1", notCheckable = 1, func = function() TB.UpdateRaidRow(role, idx, { count = row.count - 1 }) end })
    for _, spOpt in ipairs(specsForClassAndRole(row.classId, role)) do
        local sIdx = spOpt.index
        add({
            text = "Spec: " .. (spOpt.spec.short or spOpt.spec.label),
            checked = (row.specIdx == sIdx) and 1 or nil,
            func = function() TB.UpdateRaidRow(role, idx, { specIdx = sIdx }) end,
        })
    end
    add({ text = "Race: Any (random)", checked = (not row.raceId) and 1 or nil,
        func = function() TB.UpdateRaidRow(role, idx, { raceId = false }) end })
    for _, race in ipairs(TB.HireRaces(row.classId)) do
        local rid = race.id
        add({ text = "Race: " .. race.name, checked = (row.raceId == rid) and 1 or nil,
            func = function() TB.UpdateRaidRow(role, idx, { raceId = rid }) end })
    end
    add({ text = "Gender: Any", checked = (row.gender == nil) and 1 or nil,
        func = function() TB.UpdateRaidRow(role, idx, { gender = false }) end })
    add({ text = "Gender: Male", checked = (row.gender == 0) and 1 or nil,
        func = function() TB.UpdateRaidRow(role, idx, { gender = 0 }) end })
    add({ text = "Gender: Female", checked = (row.gender == 1) and 1 or nil,
        func = function() TB.UpdateRaidRow(role, idx, { gender = 1 }) end })
    add({ text = "|cffff574aRemove row|r", notCheckable = 1, func = function() TB.RemoveRaidRow(role, idx) end })
    return count
end

local raidMenu
local function openMenu(builder)
    if not UIDropDownMenu_Initialize or not ToggleDropDownMenu then return false end
    if not raidMenu then
        raidMenu = CreateFrame("Frame", "TortoiseBotsManagerHireRaidMenu", UIParent, "UIDropDownMenuTemplate")
    end
    UIDropDownMenu_Initialize(raidMenu, function() builder(UIDropDownMenu_AddButton) end, "MENU")
    ToggleDropDownMenu(1, nil, raidMenu, "cursor")
    return true
end

function TB.OpenRaidSetupMenu() return openMenu(TB.BuildRaidSetupMenu) end
function TB.OpenRaidTierMenu() return openMenu(TB.BuildRaidTierMenu) end
function TB.OpenRaidRowMenu(role, idx)
    return openMenu(function(addBtn) TB.BuildRaidRowMenu(role, idx, addBtn) end)
end

function TB.PromptSaveRaidSetup()
    if StaticPopupDialogs and StaticPopup_Show then
        if not StaticPopupDialogs["TBFM_SAVE_RAID_SETUP"] then
            StaticPopupDialogs["TBFM_SAVE_RAID_SETUP"] = {
                text = "Save raid setup as:",
                button1 = ACCEPT or "Save",
                button2 = CANCEL or "Cancel",
                hasEditBox = 1,
                maxLetters = 28,
                OnAccept = function(self)
                    local box = self.editBox or (self.GetName and _G[self:GetName() .. "EditBox"])
                    local text = box and box:GetText() or ""
                    TB.SaveRaidSetup(text)
                end,
                timeout = 0,
                whileDead = 1,
                hideOnEscape = 1,
            }
        end
        StaticPopup_Show("TBFM_SAVE_RAID_SETUP")
        return true
    end
    return false
end

-- ── UI construction & refresh ────────────────────────────────────────────────
local function formatMoney(copper)
    if TB.FormatMoney then return TB.FormatMoney(copper) end
    local g = math.floor((tonumber(copper) or 0) / 10000)
    return tostring(g) .. "g"
end

function TB.CreateHireRaidView(parent)
    local cw = (TB.UI and TB.UI.Grid and TB.UI.Grid.CONTENT_W) or 552
    local ch = (TB.UI and TB.UI.Grid and TB.UI.Grid.CONTENT_H) or 434
    local rv = CreateFrame("Frame", nil, parent, BackdropTemplateMixin and "BackdropTemplate" or nil)
    rv:SetPoint("TOPLEFT", parent, "TOPLEFT", 0, -26)
    rv:SetWidth(cw)
    rv:SetHeight(ch - 26)
    view = rv

    -- Setup card
    local setupCard = TB.UI.CreateCard(rv, "SETUP", cw, 76, { y = 0, line = true })
    rv.setupCard = setupCard

    local sizeLbl = setupCard:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    sizeLbl:SetPoint("TOPLEFT", setupCard, "TOPLEFT", 8, -25)
    sizeLbl:SetText("Size")
    TB.SetTextColor(sizeLbl, color("muted"))

    rv.size20Btn = TB.UI.CreateTogglePill(setupCard, "20-man", 60, 20, {
        point = "TOPLEFT", relTo = setupCard, relPoint = "TOPLEFT", x = 38, y = -22,
        onClick = function() TB.SetRaidSize(20) end,
    })
    rv.size40Btn = TB.UI.CreateTogglePill(setupCard, "40-man", 60, 20, {
        point = "TOPLEFT", relTo = setupCard, relPoint = "TOPLEFT", x = 102, y = -22,
        onClick = function() TB.SetRaidSize(40) end,
    })
    local tierW = math.floor((cw - 16 - 14) / 3)
    rv.tierBtn = TB.UI.CreateButton(setupCard, "Tier: Standard", tierW, 22, {
        x = cw - 8 - tierW, y = -21,
        onClick = function() TB.OpenRaidTierMenu() end,
    })

    local rowGap = 6
    local smallW = 70
    local setupW = cw - 16 - smallW * 3 - rowGap * 3
    rv.setupBtn = TB.UI.CreateButton(setupCard, "Setup: Default 40", setupW, 22, {
        x = 8, y = -47,
        onClick = function() TB.OpenRaidSetupMenu() end,
    })
    rv.saveBtn = TB.UI.CreateButton(setupCard, "Save as", smallW, 22, {
        x = 8 + setupW + rowGap, y = -47,
        onClick = function() TB.PromptSaveRaidSetup() end,
    })
    rv.deleteBtn = TB.UI.CreateButton(setupCard, "Delete", smallW, 22, {
        x = 8 + setupW + rowGap + smallW + rowGap, y = -47,
        onClick = function() TB.DeleteRaidSetup() end,
    })
    rv.resetBtn = TB.UI.CreateButton(setupCard, "Reset", smallW, 22, {
        x = 8 + setupW + rowGap + (smallW + rowGap) * 2, y = -47,
        onClick = function() TB.ResetRaidSetup() end,
    })

    -- Composition card (3 columns + In raid strip)
    local compCard = TB.UI.CreateCard(rv, "COMPOSITION", cw, 220, { y = -82 })
    rv.compCard = compCard

    rv.cols = {}
    local colW = math.floor((cw - 12 - 12) / 3)
    for cIdx, role in ipairs(ROLES) do
        local col = CreateFrame("Frame", nil, compCard, BackdropTemplateMixin and "BackdropTemplate" or nil)
        col:SetPoint("TOPLEFT", compCard, "TOPLEFT", 6 + (cIdx - 1) * (colW + 6), -22)
        col:SetWidth(colW)
        col:SetHeight(164)
        if TB.ApplySurface then TB.ApplySurface(col, "input") end

        local head = col:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
        head:SetPoint("TOPLEFT", col, "TOPLEFT", 6, -4)
        head:SetText(ROLE_TITLES[role])
        TB.SetTextColor(head, color("title"))

        local countFs = col:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
        countFs:SetPoint("TOPRIGHT", col, "TOPRIGHT", -6, -4)
        TB.SetTextColor(countFs, color("muted"))

        local rowFrames = {}
        for r = 1, 6 do
            local rf = CreateFrame("Button", nil, col, BackdropTemplateMixin and "BackdropTemplate" or nil)
            rf:SetPoint("TOPLEFT", col, "TOPLEFT", 3, -18 - (r - 1) * 19)
            rf:SetWidth(colW - 6)
            rf:SetHeight(18)
            if TB.ApplySurface then TB.ApplySurface(rf, "row") end

            local stripe = rf:CreateTexture(nil, "ARTWORK")
            stripe:SetPoint("TOPLEFT", rf, "TOPLEFT", 0, 0)
            stripe:SetPoint("BOTTOMLEFT", rf, "BOTTOMLEFT", 0, 0)
            stripe:SetWidth(2)
            rf.stripe = stripe

            local leftFs = rf:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
            leftFs:SetPoint("LEFT", rf, "LEFT", 5, 0)
            leftFs:SetWidth(colW - 50)
            leftFs:SetJustifyH("LEFT")
            rf.leftText = leftFs

            local rightFs = rf:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
            rightFs:SetPoint("RIGHT", rf, "RIGHT", -4, 0)
            TB.SetTextColor(rightFs, color("faint"))
            rf.rightText = rightFs

            local rowIndex, colRole = r, role
            rf:SetScript("OnClick", function() TB.OpenRaidRowMenu(colRole, rowIndex) end)
            rf:Hide()
            rowFrames[r] = rf
        end

        local addBtn = TB.UI.CreateButton(col, "+ Add " .. role, colW - 6, 20, {
            x = 3, y = -138,
            onClick = function() TB.OpenRaidRowMenu(role, nil) end,
        })

        rv.cols[role] = { frame = col, countText = countFs, rows = rowFrames, addBtn = addBtn }
    end

    local inRaidFs = compCard:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    inRaidFs:SetPoint("TOPLEFT", compCard, "TOPLEFT", 8, -194)
    inRaidFs:SetWidth(cw - 16)
    inRaidFs:SetJustifyH("LEFT")
    TB.SetTextColor(inRaidFs, color("muted"))
    rv.inRaidText = inRaidFs

    -- Footer
    local pbarBg = CreateFrame("Frame", nil, rv, BackdropTemplateMixin and "BackdropTemplate" or nil)
    pbarBg:SetPoint("TOPLEFT", rv, "TOPLEFT", 0, -308)
    pbarBg:SetWidth(cw - 16)
    pbarBg:SetHeight(4)
    if TB.ApplySurface then TB.ApplySurface(pbarBg, "input") end
    local pbarFill = pbarBg:CreateTexture(nil, "ARTWORK")
    pbarFill:SetPoint("TOPLEFT", pbarBg, "TOPLEFT", 1, -1)
    pbarFill:SetHeight(2)
    pbarFill:SetWidth(1)
    TB.SetColorTexture(pbarFill, 0.78, 0.53, 0.14, 1)
    pbarBg:Hide()
    rv.progressBg = pbarBg
    rv.progressFill = pbarFill

    local footLine = rv:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    footLine:SetPoint("TOPLEFT", rv, "TOPLEFT", 2, -318)
    footLine:SetWidth(308)
    footLine:SetJustifyH("LEFT")
    TB.SetTextColor(footLine, color("text"))
    rv.footerText = footLine

    local footSub = rv:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    footSub:SetPoint("TOPLEFT", rv, "TOPLEFT", 2, -334)
    footSub:SetWidth(308)
    footSub:SetJustifyH("LEFT")
    TB.SetTextColor(footSub, color("faint"))
    rv.footerSubText = footSub

    local hireW = 114
    local fillW = 110
    local fillX = cw - 8 - hireW - 4 - fillW
    rv.fillBtn = TB.UI.CreateButton(rv, "Fill missing", fillW, 24, {
        x = fillX, y = -318,
        onClick = function() TB.FillMissingRaidSeats() end,
    })
    rv.hireRaidBtn = TB.UI.CreateButton(rv, "Hire raid", hireW, 24, {
        x = fillX + fillW + 4, y = -318,
        onClick = function()
            if raidState.hiring then TB.StopHireRaid() else TB.SendHireRaid() end
        end,
    })
    rv.hireRaidBtn.flatKind = "primary"
    rv.hireRaidBtn.feedbackKey = "hire"
    TB.PaintButton(rv.hireRaidBtn)

    rv:Hide()
    return rv
end

function TB.RefreshHireRaidView()
    if not view then return end
    ensureInitialized()
    local info = TB.GetHireInfo()
    local plan = TB.ComputeRaidToHire()
    local usable = TB.HireTiersUsable and TB.HireTiersUsable(60)
    local tier = usable and raidState.tier or 0
    local maxBots = raidState.size - 1
    local configured = totalConfiguredSeats()
    local capTooLow = (info.maxCompanions or 4) < plan.totalToHire

    view.size20Btn:SetActive(raidState.size == 20)
    view.size40Btn:SetActive(raidState.size == 40)
    if raidState.hiring or info.raidsEnabled == false then
        view.size20Btn:Disable(); view.size40Btn:Disable()
        local why = raidState.hiring and "A raid hire is already running." or "Raids are off on this server."
        if TB.SetDisabledReason then
            TB.SetDisabledReason(view.size20Btn, why)
            TB.SetDisabledReason(view.size40Btn, why)
        end
    else
        view.size20Btn:Enable(); view.size40Btn:Enable()
        if TB.SetDisabledReason then
            TB.SetDisabledReason(view.size20Btn, nil)
            TB.SetDisabledReason(view.size40Btn, nil)
        end
    end

    local setupLabel = "Setup: " .. raidState.setupName .. (raidState.dirty and "*" or "")
    view.setupBtn:SetText(setupLabel)
    view.tierBtn:SetText("Tier: " .. (TB.HireTierName and TB.HireTierName(tier) or "Standard"))
    if raidState.setupName == "Default 20" or raidState.setupName == "Default 40" or raidState.hiring then
        view.deleteBtn:Disable()
    else
        view.deleteBtn:Enable()
    end

    for _, role in ipairs(ROLES) do
        local col = view.cols[role]
        local roleCount = 0
        local list = raidState.rows[role]
        for _, row in ipairs(list) do roleCount = roleCount + row.count end
        col.countText:SetText(tostring(roleCount))
        for r = 1, 6 do
            local rf = col.rows[r]
            local row = list[r]
            if row then
                local cname = (TB.HIRE_CLASS_NAMES or {})[row.classId] or "?"
                local sp = TB.HireSpecs and TB.HireSpecs(row.classId)[row.specIdx]
                local ccol = (C.CLASS_COLORS or {})[row.classId] or { 1, 1, 1 }
                TB.SetColorTexture(rf.stripe, ccol[1], ccol[2], ccol[3], 1)
                rf.leftText:SetText(string.format("%dx %s %s", row.count, cname, sp and sp.short or ""))
                TB.SetTextColor(rf.leftText, ccol)
                if raidState.hiring then
                    if (row.hired or 0) >= row.count then
                        rf.rightText:SetText("OK")
                    elseif (row.hired or 0) > 0 then
                        rf.rightText:SetText(string.format("%d/%d", row.hired, row.count))
                    else
                        rf.rightText:SetText("...")
                    end
                else
                    local tag = row.raceId and RACE_BY_ID[row.raceId] and RACE_BY_ID[row.raceId].name or "any"
                    if row.gender == 0 then tag = tag .. " M"
                    elseif row.gender == 1 then tag = tag .. " F" end
                    rf.rightText:SetText(tag)
                end
                rf:Show()
            else
                rf:Hide()
            end
        end
        if raidState.hiring then col.addBtn:Disable() else col.addBtn:Enable() end
    end

    local pNames = {}
    for _, p in ipairs(plan.occupants.players) do
        table.insert(pNames, string.format("%s (%s)", p.name, ROLE_LABELS[p.role] or "DPS"))
    end
    local occText = "In raid: You (seat " .. raidState.size .. ")"
    if #pNames > 0 then
        occText = occText .. " · " .. table.concat(pNames, ", ")
    end
    if plan.occupants.bots.total > 0 then
        occText = occText .. string.format(" · +%d hired bots", plan.occupants.bots.total)
    end
    view.inRaidText:SetText(occText)

    if raidState.hiring then
        view.progressBg:Show()
        local pct = raidState.plannedCount > 0 and (raidState.hiredCount / raidState.plannedCount) or 0
        if pct > 1 then pct = 1 end
        local barW = (view.progressBg.GetWidth and view.progressBg:GetWidth()) or view.progressBg.width or 402
        view.progressFill:SetWidth(math.max(1, math.floor((barW - 2) * pct)))
        view.footerText:SetText(string.format("%d / %d hired · paid %s",
            raidState.hiredCount, raidState.plannedCount, formatMoney(raidState.paidCopper)))
        view.footerSubText:SetText(raidState.lastStatus or "Hiring...")
        view.fillBtn:Disable()
        view.hireRaidBtn:SetText("Stop")
        view.hireRaidBtn:Enable()
    else
        view.progressBg:Hide()
        local priceText
        if info.free then
            priceText = "Free"
        elseif raidState.quote and raidState.quote.reason == "" then
            priceText = raidState.quote.free and "Free" or ("Fee " .. formatMoney(raidState.quote.feeCopper))
        else
            priceText = "Fee quoted"
        end
        view.footerText:SetText(string.format("%d to hire · Seats %d / %d · %s",
            plan.totalToHire, plan.totalSeats, raidState.size, priceText))

        if info.raidsEnabled == false then
            view.footerSubText:SetText("Raids are off (TortoiseBots.Raid.Enable = 0).")
        elseif capTooLow then
            view.footerSubText:SetText(string.format(
                "Cap %d < %d needed. Admin: AiPlayerbot.HireMaxBotsPerPlayer = %d",
                info.maxCompanions or 4, plan.totalToHire, raidState.size - 1))
        elseif info.free then
            view.footerSubText:SetText("Free hiring enabled.")
        else
            view.footerSubText:SetText("Fees on · Admin: AiPlayerbot.HireFeesEnabled = 0 for free.")
        end

        if configured < maxBots then
            view.fillBtn:Enable()
            if TB.SetDisabledReason then TB.SetDisabledReason(view.fillBtn, nil) end
        else
            view.fillBtn:Disable()
            if TB.SetDisabledReason then TB.SetDisabledReason(view.fillBtn, "Every seat has a bot already.") end
        end
        view.hireRaidBtn:SetText(string.format("Hire raid (%d)", plan.totalToHire))
        if plan.totalToHire > 0 and not capTooLow and info.raidsEnabled ~= false
            and TB.HasHireCapability() and TB.HasHireRaidCapability() then
            view.hireRaidBtn:Enable()
            if TB.SetDisabledReason then TB.SetDisabledReason(view.hireRaidBtn, nil) end
        else
            view.hireRaidBtn:Disable()
            local why
            if not TB.HasHireCapability() then why = "Hire anywhere is off on this server."
            elseif not TB.HasHireRaidCapability() then why = "Raid hire is off on this server."
            elseif info.raidsEnabled == false then why = "Raids are off on this server."
            elseif capTooLow then why = "The server's companion cap is lower than the raid."
            elseif plan.totalToHire <= 0 then why = "No free seats to fill." end
            if TB.SetDisabledReason then TB.SetDisabledReason(view.hireRaidBtn, why) end
        end
    end
end
