-- ForeverBots Panel: the Camp section of the bot window (ForeverBots Remote, phases 5-7 on the server).
--
-- Three tabs and the progress lines under them:
--   Camp Manager  CAMP_REQ / CAMP_ACT: your campfire, the camp features the game knows, per bot what stops it (status, reason,
--                 missing items); Place It Here (the nearest ready bot or the picked one) and Cancel.
--   Supplies      SUPPLY_PLAN / RUN / CANCEL: pick features and how many sets, reserve 1x-3x, gold and stack limits; the plan's
--                 material lines with their source (carried, hand-over, buy, gather, craft, none); buy (and gather) runs, stop.
--   Adventure     PREP_REQ / RUN / CANCEL: the camp's status, the bots' nine checks, Prepare for Adventure (with the plan's buys).
--   Progress      EVENT_PUSH camp|supply|prep (ForeverBotsPanel_Remote.lua keeps the last 40): the last lines here, the final
--                 steps also in the chat.
-- Hand-overs stay with you (the Inventory page's Give), as on the server: nothing changes hands without a trade or mail.

local ADDON, ns = ...
local K = ns.Manager and ns.Manager.Kit
if not (K and ns.Remote and ns.Manager.AddSection) then return end
local R = ns.Remote
local T, I = K.T, K.I

local TABS = {
    { key = "manager",   label = "Camp Manager", icon = I .. "Spell_Fire_Fire",
      tip = "Your campfire and the camp features: which bot can place what, and Place It Here." },
    { key = "supplies",  label = "Supplies",     icon = I .. "INV_Misc_Bag_10",
      tip = "What the picked features need, who has it, what is bought; the buy runs." },
    { key = "adventure", label = "Adventure",    icon = I .. "INV_Misc_Map_01",
      tip = "The camp's status and every bot's checks; Prepare for Adventure." },
}
local EVENT_LINES = 3
local TAB_H, BODY_TOP = 26, 34
local BODY_H = K.FULL_H - BODY_TOP - (EVENT_LINES * 13 + 26)

-- status of a feature for a bot (RemoteCampRules.h StatusWord)
local STATUS = {
    available = { "Available", "text" }, missing = { "Material missing", "bad" }, craft = { "Crafting needed", "amber" },
    vendor = { "Going to a vendor", "teal" }, preparing = { "Preparing", "teal" }, ready = { "Ready to place", "ok" },
    placed = { "Placed", "gold" }, unavailable = { "Not available", "muted" }, error = { "Error", "bad" },
}
-- reasons the camp, supply and prep answers give (an unknown one is shown as it came)
local REASON = {
    far = "Too far from you.", nofire = "No campfire near you.", tools = "A tool is missing.", full = "The campfire's limit is full.",
    norealm = "Not available on this realm.", unknown = "The bot does not know it.", reagents = "Materials are missing.",
    cast = "The cast failed.", path = "No path there.", failed = "It failed.", busy = "The bot is busy with another job.",
    ["no job"] = "No job to cancel.", cancelled = "Cancelled.", ["no bot is ready to place it"] = "No bot is ready to place it.",
    time = "Out of time.", offline = "The bot logged out.", noreturn = "Could not walk back.", room = "No room in the bags.",
    gold = "Not enough gold.", notcamp = "Not a camp feature.", nobot = "None of your bots knows it.",
    ["plan again"] = "Plan again first.", ["plan too old: plan again"] = "The plan is too old: plan again.",
}
-- where a material comes from (SUPPLY_RESP L source)
local SOURCE = { h = { "Carried", "ok" }, t = { "Hand-over", "amber" }, v = { "Buy", "teal" }, g = { "Gather", "green" },
                 c = { "Craft", "violet" }, n = { "None", "bad" } }
local CUT = { gold = "gold", stacks = "stack limit", room = "bag room" }
-- the camp's status (RemotePrepRules.h CampWord), worst first on the server
local CAMP = {
    missing     = { "Materials Missing", "bad", "Materials of the planned camp that no bot can fetch: gather, craft or nobody sells them." },
    resupply    = { "Resupply Needed", "amber", "The supply plan still has hand-overs or buys to do (Supplies)." },
    preparation = { "Preparation Needed", "amber", "Some bots need a repair, supplies, bag room or a tool first." },
    ready       = { "Camp Ready", "ok", "Nothing is missing: the bots are prepared." },
    equipped    = { "Camp Fully Equipped", "gold", "The campfire burns and every planned feature stands at it." },
}
-- the nine checks of a bot, in the server's order (R.PREP_CHECKS)
local CHECK = {
    repair = { "Repair", "INV_Hammer_20" }, food = { "Food", "INV_Misc_Food_15" }, drink = { "Drink", "INV_Drink_07" },
    healpot = { "Healing potion", "INV_Potion_51" }, manapot = { "Mana potion", "INV_Potion_76" },
    bandage = { "Bandage", "INV_Misc_Bandage_15" }, bagroom = { "Bag room", "INV_Misc_Bag_08" }, tools = { "Tools", "INV_Pick_02" },
    camp = { "Camp", "Spell_Fire_Fire" },
}
local MARK = {
    o = { "Interface\\RaidFrame\\ReadyCheck-Ready", "Fine." },
    f = { "Interface\\RaidFrame\\ReadyCheck-Waiting", "The bot fetches it (Prepare for Adventure)." },
    y = { "Interface\\RaidFrame\\ReadyCheck-NotReady", "Only you can do it: no vendor on this map, no gold, no bag room or a tool." },
}

local cs = {
    tab = "manager", msg = nil, msgColor = nil,
    camp = nil, campFail = nil, campAsking = false, feat = nil, featOffset = 0, botPick = nil,
    pick = {}, reserve = 3, maxGold = nil, maxStacks = nil, plan = nil, planFail = nil, planAsking = false, lineOffset = 0,
    supplyOffset = 0,
    prep = nil, prepFail = nil, prepAsking = false, withPlan = false, prepOffset = 0, namesAt = -1000,
}

local function UI() return K.UI() end
local function Frame() local w = K.Win(); return w and w.full and w.full.camp end
local function Col(name)
    local th = UI().THEME
    return th[name] or UI()[(name or ""):upper()] or th.text
end
local function Now() return GetTime and GetTime() or 0 end

local function SpellName(id)
    if C_Spell and C_Spell.GetSpellName then
        local ok, n = pcall(C_Spell.GetSpellName, id)
        if ok and n then return n end
    end
    if GetSpellInfo then
        local ok, n = pcall(GetSpellInfo, id)
        if ok and n then return n end
    end
    return T("Spell %d"):format(id or 0)
end
local function SpellIcon(id)
    if C_Spell and C_Spell.GetSpellTexture then
        local ok, tex = pcall(C_Spell.GetSpellTexture, id)
        if ok and tex then return tex end
    end
    if GetSpellInfo then
        local ok, _, _, tex = pcall(GetSpellInfo, id)
        if ok and tex then return tex end
    end
    return I .. "INV_Misc_QuestionMark"
end
local function ItemName(entry)
    if not entry or entry == 0 then return "?" end
    local name = C_Item and C_Item.GetItemNameByID and C_Item.GetItemNameByID(entry)
    if not name and GetItemInfo then name = GetItemInfo(entry) end
    if not name and C_Item and C_Item.RequestLoadItemDataByID then pcall(C_Item.RequestLoadItemDataByID, entry) end
    return name or T("Item %s"):format(tostring(entry))
end
local function ReasonText(r)
    if not r or r == "" then return "" end
    if REASON[r] then return T(REASON[r]) end
    if R.ANSWER[r] then return R.AnswerText(r) end
    return r
end
local function Items(list)   -- { {item, count} } -> "Name x2, Name x1"
    local parts = {}
    for _, p in ipairs(list or {}) do parts[#parts + 1] = ItemName(p[1]) .. " x" .. tostring(p[2]) end
    return table.concat(parts, ", ")
end
local function ToolNames(list)
    local parts = {}
    for _, t in ipairs(list or {}) do parts[#parts + 1] = t.kind == "i" and ItemName(t.id) or T("tool kind %d"):format(t.id or 0) end
    return table.concat(parts, ", ")
end
local function Feature(spell)
    for _, f in ipairs(cs.camp and cs.camp.features or {}) do if f.spell == spell then return f end end
    return nil
end

local Refresh   -- below
local function Say(text, color)
    cs.msg, cs.msgColor = text, color
    Refresh()
end

---------------------------------------------------------------------------------------------------- progress lines
local STEP = {
    moving = "walks to the place", casting = "casts", placed = "placed", failed = "failed", cancelled = "cancelled",
    walking = "walks to a vendor", returning = "walks back", done = "done", novendor = "the vendor is not there",
}
local FINAL = { placed = true, failed = true, cancelled = true, done = true }

-- one push as a line: "Bob: Cooking Fire: placed", "Bob: bought Linen Cloth 4/4" ...
local function EventText(e)
    local who = R.BotName(e.bot)
    local parts = { strsplit(":", e.step or "") }
    if e.kind == "camp" then
        local spell, step, reason = tonumber(parts[1]), parts[2] or "", parts[3]
        local text = who .. ": " .. SpellName(spell) .. ": " .. (STEP[step] and T(STEP[step]) or step)
        if reason and reason ~= "" then text = text .. " (" .. ReasonText(reason) .. ")" end
        return text, step
    end
    local step = parts[1] or ""
    local text
    if step == "bought" then
        local got, wanted = (parts[3] or ""):match("^(%d+)/(%d+)$")
        text = T("bought %s %d/%d"):format(ItemName(tonumber(parts[2])), tonumber(got) or 0, tonumber(wanted) or 0)
    elseif step == "repaired" then
        text = T("repaired for %s"):format(K.Money(tonumber(parts[2]) or 0))
    elseif step == "gather" then
        text = T("gathers on the way")
    elseif step == "done" and parts[2] == "noreturn" then
        text = T("done, but could not walk back")
    elseif step == "failed" then
        text = T("failed") .. (parts[2] and parts[2] ~= "" and (" (" .. ReasonText(parts[2]) .. ")") or "")
    else
        text = STEP[step] and T(STEP[step]) or step
    end
    local tag = e.kind == "prep" and T("Preparation") or T("Supplies")
    return who .. " · " .. tag .. ": " .. text, step
end

---------------------------------------------------------------------------------------------------- requests
local function RequestCamp()
    if cs.campAsking then return end
    cs.campAsking = true
    R.Camp(function(d, why)
        cs.campAsking = false
        if d then cs.camp, cs.campFail = d, nil else cs.campFail = why end
        if cs.camp and cs.feat and not Feature(cs.feat) then cs.feat, cs.botPick = nil, nil end
        if cs.camp and not cs.feat and cs.camp.features[1] then cs.feat = cs.camp.features[1].spell end
        Refresh()
    end)
end

local function RequestPrep()
    if cs.prepAsking then return end
    cs.prepAsking = true
    R.Prep(function(d, why)
        cs.prepAsking = false
        if d then cs.prep, cs.prepFail = d, nil else cs.prepFail = why end
        -- names: the records carry ids; alts are not in the roster, EQUIP_RESP names them (once a minute at most)
        local unknown = false
        for _, b in ipairs(cs.prep and cs.prep.bots or {}) do if R.BotName(b.bot):sub(1, 1) == "#" then unknown = true end end
        if unknown and Now() - cs.namesAt > 60 then
            cs.namesAt = Now()
            R.Equipment(function() Refresh() end)
        end
        Refresh()
    end)
end

local function RequestTab()
    if cs.tab == "adventure" then RequestPrep()
    elseif cs.tab == "manager" or not cs.camp then RequestCamp() end
end

local function Place()
    local f = Feature(cs.feat)
    if not f then return end
    Say(T("Asking the server..."), UI().THEME.muted)
    R.CampAct("place", f.spell, cs.botPick or 0, function(answer, r)
        if answer == "ok" then
            Say(T("%s goes to place %s."):format(R.BotName(r.bot), SpellName(f.spell)), UI().THEME.ok)
        else
            local text = R.AnswerText(answer)
            if r.reason and r.reason ~= "" then text = text .. " " .. ReasonText(r.reason) end
            Say(text, UI().THEME.bad)
        end
        K.After(1, RequestCamp)
    end)
end

-- the bot with a job for the picked feature (the picked bot first)
local function JobBot(f)
    if not f then return nil end
    for _, b in ipairs(f.bots) do
        if (b.status == "preparing" or b.status == "vendor") and (not cs.botPick or b.bot == cs.botPick) then return b.bot end
    end
    return nil
end

local function CancelPlace()
    local f = Feature(cs.feat)
    local bot = JobBot(f)
    if not bot then return end
    R.CampAct("cancel", f.spell, bot, function(answer, r)
        Say(answer == "ok" and T("Cancelled.") or (R.AnswerText(answer) .. " " .. ReasonText(r.reason)),
            answer == "ok" and UI().THEME.ok or UI().THEME.bad)
        K.After(1, RequestCamp)
    end)
end

local function Plan()
    local list = {}
    for _, f in ipairs(cs.camp and cs.camp.features or {}) do
        if cs.pick[f.spell] then list[#list + 1] = { spell = f.spell, sets = cs.pick[f.spell] } end
    end
    if #list == 0 then return Say(T("Pick at least one feature."), UI().THEME.bad) end
    if cs.planAsking then return end
    cs.planAsking = true
    Say(T("Asking the server..."), UI().THEME.muted)
    R.SupplyPlan(cs.reserve, cs.maxGold and cs.maxGold * 10000 or nil, cs.maxStacks, list, function(plan, why)
        cs.planAsking = false
        cs.lineOffset = 0
        if plan then
            cs.plan, cs.planFail = plan, nil
            cs.plan.at = Now()
            Say(T("Plan #%d is ready."):format(plan.id), UI().THEME.ok)
        else
            cs.plan, cs.planFail = nil, why
            Say(R.AnswerText(why), UI().THEME.bad)
        end
    end)
end

local function SkippedText(detail)
    local parts = {}
    for part in (detail or ""):gmatch("[^;]+") do
        local id, why = part:match("^(%d+):(.+)$")
        if id then parts[#parts + 1] = R.BotName(tonumber(id)) .. " (" .. ReasonText(why) .. ")" end
    end
    return table.concat(parts, ", ")
end

local function Buy(gather)
    if not cs.plan then return end
    Say(T("Asking the server..."), UI().THEME.muted)
    R.SupplyRun(cs.plan.id, gather, function(answer, started, detail)
        local skipped = SkippedText(detail)
        if answer == "ok" then
            local text = T("%d buy runs started."):format(started)
            if skipped ~= "" then text = text .. " " .. T("Left out: %s"):format(skipped) end
            Say(text, UI().THEME.ok)
        else
            local text = R.AnswerText(answer)
            if skipped ~= "" then text = text .. " " .. T("Left out: %s"):format(skipped)
            elseif detail and detail ~= "" then text = text .. " " .. ReasonText(detail) end
            Say(text, UI().THEME.bad)
        end
    end)
end

local function Stop(prep)
    local fn = prep and R.PrepCancel or R.SupplyCancel
    fn(0, function(answer, stopped)
        if answer == "ok" then Say(T("%d runs stopped."):format(stopped), UI().THEME.ok)
        elseif answer == "state" then Say(T("No run to stop."), UI().THEME.muted)
        else Say(R.AnswerText(answer), UI().THEME.bad) end
        K.After(1, RequestTab)
    end)
end

local function Prepare()
    Say(T("Asking the server..."), UI().THEME.muted)
    R.PrepRun(0, cs.withPlan, function(answer, started, skipped)
        local parts = {}
        for _, s in ipairs(skipped) do parts[#parts + 1] = R.BotName(s.bot) .. " (" .. ReasonText(s.why) .. ")" end
        local text = (answer == "ok") and T("%d bots prepare."):format(started) or R.AnswerText(answer)
        if answer == "refused" and started == 0 then text = T("No bot has anything to fetch.") end
        if #parts > 0 then text = text .. " " .. T("Left out: %s"):format(table.concat(parts, ", ")) end
        Say(text, answer == "ok" and UI().THEME.ok or UI().THEME.bad)
        K.After(1.5, RequestPrep)
    end)
end

---------------------------------------------------------------------------------------------------- build helpers
local function Row(parent, w, h)
    local r = CreateFrame("Button", nil, parent)
    r:SetSize(w, h - 2)
    r.bg = UI().Tex(r, "BACKGROUND", UI().THEME.btn)
    r.bg:SetAllPoints()
    r.bg:SetAlpha(0)
    r:SetScript("OnLeave", function(self)
        self.bg:SetAlpha(self.on and 1 or 0)
        if GameTooltip then GameTooltip:Hide() end
    end)
    return r
end
local function Text(parent, size, color, w)
    local fs = UI().NewText(parent, size, color or UI().THEME.text)
    if w then fs:SetWidth(w) end
    fs:SetJustifyH("LEFT")
    fs:SetWordWrap(false)
    return fs
end
local function NumBox(parent, w, onChange)
    local th = UI().THEME
    local box = K.Box(parent, th.bg)
    box:SetSize(w, 22)
    local eb = CreateFrame("EditBox", nil, box)
    eb:SetPoint("TOPLEFT", 6, 0)
    eb:SetPoint("BOTTOMRIGHT", -6, 0)
    eb:SetFontObject("ChatFontNormal")
    eb:SetAutoFocus(false)
    eb:SetNumeric(true)
    eb:SetMaxLetters(6)
    eb:SetScript("OnEscapePressed", function(self) self:ClearFocus() end)
    eb:SetScript("OnEnterPressed", function(self) self:ClearFocus() end)
    eb:SetScript("OnEditFocusGained", function() UI().SetTex(box.bd, th.gold) end)
    eb:SetScript("OnEditFocusLost", function() UI().SetTex(box.bd, th.border) end)
    eb:SetScript("OnTextChanged", function(self) onChange(tonumber(self:GetText() or "")) end)
    box.eb = eb
    return box
end

---------------------------------------------------------------------------------------------------- Camp Manager
local M_ROWS, M_ROW_H, M_LIST_W = 15, 24, 300
local M_BOT_ROWS = 9

local function BuildManager(t)
    local th = UI().THEME
    t.fire = Text(t, 11, th.gold, K.FULL_W)
    t.fire:SetPoint("TOPLEFT", t, "TOPLEFT", 0, 0)
    local list = CreateFrame("Frame", nil, t)
    list:SetPoint("TOPLEFT", t, "TOPLEFT", 0, -20)
    list:SetSize(M_LIST_W, M_ROWS * M_ROW_H)
    list:EnableMouseWheel(true)
    list:SetScript("OnMouseWheel", function(_, delta) cs.featOffset = math.max(0, cs.featOffset - delta); Refresh() end)
    t.rows = {}
    for i = 1, M_ROWS do
        local r = Row(list, M_LIST_W, M_ROW_H)
        r:SetPoint("TOPLEFT", list, "TOPLEFT", 0, -(i - 1) * M_ROW_H)
        r.icon = r:CreateTexture(nil, "ARTWORK")
        r.icon:SetSize(18, 18)
        r.icon:SetPoint("LEFT", r, "LEFT", 3, 0)
        r.icon:SetTexCoord(0.08, 0.92, 0.08, 0.92)
        r.name = Text(r, 10, th.text, M_LIST_W - 110)
        r.name:SetPoint("LEFT", r.icon, "RIGHT", 6, 0)
        r.state = Text(r, 9, th.muted, 82)
        r.state:SetPoint("RIGHT", r, "RIGHT", -4, 0)
        r.state:SetJustifyH("RIGHT")
        r:SetScript("OnClick", function(self)
            if self.feature then cs.feat, cs.botPick, cs.msg = self.feature.spell, nil, nil; Refresh() end
        end)
        r:SetScript("OnEnter", function(self)
            if self.feature and not self.on then self.bg:SetAlpha(0.5) end
            UI().ShowTip(self, self.feature and SpellName(self.feature.spell) or "", T("Click: details and Place It Here."), th.gold)
        end)
        t.rows[i] = r
    end
    t.empty = Text(list, 10, th.muted, M_LIST_W)
    t.empty:SetPoint("TOPLEFT", list, "TOPLEFT", 0, -4)
    t.empty:SetWordWrap(true)

    -- the picked feature
    local dx, dw = M_LIST_W + 12, K.FULL_W - M_LIST_W - 12
    local d = CreateFrame("Frame", nil, t)
    d:SetPoint("TOPLEFT", t, "TOPLEFT", dx, -20)
    d:SetSize(dw, BODY_H - 20)
    t.detail = d
    d.icon = d:CreateTexture(nil, "ARTWORK")
    d.icon:SetSize(32, 32)
    d.icon:SetPoint("TOPLEFT")
    d.icon:SetTexCoord(0.08, 0.92, 0.08, 0.92)
    d.name = Text(d, 13, th.text, dw - 40)
    d.name:SetPoint("TOPLEFT", d.icon, "TOPRIGHT", 8, 0)
    d.kind = Text(d, 9, th.muted, dw - 40)
    d.kind:SetPoint("TOPLEFT", d.name, "BOTTOMLEFT", 0, -3)
    d.needs = UI().NewText(d, 9, th.text)
    d.needs:SetPoint("TOPLEFT", d, "TOPLEFT", 0, -40)
    d.needs:SetWidth(dw)
    d.needs:SetJustifyH("LEFT")
    d.needs:SetWordWrap(true)
    d.needs:SetHeight(38)
    d.needs:SetJustifyV("TOP")
    K.Section(d, -84, "YOUR BOTS", th.teal or UI().TEAL)
    d.bots = {}
    for i = 1, M_BOT_ROWS do
        local r = Row(d, dw, 22)
        r:SetPoint("TOPLEFT", d, "TOPLEFT", 0, -104 - (i - 1) * 22)
        r.name = Text(r, 10, th.text, 110)
        r.name:SetPoint("LEFT", r, "LEFT", 6, 0)
        r.status = Text(r, 10, th.text, 110)
        r.status:SetPoint("LEFT", r, "LEFT", 120, 0)
        r.reason = Text(r, 9, th.muted, dw - 240)
        r.reason:SetPoint("LEFT", r, "LEFT", 234, 0)
        r:SetScript("OnClick", function(self)
            if not self.entry then return end
            cs.botPick = (cs.botPick == self.entry.bot) and nil or self.entry.bot
            Refresh()
        end)
        r:SetScript("OnEnter", function(self)
            local e = self.entry
            if not e then return end
            if not self.on then self.bg:SetAlpha(0.5) end
            GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
            GameTooltip:SetText(R.BotName(e.bot))
            local st = STATUS[e.status] or STATUS.error
            local c = Col(st[2])
            GameTooltip:AddLine(T(st[1]), c[1], c[2], c[3])
            if e.reason ~= "" then GameTooltip:AddLine(ReasonText(e.reason), 1, 1, 1, true) end
            if #e.missing > 0 then GameTooltip:AddLine(T("Missing: %s"):format(Items(e.missing)), 1, 0.4, 0.4, true) end
            if e.dist and e.dist > 0 then GameTooltip:AddLine(T("%d yd from you"):format(e.dist), 0.6, 0.8, 1) end
            GameTooltip:AddLine(T("Click: this bot places it (again: the nearest ready one)."), 0.5, 1, 0.5, true)
            GameTooltip:Show()
        end)
        d.bots[i] = r
    end
    d.noBots = Text(d, 10, th.muted, dw)
    d.noBots:SetPoint("TOPLEFT", d, "TOPLEFT", 0, -108)
    d.who = Text(d, 9, th.muted, dw)
    d.who:SetPoint("BOTTOMLEFT", d, "BOTTOMLEFT", 0, 34)
    d.place = K.IconButton(d, 180, 28, "Place It Here", UI().GREEN, I .. "Spell_Fire_Fire",
        "The bot walks to where you stand and casts the game's own camp spell there (focus, limit and reagents as the game checks them).", Place)
    d.place:SetPoint("BOTTOMLEFT", d, "BOTTOMLEFT", 0, 0)
    d.cancel = K.IconButton(d, 140, 28, "Cancel", UI().GREY, I .. "Spell_ChargeNegative", "Stops the bot's Place It Here job.", CancelPlace)
    d.cancel:SetPoint("LEFT", d.place, "RIGHT", 6, 0)
end

local KIND = { f = "Camp feature", r = "Camp helper (creature)", c = "Campfire" }
local SKILLS = { [164] = "Blacksmithing", [165] = "Leatherworking", [171] = "Alchemy", [182] = "Herbalism", [185] = "Cooking",
                 [186] = "Mining", [197] = "Tailoring", [202] = "Engineering", [333] = "Enchanting", [356] = "Fishing",
                 [393] = "Skinning", [755] = "Jewelcrafting", [773] = "Inscription", [129] = "First Aid", [794] = "Archaeology" }

local function BestState(f)
    local ready, placed = 0, 0
    for _, b in ipairs(f.bots) do
        if b.status == "ready" then ready = ready + 1 elseif b.status == "placed" then placed = placed + 1 end
    end
    if f.atFire then return T("at your fire"), "gold" end
    if ready > 0 then return T("%d ready"):format(ready), "ok" end
    if #f.bots == 0 then return T("no bot"), "muted" end
    local st = STATUS[f.bots[1].status] or STATUS.error
    return T(st[1]), st[2]
end

local function RefreshManager(t)
    local th = UI().THEME
    local camp = cs.camp
    if camp and camp.fire then
        t.fire:SetText(T("Campfire: %s  ·  features %d / %d"):format(SpellName(camp.fire.spell), camp.fire.placed, camp.fire.limit))
    else
        t.fire:SetText(camp and T("No campfire where you stand: place one first (a bot with the campfire spell, or your own).") or "")
    end
    local feats = camp and camp.features or {}
    local max = math.max(0, #feats - M_ROWS)
    if cs.featOffset > max then cs.featOffset = max end
    for i, r in ipairs(t.rows) do
        local f = feats[i + cs.featOffset]
        r.feature = f
        if f then
            K.SetIconTex(r.icon, SpellIcon(f.spell))
            r.name:SetText(SpellName(f.spell))
            local text, col = BestState(f)
            r.state:SetText(text)
            local c = Col(col)
            r.state:SetTextColor(c[1], c[2], c[3])
            r.on = f.spell == cs.feat
            r.bg:SetAlpha(r.on and 1 or 0)
            r:Show()
        else
            r:Hide()
        end
    end
    local empty
    if not camp then
        empty = cs.campFail and (cs.campFail ~= "timeout" and R.AnswerText(cs.campFail) or T("No answer from the server (%s)."):format(cs.campFail))
            or T("Asking the server...")
    elseif #feats == 0 then
        empty = T("The server knows no camp feature.")
    end
    t.empty:SetText(empty or "")
    t.empty:SetShown(empty ~= nil)

    local d, f = t.detail, Feature(cs.feat)
    d:SetShown(f ~= nil)
    if not f then return end
    K.SetIconTex(d.icon, SpellIcon(f.spell))
    d.name:SetText(SpellName(f.spell))
    local kind = T(KIND[f.kind] or KIND.f)
    if f.skill > 0 then kind = kind .. "  ·  " .. (SKILLS[f.skill] and T(SKILLS[f.skill]) or T("Profession %d"):format(f.skill)) end
    for _, rep in ipairs(f.replaces) do
        if rep > 0 then kind = kind .. "  ·  " .. T("replaces %s"):format(SpellName(rep)) end
    end
    if f.atFire then kind = kind .. "  ·  " .. K.Hex(th.gold) .. T("at your fire") .. "|r" end
    d.kind:SetText(kind)
    local needs = {}
    if #f.reagents > 0 then needs[#needs + 1] = T("Reagents: %s"):format(Items(f.reagents)) end
    if #f.tools > 0 then needs[#needs + 1] = T("Tools: %s"):format(ToolNames(f.tools)) end
    if #f.kits > 0 then
        local kits = {}
        for _, k in ipairs(f.kits) do kits[#kits + 1] = ItemName(k) end
        needs[#needs + 1] = T("Or a kit: %s"):format(table.concat(kits, ", "))
    end
    if not f.realm then needs[#needs + 1] = K.Hex(th.bad) .. T("Not available on this realm.") .. "|r" end
    d.needs:SetText(table.concat(needs, "\n"))

    if cs.botPick then
        local still = false
        for _, b in ipairs(f.bots) do if b.bot == cs.botPick then still = true end end
        if not still then cs.botPick = nil end
    end
    for i, r in ipairs(d.bots) do
        local e = f.bots[i]
        r.entry = e
        if e then
            r.name:SetText(R.BotName(e.bot))
            local st = STATUS[e.status] or STATUS.error
            local c = Col(st[2])
            r.status:SetText(T(st[1]))
            r.status:SetTextColor(c[1], c[2], c[3])
            local reason = ReasonText(e.reason)
            if #e.missing > 0 then reason = (reason ~= "" and (reason .. "  ") or "") .. T("Missing: %s"):format(Items(e.missing)) end
            r.reason:SetText(reason)
            r.on = e.bot == cs.botPick
            r.bg:SetAlpha(r.on and 1 or 0)
            r:Show()
        else
            r:Hide()
        end
    end
    d.noBots:SetText(#f.bots == 0 and T("None of your bots knows it or carries a kit for it.") or "")
    d.who:SetText(cs.botPick and T("Places it: %s"):format(R.BotName(cs.botPick)) or T("Places it: the nearest ready bot"))
    K.Enable(d.place, f.realm and #f.bots > 0)
    K.Enable(d.cancel, JobBot(f) ~= nil)
end

---------------------------------------------------------------------------------------------------- Supplies
local S_ROWS, S_ROW_H, S_LEFT_W = 11, 22, 300
local L_ROWS, L_ROW_H = 14, 22

local function BuildSupplies(t)
    local th = UI().THEME
    local head = CreateFrame("Frame", nil, t)     -- the heading only over the left column
    head:SetPoint("TOPLEFT", t, "TOPLEFT", 0, 0)
    head:SetSize(S_LEFT_W, 18)
    K.Section(head, 0, "FEATURES", th.gold)
    local left = CreateFrame("Frame", nil, t)
    left:SetPoint("TOPLEFT", t, "TOPLEFT", 0, -20)
    left:SetSize(S_LEFT_W, S_ROWS * S_ROW_H)
    left:EnableMouseWheel(true)
    left:SetScript("OnMouseWheel", function(_, delta) cs.supplyOffset = math.max(0, cs.supplyOffset - delta); Refresh() end)
    t.feats = {}
    for i = 1, S_ROWS do
        local r = Row(left, S_LEFT_W, S_ROW_H)
        r:SetPoint("TOPLEFT", left, "TOPLEFT", 0, -(i - 1) * S_ROW_H)
        r.box = K.Box(r, th.bg)
        r.box:SetSize(14, 14)
        r.box:SetPoint("LEFT", r, "LEFT", 4, 0)
        r.tick = r.box:CreateTexture(nil, "OVERLAY")
        r.tick:SetSize(18, 18)
        r.tick:SetPoint("CENTER")
        r.tick:SetTexture("Interface\\Buttons\\UI-CheckBox-Check")
        r.name = Text(r, 10, th.text, S_LEFT_W - 100)
        r.name:SetPoint("LEFT", r.box, "RIGHT", 6, 0)
        r.minus = K.Button(r, 18, 18, "-", th.gold, "One set less.", function(self)
            local s = self:GetParent().feature
            if s and cs.pick[s.spell] and cs.pick[s.spell] > 1 then cs.pick[s.spell] = cs.pick[s.spell] - 1; Refresh() end
        end)
        r.plus = K.Button(r, 18, 18, "+", th.gold, "One set more.", function(self)
            local s = self:GetParent().feature
            if s and cs.pick[s.spell] and cs.pick[s.spell] < 10 then cs.pick[s.spell] = cs.pick[s.spell] + 1; Refresh() end
        end)
        r.plus:SetPoint("RIGHT", r, "RIGHT", -2, 0)
        r.sets = Text(r, 10, th.gold, 28)
        r.sets:SetPoint("RIGHT", r.plus, "LEFT", -2, 0)
        r.sets:SetJustifyH("CENTER")
        r.minus:SetPoint("RIGHT", r.sets, "LEFT", -2, 0)
        r:SetScript("OnClick", function(self)
            local f = self.feature
            if not f then return end
            cs.pick[f.spell] = not cs.pick[f.spell] and 1 or nil
            Refresh()
        end)
        r:SetScript("OnEnter", function(self)
            if self.feature and not self.on then self.bg:SetAlpha(0.5) end
            UI().ShowTip(self, self.feature and SpellName(self.feature.spell) or "", T("Click: in the plan or out. The numbers: how many sets."), th.gold)
        end)
        t.feats[i] = r
    end
    t.featNote = Text(left, 10, th.muted, S_LEFT_W)
    t.featNote:SetPoint("TOPLEFT", left, "TOPLEFT", 0, -4)
    t.featNote:SetWordWrap(true)

    -- reserve, limits, plan, buy
    local y = -(20 + S_ROWS * S_ROW_H + 6)
    local lab = K.Static(Text(t, 10, th.muted, 70), "Reserve")
    lab:SetPoint("TOPLEFT", t, "TOPLEFT", 0, y - 5)
    t.reserve = {}
    for n = 1, 3 do
        local b = K.Button(t, 44, 22, n .. "x", th.gold, "How many times the materials: 1x for one camp, 3x to carry a reserve.", function()
            cs.reserve = n; Refresh()
        end)
        b.isSegment = true
        b:SetPoint("TOPLEFT", t, "TOPLEFT", 74 + (n - 1) * 46, y)
        t.reserve[n] = b
    end
    y = y - 28
    local gl = K.Static(Text(t, 10, th.muted, 70), "Gold limit")
    gl:SetPoint("TOPLEFT", t, "TOPLEFT", 0, y - 5)
    t.gold = NumBox(t, 60, function(v) cs.maxGold = v end)
    t.gold:SetPoint("TOPLEFT", t, "TOPLEFT", 74, y)
    local sl = K.Static(Text(t, 10, th.muted, 70), "Stack limit")
    sl:SetPoint("TOPLEFT", t, "TOPLEFT", 146, y - 5)
    t.stacks = NumBox(t, 60, function(v) cs.maxStacks = v end)
    t.stacks:SetPoint("TOPLEFT", t, "TOPLEFT", 220, y)
    y = y - 30
    t.planBtn = K.IconButton(t, S_LEFT_W, 26, "Plan", th.gold, I .. "INV_Misc_Note_01",
        "What the picked features need, who has it, what is handed over and bought. Changes nothing. Empty limits: the server's.", Plan)
    t.planBtn:SetPoint("TOPLEFT", t, "TOPLEFT", 0, y)
    y = y - 30
    t.buy = K.IconButton(t, 84, 26, "Buy", UI().TEAL, I .. "INV_Misc_Coin_01",
        "The buying bots walk to the vendors of this map, buy and come back. Hand-overs stay with you (Inventory: Give).", function() Buy(false) end)
    t.buy:SetPoint("TOPLEFT", t, "TOPLEFT", 0, y)
    t.buyGather = K.IconButton(t, 136, 26, "Buy + Gather", UI().GREEN, I .. "Trade_Herbalism",
        "As Buy; the bots whose skill gathers a missing material also gather near nodes on the way.", function() Buy(true) end)
    t.buyGather:SetPoint("LEFT", t.buy, "RIGHT", 4, 0)
    t.stop = K.IconButton(t, S_LEFT_W - 84 - 136 - 8, 26, "Stop", UI().GREY, I .. "Spell_ChargeNegative",
        "Stops every buy run of yours; what was bought stays bought.", function() Stop(false) end)
    t.stop:SetPoint("LEFT", t.buyGather, "RIGHT", 4, 0)

    -- the plan
    local rx, rw = S_LEFT_W + 12, K.FULL_W - S_LEFT_W - 12
    t.sum = Text(t, 10, th.gold, rw)
    t.sum:SetPoint("TOPLEFT", t, "TOPLEFT", rx, 0)
    local lines = CreateFrame("Frame", nil, t)
    lines:SetPoint("TOPLEFT", t, "TOPLEFT", rx, -20)
    lines:SetSize(rw, L_ROWS * L_ROW_H)
    lines:EnableMouseWheel(true)
    lines:SetScript("OnMouseWheel", function(_, delta) cs.lineOffset = math.max(0, cs.lineOffset - delta); Refresh() end)
    t.lines = {}
    for i = 1, L_ROWS do
        local r = Row(lines, rw, L_ROW_H)
        r:SetPoint("TOPLEFT", lines, "TOPLEFT", 0, -(i - 1) * L_ROW_H)
        r.icon = r:CreateTexture(nil, "ARTWORK")
        r.icon:SetSize(16, 16)
        r.icon:SetPoint("LEFT", r, "LEFT", 3, 0)
        r.icon:SetTexCoord(0.08, 0.92, 0.08, 0.92)
        r.name = Text(r, 10, th.text, 150)
        r.name:SetPoint("LEFT", r.icon, "RIGHT", 6, 0)
        r.count = Text(r, 10, th.text, 56)
        r.count:SetPoint("LEFT", r, "LEFT", 180, 0)
        r.src = Text(r, 9, th.text, rw - 242)
        r.src:SetPoint("LEFT", r, "LEFT", 240, 0)
        r:SetScript("OnEnter", function(self)
            local l = self.line
            if not l then return end
            self.bg:SetAlpha(0.5)
            GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
            local ok = pcall(GameTooltip.SetHyperlink, GameTooltip, "item:" .. l.item)
            if not ok then GameTooltip:SetText(ItemName(l.item)) end
            GameTooltip:AddLine(T("Needed: %d (%d per set)"):format(l.target, l.per), 1, 1, 1)
            GameTooltip:AddLine(T("%s carries %d; all your bots %d"):format(R.BotName(l.user), l.userHas, l.allHave), 0.8, 0.8, 0.8)
            for _, g in ipairs(l.gives) do
                GameTooltip:AddLine(T("%s hands over %d"):format(R.BotName(g.bot), g.count), 1, 0.8, 0.3)
            end
            if l.buyCount > 0 then
                GameTooltip:AddLine(T("%s buys %d for %s"):format(R.BotName(l.buyBot), l.buyCount, K.Money(l.copper)), 0.4, 0.8, 1)
                if l.yd > 0 then GameTooltip:AddLine(T("Vendor %d yd from you"):format(l.yd), 0.6, 0.8, 1) end
            end
            if l.cut ~= "" then GameTooltip:AddLine(T("Cut by: %s"):format(T(CUT[l.cut] or l.cut)), 1, 0.5, 0.3) end
            if l.missing > 0 then GameTooltip:AddLine(T("Still missing: %d"):format(l.missing), 1, 0.3, 0.3) end
            GameTooltip:Show()
        end)
        t.lines[i] = r
    end
    t.planNote = UI().NewText(lines, 10, th.muted)
    t.planNote:SetPoint("TOPLEFT", lines, "TOPLEFT", 0, -4)
    t.planNote:SetWidth(rw)
    t.planNote:SetJustifyH("LEFT")
    t.extra = UI().NewText(t, 9, th.muted)
    t.extra:SetPoint("TOPLEFT", lines, "BOTTOMLEFT", 0, -6)
    t.extra:SetWidth(rw)
    t.extra:SetJustifyH("LEFT")
    t.extra:SetWordWrap(true)
end

local function SourceText(l)
    local s = SOURCE[l.source] or SOURCE.n
    local c = Col(s[2])
    local text = K.Hex(c) .. T(s[1]) .. "|r"
    if l.source == "t" and #l.gives > 0 then
        local parts = {}
        for _, g in ipairs(l.gives) do parts[#parts + 1] = R.BotName(g.bot) .. " " .. g.count end
        text = text .. ": " .. table.concat(parts, ", ")
    elseif l.buyCount > 0 then
        text = text .. ": " .. R.BotName(l.buyBot) .. " " .. l.buyCount .. "  ·  " .. K.Money(l.copper)
    end
    if l.missing > 0 then text = text .. "  " .. K.Hex(UI().THEME.bad) .. T("missing %d"):format(l.missing) .. "|r" end
    if l.cut ~= "" then text = text .. "  (" .. T(CUT[l.cut] or l.cut) .. ")" end
    return text
end

local function RefreshSupplies(t)
    local th = UI().THEME
    local feats = cs.camp and cs.camp.features or {}
    local max = math.max(0, #feats - S_ROWS)
    if cs.supplyOffset > max then cs.supplyOffset = max end
    for i, r in ipairs(t.feats) do
        local f = feats[i + cs.supplyOffset]
        r.feature = f
        if f then
            local sets = cs.pick[f.spell]
            r.name:SetText(SpellName(f.spell))
            r.tick:SetShown(sets ~= nil)
            r.sets:SetText(sets and ("x" .. sets) or "")
            r.minus:SetShown(sets ~= nil)
            r.plus:SetShown(sets ~= nil)
            r.on = sets ~= nil
            r.bg:SetAlpha(r.on and 1 or 0)
            r:Show()
        else
            r:Hide()
        end
    end
    local note
    if not cs.camp then
        note = cs.campFail and R.AnswerText(cs.campFail) or T("Asking the server...")
    elseif #feats == 0 then
        note = T("The server knows no camp feature.")
    end
    t.featNote:SetText(note or "")
    t.featNote:SetShown(note ~= nil)
    for n, b in ipairs(t.reserve) do b.active = (n == cs.reserve); UI().Paint(b) end

    local plan = cs.plan
    if plan then
        local age = math.floor(Now() - (plan.at or Now()))
        t.sum:SetText(T("Plan #%d  ·  reserve %dx  ·  buys for %s, %d stacks  ·  %d s old"):format(plan.id, plan.reserve,
            K.Money(plan.copper), plan.stacks, age))
    else
        t.sum:SetText(T("No plan yet: pick features on the left, then Plan."))
    end
    local lines = plan and plan.lines or {}
    local lmax = math.max(0, #lines - L_ROWS)
    if cs.lineOffset > lmax then cs.lineOffset = lmax end
    for i, r in ipairs(t.lines) do
        local l = lines[i + cs.lineOffset]
        r.line = l
        if l then
            K.SetIconTex(r.icon, K.ItemIcon(l.item))
            r.name:SetText(ItemName(l.item))
            r.count:SetText(l.allHave .. " / " .. l.target)
            local c = l.missing > 0 and th.bad or (l.allHave >= l.target and th.ok or th.text)
            r.count:SetTextColor(c[1], c[2], c[3])
            r.src:SetText(SourceText(l))
            r:Show()
        else
            r:Hide()
        end
    end
    t.planNote:SetText(plan and #lines == 0 and T("The picked features need no materials.") or "")
    local extra = {}
    for _, x in ipairs(plan and plan.refused or {}) do
        extra[#extra + 1] = K.Hex(th.bad) .. SpellName(x.spell) .. ": " .. ReasonText(x.why) .. "|r"
    end
    for _, tl in ipairs(plan and plan.tools or {}) do
        if not tl.has then
            extra[#extra + 1] = T("%s: the placing bot lacks the tool %s"):format(SpellName(tl.spell), ToolNames({ tl }))
        end
    end
    if plan then
        local gives = false
        for _, l in ipairs(lines) do if #l.gives > 0 then gives = true end end
        if gives then extra[#extra + 1] = T("Hand-overs: pick the item on the giving bot's Inventory page, then Give.") end
        if #lines > L_ROWS then extra[#extra + 1] = T("Scroll for more") end
    end
    t.extra:SetText(table.concat(extra, "\n"))
    local buys = false
    for _, l in ipairs(lines) do if l.buyCount > 0 then buys = true end end
    K.Enable(t.buy, plan ~= nil and buys)
    K.Enable(t.buyGather, plan ~= nil)
end

---------------------------------------------------------------------------------------------------- Adventure
local A_ROWS, A_ROW_H, A_NAME_W, A_CELL = 10, 24, 150, 30

local function MarkTip(cell)
    local b, key = cell.bot, cell.key
    if not b then return end
    local th = UI().THEME
    GameTooltip:SetOwner(cell, "ANCHOR_RIGHT")
    GameTooltip:SetText(R.BotName(b.bot) .. ": " .. T(CHECK[key][1]))
    local m = MARK[cell.mark]
    GameTooltip:AddLine(m and T(m[2]) or T("Not needed for this bot."), 1, 1, 1, true)
    if key == "repair" then
        GameTooltip:AddLine(T("Durability %s%%"):format(b.dur), 0.8, 0.8, 0.8)
        if b.repair > 0 then GameTooltip:AddLine(T("Repair costs %s"):format(K.Money(b.repair)), 0.8, 0.8, 0.8) end
        if b.repairAt then GameTooltip:AddLine(T("Repair vendor %d yd away"):format(b.repairAt.yd), 0.6, 0.8, 1) end
        if b.gold then GameTooltip:AddLine(T("Not enough gold."), 1, 0.3, 0.3) end
    elseif key == "bagroom" then
        GameTooltip:AddLine(T("Free bag slots: %d"):format(b.free), 0.8, 0.8, 0.8)
    elseif key == "tools" then
        for _, tl in ipairs(b.tools) do GameTooltip:AddLine(T("Missing tool: %s"):format(ItemName(tl.item)), 1, 0.5, 0.3) end
    elseif key == "camp" then
        GameTooltip:AddLine(T("Camp features it cannot place: %d"):format(b.campMissing), 0.8, 0.8, 0.8)
    else
        local s = b.stock[key]
        if s then
            GameTooltip:AddLine(T("Has %d (wants at least %d, buys up to %d)"):format(s.have, s.low, s.stock), 0.8, 0.8, 0.8, true)
            if s.buy > 0 and s.item > 0 then GameTooltip:AddLine(T("Buys %d x %s"):format(s.buy, ItemName(s.item)), 0.4, 0.8, 1) end
            if s.yd > 0 then GameTooltip:AddLine(T("Vendor %d yd away"):format(s.yd), 0.6, 0.8, 1) end
        end
    end
    GameTooltip:AddLine(T("Gold: %s"):format(K.Money(b.copper)), 0.9, 0.8, 0.4)
    GameTooltip:Show()
end

local function BuildAdventure(t)
    local th = UI().THEME
    local banner = K.Box(t, th.header)
    banner:SetPoint("TOPLEFT", t, "TOPLEFT", 0, 0)
    banner:SetSize(K.FULL_W, 52)
    banner.icon = banner:CreateTexture(nil, "ARTWORK")
    banner.icon:SetSize(36, 36)
    banner.icon:SetPoint("LEFT", banner, "LEFT", 8, 0)
    banner.icon:SetTexCoord(0.08, 0.92, 0.08, 0.92)
    banner.title = Text(banner, 16, th.gold, K.FULL_W - 60)
    banner.title:SetPoint("TOPLEFT", banner.icon, "TOPRIGHT", 10, -1)
    banner.desc = Text(banner, 10, th.muted, K.FULL_W - 60)
    banner.desc:SetPoint("TOPLEFT", banner.title, "BOTTOMLEFT", 0, -4)
    t.banner = banner
    t.campLine = Text(t, 9, th.text, K.FULL_W)
    t.campLine:SetPoint("TOPLEFT", t, "TOPLEFT", 0, -58)

    -- the table head: Bot, nine check icons, durability, run
    local hy = -76
    local hb = K.Static(Text(t, 9, th.muted, A_NAME_W), "Bot")
    hb:SetPoint("TOPLEFT", t, "TOPLEFT", 6, hy - 4)
    for i, key in ipairs(R.PREP_CHECKS) do
        local h = CreateFrame("Frame", nil, t)
        h:SetSize(A_CELL, 20)
        h:SetPoint("TOPLEFT", t, "TOPLEFT", A_NAME_W + (i - 1) * A_CELL, hy)
        local ic = h:CreateTexture(nil, "ARTWORK")
        ic:SetSize(18, 18)
        ic:SetPoint("CENTER")
        K.SetIconTex(ic, I .. CHECK[key][2])
        h:EnableMouse(true)
        h:SetScript("OnEnter", function(self) UI().ShowTip(self, T(CHECK[key][1]), nil, th.gold) end)
        h:SetScript("OnLeave", function() if GameTooltip then GameTooltip:Hide() end end)
    end
    local cx = A_NAME_W + #R.PREP_CHECKS * A_CELL + 10
    local hd = K.Static(Text(t, 9, th.muted, 80), "Durability")
    hd:SetPoint("TOPLEFT", t, "TOPLEFT", cx, hy - 4)
    local hr = K.Static(Text(t, 9, th.muted, 120), "Run")
    hr:SetPoint("TOPLEFT", t, "TOPLEFT", cx + 84, hy - 4)

    local list = CreateFrame("Frame", nil, t)
    list:SetPoint("TOPLEFT", t, "TOPLEFT", 0, hy - 24)
    list:SetSize(K.FULL_W, A_ROWS * A_ROW_H)
    list:EnableMouseWheel(true)
    list:SetScript("OnMouseWheel", function(_, delta) cs.prepOffset = math.max(0, cs.prepOffset - delta); Refresh() end)
    t.rows = {}
    for i = 1, A_ROWS do
        local r = Row(list, K.FULL_W, A_ROW_H)
        r:SetPoint("TOPLEFT", list, "TOPLEFT", 0, -(i - 1) * A_ROW_H)
        r:EnableMouse(false)
        r.name = Text(r, 10, th.text, A_NAME_W - 10)
        r.name:SetPoint("LEFT", r, "LEFT", 6, 0)
        r.cells = {}
        for c, key in ipairs(R.PREP_CHECKS) do
            local cell = CreateFrame("Frame", nil, r)
            cell:SetSize(A_CELL, A_ROW_H - 2)
            cell:SetPoint("LEFT", r, "LEFT", A_NAME_W + (c - 1) * A_CELL, 0)
            cell.key = key
            cell.tex = cell:CreateTexture(nil, "ARTWORK")
            cell.tex:SetSize(16, 16)
            cell.tex:SetPoint("CENTER")
            cell.dash = Text(cell, 10, th.muted)
            cell.dash:SetPoint("CENTER")
            cell.dash:SetText("-")
            cell:EnableMouse(true)
            cell:SetScript("OnEnter", MarkTip)
            cell:SetScript("OnLeave", function() if GameTooltip then GameTooltip:Hide() end end)
            r.cells[c] = cell
        end
        r.dur = Text(r, 10, th.text, 80)
        r.dur:SetPoint("LEFT", r, "LEFT", cx, 0)
        r.run = Text(r, 9, th.muted, K.FULL_W - cx - 88)
        r.run:SetPoint("LEFT", r, "LEFT", cx + 84, 0)
        t.rows[i] = r
    end
    t.note = Text(list, 10, th.muted, K.FULL_W)
    t.note:SetPoint("TOPLEFT", list, "TOPLEFT", 6, -4)
    t.legend = Text(t, 9, th.muted, K.FULL_W)
    t.legend:SetPoint("TOPLEFT", list, "BOTTOMLEFT", 6, -4)
    t.legend:SetText(T("Green: fine  ·  Yellow: the bot fetches it  ·  Red: only you can  ·  -: not needed  ·  Mouse over a mark: details"))

    t.prepare = K.IconButton(t, 220, 28, "Prepare for Adventure", UI().GREEN, I .. "INV_Misc_Map_01",
        "Every bot with a yellow mark walks to the repair vendor and the vendors of this map, repairs, buys and comes back.", Prepare)
    t.prepare:SetPoint("BOTTOMLEFT", t, "BOTTOMLEFT", 0, 0)
    t.withPlan = K.Button(t, 190, 28, "With plan purchases", UI().TEAL,
        "Also runs the buys of your last supply plan (Supplies) with the same bots.", function() cs.withPlan = not cs.withPlan; Refresh() end)
    t.withPlan.isSegment = true
    t.withPlan:SetPoint("LEFT", t.prepare, "RIGHT", 6, 0)
    t.stop = K.IconButton(t, 120, 28, "Stop", UI().GREY, I .. "Spell_ChargeNegative",
        "Stops every preparation run of yours; what was bought stays bought.", function() Stop(true) end)
    t.stop:SetPoint("LEFT", t.withPlan, "RIGHT", 6, 0)
end

local function RefreshAdventure(t)
    local th = UI().THEME
    local p = cs.prep
    local st = p and CAMP[p.status]
    if st then
        local c = Col(st[2])
        t.banner.title:SetText(T(st[1]))
        t.banner.title:SetTextColor(c[1], c[2], c[3])
        t.banner.desc:SetText(T(st[3]))
        K.SetIconTex(t.banner.icon, I .. (p.status == "equipped" and "Spell_Fire_Fire" or p.status == "ready" and "INV_Misc_Map_01"
            or "INV_Misc_QuestionMark"))
    else
        t.banner.title:SetText(p and tostring(p.status) or "")
        t.banner.desc:SetText(not p and (cs.prepFail and R.AnswerText(cs.prepFail) or T("Asking the server...")) or "")
        K.SetIconTex(t.banner.icon, I .. "INV_Misc_QuestionMark")
    end
    local c = p and p.camp
    if c then
        local parts = {}
        parts[#parts + 1] = c.fire > 0 and T("Campfire: %d / %d features"):format(c.placed, c.limit) or T("No campfire where you stand")
        if c.plan > 0 then
            parts[#parts + 1] = T("Plan #%d: %d lines, %d to supply, %d missing (%d s old)"):format(c.plan, c.planLines, c.toSupply,
                c.missing, c.planAge)
            parts[#parts + 1] = T("planned features %d, at your fire %d"):format(c.planned, c.plannedPlaced)
        else
            parts[#parts + 1] = T("No supply plan (Supplies)")
        end
        t.campLine:SetText(table.concat(parts, "  ·  "))
    else
        t.campLine:SetText("")
    end

    local bots = p and p.bots or {}
    local max = math.max(0, #bots - A_ROWS)
    if cs.prepOffset > max then cs.prepOffset = max end
    local running = false
    for i, r in ipairs(t.rows) do
        local b = bots[i + cs.prepOffset]
        if b then
            r.name:SetText(R.BotName(b.bot))
            for ci, cell in ipairs(r.cells) do
                local m = b.marks[ci]
                cell.bot, cell.mark = b, m
                local mk = MARK[m]
                cell.tex:SetShown(mk ~= nil)
                if mk then cell.tex:SetTexture(mk[1]) end
                cell.dash:SetShown(mk == nil)
            end
            local dc = b.dur <= 25 and th.bad or (b.dur <= 50 and UI().AMBER or th.ok)
            r.dur:SetText(b.dur .. "%")
            r.dur:SetTextColor(dc[1], dc[2], dc[3])
            local run = b.run == "prep" and T("preparing") or b.run == "supply" and T("buying") or ""
            if b.orders > 0 then run = (run ~= "" and (run .. "  ·  ") or "") .. T("%d craft orders"):format(b.orders) end
            if #b.jobs > 0 then run = (run ~= "" and (run .. "  ·  ") or "") .. T("places %s"):format(SpellName(b.jobs[1])) end
            r.run:SetText(run)
            if b.run then running = true end
            r:Show()
        else
            for _, cell in ipairs(r.cells) do cell.bot = nil end
            r:Hide()
        end
    end
    t.note:SetText(p and #bots == 0 and T("None of your bots is logged in as a bot.") or "")
    t.withPlan.active = cs.withPlan
    UI().Paint(t.withPlan)
    K.Enable(t.prepare, p ~= nil and #bots > 0)
    K.Enable(t.stop, running)
end

---------------------------------------------------------------------------------------------------- the section
local function ShowTab(key)
    cs.tab, cs.msg = key, nil
    Refresh()
    RequestTab()
end

local function Build(p)
    local th = UI().THEME
    p.tabBtns, p.tabs = {}, {}
    for i, def in ipairs(TABS) do
        local b = K.IconButton(p, 170, TAB_H, def.label, th.gold, def.icon, def.tip, function() ShowTab(def.key) end)
        b.isSegment = true
        b:SetPoint("TOPLEFT", p, "TOPLEFT", (i - 1) * 174, 0)
        p.tabBtns[def.key] = b
        local t = CreateFrame("Frame", nil, p)
        t:SetPoint("TOPLEFT", p, "TOPLEFT", 0, -BODY_TOP)
        t:SetSize(K.FULL_W, BODY_H)
        t:Hide()
        p.tabs[def.key] = t
    end
    BuildManager(p.tabs.manager)
    BuildSupplies(p.tabs.supplies)
    BuildAdventure(p.tabs.adventure)

    -- the last answer, then the progress lines
    p.msg = Text(p, 10, th.muted, K.FULL_W)
    p.msg:SetPoint("BOTTOMLEFT", p, "BOTTOMLEFT", 0, EVENT_LINES * 13 + 10)
    local line = UI().Tex(p, "ARTWORK", th.border)
    line:SetHeight(1)
    line:SetPoint("BOTTOMLEFT", p, "BOTTOMLEFT", 0, EVENT_LINES * 13 + 4)
    line:SetPoint("BOTTOMRIGHT", p, "BOTTOMRIGHT", 0, EVENT_LINES * 13 + 4)
    p.events = {}
    for i = 1, EVENT_LINES do
        local fs = Text(p, 9, th.text, K.FULL_W)
        fs:SetPoint("BOTTOMLEFT", p, "BOTTOMLEFT", 0, (EVENT_LINES - i) * 13)
        p.events[i] = fs
    end
end

function Refresh()
    local p = Frame()
    if not p then return end
    local th = UI().THEME
    for key, b in pairs(p.tabBtns) do b.active = (key == cs.tab); UI().Paint(b) end
    for key, t in pairs(p.tabs) do t:SetShown(key == cs.tab) end
    if cs.tab == "manager" then RefreshManager(p.tabs.manager)
    elseif cs.tab == "supplies" then RefreshSupplies(p.tabs.supplies)
    else RefreshAdventure(p.tabs.adventure) end

    local c = cs.msgColor or th.muted
    p.msg:SetText(cs.msg or "")
    p.msg:SetTextColor(c[1], c[2], c[3])
    for i, fs in ipairs(p.events) do
        local e = R.events[i]
        if e then
            local text, step = EventText(e)
            local col = (step == "failed") and th.bad or (FINAL[step] and th.ok) or th.text
            fs:SetText(text)
            fs:SetTextColor(col[1], col[2], col[3])
        else
            fs:SetText(i == 1 and T("No progress yet: what the bots do on their way shows here.") or "")
            fs:SetTextColor(th.muted[1], th.muted[2], th.muted[3])
        end
    end
end

-- a push came in: the lines here; the final steps also in the chat; the open tab asked again once the bot is done
R.onEvent = function(e)
    local text, step = EventText(e)
    if FINAL[step] and ns.Print then ns.Print(text) end
    local f = Frame()
    if f and f:IsVisible() then
        Refresh()
        if FINAL[step] then K.After(1, RequestTab) end
    end
end

ns.Manager.AddSection("camp", {
    every = 10,
    build = Build,
    refresh = function() Refresh() end,
    request = function() RequestTab() end,
}, "Camp", I .. "Spell_Fire_Fire",
    "Your camp: the features your bots can place (Place It Here), the supplies they need, and Prepare for Adventure.")
