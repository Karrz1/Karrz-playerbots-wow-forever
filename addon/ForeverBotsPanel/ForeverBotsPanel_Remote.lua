--[[
ForeverBots Panel: the remote management's requests (ForeverBots Remote, server module PlayerbotV2 Session/AddonRemote*,
RemoteCamp, RemoteSupply, RemotePrep). The wire format is the server's (see its headers); this file only asks, gathers the
pages of a long answer and turns the records into tables. The pages that show them are ForeverBotsPanel_Inventory.lua and
ForeverBotsPanel_Camp.lua.

Every action carries a token: the server does one token once, so a resent click never runs twice. A long answer comes in
pages (<page>|<pages>); FetchPaged asks for them one after the other, a little apart (the server lets two requests a second
through per account).
]]

local ADDON, ns = ...
local R = {}
ns.Remote = R

local function T(s) return ns.T and ns.T(s) or s end
local function After(sec, fn) if C_Timer and C_Timer.After then C_Timer.After(sec, fn) else fn() end end

-- the answers the server sends for these requests (anything else under PBC is not taken by Net)
for _, m in ipairs({ "INV_RESP", "INV_ACT_RESP", "EQUIP_RESP", "EQUIP_CMP_RESP", "PROF_RESP", "MAT_RESP", "CRAFT_PLAN_RESP",
                     "CRAFT_ORDER_RESP", "CAMP_RESP", "CAMP_ACT_RESP", "SUPPLY_RESP", "SUPPLY_RUN_RESP", "SUPPLY_CANCEL_RESP",
                     "PREP_RESP", "PREP_RUN_RESP", "PREP_CANCEL_RESP" }) do
    ns.Net.ANSWERS[m] = true
end

R.MAX_PAGES = 20         -- never more pages than this for one answer
R.PAGE_GAP = 0.6         -- seconds between the pages of one answer

---------------------------------------------------------------------------------------------------- answers
-- RemoteInventoryRules.h Answer: the first field of every *_ACT_RESP and the state of a refused request
R.ANSWER = {
    ok = "Done.",
    dup = "Already done (the same request came twice).",
    busy = "Too many requests: wait a moment.",
    off = "The server has the remote management turned off.",
    auth = "That is not one of your bots.",
    offline = "The bot is not logged in as a bot.",
    bad = "The server did not understand the request.",
    changed = "The item has moved or changed: the view is refreshed.",
    state = "The bot is busy (combat, dead, on a flight, trading or casting).",
    banker = "The bank needs a banker next to the bot.",
    refused = "The game refused it (no room, wrong slot, cannot use it ...).",
    bound = "Soulbound or quest item: it cannot be traded.",
    far = "Too far away for a trade.",
    target = "The other bot must be online and in your group.",
    timeout = "No answer from the server.",
}
function R.AnswerText(code, detail)
    local key = R.ANSWER[code or ""]
    local text = key and T(key) or (T("The server answered: %s")):format(tostring(code))
    if code == "far" and detail and detail ~= "" then text = text .. " (" .. T("%d yd"):format(tonumber(detail) or 0) .. ")" end
    return text
end
function R.IsOk(code) return code == "ok" end

---------------------------------------------------------------------------------------------------- tokens
local tokenN = 0
function R.Token()
    tokenN = tokenN + 1
    local now = GetServerTime and GetServerTime() or (time and time()) or 0
    return string.format("%x%x", now % 0x1000000, tokenN)
end

---------------------------------------------------------------------------------------------------- pages
-- FetchPaged(mtype, makeFields(page), layout, cb): layout = { stateAt, ok = { [state] = true }, pageAt, after }.
-- The answer is <head fields ... (the state among them)>|<page>|<pages>|<`after` fields>|<records>.
-- cb({ head, after, recs, pages }) or cb(nil, reason, fields) for a refusal / no answer.
function R.FetchPaged(mtype, makeFields, layout, cb)
    local recs, head, after = {}, nil, nil
    local function ask(page)
        ns.Net.Request(mtype, makeFields(page), function(f, why)
            if not f then return cb(nil, why or "timeout") end
            local state = layout.stateAt and f[layout.stateAt]
            if layout.ok and not layout.ok[state or ""] then return cb(nil, state or "bad", f) end
            local pg, pages = tonumber(f[layout.pageAt]), tonumber(f[layout.pageAt + 1])
            if not (pg and pages) then return cb(nil, "bad", f) end
            local nAfter = layout.after or 0
            if not head then
                head, after = {}, {}
                for i = 1, layout.pageAt - 1 do head[i] = f[i] end
                for i = 1, nAfter do after[i] = f[layout.pageAt + 1 + i] end
            end
            for i = layout.pageAt + 2 + nAfter, #f do
                if f[i] ~= "" then recs[#recs + 1] = f[i] end
            end
            if pg < pages and pg < R.MAX_PAGES then
                After(R.PAGE_GAP, function() ask(pg + 1) end)
            else
                cb({ head = head, after = after, recs = recs, pages = pages })
            end
        end)
    end
    ask(1)
end

local function Split(rec) return { strsplit(",", rec) } end
R.Split = Split
local function N(v) return tonumber(v) end

---------------------------------------------------------------------------------------------------- inventory (phase 2)
-- Wire containers: 0 backpack, 1-4 bags, 100 worn, 200 bank, 201-208 bank bags, 300 key ring.
R.WORN, R.BANK, R.BANK_LAST, R.KEYRING = 100, 200, 208, 300
R.AREA_BAGS, R.AREA_BANK, R.AREA_KEYS = 1, 2, 4

-- INV_REQ <bot>|<areas>|<page>  ->  { bot, state = live|saved, copper, free, alt, containers = { [c] = {entry, slots, free} },
--                                     items = { {container, slot, guid, entry, count, quality, ilvl, ench, bonus, dur, flags} } }
function R.Inventory(bot, areas, cb)
    R.FetchPaged("INV_REQ", function(page) return { tostring(bot), tostring(areas), tostring(page) } end,
        { stateAt = 2, ok = { live = true, saved = true }, pageAt = 3, after = 3 },
        function(res, why)
            if not res then return cb(nil, why) end
            local inv = { bot = N(res.head[1]), state = res.head[2], copper = N(res.after[1]) or 0, free = N(res.after[2]) or 0,
                          alt = res.after[3] == "1", containers = {}, items = {} }
            for _, rec in ipairs(res.recs) do
                local f = Split(rec)
                if f[1] == "C" then
                    local c = N(f[2])
                    if c then inv.containers[c] = { entry = N(f[3]) or 0, slots = N(f[4]) or 0, free = N(f[5]) or 0 } end
                elseif f[1] == "I" then
                    local it = { container = N(f[2]), slot = N(f[3]), guid = f[4], entry = N(f[5]), count = N(f[6]) or 1,
                                 quality = N(f[7]) or 1, ilvl = N(f[8]), ench = N(f[9]) or 0, bonus = (f[10] or ""):gsub(":", ","),
                                 dur = N(f[11]), flags = N(f[12]) or 0 }
                    it.bound = it.flags % 2 == 1
                    it.tradable = math.floor(it.flags / 2) % 2 == 1
                    if it.container and it.slot and it.entry then inv.items[#inv.items + 1] = it end
                end
            end
            cb(inv)
        end)
end

-- INV_ACT <bot>|<token>|<op>|<item guid>|<container>|<slot>|<count>|<args...>  ->  cb(answer, detail)
function R.Act(bot, op, item, args, cb)
    local fields = { tostring(bot), R.Token(), op, tostring(item.guid), tostring(item.container), tostring(item.slot),
                     tostring(item.count or 1) }
    for _, a in ipairs(args or {}) do fields[#fields + 1] = tostring(a) end
    ns.Net.Request("INV_ACT", fields, function(f, why)
        if not f then return cb and cb("timeout", why) end
        if cb then cb(f[3], f[4]) end
    end)
end

---------------------------------------------------------------------------------------------------- equipment (phase 3)
-- EQUIP_CMP <bot>|<holder (0 = you)>|<item guid>  ->  cb({ verdict, slot, wornEntry, wornIlvl, candIlvl, wornScore, candScore, reason })
function R.Compare(bot, holder, guid, cb)
    ns.Net.Request("EQUIP_CMP", { tostring(bot), tostring(holder or 0), tostring(guid) }, function(f, why)
        if not f then return cb(nil, why or "timeout") end
        local verdict = f[3]
        if not (verdict == "upgrade" or verdict == "side" or verdict == "down" or verdict == "later" or verdict == "unusable") then
            return cb(nil, verdict or "bad")
        end
        cb({ item = f[2], verdict = verdict, slot = N(f[4]), wornEntry = N(f[5]), wornIlvl = N(f[6]), candIlvl = N(f[7]),
             wornScore = N(f[8]), candScore = N(f[9]), reason = f[10] or "" })
    end)
end

-- EQUIP_REQ <page>  ->  { bots = { {bot, name, class, level, avg, minDur, alt, worn = { [slot] = {guid, entry, ilvl, quality, ench, dur} }} } }
function R.Equipment(cb)
    R.FetchPaged("EQUIP_REQ", function(page) return { tostring(page) } end,
        { stateAt = 1, ok = { ok = true }, pageAt = 2, after = 0 },
        function(res, why)
            if not res then return cb(nil, why) end
            local out, byId = { bots = {} }, {}
            for _, rec in ipairs(res.recs) do
                local f = Split(rec)
                if f[1] == "B" then
                    local b = { bot = N(f[2]), name = f[3], class = R.ClassToken(f[4]), level = N(f[5]) or 0, avg = N(f[6]) or 0,
                                minDur = N(f[7]) or 100, alt = f[8] == "1", worn = {} }
                    out.bots[#out.bots + 1] = b
                    byId[b.bot or 0] = b
                    if b.bot and b.name then R.names[b.bot] = b.name end
                elseif f[1] == "E" then
                    local b = byId[N(f[2]) or 0]
                    local slot = N(f[3])
                    if b and slot then
                        b.worn[slot] = { guid = f[4], entry = N(f[5]), ilvl = N(f[6]) or 0, quality = N(f[7]) or 1,
                                         ench = N(f[8]) or 0, dur = N(f[9]) or 100 }
                    end
                end
            end
            cb(out)
        end)
end

-- The server sends the class as its number (ChrClasses id); the window's helpers take the token, as the roster sends it.
local CLASS_TOKEN = { "WARRIOR", "PALADIN", "HUNTER", "ROGUE", "PRIEST", "DEATHKNIGHT", "SHAMAN", "MAGE", "WARLOCK", "MONK",
                      "DRUID", "DEMONHUNTER", "EVOKER" }
-- Bot names by id: the camp records carry only ids. Filled by every answer that names a bot; then the roster.
R.names = {}
function R.BotName(id)
    if not id then return "?" end
    if R.names[id] then return R.names[id] end
    for _, b in ipairs(ns.Manager and ns.Manager.bots or {}) do if b.id == id then return b.name end end
    return "#" .. tostring(id)
end

function R.ClassToken(v)
    local n = N(v)
    if n then return CLASS_TOKEN[n] end
    return v
end

---------------------------------------------------------------------------------------------------- professions (phase 4)
-- PROF_REQ <bot (0 = all online)>|<page>  ->  { bots = { {bot, name, class, level, alt, profs = { {skill, value, max} }} },
--   recipes = { {spell, skill, item, yield, color, casts, reagents = { {item, per, carried} }, tools = { {kind, id, has} },
--   focus, binds} } }   (recipes only for one bot)
function R.Professions(bot, cb)
    R.FetchPaged("PROF_REQ", function(page) return { tostring(bot or 0), tostring(page) } end,
        { stateAt = 1, ok = { ok = true }, pageAt = 3, after = 0 },
        function(res, why)
            if not res then return cb(nil, why) end
            local out, byId = { bot = N(res.head[2]) or 0, bots = {}, recipes = {} }, {}
            for _, rec in ipairs(res.recs) do
                local f = Split(rec)
                if f[1] == "B" then
                    local b = { bot = N(f[2]), name = f[3], class = R.ClassToken(f[4]), level = N(f[5]) or 0, alt = f[6] == "1", profs = {} }
                    if b.bot then out.bots[#out.bots + 1] = b; byId[b.bot] = b; R.names[b.bot] = b.name end
                elseif f[1] == "P" then
                    local b = byId[N(f[2]) or 0]
                    if b then b.profs[#b.profs + 1] = { skill = N(f[3]) or 0, value = N(f[4]) or 0, max = N(f[5]) or 0 } end
                elseif f[1] == "R" then
                    local r = { spell = N(f[2]), skill = N(f[3]) or 0, item = N(f[4]), yield = N(f[5]) or 1, color = N(f[6]) or 0,
                                casts = N(f[7]) or 0, reagents = {}, tools = {}, focus = N(f[10]) or 0, binds = f[11] == "1" }
                    for part in (f[8] or ""):gmatch("[^;]+") do
                        local item, per, carried = part:match("^(%d+):(%d+):(%d+)$")
                        if item then r.reagents[#r.reagents + 1] = { item = N(item), per = N(per), carried = N(carried) } end
                    end
                    for part in (f[9] or ""):gmatch("[^;]+") do
                        local kind, id, has = part:match("^([ic])(%d+):(%d)$")
                        if kind then r.tools[#r.tools + 1] = { kind = kind, id = N(id), has = has == "1" } end
                    end
                    if r.spell and r.item then out.recipes[#out.recipes + 1] = r end
                end
            end
            cb(out)
        end)
end

-- MAT_FIND <entry>|<wanted>  ->  cb({ entry, wanted, unmet, holders = { {bot, bags, bank, give} }, takes = { {bot, count} } })
function R.MatFind(entry, wanted, cb)
    ns.Net.Request("MAT_FIND", { tostring(entry), tostring(wanted or 0) }, function(f, why)
        if not f then return cb(nil, why or "timeout") end
        if f[2] ~= "ok" then return cb(nil, f[2] or "bad") end
        local out = { entry = N(f[1]), wanted = N(f[3]) or 0, unmet = N(f[4]) or 0, holders = {}, takes = {} }
        for i = 5, #f do
            local r = Split(f[i])
            if r[1] == "H" then
                out.holders[#out.holders + 1] = { bot = N(r[2]), bags = N(r[3]) or 0, bank = N(r[4]) or 0, give = N(r[5]) or 0 }
            elseif r[1] == "A" then
                out.takes[#out.takes + 1] = { bot = N(r[2]), count = N(r[3]) or 0 }
            end
        end
        cb(out)
    end)
end

-- CRAFT_PLAN <bot>|<page>|<item>:<count>|... (up to 8)  ->  cb({ crafts = { {item, spell, count, casts, yield, toolsOk} },
--   norecipe = { item, ... }, mats = { {item, need, have, missing, unmet, takes = { {bot, count} }} } })
R.PLAN_MAX = 8
function R.CraftPlan(bot, items, cb)
    R.FetchPaged("CRAFT_PLAN", function(page)
            local fields = { tostring(bot), tostring(page) }
            for i, it in ipairs(items) do
                if i > R.PLAN_MAX then break end
                fields[#fields + 1] = tostring(it.item) .. ":" .. tostring(it.count or 1)
            end
            return fields
        end,
        { stateAt = 2, ok = { ok = true }, pageAt = 3, after = 0 },
        function(res, why)
            if not res then return cb(nil, why) end
            local out, byItem = { crafts = {}, norecipe = {}, mats = {} }, {}
            for _, rec in ipairs(res.recs) do
                local f = Split(rec)
                if f[1] == "R" then
                    out.crafts[#out.crafts + 1] = { item = N(f[2]), spell = N(f[3]), count = N(f[4]) or 1, casts = N(f[5]) or 1,
                                                    yield = N(f[6]) or 1, toolsOk = f[7] == "1" }
                elseif f[1] == "X" then
                    out.norecipe[#out.norecipe + 1] = N(f[2])
                elseif f[1] == "M" then
                    local m = { item = N(f[2]), need = N(f[3]) or 0, have = N(f[4]) or 0, missing = N(f[5]) or 0, unmet = N(f[6]) or 0,
                                takes = {} }
                    out.mats[#out.mats + 1] = m
                    byItem[m.item or 0] = m
                elseif f[1] == "A" then
                    local m = byItem[N(f[2]) or 0]
                    if m then m.takes[#m.takes + 1] = { bot = N(f[3]), count = N(f[4]) or 0 } end
                end
            end
            cb(out)
        end)
end

-- CRAFT_ORDER <bot>|<token>|<item>|<count>  ->  cb(answer, detail)   (ok = queued; refused = the bot whispered why)
function R.CraftOrder(bot, item, count, cb)
    ns.Net.Request("CRAFT_ORDER", { tostring(bot), R.Token(), tostring(item), tostring(count or 1) }, function(f, why)
        if not f then return cb and cb("timeout", why) end
        if cb then cb(f[3], f[4]) end
    end)
end

---------------------------------------------------------------------------------------------------- camp (phases 5-7)
local function Pairs(s, sep)   -- "a:b;c:d" -> { {a, b}, {c, d} } (numbers)
    local out = {}
    for part in (s or ""):gmatch("[^;]+") do
        local a, b = part:match("^(%d+):(%d+)$")
        if a then out[#out + 1] = { N(a), N(b) } end
    end
    return out
end
local function Tools(s)        -- "i123;c4" -> { {kind = "i", id = 123}, ... }
    local out = {}
    for part in (s or ""):gmatch("[^;]+") do
        local kind, id = part:match("^([ic])(%d+)$")
        if kind then out[#out + 1] = { kind = kind, id = N(id) } end
    end
    return out
end

-- CAMP_REQ <page>  ->  { fire = {entry, spell, limit, placed} or nil,
--   features = { {spell, object, kind (f r c), skill, replaces = {a, b}, realm, kits = {..}, reagents = {{item, count}}, tools,
--                 atFire, bots = { {bot, status, reason, missing = {{item, count}}, dist} }} } }
function R.Camp(cb)
    R.FetchPaged("CAMP_REQ", function(page) return { tostring(page) } end,
        { stateAt = 1, ok = { ok = true }, pageAt = 2, after = 0 },
        function(res, why)
            if not res then return cb(nil, why) end
            local out, bySpell = { fire = nil, features = {} }, {}
            for _, rec in ipairs(res.recs) do
                local f = Split(rec)
                if f[1] == "F" then
                    out.fire = { entry = N(f[2]) or 0, spell = N(f[3]) or 0, limit = N(f[4]) or 0, placed = N(f[5]) or 0 }
                elseif f[1] == "K" then
                    local a, b = (f[6] or ""):match("^(%d+):(%d+)$")
                    local k = { spell = N(f[2]), object = N(f[3]) or 0, kind = f[4] or "f", skill = N(f[5]) or 0,
                                replaces = { N(a) or 0, N(b) or 0 }, realm = f[7] == "1", kits = {}, reagents = Pairs(f[9]),
                                tools = Tools(f[10]), atFire = f[11] == "1", bots = {} }
                    for id in (f[8] or ""):gmatch("%d+") do k.kits[#k.kits + 1] = N(id) end
                    if k.spell then out.features[#out.features + 1] = k; bySpell[k.spell] = k end
                elseif f[1] == "S" then
                    local k = bySpell[N(f[2]) or 0]
                    if k then
                        k.bots[#k.bots + 1] = { bot = N(f[3]), status = f[4] or "error", reason = f[5] or "", missing = Pairs(f[6]),
                                                dist = N(f[7]) or 0 }
                    end
                end
            end
            cb(out)
        end)
end

-- CAMP_ACT <token>|place|cancel|<spell>|<bot (0 = the nearest ready one)>  ->  cb(answer, { spell, bot, status, reason })
function R.CampAct(verb, spell, bot, cb)
    ns.Net.Request("CAMP_ACT", { R.Token(), verb, tostring(spell), tostring(bot or 0) }, function(f, why)
        if not f then return cb and cb("timeout", {}) end
        if cb then cb(f[2], { spell = N(f[3]), bot = N(f[4]), status = f[5] or "", reason = f[6] or "" }) end
    end)
end

-- SUPPLY_PLAN <reserve>|<max copper>|<max stacks>|<spell>:<sets>|...  (one answer: the plan has no pages to ask for; every
-- request makes a new plan)  ->  { id, reserve, copper, stacks, features = { {spell, sets, placer} }, refused = { {spell, why} },
--   tools = { {spell, kind, id, has} }, lines = { {item, per, target, user, userHas, allHave, handed, buyBot, buyCount, copper,
--   missing, source, cut, vendor, yd, gives = { {bot, count} }} } }
R.SUPPLY_MAX = 16
function R.SupplyPlan(reserve, maxCopper, maxStacks, features, cb)
    local fields = { reserve and tostring(reserve) or "", maxCopper and tostring(maxCopper) or "", maxStacks and tostring(maxStacks) or "" }
    for i, ft in ipairs(features) do
        if i > R.SUPPLY_MAX then break end
        fields[#fields + 1] = tostring(ft.spell) .. ":" .. tostring(ft.sets or 1)
    end
    ns.Net.Request("SUPPLY_PLAN", fields, function(f, why)
        if not f then return cb(nil, why or "timeout") end
        if f[1] ~= "ok" then return cb(nil, f[1] or "bad") end
        local out = { id = N(f[2]) or 0, reserve = N(f[3]) or 1, copper = N(f[4]) or 0, stacks = N(f[5]) or 0, pages = N(f[7]) or 1,
                      features = {}, refused = {}, tools = {}, lines = {} }
        local byItem = {}
        for i = 8, #f do
            local r = Split(f[i])
            if r[1] == "P" then
                out.features[#out.features + 1] = { spell = N(r[2]), sets = N(r[3]) or 1, placer = N(r[4]) or 0 }
            elseif r[1] == "X" then
                out.refused[#out.refused + 1] = { spell = N(r[2]), why = r[3] or "" }
            elseif r[1] == "T" then
                local kind, id = (r[3] or ""):match("^([ic])(%d+)$")
                out.tools[#out.tools + 1] = { spell = N(r[2]), kind = kind, id = N(id), has = r[4] == "1" }
            elseif r[1] == "L" then
                local l = { item = N(r[2]), per = N(r[3]) or 0, target = N(r[4]) or 0, user = N(r[5]) or 0, userHas = N(r[6]) or 0,
                            allHave = N(r[7]) or 0, handed = N(r[8]) or 0, buyBot = N(r[9]) or 0, buyCount = N(r[10]) or 0,
                            copper = N(r[11]) or 0, missing = N(r[12]) or 0, source = r[13] or "n", cut = r[14] or "",
                            vendor = N(r[15]) or 0, yd = N(r[16]) or 0, gives = {} }
                out.lines[#out.lines + 1] = l
                byItem[l.item or 0] = l
            elseif r[1] == "G" then
                local l = byItem[N(r[2]) or 0]
                if l then l.gives[#l.gives + 1] = { bot = N(r[3]), count = N(r[4]) or 0 } end
            end
        end
        cb(out)
    end)
end

-- SUPPLY_RUN <token>|<plan id>|<gather 0/1>  ->  cb(answer, started, detail)
function R.SupplyRun(planId, gather, cb)
    ns.Net.Request("SUPPLY_RUN", { R.Token(), tostring(planId), gather and "1" or "0" }, function(f, why)
        if not f then return cb and cb("timeout", 0, "") end
        if cb then cb(f[2], N(f[3]) or 0, f[4] or "") end
    end)
end

-- SUPPLY_CANCEL / PREP_CANCEL <token>|<bot, 0 = all>  ->  cb(answer, stopped)
local function Cancel(mtype, bot, cb)
    ns.Net.Request(mtype, { R.Token(), tostring(bot or 0) }, function(f, why)
        if not f then return cb and cb("timeout", 0) end
        if cb then cb(f[2], N(f[3]) or 0) end
    end)
end
function R.SupplyCancel(bot, cb) Cancel("SUPPLY_CANCEL", bot, cb) end
function R.PrepCancel(bot, cb) Cancel("PREP_CANCEL", bot, cb) end

-- PREP_REQ <page>  ->  { status, camp = {fire, limit, placed, plan, planAge, planLines, toSupply, missing, planned, plannedPlaced},
--   planned = { {spell, atFire} }, bots = { {bot, marks = {..9}, dur, repair, free, copper, run, orders, campMissing, gold,
--   stock = { [kind] = {have, low, stock, item, buy, vendor, yd} }, repairAt = {vendor, yd}, tools = { {skill, item} }, jobs = {spell..}} } }
R.PREP_CHECKS = { "repair", "food", "drink", "healpot", "manapot", "bandage", "bagroom", "tools", "camp" }
function R.Prep(cb)
    R.FetchPaged("PREP_REQ", function(page) return { tostring(page) } end,
        { stateAt = 1, ok = { ok = true }, pageAt = 3, after = 0 },
        function(res, why)
            if not res then return cb(nil, why) end
            local out, byId = { status = res.head[2] or "?", camp = nil, planned = {}, bots = {} }, {}
            for _, rec in ipairs(res.recs) do
                local f = Split(rec)
                if f[1] == "C" then
                    out.camp = { fire = N(f[2]) or 0, limit = N(f[3]) or 0, placed = N(f[4]) or 0, plan = N(f[5]) or 0,
                                 planAge = N(f[6]) or 0, planLines = N(f[7]) or 0, toSupply = N(f[8]) or 0, missing = N(f[9]) or 0,
                                 planned = N(f[10]) or 0, plannedPlaced = N(f[11]) or 0 }
                elseif f[1] == "W" then
                    out.planned[#out.planned + 1] = { spell = N(f[2]), atFire = f[3] == "1" }
                elseif f[1] == "B" then
                    local b = { bot = N(f[2]), marks = {}, dur = N(f[4]) or 100, repair = N(f[5]) or 0, free = N(f[6]) or 0,
                                copper = N(f[7]) or 0, run = (f[8] ~= "-" and f[8]) or nil, orders = N(f[9]) or 0,
                                campMissing = N(f[10]) or 0, gold = f[11] == "gold", stock = {}, tools = {}, jobs = {} }
                    local m = f[3] or ""
                    for i = 1, #R.PREP_CHECKS do b.marks[i] = m:sub(i, i) ~= "" and m:sub(i, i) or "-" end
                    if b.bot then out.bots[#out.bots + 1] = b; byId[b.bot] = b end
                else
                    local b = byId[N(f[2]) or 0]
                    if b and f[1] == "H" then
                        b.stock[f[3] or "?"] = { have = N(f[4]) or 0, low = N(f[5]) or 0, stock = N(f[6]) or 0, item = N(f[7]) or 0,
                                                 buy = N(f[8]) or 0, vendor = N(f[9]) or 0, yd = N(f[10]) or 0 }
                    elseif b and f[1] == "R" then
                        b.repairAt = { vendor = N(f[3]) or 0, yd = N(f[4]) or 0 }
                    elseif b and f[1] == "T" then
                        b.tools[#b.tools + 1] = { skill = N(f[3]) or 0, item = N(f[4]) or 0 }
                    elseif b and f[1] == "J" then
                        b.jobs[#b.jobs + 1] = N(f[3])
                    end
                end
            end
            cb(out)
        end)
end

-- PREP_RUN <token>|<bot, 0 = all>|<supply 0/1>  ->  cb(answer, started, skipped = { {bot, why} })
function R.PrepRun(bot, supply, cb)
    ns.Net.Request("PREP_RUN", { R.Token(), tostring(bot or 0), supply and "1" or "0" }, function(f, why)
        if not f then return cb and cb("timeout", 0, {}) end
        local skipped = {}
        for part in (f[4] or ""):gmatch("[^;]+") do
            local id, w = part:match("^(%d+):(.+)$")
            if id then skipped[#skipped + 1] = { bot = N(id), why = w } end
        end
        if cb then cb(f[2], N(f[3]) or 0, skipped) end
    end)
end

---------------------------------------------------------------------------------------------------- progress pushes
-- EVENT_PUSH info|<bot>|camp|supply|prep|<step>: kept for the camp pages; true = handled here.
R.events = {}
R.onEvent = nil          -- set by the camp pages: fn(event) after one came in
local PUSH = { camp = true, supply = true, prep = true }
function R.OnPush(fields)
    local kind = fields and fields[3]
    if not PUSH[kind or ""] then return false end
    local e = { severity = fields[1], bot = N(fields[2]), kind = kind, step = fields[4] or "", at = GetTime and GetTime() or 0 }
    table.insert(R.events, 1, e)
    while #R.events > 40 do table.remove(R.events) end
    if R.onEvent then pcall(R.onEvent, e) end
    return true
end
