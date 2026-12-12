-- ForeverGM Panel — server spell search and a client-validated class spell index.
-- Names and icons come from the installed WoW client; commands are handled by ForeverCore.

local ADDON, ns = ...
local C = ns.C
local T = function(s) return ns.T(s) end
local I = "Interface\\Icons\\"

local CLASSES = {
    { value = 1, key = "Warrior" }, { value = 2, key = "Paladin" }, { value = 3, key = "Hunter" },
    { value = 4, key = "Rogue" }, { value = 5, key = "Priest" }, { value = 7, key = "Shaman" },
    { value = 8, key = "Mage" }, { value = 9, key = "Warlock" }, { value = 11, key = "Druid" },
}
local CLASS_KEY = {}
for _, class in ipairs(CLASSES) do CLASS_KEY[class.value] = class.key end

-- Classic professions: skill line, rank spells (Apprentice, Journeyman, Expert, Artisan), whether
-- ".learn all recipes" has anything to teach. The English key is the name the server command matches.
local PROF_MAX = 300
local PROFESSIONS = {
    { skill = 171, key = "Alchemy",        primary = true, recipes = true, ranks = { 2259, 3101, 3464, 11611 }, icon = "Trade_Alchemy" },
    { skill = 164, key = "Blacksmithing",  primary = true, recipes = true, ranks = { 2018, 3100, 3538, 9785 },  icon = "Trade_BlackSmithing" },
    { skill = 333, key = "Enchanting",     primary = true, recipes = true, ranks = { 7411, 7412, 7413, 13920 }, icon = "Trade_Engraving" },
    { skill = 202, key = "Engineering",    primary = true, recipes = true, ranks = { 4036, 4037, 4038, 12656 }, icon = "Trade_Engineering" },
    { skill = 182, key = "Herbalism",      primary = true,                 ranks = { 2366, 2368, 3570, 11993 }, icon = "Spell_Nature_NatureTouchGrow" },
    { skill = 165, key = "Leatherworking", primary = true, recipes = true, ranks = { 2108, 3104, 3811, 10662 }, icon = "Trade_LeatherWorking" },
    { skill = 186, key = "Mining",         primary = true,                 ranks = { 2575, 2576, 3564, 10248 }, icon = "Trade_Mining" },
    { skill = 393, key = "Skinning",       primary = true,                 ranks = { 8613, 8617, 8618, 10768 }, icon = "INV_Misc_Pelt_Wolf_01" },
    { skill = 197, key = "Tailoring",      primary = true, recipes = true, ranks = { 3908, 3909, 3910, 12180 }, icon = "Trade_Tailoring" },
    { skill = 185, key = "Cooking",                        recipes = true, ranks = { 2550, 3102, 3413, 18260 }, icon = "INV_Misc_Food_15" },
    { skill = 129, key = "First Aid",                      recipes = true, ranks = { 3273, 3274, 7924, 10846 }, icon = "Spell_Holy_SealOfSacrifice" },
    { skill = 356, key = "Fishing",                                        ranks = { 7620, 7731, 7732, 18248 }, icon = "Trade_Fishing" },
}

local function SpellInfo(id)
    local name, icon
    if C_Spell and C_Spell.GetSpellInfo then
        local ok, info = pcall(C_Spell.GetSpellInfo, id)
        if ok and type(info) == "table" and info.name then
            name, icon = info.name, info.iconID or info.originalIconID
        end
    end
    if not name and GetSpellInfo then
        name, _, icon = GetSpellInfo(id)
    end
    if not icon and C_Spell and C_Spell.GetSpellTexture then
        local ok, texture = pcall(C_Spell.GetSpellTexture, id)
        if ok then icon = texture end
    end
    return name, icon
end

ns.AddPage({
    key = "spells", icon = I .. "Spell_Holy_MagicalSentry", label = "Spells & Talents",
    tip = "Search server spells or browse the class spell list.",
    build = function(f)
        local LEFT_W = 318
        local mode, classId, selected, targetMode = "search", 1, nil, "self"
        local query = ""
        local RefreshList, ShowDetails, UpdateAction, pRecipientDD

        local searchTab = ns.Button(f, 100, 26, "Global Search", "normal")
        searchTab:SetPoint("TOPLEFT", 0, 0)
        local classTab = ns.Button(f, 100, 26, "Class Library", "normal")
        classTab:SetPoint("LEFT", searchTab, "RIGHT", 9, 0)
        local profTab = ns.Button(f, 100, 26, "Professions", "normal")
        profTab:SetPoint("LEFT", classTab, "RIGHT", 9, 0)
        profTab.tipTitle, profTab.tipText = "Professions", "Learn, max out or remove professions for you or the player you currently target. Works for bots, too."

        local box = ns.Input(f, LEFT_W - 92, 26, "Spell name or ID")
        box:SetPoint("TOPLEFT", 0, -34)
        local go = ns.Button(f, 86, 26, "Search", "primary")
        go:SetPoint("LEFT", box, "RIGHT", 6, 0)

        local classDD = ns.Dropdown(f, LEFT_W, 24, CLASSES, function() return classId end, function(v)
            classId = v
            query = box:Value()
            RefreshList()
        end)
        classDD:SetPoint("TOPLEFT", 0, -34)
        classDD.tipTitle, classDD.tipText = "Class", "Shows client-known trainer and class-quest spells for this class."
        classDD:Hide()

        local list = ns.List(f, LEFT_W, ns.PAGE_H - 144, {
            rowH = 36,
            empty = function()
                if mode == "class" then return T("No matching class spells are available in this client.") end
                local state = ns.LookupState("spell")
                if state.state == "searching" then return T("Searching ...") end
                if state.state == "empty" then return T("Nothing found. Try a shorter part of the name.") end
                return T("Search the server for a spell name or ID.")
            end,
            onSelect = function(item)
                selected = item.rec
                ShowDetails()
            end,
        })
        list:SetPoint("TOPLEFT", 0, -66)
        local status = ns.Text(f, 10, C.muted)
        status:SetPoint("TOPLEFT", list, "BOTTOMLEFT", 2, -5)
        status:SetWidth(LEFT_W - 4)

        local rightW = ns.PAGE_W - LEFT_W - 12
        local card = ns.Card(f, rightW, ns.PAGE_H)
        card:SetPoint("TOPLEFT", LEFT_W + 12, 0)
        local iconFrame = ns.Card(card, 72, 72)
        iconFrame:SetPoint("TOPLEFT", 12, -12)
        local icon = iconFrame:CreateTexture(nil, "ARTWORK")
        icon:SetPoint("CENTER")
        icon:SetSize(60, 60)
        ns.SetIcon(icon, I .. "INV_Misc_QuestionMark")
        local name = ns.Text(card, 16, C.text)
        name:SetPoint("TOPLEFT", iconFrame, "TOPRIGHT", 12, -8)
        name:SetWidth(rightW - 122)
        local sub = ns.Text(card, 11, C.muted)
        sub:SetPoint("TOPLEFT", name, "BOTTOMLEFT", 0, -8)
        sub:SetWidth(rightW - 122)
        local note = ns.Text(card, 10, C.muted, "Names and icons follow the WoW client language. Panel labels update immediately when you switch the panel language. Search talents globally; learning a spell does not allocate talent points.")
        note:SetPoint("TOPLEFT", 14, -104)
        note:SetWidth(rightW - 28)
        note:SetWordWrap(true)
        note:SetHeight(72)

        local sep = ns.Tex(card, "ARTWORK", C.border)
        sep:SetHeight(1)
        sep:SetPoint("TOPLEFT", 12, -190)
        sep:SetPoint("TOPRIGHT", -12, -190)
        local targetTitle = ns.Text(card, 11, C.text, "Learn for")
        targetTitle:SetPoint("TOPLEFT", 14, -210)
        local recipients = { { value = "self", key = "Me" }, { value = "target", key = "Current target" } }
        local recipientDD = ns.Dropdown(card, 170, 26, recipients, function() return targetMode end, function(v)
            targetMode = v
            if pRecipientDD then pRecipientDD:Refresh() end
            UpdateAction()
        end)
        recipientDD:SetPoint("TOPLEFT", 14, -232)
        local learn = ns.Button(card, rightW - 28, 34, "Learn Spell", "primary", I .. "Spell_Holy_SurgeOfLight")
        learn:SetPoint("TOPLEFT", 14, -278)
        learn.tipTitle, learn.tipText = "Learn Spell", "The server teaches the selected spell to you or the player you currently target."
        learn.onClick = function()
            if not selected then return end
            local who
            if targetMode == "target" then
                who = ns.TargetName()
                if not who then ns.PrintT("Target a player first."); return end
            else
                local currentPlayerTarget = ns.TargetName()
                if currentPlayerTarget and currentPlayerTarget ~= UnitName("player") then
                    ns.PrintT("Clear your player target first to learn this spell yourself.")
                    return
                end
                who = UnitName("player")
            end
            local id, expectedName = selected.id, who
            local cmd = ".learn " .. id
            ns.Confirm({
                title = T("Teach this spell?"),
                text = T("Learn %s for %s? The current target will be checked again before sending."):format(selected.name, who),
                cmd = cmd,
                icon = selected.icon,
                okKey = "Learn Spell",
                accept = function()
                    if targetMode == "target" then
                        local current = ns.TargetName()
                        if not current or current ~= expectedName then
                            ns.PrintT("Your target changed. Select the intended player and try again.")
                            return
                        end
                    else
                        local currentPlayerTarget = ns.TargetName()
                        if currentPlayerTarget and currentPlayerTarget ~= UnitName("player") then
                            ns.PrintT("Clear your player target first to learn this spell yourself.")
                            return
                        end
                    end
                    ns.Run(cmd)
                end,
            })
        end

        -- every spell of the class list for the recipient's own class: all ranks, every level
        local learnAll = ns.Button(card, rightW - 28, 34, "Learn All Class Spells", "normal", I .. "INV_Misc_Book_11")
        learnAll:SetPoint("TOPLEFT", learn, "BOTTOMLEFT", 0, -10)
        learnAll.tipTitle = "Learn All Class Spells"
        learnAll.tipText = "Teaches every spell of the class list (all ranks, every level) to you or the player you currently target. The recipient's own class is used; talents are not included."
        local allNote = ns.Text(card, 10, C.muted, "Uses the recipient's own class. Spells you already know are skipped.")
        allNote:SetPoint("TOPLEFT", learnAll, "BOTTOMLEFT", 2, -8)
        allNote:SetWidth(rightW - 32)
        allNote:SetWordWrap(true)

        -- who gets the spells right now: name and unit, or nil (with a chat hint) when the target rules say no
        local function Recipient(quiet)
            if targetMode == "target" then
                local who = ns.TargetName()
                if not who then if not quiet then ns.PrintT("Target a player first.") end; return end
                return who, "target"
            end
            local currentPlayerTarget = ns.TargetName()
            if currentPlayerTarget and currentPlayerTarget ~= UnitName("player") then
                if not quiet then ns.PrintT("Clear your player target first to learn this spell yourself.") end
                return
            end
            return UnitName("player"), "player"
        end

        local function KnowsSpell(id)
            if IsPlayerSpell then
                local ok, known = pcall(IsPlayerSpell, id)
                if ok and known then return true end
            end
            if IsSpellKnown then
                local ok, known = pcall(IsSpellKnown, id)
                if ok and known then return true end
            end
            return false
        end

        learnAll.onClick = function()
            local who, unit = Recipient()
            if not who then return end
            local _, _, recipientClass = UnitClass(unit)
            local data = recipientClass and ns.CLASS_SPELLS and ns.CLASS_SPELLS[recipientClass]
            if not data or #data == 0 then ns.PrintT("There is no class spell list for this class."); return end
            local rows, seen, skipped = {}, {}, 0
            for _, pair in ipairs(data) do
                local id, level = pair[1], pair[2]
                if not seen[id] and SpellInfo(id) then          -- only spells this client knows, as in the class list
                    seen[id] = true
                    if unit == "player" and KnowsSpell(id) then
                        skipped = skipped + 1
                    else
                        rows[#rows + 1] = { id = id, level = level or 0 }
                    end
                end
            end
            if #rows == 0 then ns.PrintT("%s already knows every spell of the class list.", who); return end
            table.sort(rows, function(a, b)          -- low ranks first
                if a.level ~= b.level then return a.level < b.level end
                return a.id < b.id
            end)
            local cmds = {}
            for i, r in ipairs(rows) do cmds[i] = ".learn " .. r.id end
            local className = T(CLASS_KEY[recipientClass] or "Class")
            local text = T("Teach all %d %s spells (every rank, every level) to %s? The current target will be checked again before sending."):format(#rows, className, who)
            if skipped > 0 then text = text .. " " .. T("%d already known spells are skipped."):format(skipped) end
            ns.Confirm({
                title = T("Teach all class spells?"),
                text = text,
                cmd = (".learn <id>  × %d"):format(#cmds),
                icon = I .. "INV_Misc_Book_11",
                okKey = "Learn All Class Spells",
                accept = function()
                    local whoNow, unitNow = Recipient()
                    if not whoNow then return end
                    local _, _, classNow = UnitClass(unitNow)
                    if whoNow ~= who or classNow ~= recipientClass then
                        ns.PrintT("Your target changed. Select the intended player and try again.")
                        return
                    end
                    local sent = ns.SendMany(cmds, (".learn … × %d"):format(#cmds))
                    if sent > 0 then ns.PrintT("Sent %d learn commands for %s.", sent, who) end
                end,
            })
        end

        ------------------------------------------------------------------------------------ professions
        -- own right-hand card, shown instead of the spell card while the Professions tab is open
        local profCard = ns.Card(f, rightW, ns.PAGE_H)
        profCard:SetPoint("TOPLEFT", LEFT_W + 12, 0)
        profCard:Hide()
        local pIconFrame = ns.Card(profCard, 72, 72)
        pIconFrame:SetPoint("TOPLEFT", 12, -12)
        local pIcon = pIconFrame:CreateTexture(nil, "ARTWORK")
        pIcon:SetPoint("CENTER")
        pIcon:SetSize(60, 60)
        ns.SetIcon(pIcon, I .. "INV_Misc_QuestionMark")
        local pName = ns.Text(profCard, 16, C.text)
        pName:SetPoint("TOPLEFT", pIconFrame, "TOPRIGHT", 12, -8)
        pName:SetWidth(rightW - 122)
        local pSub = ns.Text(profCard, 11, C.muted)
        pSub:SetPoint("TOPLEFT", pName, "BOTTOMLEFT", 0, -8)
        pSub:SetWidth(rightW - 122)
        local pSkill = ns.Text(profCard, 11, C.gold)
        pSkill:SetPoint("TOPLEFT", pSub, "BOTTOMLEFT", 0, -6)
        pSkill:SetWidth(rightW - 122)
        local pNote = ns.Text(profCard, 10, C.muted, "Learning ignores the limit of two primary professions. Removing a profession also deletes its skill and all of its recipes. Works for players and bots.")
        pNote:SetPoint("TOPLEFT", 14, -104)
        pNote:SetWidth(rightW - 28)
        pNote:SetWordWrap(true)
        pNote:SetHeight(72)
        local pSep = ns.Tex(profCard, "ARTWORK", C.border)
        pSep:SetHeight(1)
        pSep:SetPoint("TOPLEFT", 12, -190)
        pSep:SetPoint("TOPRIGHT", -12, -190)
        local pTargetTitle = ns.Text(profCard, 11, C.text, "Apply to")
        pTargetTitle:SetPoint("TOPLEFT", 14, -210)
        pRecipientDD = ns.Dropdown(profCard, 170, 26, recipients, function() return targetMode end, function(v)
            targetMode = v
            recipientDD:Refresh()
            UpdateAction()
        end)
        pRecipientDD:SetPoint("TOPLEFT", 14, -232)

        -- 1) get the profession (Apprentice, skill 1)
        local learnBtn = ns.Button(profCard, rightW - 28, 34, "Learn Profession", "primary", I .. "Spell_Holy_SurgeOfLight")
        learnBtn:SetPoint("TOPLEFT", 14, -278)
        learnBtn.tipTitle = "Learn Profession"
        learnBtn.tipText = "Teaches the profession at Apprentice rank (skill 1). Use Set Level or Max to raise it."
        -- 2) raise it: a typed level or straight to the maximum
        local BTN_W = math.floor((rightW - 28 - 90 - 12) / 2)
        local levelBox = ns.Input(profCard, 90, 30, "Skill level", true)
        levelBox:SetPoint("TOPLEFT", learnBtn, "BOTTOMLEFT", 0, -10)
        if levelBox.SetMaxLetters then levelBox:SetMaxLetters(3) end
        local setBtn = ns.Button(profCard, BTN_W, 30, "Set Level", "normal")
        setBtn:SetPoint("LEFT", levelBox, "RIGHT", 6, 0)
        setBtn.tipTitle = "Set Level"
        setBtn.tipText = "Learns the ranks this level needs (Apprentice 75, Journeyman 150, Expert 225, Artisan 300) and sets the skill to the level you typed."
        local maxBtn = ns.Button(profCard, BTN_W, 30, "Max (300)", "normal")
        maxBtn:SetPoint("LEFT", setBtn, "RIGHT", 6, 0)
        maxBtn.tipTitle = "Max Out"
        maxBtn.tipText = "Teaches every rank of this profession (Apprentice to Artisan) and raises the skill to 300."
        local recipesBtn = ns.Button(profCard, rightW - 28, 34, "Max Out + All Recipes", "normal", I .. "INV_Scroll_03")
        recipesBtn:SetPoint("TOPLEFT", levelBox, "BOTTOMLEFT", 0, -10)
        recipesBtn.tipTitle = "Max Out + All Recipes"
        recipesBtn.tipText = "Learns every rank, sets the skill to 300 and also teaches every recipe of this profession that the server knows."
        local removeBtn = ns.Button(profCard, rightW - 28, 34, "Remove Profession", "danger", I .. "Spell_Shadow_SacrificialShield")
        removeBtn:SetPoint("TOPLEFT", recipesBtn, "BOTTOMLEFT", 0, -10)
        removeBtn.tipTitle = "Remove Profession"
        removeBtn.tipText = "Removes this profession together with its skill and all of its recipes."
        local pHint = ns.Text(profCard, 10, C.muted, "Gathering professions and Fishing have no recipes to learn.")
        pHint:SetPoint("TOPLEFT", removeBtn, "BOTTOMLEFT", 2, -8)
        pHint:SetWidth(rightW - 32)
        pHint:SetWordWrap(true)

        -- the GM commands act on the selected unit: "self" needs no other unit targeted at all
        -- (.unlearn and .learn all recipes refuse an NPC target instead of falling back to you)
        local function ProfRecipient(quiet)
            if targetMode == "target" then
                local who = ns.TargetName()
                if not who then if not quiet then ns.PrintT("Target a player first.") end; return end
                return who, "target"
            end
            if UnitExists("target") and not UnitIsUnit("target", "player") then
                if not quiet then ns.PrintT("Clear your target first to apply this to yourself.") end
                return
            end
            return UnitName("player"), "player"
        end

        local function ProfName(p)
            return (SpellInfo(p.ranks[1])) or T(p.key)
        end

        -- your own skill in this profession from the client's skill list: rank, max (nil when not learned)
        local function OwnSkill(p, localName)
            if not GetNumSkillLines or not GetSkillLineInfo then return end
            local ok, n = pcall(GetNumSkillLines)
            if not ok or type(n) ~= "number" then return end
            for i = 1, n do
                local ok2, sName, isHeader, _, rank, _, _, maxRank = pcall(GetSkillLineInfo, i)
                if ok2 and sName and not isHeader and (sName == localName or sName == p.key) then
                    return rank, maxRank
                end
            end
        end

        local function ProfRows()
            local out = {}
            for _, p in ipairs(PROFESSIONS) do
                local pname, picon = SpellInfo(p.ranks[1])
                out[#out + 1] = { key = "prof" .. p.skill, id = p.skill, prof = p, name = pname or T(p.key),
                    icon = picon or (I .. p.icon), source = "prof" }
            end
            return out
        end

        local function ProfSub(rec)
            local kind = rec.prof.primary and "Primary profession · Skill %d" or "Secondary profession · Skill %d"
            return T(kind):format(rec.prof.skill)
        end

        -- kind: "learn" (Apprentice only), "level" (ranks up to the tier of level, then that level),
        -- "max" (all ranks, 300), "recipes" (max + every recipe), "remove"
        local function ProfCommands(kind, p, unit, level)
            local cmds = {}
            if kind == "learn" then
                cmds[1] = ".learn " .. p.ranks[1]
                return cmds
            end
            if kind == "remove" then
                -- the first rank carries the skill: learning it again (if needed) and unlearning it with
                -- "all" removes every rank, the skill line and all recipes, however the skill was gained
                if not (unit == "player" and KnowsSpell(p.ranks[1])) then cmds[#cmds + 1] = ".learn " .. p.ranks[1] end
                cmds[#cmds + 1] = ".unlearn " .. p.ranks[1] .. " all"
                return cmds
            end
            level = level or PROF_MAX
            local needed = math.min(#p.ranks, math.max(1, math.ceil(level / 75)))   -- 75 skill per rank
            for i = 1, needed do
                local id = p.ranks[i]
                if not (unit == "player" and KnowsSpell(id)) then cmds[#cmds + 1] = ".learn " .. id end
            end
            if kind == "level" then
                -- no max given: the server keeps the cap the learned ranks gave (at least this level)
                cmds[#cmds + 1] = (".setskill %d %d"):format(p.skill, level)
            else
                cmds[#cmds + 1] = (".setskill %d %d %d"):format(p.skill, PROF_MAX, PROF_MAX)
            end
            if kind == "recipes" then cmds[#cmds + 1] = ".learn all recipes " .. p.key end
            return cmds
        end

        local function RunProf(kind)
            if not selected or selected.source ~= "prof" then return end
            local p, pname = selected.prof, selected.name
            local who, unit = ProfRecipient()
            if not who then return end
            if kind == "remove" and unit == "player" and not OwnSkill(p, pname) and not KnowsSpell(p.ranks[1]) then
                ns.PrintT("You have not learned this profession.")
                return
            end
            local level
            if kind == "level" then
                level = tonumber(levelBox:Value())
                if not level or level < 1 or level > PROF_MAX then
                    ns.PrintT("Enter a skill level from 1 to 300.")
                    return
                end
                level = math.floor(level)
                levelBox:ClearFocus()
            end
            if kind == "learn" and unit == "player" and (KnowsSpell(p.ranks[1]) or OwnSkill(p, pname)) then
                ns.PrintT("You already know this profession.")
                return
            end
            local cmds = ProfCommands(kind, p, unit, level)
            local title, text, okKey
            if kind == "learn" then
                title, okKey = T("Learn this profession?"), "Learn Profession"
                text = T("Teach %s to %s? The current target will be checked again before sending."):format(pname, who)
            elseif kind == "level" then
                title, okKey = T("Set the skill level?"), "Set Level"
                text = T("Set %s for %s to %d? Missing ranks are learned first. The current target will be checked again before sending."):format(pname, who, level)
            elseif kind == "remove" then
                title, okKey = T("Remove this profession?"), "Remove Profession"
                text = T("Remove %s from %s? The skill and all of its recipes are deleted. The current target will be checked again before sending."):format(pname, who)
            elseif kind == "recipes" then
                title, okKey = T("Max out and learn all recipes?"), "Max Out + All Recipes"
                text = T("Teach %s (all ranks) and every recipe to %s and set the skill to %d? The current target will be checked again before sending."):format(pname, who, PROF_MAX)
            else
                title, okKey = T("Max out this profession?"), "Max Out"
                text = T("Teach %s (all ranks) to %s and set the skill to %d? The current target will be checked again before sending."):format(pname, who, PROF_MAX)
            end
            ns.Confirm({
                title = title,
                text = text,
                cmd = table.concat(cmds, "  ·  "),
                icon = selected.icon,
                danger = kind == "remove",
                okKey = okKey,
                accept = function()
                    local whoNow = ProfRecipient()
                    if not whoNow then return end
                    if whoNow ~= who then
                        ns.PrintT("Your target changed. Select the intended player and try again.")
                        return
                    end
                    local sent = ns.SendMany(cmds, cmds[#cmds])
                    if sent > 0 then ns.PrintT("Sent %d profession commands for %s.", sent, who) end
                end,
            })
        end
        learnBtn.onClick = function() RunProf("learn") end
        setBtn.onClick = function() RunProf("level") end
        levelBox.onEnter = function() RunProf("level") end
        maxBtn.onClick = function() RunProf("max") end
        recipesBtn.onClick = function() RunProf("recipes") end
        removeBtn.onClick = function() RunProf("remove") end

        local function ShowProfDetails()
            if not selected or selected.source ~= "prof" then
                ns.SetIcon(pIcon, I .. "INV_Misc_QuestionMark")
                pName:SetText(T("Choose a profession from the list."))
                pSub:SetText("")
                pSkill:SetText("")
                return
            end
            ns.SetIcon(pIcon, selected.icon)
            pName:SetText(selected.name)
            pSub:SetText(ProfSub(selected))
            local who, unit = ProfRecipient(true)
            if unit == "player" then
                local rank, maxRank = OwnSkill(selected.prof, selected.name)
                if rank then
                    pSkill:SetText(T("Your skill: %d / %d"):format(rank, maxRank or 0))
                else
                    pSkill:SetText(T("You have not learned this profession."))
                end
            elseif who then
                pSkill:SetText(T("The skill of %s is not visible here."):format(who))
            else
                pSkill:SetText("")
            end
        end

        local function ClientSpellRows()
            local out, seen = {}, {}
            local data = ns.CLASS_SPELLS and ns.CLASS_SPELLS[classId] or {}
            local q = (query or ""):lower()
            for _, pair in ipairs(data) do
                local id, level = pair[1], pair[2]
                if not seen[id] then
                    seen[id] = true
                    local spellName, spellIcon = SpellInfo(id)
                    if spellName and (q == "" or spellName:lower():find(q, 1, true) or tostring(id):find(q, 1, true)) then
                        out[#out + 1] = { key = tostring(id), id = id, name = spellName, icon = spellIcon,
                            level = level, class = CLASS_KEY[classId], source = "class" }
                    end
                end
            end
            table.sort(out, function(a, b)
                if (a.level or 0) ~= (b.level or 0) then return (a.level or 0) < (b.level or 0) end
                return a.name:lower() < b.name:lower()
            end)
            return out
        end

        RefreshList = function()
            if mode == "prof" then
                local items = {}
                for _, rec in ipairs(ProfRows()) do
                    items[#items + 1] = { key = rec.key, rec = rec, icon = rec.icon, title = rec.name,
                        sub = ProfSub(rec), color = C.text }
                end
                list:SetItems(items)
                ns.SetLabel(status, "%d professions. Names and icons come from the WoW client.", #items)
            elseif mode == "class" then
                local rows = ClientSpellRows()
                local items = {}
                for _, rec in ipairs(rows) do
                    items[#items + 1] = { key = rec.key, rec = rec, icon = rec.icon, title = rec.name,
                        sub = T("Level %d · ID %d"):format(rec.level or 0, rec.id), color = C.text }
                end
                list:SetItems(items)
                ns.SetLabel(status, "%d class spells shown. Talent point allocation is not included.", #items)
            else
                local state = ns.LookupState("spell")
                local items = {}
                for _, rec in ipairs(state.results) do
                    local clientName, spellIcon = SpellInfo(tonumber(rec.id))
                    local displayName = clientName or rec.name or ("#" .. rec.id)
                    items[#items + 1] = { key = tostring(rec.id), rec = { id = tonumber(rec.id), name = displayName,
                        icon = spellIcon, source = "server" }, icon = spellIcon, title = displayName,
                        sub = "ID " .. rec.id, color = C.text }
                end
                list:SetItems(items)
                if state.state == "searching" then
                    ns.SetLabel(status, "Searching ... %d so far", #items)
                elseif state.state == "done" then
                    ns.SetLabel(status, "%d server results.", #items)
                else
                    ns.SetLabel(status, "Global search uses the ForeverCore server database.")
                end
            end
            UpdateAction()
        end

        ShowDetails = function()
            card:SetShown(mode ~= "prof")
            profCard:SetShown(mode == "prof")
            if mode == "prof" then
                ShowProfDetails()
                UpdateAction()
                return
            end
            if not selected then
                icon:SetTexture(I .. "INV_Misc_QuestionMark")
                name:SetText(T("Choose a spell from the list."))
                sub:SetText("")
                UpdateAction()
                return
            end
            if selected.icon then icon:SetTexture(selected.icon) else ns.SetIcon(icon, I .. "INV_Misc_QuestionMark") end
            name:SetText(selected.name or ("#" .. selected.id))
            if selected.source == "class" then
                sub:SetText(T(selected.class) .. " · " .. T("Level %d · ID %d"):format(selected.level or 0, selected.id))
            else
                sub:SetText(T("Server spell · ID %d"):format(selected.id))
            end
            UpdateAction()
        end

        UpdateAction = function()
            local enabled = selected ~= nil
            local currentPlayerTarget = ns.TargetName()
            if targetMode == "target" and not currentPlayerTarget then enabled = false end
            if targetMode == "self" and currentPlayerTarget and currentPlayerTarget ~= UnitName("player") then enabled = false end
            learn:SetDisabled(not enabled)
            learnAll:SetDisabled(Recipient(true) == nil)
            local prof = selected and selected.source == "prof" and selected.prof
            local canProf = prof and ProfRecipient(true) ~= nil
            learnBtn:SetDisabled(not canProf)
            setBtn:SetDisabled(not canProf)
            maxBtn:SetDisabled(not canProf)
            recipesBtn:SetDisabled(not (canProf and prof.recipes))
            removeBtn:SetDisabled(not canProf)
        end

        local function Search()
            query = box:Value()
            if query == "" then ns.PrintT("Type something to search for first."); return end
            box:ClearFocus()
            if query:match("^%d+$") then
                local state = ns.LookupState("spell")
                wipe(state.results); wipe(state.keys)
                ns.AddResult("spell", query, "#" .. query)
                state.state, state.query = "done", query
            else
                ns.Lookup("spell", query)
            end
            RefreshList()
        end

        local function SetMode(value)
            mode = value
            selected = nil
            searchTab:SetActive(mode == "search")
            classTab:SetActive(mode == "class")
            profTab:SetActive(mode == "prof")
            box:SetShown(mode ~= "prof")
            go:SetShown(mode == "search")
            classDD:SetShown(mode == "class")
            box:ClearAllPoints()
            if mode == "class" then
                box:SetPoint("TOPLEFT", 0, -66)
            else
                box:SetPoint("TOPLEFT", 0, -34)
            end
            list:ClearAllPoints()
            if mode == "class" then
                list:SetPoint("TOPLEFT", 0, -98)
            elseif mode == "prof" then
                list:SetPoint("TOPLEFT", 0, -34)
            else
                list:SetPoint("TOPLEFT", 0, -66)
            end
            ShowDetails()
            RefreshList()
        end

        searchTab.onClick = function() SetMode("search") end
        classTab.onClick = function() SetMode("class") end
        profTab.onClick = function() SetMode("prof") end
        go.onClick = Search
        box.onEnter = function(self)
            if mode == "class" then
                query = self:Value()
                self:ClearFocus()
                RefreshList()
            else
                Search()
            end
        end
        box.onChange = function(self, userInput)
            if mode == "class" and userInput then query = self:Value(); RefreshList() end
        end
        ns.On("LOOKUP", function(kind) if kind == "spell" and mode == "search" then RefreshList() end end)
        ns.On("LANG", function()
            classDD:Refresh()
            recipientDD:Refresh()
            pRecipientDD:Refresh()
            if selected and selected.source == "prof" then selected.name = ProfName(selected.prof) end
            if selected and selected.source == "class" then
                local nameNow, iconNow = SpellInfo(selected.id)
                if nameNow then selected.name, selected.icon = nameNow, iconNow end
            end
            ShowDetails()
            RefreshList()
        end)
        ns.On("TARGET", function()
            if mode == "prof" then ShowProfDetails() end
            UpdateAction()
        end)
        -- your own skill line changed (learned, raised, removed): refresh the shown values
        local skillWatch = CreateFrame("Frame", nil, f)
        skillWatch:RegisterEvent("SKILL_LINES_CHANGED")
        skillWatch:SetScript("OnEvent", function()
            if mode == "prof" and f:IsVisible() then ShowProfDetails() end
        end)

        SetMode("search")
    end,
})
