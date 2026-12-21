-- TortoiseBotsManager/BotLoot.lua
-- Loot history tab: what every bot in the player's group (owned alts, hired
-- companions, and dungeon finder / random bots) looted or rolled in this session.
--
-- History is per character, kept in SavedVariables (newest first, at most
-- 2000 rows), and survives relogs. When the server advertises loot-log (or
-- when the Loot view opens with no rows) the addon asks for the last 24 hours
-- of rows, starting from the last synced cursor, with no duplicates. The
-- server only ever reports bots that were in the player's group at the time
-- of the event.
--
-- The server advertises "loot-log" in TBM:CAPS. No capability: no tab, no
-- sends. Every CAPS line replaces the set, so the gate is re-checked on each
-- one (a restart that drops the feature hides everything again).
--
-- Sends (byte-exact, Inventory.cpp HandleLootLog):
--   "lootlog"          -> the first page (up to 40 rows)
--   "lootlog <cursor>" -> the next page; cursors are opaque, sent back unchanged
-- Inbound:
--   TBM:LOOT_BEGIN|<n>|<nextCursor>
--   TBM:LOOT|<ts>|<bot>|<event>|<itemId>|<item>|<sourceType>|<source>|<quality>
--   TBM:LOOT_END|<nextCursor>
-- An empty nextCursor means no more pages. The cursor "expired" means the
-- piece it pointed at was pruned: drop it and start again from the top.
-- Errors ride the generic ACTION_ERR replies (Comms.lua): "expired" restarts
-- the catch-up, "no-bot" and "invalid" are reported as-is.
--
-- Row shapes (LootAction.cpp / LootRollAction.cpp / LootHistoryPolicy.h):
--   StoreLootAction: item row. <itemId> is the item id, <item> the item
--     name, <quality> numeric 0-6.
--   LootMoney: money row. <item> is the copper amount, <itemId> the corpse
--     entry, <quality> empty.
--   LootRoll: roll row. <item> is the item name, <itemId> holds
--     "vote:itemId:reason" (vote is need/greed/disenchant/pass); the reason
--     follows the second colon and may itself hold colons.
-- sourceType is corpse, chest, gathering, object or other; source its name.

local TB = TortoiseBots
local C = TB.C or {}
local COL = C.COLOR or {}

local CAP = "loot-log"
local MAX_ROWS = 2000
local QUALITY_NAMES = { "Poor", "Common", "Uncommon", "Rare", "Epic", "Legendary", "Artifact" }
local ROW_TYPES = { "all", "items", "rolls" }
local KNOWN_EVENTS = { StoreLootAction = true, LootMoney = true, LootRoll = true }

local function norm(name) return name and TB.NormalizeName(name) or nil end
local function color(name) return COL[name] or { 1, 1, 1 } end
local function trim(text) local s = TB.Trim(text or "") return s end

TB.LOOT_HISTORY_MAX = MAX_ROWS

-- ── capability gate ─────────────────────────────────────────────────────
function TB.HasLootCapability()
    return TB.HasServerCapability and TB.HasServerCapability(CAP) or false
end

-- ── store ─────────────────────────────────────────────────────────────────
-- Per character: db.loot[charKey] = { rows, cursor }. Rows are newest first.
local function charKey()
    if UnitName then
        local name = UnitName("player")
        if name and name ~= "" then return name end
    end
    return "-"
end
TB.LootCharKey = charKey

local function store(writable)
    TortoiseBotsDB = TortoiseBotsDB or {}
    local key = charKey()
    if type(TortoiseBotsDB.loot) ~= "table" then
        if not writable then return nil end
        TortoiseBotsDB.loot = {}
    end
    local perChar = TortoiseBotsDB.loot[key]
    if type(perChar) ~= "table" then
        if not writable then return nil end
        perChar = {}
        TortoiseBotsDB.loot[key] = perChar
    end
    if type(perChar.rows) ~= "table" then
        if not writable then return nil end
        perChar.rows = {}
    end
    return perChar
end

function TB.GetLootHistory()
    local perChar = store(false)
    return (perChar and perChar.rows) or {}
end

function TB.GetLootCursor()
    local perChar = store(false)
    return (perChar and perChar.cursor) or ""
end

local function setCursor(cursor)
    local perChar = store(true)
    if cursor and cursor ~= "" then
        perChar.cursor = cursor
    else
        perChar.cursor = nil
    end
end

-- A row is new when its (timestamp, bot, event, itemId, item) key was never
-- stored. Catch-up pages overlap the stored history, so every page is
-- filtered through this before it is merged.
local function rowKey(row)
    return (row.ts or "") .. "|" .. (row.bot or "") .. "|" .. (row.event or "")
        .. "|" .. tostring(row.itemId or "") .. "|" .. (row.item or "")
end

-- Merge page rows (newest first from the server) into the stored history,
-- skipping duplicates, and drop the oldest past 2000. Returns the count of
-- rows actually added. Both lists merge by timestamp: a resumed catch-up can
-- surface rows older than the stored ones (a bot that joined the party
-- since), so fresh rows slot into place instead of always landing on top.
local function mergeRows(pageRows)
    local perChar = store(true)
    local rows = perChar.rows
    local seen = {}
    for _, row in ipairs(rows) do seen[rowKey(row)] = true end
    local fresh = {}
    for _, row in ipairs(pageRows) do
        local key = rowKey(row)
        if not seen[key] then
            seen[key] = true
            table.insert(fresh, row)
        end
    end
    local merged = {}
    local i, j = 1, 1
    while i <= #fresh or j <= #rows do
        local a, b = fresh[i], rows[j]
        if b == nil or (a ~= nil and (a.ts or "") >= (b.ts or "")) then
            table.insert(merged, a)
            i = i + 1
        else
            table.insert(merged, b)
            j = j + 1
        end
    end
    while #merged > MAX_ROWS do table.remove(merged) end
    perChar.rows = merged
    return #fresh
end
TB.MergeLootRows = mergeRows

-- Wipes this character's stored history (the tab's Clear button). The cursor
-- goes too: the next catch-up starts from the top.
function TB.ClearLootHistory()
    TortoiseBotsDB = TortoiseBotsDB or {}
    if type(TortoiseBotsDB.loot) == "table" then
        TortoiseBotsDB.loot[charKey()] = nil
    end
    if TB.RefreshLootView then TB.RefreshLootView() end
end

-- ── filters ───────────────────────────────────────────────────────────────
-- filters = { bot, item, quality, source, rowType }. Empty means unfiltered;
-- rowType is all/items/rolls. Quality -1 or nil means any quality; money
-- rows have no quality and only pass when quality is unfiltered.
local filters = { bot = "", item = "", quality = -1, source = "", rowType = "all" }

function TB.GetLootFilters()
    return { bot = filters.bot, item = filters.item, quality = filters.quality,
        source = filters.source, rowType = filters.rowType }
end

function TB.SetLootFilter(key, value)
    if key == "bot" or key == "item" or key == "source" then
        filters[key] = trim(value)
    elseif key == "quality" then
        local n = tonumber(value)
        filters.quality = (n and n >= 0 and n <= 6) and math.floor(n) or -1
    elseif key == "rowType" then
        value = string.lower(trim(value))
        filters.rowType = (value == "items" or value == "rolls") and value or "all"
    else
        return false
    end
    if TB.RefreshLootView then TB.RefreshLootView() end
    return true
end

local function rowIsRoll(row)
    return row.event == "LootRoll"
end

local function rowMatches(row, f)
    if f.rowType == "items" and rowIsRoll(row) then return false end
    if f.rowType == "rolls" and not rowIsRoll(row) then return false end
    if f.bot ~= "" and not string.find(string.lower(row.bot or ""), string.lower(f.bot), 1, true) then
        return false
    end
    if f.item ~= "" and not string.find(string.lower(row.item or ""), string.lower(f.item), 1, true) then
        return false
    end
    if f.quality >= 0 and row.quality ~= f.quality then return false end
    if f.source ~= "" then
        local hay = string.lower((row.sourceType or "") .. " " .. (row.source or ""))
        if not string.find(hay, string.lower(f.source), 1, true) then return false end
    end
    return true
end

-- Newest first, filtered. Every filter combines with the others.
function TB.GetFilteredLoot()
    local out = {}
    for _, row in ipairs(TB.GetLootHistory()) do
        if rowMatches(row, filters) then table.insert(out, row) end
    end
    return out
end

-- ── parsing ───────────────────────────────────────────────────────────────
local function splitProtocol(text)
    local fields = {}
    local start = 1
    while true do
        local at = string.find(text, "|", start, true)
        if at then
            table.insert(fields, string.sub(text, start, at - 1))
            start = at + 1
        else
            table.insert(fields, string.sub(text, start))
            break
        end
    end
    return fields
end

-- One TBM:LOOT line. Returns nil for anything that is not a well-formed loot
-- row (wrong shape, unknown event, bad number): like the INV stream, a bad
-- line is dropped, never half-kept.
local function parseLootLine(msg)
    if string.sub(msg or "", 1, 9) ~= "TBM:LOOT|" then return nil end
    local fields = splitProtocol(string.sub(msg, 10))
    if #fields < 8 then return nil end
    local event = trim(fields[3])
    if not KNOWN_EVENTS[event] then return nil end
    local bot = norm(fields[2])
    if not bot or bot == "" then return nil end
    local row = { ts = trim(fields[1]), bot = bot, event = event }
    if event == "LootMoney" then
        local copper = tonumber(trim(fields[5]))
        if not copper then return nil end
        row.copper = copper
        row.item = tostring(copper)
        local entry = tonumber(trim(fields[4]))
        row.itemId = entry or trim(fields[4])
    elseif event == "LootRoll" then
        -- info2 rides in <itemId> ("vote:itemId:reason"), the item name in
        -- <item> (LootRollAction.cpp LogLootRoll).
        local _, _, vote, rest = string.find(trim(fields[4]), "^([%a]+):(.*)$")
        vote = vote and string.lower(vote) or ""
        if vote ~= "need" and vote ~= "greed" and vote ~= "disenchant" and vote ~= "pass" then
            return nil
        end
        local _, _, idText, reason = string.find(rest or "", "^(%d+):?(.*)$")
        if not idText or idText == "" then return nil end
        row.vote = vote
        row.itemId = tonumber(idText)
        row.item = trim(fields[5])
        if row.item == "" then return nil end
        row.reason = trim(reason)
        if row.reason == "" then row.reason = nil end
    else
        local id = tonumber(trim(fields[4]))
        if not id then return nil end
        row.itemId = id
        row.item = trim(fields[5])
        if row.item == "" then return nil end
        local quality = tonumber(trim(fields[8]))
        if quality and quality >= 0 and quality <= 6 then
            row.quality = math.floor(quality)
        end
    end
    row.sourceType = trim(fields[6])
    if row.sourceType == "" then row.sourceType = "other" end
    row.source = trim(fields[7])
    return row
end
TB.ParseLootLine = parseLootLine

-- Inbound router hook (Comms OnSystemMessage calls it like TB.ParseRunMessage;
-- the lootlog ACTION_ERR lines ride ParseActionMessage into TB.OnLootError).
local receiving = nil

function TB.ParseLootMessage(msg)
    if string.sub(msg or "", 1, 4) ~= "TBM:" then return false end
    local _, _, count, nextCursor = string.find(msg, "^TBM:LOOT_BEGIN|(%d+)|([^|]*)")
    if count then
        receiving = { expected = tonumber(count), rows = {}, nextCursor = nextCursor or "" }
        return true
    end
    if string.sub(msg, 1, 9) == "TBM:LOOT|" then
        local row = parseLootLine(msg)
        if receiving then
            if row then table.insert(receiving.rows, row) end
        elseif row then
            -- Pushed live as a bot loots: file it outside any catch-up page.
            mergeRows({ row })
            if TB.RefreshLootView then TB.RefreshLootView() end
        end
        return true
    end
    local _, _, endCursor = string.find(msg, "^TBM:LOOT_END|([^|]*)")
    if endCursor ~= nil then
        local batch = receiving
        receiving = nil
        if batch then
            -- A pruned piece answers the cursor "expired": drop it and start
            -- again from the top (same as the ACTION_ERR expired reply).
            if endCursor == "expired" then
                setCursor(nil)
                if TB.SetStatus then
                    TB.SetStatus("Loot history: the saved page is gone, starting over.", "warn")
                end
                if TB.RequestLootPage then TB.RequestLootPage(nil) end
            else
                local added = mergeRows(batch.rows)
                if endCursor ~= "" then
                    setCursor(endCursor)
                    if TB.RequestLootPage then TB.RequestLootPage(endCursor) end
                else
                    setCursor(nil)
                end
                if TB.SetStatus then
                    TB.SetStatus("Loot history · " .. added .. " new rows", "ok")
                end
            end
            if TB.RefreshLootView then TB.RefreshLootView() end
        end
        return true
    end
    return false
end

-- ── sends ─────────────────────────────────────────────────────────────────
-- Catch-up on login: TB.NoteLootLogin runs from the login event (Core polls
-- the roster there), from the stored cursor so only new rows come down.
function TB.RequestLootPage(cursor)
    if not TB.HasLootCapability() then return false end
    cursor = trim(cursor)
    if cursor == "" then
        return TB.SendBotCommand("lootlog")
    end
    return TB.SendBotCommand("lootlog " .. cursor)
end

local loginSynced = false

function TB.NoteLootLogin()
    if loginSynced then return false end
    if not TB.HasLootCapability() then return false end
    loginSynced = true
    return TB.RequestLootPage(TB.GetLootCursor())
end

-- The capability can arrive after PLAYER_ENTERING_WORLD (the handshake
-- answers later), so the first catch-up runs here too once loot-log is known.
function TB.NoteLootCaps()
    if TB.UpdateRaidTab then TB.UpdateRaidTab() end
    if not TB.HasLootCapability() then
        receiving = nil
        loginSynced = false
    elseif not loginSynced then
        TB.NoteLootLogin()
    end
    if TB.RefreshLootView then TB.RefreshLootView() end
end

-- Opening the Loot view with nothing stored asks for the catch-up again
-- (for example after Clear, or when the login request was missed).
function TB.NoteLootViewOpened()
    if not TB.HasLootCapability() then return false end
    if #(TB.GetLootHistory and TB.GetLootHistory() or {}) > 0 then return false end
    loginSynced = true
    return TB.RequestLootPage(TB.GetLootCursor())
end

-- ACTION_ERR routing for the lootlog intent (called from ParseActionMessage):
-- "expired" restarts the catch-up from the top, "no-bot" and "invalid" are
-- reported and stop the catch-up.
function TB.OnLootError(packet)
    if not packet or packet.intent ~= "lootlog" then return false end
    if packet.code == "expired" then
        setCursor(nil)
        TB.RequestLootPage(nil)
        receiving = nil
        return false
    end
    receiving = nil
    return false
end

-- ── tab ───────────────────────────────────────────────────────────────────
local tab

local function qualityHex(quality)
    if quality and GetItemQualityColor then
        local r, g, b, hex = GetItemQualityColor(quality)
        if hex then return hex end
        if r and g and b then
            return string.format("|cff%02x%02x%02x",
                math.floor(r * 255 + 0.5), math.floor(g * 255 + 0.5), math.floor(b * 255 + 0.5))
        end
    end
    return "|cffffffff"
end
TB.LootQualityHex = qualityHex

local function qualityName(quality)
    if quality and quality >= 0 and quality <= 6 then return QUALITY_NAMES[quality + 1] end
    return nil
end

local function timeTail(ts)
    local _, _, tail = string.find(ts or "", "(%d%d:%d%d:%d%d)%s*$")
    if tail then return tail end
    return trim(ts)
end
TB.LootTimeTail = timeTail

local function currentYmd()
    if date then
        local s = date("%Y-%m-%d")
        if s and string.find(s, "^%d%d%d%d%-%d%d%-%d%d$") then return s end
    end
    if os and os.date then return os.date("%Y-%m-%d") end
    return nil
end

local function formatTime(ts, today)
    ts = trim(ts)
    local _, _, y, m, d, hh, mm = string.find(ts, "^(%d%d%d%d)%-(%d%d)%-(%d%d)%s+(%d%d):(%d%d)")
    if y then
        today = today or currentYmd()
        if today and (y .. "-" .. m .. "-" .. d) == today then
            return hh .. ":" .. mm
        end
        return d .. "." .. m
    end
    return timeTail(ts)
end
TB.FormatLootTime = formatTime

local function formatCopper(copper)
    copper = tonumber(copper) or 0
    local g = math.floor(copper / 10000)
    local s = math.floor(math.fmod(copper, 10000) / 100)
    local c = math.fmod(copper, 100)
    local text = ""
    if g > 0 then text = text .. "|cffffd700" .. g .. "g|r " end
    if g > 0 or s > 0 then text = text .. "|cffc7c7cf" .. s .. "s|r " end
    return text .. "|cffeda55f" .. c .. "c|r"
end
TB.FormatLootMoney = formatCopper

local UNKNOWN_ICON = "Interface\\Icons\\INV_Misc_QuestionMark"
local COIN_ICON = "Interface\\Icons\\INV_Misc_Coin_02"

local RESULT_BADGE = {
    need       = { label = "NEED",   text = { 0.30, 0.95, 0.45 }, bg = { 0.18, 0.72, 0.28, 0.22 } },
    greed      = { label = "GREED",  text = { 1.00, 0.82, 0.18 }, bg = { 0.85, 0.62, 0.10, 0.22 } },
    disenchant = { label = "DE",     text = { 0.78, 0.42, 1.00 }, bg = { 0.64, 0.22, 0.92, 0.22 } },
    pass       = { label = "PASS",   text = { 0.62, 0.62, 0.62 }, bg = { 0.45, 0.45, 0.45, 0.16 } },
    looted     = { label = "LOOTED", text = { 0.55, 0.82, 1.00 }, bg = { 0.28, 0.58, 0.92, 0.18 } },
    money      = { label = "MONEY",  text = { 0.95, 0.76, 0.32 }, bg = { 0.78, 0.56, 0.14, 0.18 } },
}

local function rowBadge(row)
    if row.event == "LootMoney" then return RESULT_BADGE.money end
    if row.event == "LootRoll" then return RESULT_BADGE[row.vote] or RESULT_BADGE.pass end
    return RESULT_BADGE.looted
end
TB.LootRowBadge = rowBadge

local function rowSourceReason(row)
    if row.event == "LootRoll" and row.reason and row.reason ~= "" then
        return row.reason
    end
    local source = row.source or ""
    if source ~= "" then
        return (row.sourceType or "other") .. ": " .. source
    elseif row.sourceType and row.sourceType ~= "other" then
        return row.sourceType
    end
    return ""
end
TB.LootRowSourceReason = rowSourceReason

-- Column label for a roll reason; the tooltip keeps the full sentence.
local REASON_TAGS = {
    { "ordered by", "Ordered" },
    { "stepped down", "Gave way" },
    { "future upgrade", "Future" },
    { "upgrade", "Upgrade" },
    { "replacement", "Upgrade" },
    { "until i can find", "Upgrade" },
    { "profession", "Profession" },
    { "vendor", "Vendor" },
    { "repost on ah", "AH" },
    { "quest", "Quest" },
    { "ammo", "Ammo" },
    { "when i need it", "Consumable" },
    { "disenchant", "Disenchant" },
    { "enough", "Enough" },
    { "loot is off", "Loot off" },
    { "can not be looted", "No right" },
    { "takes no rolls", "No rolls" },
    { "told to get", "Requested" },
    { "can use it", "Usable" },
}

local function rowShortReason(row)
    if row.event ~= "LootRoll" or not row.reason or row.reason == "" then
        return ""
    end
    local lower = string.lower(row.reason)
    for _, tag in ipairs(REASON_TAGS) do
        if string.find(lower, tag[1], 1, true) then return tag[2] end
    end
    return row.reason
end
TB.LootRowShortReason = rowShortReason

local function truncate(text, maxLen)
    text = text or ""
    if string.len(text) <= maxLen then return text end
    return string.sub(text, 1, maxLen - 1) .. "…"
end

local function botClassId(name)
    if not name or name == "" then return nil end
    local entry = (TB.GetRosterEntry and TB.GetRosterEntry(name))
        or (TB.GetClaimedEntry and TB.GetClaimedEntry(name))
    if entry and entry.classId and entry.classId > 0 then return entry.classId end
    local st = TB.GetBotState and TB.GetBotState(name)
    if st then
        if st.classId and st.classId > 0 then return st.classId end
        local cls = st.class or st.className
        if cls and C.CLASS_NAME_TO_ID and C.CLASS_NAME_TO_ID[cls] then
            return C.CLASS_NAME_TO_ID[cls]
        end
    end
    if TB.FindGroupUnit and UnitClass then
        local unit = TB.FindGroupUnit(name)
        if unit then
            local className, classFileName = UnitClass(unit)
            local ids = C.CLASS_NAME_TO_ID or {}
            local id = (classFileName and ids[classFileName]) or (className and ids[className])
            if id then return id end
        end
    end
    return nil
end

local VOTE_LABEL = { need = "Need", greed = "Greed", disenchant = "Disenchant", pass = "Pass" }
local VOTE_COLOR = { need = "|cff00ff00", greed = "|cffffd200", disenchant = "|cffa335ee", pass = "|cff9d9d9d" }

-- Plain summary string (kept for tests/diagnostics).
local function rowText(row)
    local parts = {}
    table.insert(parts, formatTime(row.ts))
    table.insert(parts, row.bot or "?")
    if row.event == "LootMoney" then
        table.insert(parts, formatCopper(row.copper))
    else
        table.insert(parts, qualityHex(row.quality) .. "[" .. (row.item or ("item #" .. tostring(row.itemId or "?"))) .. "]|r")
        if rowIsRoll(row) then
            local vote = VOTE_LABEL[row.vote] or row.vote or "?"
            local voteText = (VOTE_COLOR[row.vote] or "") .. vote .. "|r"
            if row.reason then voteText = voteText .. " (" .. row.reason .. ")" end
            table.insert(parts, voteText)
        end
    end
    local src = rowSourceReason(row)
    if src ~= "" then table.insert(parts, src) end
    return table.concat(parts, " · ")
end
TB.LootRowText = rowText

local LOOT_ROW_H = 20
local LOOT_ROW_N = 16

local COLS = {
    time   = { x = 4,   w = 32,  label = "Time",   justify = "LEFT" },
    bot    = { x = 40,  w = 64,  label = "Bot",    justify = "LEFT" },
    item   = { x = 108, w = 140, label = "Item",   justify = "LEFT" },
    result = { x = 252, w = 52,  label = "Result", justify = "CENTER" },
    reason = { x = 308, w = 54,  label = "Reason", justify = "LEFT" },
    source = { x = 364, w = 124, label = "Source", justify = "LEFT" },
}

function TB.CreateLootTab(parent)
    tab = CreateFrame("Frame", nil, parent, BackdropTemplateMixin and "BackdropTemplate" or nil)
    tab:SetPoint("TOPLEFT", parent, "TOPLEFT", 0, 0)
    local tw = (TB.UI and TB.UI.Grid and TB.UI.Grid.CONTENT_W) or 516
    local th = (TB.UI and TB.UI.Grid and TB.UI.Grid.CONTENT_H) or 434
    tab:SetWidth(tw); tab:SetHeight(th)

    if TB.UI and TB.UI.CreateHeading then
        TB.UI.CreateHeading(tab, "Loot history", "What the bots in your group looted or rolled")
    end

    local clearBtn = TB.StyleButton(CreateFrame("Button", nil, tab, "UIPanelButtonTemplate"), "mode")
    clearBtn:SetWidth(60); clearBtn:SetHeight(20)
    clearBtn:SetPoint("TOPRIGHT", tab, "TOPRIGHT", 0, 2)
    clearBtn:SetText("Clear")
    if TB.UI and TB.UI.SetTooltip then
        TB.UI.SetTooltip(clearBtn, "Wipe this character's stored loot history")
    end
    clearBtn:SetScript("OnClick", function(self, button)
        if TB.ClearLootHistory then TB.ClearLootHistory() end
        if TB.RefreshLootView then TB.RefreshLootView() end
        if TB.SetStatus then TB.SetStatus("Loot history cleared.", "ok") end
    end)
    tab.clearButton = clearBtn

    -- Filter row: bot, item, source searches plus the quality and row-type
    -- steppers. Every filter combines with the others.
    local function searchBox(name, x, width, key, tip, hint)
        local box = CreateFrame("EditBox", name, tab, "InputBoxTemplate")
        box:SetWidth(width); box:SetHeight(22)
        box:SetPoint("TOPLEFT", tab, "TOPLEFT", x, -38)
        box:SetAutoFocus(false)
        box:SetScript("OnEscapePressed", function(self) self:ClearFocus() end)
        box:SetScript("OnEnterPressed", function(self) self:ClearFocus() end)
        box:SetScript("OnTextChanged", function(self, userInput)
            if TB.SetLootFilter then TB.SetLootFilter(key, self:GetText()) end
        end)
        if tip and TB.UI and TB.UI.SetTooltip then TB.UI.SetTooltip(box, tip) end
        if TB.StyleEditBox then TB.StyleEditBox(box, hint) end
        return box
    end
    tab.botSearch = searchBox("TortoiseBotsManagerLootBotSearch", 0, 88, "bot", "Show only this bot", "Bot")
    tab.itemSearch = searchBox("TortoiseBotsManagerLootItemSearch", 92, 122, "item", "Show only items with this name", "Item")
    tab.sourceSearch = searchBox("TortoiseBotsManagerLootSourceSearch", 218, 90, "source", "Show only this source", "Source")

    local function stepperLabel(x, width, text)
        local fs = tab:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
        fs:SetPoint("TOPLEFT", tab, "TOPLEFT", x, -25)
        fs:SetWidth(width); fs:SetJustifyH("CENTER")
        fs:SetText(text)
        TB.SetTextColor(fs, color("muted"))
        return fs
    end
    tab.qualityLabel = stepperLabel(314, 108, "Quality")
    tab.typeLabel = stepperLabel(428, 88, "Type")

    local function stepper(x, width, label, set, tip)
        local row = CreateFrame("Frame", nil, tab, BackdropTemplateMixin and "BackdropTemplate" or nil)
        row:SetWidth(width); row:SetHeight(20)
        row:SetPoint("TOPLEFT", tab, "TOPLEFT", x, -39)
        row:EnableMouse(true)
        local minus = TB.StyleButton(CreateFrame("Button", nil, row, "UIPanelButtonTemplate"), "mode")
        minus:SetWidth(20); minus:SetHeight(20)
        minus:SetPoint("LEFT", row, "LEFT", 0, 0)
        minus:SetText("-")
        local text = row:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
        text:SetPoint("LEFT", minus, "RIGHT", 2, 0)
        text:SetWidth(width - 44)
        text:SetJustifyH("CENTER")
        local plus = TB.StyleButton(CreateFrame("Button", nil, row, "UIPanelButtonTemplate"), "mode")
        plus:SetWidth(20); plus:SetHeight(20)
        plus:SetPoint("RIGHT", row, "RIGHT", 0, 0)
        plus:SetText("+")
        local function paint() text:SetText(label() or "") end
        minus:SetScript("OnClick", function(self, button) set(-1); paint() end)
        plus:SetScript("OnClick", function(self, button) set(1); paint() end)
        if tip and TB.UI and TB.UI.SetTooltip then TB.UI.SetTooltip(row, tip) end
        row.label = text
        row.paint = paint
        row.minus = minus
        row.plus = plus
        paint()
        return row
    end
    tab.qualityStep = stepper(314, 108, function()
        local q = TB.GetLootFilters and TB.GetLootFilters().quality or -1
        if q < 0 then return "Any" end
        return qualityName(q) or "Any"
    end, function(dir)
        local q = (TB.GetLootFilters and TB.GetLootFilters().quality) or -1
        q = q + dir
        if q < -1 then q = 6 end
        if q > 6 then q = -1 end
        if TB.SetLootFilter then TB.SetLootFilter("quality", q) end
    end, "Item quality")
    tab.typeStep = stepper(428, 88, function()
        local t = (TB.GetLootFilters and TB.GetLootFilters().rowType) or "all"
        if t == "items" then return "Items" end
        if t == "rolls" then return "Rolls" end
        return "All"
    end, function(dir)
        local t = (TB.GetLootFilters and TB.GetLootFilters().rowType) or "all"
        local idx = 1
        for i, name in ipairs(ROW_TYPES) do if name == t then idx = i end end
        idx = idx + dir
        if idx < 1 then idx = #ROW_TYPES end
        if idx > #ROW_TYPES then idx = 1 end
        if TB.SetLootFilter then TB.SetLootFilter("rowType", ROW_TYPES[idx]) end
    end, "Row type: items, rolls, or all")

    local rowW = tw - 24
    tab.fullW = tw
    tab.rowW = rowW
    local header = CreateFrame("Frame", nil, tab, BackdropTemplateMixin and "BackdropTemplate" or nil)
    header:SetWidth(rowW)
    header:SetHeight(16)
    header:SetPoint("TOPLEFT", tab, "TOPLEFT", 0, -64)
    local hbg = header:CreateTexture(nil, "BACKGROUND")
    hbg:SetAllPoints(header)
    TB.SetColorTexture(hbg, 1, 1, 1, 0.05)
    local hline = header:CreateTexture(nil, "BORDER")
    hline:SetHeight(1)
    hline:SetPoint("BOTTOMLEFT", header, "BOTTOMLEFT", 0, 0)
    hline:SetPoint("BOTTOMRIGHT", header, "BOTTOMRIGHT", 0, 0)
    TB.SetColorTexture(hline, 1, 1, 1, 0.08)
    for _, key in ipairs({ "time", "bot", "item", "result", "reason", "source" }) do
        local col = COLS[key]
        local hfs = header:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
        hfs:SetPoint("LEFT", header, "LEFT", col.x, 0)
        hfs:SetWidth(col.w)
        hfs:SetJustifyH(col.justify)
        hfs:SetText(col.label)
        TB.SetTextColor(hfs, color("muted"))
    end
    tab.headerRow = header

    local scroll = CreateFrame("ScrollFrame", "TortoiseBotsManagerLootScroll", tab, "FauxScrollFrameTemplate")
    scroll:SetPoint("TOPLEFT", tab, "TOPLEFT", 0, -82)
    scroll:SetWidth(rowW)
    scroll:SetHeight(LOOT_ROW_N * LOOT_ROW_H + 4)
    scroll:SetScript("OnVerticalScroll", function(self, offset)
        FauxScrollFrame_OnVerticalScroll(self, offset, LOOT_ROW_H, TB.RefreshLootView)
    end)
    TB.lootScroll = scroll

    local rows = {}
    for i = 1, LOOT_ROW_N do
        local row = CreateFrame("Frame", nil, tab, BackdropTemplateMixin and "BackdropTemplate" or nil)
        row:SetWidth(rowW)
        row:SetHeight(LOOT_ROW_H)
        row:SetPoint("TOPLEFT", scroll, "TOPLEFT", 0, -(i - 1) * LOOT_ROW_H)
        if TB.UI and TB.UI.StripeRow then TB.UI.StripeRow(row, i) end

        local hl = row:CreateTexture(nil, "HIGHLIGHT")
        hl:SetAllPoints(row)
        TB.SetColorTexture(hl, 1, 1, 1, 0.06)

        local function colText(col, font)
            local fs = row:CreateFontString(nil, "OVERLAY", font or "GameFontHighlightSmall")
            fs:SetPoint("LEFT", row, "LEFT", col.x, 0)
            fs:SetWidth(col.w)
            fs:SetHeight(14)
            fs:SetJustifyH(col.justify)
            return fs
        end

        row.timeText = colText(COLS.time, "GameFontHighlightSmall")
        TB.SetTextColor(row.timeText, color("muted"))

        row.botText = colText(COLS.bot, "GameFontHighlightSmall")

        local icon = row:CreateTexture(nil, "ARTWORK")
        icon:SetWidth(14)
        icon:SetHeight(14)
        icon:SetPoint("LEFT", row, "LEFT", COLS.item.x, 0)
        row.itemIcon = icon

        local itemText = row:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
        itemText:SetPoint("LEFT", icon, "RIGHT", 4, 0)
        itemText:SetWidth(COLS.item.w - 18)
        itemText:SetHeight(14)
        itemText:SetJustifyH("LEFT")
        row.itemText = itemText

        local badge = CreateFrame("Frame", nil, row, BackdropTemplateMixin and "BackdropTemplate" or nil)
        badge:SetWidth(COLS.result.w)
        badge:SetHeight(14)
        badge:SetPoint("LEFT", row, "LEFT", COLS.result.x, 0)
        local badgeBg = badge:CreateTexture(nil, "BACKGROUND")
        badgeBg:SetAllPoints(badge)
        local resultText = badge:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
        resultText:SetAllPoints(badge)
        resultText:SetJustifyH("CENTER")
        row.badge = badge
        row.badgeBg = badgeBg
        row.resultText = resultText

        row.sourceText = colText(COLS.source, "GameFontHighlightSmall")
        TB.SetTextColor(row.sourceText, color("muted"))
        row.reasonText = colText(COLS.reason, "GameFontHighlightSmall")

        row:EnableMouse(true)
        row:SetScript("OnEnter", function(self, motion)
            local entry = row.entry
            if not entry then return end
            local src = rowSourceReason(entry)
            if entry.event == "LootMoney" then
                GameTooltip:SetOwner(row, "ANCHOR_RIGHT")
                GameTooltip:SetText(formatCopper(entry.copper))
                if src ~= "" then GameTooltip:AddLine(src, 0.85, 0.85, 0.85, true) end
                if entry.ts and entry.ts ~= "" then GameTooltip:AddLine(entry.ts, 0.62, 0.60, 0.56) end
                GameTooltip:Show()
                return
            end
            if (entry.event ~= "StoreLootAction" and entry.event ~= "LootRoll") or not tonumber(entry.itemId) then return end
            GameTooltip:SetOwner(row, "ANCHOR_RIGHT")
            GameTooltip:SetHyperlink("item:" .. tostring(math.floor(tonumber(entry.itemId))) .. ":0:0:0")
            if entry.event == "LootRoll" and entry.reason then
                GameTooltip:AddLine(entry.reason, 1, 1, 1, true)
                if entry.source and entry.source ~= "" then
                    GameTooltip:AddLine((entry.sourceType or "other") .. ": " .. entry.source, 0.70, 0.70, 0.70, true)
                end
            elseif src ~= "" then
                GameTooltip:AddLine(src, 0.85, 0.85, 0.85, true)
            end
            if entry.ts and entry.ts ~= "" then GameTooltip:AddLine(entry.ts, 0.62, 0.60, 0.56) end
            GameTooltip:Show()
        end)
        row:SetScript("OnLeave", function(self) GameTooltip:Hide() end)
        table.insert(rows, row)
    end
    TB.lootRows = rows

    local empty = tab:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
    empty:SetPoint("CENTER", scroll, "CENTER", 0, 0)
    empty:SetWidth(tw - 40)
    empty:SetJustifyH("CENTER")
    empty:SetText("|cff888888No loot yet. Your group bots' loot and rolls land here.|r")
    TB.SetTextColor(empty, color("muted"))
    tab.emptyMsg = empty

    tab:Hide()
    return tab
end

function TB.RefreshLootView()
    if not TB.lootScroll or not TB.lootRows then return end
    local list = TB.GetFilteredLoot and TB.GetFilteredLoot() or {}
    local total = #list
    if tab and tab.fullW and tab.rowW then
        local w = total <= LOOT_ROW_N and tab.fullW or tab.rowW
        if tab.currentRowW ~= w then
            tab.currentRowW = w
            if tab.headerRow then tab.headerRow:SetWidth(w) end
            TB.lootScroll:SetWidth(w)
            for _, row in ipairs(TB.lootRows) do row:SetWidth(w) end
        end
    end
    FauxScrollFrame_Update(TB.lootScroll, total, LOOT_ROW_N, LOOT_ROW_H)
    local offset = (FauxScrollFrame_GetOffset and FauxScrollFrame_GetOffset(TB.lootScroll)) or 0
    for i = 1, LOOT_ROW_N do
        local row = TB.lootRows[i]
        local entry = list[offset + i]
        if entry then
            row.entry = entry
            row.timeText:SetText(formatTime(entry.ts))

            local classId = botClassId(entry.bot)
            local botCol = (classId and C.CLASS_COLORS and C.CLASS_COLORS[classId]) or color("text")
            TB.SetTextColor(row.botText, botCol)
            row.botText:SetText(truncate(entry.bot or "?", 11))

            if entry.event == "LootMoney" then
                row.itemIcon:SetTexture(COIN_ICON)
                row.itemIcon:SetTexCoord(0.08, 0.92, 0.08, 0.92)
                row.itemText:SetText(formatCopper(entry.copper))
            else
                local id = tonumber(entry.itemId)
                local itemQuality, texture
                if id and GetItemInfo then
                    local _, _, q, _, _, _, _, _, _, tex = GetItemInfo(id)
                    itemQuality, texture = q, tex
                end
                row.itemIcon:SetTexture(texture or UNKNOWN_ICON)
                row.itemIcon:SetTexCoord(0.08, 0.92, 0.08, 0.92)
                local q = entry.quality or itemQuality
                local name = entry.item or ("item #" .. tostring(entry.itemId or "?"))
                row.itemText:SetText(qualityHex(q) .. truncate(name, 22) .. "|r")
            end

            local badge = rowBadge(entry)
            TB.SetColorTexture(row.badgeBg, badge.bg[1], badge.bg[2], badge.bg[3], badge.bg[4])
            row.resultText:SetText(badge.label)
            TB.SetTextColor(row.resultText, badge.text)

            row.sourceText:SetText(truncate(entry.source or "", 21))
            row.reasonText:SetText(truncate(rowShortReason(entry), 10))
            row:Show()
        else
            row.entry = nil
            row:Hide()
        end
    end
    if tab and tab.emptyMsg then
        if total == 0 then
            local rawCount = TB.GetLootHistory and #(TB.GetLootHistory()) or 0
            if rawCount > 0 then
                tab.emptyMsg:SetText("|cff888888No loot matches your filters.|r")
            else
                tab.emptyMsg:SetText("|cff888888No loot yet. Your group bots' loot and rolls land here.|r")
            end
            tab.emptyMsg:Show()
        else
            tab.emptyMsg:Hide()
        end
    end
    if tab then
        if tab.qualityStep and tab.qualityStep.paint then tab.qualityStep.paint() end
        if tab.typeStep and tab.typeStep.paint then tab.typeStep.paint() end
    end
end
