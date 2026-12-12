--[[
ForeverBots Panel: the bot window (TEAM tab -> "Bot Window", or /fbp bots), laid out like the ForeverGM Panel: a header with
counters, a side bar with the sections, a footer.

Sections (side bar):
  My Bots   every companion you own: search, filter (all / online / group), class icon, level, role icon, status, saved mark.
            A box on each row marks it (Shift-click the row does the same); under the list: mark all shown / none, delete the
            marked bots or all of them at once (asks first: type the number). The delete lines go out in paced batches.
            Right: a card with the bot's 3D model (while it is in your group, else its class crest), level, race, class, spec,
            role and status, then the pages:
    Overview  where it is, what it is doing, distance; health / mana / experience; Call / Summon, Go To, Dismiss, Save,
              Regear, Delete with icons
    Inventory bags, worn gear, bank and key ring with every remote action (ForeverBotsPanel_Inventory.lua); Upgrades, Sell
              Junk, Repair. Since 2.11.1 it is the only bag page: the old Gear page (GEAR_REQ) showed the same bags again.
    Quests    its quest log with every objective and progress; Accept, Turn In, Share, Drop
    Spec      its spec and role; give it another role or spec, hand the role back to its talents, re-pick talents
    Class     blessings, totems, aspects, demons, portals ... with the spells' icons
  Saved     the same, only the bots on your saved list
  Alts      the characters of your account: log one in as a bot (it comes to you) or out again (ALTS_REQ / SUMMON / LOGOUT_REQ)
  Overview  your bots in numbers: online, with you, saved, roles in your group, classes

The server requests are ported from the ForeverBots add-on by Karrz (ForeverBots_Windows / _Gear / _Quests / _Spec.lua,
GPL-2.0, see README); the window itself is the panel's own design. Everything is asked with hidden requests
(ForeverBotsPanel_Net.lua); nothing is said in chat.
]]

local ADDON, ns = ...
local M = {}
ns.Manager = M

local function T(s) return ns.T and ns.T(s) or s end
local function Net() return ns.Net end
local function DB() return ns.GetDB and ns.GetDB() or {} end
local function ServerCommand(text) if ns.ServerCommand then ns.ServerCommand(text) end end
local function After(sec, fn) if C_Timer and C_Timer.After then C_Timer.After(sec, fn) end end
local UI                                  -- ns.UI from ForeverBotsPanel.lua, looked up when the window is first built

---------------------------------------------------------------------------------------------------- layout
local W, H = 880, 580                     -- window
local HEAD_H, FOOT_H, TAB_H, PAD = 44, 22, 26, 10
local SIDE_W = 148                        -- side bar with the sections
local LIST_X = SIDE_W + PAD               -- roster column
local LIST_W, ROW_H = 214, 24
local LIST_TOP = HEAD_H + 1 + 62          -- below the search box and the filter chips
local BULK_H = 54                         -- under the roster: mark all / none, delete marked / all
local ROWS = math.floor((H - FOOT_H - PAD - LIST_TOP - BULK_H) / ROW_H)
local PANE_X = LIST_X + LIST_W + PAD + 1  -- right column starts after the divider
local PANE_W = W - PANE_X - 12            -- 485
local BODY_TOP = HEAD_H + 1               -- below the header line
local CARD_H = 82                         -- the picked bot's card
local TABS_TOP = BODY_TOP + PAD + CARD_H + 8
local PANE_TOP = TABS_TOP + TAB_H + 10
local PANE_H = H - FOOT_H - PAD - PANE_TOP
local FULL_W = W - LIST_X - 12            -- a section without the roster (Alts, Overview)

local I = "Interface\\Icons\\"
local CLASS_ICON_TEX = "Interface\\GLUES\\CHARACTERCREATE\\UI-CHARACTERCREATE-CLASSES"
local ROLE_TEX = "Interface\\LFGFrame\\UI-LFG-ICON-PORTRAITROLES"
local ROLE_COORDS = { TANK = { 0, 19 / 64, 22 / 64, 41 / 64 }, HEALER = { 20 / 64, 39 / 64, 1 / 64, 20 / 64 },
                      DPS = { 20 / 64, 39 / 64, 22 / 64, 41 / 64 } }
local ROLE_TEXT = { TANK = "Tank", HEALER = "Healer", DPS = "Damage" }
-- the races by the server's token; the name is the panel's own (in the panel's language, not the client's)
local RACE_NAME = { HUMAN = "Human", ORC = "Orc", DWARF = "Dwarf", NIGHTELF = "Night Elf", UNDEAD = "Undead", TAUREN = "Tauren",
                    GNOME = "Gnome", TROLL = "Troll", GOBLIN = "Goblin", BLOODELF = "Blood Elf", DRAENEI = "Draenei" }

local function ClassName(token)
    for _, c in ipairs(ns.Team and ns.Team.CLASSES or {}) do
        if c.key:upper() == token then return T(c.label) end
    end
    local name = LOCALIZED_CLASS_NAMES_MALE and LOCALIZED_CLASS_NAMES_MALE[token]
    return name or (token and (token:sub(1, 1) .. token:sub(2):lower())) or "?"
end
local function ClassColor(token)
    local c = RAID_CLASS_COLORS and RAID_CLASS_COLORS[token]
    if c then return { c.r or 1, c.g or 1, c.b or 1 } end
    return { 0.8, 0.8, 0.8 }
end
local function Hex(c) return string.format("|cff%02x%02x%02x", c[1] * 255, c[2] * 255, c[3] * 255) end
local function SpecName(id)
    id = tonumber(id)
    if not id or id == 0 or not GetSpecializationInfoByID then return nil end
    local ok, _, name = pcall(GetSpecializationInfoByID, id)
    return ok and type(name) == "string" and name ~= "" and name or nil
end
local function AreaName(id)
    id = tonumber(id)
    if not id or id == 0 then return nil end
    if C_Map and C_Map.GetAreaInfo then
        local ok, name = pcall(C_Map.GetAreaInfo, id)
        if ok and type(name) == "string" and name ~= "" then return name end
    end
    return nil
end
local function RoleText(role) return ROLE_TEXT[role or ""] and T(ROLE_TEXT[role]) or "" end
-- the race's name in the panel's language (the server sends HUMAN, NIGHTELF ...); the client would give its own language
local function RaceName(token)
    local en = RACE_NAME[token or ""]
    if en then return T(en) end
    if not token or token == "" then return nil end
    return token:sub(1, 1) .. token:sub(2):lower()
end
-- Does the panel speak the client's language? Then names from the client fit; else the server's text (its default locale)
-- reads better than a client name in another language.
local function SameLanguage()
    local panel = ns.GetLang and ns.GetLang() or "enUS"
    local client = GetLocale and GetLocale() or "enUS"
    if panel == client then return true end
    local function family(c) return (c:sub(1, 2) == "en" and "en") or (c:sub(1, 2) == "es" and "es") or c end
    return family(panel) == family(client)
end
-- the spec's icon from the client (GetSpecializationInfoByID: id, name, description, icon)
local function SpecIcon(id)
    id = tonumber(id)
    if not id or id == 0 or not GetSpecializationInfoByID then return nil end
    local ok, _, _, _, icon = pcall(GetSpecializationInfoByID, id)
    return ok and icon or nil
end
-- an icon (a path under Interface\Icons that the ForeverGM Panel already uses, or a file id), cut to its inner square
local function SetIconTex(tex, path)
    tex:SetTexture(path or (I .. "INV_Misc_QuestionMark"))
    tex:SetTexCoord(0.08, 0.92, 0.08, 0.92)
end
local function SetClassTex(tex, token)
    local c = CLASS_ICON_TCOORDS and CLASS_ICON_TCOORDS[token or ""]
    tex:SetTexture(CLASS_ICON_TEX)
    if c then tex:SetTexCoord(c[1], c[2], c[3], c[4]); tex:Show() else tex:Hide() end
end
local function SetRoleTex(tex, role)
    local c = ROLE_COORDS[role or ""]
    tex:SetTexture(ROLE_TEX)
    if c then tex:SetTexCoord(c[1], c[2], c[3], c[4]); tex:Show() else tex:Hide() end
end
-- the unit token of a bot in your group (party1, raid7 ...): the 3D model needs it
local function UnitOf(name)
    if not name or not UnitName then return nil end
    local units = {}
    if IsInRaid and IsInRaid() then for i = 1, 40 do units[#units + 1] = "raid" .. i end
    else for i = 1, 4 do units[#units + 1] = "party" .. i end end
    for _, u in ipairs(units) do
        local n = ns.SafeName and ns.SafeName(u)
        if n and n == name then return u end
    end
    return nil
end

---------------------------------------------------------------------------------------------------- widgets
local statics = {}       -- { fs, key } texts that only change with the language
local function Static(fs, key) fs:SetText(T(key)); statics[#statics + 1] = { fs = fs, key = key }; return fs end

-- flat button of the panel; key = English label, tip = English tooltip
-- every button made through the Kit: a label wider than its button gets a smaller font (10 -> 9 -> 8), at creation, on a new
-- label and after a language change (M.Relabel); an icon button's label starts right of the icon
local kitButtons = {}
local function FitKit(b)
    if b.leftLabel then
        if UI.FitLabel then UI.FitLabel(b.label, b:GetWidth() - 38, { 10, 9, 8 }) end
    elseif ns.FitButton then
        ns.FitButton(b)
    end
end
local function Button(parent, w, h, key, color, tip, fn)
    local b = UI.MakeButton(parent, w, h, key, color)
    b.tipFn = function(self) UI.ShowTip(self, T(b.labelKey or key), tip and T(tip) or nil, self.color) end
    b.action = fn
    UI.Register(b)
    kitButtons[#kitButtons + 1] = b
    FitKit(b)
    return b
end
local function SetLabel(b, key) b.labelKey = key; b.label:SetText(T(key)); FitKit(b) end
local function Enable(b, on)
    b:EnableMouse(on and true or false)
    b:SetAlpha(on and 1 or 0.4)
end

-- a button with an icon left of its label (GM panel look): actions, side bar, tabs
local function IconButton(parent, w, h, key, color, icon, tip, fn)
    local b = Button(parent, w, h, key, color, tip, fn)
    b.leftLabel = true
    b.icon = b:CreateTexture(nil, "OVERLAY")
    local s = math.min(h - 8, 18)
    b.icon:SetSize(s, s)
    b.icon:SetPoint("LEFT", b, "LEFT", 8, 0)
    SetIconTex(b.icon, icon)
    -- Limit the label width so the icon and text stay within the button.
    b.label:SetWidth(w - 36)
    b.label:SetJustifyH("LEFT")
    b.label:SetWordWrap(false)
    UI.Paint(b)
    FitKit(b)
    return b
end

-- a dark box with a 1px outline: cards, tiles
local function Box(parent, fill)
    local f = CreateFrame("Frame", nil, parent)
    f.bd = UI.Tex(f, "BACKGROUND", UI.THEME.border)
    f.bd:SetAllPoints()
    f.bg = UI.Tex(f, "BORDER", fill or UI.THEME.btn)
    f.bg:SetPoint("TOPLEFT", 1, -1)
    f.bg:SetPoint("BOTTOMRIGHT", -1, 1)
    return f
end

-- a small rounded-looking label: an optional icon or dot, then the text; it sizes itself to the text
local function Pill(parent)
    local f = Box(parent, UI.THEME.header)
    f:SetHeight(18)
    f.icon = f:CreateTexture(nil, "ARTWORK")
    f.icon:SetSize(13, 13)
    f.icon:SetPoint("LEFT", f, "LEFT", 4, 0)
    f.dot = UI.Tex(f, "ARTWORK", UI.THEME.ok)
    f.dot:SetSize(6, 6)
    f.dot:SetPoint("LEFT", f, "LEFT", 7, 0)
    f.text = UI.NewText(f, 9, UI.THEME.text)
    function f:Set(text, color, icon, dot)
        self.icon:SetShown(icon ~= nil)
        if type(icon) == "function" then icon(self.icon) elseif icon then SetIconTex(self.icon, icon) end
        self.dot:SetShown(dot ~= nil)
        if dot then UI.SetTex(self.dot, dot) end
        self.text:ClearAllPoints()
        self.text:SetPoint("LEFT", self, "LEFT", (icon or dot) and 20 or 7, 0)
        self.text:SetText(text or "")
        local c = color or UI.THEME.text
        self.text:SetTextColor(c[1], c[2], c[3])
        self:SetWidth(math.ceil((self.text:GetStringWidth() or 40) + ((icon or dot) and 27 or 14)))
        self:SetShown(text ~= nil and text ~= "")
    end
    return f
end

-- a thin bar with a label left and the value right: health, mana, experience
local function Bar(parent, key, color, width)
    width = width or PANE_W
    local f = CreateFrame("Frame", nil, parent)
    f:SetSize(width, 22)
    f.width = width
    f.label = Static(UI.NewText(f, 9, UI.THEME.muted), key)
    f.label:SetPoint("TOPLEFT", f, "TOPLEFT", 0, 0)
    f.value = UI.NewText(f, 9, UI.THEME.text)
    f.value:SetPoint("TOPRIGHT", f, "TOPRIGHT", 0, 0)
    local track = UI.Tex(f, "BACKGROUND", UI.THEME.btn)
    track:SetPoint("BOTTOMLEFT", f, "BOTTOMLEFT", 0, 2)
    track:SetPoint("BOTTOMRIGHT", f, "BOTTOMRIGHT", 0, 2)
    track:SetHeight(6)
    f.fill = UI.Tex(f, "ARTWORK", color)
    f.fill:SetPoint("BOTTOMLEFT", track, "BOTTOMLEFT", 0, 0)
    f.fill:SetHeight(6)
    function f:Set(cur, max, text)
        local p = (max and max > 0) and math.max(0, math.min(1, cur / max)) or 0
        self.fill:SetWidth(math.max(1, p * self.width))
        self.fill:SetShown(p > 0)
        self.value:SetText(text)
        self:Show()
    end
    return f
end

-- a tile with a small caption over a bigger value: item level, free slots, money; with an icon on the left when given
local function Tile(parent, w, key, color, icon)
    local f = CreateFrame("Frame", nil, parent)
    f:SetSize(w, 34)
    local x = 9
    if icon then
        f.icon = f:CreateTexture(nil, "OVERLAY")
        f.icon:SetSize(22, 22)
        f.icon:SetPoint("LEFT", f, "LEFT", 8, 0)
        SetIconTex(f.icon, icon)
        x = 37
    end
    local bd = UI.Tex(f, "BACKGROUND", UI.THEME.border)
    bd:SetAllPoints()
    local bg = UI.Tex(f, "BORDER", UI.THEME.btn)
    bg:SetPoint("TOPLEFT", 1, -1)
    bg:SetPoint("BOTTOMRIGHT", -1, 1)
    local strip = UI.Tex(f, "ARTWORK", color)
    strip:SetPoint("TOPLEFT", 1, -1)
    strip:SetPoint("BOTTOMLEFT", 1, 1)
    strip:SetWidth(2)
    f.caption = Static(UI.NewText(f, 8, UI.THEME.muted), key)
    f.caption:SetPoint("TOPLEFT", f, "TOPLEFT", x, -5)
    f.value = UI.NewText(f, 11, UI.THEME.text)
    f.value:SetPoint("BOTTOMLEFT", f, "BOTTOMLEFT", x, 5)
    f.value:SetWidth(w - x - 4)
    f.value:SetJustifyH("LEFT")
    f.value:SetWordWrap(false)
    return f
end

-- a section heading inside a page: coloured tick, label, hairline
local function Section(p, y, key, color)
    local s = UI.MakeSection(p, y, key, color)
    s:ClearAllPoints()
    s:SetPoint("TOPLEFT", p, "TOPLEFT", 0, y)
    s:SetPoint("TOPRIGHT", p, "TOPRIGHT", 0, y)
    return s
end

-- an item square: 1px border in the item's quality colour, the icon inset, a count, a hover glow
local function Slot(parent, size)
    local b = CreateFrame("Button", nil, parent)
    b:SetSize(size, size)
    b.bd = UI.Tex(b, "BACKGROUND", UI.THEME.border)
    b.bd:SetAllPoints()
    b.bg = UI.Tex(b, "BORDER", UI.THEME.bg)
    b.bg:SetPoint("TOPLEFT", 1, -1)
    b.bg:SetPoint("BOTTOMRIGHT", -1, 1)
    b.icon = b:CreateTexture(nil, "ARTWORK")
    b.icon:SetPoint("TOPLEFT", 2, -2)
    b.icon:SetPoint("BOTTOMRIGHT", -2, 2)
    b.icon:SetTexCoord(0.08, 0.92, 0.08, 0.92)
    b.hl = UI.Tex(b, "OVERLAY", UI.THEME.text, 0.12)
    b.hl:SetPoint("TOPLEFT", 2, -2)
    b.hl:SetPoint("BOTTOMRIGHT", -2, 2)
    b.hl:Hide()
    b.count = UI.NewText(b, 9, UI.THEME.text)
    b.count:SetPoint("BOTTOMRIGHT", -2, 2)
    b:RegisterForClicks("LeftButtonUp")
    return b
end

-- tabs over the right column: the panel's segment buttons with an icon, the open page lit
local function TabButton(parent, w, key, icon)
    local b = UI.MakeButton(parent, w, TAB_H, key, UI.THEME.gold)
    b.isSegment = true
    b.leftLabel = true
    b.icon = b:CreateTexture(nil, "OVERLAY")
    b.icon:SetSize(16, 16)
    b.icon:SetPoint("LEFT", b, "LEFT", 10, 0)
    SetIconTex(b.icon, icon)
    b.label:SetWidth(w - 36)
    b.label:SetJustifyH("LEFT")
    b.label:SetWordWrap(false)
    UI.Register(b)
    UI.Paint(b)
    return b
end

---------------------------------------------------------------------------------------------------- roster and details data
-- One roster record: "id,name,level,class,race,role,zone,online,hp,mana,dist,intent,rule,group,spec,headless,saved,grouped,specid".
function M.ParseRoster(fields)
    local bots = {}
    local n = tonumber(fields and fields[1]) or 0
    for i = 2, n + 1 do
        local rec = fields[i]
        if type(rec) == "string" then
            local f = { strsplit(",", rec) }
            local b = { id = tonumber(f[1]), name = f[2], level = tonumber(f[3]) or 0, class = f[4], race = f[5], role = f[6],
                        online = f[8] == "1", hp = tonumber(f[9]) or 0, mana = tonumber(f[10]) or 0, dist = tonumber(f[11]) or -1 }
            if f[17] then b.saved = f[17] == "1" end
            if f[18] then b.grouped = f[18] == "1" end
            b.specId = tonumber(f[19])
            if b.id and b.name then bots[#bots + 1] = b end
        end
    end
    -- in your group first, then online, then saved, then the rest; by name inside each
    local function rank(b) return (b.grouped and 0) or (b.online and 1) or (b.saved and 2) or 3 end
    table.sort(bots, function(a, b)
        local ra, rb = rank(a), rank(b)
        if ra ~= rb then return ra < rb end
        return a.name < b.name
    end)
    return bots
end

-- BOT_DETAIL_RESP: "<id>|key=value|key=value...".
local function ParseDetail(fields)
    local d = { id = tonumber(fields and fields[1]) }
    for i = 2, #(fields or {}) do
        local k, v = fields[i]:match("^([%w_]+)=(.*)$")
        if k then d[k] = v end
    end
    return d
end

local function StatusColor(b)
    if b.grouped then return UI.THEME.ok end
    if b.online then return UI.THEME.gold end
    return UI.THEME.muted
end
local function StatusText(b)
    if b.grouped then return T("in your group") end
    if b.online then return T("online") .. ((b.dist and b.dist >= 0) and (", " .. T("%d yd"):format(b.dist)) or "") end
    if b.saved then return T("offline, saved") end
    return T("offline")
end

local win
local RefreshBulk           -- the mark / bulk-delete bar under the roster (defined with the bulk delete below)
M.marked = {}               -- bot id -> true: the rows marked for a bulk delete
M.bots, M.offset, M.selected, M.detail, M.tab = {}, 0, nil, nil, "details"
M.section, M.filter, M.search = "bots", "all", ""
local pages = {}            -- key -> { build, request, refresh, every }
local PAGE_ORDER = { "details", "quests", "spec", "class" }   -- the Inventory page goes in second (M.AddPage)
local PAGE_LABEL = { details = "Overview", quests = "Quests", spec = "Spec", class = "Class" }
local PAGE_ICON = { details = I .. "INV_Misc_Note_01", quests = I .. "INV_Misc_Book_08",
                    spec = I .. "INV_Misc_Book_11", class = I .. "Spell_Holy_MindVision" }
local sections = {}         -- key -> { build, refresh, request, every } for the sections without the roster (alts, stats)

local function SelectedBot()
    for _, b in ipairs(M.bots) do
        if b.id == M.selected then return b end
    end
    return nil
end
M.SelectedBot = SelectedBot

-- the roster as the list shows it: the section (all or saved), the filter chip and the search text
local function Visible()
    local out = {}
    local needle = (M.search or ""):lower()
    for _, b in ipairs(M.bots) do
        local ok = true
        if M.section == "saved" and not b.saved then ok = false end
        if M.filter == "online" and not b.online then ok = false end
        if M.filter == "group" and not b.grouped then ok = false end
        if ok and needle ~= "" and not b.name:lower():find(needle, 1, true) then ok = false end
        if ok then out[#out + 1] = b end
    end
    return out
end

local function Counts()
    local inGroup, online, saved = 0, 0, 0
    for _, b in ipairs(M.bots) do
        if b.grouped then inGroup = inGroup + 1 end
        if b.online then online = online + 1 end
        if b.saved then saved = saved + 1 end
    end
    return online, inGroup, saved
end

-- the counters in the header: bots with you, all bots and online, alts in the world as bots
local function RefreshCounters()
    if not win then return end
    local online, inGroup = Counts()
    win.pWith:Set(T("%d with you"):format(inGroup), UI.THEME.text, nil, inGroup > 0 and UI.THEME.ok or UI.THEME.muted)
    win.pAll:Set(T("%d bots, %d online"):format(#M.bots, online), UI.THEME.text, I .. "INV_Misc_Head_ClockworkGnome_01")
    local alts = M.altsActive
    win.pAlts:Set(alts and T("Alts: %d active"):format(alts) or T("Alts"), UI.THEME.text, I .. "INV_Misc_GroupNeedMore")
    win.pAlts:ClearAllPoints()
    win.pAlts:SetPoint("RIGHT", win.refreshBtn, "LEFT", -10, 0)
    win.pAll:ClearAllPoints()
    win.pAll:SetPoint("RIGHT", win.pAlts, "LEFT", -6, 0)
    win.pWith:ClearAllPoints()
    win.pWith:SetPoint("RIGHT", win.pAll, "LEFT", -6, 0)
end

local function RefreshList()
    if not win then return end
    local list = Visible()
    local max = math.max(0, #list - ROWS)
    if M.offset > max then M.offset = max end
    for i = 1, ROWS do
        local row = win.rows[i]
        local b = list[i + M.offset]
        row.bot = b
        if b then
            local cc = ClassColor(b.class)
            SetClassTex(row.icon, b.class)
            row.icon:SetDesaturated(not b.online)
            UI.SetTex(row.strip, cc)
            row.name:SetText(b.name)
            row.name:SetTextColor(cc[1], cc[2], cc[3])
            row.name:SetAlpha(b.online and 1 or 0.55)
            UI.SetTex(row.dot, StatusColor(b))
            row.lvl:SetText(b.level)
            SetRoleTex(row.role, b.role)
            row.role:SetAlpha(b.online and 1 or 0.5)
            row.star:SetShown(b.saved == true)
            row.sel:SetShown(b.id == M.selected)
            row.selStrip:SetShown(b.id == M.selected)
            row.tick:SetShown(M.marked[b.id] == true)
            row:Show()
        else
            row:Hide()
        end
    end
    win.empty:SetShown(#list == 0)
    win.empty:SetText(#M.bots == 0 and T("You have no bots yet. Add one on the TEAM tab of the panel.")
        or (M.section == "saved" and M.filter == "all" and M.search == "") and T("No bot on your saved list yet: Save on a bot's card puts it there.")
        or T("No bot matches."))
    win.scroll:SetText(#list > ROWS and ((M.offset + 1) .. "-" .. math.min(#list, M.offset + ROWS) .. " / " .. #list) or tostring(#list))
    RefreshCounters()
    if RefreshBulk then RefreshBulk() end
end

-- The picked bot's card: 3D model while it is in your group (the client draws only units it knows), else its class crest;
-- name, level, race and class, then spec, role and status as pills.
local function RefreshHead()
    local hd = win.head
    local b = SelectedBot()
    for _, pl in ipairs({ hd.pSpec, hd.pRole, hd.pStatus, hd.pSaved }) do pl:Hide() end
    if not b then
        hd.name:SetText("")
        hd.sub:SetText(#M.bots == 0 and T("You have no bots yet. Add one on the TEAM tab of the panel.") or T("Pick a bot on the left."))
        hd.model:Hide(); hd.crest:Hide()
        UI.SetTex(hd.frame.bd, UI.THEME.border)
        hd.unit = nil
        return
    end
    local d = (M.detail and M.detail.id == b.id) and M.detail or {}
    local cc = ClassColor(b.class)
    UI.SetTex(hd.frame.bd, cc, 0.8)
    hd.name:SetText(b.name)
    hd.name:SetTextColor(cc[1], cc[2], cc[3])
    local race = RaceName(d.race or b.race)
    hd.sub:SetText(T("Level %s"):format(b.level) .. "  ·  " .. (race and (race .. " ") or "") .. ClassName(b.class))
    -- the model: set again only when the unit changes (SetUnit restarts the animation)
    local unit = b.grouped and UnitOf(b.name) or nil
    if unit then
        if hd.unit ~= unit or hd.unitBot ~= b.id then
            hd.model:ClearModel()
            hd.model:SetUnit(unit)
            if hd.model.SetPortraitZoom then hd.model:SetPortraitZoom(0.85) end
            hd.unit, hd.unitBot = unit, b.id
        end
        hd.model:Show(); hd.crest:Hide()
    else
        hd.unit = nil
        hd.model:Hide()
        SetClassTex(hd.crest, b.class)
        hd.crest:SetDesaturated(not b.online)
    end
    local specId = tonumber(d.spec_id) or b.specId
    local spec = SpecName(specId)
    local x = 0
    local function place(pl)
        if not pl:IsShown() then return end
        pl:ClearAllPoints()
        pl:SetPoint("TOPLEFT", hd.sub, "BOTTOMLEFT", x, -7)
        x = x + pl:GetWidth() + 5
    end
    hd.pSpec:Set(spec, UI.THEME.text, SpecIcon(specId))
    place(hd.pSpec)
    if ROLE_COORDS[b.role or ""] then
        hd.pRole:Set(RoleText(b.role), UI.THEME.text, function(tex) SetRoleTex(tex, b.role); end)
        place(hd.pRole)
    end
    hd.pStatus:Set(StatusText(b), StatusColor(b), nil, StatusColor(b))
    place(hd.pStatus)
    if b.saved then
        hd.pSaved:Set(T("Saved"), UI.THEME.gold, function(tex) tex:SetTexture("Interface\\TargetingFrame\\UI-RaidTargetingIcon_1"); tex:SetTexCoord(0, 1, 0, 1) end)
        place(hd.pSaved)
    end
end

local function RefreshTab()
    if not win then return end
    RefreshHead()
    local pg = pages[M.tab]
    if pg and pg.refresh then pg.refresh(SelectedBot()) end
end

local function RequestTab()
    local pg = pages[M.tab]
    if pg and pg.request then pg.request(SelectedBot()) end
end

function M.RequestRoster()
    Net().Request("ROSTER_REQ", { "1" }, function(fields, why)
        if not win then return end
        if not fields then
            win.count:SetText("|cffe05555" .. T("No answer from the server (%s)."):format(tostring(why)) .. "|r")
            return
        end
        M.bots = M.ParseRoster(fields)
        -- marks of bots that are gone (deleted) are dropped
        local alive = {}
        for _, b in ipairs(M.bots) do alive[b.id] = true end
        for id in pairs(M.marked) do if not alive[id] then M.marked[id] = nil end end
        win.count:SetText("")
        local before = M.selected
        if M.selected and not SelectedBot() then M.selected, M.detail = nil, nil end
        if not M.selected and M.bots[1] then M.selected = M.bots[1].id end
        RefreshList()
        RefreshTab()
        if M.selected ~= before then RequestTab() end
    end)
end

local function ShowTab(key)
    if not win then return end
    M.tab = key
    for k, pane in pairs(win.panes) do
        if k == key then pane:Show() else pane:Hide() end
    end
    for k, b in pairs(win.tabs) do
        b.active = (k == key)
        UI.Paint(b)
    end
    win.tDetail = 0
    RefreshTab()
    RequestTab()
end

local function Select(id)
    M.selected, M.detail = id, nil
    RefreshList()
    RefreshTab()
    RequestTab()
end

-- A button's ".bot" line, then a fresh roster a moment later so the window shows what it did.
local function BotLine(verb)
    local b = SelectedBot()
    if not b then return end
    ServerCommand(".bot " .. verb .. " " .. b.name)
    After(1.5, M.RequestRoster)
end

-- An order to the picked bot without chat, then the open page again once the bot has had time to act.
local function Order(verb, ...)
    local bot = SelectedBot()
    if not (bot and bot.online) then return end
    Net().Cmd(bot.name, verb, ...)
    After(1.5, function() RequestTab(); M.RequestRoster() end)
end

-- For the other files of the add-on (ForeverBotsPanel_Inventory.lua, _Camp.lua: the remote management pages): the window's
-- building blocks and a way in. Filled at load; the blocks read ns.UI when they are called (the window is built later).
M.Kit = {
    T = T, After = After, Static = Static, Button = Button, SetLabel = SetLabel, Enable = Enable, IconButton = IconButton,
    Box = Box, Pill = Pill, Bar = Bar, Tile = Tile, Section = Section, Slot = Slot, SetIconTex = SetIconTex,
    SetClassTex = SetClassTex, SetRoleTex = SetRoleTex, ClassColor = ClassColor, ClassName = ClassName, Hex = Hex, Order = Order,
    SelectedBot = SelectedBot, RefreshTab = RefreshTab, RequestTab = RequestTab,
    PANE_W = PANE_W, PANE_H = PANE_H, FULL_W = FULL_W, I = I,
    FULL_H = H - FOOT_H - PAD - (BODY_TOP + PAD + 4),   -- a section's height (the frame ShowSection shows)
}
function M.Kit.Win() return win end
function M.Kit.UI() return UI end

-- A page for the picked bot, before the window is built: def = { build(p), refresh(bot), request(bot), every }. at: its place among
-- the tabs (none: right of the others).
function M.AddPage(key, def, label, icon, at)
    if pages[key] then return end
    pages[key] = def
    table.insert(PAGE_ORDER, math.min(at or #PAGE_ORDER + 1, #PAGE_ORDER + 1), key)
    PAGE_LABEL[key], PAGE_ICON[key] = label, icon
end

-- Only a key of the client's table is ours: assigning StaticPopupDialogs itself taints every pop-up the client shows.
StaticPopupDialogs.FBPANEL_MGR_DELETE = {
    text = "%s", button1 = YES or "Yes", button2 = NO or "No",
    OnAccept = function(_, data) if data then ServerCommand(".bot delete " .. data); After(1.5, M.RequestRoster) end end,
    timeout = 0, whileDead = true, hideOnEscape = true, preferredIndex = 3,
}
StaticPopupDialogs.FBPANEL_MGR_DROPQUEST = {
    text = "%s", button1 = YES or "Yes", button2 = NO or "No",
    OnAccept = function(_, data) if data then Order("drop", "quest", data) end end,
    timeout = 0, whileDead = true, hideOnEscape = true, preferredIndex = 3,
}

---------------------------------------------------------------------------------------------------- bulk delete
-- The server takes ".bot delete" for one name at a time (it refuses "all" on purpose), so many bots mean many lines. It also
-- mutes a player for 10 s after 10 chat lines, or 100 add-on messages, that come without a pause of about a second between
-- them (ChatFlood.*). So:
--   grouped: hidden add-on messages from a timer, BULK_CHUNK lines, then a pause of BULK_PAUSE seconds, and on;
--   alone:   the client lets a whisper to yourself go only from a click: BULK_SOLO lines per click of "Continue", which waits
--            BULK_SOLO_WAIT seconds between two clicks.
-- Bots in your group go last: deleting them may end the group, and the lines before still go out as add-on messages.
local BULK_CHUNK, BULK_GAP, BULK_PAUSE = 25, 0.25, 3
local BULK_SOLO, BULK_SOLO_WAIT = 8, 2.5
local bulk                  -- the running delete: { names, i, sent, failed, mode = "auto" | "click", readyAt, inChunk }

local function MarkedList()
    local out = {}
    for _, b in ipairs(M.bots) do if M.marked[b.id] then out[#out + 1] = b end end
    return out
end

local function BulkLines(bots)
    local names = {}
    for _, b in ipairs(bots) do if not b.grouped then names[#names + 1] = b.name end end
    for _, b in ipairs(bots) do if b.grouped then names[#names + 1] = b.name end end
    return names
end

local function BulkFinish(stopped)
    local b = bulk
    if not b then return end
    bulk = nil
    if ns.PrintT then
        if stopped then ns.PrintT("Bulk delete stopped: %d of %d delete orders sent.", b.sent, #b.names)
        else ns.PrintT("Bulk delete done: %d of %d delete orders sent.", b.sent, #b.names) end
    end
    wipe(M.marked)
    After(2, M.RequestRoster)
    if RefreshBulk then RefreshBulk() end
end

local BulkStep
local function BulkLater(sec)
    local b = bulk
    After(sec, function() if bulk == b then BulkStep(false) end end)
end

-- one step: grouped, one line and the next one planned; alone, one batch (only from a click)
BulkStep = function(fromClick)
    local b = bulk
    if not b then return end
    if b.i > #b.names then BulkFinish(false) return end
    if ns.ChatLocked and ns.ChatLocked() then
        -- in combat the client blocks chat and add-on lines from add-on code: wait it out
        if fromClick and ns.PrintT then ns.PrintT("Not possible in combat. The bulk delete waits.") end
        if b.mode == "auto" then BulkLater(2) end
        RefreshBulk()
        return
    end
    local channel = Net().Channel()
    if channel == "WHISPER" then
        b.mode = "click"
        if not fromClick or GetTime() < b.readyAt then RefreshBulk() return end
        local n = 0
        while b.i <= #b.names and n < BULK_SOLO do
            local ok = ns.Team.SendLineNow(".bot delete " .. b.names[b.i])
            if not ok then b.failed = b.failed + 1 end
            if ok then b.sent = b.sent + 1 end
            b.i, n = b.i + 1, n + 1
        end
        b.readyAt = GetTime() + BULK_SOLO_WAIT
        if b.i > #b.names then BulkFinish(false) return end
        After(BULK_SOLO_WAIT + 0.05, function() if RefreshBulk then RefreshBulk() end end)
        After(1.5, M.RequestRoster)
        RefreshBulk()
        return
    end
    b.mode = "auto"
    local ok, code = ns.Team.SendLineNow(".bot delete " .. b.names[b.i])
    if not ok and (code == 3 or code == 8) then BulkLater(1) return end      -- the client's own throttle: same line again
    if ok then b.sent = b.sent + 1 else b.failed = b.failed + 1 end
    b.i = b.i + 1
    b.inChunk = b.inChunk + 1
    if b.i > #b.names then BulkFinish(false) return end
    if b.inChunk >= BULK_CHUNK then
        b.inChunk = 0
        M.RequestRoster()
        BulkLater(BULK_PAUSE)
    else
        BulkLater(BULK_GAP)
    end
    RefreshBulk()
end

-- starts a run; runs from the confirmation's click, so alone the first batch goes out at once
local function BulkStart(names)
    if bulk or #names == 0 then return end
    bulk = { names = names, i = 1, sent = 0, failed = 0, inChunk = 0, readyAt = 0, mode = "auto" }
    BulkStep(true)
end

-- the confirmation: type the number of bots, then Delete (a misclick must not cost 200 characters)
local function BulkPopupParts(self)
    local eb = self.editBox or (self.GetEditBox and self:GetEditBox())
    local b1 = self.button1 or (self.GetButton1 and self:GetButton1())
    return eb, b1
end
local function BulkTyped(self, data)
    local eb = BulkPopupParts(self)
    return eb and data and strtrim(eb:GetText() or "") == tostring(#data.names)
end
StaticPopupDialogs.FBPANEL_MGR_BULKDELETE = {
    text = "%s", button1 = DELETE or "Delete", button2 = CANCEL or "Cancel",
    hasEditBox = 1, maxLetters = 5,
    OnShow = function(self)
        local eb, b1 = BulkPopupParts(self)
        if eb then eb:SetText(""); eb:SetFocus() end
        if b1 then b1:Disable() end
    end,
    EditBoxOnTextChanged = function(eb, data)
        local parent = eb:GetParent()
        local _, b1 = BulkPopupParts(parent)
        if b1 then if BulkTyped(parent, data) then b1:Enable() else b1:Disable() end end
    end,
    EditBoxOnEnterPressed = function(eb, data)
        local parent = eb:GetParent()
        if BulkTyped(parent, data) then
            parent:Hide()
            BulkStart(data.names)
        end
    end,
    EditBoxOnEscapePressed = function(eb) eb:GetParent():Hide() end,
    OnAccept = function(self, data) if BulkTyped(self, data) then BulkStart(data.names) end end,
    timeout = 0, whileDead = true, hideOnEscape = true, preferredIndex = 3,
}

local function AskBulkDelete(bots)
    if bulk then return end
    if #bots == 0 then if ns.PrintT then ns.PrintT("Mark the bots to delete first: the box on each row, or Mark All.") end return end
    local names = BulkLines(bots)
    local text = T("Delete %d bots for good? The characters and their gear are gone.\nType %d to confirm."):format(#names, #names)
    if Net().Channel() == "WHISPER" and #names > BULK_SOLO then
        text = text .. "\n\n" .. T("You are not in a group: the lines go out %d per click of Continue. With a bot in your group it runs by itself.")
            :format(BULK_SOLO)
    end
    StaticPopup_Show("FBPANEL_MGR_BULKDELETE", text, nil, { names = names })
end

-- the bar under the roster: counts and labels follow the marks and a running delete
RefreshBulk = function()
    if not win or not win.bulkBar then return end
    local bar = win.bulkBar
    local marked = #MarkedList()
    bar.count:SetText(T("%d marked"):format(marked))
    if bulk then
        local left = #bulk.names - bulk.i + 1
        if bulk.mode == "click" then
            local ready = GetTime() >= bulk.readyAt
            bar.del.label:SetText(T("Continue (%d left)"):format(left))
            Enable(bar.del, ready)
        else
            bar.del.label:SetText(T("Deleting ... %d left"):format(left))
            Enable(bar.del, false)
        end
        bar.all.label:SetText(T("Stop"))
        Enable(bar.all, true)
        Enable(bar.markAll, false); Enable(bar.markNone, false)
    else
        bar.del.label:SetText(T("Delete Marked (%d)"):format(marked))
        Enable(bar.del, marked > 0)
        bar.all.label:SetText(T("Delete All (%d)"):format(#M.bots))
        Enable(bar.all, #M.bots > 0)
        Enable(bar.markAll, #M.bots > 0); Enable(bar.markNone, marked > 0)
    end
end

local function BuildBulkBar(f, view, Visible)
    local th = UI.THEME
    local bar = CreateFrame("Frame", nil, view)
    bar:SetPoint("TOPLEFT", f, "TOPLEFT", LIST_X, -(LIST_TOP + ROWS * ROW_H + 4))
    bar:SetSize(LIST_W, BULK_H - 6)
    local half = math.floor((LIST_W - 4) / 2)
    bar.markAll = Button(bar, 74, 22, "Mark All", th.gold, "Marks every bot the list shows now (search and filter count).", function()
        for _, b in ipairs(Visible()) do M.marked[b.id] = true end
        RefreshList()
    end)
    bar.markAll:SetPoint("TOPLEFT", bar, "TOPLEFT", 0, 0)
    bar.markNone = Button(bar, 54, 22, "None", th.gold, "Takes every mark off.", function()
        wipe(M.marked)
        RefreshList()
    end)
    bar.markNone:SetPoint("LEFT", bar.markAll, "RIGHT", 4, 0)
    bar.count = UI.NewText(bar, 9, th.muted)
    bar.count:SetPoint("LEFT", bar.markNone, "RIGHT", 6, 0)
    bar.count:SetPoint("RIGHT", bar, "RIGHT", 0, 0)
    bar.count:SetJustifyH("RIGHT")
    bar.count:SetWordWrap(false)
    bar.del = Button(bar, half, 24, "Delete Marked", UI.RED, "Deletes every marked bot for good (asks first). Alone, the lines go out a few per click of Continue.", function()
        if bulk then BulkStep(true) else AskBulkDelete(MarkedList()) end
    end)
    bar.del.labelKey = nil      -- the label carries a number: RefreshBulk writes it
    bar.del:SetPoint("TOPLEFT", bar.markAll, "BOTTOMLEFT", 0, -4)
    bar.all = Button(bar, LIST_W - half - 4, 24, "Delete All", UI.RED, "Deletes every bot you own for good (asks first). While a bulk delete runs: stops it.", function()
        if bulk then BulkFinish(true) else AskBulkDelete(M.bots) end
    end)
    bar.all.labelKey = nil
    bar.all:SetPoint("LEFT", bar.del, "RIGHT", 4, 0)
    win.bulkBar = bar
    RefreshBulk()
end

---------------------------------------------------------------------------------------------------- details page
local function RequestDetail()
    local b = SelectedBot()
    if not (b and b.online) then return end
    local id = b.id
    Net().Request("BOT_DETAIL_REQ", { tostring(id) }, function(fields)
        if not fields or M.selected ~= id then return end
        M.detail = ParseDetail(fields)
        RefreshTab()
    end)
end

pages.details = {
    request = RequestDetail,
    build = function(p)
        -- three tiles: where, what it is doing, how far away
        local tw = math.floor((PANE_W - 2 * 6) / 3)
        p.tZone = Tile(p, tw, "Where", UI.THEME.gold, I .. "INV_Misc_Map_01")
        p.tZone:SetPoint("TOPLEFT", p, "TOPLEFT", 0, 0)
        p.tDoing = Tile(p, tw, "Doing", UI.TEAL, I .. "Ability_Tracking")
        p.tDoing:SetPoint("TOPLEFT", p.tZone, "TOPRIGHT", 6, 0)
        p.tDist = Tile(p, PANE_W - 2 * (tw + 6), "Distance", UI.VIOLET, I .. "Ability_Rogue_Sprint")
        p.tDist:SetPoint("TOPLEFT", p.tDoing, "TOPRIGHT", 6, 0)
        -- health, mana, experience in a card
        p.card = Box(p)
        p.card:SetPoint("TOPLEFT", p, "TOPLEFT", 0, -44)
        p.card:SetSize(PANE_W, 100)
        local bw = PANE_W - 24
        p.hp = Bar(p.card, "Health", UI.GREEN, bw)
        p.hp:SetPoint("TOPLEFT", p.card, "TOPLEFT", 12, -10)
        p.mana = Bar(p.card, "Mana", UI.BLUE, bw)
        p.mana:SetPoint("TOPLEFT", p.hp, "BOTTOMLEFT", 0, -8)
        p.xp = Bar(p.card, "Experience", UI.VIOLET, bw)
        p.xp:SetPoint("TOPLEFT", p.mana, "BOTTOMLEFT", 0, -8)
        p.offline = UI.NewText(p, 10, UI.THEME.muted)
        p.offline:SetPoint("TOPLEFT", p, "TOPLEFT", 0, -2)
        p.offline:SetWidth(PANE_W)
        p.offline:SetJustifyH("LEFT")
        -- the bot's own buttons with icons, three a row at the bottom
        Section(p, -158, "ACTIONS", UI.THEME.gold)
        local w3 = math.floor((PANE_W - 2 * 4) / 3)
        p.b = {
            call = IconButton(p, w3, 30, "Call", UI.GREEN, I .. "Spell_Shadow_Teleport", "Offline: logs the bot in and brings it to your group. Online: brings it to you.", function()
                local b = SelectedBot()
                if b then BotLine(b.online and "summon" or "call") end
            end),
            go = IconButton(p, w3, 30, "Go To", UI.VIOLET, I .. "Spell_Arcane_Blink", "Takes you to the bot (the other way round from Summon). Not in combat, dead or on a flight path.", function() BotLine("goto") end),
            dismiss = IconButton(p, w3, 30, "Dismiss", UI.AMBER, I .. "Ability_Stealth", "Takes the bot out of your group and logs it out. Its gear is kept.", function() BotLine("dismiss") end),
            save = IconButton(p, w3, 30, "Save", UI.TEAL, I .. "INV_Letter_15", "Puts the bot on your saved list (Call Saved brings the list), or takes it off.", function()
                local b = SelectedBot()
                if b then BotLine(b.saved and "unsave" or "save") end
            end),
            regear = IconButton(p, w3, 30, "Regear", UI.BLUE, I .. "INV_Hammer_20", "Re-rolls the bot's gear. Better pieces it already wears stay; replaced ones go to its bags.", function() BotLine("regear") end),
            delete = IconButton(p, w3, 30, "Delete", UI.RED, I .. "Spell_Shadow_DeathScream", "Deletes the bot's character for good (asks first).", function()
                local b = SelectedBot()
                if b then StaticPopup_Show("FBPANEL_MGR_DELETE", T("Delete %s for good? The character and its gear are gone."):format(b.name), nil, b.name) end
            end),
        }
        p.bw = w3
        p.hint = UI.NewText(p, 9, UI.THEME.muted)
        p.hint:SetPoint("BOTTOMLEFT", p, "BOTTOMLEFT", 0, 0)
        p.hint:SetWidth(PANE_W)
        p.hint:SetJustifyH("LEFT")
    end,
    refresh = function(b)
        local p = win.panes.details
        local d = (b and M.detail and M.detail.id == b.id) and M.detail or {}
        local online = b and b.online
        for _, k in ipairs({ "tZone", "tDoing", "tDist", "card" }) do p[k]:SetShown(online and true or false) end
        p.offline:SetShown(b and not online or false)
        p.offline:SetText(b and not online and T("Offline: call the bot to see its details.") or "")
        if online then
            local hp, hpMax = tonumber(d.hp), tonumber(d.hp_max)
            if hp and hpMax and hpMax > 0 then p.hp:Set(hp, hpMax, ("%d / %d"):format(hp, hpMax))
            else p.hp:Set(b.hp, 100, b.hp .. "%") end
            local mana, manaMax = tonumber(d.mana), tonumber(d.mana_max)
            if mana and manaMax and manaMax > 0 then p.mana:Set(mana, manaMax, ("%d / %d"):format(mana, manaMax)) else p.mana:Hide() end
            local xp, xpMax = tonumber(d.xp), tonumber(d.xp_for_level)
            if xp and xpMax and xpMax > 0 then p.xp:Set(xp, xpMax, ("%d / %d  (%d%%)"):format(xp, xpMax, math.floor(100 * xp / xpMax))) else p.xp:Hide() end
            local where, area = AreaName(d.zone_id), AreaName(d.area_id)
            p.tZone.value:SetText(where and (where .. ((area and area ~= where) and (" · " .. area) or "")) or "-")
            local doing = d.last_rule and d.last_rule ~= "" and d.last_rule ~= "-" and (d.last_rule:gsub("^%a+:", ""):gsub("_", " ")) or nil
            p.tDoing.value:SetText(doing or "-")
            p.tDist.value:SetText((b.dist and b.dist >= 0) and T("%d yd"):format(b.dist) or (b.grouped and T("near you") or "-"))
        end
        p.hint:SetText((b and MenuUtil and MenuUtil.CreateContextMenu) and T("Right-click a bot in the list: the same actions as a menu.") or "")
        for _, btn in pairs(p.b) do btn:Hide() end
        if not b then return end
        SetLabel(p.b.call, b.online and "Summon" or "Call")
        if b.saved ~= nil then SetLabel(p.b.save, b.saved and "Unsave" or "Save") end
        -- the buttons this bot can use, three a row from the section heading down
        local list = { "call" }
        if b.online then list[#list + 1] = "go"; list[#list + 1] = "dismiss" end
        if b.saved ~= nil then list[#list + 1] = "save" end
        if b.online then list[#list + 1] = "regear" end
        list[#list + 1] = "delete"
        for i, k in ipairs(list) do
            local col, row = (i - 1) % 3, math.floor((i - 1) / 3)
            local btn = p.b[k]
            btn:ClearAllPoints()
            btn:SetPoint("TOPLEFT", p, "TOPLEFT", col * (p.bw + 4), -176 - row * 34)
            btn:Show()
        end
    end,
}

---------------------------------------------------------------------------------------------------- item helpers (the Inventory page: ForeverBotsPanel_Inventory.lua)
-- An item string the client's tooltip reads: item:id:enchant:gem1:gem2:gem3:gem4:suffix:unique:linkLevel:spec:modifiers:context:numBonus:bonus...
local function ItemString(entry, enchant, bonuses)
    local list = {}
    for b in tostring(bonuses or ""):gmatch("%d+") do list[#list + 1] = b end
    local ench = (tonumber(enchant) or 0) > 0 and tostring(enchant) or ""
    local s = "item:" .. entry .. ":" .. ench .. "::::::::::" .. ":" .. (#list > 0 and #list or "")
    if #list > 0 then s = s .. ":" .. table.concat(list, ":") end
    return s
end

local function Money(copper)
    copper = tonumber(copper) or 0
    local gold, silver, c = math.floor(copper / 10000), math.floor(copper / 100) % 100, copper % 100
    if gold > 0 then return T("%dg %ds %dc"):format(gold, silver, c) end
    if silver > 0 then return T("%ds %dc"):format(silver, c) end
    return T("%dc"):format(c)
end
local function ItemIcon(entry)
    if C_Item and C_Item.GetItemIconByID then
        local ok, icon = pcall(C_Item.GetItemIconByID, entry)
        if ok and icon then return icon end
    end
    if GetItemIcon then
        local ok, icon = pcall(GetItemIcon, entry)
        if ok and icon then return icon end
    end
    return "Interface\\Icons\\INV_Misc_QuestionMark"
end
local function Equippable(entry)
    local fn = (C_Item and C_Item.IsEquippableItem) or IsEquippableItem
    if not fn then return true end
    local ok, res = pcall(fn, entry)
    return not ok or res and true or false
end
local function QualityColor(q)
    local c = q and ITEM_QUALITY_COLORS and ITEM_QUALITY_COLORS[q]
    if c then return { c.r, c.g, c.b } end
    return nil
end
local function LinkToChat(item)
    if item and IsModifiedClick and IsModifiedClick("CHATLINK") and ChatEdit_InsertLink then
        local _, link = GetItemInfo(item.link)
        if link then ChatEdit_InsertLink(link) end
        return true
    end
    return false
end

local function SetSlot(btn, item, emptyArt)
    btn.item = item
    if item then
        btn.icon:SetTexture(ItemIcon(item.entry))
        btn.icon:SetDesaturated(false)
        btn.icon:SetAlpha(1)
        if item.dur and item.dur <= 25 then btn.icon:SetVertexColor(1, 0.35, 0.35) else btn.icon:SetVertexColor(1, 1, 1) end
        local qc = QualityColor(item.quality)
        UI.SetTex(btn.bd, ((item.quality or 0) >= 2 and qc) or UI.THEME.border)
        btn.count:SetText((item.count or 1) > 1 and item.count or "")
    else
        btn.icon:SetTexture(emptyArt)
        btn.icon:SetDesaturated(true)
        btn.icon:SetAlpha(emptyArt and 0.25 or 0)
        btn.icon:SetVertexColor(1, 1, 1)
        UI.SetTex(btn.bd, UI.THEME.border)
        btn.count:SetText("")
    end
end

-- the item helpers for the remote pages too (M.Kit)
M.Kit.ItemString, M.Kit.ItemIcon, M.Kit.QualityColor, M.Kit.Money = ItemString, ItemIcon, QualityColor, Money
M.Kit.LinkToChat, M.Kit.SetSlot, M.Kit.Equippable = LinkToChat, SetSlot, Equippable

---------------------------------------------------------------------------------------------------- quests page
local QLINES, QLINE_H = 17, 18
local quests = { data = nil, offset = 0, picked = nil }

local function QuestTitle(id, fallback)
    -- the server's title when the panel speaks another language than the client (its objectives are the server's too)
    if not SameLanguage() and fallback and fallback ~= "" then return fallback end
    if C_QuestLog and C_QuestLog.GetTitleForQuestID then
        local ok, t = pcall(C_QuestLog.GetTitleForQuestID, id)
        if ok and type(t) == "string" and t ~= "" then return t end
    end
    return fallback ~= "" and fallback or T("Quest %s"):format(id)
end

-- QUESTS_RESP: "<id>|Q,quest,status,level,title|O,quest,have,need,text|...". Title and text are last (they may hold commas).
local function ParseQuests(fields)
    local d = { id = tonumber(fields and fields[1]), quests = {} }
    local byId = {}
    for i = 2, #(fields or {}) do
        local rec = fields[i]
        local qid, status, level, title = rec:match("^Q,(%d+),(%d+),(%-?%d+),(.*)$")
        if qid then
            local q = { id = tonumber(qid), status = tonumber(status), level = tonumber(level) or 0, title = QuestTitle(tonumber(qid), title), objectives = {} }
            d.quests[#d.quests + 1] = q
            byId[q.id] = q
        else
            local oq, have, need, text = rec:match("^O,(%d+),(%-?%d+),(%-?%d+),(.*)$")
            local q = oq and byId[tonumber(oq)]
            if q then q.objectives[#q.objectives + 1] = { have = tonumber(have) or 0, need = tonumber(need) or 0, text = text } end
        end
    end
    return d
end

local function QuestLines(d)
    local lines = {}
    for _, q in ipairs(d and d.quests or {}) do
        lines[#lines + 1] = { quest = q }
        for _, o in ipairs(q.objectives) do lines[#lines + 1] = { quest = q, obj = o } end
    end
    return lines
end

local function QuestColor(level)
    if GetQuestDifficultyColor then
        local ok, c = pcall(GetQuestDifficultyColor, level)
        if ok and type(c) == "table" and c.r then return { c.r, c.g, c.b } end
    end
    return UI.THEME.gold
end

local function PickedQuest()
    if not (quests.data and quests.picked) then return nil end
    for _, q in ipairs(quests.data.quests) do
        if q.id == quests.picked then return q end
    end
    return nil
end

local function QuestsRequest(bot)
    if not (bot and bot.online) then return end
    local id = bot.id
    Net().Request("QUESTS_REQ", { tostring(id) }, function(fields)
        if not fields then return end
        local d = ParseQuests(fields)
        if d.id ~= id then return end
        quests.data = d
        local now = SelectedBot()
        if now and now.id == id and M.tab == "quests" then RefreshTab() end
    end)
end

pages.quests = {
    every = 5,
    request = QuestsRequest,
    build = function(p)
        p.summary = UI.NewText(p, 10, UI.THEME.muted)
        p.summary:SetPoint("TOPLEFT", p, "TOPLEFT", 0, 0)
        p.summary:SetWidth(PANE_W)
        p.summary:SetJustifyH("LEFT")
        local list = CreateFrame("Frame", nil, p)
        list:SetPoint("TOPLEFT", p, "TOPLEFT", 0, -18)
        list:SetSize(PANE_W, QLINES * QLINE_H)
        list:EnableMouseWheel(true)
        list:SetScript("OnMouseWheel", function(_, delta)
            quests.offset = math.max(0, quests.offset - delta * 2)
            RefreshTab()
        end)
        p.rows = {}
        for i = 1, QLINES do
            local row = CreateFrame("Button", nil, list)
            row:SetSize(PANE_W, QLINE_H - 1)
            row:SetPoint("TOPLEFT", list, "TOPLEFT", 0, -(i - 1) * QLINE_H)
            row.sel = UI.Tex(row, "BACKGROUND", UI.THEME.btn)
            row.sel:SetAllPoints()
            row.selStrip = UI.Tex(row, "BORDER", UI.VIOLET)
            row.selStrip:SetPoint("TOPLEFT")
            row.selStrip:SetPoint("BOTTOMLEFT")
            row.selStrip:SetWidth(2)
            row.hl = UI.Tex(row, "ARTWORK", UI.THEME.text, 0.05)
            row.hl:SetAllPoints()
            row.hl:Hide()
            row.lvl = UI.NewText(row, 9, UI.THEME.text)
            row.lvl:SetPoint("LEFT", row, "LEFT", 6, 0)
            row.lvl:SetWidth(22)
            row.lvl:SetJustifyH("RIGHT")
            row.text = UI.NewText(row, 10, UI.THEME.text)
            row.text:SetPoint("LEFT", row, "LEFT", 34, 0)
            row.text:SetPoint("RIGHT", row, "RIGHT", -64, 0)
            row.text:SetJustifyH("LEFT")
            row.text:SetWordWrap(false)
            row.tag = UI.NewText(row, 9, UI.THEME.muted)
            row.tag:SetPoint("RIGHT", row, "RIGHT", -4, 0)
            row:SetScript("OnClick", function(self)
                if not self.line then return end
                local q = self.line.quest
                if IsModifiedClick and IsModifiedClick("CHATLINK") and ChatEdit_InsertLink and GetQuestLink then
                    local ok, link = pcall(GetQuestLink, q.id)
                    if ok and link then ChatEdit_InsertLink(link) return end
                end
                quests.picked = (quests.picked ~= q.id) and q.id or nil
                RefreshTab()
            end)
            row:SetScript("OnEnter", function(self)
                self.hl:Show()
                local l = self.line
                if not l then return end
                GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
                GameTooltip:SetText(l.quest.title, 1, 0.82, 0, 1, true)   -- r, g, b, alpha, wrap
                for _, o in ipairs(l.quest.objectives) do
                    GameTooltip:AddLine((o.need > 1 and (o.have .. "/" .. o.need .. " ") or "") .. o.text, 1, 1, 1, true)
                end
                GameTooltip:AddLine(T("Click to pick it for Drop or Share."), 0.5, 1, 0.5, true)
                GameTooltip:Show()
            end)
            row:SetScript("OnLeave", function(self) self.hl:Hide(); GameTooltip:Hide() end)
            p.rows[i] = row
        end
        local bw = math.floor((PANE_W - 3 * 4) / 4)
        p.accept = IconButton(p, bw, 28, "Accept", UI.GREEN, I .. "INV_Misc_Note_02", "The bot takes the quests the quest givers next to it offer (for the next 45 seconds).", function() Order("accept") end)
        p.turnin = IconButton(p, bw, 28, "Turn In", UI.AMBER, I .. "INV_Misc_Coin_01", "The bot hands in its finished quests at the quest giver in reach.", function() Order("turn", "in") end)
        p.share = IconButton(p, bw, 28, "Share", UI.TEAL, I .. "INV_Letter_15", "The bot shares the picked quest with your group.", function()
            local q = PickedQuest()
            if q then Order("share", "quest", q.id) end
        end)
        p.drop = IconButton(p, bw, 28, "Drop", UI.RED, I .. "Spell_Shadow_DeathScream", "The bot abandons the picked quest (asks first).", function()
            local q, bot = PickedQuest(), SelectedBot()
            if q and bot then StaticPopup_Show("FBPANEL_MGR_DROPQUEST", T("Have %s drop \"%s\"?"):format(bot.name, q.title), nil, q.id) end
        end)
        for i, b in ipairs({ p.accept, p.turnin, p.share, p.drop }) do b:SetPoint("BOTTOMLEFT", p, "BOTTOMLEFT", (i - 1) * (bw + 4), 0) end
    end,
    refresh = function(bot)
        local p = win.panes.quests
        if not (quests.data and bot and quests.data.id == bot.id) then quests.picked, quests.offset = nil, 0 end
        local have = quests.data and bot and quests.data.id == bot.id
        local lines = have and QuestLines(quests.data) or {}
        if not bot then p.summary:SetText("")
        elseif not bot.online then p.summary:SetText(T("Offline: call the bot to see its quests."))
        elseif not have then p.summary:SetText(T("Asking the server..."))
        else
            local done = 0
            for _, q in ipairs(quests.data.quests) do if q.status == 1 then done = done + 1 end end
            p.summary:SetText(#quests.data.quests == 0 and T("No quests.") or T("%d quests, %d ready to hand in"):format(#quests.data.quests, done))
        end
        local max = math.max(0, #lines - QLINES)
        if quests.offset > max then quests.offset = max end
        for i, row in ipairs(p.rows) do
            local l = lines[i + quests.offset]
            row.line = l
            if not l then
                row:Hide()
            elseif l.obj then
                local o = l.obj
                local full = o.need > 0 and o.have >= o.need
                row.lvl:SetText("")
                row.text:SetText((o.text ~= "" and o.text or T("Objective")))
                local c = full and UI.THEME.ok or UI.THEME.muted
                row.text:SetTextColor(c[1], c[2], c[3])
                row.text:SetPoint("LEFT", row, "LEFT", 44, 0)
                row.tag:SetText(o.need > 1 and (o.have .. " / " .. o.need) or "")
                row.tag:SetTextColor(c[1], c[2], c[3])
                row.sel:Hide(); row.selStrip:Hide()
                row:Show()
            else
                local q = l.quest
                local qc = QuestColor(q.level)
                row.lvl:SetText(q.level)
                row.lvl:SetTextColor(qc[1], qc[2], qc[3])
                row.text:SetText(q.title)
                row.text:SetTextColor(UI.THEME.text[1], UI.THEME.text[2], UI.THEME.text[3])
                row.text:SetPoint("LEFT", row, "LEFT", 34, 0)
                if q.status == 1 then row.tag:SetText(T("(Complete)")); row.tag:SetTextColor(UI.THEME.ok[1], UI.THEME.ok[2], UI.THEME.ok[3])
                elseif q.status == 5 then row.tag:SetText(T("(Failed)")); row.tag:SetTextColor(UI.THEME.bad[1], UI.THEME.bad[2], UI.THEME.bad[3])
                else row.tag:SetText("") end
                local picked = q.id == quests.picked
                row.sel:SetShown(picked); row.selStrip:SetShown(picked)
                row:Show()
            end
        end
        local online = bot and bot.online or false
        Enable(p.accept, online)
        Enable(p.turnin, online)
        local picked = online and PickedQuest()
        Enable(p.drop, picked)
        Enable(p.share, picked)
    end,
}

---------------------------------------------------------------------------------------------------- spec page
-- The module keys roles and rotations on the retail spec ids, also for the Forever client's one spec per class.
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
local CLASS_ROLES = {
    WARRIOR = { "tank", "dps" }, PALADIN = { "tank", "healer", "dps" }, SHAMAN = { "healer", "dps" }, HUNTER = { "dps" },
    ROGUE = { "dps" }, PRIEST = { "healer", "dps" }, MAGE = { "dps" }, WARLOCK = { "dps" }, DRUID = { "tank", "healer", "dps" },
}
-- the specs of each class in talent tab order: "setspec <id>" plays that spec, its role follows and the talents are learnt again
-- (PlayerbotV2 0.1.40). "Damage" alone keeps the damage spec the bot plays: a shaman stayed Enhancement, Elemental was only a
-- whisper away.
local CLASS_SPECS = {
    WARRIOR = { 71, 72, 73 }, PALADIN = { 65, 66, 70 }, HUNTER = { 253, 254, 255 }, ROGUE = { 259, 260, 261 },
    PRIEST = { 256, 257, 258 }, SHAMAN = { 262, 263, 264 }, MAGE = { 62, 63, 64 }, WARLOCK = { 265, 266, 267 },
    DRUID = { 102, 103, 104, 105 },
}
local SPEC_BUTTON = { [104] = "Bear" }      -- shorter on a button than "Feral (bear)"
local ROLE_LABEL = { tank = "Tank", healer = "Healer", dps = "Damage" }
local ROLE_COLOR = { tank = "BLUE", healer = "GREEN", dps = "RED" }
local ROLE_TOKEN = { TANK = "tank", HEALER = "healer", DPS = "dps" }

pages.spec = {
    every = 5,
    request = function() end,       -- spec and role come with the roster
    build = function(p)
        local tw = math.floor((PANE_W - 6) / 2)
        p.tSpec = Tile(p, tw, "Spec", UI.VIOLET)
        p.tSpec:SetPoint("TOPLEFT", p, "TOPLEFT", 0, 0)
        p.tRole = Tile(p, PANE_W - tw - 6, "Role", UI.BLUE)
        p.tRole:SetPoint("TOPLEFT", p.tSpec, "TOPRIGHT", 6, 0)
        p.note = UI.NewText(p, 10, UI.THEME.muted)
        p.note:SetPoint("TOPLEFT", p, "TOPLEFT", 0, -44)
        p.note:SetWidth(PANE_W)
        p.note:SetJustifyH("LEFT")

        Section(p, -66, "GIVE IT A ROLE", UI.BLUE)
        p.roleButtons = {}
        local rw = math.floor((PANE_W - 2 * 4) / 3)
        for i = 1, 3 do
            local b = Button(p, rw, 24, "Tank", UI.BLUE, "The bot plays this role from now on and picks the talents for it. Kept across relog and Call.",
                function(self) if self.role then Order("setrole", self.role) end end)
            b.isSegment = true
            b:SetPoint("TOPLEFT", p, "TOPLEFT", (i - 1) * (rw + 4), -82)
            b.action = function() if b.role then Order("setrole", b.role) end end
            p.roleButtons[i] = b
        end
        -- one button per spec of its class (four for the druid)
        Section(p, -122, "PICK A SPEC", UI.VIOLET)
        p.specButtons = {}
        for i = 1, 4 do
            local b = Button(p, 80, 24, "Arms", UI.VIOLET, "The bot plays this spec from now on: its role follows and it learns the talents for it again. Kept across relog and Call.",
                function(self) if self.spec then Order("setspec", self.spec) end end)
            b.isSegment = true
            b.action = function() if b.spec then Order("setspec", b.spec) end end
            p.specButtons[i] = b
        end

        Section(p, -178, "TALENTS", UI.VIOLET)
        local hw = math.floor((PANE_W - 4) / 2)
        p.auto = Button(p, hw, 24, "From talents", UI.GREY, "Drops the role you gave it: the bot's talents decide its role again.", function() Order("setrole", "clear") end)
        p.auto:SetPoint("TOPLEFT", p, "TOPLEFT", 0, -194)
        p.talents = Button(p, PANE_W - hw - 4, 24, "Re-pick talents", UI.VIOLET, "The bot takes the starter talent build of its spec again (not in combat).", function() Order("talents", "apply") end)
        p.talents:SetPoint("TOPLEFT", p.auto, "TOPRIGHT", 4, 0)

        -- your own build: paste a Wowhead Forever talent calculator link (or its code) and the bot learns it
        Section(p, -234, "TALENT BUILD (WOWHEAD LINK)", UI.VIOLET)
        local th = UI.THEME
        local box = CreateFrame("Frame", nil, p)
        box:SetPoint("TOPLEFT", p, "TOPLEFT", 0, -250)
        box:SetSize(PANE_W - 96, 24)
        local bbd = UI.Tex(box, "BACKGROUND", th.border)
        bbd:SetAllPoints()
        local bbg = UI.Tex(box, "BORDER", th.bg)
        bbg:SetPoint("TOPLEFT", 1, -1)
        bbg:SetPoint("BOTTOMRIGHT", -1, 1)
        local eb = CreateFrame("EditBox", nil, box)
        eb:SetAllPoints()
        eb:SetFontObject("ChatFontNormal")
        eb:SetTextInsets(7, 7, 0, 0)
        eb:SetAutoFocus(false)
        eb:SetMaxLetters(250)
        eb:SetScript("OnEscapePressed", function(self) self:ClearFocus() end)
        eb:SetScript("OnEditFocusGained", function() UI.SetTex(bbd, th.gold) end)
        eb:SetScript("OnEditFocusLost", function() UI.SetTex(bbd, th.border) end)
        p.hint = UI.NewText(box, 9, th.muted)
        p.hint:SetPoint("LEFT", box, "LEFT", 8, 0)
        eb:SetScript("OnTextChanged", function(self) p.hint:SetShown(self:GetText() == "") end)
        p.link = eb
        p.learn = Button(p, 92, 24, "Learn", UI.VIOLET, "The bot drops its talents and learns your build. Below 60 it puts its points down your build as it levels. A link for another class or a build the game would not allow is refused with the reason.", function()
            local text = strtrim(eb:GetText() or "")
            if text == "" then return end
            Order("talents", text)
            eb:ClearFocus()
        end)
        p.learn:SetPoint("TOPLEFT", box, "TOPRIGHT", 4, 0)
        eb:SetScript("OnEnterPressed", function() p.learn.action(p.learn) end)
        p.show = Button(p, PANE_W, 24, "Show Link", UI.GREY, "The bot whispers its talents as a calculator link: open it to see or change the build.", function() Order("talents", "link") end)
        p.show:SetPoint("TOPLEFT", box, "BOTTOMLEFT", 0, -4)
    end,
    refresh = function(bot)
        local p = win.panes.spec
        local spec = bot and SPEC_NAME[bot.specId or 0]
        local role = bot and ROLE_TOKEN[bot.role or ""]
        p.tSpec.value:SetText(bot and (spec and T(spec) or T("unknown")) or "-")
        p.tRole.value:SetText(bot and (role and T(ROLE_LABEL[role]) or T("unknown")) or "-")
        p.note:SetText(bot and not bot.online and T("Offline: call the bot to change it.") or "")
        local roles = bot and CLASS_ROLES[bot.class] or {}
        for i, b in ipairs(p.roleButtons) do
            local r = roles[i]
            b.role = r
            if r then
                SetLabel(b, ROLE_LABEL[r])
                b.color = UI[ROLE_COLOR[r]]
                UI.SetTex(b.strip, b.color)
                b.active = (role == r)
                UI.Paint(b)
                Enable(b, bot.online)
                b:Show()
            else
                b:Hide()
            end
        end
        -- the specs of its class side by side, the one it plays lit
        local specs = bot and CLASS_SPECS[bot.class] or {}
        local n = #specs
        local sw = n > 0 and math.floor((PANE_W - (n - 1) * 4) / n) or 0
        for i, b in ipairs(p.specButtons) do
            local id = specs[i]
            b.spec = id
            if id then
                b:SetWidth(sw)
                b:ClearAllPoints()
                b:SetPoint("TOPLEFT", p, "TOPLEFT", (i - 1) * (sw + 4), -138)
                SetLabel(b, SPEC_BUTTON[id] or SPEC_NAME[id])
                if ns.FitButton then ns.FitButton(b) end
                b.active = (bot.specId == id)
                UI.Paint(b)
                Enable(b, bot.online)
                b:Show()
            else
                b:Hide()
            end
        end
        local online = bot and bot.online or false
        Enable(p.auto, online)
        Enable(p.talents, online)
        Enable(p.learn, online)
        Enable(p.show, online)
        p.link:EnableMouse(online)
        p.hint:SetText(T("Paste a link from wowhead.com/forever/talent-calc"))
    end,
}


---------------------------------------------------------------------------------------------------- class page
-- The bot's class picks. Words and spell ids are the server's own (PlayerbotV2 Bot/OwnerPicks.h and Bot/MageCityPortal.h);
-- the icons and the spell names in the tooltips come from the client, so they are in the client's language.
-- Idea: the class choice, blessing and totem boards of TortoiseBotsForeverManager (Sagiroth / waterys419, MIT).
--   pick section:   { title, kind = prefer slot word, opts = { { word, spell id }, ... } }  -> "prefer <kind> <word>|auto"
--   action section: { title, actions = { { label, tip, fn(bot) }, ... } }
local PICKS = {
    PALADIN = {
        { title = "BLESSING", kind = "blessing", opts = { { "might", 19740 }, { "wisdom", 19742 }, { "kings", 20217 },
            { "salvation", 1038 }, { "light", 19977 }, { "sanctuary", 20911 } } },
        { title = "AURA", kind = "aura", opts = { { "devotion", 465 }, { "retribution", 7294 }, { "concentration", 19746 },
            { "shadow", 19876 }, { "frost", 19888 }, { "fire", 19891 }, { "sanctity", 20218 } } },
    },
    SHAMAN = {
        { title = "EARTH TOTEM", kind = "earth", opts = { { "strength", 8075 }, { "stoneskin", 8071 }, { "tremor", 8143 },
            { "earthbind", 2484 }, { "stoneclaw", 5730 } } },
        { title = "FIRE TOTEM", kind = "fire", opts = { { "searing", 3599 }, { "nova", 1535 }, { "magma", 8190 },
            { "flametongue", 8227 }, { "frost", 8181 } } },
        { title = "WATER TOTEM", kind = "water", opts = { { "mana", 5675 }, { "healing", 5394 }, { "poison", 8166 },
            { "disease", 8170 }, { "fire", 8184 } } },
        { title = "AIR TOTEM", kind = "air", opts = { { "windfury", 8512 }, { "grace", 8835 }, { "grounding", 8177 },
            { "nature", 10595 }, { "windwall", 15107 }, { "tranquil", 25908 } } },
    },
    HUNTER = {
        { title = "ASPECT", kind = "aspect", opts = { { "hawk", 13165 }, { "monkey", 13163 }, { "wild", 20043 },
            { "cheetah", 5118 }, { "pack", 13159 } } },
        { title = "PET", actions = {
            { "Pet Away", "The bot dismisses its pet and keeps it away.", function() Order("pet", "off") end },
            { "Pet Back", "The bot calls its pet again.", function() Order("pet", "on") end } } },
    },
    WARLOCK = {
        { title = "DEMON", kind = "demon", opts = { { "imp", 688 }, { "voidwalker", 697 }, { "succubus", 712 }, { "felhunter", 691 } } },
        { title = "WARLOCK SPELLS", actions = {
            { "Soulstone Me", "The warlock puts a soulstone on you.", function()
                local me = ns.SafeName and ns.SafeName("player")
                if me then Order("soulstone", me) end
            end },
            { "Summon Target", "The warlock casts Ritual of Summoning on your target (a member of your group). Two more members click the portal: Portal Help on the TEAM tab sends your bots.", function()
                local who = UnitExists("target") and ns.SafeName and ns.SafeName("target")
                if who and ((UnitInParty and UnitInParty("target")) or (UnitInRaid and UnitInRaid("target"))) then
                    Order("ritual", who)
                elseif ns.PrintT then
                    ns.PrintT("target the group member to summon first.")
                end
            end },
            { "Pet Away", "The bot dismisses its demon and keeps it away.", function() Order("pet", "off") end },
            { "Pet Back", "The bot summons its demon again.", function() Order("pet", "on") end } } },
    },
    MAGE = {
        { title = "PORTAL", portals = true },
    },
    ROGUE = {
        { title = "STEALTH", actions = {
            { "No Stealth", "The bot does not open from stealth (and does not sap).", function() Order("stealth", "off") end },
            { "Stealth", "The bot opens from stealth again.", function() Order("stealth", "on") end } } },
    },
}
-- the six capitals: the server's word, the portal spell, the faction that has it
local PORTALS = {
    { "stormwind", 10059, "Alliance" }, { "ironforge", 11416, "Alliance" }, { "darnassus", 11419, "Alliance" },
    { "orgrimmar", 11417, "Horde" }, { "undercity", 11418, "Horde" }, { "thunderbluff", 11420, "Horde" },
}
local ICON, ISTEP = 32, 36
local chosen = {}           -- [bot id][kind] = word: what you last picked here (the server does not report it; it forgets on relog too)

local function SpellTexture(id)
    local tex = C_Spell and C_Spell.GetSpellTexture and C_Spell.GetSpellTexture(id)
    if not tex and GetSpellTexture then tex = GetSpellTexture(id) end
    return tex
end
local function SpellIcon(id)
    return SpellTexture(id) or "Interface\\Icons\\INV_Misc_QuestionMark"
end
-- Does this game have the spell? WoW Forever removed some classic spells (Blessing of Salvation and of Light at launch,
-- no Blessing of Sanctuary): the client has no data for them, and the page leaves them out.
local function InGame(id) return SpellTexture(id) ~= nil end
local function SpellName(id)
    local name = C_Spell and C_Spell.GetSpellName and C_Spell.GetSpellName(id)
    if not name and GetSpellInfo then name = GetSpellInfo(id) end
    return name
end

-- an icon button: the spell's icon, a gold frame when it is the pick
local function PickIcon(parent, spell, onClick, tip)
    local b = Slot(parent, ICON)
    b.icon:SetTexture(SpellIcon(spell))
    b.icon:SetDesaturated(false)
    b.icon:SetAlpha(1)
    b:SetScript("OnEnter", function(self)
        self.hl:Show()
        GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
        GameTooltip:SetText(SpellName(spell) or ("#" .. spell), 1, 0.82, 0, 1, true)
        GameTooltip:AddLine(T(tip), 1, 1, 1, true)
        GameTooltip:Show()
    end)
    b:SetScript("OnLeave", function(self) self.hl:Hide(); GameTooltip:Hide() end)
    b:SetScript("OnClick", onClick)
    return b
end

-- one layout per class, built once, shown when a bot of that class is picked
local function BuildClassLayout(p, token)
    local f = CreateFrame("Frame", nil, p)
    f:SetAllPoints(p)
    f:Hide()
    f.icons = {}            -- { button, kind, word }
    f.buttons = {}
    local y = 0
    for _, sec in ipairs(PICKS[token]) do
        Section(f, y, sec.title, UI.VIOLET)
        y = y - 16
        if sec.opts then
            local i = 0
            for _, o in ipairs(sec.opts) do
                if InGame(o[2]) then
                    i = i + 1
                    local b = PickIcon(f, o[2], function() Order("prefer", sec.kind, o[1]); local bot = SelectedBot(); if bot then chosen[bot.id] = chosen[bot.id] or {}; chosen[bot.id][sec.kind] = o[1] end; RefreshTab() end,
                        "Click: the bot uses this from now on (until Auto or a relog).")
                    b:SetPoint("TOPLEFT", f, "TOPLEFT", (i - 1) * ISTEP, y)
                    f.icons[#f.icons + 1] = { b = b, kind = sec.kind, word = o[1] }
                end
            end
            local auto = Button(f, 64, ICON, "Auto", UI.GREY, "Back to the bot's own plan for this.", function()
                Order("prefer", sec.kind, "auto")
                local bot = SelectedBot()
                if bot and chosen[bot.id] then chosen[bot.id][sec.kind] = nil end
                RefreshTab()
            end)
            auto:SetPoint("TOPRIGHT", f, "TOPRIGHT", 0, y)
            f.buttons[#f.buttons + 1] = auto
            y = y - ICON - 10
        elseif sec.portals then
            local faction = UnitFactionGroup and UnitFactionGroup("player")
            local i = 0
            for _, c in ipairs(PORTALS) do
                if InGame(c[2]) and (not faction or (faction ~= "Alliance" and faction ~= "Horde") or c[3] == faction) then
                    i = i + 1
                    local b = PickIcon(f, c[2], function() Order("portal", c[1]) end, "Click: the mage opens a portal to this city.")
                    b:SetPoint("TOPLEFT", f, "TOPLEFT", (i - 1) * ISTEP, y)
                    f.icons[#f.icons + 1] = { b = b }
                end
            end
            y = y - ICON - 10
            Section(f, y, "CONJURE", UI.VIOLET)
            y = y - 16
            local bw = math.floor((PANE_W - 4) / 2)
            local w1 = Button(f, bw, 24, "Water x20", UI.BLUE, "Your targeted mage conjures 20 water with its best rank (a trade window opens: conjured items can't be mailed).", function() Order("craft", "water", "x20") end)
            w1:SetPoint("TOPLEFT", f, "TOPLEFT", 0, y)
            local w2 = Button(f, bw, 24, "Food x20", UI.AMBER, "Your targeted mage conjures 20 food with its best rank.", function() Order("craft", "food", "x20") end)
            w2:SetPoint("TOPLEFT", w1, "TOPRIGHT", 4, 0)
            f.buttons[#f.buttons + 1] = w1
            f.buttons[#f.buttons + 1] = w2
            y = y - 34
        elseif sec.actions then
            local n = #sec.actions
            local per = (n >= 4) and 2 or n
            local bw = math.floor((PANE_W - (per - 1) * 4) / per)
            for i, a in ipairs(sec.actions) do
                local col, row = (i - 1) % per, math.floor((i - 1) / per)
                local b = Button(f, bw, 24, a[1], UI.TEAL, a[2], a[3])
                b:SetPoint("TOPLEFT", f, "TOPLEFT", col * (bw + 4), y - row * 28)
                f.buttons[#f.buttons + 1] = b
            end
            y = y - math.ceil(n / per) * 28 - 6
        end
    end
    return f
end

pages.class = {
    every = 30,
    request = function() end,       -- nothing to ask: the picks live in the bot, "Show Picks" has it whisper them
    build = function(p)
        p.layouts = {}
        for token in pairs(PICKS) do p.layouts[token] = BuildClassLayout(p, token) end
        p.note = UI.NewText(p, 10, UI.THEME.muted)
        p.note:SetPoint("TOPLEFT", p, "TOPLEFT", 0, 0)
        p.note:SetWidth(PANE_W)
        p.note:SetJustifyH("LEFT")
        local bw = math.floor((PANE_W - 4) / 2)
        p.show = Button(p, bw, 24, "Show Picks", UI.GREY, "The bot whispers what it has been told to use.", function() Order("prefer") end)
        p.show:SetPoint("BOTTOMLEFT", p, "BOTTOMLEFT", 0, 0)
        p.reset = Button(p, PANE_W - bw - 4, 24, "Reset Picks", UI.RED, "Every pick of this bot goes back to its own plan.", function()
            Order("prefer", "clear")
            local bot = SelectedBot()
            if bot then chosen[bot.id] = nil end
            RefreshTab()
        end)
        p.reset:SetPoint("TOPLEFT", p.show, "TOPRIGHT", 4, 0)
    end,
    refresh = function(bot)
        local p = win.panes.class
        local layout = bot and p.layouts[bot.class]
        for _, l in pairs(p.layouts) do l:SetShown(l == layout) end
        p.show:SetShown(layout and true or false)
        p.reset:SetShown(layout and true or false)
        if not bot then p.note:SetText("")
        elseif not layout then p.note:SetText(T("No class options for this class: the bot follows its own plan."))
        else p.note:SetText("") end
        p.note:SetShown(not layout)
        p.note:ClearAllPoints()
        if layout then p.note:SetPoint("BOTTOMLEFT", p, "BOTTOMLEFT", 0, 32)
        else p.note:SetPoint("TOPLEFT", p, "TOPLEFT", 0, 0) end
        if not layout then return end
        local online = bot.online and true or false
        local mine = chosen[bot.id] or {}
        for _, ic in ipairs(layout.icons) do
            local on = ic.kind and mine[ic.kind] == ic.word
            UI.SetTex(ic.b.bd, on and UI.THEME.gold or UI.THEME.border)
            ic.b:EnableMouse(online)
            ic.b:SetAlpha(online and 1 or 0.4)
        end
        for _, b in ipairs(layout.buttons) do Enable(b, online) end
        Enable(p.show, online)
        Enable(p.reset, online)
        if not online then p.note:SetText(T("Offline: call the bot to change it.")); p.note:Show() end
    end,
}

---------------------------------------------------------------------------------------------------- alts section
-- The characters of your account (ALTS_RESP: "guidLow,name,class,race,level,online,isBot,isSelf,isHeadless" each). One of them
-- logs in as a bot with SUMMON (the server brings it to you and groups it; level, gear and talents stay its own) and out
-- again with LOGOUT_REQ. A character someone plays with a real client is locked. The server answers both with EVENT_PUSH.
local ALT_COLS, ALT_H, ALT_STEP = 2, 58, 64
local alts = { list = nil, offset = 0, msg = nil, msgColor = nil }

local function ParseAlts(fields)
    local out = {}
    local n = tonumber(fields and fields[1]) or 0
    for i = 2, n + 1 do
        local rec = fields[i]
        if type(rec) == "string" then
            local f = { strsplit(",", rec) }
            local a = { id = tonumber(f[1]), name = f[2], class = f[3], race = f[4], level = tonumber(f[5]) or 0,
                        online = f[6] == "1", bot = f[7] == "1", self = f[8] == "1", headless = f[9] == "1" }
            if a.id and a.name and not a.self then out[#out + 1] = a end
        end
    end
    -- active bots first, then free ones, the ones in use by a client last; by level inside each
    local function rank(a) return (a.online and a.headless and 0) or ((not a.online) and 1) or 2 end
    table.sort(out, function(x, y)
        local rx, ry = rank(x), rank(y)
        if rx ~= ry then return rx < ry end
        if x.level ~= y.level then return x.level > y.level end
        return x.name < y.name
    end)
    return out
end

local function RequestAlts()
    Net().Request("ALTS_REQ", {}, function(fields, why)
        if not fields then
            alts.msg, alts.msgColor = T("No answer from the server (%s)."):format(tostring(why)), UI.THEME.bad
        else
            alts.list = ParseAlts(fields)
            local active = 0
            for _, a in ipairs(alts.list) do if a.online and a.headless then active = active + 1 end end
            M.altsActive = active
        end
        if win and M.section == "alts" then sections.alts.refresh() end
        RefreshCounters()
    end)
end

-- the server's word on a log in or out, in the alts header; then the list and the roster again
local PUSH_TEXT = {
    summoned = "%s logs in as a bot and comes to you.",
    login_submitted = "%s logs in as a bot.",
    logged_out = "%s logged out.",
}
local function OnPush(fields)
    -- the remote management's progress (camp, supply, prep ...) is the Remote file's
    if ns.Remote and ns.Remote.OnPush and ns.Remote.OnPush(fields) then return end
    local severity, event, detail = fields[1], fields[3], fields[4] or ""
    if not event then return end
    if PUSH_TEXT[event] then
        alts.msg, alts.msgColor = T(PUSH_TEXT[event]):format(detail), UI.THEME.ok
    elseif event == "summon_failed" or event == "login_failed" or event == "logout_failed" or event == "rate_limit" then
        alts.msg, alts.msgColor = T("The server refused: %s"):format(detail), UI.THEME.bad
    else
        return
    end
    if severity == "warn" or severity == "error" then alts.msgColor = UI.THEME.bad end
    if win and M.section == "alts" then sections.alts.refresh() end
    After(2, function() RequestAlts(); M.RequestRoster() end)
    After(6, RequestAlts)
end

sections.alts = {
    every = 5,
    request = RequestAlts,
    build = function(p)
        Section(p, 0, "YOUR CHARACTERS", UI.VIOLET)
        p.intro = UI.NewText(p, 10, UI.THEME.muted)
        p.intro:SetPoint("TOPLEFT", p, "TOPLEFT", 0, -20)
        p.intro:SetWidth(FULL_W)
        p.intro:SetJustifyH("LEFT")
        p.msg = UI.NewText(p, 10, UI.THEME.ok)
        p.msg:SetPoint("TOPLEFT", p.intro, "BOTTOMLEFT", 0, -6)
        p.msg:SetWidth(FULL_W)
        p.msg:SetJustifyH("LEFT")
        local cw = math.floor((FULL_W - (ALT_COLS - 1) * 8) / ALT_COLS)
        local area = CreateFrame("Frame", nil, p)
        area:SetPoint("TOPLEFT", p, "TOPLEFT", 0, -78)
        area:SetPoint("BOTTOMRIGHT", p, "BOTTOMRIGHT", 0, 0)
        area:EnableMouseWheel(true)
        area:SetScript("OnMouseWheel", function(_, delta)
            alts.offset = math.max(0, alts.offset - delta)
            sections.alts.refresh()
        end)
        p.rowsShown = math.floor((PANE_TOP + PANE_H - BODY_TOP - PAD - 78 + 6) / ALT_STEP)
        p.cards = {}
        for i = 1, p.rowsShown * ALT_COLS do
            local c = Box(area)
            c:SetSize(cw, ALT_H)
            c:SetPoint("TOPLEFT", area, "TOPLEFT", ((i - 1) % ALT_COLS) * (cw + 8), -math.floor((i - 1) / ALT_COLS) * ALT_STEP)
            c.strip = UI.Tex(c, "ARTWORK", UI.THEME.muted)
            c.strip:SetPoint("TOPLEFT", 1, -1)
            c.strip:SetPoint("BOTTOMLEFT", 1, 1)
            c.strip:SetWidth(2)
            c.crest = c:CreateTexture(nil, "ARTWORK")
            c.crest:SetSize(38, 38)
            c.crest:SetPoint("LEFT", c, "LEFT", 10, 0)
            c.name = UI.NewText(c, 13, UI.THEME.text)
            c.name:SetPoint("TOPLEFT", c, "TOPLEFT", 58, -8)
            c.sub = UI.NewText(c, 9, UI.THEME.muted)
            c.sub:SetPoint("TOPLEFT", c.name, "BOTTOMLEFT", 0, -3)
            c.sub:SetWidth(cw - 200)
            c.sub:SetJustifyH("LEFT")
            c.sub:SetWordWrap(false)
            c.state = Pill(c)
            c.state:SetPoint("BOTTOMLEFT", c, "BOTTOMLEFT", 58, 6)
            c.btn = IconButton(c, 126, 30, "Log In", UI.GREEN, I .. "Spell_Holy_Resurrection",
                "Logs this character in as a bot: it comes to you and joins your group with its own level, gear and talents.",
                function(self)
                    local a = self.alt
                    if not a then return end
                    if a.online and a.headless then
                        Net().Request("LOGOUT_REQ", { a.name })
                        alts.msg, alts.msgColor = T("%s: logging out ..."):format(a.name), UI.THEME.gold
                    elseif not a.online then
                        Net().Request("SUMMON", { a.name })
                        alts.msg, alts.msgColor = T("%s: logging in ..."):format(a.name), UI.THEME.gold
                    end
                    sections.alts.refresh()
                end)
            c.btn:SetPoint("RIGHT", c, "RIGHT", -10, 0)
            p.cards[i] = c
        end
    end,
    refresh = function()
        local p = win.full.alts
        p.intro:SetText(T("Bring the other characters of your account along as bots: they keep their own level, gear and talents. The server allows a few at once (5 unless your server set another number)."))
        local list = alts.list
        if alts.msg then p.msg:SetText(alts.msg); local c = alts.msgColor or UI.THEME.ok; p.msg:SetTextColor(c[1], c[2], c[3])
        elseif not list then p.msg:SetText(T("Asking the server...")); p.msg:SetTextColor(UI.THEME.muted[1], UI.THEME.muted[2], UI.THEME.muted[3])
        elseif #list == 0 then p.msg:SetText(T("No other characters on your account.")); p.msg:SetTextColor(UI.THEME.muted[1], UI.THEME.muted[2], UI.THEME.muted[3])
        else p.msg:SetText(T("%d characters, %d of them active as bots"):format(#list, M.altsActive or 0)); p.msg:SetTextColor(UI.THEME.muted[1], UI.THEME.muted[2], UI.THEME.muted[3]) end
        list = list or {}
        local maxOffset = math.max(0, math.ceil(#list / ALT_COLS) - p.rowsShown)
        if alts.offset > maxOffset then alts.offset = maxOffset end
        for i, c in ipairs(p.cards) do
            local a = list[i + alts.offset * ALT_COLS]
            c.btn.alt = a
            if a then
                local cc = ClassColor(a.class)
                UI.SetTex(c.strip, cc)
                SetClassTex(c.crest, a.class)
                c.name:SetText(a.name)
                c.name:SetTextColor(cc[1], cc[2], cc[3])
                local race = RaceName(a.race)
                c.sub:SetText(T("Level %s"):format(a.level) .. "  ·  " .. (race and (race .. " ") or "") .. ClassName(a.class))
                if a.online and a.headless then
                    c.state:Set(T("Active as a bot"), UI.THEME.ok, nil, UI.THEME.ok)
                    SetLabel(c.btn, "Log Out"); SetIconTex(c.btn.icon, I .. "Spell_Nature_Sleep")
                    c.btn.color = UI.AMBER; UI.SetTex(c.btn.strip, UI.AMBER); Enable(c.btn, true)
                    c.crest:SetDesaturated(false)
                elseif a.online then
                    c.state:Set(T("In the game (another client)"), UI.BLUE, nil, UI.BLUE)
                    SetLabel(c.btn, "In Use"); SetIconTex(c.btn.icon, I .. "INV_Misc_Key_03")
                    c.btn.color = UI.GREY; UI.SetTex(c.btn.strip, UI.GREY); Enable(c.btn, false)
                    c.crest:SetDesaturated(false)
                else
                    c.state:Set(T("Offline"), UI.THEME.muted, nil, UI.THEME.muted)
                    SetLabel(c.btn, "Log In"); SetIconTex(c.btn.icon, I .. "Spell_Holy_Resurrection")
                    c.btn.color = UI.GREEN; UI.SetTex(c.btn.strip, UI.GREEN); Enable(c.btn, true)
                    c.crest:SetDesaturated(true)
                end
                c.btn.tipFn = function(self)
                    local tip = (a.online and a.headless) and "Logs this character out again. It keeps everything it has."
                        or a.online and "Someone plays this character with a real client right now."
                        or "Logs this character in as a bot: it comes to you and joins your group with its own level, gear and talents."
                    UI.ShowTip(self, T(self.labelKey or "Log In"), T(tip), self.color)
                end
                c:Show()
            else
                c:Hide()
            end
        end
    end,
}

---------------------------------------------------------------------------------------------------- group quests section
-- Every quest of you and your bots in the group, side by side: who has it, how far each bot is, who is done. The panel asks
-- each of your bots in the group for its quest log (QUESTS_REQ, one after the other) and lays the logs over your own.
-- Orders per quest go to the right bots by hidden CMD lines: "accept <id>" to the ones without it, "turn in <id>" to the
-- ones that are done, "share quest <id>", "drop quest <id>", "useitem <entry>" (the quest's item, on your target).
local GQ_ROWS_STEP, GQ_CARD_H, GQ_CHIPS = 78, 72, 12
local gq = { byBot = {}, offset = 0 }

StaticPopupDialogs.FBPANEL_MGR_GQ = {
    text = "%s", button1 = YES or "Yes", button2 = NO or "No",
    OnAccept = function(_, data) if type(data) == "function" then data() end end,
    timeout = 0, whileDead = true, hideOnEscape = true, preferredIndex = 3,
}

-- your bots in the group that can answer, in the roster's order
local function GroupBots()
    local out = {}
    for _, b in ipairs(M.bots) do
        if b.grouped and b.online then out[#out + 1] = b end
    end
    return out
end

local function RequestGroupQuests()
    local bots = GroupBots()
    local keep = {}
    for _, b in ipairs(bots) do
        keep[b.id] = true
        local id = b.id
        Net().Request("QUESTS_REQ", { tostring(id) }, function(fields)
            if not fields then return end
            local d = ParseQuests(fields)
            if d.id ~= id then return end
            gq.byBot[id] = d
            if win and M.section == "gquests" then sections.gquests.refresh() end
        end)
    end
    for id in pairs(gq.byBot) do if not keep[id] then gq.byBot[id] = nil end end
end

-- your own quest log: id -> { title, level, done, index, item (the quest's usable item: entry, icon) }
local function MyQuests()
    local out = {}
    if not (C_QuestLog and C_QuestLog.GetNumQuestLogEntries and C_QuestLog.GetInfo) then return out end
    local ok, n = pcall(C_QuestLog.GetNumQuestLogEntries)
    for i = 1, (ok and tonumber(n)) or 0 do
        local ok2, info = pcall(C_QuestLog.GetInfo, i)
        if ok2 and type(info) == "table" and not info.isHeader and info.questID and info.questID > 0 then
            local q = { title = info.title, level = info.level or 0, index = i }
            if C_QuestLog.IsComplete then
                local ok3, done = pcall(C_QuestLog.IsComplete, info.questID)
                q.done = ok3 and done and true or false
            end
            if GetQuestLogSpecialItemInfo then
                local ok4, link, icon = pcall(GetQuestLogSpecialItemInfo, i)
                local entry = ok4 and type(link) == "string" and tonumber(link:match("item:(%d+)"))
                if entry then q.item, q.itemIcon, q.itemLink = entry, icon, link end
            end
            out[info.questID] = q
        end
    end
    return out
end

-- the quests on one list: yours first, then the ones only bots have; per quest who has it and in what state
local function GroupQuestList()
    local bots = GroupBots()
    local mine = MyQuests()
    local list, byId = {}, {}
    local function entry(id, title, level)
        local e = byId[id]
        if not e then
            e = { id = id, title = title, level = level or 0, bots = {} }
            byId[id] = e
            list[#list + 1] = e
        end
        return e
    end
    for id, q in pairs(mine) do
        local e = entry(id, SameLanguage() and q.title or nil, q.level)
        e.mine, e.myDone, e.item, e.itemIcon, e.itemLink, e.myIndex = true, q.done, q.item, q.itemIcon, q.itemLink, q.index
        e.myTitle = q.title
    end
    for _, b in ipairs(bots) do
        local d = gq.byBot[b.id]
        for _, q in ipairs(d and d.quests or {}) do
            local e = entry(q.id, q.title, q.level)
            if not e.title then e.title = q.title end
            e.bots[b.id] = q
        end
    end
    for _, e in ipairs(list) do
        e.title = e.title or e.myTitle or T("Quest %s"):format(e.id)
        e.have, e.done = 0, 0
        for _, b in ipairs(bots) do
            local q = e.bots[b.id]
            if q then
                e.have = e.have + 1
                if q.status == 1 then e.done = e.done + 1 end
            end
        end
    end
    table.sort(list, function(a, b)
        if (a.mine and 1 or 0) ~= (b.mine and 1 or 0) then return a.mine and true or false end
        if a.have ~= b.have then return a.have > b.have end
        if a.level ~= b.level then return a.level < b.level end
        return a.title < b.title
    end)
    return list, bots
end

-- one order to every bot in `who` (a list of roster entries) by hidden CMD lines, then the logs again
local function OrderBots(who, verb, ...)
    for _, b in ipairs(who) do Net().Cmd(b.name, verb, ...) end
    After(3, RequestGroupQuests)
    After(8, RequestGroupQuests)
end

local function BotsWhere(e, bots, test)
    local out = {}
    for _, b in ipairs(bots) do if test(e.bots[b.id]) then out[#out + 1] = b end end
    return out
end
local function Names(list)
    local n = {}
    for i, b in ipairs(list) do
        if i > 6 then n[#n + 1] = "..." break end
        n[#n + 1] = b.name
    end
    return table.concat(n, ", ")
end

local GQ_ACTIONS = {
    { key = "share", icon = I .. "INV_Letter_15", label = "Share", tip = "Shares the quest with the group: from you when you have it, else from a bot that has it." },
    { key = "accept", icon = I .. "INV_Misc_Note_02", label = "Accept", tip = "The bots without this quest take it: from a quest giver near them, or from you when an item started it." },
    { key = "turnin", icon = I .. "INV_Misc_Coin_01", label = "Turn In", tip = "The bots that are done hand it in at the quest giver in reach. If some are not done yet, the panel asks first." },
    { key = "item", icon = nil, label = "Use Item", tip = "Every bot with this quest uses the quest's item on your target (or on itself without a target)." },
    { key = "drop", icon = I .. "Spell_Shadow_DeathScream", label = "Drop", tip = "Every bot with this quest abandons it (asks first)." },
}

local function QuestAction(key, e, bots)
    if key == "share" then
        if e.mine and e.myIndex and QuestLogPushQuest then
            -- the quest to share is the selected one (Classic: SelectQuestLogEntry, newer clients: C_QuestLog.SetSelectedQuest)
            if SelectQuestLogEntry then pcall(SelectQuestLogEntry, e.myIndex) end
            if C_QuestLog and C_QuestLog.SetSelectedQuest then pcall(C_QuestLog.SetSelectedQuest, e.id) end
            pcall(QuestLogPushQuest, e.myIndex)
            After(4, RequestGroupQuests)
        else
            local from = BotsWhere(e, bots, function(q) return q ~= nil end)[1]
            if from then OrderBots({ from }, "share", "quest", e.id) end
        end
    elseif key == "accept" then
        local missing = BotsWhere(e, bots, function(q) return q == nil end)
        if #missing > 0 then OrderBots(missing, "accept", e.id) end
    elseif key == "turnin" then
        local ready = BotsWhere(e, bots, function(q) return q and q.status == 1 end)
        local notDone = BotsWhere(e, bots, function(q) return q and q.status ~= 1 end)
        if #ready == 0 then
            if ns.PrintT then ns.PrintT("none of your bots is done with this quest yet.") end
        elseif #notDone > 0 then
            StaticPopup_Show("FBPANEL_MGR_GQ", T("%d of your bots are not done yet: %s. Turn it in for the others?"):format(#notDone, Names(notDone)), nil,
                function() OrderBots(ready, "turn", "in", e.id) end)
        else
            OrderBots(ready, "turn", "in", e.id)
        end
    elseif key == "item" then
        local who = BotsWhere(e, bots, function(q) return q ~= nil end)
        if e.item and #who > 0 then OrderBots(who, "useitem", e.item) end
    elseif key == "drop" then
        local who = BotsWhere(e, bots, function(q) return q ~= nil end)
        if #who > 0 then
            StaticPopup_Show("FBPANEL_MGR_GQ", T("%d of your bots abandon \"%s\". Go ahead?"):format(#who, e.title), nil,
                function() OrderBots(who, "drop", "quest", e.id) end)
        end
    end
end

-- the tooltip of a bot chip: the bot, its state, every objective
local function ChipTip(chip)
    local b, q, e = chip.bot, chip.q, chip.entry
    if not b then return end
    GameTooltip:SetOwner(chip, "ANCHOR_RIGHT")
    local cc = ClassColor(b.class)
    GameTooltip:SetText(b.name, cc[1], cc[2], cc[3])
    if not q then
        GameTooltip:AddLine(T("Not in its quest log (never taken, or already handed in)."), 0.88, 0.34, 0.34, true)
    else
        if q.status == 1 then GameTooltip:AddLine(T("Done: ready to hand in."), 0.36, 0.78, 0.52)
        elseif q.status == 5 then GameTooltip:AddLine(T("(Failed)"), 0.88, 0.34, 0.34)
        else GameTooltip:AddLine(T("In progress"), 0.94, 0.64, 0.24) end
        for _, o in ipairs(q.objectives) do
            local full = o.need > 0 and o.have >= o.need
            GameTooltip:AddLine((o.need > 1 and (o.have .. "/" .. o.need .. "  ") or "") .. (o.text ~= "" and o.text or T("Objective")),
                full and 0.36 or 1, full and 0.78 or 1, full and 0.52 or 1, true)
        end
    end
    GameTooltip:Show()
end

sections.gquests = {
    every = 15,
    request = RequestGroupQuests,
    build = function(p)
        Section(p, 0, "GROUP QUESTS", UI.VIOLET)
        p.summary = UI.NewText(p, 10, UI.THEME.muted)
        p.summary:SetPoint("TOPLEFT", p, "TOPLEFT", 0, -20)
        p.summary:SetWidth(FULL_W)
        p.summary:SetJustifyH("LEFT")
        -- the group's quest orders: everybody at once
        local bw = 118
        local tools = {
            { "Accept All", UI.GREEN, I .. "INV_Misc_Note_02", "Your bots take the quests the quest givers near them offer (for the next 45 seconds).", function() if ns.Say then ns.Say("accept") end; After(4, RequestGroupQuests) end },
            { "Turn In All", UI.AMBER, I .. "INV_Misc_Coin_01", "Your bots hand in every finished quest at the quest giver in reach.", function() if ns.Say then ns.Say("turn in") end; After(4, RequestGroupQuests) end },
            { "Share All", UI.TEAL, I .. "INV_Letter_15", "Your bots share their quests with the group.", function() if ns.Say then ns.Say("share") end; After(4, RequestGroupQuests) end },
            { "Abandon All", UI.RED, I .. "Spell_Shadow_DeathScream", "Every bot of yours in the group abandons ALL quests in its log (asks first), so it no longer rolls on your quest items. Your own quests stay.", function() if ns.Team and ns.Team.AbandonAll then ns.Team.AbandonAll() end end },
        }
        p.tools = {}
        for i, t in ipairs(tools) do
            local b = IconButton(p, bw, 28, t[1], t[2], t[3], t[4], t[5])
            b:SetPoint("TOPLEFT", p, "TOPLEFT", (i - 1) * (bw + 4), -40)
            p.tools[i] = b
        end
        -- use an object near the bots: crates, flowers, braziers ("use <name>" as a group order)
        local box = Box(p, UI.THEME.bg)
        box:SetSize(FULL_W - 4 * (bw + 4) - 96, 28)
        box:SetPoint("TOPLEFT", p, "TOPLEFT", 4 * (bw + 4) + 6, -40)
        local eb = CreateFrame("EditBox", nil, box)
        eb:SetPoint("TOPLEFT", 8, 0)
        eb:SetPoint("BOTTOMRIGHT", -6, 0)
        eb:SetFontObject("ChatFontNormal")
        eb:SetAutoFocus(false)
        eb:SetMaxLetters(40)
        local ph = Static(UI.NewText(box, 9, UI.THEME.muted), "Object name (crate, flower ...)")
        ph:SetPoint("LEFT", box, "LEFT", 9, 0)
        eb:SetScript("OnTextChanged", function(self) ph:SetShown(self:GetText() == "") end)
        eb:SetScript("OnEscapePressed", function(self) self:ClearFocus() end)
        eb:SetScript("OnEditFocusGained", function() UI.SetTex(box.bd, UI.THEME.gold) end)
        eb:SetScript("OnEditFocusLost", function() UI.SetTex(box.bd, UI.THEME.border) end)
        local use = IconButton(p, 88, 28, "Use", UI.VIOLET, I .. "INV_Misc_Gear_01",
            "Your bots near an object with this name (within 30 yards) walk over and use it once: quest crates, flowers, braziers. They stay there until you say Follow.",
            function()
                local name = strtrim(eb:GetText() or "")
                if name ~= "" and ns.Say then ns.Say("use " .. name:lower()) end
                eb:ClearFocus()
            end)
        use:SetPoint("TOPLEFT", box, "TOPRIGHT", 4, 0)
        eb:SetScript("OnEnterPressed", function() use.action(use) end)
        p.useBtn = use
        p.objBox = eb

        -- the quest cards
        local area = CreateFrame("Frame", nil, p)
        area:SetPoint("TOPLEFT", p, "TOPLEFT", 0, -80)
        area:SetPoint("BOTTOMRIGHT", p, "BOTTOMRIGHT", 0, 0)
        area:EnableMouseWheel(true)
        area:SetScript("OnMouseWheel", function(_, delta)
            gq.offset = math.max(0, gq.offset - delta)
            sections.gquests.refresh()
        end)
        p.rowsShown = math.floor((PANE_TOP + PANE_H - BODY_TOP - PAD - 80 + 6) / GQ_ROWS_STEP)
        p.cards = {}
        local actW = #GQ_ACTIONS * 30
        for i = 1, p.rowsShown do
            local c = Box(area)
            c:SetSize(FULL_W, GQ_CARD_H)
            c:SetPoint("TOPLEFT", area, "TOPLEFT", 0, -(i - 1) * GQ_ROWS_STEP)
            c.strip = UI.Tex(c, "ARTWORK", UI.THEME.muted)
            c.strip:SetPoint("TOPLEFT", 1, -1)
            c.strip:SetPoint("BOTTOMLEFT", 1, 1)
            c.strip:SetWidth(3)
            c.lvl = UI.NewText(c, 10, UI.THEME.text)
            c.lvl:SetPoint("TOPLEFT", c, "TOPLEFT", 12, -9)
            c.lvl:SetWidth(24)
            c.lvl:SetJustifyH("LEFT")
            c.title = UI.NewText(c, 12, UI.THEME.text)
            c.title:SetPoint("LEFT", c.lvl, "RIGHT", 2, 0)
            c.title:SetWidth(FULL_W - actW - 60)
            c.title:SetJustifyH("LEFT")
            c.title:SetWordWrap(false)
            c.count = UI.NewText(c, 9, UI.THEME.muted)
            c.count:SetPoint("TOPLEFT", c, "TOPLEFT", 12, -28)
            c.count:SetWidth(190)
            c.count:SetJustifyH("LEFT")
            local track = UI.Tex(c, "BACKGROUND", UI.THEME.btn)
            track:SetPoint("BOTTOMLEFT", c, "BOTTOMLEFT", 12, 12)
            track:SetSize(176, 6)
            c.bar = UI.Tex(c, "ARTWORK", UI.GREEN)
            c.bar:SetPoint("LEFT", track, "LEFT", 0, 0)
            c.bar:SetHeight(6)
            c.you = Pill(c)
            c.you:SetPoint("BOTTOMLEFT", c, "BOTTOMLEFT", 200, 7)
            -- a chip per bot: class icon, frame in the state's colour, the objectives in its tooltip
            c.chips = {}
            for k = 1, GQ_CHIPS do
                local ch = CreateFrame("Button", nil, c)
                ch:SetSize(24, 24)
                ch:SetPoint("TOPLEFT", c, "TOPLEFT", 200 + (k - 1) * 27, -20)
                ch.bd = UI.Tex(ch, "BACKGROUND", UI.THEME.border)
                ch.bd:SetAllPoints()
                ch.icon = ch:CreateTexture(nil, "ARTWORK")
                ch.icon:SetPoint("TOPLEFT", 2, -2)
                ch.icon:SetPoint("BOTTOMRIGHT", -2, 2)
                ch:SetScript("OnEnter", ChipTip)
                ch:SetScript("OnLeave", function() GameTooltip:Hide() end)
                c.chips[k] = ch
            end
            c.more = UI.NewText(c, 9, UI.THEME.muted)
            c.more:SetPoint("LEFT", c.chips[GQ_CHIPS], "RIGHT", 4, 0)
            -- the quest's orders: icon buttons on the right
            c.acts = {}
            for k, a in ipairs(GQ_ACTIONS) do
                local b = UI.MakeIconButton(c, 26)
                b:SetPoint("RIGHT", c, "RIGHT", -10 - (#GQ_ACTIONS - k) * 30, 0)
                local bd = UI.Tex(b, "BORDER", UI.THEME.border)
                bd:SetAllPoints()
                b.icon = b:CreateTexture(nil, "ARTWORK")
                b.icon:SetPoint("TOPLEFT", 1, -1)
                b.icon:SetPoint("BOTTOMRIGHT", -1, 1)
                if a.icon then SetIconTex(b.icon, a.icon) end
                b.def = a
                b.tipFn = function(self)
                    UI.ShowTip(self, T(a.label), T(a.tip), UI.THEME.gold)
                    if a.key == "item" and self.link and GameTooltip then
                        GameTooltip:AddLine(" ")
                        GameTooltip:AddLine(self.link, 1, 1, 1)
                        GameTooltip:Show()
                    end
                end
                b:SetScript("OnClick", function(self) if c.entry then QuestAction(a.key, c.entry, c.bots or {}) end end)
                c.acts[a.key] = b
            end
            p.cards[i] = c
        end
    end,
    refresh = function()
        local p = win.full.gquests
        local list, bots = GroupQuestList()
        if #bots == 0 then
            p.summary:SetText(T("None of your bots is in your group and online: add or call bots, then their quests show here."))
        else
            local asked = 0
            for _, b in ipairs(bots) do if gq.byBot[b.id] then asked = asked + 1 end end
            local allDone = 0
            for _, e in ipairs(list) do if e.have > 0 and e.done == #bots then allDone = allDone + 1 end end
            p.summary:SetText(T("%d quests, %d bots in your group (%d answered). Hover a bot for its objectives."):format(#list, #bots, asked)
                .. (allDone > 0 and ("  " .. T("%d quests done by every bot."):format(allDone)) or ""))
        end
        local maxOffset = math.max(0, #list - p.rowsShown)
        if gq.offset > maxOffset then gq.offset = maxOffset end
        for i, c in ipairs(p.cards) do
            local e = list[i + gq.offset]
            c.entry, c.bots = e, bots
            if not e then
                c:Hide()
            else
                local qc = QuestColor(e.level)
                c.lvl:SetText(e.level > 0 and e.level or "")
                c.lvl:SetTextColor(qc[1], qc[2], qc[3])
                c.title:SetText(e.title)
                local total = #bots
                local strip = (total > 0 and e.done == total) and UI.THEME.ok or (e.have > 0 and UI.AMBER) or UI.THEME.muted
                UI.SetTex(c.strip, strip)
                c.count:SetText(T("Done: %d / %d  ·  in the log: %d / %d"):format(e.done, total, e.have, total))
                c.bar:SetWidth(math.max(1, 176 * (total > 0 and e.done / total or 0)))
                c.bar:SetShown(e.done > 0)
                if e.mine then
                    c.you:Set(e.myDone and T("You: done") or T("You: in progress"), e.myDone and UI.THEME.ok or UI.AMBER, nil, e.myDone and UI.THEME.ok or UI.AMBER)
                else
                    c.you:Set(T("You: not in your log"), UI.THEME.muted, nil, UI.THEME.muted)
                end
                for k, ch in ipairs(c.chips) do
                    local b = bots[k]
                    ch.bot, ch.entry = b, e
                    if b then
                        local q = e.bots[b.id]
                        ch.q = q
                        SetClassTex(ch.icon, b.class)
                        local col = (not q and UI.THEME.bad) or (q.status == 1 and UI.THEME.ok) or (q.status == 5 and UI.THEME.bad) or UI.AMBER
                        UI.SetTex(ch.bd, col)
                        ch.icon:SetDesaturated(q == nil)
                        ch:Show()
                    else
                        ch:Hide()
                    end
                end
                c.more:SetText(#bots > GQ_CHIPS and ("+" .. (#bots - GQ_CHIPS)) or "")
                -- the buttons that can do something here
                local missing, ready, holders = 0, 0, 0
                for _, b in ipairs(bots) do
                    local q = e.bots[b.id]
                    if not q then missing = missing + 1 else holders = holders + 1; if q.status == 1 then ready = ready + 1 end end
                end
                Enable(c.acts.share, (e.mine or holders > 0) and missing > 0)
                Enable(c.acts.accept, missing > 0)
                Enable(c.acts.turnin, ready > 0)
                Enable(c.acts.drop, holders > 0)
                local it = c.acts.item
                it:SetShown(e.item ~= nil)
                if e.item then
                    it.icon:SetTexture(e.itemIcon or (I .. "INV_Misc_QuestionMark"))
                    it.icon:SetTexCoord(0.08, 0.92, 0.08, 0.92)
                    it.link = e.itemLink
                    Enable(it, holders > 0)
                end
                c:Show()
            end
        end
    end,
}

---------------------------------------------------------------------------------------------------- overview section
local CLASS_ORDER = { "WARRIOR", "PALADIN", "HUNTER", "ROGUE", "PRIEST", "SHAMAN", "MAGE", "WARLOCK", "DRUID" }

sections.stats = {
    every = 5,
    request = function() M.RequestRoster() end,
    build = function(p)
        Section(p, 0, "YOUR BOTS", UI.THEME.gold)
        local tw = math.floor((FULL_W - 3 * 6) / 4)
        p.tAll = Tile(p, tw, "Bots", UI.THEME.gold, I .. "INV_Misc_Head_ClockworkGnome_01")
        p.tAll:SetPoint("TOPLEFT", p, "TOPLEFT", 0, -20)
        p.tOnline = Tile(p, tw, "Online", UI.GREEN, I .. "Spell_Holy_Resurrection")
        p.tOnline:SetPoint("TOPLEFT", p.tAll, "TOPRIGHT", 6, 0)
        p.tWith = Tile(p, tw, "With you", UI.TEAL, I .. "INV_Misc_GroupNeedMore")
        p.tWith:SetPoint("TOPLEFT", p.tOnline, "TOPRIGHT", 6, 0)
        p.tSaved = Tile(p, FULL_W - 3 * (tw + 6), "Saved", UI.VIOLET, I .. "INV_Letter_15")
        p.tSaved:SetPoint("TOPLEFT", p.tWith, "TOPRIGHT", 6, 0)

        Section(p, -66, "YOUR GROUP", UI.TEAL)
        p.tTank = Tile(p, tw, "Tanks", UI.BLUE, I .. "INV_Misc_QuestionMark")
        p.tTank:SetPoint("TOPLEFT", p, "TOPLEFT", 0, -86)
        p.tHeal = Tile(p, tw, "Healers", UI.GREEN, I .. "INV_Misc_QuestionMark")
        p.tHeal:SetPoint("TOPLEFT", p.tTank, "TOPRIGHT", 6, 0)
        p.tDps = Tile(p, tw, "Damage", UI.RED, I .. "INV_Misc_QuestionMark")
        p.tDps:SetPoint("TOPLEFT", p.tHeal, "TOPRIGHT", 6, 0)
        p.tLevel = Tile(p, FULL_W - 3 * (tw + 6), "Average level", UI.AMBER, I .. "INV_Misc_Book_09")
        p.tLevel:SetPoint("TOPLEFT", p.tDps, "TOPRIGHT", 6, 0)
        SetRoleTex(p.tTank.icon, "TANK"); SetRoleTex(p.tHeal.icon, "HEALER"); SetRoleTex(p.tDps.icon, "DPS")

        Section(p, -132, "CLASSES", UI.VIOLET)
        p.classRows = {}
        local half = math.floor((FULL_W - 16) / 2)
        for i, token in ipairs(CLASS_ORDER) do
            local col, row = (i <= 5) and 0 or 1, (i <= 5) and (i - 1) or (i - 6)
            local r = CreateFrame("Frame", nil, p)
            r:SetSize(half, 26)
            r:SetPoint("TOPLEFT", p, "TOPLEFT", col * (half + 16), -152 - row * 30)
            r.icon = r:CreateTexture(nil, "ARTWORK")
            r.icon:SetSize(20, 20)
            r.icon:SetPoint("LEFT", r, "LEFT", 0, 0)
            SetClassTex(r.icon, token)
            r.name = UI.NewText(r, 10, ClassColor(token))
            r.name:SetPoint("LEFT", r.icon, "RIGHT", 8, 0)
            r.name:SetWidth(96)
            r.name:SetJustifyH("LEFT")
            r.count = UI.NewText(r, 10, UI.THEME.text)
            r.count:SetPoint("RIGHT", r, "RIGHT", 0, 0)
            local track = UI.Tex(r, "BACKGROUND", UI.THEME.btn)
            track:SetPoint("LEFT", r, "LEFT", 130, 0)
            track:SetPoint("RIGHT", r, "RIGHT", -86, 0)
            track:SetHeight(8)
            r.fill = UI.Tex(r, "ARTWORK", ClassColor(token))
            r.fill:SetPoint("LEFT", track, "LEFT", 0, 0)
            r.fill:SetHeight(8)
            r.trackW = half - 130 - 86
            r.token = token
            p.classRows[i] = r
        end
    end,
    refresh = function()
        local p = win.full.stats
        local online, inGroup, saved = Counts()
        p.tAll.value:SetText(#M.bots)
        p.tOnline.value:SetText(online)
        p.tWith.value:SetText(inGroup)
        p.tSaved.value:SetText(saved)
        local roles, levels, n = { TANK = 0, HEALER = 0, DPS = 0 }, 0, 0
        local perClass, perClassOn, most = {}, {}, 1
        for _, b in ipairs(M.bots) do
            if b.grouped then
                if roles[b.role or ""] then roles[b.role] = roles[b.role] + 1 end
                levels, n = levels + (b.level or 0), n + 1
            end
            perClass[b.class or ""] = (perClass[b.class or ""] or 0) + 1
            if b.online then perClassOn[b.class or ""] = (perClassOn[b.class or ""] or 0) + 1 end
        end
        for _, v in pairs(perClass) do if v > most then most = v end end
        p.tTank.value:SetText(roles.TANK)
        p.tHeal.value:SetText(roles.HEALER)
        p.tDps.value:SetText(roles.DPS)
        p.tLevel.value:SetText(n > 0 and string.format("%.1f", levels / n) or "-")
        for _, r in ipairs(p.classRows) do
            r.name:SetText(ClassName(r.token))
            local c, on = perClass[r.token] or 0, perClassOn[r.token] or 0
            r.count:SetText(T("%d (%d online)"):format(c, on))
            r.fill:SetWidth(math.max(1, r.trackW * c / most))
            r.fill:SetShown(c > 0)
        end
    end,
}

---------------------------------------------------------------------------------------------------- window
local NAV = {
    { key = "bots",  label = "My Bots",  icon = I .. "INV_Misc_Head_ClockworkGnome_01", tip = "Every bot you own: pick one to see its gear, quests, spec and class options." },
    { key = "saved", label = "Saved",    icon = I .. "INV_Letter_15", tip = "Only the bots on your saved list (Call Saved on the TEAM tab brings them)." },
    { key = "gquests", label = "Group Quests", icon = I .. "INV_Misc_Book_08", tip = "Every quest of you and your bots in the group: who has it, how far each bot is, who is done. Share, accept, turn in, use the quest item." },
    { key = "alts",  label = "Alts",     icon = I .. "INV_Misc_GroupNeedMore", tip = "The other characters of your account: log one in as a bot or out again." },
    { key = "stats", label = "Overview", icon = I .. "INV_Misc_Spyglass_02", tip = "Your bots in numbers: online, with you, roles in your group, classes." },
}

local function PaintNav()
    for _, n in ipairs(win.nav) do
        local section = sections[M.section]
        local on = n.key == M.section or (section and n.key == section.parent)
        n.bg:SetAlpha(on and 1 or (n.hover and 0.5 or 0))
        n.bar:SetShown(on)
        local c = on and UI.THEME.gold or UI.THEME.text
        n.label:SetTextColor(c[1], c[2], c[3])
        n.icon:SetDesaturated(not on and not n.hover)
        n.icon:SetAlpha((on or n.hover) and 1 or 0.75)
    end
end

local function ShowSection(key)
    if not win then return end
    local previous = M.section
    M.section = key
    local roster = (key == "bots" or key == "saved")
    win.botView:SetShown(roster)
    for k, fr in pairs(win.full) do fr:SetShown(k == key) end
    PaintNav()
    win.tSection = 0
    if roster then
        M.offset = 0
        RefreshList()
        if previous == "equipment" then ShowTab("inventory") else RefreshTab() end
    else
        if sections[key].enter then sections[key].enter(SelectedBot()) end
        sections[key].refresh()
        sections[key].request()
    end
end

-- For the other files of the add-on: a section of the side bar (left of Overview), before the window is built:
-- def = { build(frame), refresh(), request(), every }. The frame is win.full[key] (M.Kit.Win().full[key]).
function M.AddSection(key, def, label, icon, tip, parent)
    if sections[key] then return end
    sections[key] = def
    if parent then def.parent = parent; return end
    local at = #NAV + 1
    for i, n in ipairs(NAV) do if n.key == "stats" then at = i end end
    table.insert(NAV, at, { key = key, label = label, icon = icon, tip = tip })
end

-- Opens a bot of the roster on a page (Equipment: "Show in My Bots"); false when it is not in the roster (an alt).
function M.Kit.OpenBot(id, tab)
    if not win then return false end
    local found
    for _, b in ipairs(M.bots) do if b.id == id then found = b end end
    if not found then return false end
    ShowSection("bots")
    Select(id)
    if tab and pages[tab] then ShowTab(tab) end
    return true
end
function M.Kit.InRoster(id)
    for _, b in ipairs(M.bots) do if b.id == id then return b end end
    return nil
end

-- the right-click menu of a bot row (the client's own menus, as the ForeverBots add-on uses them)
local function RowMenu(row, b)
    if not (MenuUtil and MenuUtil.CreateContextMenu) then return end
    Select(b.id)
    MenuUtil.CreateContextMenu(row, function(_, root)
        root:CreateTitle(b.name)
        root:CreateButton(T(b.online and "Summon" or "Call"), function() BotLine(b.online and "summon" or "call") end)
        if b.online then
            root:CreateButton(T("Go To"), function() BotLine("goto") end)
            root:CreateButton(T("Dismiss"), function() BotLine("dismiss") end)
            root:CreateButton(T("Regear"), function() BotLine("regear") end)
        end
        if b.saved ~= nil then root:CreateButton(T(b.saved and "Unsave" or "Save"), function() BotLine(b.saved and "unsave" or "save") end) end
        root:CreateDivider()
        root:CreateButton("|cffe05555" .. T("Delete") .. "|r", function()
            StaticPopup_Show("FBPANEL_MGR_DELETE", T("Delete %s for good? The character and its gear are gone."):format(b.name), nil, b.name)
        end)
    end)
end

-- an icon button's label: a smaller font when it is wider than the room right of the icon
local function FitLeft(b)
    if UI.FitLabel and b.label then UI.FitLabel(b.label, b:GetWidth() - 38, { 10, 9, 8 }) end
end

local function Build()
    UI = ns.UI
    local th = UI.THEME
    local f = CreateFrame("Frame", "ForeverBotsPanelManager", UIParent)
    f:SetSize(W, H)
    f:SetFrameStrata("MEDIUM")
    f:SetToplevel(true)
    f:SetClampedToScreen(true)
    f:SetMovable(true)
    f:EnableMouse(true)
    local pos = DB().managerPos
    if pos then f:SetPoint(pos[1], UIParent, pos[2], pos[3], pos[4]) else f:SetPoint("CENTER", UIParent, "CENTER", 0, 40) end
    tinsert(UISpecialFrames, "ForeverBotsPanelManager")       -- Esc closes it
    win = f
    f.full = {}

    -- frame: 1px outline, dark background
    local bd = UI.Tex(f, "BACKGROUND", th.border)
    bd:SetAllPoints()
    local bg = UI.Tex(f, "BORDER", th.bg)
    bg:SetPoint("TOPLEFT", 1, -1)
    bg:SetPoint("BOTTOMRIGHT", -1, 1)

    -- header: dark-to-bronze gradient, gold hairline, the add-on's icon, title, version, counters, refresh, close
    local head = CreateFrame("Frame", nil, f)
    head:SetPoint("TOPLEFT", 1, -1)
    head:SetPoint("TOPRIGHT", -1, -1)
    head:SetHeight(HEAD_H - 1)
    head:EnableMouse(true)
    head:RegisterForDrag("LeftButton")
    head:SetScript("OnDragStart", function() f:StartMoving() end)
    head:SetScript("OnDragStop", function()
        f:StopMovingOrSizing()
        local point, _, rel, x, y = f:GetPoint()
        DB().managerPos = { point, rel, x, y }
    end)
    local hbg = UI.Tex(head, "BACKGROUND", th.header)
    hbg:SetAllPoints()
    if hbg.SetGradient and CreateColor then
        hbg:SetColorTexture(1, 1, 1, 1)
        pcall(hbg.SetGradient, hbg, "VERTICAL", CreateColor(0.07, 0.075, 0.095, 1), CreateColor(0.13, 0.12, 0.10, 1))
    end
    local hline = UI.Tex(f, "ARTWORK", th.gold, 0.6)
    hline:SetHeight(1)
    hline:SetPoint("TOPLEFT", 1, -HEAD_H)
    hline:SetPoint("TOPRIGHT", -1, -HEAD_H)
    local logoBd = UI.Tex(head, "ARTWORK", { 0, 0, 0 })
    logoBd:SetSize(30, 30)
    logoBd:SetPoint("LEFT", head, "LEFT", 10, 0)
    local logo = head:CreateTexture(nil, "OVERLAY")
    logo:SetSize(28, 28)
    logo:SetPoint("CENTER", logoBd, "CENTER")
    SetIconTex(logo, I .. "INV_Misc_Head_ClockworkGnome_01")
    f.title = Static(UI.NewText(head, 15, th.gold), "Your Bots")
    f.title:SetPoint("LEFT", logoBd, "RIGHT", 10, 1)
    local ver = UI.NewText(head, 9, th.muted)
    ver:SetPoint("BOTTOMLEFT", f.title, "BOTTOMRIGHT", 8, 1)
    ver:SetText("ForeverBots Panel" .. (ns.VERSION and (" v" .. ns.VERSION) or ""))

    local close = UI.MakeIconButton(head, 22)
    close:SetPoint("RIGHT", head, "RIGHT", -8, 0)
    for _, rot in ipairs({ 45, -45 }) do
        local l = UI.Tex(close, "ARTWORK", th.muted)
        l:SetSize(13, 2)
        l:SetPoint("CENTER")
        if l.SetRotation then pcall(l.SetRotation, l, math.rad(rot)) end
    end
    close.tipFn = function(self) UI.ShowTip(self, T("Close"), nil, th.gold) end
    close:SetScript("OnClick", function() f:Hide() end)
    local refresh = UI.MakeIconButton(head, 22)
    refresh:SetPoint("RIGHT", close, "LEFT", -4, 0)
    local ri = refresh:CreateTexture(nil, "ARTWORK")
    ri:SetSize(15, 15)
    ri:SetPoint("CENTER")
    ri:SetTexture("Interface\\Buttons\\UI-RefreshButton")
    ri:SetVertexColor(th.muted[1], th.muted[2], th.muted[3])
    refresh.tipFn = function(self) UI.ShowTip(self, T("Refresh"), T("Asks the server for your bots again (the window also does it every few seconds)."), th.gold) end
    refresh:SetScript("OnClick", function()
        M.RequestRoster(); RequestTab()
        if sections[M.section] then sections[M.section].request() end
    end)
    f.refreshBtn = refresh
    f.pWith, f.pAll, f.pAlts = Pill(head), Pill(head), Pill(head)
    f.pAlts:EnableMouse(true)
    f.pAlts:SetScript("OnMouseUp", function() ShowSection("alts") end)

    -- side bar: the sections, one icon each, the open one lit with a gold bar
    local side = CreateFrame("Frame", nil, f)
    side:SetPoint("TOPLEFT", f, "TOPLEFT", 1, -(HEAD_H + 1))
    side:SetPoint("BOTTOMLEFT", f, "BOTTOMLEFT", 1, FOOT_H)
    side:SetWidth(SIDE_W - 1)
    local sbg = UI.Tex(side, "BACKGROUND", th.header)
    sbg:SetAllPoints()
    local sline = UI.Tex(f, "ARTWORK", th.border)
    sline:SetWidth(1)
    sline:SetPoint("TOPLEFT", side, "TOPRIGHT", 0, 0)
    sline:SetPoint("BOTTOMLEFT", side, "BOTTOMRIGHT", 0, 0)
    f.nav = {}
    for i, def in ipairs(NAV) do
        local n = CreateFrame("Button", nil, side)
        n:SetSize(SIDE_W - 13, 38)
        n:SetPoint("TOPLEFT", side, "TOPLEFT", 6, -10 - (i - 1) * 42)
        n.key = def.key
        n.bg = UI.Tex(n, "BACKGROUND", th.btn)
        n.bg:SetAllPoints()
        n.bar = UI.Tex(n, "ARTWORK", th.gold)
        n.bar:SetPoint("TOPLEFT")
        n.bar:SetPoint("BOTTOMLEFT")
        n.bar:SetWidth(3)
        local ibd = UI.Tex(n, "ARTWORK", { 0, 0, 0 })
        ibd:SetSize(28, 28)
        ibd:SetPoint("LEFT", n, "LEFT", 10, 0)
        n.icon = n:CreateTexture(nil, "OVERLAY")
        n.icon:SetSize(26, 26)
        n.icon:SetPoint("CENTER", ibd, "CENTER")
        SetIconTex(n.icon, def.icon)
        n.label = Static(UI.NewText(n, 11, th.text), def.label)
        n.label:SetPoint("LEFT", ibd, "RIGHT", 9, 0)
        n.label:SetWidth(SIDE_W - 66)
        n.label:SetJustifyH("LEFT")
        n:SetScript("OnClick", function() ShowSection(def.key) end)
        n:SetScript("OnEnter", function(self) self.hover = true; PaintNav(); UI.ShowTip(self, T(def.label), T(def.tip), th.gold) end)
        n:SetScript("OnLeave", function(self) self.hover = false; PaintNav(); if GameTooltip then GameTooltip:Hide() end end)
        f.nav[i] = n
    end

    -- New Bot: opens the ForeverBots Creator (ForeverBotsPanel_Creator.lua). Greyed out and without effect unless the realm has
    -- the creator on (asked each time the window opens); it keeps its mouse, so the tooltip can say why. Bottom of the side bar.
    local newBot = IconButton(side, SIDE_W - 13, 34, "New Bot", UI.GREEN, I .. "Spell_Holy_Resurrection",
        "Opens the ForeverBots Creator: pick name, race, class, role and look, then create your own bot.", function(self)
            if self.creatorOn == true and ns.Creator then ns.Creator.Toggle() end
        end)
    newBot:SetPoint("BOTTOMLEFT", side, "BOTTOMLEFT", 6, 10)
    newBot.tipFn = function(self)
        if self.creatorOn ~= true then
            UI.ShowTip(self, T("New Bot"), T("The bot creator is not enabled on this realm."), UI.RED)
        else
            UI.ShowTip(self, T("New Bot"), T("Opens the ForeverBots Creator: pick name, race, class, role and look, then create your own bot."), th.gold)
        end
    end
    function newBot:SetCreatorOn(on)
        self.creatorOn = on
        self:SetAlpha(on == true and 1 or 0.4)
        if self.icon then self.icon:SetDesaturated(on ~= true) end
    end
    newBot:SetCreatorOn(nil)
    f.newBot = newBot

    -- footer: what the mouse does, the server's state
    local foot = CreateFrame("Frame", nil, f)
    foot:SetPoint("BOTTOMLEFT", 1, 1)
    foot:SetPoint("BOTTOMRIGHT", -1, 1)
    foot:SetHeight(FOOT_H - 1)
    local fbg = UI.Tex(foot, "BACKGROUND", th.header)
    fbg:SetAllPoints()
    local fline = UI.Tex(foot, "ARTWORK", th.border)
    fline:SetHeight(1)
    fline:SetPoint("TOPLEFT")
    fline:SetPoint("TOPRIGHT")
    f.hint = Static(UI.NewText(foot, 9, th.muted), "Click: pick a bot  ·  Shift-click: mark  ·  Right-click: menu  ·  Mouse wheel: scroll")
    f.hint:SetPoint("LEFT", foot, "LEFT", 10, 0)
    f.count = UI.NewText(foot, 9, th.muted)
    f.count:SetPoint("RIGHT", foot, "RIGHT", -10, 0)

    -- the roster view (My Bots, Saved): list column, divider, card, tabs, pages
    local view = CreateFrame("Frame", nil, f)
    view:SetAllPoints(f)
    f.botView = view
    local search = Box(view, th.bg)
    search:SetPoint("TOPLEFT", f, "TOPLEFT", LIST_X, -(BODY_TOP + PAD))
    search:SetSize(LIST_W, 24)
    local glass = search:CreateTexture(nil, "OVERLAY")
    glass:SetSize(14, 14)
    glass:SetPoint("LEFT", search, "LEFT", 7, 0)
    SetIconTex(glass, I .. "INV_Misc_Spyglass_02")
    local eb = CreateFrame("EditBox", nil, search)
    eb:SetPoint("TOPLEFT", 26, 0)
    eb:SetPoint("BOTTOMRIGHT", -6, 0)
    eb:SetFontObject("ChatFontNormal")
    eb:SetAutoFocus(false)
    eb:SetMaxLetters(24)
    local ph = Static(UI.NewText(search, 10, th.muted), "Search name")
    ph:SetPoint("LEFT", search, "LEFT", 27, 0)
    eb:SetScript("OnEscapePressed", function(self) self:ClearFocus() end)
    eb:SetScript("OnEnterPressed", function(self) self:ClearFocus() end)
    eb:SetScript("OnEditFocusGained", function() UI.SetTex(search.bd, th.gold) end)
    eb:SetScript("OnEditFocusLost", function() UI.SetTex(search.bd, th.border) end)
    eb:SetScript("OnTextChanged", function(self)
        M.search = strtrim(self:GetText() or "")
        ph:SetShown(self:GetText() == "")
        M.offset = 0
        RefreshList()
    end)
    f.searchBox = eb

    -- filter chips: all / online / in your group
    f.chips = {}
    local cw = math.floor((LIST_W - 8) / 3)
    for i, def in ipairs({ { "all", "All" }, { "online", "Online" }, { "group", "Group" } }) do
        local b = UI.MakeButton(view, (i == 3) and (LIST_W - 2 * (cw + 4)) or cw, 22, def[2], th.gold)
        b.isSegment = true
        UI.Register(b)
        b:SetPoint("TOPLEFT", f, "TOPLEFT", LIST_X + (i - 1) * (cw + 4), -(BODY_TOP + PAD + 30))
        b.action = function()
            M.filter = def[1]
            for _, c in ipairs(f.chips) do c.active = (c.key == M.filter); UI.Paint(c) end
            M.offset = 0
            RefreshList()
        end
        b.key = def[1]
        b.active = (def[1] == M.filter)
        UI.Paint(b)
        f.chips[i] = b
    end
    f.scroll = UI.NewText(view, 9, th.muted)
    f.scroll:SetPoint("BOTTOMRIGHT", f, "BOTTOMLEFT", LIST_X + LIST_W, FOOT_H + 2)
    f.empty = UI.NewText(view, 10, th.muted)
    f.empty:SetPoint("TOPLEFT", f, "TOPLEFT", LIST_X + 4, -(LIST_TOP + 6))
    f.empty:SetWidth(LIST_W - 8)
    f.empty:SetJustifyH("LEFT")

    local divider = UI.Tex(view, "ARTWORK", th.border)
    divider:SetWidth(1)
    divider:SetPoint("TOPLEFT", f, "TOPLEFT", LIST_X + LIST_W + PAD / 2, -(BODY_TOP + 6))
    divider:SetPoint("BOTTOMLEFT", f, "BOTTOMLEFT", LIST_X + LIST_W + PAD / 2, FOOT_H + 4)

    local list = CreateFrame("Frame", nil, view)
    list:SetPoint("TOPLEFT", f, "TOPLEFT", LIST_X, -LIST_TOP)
    list:SetSize(LIST_W, ROWS * ROW_H)
    list:EnableMouseWheel(true)
    list:SetScript("OnMouseWheel", function(_, delta)
        M.offset = math.max(0, M.offset - delta * 3)
        RefreshList()
    end)
    f.rows = {}
    for i = 1, ROWS do
        local row = CreateFrame("Button", nil, list)
        row:SetSize(LIST_W, ROW_H - 2)
        row:SetPoint("TOPLEFT", list, "TOPLEFT", 0, -(i - 1) * ROW_H)
        row:RegisterForClicks("LeftButtonUp", "RightButtonUp")
        row.sel = UI.Tex(row, "BACKGROUND", th.btn)
        row.sel:SetAllPoints()
        row.selStrip = UI.Tex(row, "BORDER", th.gold)
        row.selStrip:SetPoint("TOPRIGHT")
        row.selStrip:SetPoint("BOTTOMRIGHT")
        row.selStrip:SetWidth(2)
        row.hl = UI.Tex(row, "ARTWORK", th.text, 0.05)
        row.hl:SetAllPoints()
        row.hl:Hide()
        row.strip = UI.Tex(row, "BORDER", th.muted)
        row.strip:SetPoint("TOPLEFT")
        row.strip:SetPoint("BOTTOMLEFT")
        row.strip:SetWidth(2)
        -- the mark box: its own button, so a click on it only marks
        row.box = CreateFrame("Button", nil, row)
        row.box:SetSize(14, 14)
        row.box:SetPoint("LEFT", row, "LEFT", 6, 0)
        row.box.bd = UI.Tex(row.box, "BACKGROUND", th.border)
        row.box.bd:SetAllPoints()
        row.box.bg = UI.Tex(row.box, "BORDER", th.bg)
        row.box.bg:SetPoint("TOPLEFT", 1, -1)
        row.box.bg:SetPoint("BOTTOMRIGHT", -1, 1)
        row.tick = row.box:CreateTexture(nil, "OVERLAY")
        row.tick:SetSize(18, 18)
        row.tick:SetPoint("CENTER", 1, 0)
        row.tick:SetTexture("Interface\\Buttons\\UI-CheckBox-Check")
        row.tick:Hide()
        row.box:SetScript("OnClick", function()
            local b = row.bot
            if not b or bulk then return end
            M.marked[b.id] = (not M.marked[b.id]) or nil
            RefreshList()
        end)
        row.box:SetScript("OnEnter", function(self)
            UI.SetTex(self.bd, th.gold)
            UI.ShowTip(self, T("Mark"), T("Marks this bot for Delete Marked. Shift-click on the row does the same."), th.gold)
        end)
        row.box:SetScript("OnLeave", function(self) UI.SetTex(self.bd, th.border); GameTooltip:Hide() end)
        row.icon = row:CreateTexture(nil, "ARTWORK")
        row.icon:SetSize(18, 18)
        row.icon:SetPoint("LEFT", row.box, "RIGHT", 5, 0)
        row.name = UI.NewText(row, 10, th.text)
        row.name:SetPoint("LEFT", row.icon, "RIGHT", 6, 0)
        row.name:SetWidth(80)
        row.name:SetJustifyH("LEFT")
        row.name:SetWordWrap(false)
        row.star = row:CreateTexture(nil, "ARTWORK")
        row.star:SetSize(11, 11)
        row.star:SetPoint("RIGHT", row, "RIGHT", -6, 0)
        row.star:SetTexture("Interface\\TargetingFrame\\UI-RaidTargetingIcon_1")
        row.dot = UI.Tex(row, "ARTWORK", th.muted)
        row.dot:SetSize(6, 6)
        row.dot:SetPoint("RIGHT", row, "RIGHT", -22, 0)
        row.role = row:CreateTexture(nil, "ARTWORK")
        row.role:SetSize(15, 15)
        row.role:SetPoint("RIGHT", row.dot, "LEFT", -6, 0)
        local lvb = UI.Tex(row, "ARTWORK", th.header)
        lvb:SetSize(24, 15)
        lvb:SetPoint("RIGHT", row.role, "LEFT", -5, 0)
        row.lvl = UI.NewText(row, 9, th.text)
        row.lvl:SetPoint("CENTER", lvb, "CENTER", 0, 0)
        row:SetScript("OnClick", function(self, mouse)
            if not self.bot then return end
            if mouse == "RightButton" then RowMenu(self, self.bot)
            elseif IsShiftKeyDown and IsShiftKeyDown() then
                if not bulk then M.marked[self.bot.id] = (not M.marked[self.bot.id]) or nil; RefreshList() end
            else Select(self.bot.id) end
        end)
        row:SetScript("OnEnter", function(self)
            self.hl:Show()
            local b = self.bot
            if not b then return end
            GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
            local cc = ClassColor(b.class)
            GameTooltip:SetText(b.name, cc[1], cc[2], cc[3])
            local race = RaceName(b.race)
            GameTooltip:AddLine(T("Level %s"):format(b.level) .. "  ·  " .. (race and (race .. " ") or "") .. ClassName(b.class)
                .. (RoleText(b.role) ~= "" and (", " .. RoleText(b.role)) or ""), 1, 1, 1)
            local sc = StatusColor(b)
            GameTooltip:AddLine(StatusText(b), sc[1], sc[2], sc[3])
            if b.saved then GameTooltip:AddLine(T("On your saved list"), th.gold[1], th.gold[2], th.gold[3]) end
            GameTooltip:Show()
        end)
        row:SetScript("OnLeave", function(self) self.hl:Hide(); GameTooltip:Hide() end)
        f.rows[i] = row
    end
    BuildBulkBar(f, view, Visible)

    -- the picked bot's card
    local hd = Box(view, th.header)
    hd:SetPoint("TOPLEFT", f, "TOPLEFT", PANE_X, -(BODY_TOP + PAD))
    hd:SetSize(PANE_W, CARD_H)
    hd.frame = Box(hd, { 0.03, 0.035, 0.05, 1 })
    hd.frame:SetSize(70, CARD_H - 12)
    hd.frame:SetPoint("LEFT", hd, "LEFT", 6, 0)
    hd.model = CreateFrame("PlayerModel", nil, hd.frame)
    hd.model:SetPoint("TOPLEFT", 1, -1)
    hd.model:SetPoint("BOTTOMRIGHT", -1, 1)
    hd.crest = hd.frame:CreateTexture(nil, "ARTWORK")
    hd.crest:SetSize(52, 52)
    hd.crest:SetPoint("CENTER")
    hd.name = UI.NewText(hd, 16, th.text)
    hd.name:SetPoint("TOPLEFT", hd.frame, "TOPRIGHT", 12, -4)
    hd.sub = UI.NewText(hd, 10, th.muted)
    hd.sub:SetPoint("TOPLEFT", hd.name, "BOTTOMLEFT", 0, -4)
    hd.sub:SetWidth(PANE_W - 100)
    hd.sub:SetJustifyH("LEFT")
    hd.pSpec, hd.pRole, hd.pStatus, hd.pSaved = Pill(hd), Pill(hd), Pill(hd), Pill(hd)
    f.head = hd

    -- page tabs with icons, then the pages
    f.tabs, f.panes = {}, {}
    local nPages = #PAGE_ORDER
    local tw = math.floor((PANE_W - (nPages - 1) * 3) / nPages)
    for i, key in ipairs(PAGE_ORDER) do
        local b = TabButton(view, (i == nPages) and (PANE_W - (nPages - 1) * (tw + 3)) or tw, PAGE_LABEL[key], PAGE_ICON[key])
        b:SetPoint("TOPLEFT", f, "TOPLEFT", PANE_X + (i - 1) * (tw + 3), -TABS_TOP)
        b.action = function() ShowTab(key) end
        f.tabs[key] = b
        local pane = CreateFrame("Frame", nil, view)
        pane:SetPoint("TOPLEFT", f, "TOPLEFT", PANE_X, -PANE_TOP)
        pane:SetSize(PANE_W, PANE_H)
        pane:Hide()
        f.panes[key] = pane
    end
    for _, key in ipairs(PAGE_ORDER) do pages[key].build(f.panes[key]) end

    -- the sections without the roster
    for key, sec in pairs(sections) do
        local fr = CreateFrame("Frame", nil, f)
        fr:SetPoint("TOPLEFT", f, "TOPLEFT", LIST_X, -(BODY_TOP + PAD + 4))
        fr:SetPoint("BOTTOMRIGHT", f, "BOTTOMRIGHT", -12, FOOT_H + PAD)
        fr:Hide()
        f.full[key] = fr
        sec.build(fr)
    end
    if ns.Net then ns.Net.onPush = OnPush end

    -- while open: the roster every 5 seconds, the open page of the picked bot every 2 (Overview) or as the page says,
    -- the open section as it says
    f:SetScript("OnUpdate", function(self, elapsed)
        self.tRoster = (self.tRoster or 0) + elapsed
        self.tDetail = (self.tDetail or 0) + elapsed
        self.tSection = (self.tSection or 0) + elapsed
        if self.tRoster >= 5 then self.tRoster = 0; M.RequestRoster() end
        local sec = sections[M.section]
        if sec then
            if self.tSection >= (sec.every or 5) then self.tSection = 0; sec.request() end
            return
        end
        local pg = pages[M.tab]
        if self.tDetail >= ((pg and pg.every) or 2) then self.tDetail = 0; RequestTab() end
    end)
    f:SetScript("OnShow", function(self)
        self.tRoster, self.tDetail, self.tSection = 0, 0, 0
        -- New Bot: lit only when the realm has the creator on (no answer: left as it is)
        if ns.Creator and ns.Creator.QueryEnabled then
            ns.Creator.QueryEnabled(function(on) if on ~= nil then self.newBot:SetCreatorOn(on) end end)
        end
        M.Relabel(); M.RequestRoster(); RequestAlts()
        if PlaySound and SOUNDKIT and SOUNDKIT.IG_CHARACTER_INFO_OPEN then pcall(PlaySound, SOUNDKIT.IG_CHARACTER_INFO_OPEN) end
    end)
    f:SetScript("OnHide", function()
        if PlaySound and SOUNDKIT and SOUNDKIT.IG_CHARACTER_INFO_CLOSE then pcall(PlaySound, SOUNDKIT.IG_CHARACTER_INFO_CLOSE) end
    end)
    f:Hide()
    return f
end

-- The panel's language changed: fixed texts follow, the rest is drawn again.
function M.Relabel()
    if not win then return end
    for _, s in ipairs(statics) do s.fs:SetText(T(s.key)) end
    for _, b in pairs(win.tabs) do FitLeft(b) end
    for _, pane in pairs(win.panes) do
        for _, k in ipairs({ "b", "btns" }) do
            for _, b in pairs(pane[k] or {}) do if b.icon then FitLeft(b) end end
        end
        for _, k in ipairs({ "accept", "turnin", "share", "drop" }) do if pane[k] then FitLeft(pane[k]) end end
    end
    for _, b in ipairs(kitButtons) do FitKit(b) end
    RefreshList()
    RefreshTab()
    if sections[M.section] then sections[M.section].refresh() end
end

-- the window is open (the creator asks for the roster again after a new bot)
function M.IsShown() return win ~= nil and win:IsShown() end

-- opens the window on one section (the panel's Group Quests button)
function M.OpenSection(key)
    if not (ns.Net and ns.Net.Ready()) then return M.Toggle() end
    if not win then Build(); ShowTab("details") end
    if not win:IsShown() then win:Show() end
    ShowSection(sections[key] and key or "bots")
end

function M.Toggle()
    if not (ns.Net and ns.Net.Ready()) then
        if ns.PrintT then ns.PrintT("the bot window needs the server's add-on line (prefix PBC), which this client refused.") end
        return
    end
    if not win then Build(); ShowTab("details"); ShowSection("bots") end
    if win:IsShown() then win:Hide() else win:Show() end
end
