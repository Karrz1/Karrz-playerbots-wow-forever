--[[
ForeverBots Panel: the ForeverBots Creator window - ForeverBots Creator, created by Tempritscher (OxideGer).

Make your own permanent bot: name (checked by the server while you type), optional surname, race and gender, class, role and
look, with a 3D preview of the race and gender; then "Create bot". The server (PlayerbotV2 Creator/BotCreatorService) checks
everything again, stores the bot on your account and brings it to you. Laid out like the ForeverGM Panel.

Open: "New Bot" at the bottom of the bot window's side bar, /fbp create, /fbc or /botcreator; all only when the realm has the
creator on (CREATOR_CAPS).
Requests (hidden, ForeverBotsPanel_Net.lua): CREATOR_CAPS_REQ, CREATOR_OPTIONS_REQ, CREATOR_NAMECHECK_REQ, CREATOR_CREATE_REQ
(server: Creator/docs/ADDON_PROTOCOL.md). The server's answer codes are shown in the panel's language (ERROR_TEXT).
]]

local ADDON, ns = ...
local CR = {}
ns.Creator = CR

local function T(s) return ns.T and ns.T(s) or s end
local UI                                   -- ns.UI, looked up when the window is first built

for _, t in ipairs({ "CREATOR_CAPS_RESP", "CREATOR_OPTIONS_RESP", "CREATOR_PREVIEW_RESP", "CREATOR_NAMECHECK_RESP", "CREATOR_CREATE_RESP" }) do
    if ns.Net and ns.Net.ANSWERS then ns.Net.ANSWERS[t] = true end
end

---------------------------------------------------------------------------------------------------- look (ForeverGM Panel)
local C = {
    bg     = { 0.047, 0.051, 0.066, 0.97 },
    side   = { 0.063, 0.069, 0.088, 1 },
    card   = { 0.082, 0.090, 0.114, 1 },
    field  = { 0.035, 0.039, 0.051, 1 },
    border = { 0.180, 0.200, 0.250, 1 },
    btn    = { 0.125, 0.137, 0.173, 1 },
    text   = { 0.925, 0.935, 0.955 },
    muted  = { 0.560, 0.600, 0.670 },
    gold   = { 0.945, 0.745, 0.310 },
    ok     = { 0.360, 0.800, 0.520 },
    bad    = { 0.900, 0.330, 0.330 },
    blue   = { 0.360, 0.620, 0.950 },
    teal   = { 0.330, 0.760, 0.800 },
    violet = { 0.690, 0.560, 0.940 },
    amber  = { 0.960, 0.620, 0.230 },
    green  = { 0.400, 0.780, 0.540 },
}

local W, H = 920, 610
local HEAD_H, FOOT_H = 46, 26
local A_X, A_W = 16, 286                   -- name, race and gender
local B_X, B_W = 318, 296                  -- class, role, look
local P_X, P_W = 630, 274                  -- 3D preview
local LOOK_ROWS, LOOK_ROW_H = 8, 24
local CLASS_TEX = "Interface\\GLUES\\CHARACTERCREATE\\UI-CHARACTERCREATE-CLASSES"
local VERSION = ns.VERSION or "2.11.0"   -- the panel's version: the creator is part of it

local RACE_TOKEN = { [1] = "Human", [2] = "Orc", [3] = "Dwarf", [4] = "Night Elf", [5] = "Undead", [6] = "Tauren",
                     [7] = "Gnome", [8] = "Troll", [95] = "Skyborne", [96] = "Skyborne" }
local CLASS_TOKEN = { [1] = "WARRIOR", [2] = "PALADIN", [3] = "HUNTER", [4] = "ROGUE", [5] = "PRIEST", [6] = "DEATHKNIGHT",
                      [7] = "SHAMAN", [8] = "MAGE", [9] = "WARLOCK", [10] = "MONK", [11] = "DRUID" }
local ROLE_DEF = {
    { key = "t", id = 0, text = "Tank",   color = C.blue },
    { key = "h", id = 1, text = "Healer", color = C.green },
    { key = "d", id = 2, text = "Damage", color = C.bad },
}
-- the professions the server may offer (CREATOR_OPTIONS_RESP): name key and icon
local PROF = {
    [164] = { "Blacksmithing", "Trade_BlackSmithing" }, [165] = { "Leatherworking", "Trade_LeatherWorking" },
    [171] = { "Alchemy", "Trade_Alchemy" }, [182] = { "Herbalism", "Trade_Herbalism" }, [185] = { "Cooking", "INV_Misc_Food_15" },
    [186] = { "Mining", "Trade_Mining" }, [197] = { "Tailoring", "Trade_Tailoring" }, [202] = { "Engineering", "Trade_Engineering" },
    [333] = { "Enchanting", "Trade_Engraving" }, [356] = { "Fishing", "Trade_Fishing" }, [393] = { "Skinning", "INV_Misc_Pelt_Wolf_01" },
    [755] = { "Jewelcrafting", "INV_Misc_Gem_01" }, [773] = { "Inscription", "INV_Inscription_Tradeskill01" },
    [129] = { "First Aid", "Spell_Holy_SealOfSacrifice" },
}
local function ProfName(id) local p = PROF[id or 0]; return p and T(p[1]) or ("#" .. tostring(id)) end
local function ProfIcon(id) local p = PROF[id or 0]; return p and ("Interface\Icons\\" .. p[2]) or nil end
-- the server's answer codes (Creator/CreatorRules.h ErrorText), in the panel's language
local ERROR_TEXT = {
    FEATURE_DISABLED = "The bot creator is not enabled on this realm.",
    BACKEND_UNAVAILABLE = "The bot system is not ready.",
    PERMISSION_DENIED = "You are not allowed to do that.",
    INVALID_NAME = "That name is not allowed.",
    NAME_UNAVAILABLE = "The requested name is unavailable.",
    INVALID_SURNAME = "That surname is not allowed.",
    INVALID_RACE = "Unknown or unavailable race.",
    INVALID_CLASS = "Unknown or unavailable class.",
    INVALID_RACE_CLASS = "That race cannot be that class.",
    INVALID_FACTION = "That race is from the other faction.",
    INVALID_GENDER = "Gender must be male or female.",
    INVALID_ROLE = "That class cannot play that role.",
    INVALID_SPEC = "That specialization does not fit the class and role.",
    INVALID_APPEARANCE = "That appearance is not available.",
    INVALID_PROFESSION = "Pick up to two different primary professions this realm has.",
    GROUP_FULL = "Your group is full.",
    INSTANCE_RESTRICTED = "Not inside a dungeon, raid or battleground.",
    OWNER_LIMIT_REACHED = "You already have the most companions allowed.",
    POOL_LIMIT_REACHED = "The realm has no room for another bot right now.",
    HIRE_RESTRICTED = "This realm uses hired bots: hire one from a Sellsword Captain instead.",
    INSUFFICIENT_FUNDS = "You do not have enough money.",
    COOLDOWN_ACTIVE = "You did that too recently.",
    RATE_LIMITED = "Too many requests. Wait a minute.",
    CREATION_FAILED = "The companion could not be created.",
    PERSISTENCE_FAILED = "The change could not be saved.",
    LOGIN_FAILED = "The companion was created but could not log in: call it from the bot window.",
    BAD_ARGUMENTS = "Wrong arguments.",
    DUPLICATE_REQUEST = "That request was already handled.",
    INTERNAL_ERROR = "Something went wrong. The server log has the details.",
}
local function ErrorText(code, fallback)
    local en = ERROR_TEXT[code or ""]
    if en then return T(en) end
    return fallback or tostring(code)
end

local function Tex(parent, layer, c, a)
    local t = parent:CreateTexture(nil, layer)
    t:SetColorTexture(c[1], c[2], c[3], a or c[4] or 1)
    return t
end
local function SetTex(t, c, a) t:SetColorTexture(c[1], c[2], c[3], a or c[4] or 1) end
local function Mix(a, b, f) return { b[1] + (a[1] - b[1]) * f, b[2] + (a[2] - b[2]) * f, b[3] + (a[3] - b[3]) * f, 1 } end
local function Gradient(t, c1, c2)
    if CreateColor and t.SetGradient then
        pcall(t.SetGradient, t, "VERTICAL", CreateColor(c1[1], c1[2], c1[3], c1[4] or 1), CreateColor(c2[1], c2[2], c2[3], c2[4] or 1))
    end
end
local function SetIcon(t, path)
    if t:SetTexture(path or "Interface\\Icons\\INV_Misc_QuestionMark") == false then t:SetTexture("Interface\\Icons\\INV_Misc_QuestionMark") end
    t:SetTexCoord(0.07, 0.93, 0.07, 0.93)
end
local function Box(frame, fill, border)
    frame.bd = Tex(frame, "BACKGROUND", border or C.border)
    frame.bd:SetAllPoints()
    frame.fill = Tex(frame, "BORDER", fill or C.card)
    frame.fill:SetPoint("TOPLEFT", 1, -1)
    frame.fill:SetPoint("BOTTOMRIGHT", -1, 1)
end

-- texts in the panel's font for its language; key = English text that follows a language change (statics)
local statics = {}
local function Text(parent, size, color, key)
    local fs = UI.NewText(parent, size, color or C.text)
    fs:SetJustifyH("LEFT")
    if key then fs:SetText(T(key)); statics[#statics + 1] = { fs = fs, key = key } end
    return fs
end
local function Tip(owner, title, text, color)
    if not GameTooltip then return end
    local c = color or C.gold
    GameTooltip:SetOwner(owner, "ANCHOR_RIGHT")
    GameTooltip:SetText(title or "", c[1], c[2], c[3], 1, true)
    if text and text ~= "" then GameTooltip:AddLine(text, 1, 1, 1, true) end
    GameTooltip:Show()
end
local function HideTip() if GameTooltip then GameTooltip:Hide() end end

local function Heading(parent, key, color, w)
    local f = CreateFrame("Frame", nil, parent)
    f:SetSize(w, 16)
    local tick = Tex(f, "ARTWORK", color)
    tick:SetSize(3, 10)
    tick:SetPoint("LEFT", 0, 0)
    f.text = Text(f, 11, color, key)
    f.text:SetPoint("LEFT", tick, "RIGHT", 6, 0)
    local line = Tex(f, "ARTWORK", C.border)
    line:SetHeight(1)
    line:SetPoint("LEFT", f.text, "RIGHT", 8, 0)
    line:SetPoint("RIGHT", f, "RIGHT", 0, 0)
    return f
end

-- buttons: style "normal" | "primary" (gold); SetActive = the picked choice of a group (filled with its accent)
local STYLE = {
    normal  = { fill = C.btn, text = C.text },
    primary = { fill = { 0.55, 0.40, 0.12, 1 }, text = { 1, 0.93, 0.75 } },
}
local function Paint(b)
    local st = STYLE[b.style] or STYLE.normal
    local fill = st.fill
    if b.active then fill = Mix(b.accent, C.btn, 0.40) end
    if b.hovered and not b.disabled then fill = Mix(fill, { 1, 1, 1 }, 0.90) end
    if b.down and not b.disabled then fill = Mix(fill, { 0, 0, 0 }, 0.7) end
    SetTex(b.fill, fill)
    if b.active then SetTex(b.bd, b.accent)
    elseif b.hovered and not b.disabled then SetTex(b.bd, b.accent, 0.8)
    else SetTex(b.bd, C.border) end
    local tc = b.disabled and C.muted or st.text
    b.label:SetTextColor(tc[1], tc[2], tc[3])
    b:SetAlpha(b.disabled and 0.5 or 1)
    if b.icon then b.icon:SetDesaturated(b.disabled and true or false) end
end
local function Button(parent, w, h, key, style, accent, icon)
    local b = CreateFrame("Button", nil, parent)
    b:SetSize(w, h)
    b.style, b.accent = style or "normal", accent or C.gold
    Box(b, C.btn)
    local left = 0
    if icon then
        b.icon = b:CreateTexture(nil, "ARTWORK")
        b.icon:SetSize(h - 8, h - 8)
        b.icon:SetPoint("LEFT", b, "LEFT", 5, 0)
        b.icon:SetTexture(icon)
        left = h - 4
    end
    b.label = Text(b, h >= 30 and 13 or 11, C.text, key)
    b.label:SetJustifyH("CENTER")
    if b.label.SetWordWrap then b.label:SetWordWrap(false) end
    b.label:SetPoint("LEFT", b, "LEFT", 4 + left, 0)
    b.label:SetPoint("RIGHT", b, "RIGHT", -4, 0)
    b:RegisterForClicks("LeftButtonUp")
    b:SetMotionScriptsWhileDisabled(true)
    b:SetScript("OnEnter", function(self)
        self.hovered = true
        Paint(self)
        if self.tipKey then Tip(self, self.label:GetText(), T(self.tipKey), self.accent) end
    end)
    b:SetScript("OnLeave", function(self) self.hovered = false; self.down = false; Paint(self); HideTip() end)
    b:SetScript("OnMouseDown", function(self) self.down = true; Paint(self) end)
    b:SetScript("OnMouseUp", function(self) self.down = false; Paint(self) end)
    b:SetScript("OnClick", function(self)
        if self.disabled then return end
        if PlaySound and SOUNDKIT and SOUNDKIT.IG_MAINMENU_OPTION_CHECKBOX_ON then pcall(PlaySound, SOUNDKIT.IG_MAINMENU_OPTION_CHECKBOX_ON) end
        if self.onClick then self.onClick(self) end
    end)
    function b:SetDisabled(v) self.disabled = v and true or false; Paint(self) end
    function b:SetActive(v) self.active = v and true or false; Paint(self) end
    function b:SetLabel(t) self.label:SetText(t) end
    Paint(b)
    return b
end
local function IconButton(parent, size, tipKey)
    local b = CreateFrame("Button", nil, parent)
    b:SetSize(size, size)
    b.hl = Tex(b, "BACKGROUND", C.text)
    b.hl:SetAllPoints()
    b.hl:SetAlpha(0)
    b:SetScript("OnEnter", function(self) self.hl:SetAlpha(0.10); if tipKey then Tip(self, T(tipKey)) end end)
    b:SetScript("OnLeave", function(self) self.hl:SetAlpha(0); HideTip() end)
    b:SetScript("OnClick", function(self) if self.onClick then self.onClick(self) end end)
    return b
end
local function Input(parent, w, h, phKey, maxLetters)
    local box = CreateFrame("EditBox", nil, parent)
    box:SetSize(w, h)
    box:SetAutoFocus(false)
    box:SetFontObject(ChatFontNormal)
    box:SetTextInsets(8, 26, 0, 0)
    box:SetMaxLetters(maxLetters)
    Box(box, C.field)
    box:SetTextColor(C.text[1], C.text[2], C.text[3])
    box.ph = Text(box, 11, C.muted, phKey)
    box.ph:SetPoint("LEFT", box, "LEFT", 8, 0)
    box.ph:SetPoint("RIGHT", box, "RIGHT", -8, 0)
    if box.ph.SetWordWrap then box.ph:SetWordWrap(false) end
    box.light = Tex(box, "OVERLAY", C.border)
    box.light:SetSize(8, 8)
    box.light:SetPoint("RIGHT", box, "RIGHT", -9, 0)
    box.light:Hide()
    function box:SetLight(state)
        if not state then self.light:Hide() return end
        SetTex(self.light, (state == "ok" and C.ok) or (state == "bad" and C.bad) or C.amber)
        self.light:Show()
    end
    local function Ph(self) self.ph:SetShown(self:GetText() == "" and not self:HasFocus()) end
    box:SetScript("OnEditFocusGained", function(self) SetTex(self.bd, C.gold, 0.8); Ph(self) end)
    box:SetScript("OnEditFocusLost", function(self) SetTex(self.bd, C.border); Ph(self) end)
    box:SetScript("OnEscapePressed", function(self) self:ClearFocus() end)
    box:SetScript("OnEnterPressed", function(self) self:ClearFocus() end)
    box:SetScript("OnTabPressed", function(self) if self.nextBox then self.nextBox:SetFocus() else self:ClearFocus() end end)
    box:SetScript("OnTextChanged", function(self, user) Ph(self); if self.onChange then self.onChange(self, user) end end)
    box:SetScript("OnEnter", function(self) if self.tipKey then Tip(self, T(phKey), T(self.tipKey)) end end)
    box:SetScript("OnLeave", HideTip)
    return box
end

---------------------------------------------------------------------------------------------------- names
local function RaceName(id) return T(RACE_TOKEN[id] or ("#" .. tostring(id))) end
local function ClassName(id)
    local token = CLASS_TOKEN[id]
    for _, c in ipairs(ns.Team and ns.Team.CLASSES or {}) do
        if token and c.key:upper() == token then return T(c.label) end
    end
    local name = token and LOCALIZED_CLASS_NAMES_MALE and LOCALIZED_CLASS_NAMES_MALE[token]
    return name or (token and (token:sub(1, 1) .. token:sub(2):lower())) or ("#" .. tostring(id))
end
local function ClassColor(id)
    local c = RAID_CLASS_COLORS and RAID_CLASS_COLORS[CLASS_TOKEN[id] or ""]
    return c and { c.r, c.g, c.b } or C.gold
end
local function Money(copper)
    copper = tonumber(copper) or 0
    if GetCoinTextureString then
        local ok, s = pcall(GetCoinTextureString, copper)
        if ok and type(s) == "string" then return s end
    end
    local g, s, c = math.floor(copper / 10000), math.floor(copper / 100) % 100, copper % 100
    return (g > 0 and (g .. "g ") or "") .. ((g > 0 or s > 0) and (s .. "s ") or "") .. c .. "c"
end
local function ULen(s) local _, n = s:gsub("[^\128-\191]", ""); return n end
local function NewRequestId()
    local chars, out = "ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz23456789", {}
    for i = 1, 12 do
        local k = math.random(1, #chars)
        out[i] = chars:sub(k, k)
    end
    return table.concat(out)
end

---------------------------------------------------------------------------------------------------- state
local S = {
    caps = nil, races = {}, roles = {},
    looks = {}, lookKey = nil, lookVals = {}, lookOffset = 0, display = nil,
    race = nil, gender = 0, cls = nil, role = nil,
    primaries = {}, secondaries = {}, prof = {},   -- prof[1], prof[2]: the picked primaries (nil = automatic, by class)
    nameState = nil, nameMsg = nil, nameChecked = nil, nameTimer = nil,
    busy = false, loaded = false, failed = nil, result = nil, made = nil,
}
CR.S = S
local win
local Refresh, RequestLooks

local function RaceEntry(id)
    for _, r in ipairs(S.races) do if r.id == id then return r end end
    return nil
end
local function ClassAllowed(race, cls)
    local r = RaceEntry(race)
    if not r then return false end
    for _, c in ipairs(r.classes) do if c == cls then return true end end
    return false
end
-- every class at least one offered race can be, lowest class id first: the class buttons show all of them, so race and
-- class can be picked in any order (what does not fit the other pick is grayed out)
local function AllClasses()
    local seen, out = {}, {}
    for _, r in ipairs(S.races) do
        if not r.other then
            for _, c in ipairs(r.classes) do
                if not seen[c] then seen[c] = true; out[#out + 1] = c end
            end
        end
    end
    table.sort(out)
    return out
end
local function ClassOffered(cls)
    for _, c in ipairs(AllClasses()) do if c == cls then return true end end
    return false
end
local function Now() return GetTime and GetTime() or 0 end

---------------------------------------------------------------------------------------------------- server answers
local function ParseCaps(f)
    local sw, cost = { strsplit(",", f[4] or "") }, { strsplit(",", f[7] or "") }
    return { on = f[1] == "1", create = sw[1] ~= "0", surnameSwitch = sw[2] ~= "0", owned = tonumber(f[5]) or 0,
             max = tonumber(f[6]) or 0, cost = tonumber(cost[1]) or 0, cooldownUntil = Now() + (tonumber(f[8]) or 0),
             surnames = f[9] == "1" }
end
local function ParseOptions(f)
    local races, roles = {}, {}
    for part in (f[1] or ""):gmatch("[^;]+") do
        local race, list = part:match("^(%d+):(.*)$")
        if race then
            -- "!" at the end: a race of the other faction (shown grayed out, not creatable for this character)
            local e = { id = tonumber(race), classes = {}, other = list:find("!", 1, true) ~= nil }
            for c in list:gmatch("%d+") do e.classes[#e.classes + 1] = tonumber(c) end
            races[#races + 1] = e
        end
    end
    for part in (f[2] or ""):gmatch("[^;]+") do
        local cls, list = part:match("^(%d+):(.*)$")
        if cls then
            local r = {}
            for k in list:gmatch("[thd]") do r[k] = true end
            roles[tonumber(cls)] = r
        end
    end
    return races, roles
end
local function ParseSkills(text)
    local out = {}
    for id in (text or ""):gmatch("%d+") do out[#out + 1] = tonumber(id) end
    return out
end
local function ParseLooks(text)
    local looks = {}
    for part in (text or ""):gmatch("[^;]+") do
        local name, n = part:match("^(.*):(%d+)$")
        if name and tonumber(n) and tonumber(n) > 0 then looks[#looks + 1] = { name = name, choices = tonumber(n) } end
    end
    return looks
end

local NO_ANSWER = "No answer from the server. Is it a WoW Forever server with the bot creator?"
local function Load()
    local Net = ns.Net
    S.failed, S.loaded = nil, false
    if not (Net and Net.Ready()) then S.failed = T(NO_ANSWER); Refresh() return end
    Refresh()
    Net.Request("CREATOR_CAPS_REQ", {}, function(f)
        if not f then S.failed = T(NO_ANSWER); Refresh() return end
        S.caps = ParseCaps(f)
        if not S.caps.on then S.loaded = true; Refresh() return end
        Net.Request("CREATOR_OPTIONS_REQ", {}, function(o)
            if not o then S.failed = T(NO_ANSWER); Refresh() return end
            if o[1] == "FEATURE_DISABLED" then S.caps.on = false; S.loaded = true; Refresh() return end
            S.races, S.roles = ParseOptions(o)
            -- an older server sends no professions: the selects stay hidden and the bot gets the class pairing
            S.primaries, S.secondaries = ParseSkills(o[5]), ParseSkills(o[6])
            for i = 1, 2 do
                local still = false
                for _, id in ipairs(S.primaries) do if id == S.prof[i] then still = true end end
                if not still then S.prof[i] = nil end
            end
            local picked = S.race and RaceEntry(S.race)
            if S.race and (not picked or picked.other) then S.race, S.cls, S.role = nil, nil, nil end
            if S.cls and not ClassOffered(S.cls) then S.cls, S.role = nil, nil end
            S.loaded = true
            Refresh()
            RequestLooks()
        end)
    end)
end

local RequestPreview
-- look options and the model of the picked race, gender and class
function RequestLooks()
    if not (ns.Net and S.race and S.cls) then
        S.looks, S.lookKey, S.lookVals, S.display = {}, nil, {}, nil
        Refresh()
        return
    end
    local key = S.race .. ":" .. S.gender .. ":" .. S.cls
    if key == S.lookKey then return end
    ns.Net.Request("CREATOR_OPTIONS_REQ", { tostring(S.race), tostring(S.gender), tostring(S.cls) }, function(o)
        if not o or o[1] == "FEATURE_DISABLED" then return end
        if key ~= (S.race and S.cls and (S.race .. ":" .. S.gender .. ":" .. S.cls)) then return end   -- picked something else since
        S.looks, S.lookKey, S.lookVals, S.lookOffset = ParseLooks(o[3]), key, {}, 0
        -- the closest NPC model only stands in when the preview gets no answer: no change of figure in between
        S.display, S.exact, S.fallback = nil, false, tonumber(o[4])
        for i = 1, #S.looks do S.lookVals[i] = 0 end
        Refresh()
        RequestPreview()   -- the exact model of the new pick
    end)
end

-- After a pick or a look change: ask the server for the model of the chosen values (CREATOR_PREVIEW). It answers with the
-- closest NPC model and, when it can, the exact look as a model made for this client (its rows come as
-- hotfixes just before the answer); the exact one is shown when there. LookChanged waits a moment so a row of clicks on the
-- arrows sends one request.
RequestPreview = function()
    if not (ns.Net and S.race and S.cls and S.lookKey) then return end
    local key = S.lookKey
    local look = {}
    for i = 1, #S.looks do look[i] = tostring(S.lookVals[i] or 0) end
    ns.Net.Request("CREATOR_PREVIEW_REQ", { tostring(S.race), tostring(S.gender), tostring(S.cls), table.concat(look, ",") }, function(o)
        if key ~= S.lookKey then return end   -- picked another race, gender or class since
        if not o then
            if not S.display and S.fallback then S.display = S.fallback; Refresh() end
            return
        end
        local exact, closest = tonumber(o[2]), tonumber(o[1])
        local id = (exact and exact > 0) and exact or closest
        if id and id > 0 and id ~= S.display then S.display, S.exact = id, (exact and exact > 0) and true or false; Refresh() end
    end)
end
local function LookChanged()
    if S.previewTimer then S.previewTimer:Cancel(); S.previewTimer = nil end
    if C_Timer and C_Timer.NewTimer then S.previewTimer = C_Timer.NewTimer(0.35, RequestPreview) else RequestPreview() end
end

---------------------------------------------------------------------------------------------------- name and surname
local function NameLocal(name)
    if name == "" then return false, T("Type a name.") end
    if name:find("[%d%s%p]") then return false, T("Letters only, 2 to 12.") end
    local n = ULen(name)
    if n < 2 or n > 12 then return false, T("Letters only, 2 to 12.") end
    return true
end
local function CurrentName() return win and strtrim(win.name:GetText() or "") or "" end

local function CheckName()
    S.nameTimer = nil
    local name = CurrentName()
    local ok, why = NameLocal(name)
    if not ok then S.nameState, S.nameMsg = (name ~= "") and "bad" or nil, (name ~= "") and why or nil; Refresh() return end
    S.nameState, S.nameMsg = "wait", T("Checking the name ...")
    Refresh()
    ns.Net.Request("CREATOR_NAMECHECK_REQ", { name }, function(f)
        if CurrentName() ~= name then return end   -- typed on since
        if not f then S.nameState, S.nameMsg = "bad", T(NO_ANSWER)
        elseif f[1] == "OK" then S.nameState, S.nameMsg, S.nameChecked = "ok", T("Name is free."), name
        else S.nameState, S.nameMsg = "bad", ErrorText(f[1], f[2]) end
        Refresh()
    end)
end
local function NameChanged()
    S.nameChecked = nil
    if S.nameTimer then S.nameTimer:Cancel(); S.nameTimer = nil end
    local name = CurrentName()
    local ok, why = NameLocal(name)
    if not ok then
        S.nameState, S.nameMsg = (name ~= "") and "bad" or nil, (name ~= "") and why or nil
        Refresh()
        return
    end
    S.nameState, S.nameMsg = "wait", T("Checking the name ...")
    Refresh()
    if C_Timer and C_Timer.NewTimer then S.nameTimer = C_Timer.NewTimer(0.8, CheckName) else CheckName() end
end
local function SurnameState()
    local s = strtrim(win.surname:GetText() or "")
    if s == "" then return true, s end
    if not (S.caps and S.caps.surnames and S.caps.surnameSwitch) then return false, s, T("Surnames are off on this realm.") end
    if ULen(s) > 48 or s:find("|", 1, true) or s:find("  ", 1, true) then return false, s, T("The surname is not valid.") end
    return true, s
end

-- what is still missing (nil = ready to create)
local function Missing()
    if S.failed then return S.failed end
    if not S.loaded then return T("Asking the server ...") end
    local caps = S.caps
    if not caps or not caps.on then return ErrorText("FEATURE_DISABLED") end
    if not caps.create then return T("You may not create bots on this realm.") end
    if caps.max > 0 and caps.owned >= caps.max then return ErrorText("OWNER_LIMIT_REACHED") end
    local name = CurrentName()
    if name == "" then return T("Type a name.") end
    if S.nameState == "bad" then return T("Pick another name.") end
    if S.nameState ~= "ok" or S.nameChecked ~= name then return T("Wait for the name check.") end
    local sOk, _, sWhy = SurnameState()
    if not sOk then return sWhy end
    if not S.race then return T("Pick a race.") end
    if not S.cls then return T("Pick a class.") end
    if S.role == nil then return T("Pick a role.") end
    local left = math.ceil((caps.cooldownUntil or 0) - Now())
    if left > 0 then return T("Wait %d s"):format(left) end
    return nil
end

---------------------------------------------------------------------------------------------------- preview
-- the race and gender's character model (the server sends ChrModel.DisplayID); after a creation the real bot once it is
-- in your group. The look options cannot be drawn on a model before the bot exists: the client only does that on the
-- character screen and at the barber.
local function UnitOfName(name)
    if not name then return nil end
    local n = (IsInRaid and IsInRaid()) and 40 or 4
    local prefix = (IsInRaid and IsInRaid()) and "raid" or "party"
    for i = 1, n do
        local u = prefix .. i
        if UnitExists(u) and UnitName(u) == name then return u end
    end
    return nil
end
local function ShowPreview()
    if not win then return end
    local pv = win.preview
    local unit = S.made and UnitOfName(S.made)
    -- Before the bot exists: the server sends a finished, textured model of the race and gender (an NPC display of the same
    -- body, see CREATOR_OPTIONS_RESP). Until it has (no class picked yet), SetCustomRace on the player model is tried.
    local want = unit and ("unit:" .. unit) or (S.display and ("display:" .. S.display))
                 or (S.race and pv.model.SetCustomRace and ("race:" .. S.race .. ":" .. (S.gender or 0))) or nil
    if want ~= pv.current then
        pv.current = want
        local m = pv.model
        if m.ClearModel then pcall(m.ClearModel, m) end
        if unit then
            pcall(m.SetUnit, m, unit)
        elseif S.display then
            pcall(m.SetDisplayInfo, m, S.display)
            -- The exact model's rows come as a hotfix push that the client applies a moment after the add-on reads the
            -- answer: load it again shortly after (twice, for a slow frame), or the window stays empty.
            if S.exact and C_Timer and C_Timer.After then
                local id = S.display
                for _, delay in ipairs({ 0.2, 0.8 }) do
                    C_Timer.After(delay, function()
                        if S.display ~= id or pv.current ~= want then return end
                        if m.ClearModel then pcall(m.ClearModel, m) end
                        pcall(m.SetDisplayInfo, m, id)
                        pcall(m.SetFacing, m, pv.facing or 0)
                        if m.SetPortraitZoom then pcall(m.SetPortraitZoom, m, pv.face and 1 or 0) end
                        if m.SetCamDistanceScale then pcall(m.SetCamDistanceScale, m, pv.zoom or 1) end
                    end)
                end
            end
        elseif S.race and m.SetCustomRace then
            pcall(m.SetUnit, m, "player")
            if pcall(m.SetCustomRace, m, S.race, S.gender or 0) and m.Undress then pcall(m.Undress, m) end
        end
        pcall(m.SetFacing, m, pv.facing or 0)
        if m.SetPortraitZoom then pcall(m.SetPortraitZoom, m, pv.face and 1 or 0) end
        if m.SetCamDistanceScale then pcall(m.SetCamDistanceScale, m, pv.zoom or 1) end
    end
    pv.model:SetShown(want ~= nil)
    pv.hint:SetShown(want ~= nil)
    pv.faceButton:SetShown(want ~= nil)
    if unit then pv.note:SetText(T("Your new bot, as it looks now."))
    elseif want and S.exact then pv.note:SetText(T("Your bot as it will look. Values on Random show their first choice."))
    elseif want then pv.note:SetText(T("The closest model to your choices. Your exact look is applied when the bot is created."))
    else pv.note:SetText(T("Pick a race, gender and class to see the model.")) end
end

---------------------------------------------------------------------------------------------------- create
local function Create()
    if S.busy or Missing() then return end
    local name = CurrentName()
    local _, surname = SurnameState()
    local look, any = {}, false
    for i = 1, #S.looks do
        look[i] = tostring(S.lookVals[i] or 0)
        if (S.lookVals[i] or 0) ~= 0 then any = true end
    end
    local profs = {}
    for i = 1, 2 do if S.prof[i] then profs[#profs + 1] = tostring(S.prof[i]) end end
    S.busy, S.result = true, nil
    Refresh()
    ns.Net.Request("CREATOR_CREATE_REQ", { NewRequestId(), name, surname, tostring(S.race), tostring(S.cls), tostring(S.role),
                                           tostring(S.gender), "", any and table.concat(look, ",") or "",
                                           table.concat(profs, ".") }, function(f)
        S.busy = false
        if not f then
            S.result = { ok = false, text = T(NO_ANSWER) }
        elseif f[2] == "OK" then
            S.result = { ok = true, text = (f[3] == "ready" and T("Your bot %s was created.") or T("Your bot %s is being created. It joins you in a moment.")):format(name) }
            S.made = name
            if ns.Manager and ns.Manager.IsShown and ns.Manager.IsShown() and C_Timer and C_Timer.After then
                C_Timer.After(2, ns.Manager.RequestRoster)
                C_Timer.After(6, ns.Manager.RequestRoster)
            end
            Load()   -- fresh counts and cooldown
        else
            S.result = { ok = false, text = T("Could not create the bot: %s"):format(ErrorText(f[2], f[6])) }
            if f[2] == "NAME_UNAVAILABLE" or f[2] == "INVALID_NAME" then S.nameState, S.nameMsg, S.nameChecked = "bad", ErrorText(f[2], f[6]), nil end
        end
        Refresh()
    end)
end
local function Reset()
    win.name:SetText("")
    win.surname:SetText("")
    S.race, S.cls, S.role, S.gender, S.made = nil, nil, nil, 0, nil
    S.prof = {}
    S.looks, S.lookKey, S.lookVals, S.result, S.display = {}, nil, {}, nil, nil
    S.nameState, S.nameMsg, S.nameChecked = nil, nil, nil
    Refresh()
end

---------------------------------------------------------------------------------------------------- window
local function Build()
    UI = ns.UI
    local f = CreateFrame("Frame", "ForeverBotsPanelCreator", UIParent)
    f:SetSize(W, H)
    f:SetFrameStrata("HIGH")
    f:SetToplevel(true)
    f:SetClampedToScreen(true)
    f:SetMovable(true)
    f:EnableMouse(true)
    Box(f, C.bg)
    local db = ns.GetDB and ns.GetDB() or {}
    local pos = db.creatorPos
    if pos then f:SetPoint(pos[1], UIParent, pos[2], pos[3], pos[4]) else f:SetPoint("CENTER", 0, 30) end
    tinsert(UISpecialFrames, "ForeverBotsPanelCreator")

    -- header: gradient, gold hairline, icon, title, version, close; drag to move
    local head = CreateFrame("Frame", nil, f)
    head:SetPoint("TOPLEFT", 1, -1)
    head:SetPoint("TOPRIGHT", -1, -1)
    head:SetHeight(HEAD_H)
    local hbg = Tex(head, "BACKGROUND", { 1, 1, 1 })
    hbg:SetAllPoints()
    Gradient(hbg, { 0.07, 0.075, 0.095, 1 }, { 0.13, 0.12, 0.10, 1 })
    local hline = Tex(head, "ARTWORK", C.gold, 0.6)
    hline:SetPoint("BOTTOMLEFT")
    hline:SetPoint("BOTTOMRIGHT")
    hline:SetHeight(1)
    head:EnableMouse(true)
    head:RegisterForDrag("LeftButton")
    head:SetScript("OnDragStart", function() f:StartMoving() end)
    head:SetScript("OnDragStop", function()
        f:StopMovingOrSizing()
        local point, _, rel, x, y = f:GetPoint()
        local d = ns.GetDB and ns.GetDB()
        if d then d.creatorPos = { point, rel, x, y } end
    end)
    local logoBd = Tex(head, "ARTWORK", { 0, 0, 0 })
    logoBd:SetSize(30, 30)
    logoBd:SetPoint("LEFT", head, "LEFT", 12, 0)
    local logo = head:CreateTexture(nil, "OVERLAY")
    logo:SetSize(28, 28)
    logo:SetPoint("CENTER", logoBd, "CENTER")
    SetIcon(logo, "Interface\\Icons\\Spell_Holy_Resurrection")
    local title = Text(head, 17, C.gold)
    title:SetText("ForeverBots Creator")
    title:SetPoint("LEFT", logoBd, "RIGHT", 10, 1)
    local ver = Text(head, 10, C.muted)
    ver:SetText("v" .. VERSION)
    ver:SetPoint("BOTTOMLEFT", title, "BOTTOMRIGHT", 8, 1)
    local sub = Text(head, 11, C.muted, "Create your own bot")
    sub:SetPoint("LEFT", ver, "RIGHT", 20, 0)
    local close = IconButton(head, 24, "Close")
    close:SetPoint("RIGHT", -10, 0)
    local x1 = Tex(close, "OVERLAY", C.muted); x1:SetSize(14, 2); x1:SetPoint("CENTER")
    local x2 = Tex(close, "OVERLAY", C.muted); x2:SetSize(14, 2); x2:SetPoint("CENTER")
    if x1.SetRotation then x1:SetRotation(math.rad(45)); x2:SetRotation(math.rad(-45)) end
    close.onClick = function() f:Hide() end

    -- 1. name ---------------------------------------------------------------------------------------------------------------
    local y = -60
    Heading(f, "1. Name", C.gold, A_W):SetPoint("TOPLEFT", f, "TOPLEFT", A_X, y)
    f.name = Input(f, A_W, 26, "Name", 12)
    f.name:SetPoint("TOPLEFT", f, "TOPLEFT", A_X, y - 22)
    f.name.tipKey = "Letters only, 2 to 12. The server checks if it is free while you type."
    f.name.onChange = function(_, user) if user then NameChanged() end end
    f.nameMsg = Text(f, 10, C.muted)
    f.nameMsg:SetPoint("TOPLEFT", f.name, "BOTTOMLEFT", 2, -3)
    f.nameMsg:SetWidth(A_W)
    f.surname = Input(f, A_W, 26, "Surname (optional)", 48)
    f.surname:SetPoint("TOPLEFT", f.name, "BOTTOMLEFT", 0, -20)
    f.surname.tipKey = "Shown after the name, up to 48 characters. Leave empty for none."
    f.surname.onChange = function() Refresh() end
    f.name.nextBox, f.surname.nextBox = f.surname, f.name
    f.surnameMsg = Text(f, 10, C.muted)
    f.surnameMsg:SetPoint("TOPRIGHT", f.surname, "BOTTOMRIGHT", -2, -3)
    f.surnameMsg:SetJustifyH("RIGHT")

    -- 2. race and gender ----------------------------------------------------------------------------------------------------
    y = -200
    Heading(f, "2. Race and gender", C.teal, A_W):SetPoint("TOPLEFT", f, "TOPLEFT", A_X, y)
    local half = (A_W - 6) / 2
    f.genders = {}
    for i, g in ipairs({ { 0, "Male" }, { 1, "Female" } }) do
        local b = Button(f, half, 26, g[2], "normal", C.teal)
        b:SetPoint("TOPLEFT", f, "TOPLEFT", A_X + (i - 1) * (half + 6), y - 22)
        b.onClick = function() S.gender = g[1]; RequestLooks(); Refresh() end
        b.value = g[1]
        f.genders[i] = b
    end
    f.raceButtons = {}
    for i = 1, 10 do
        local b = Button(f, half, 26, nil, "normal", C.teal)
        -- left column: this character's faction (buttons 1-5), right column: the other faction, grayed out (6-10)
        b:SetPoint("TOPLEFT", f, "TOPLEFT", A_X + (i > 5 and 1 or 0) * (half + 6), y - 56 - ((i - 1) % 5) * 30)
        b.onClick = function(self)
            if S.race == self.value then S.race = nil   -- a second click clears the pick
            else
                S.race = self.value
                if S.cls and not ClassAllowed(S.race, S.cls) then S.cls, S.role = nil, nil end
            end
            RequestLooks()
            Refresh()
        end
        b:Hide()
        f.raceButtons[i] = b
    end

    -- 6. professions: two selects (a list that opens upwards), the secondaries every bot gets below ---------------------------
    y = -414
    f.profHeading = Heading(f, "6. Professions", C.green, A_W)
    f.profHeading:SetPoint("TOPLEFT", f, "TOPLEFT", A_X, y)
    local menu = CreateFrame("Frame", nil, f)
    menu:SetFrameStrata("DIALOG")
    menu:SetWidth(A_W - 96)
    Box(menu, C.side, C.green)
    menu:EnableMouse(true)
    menu:Hide()
    menu.rows = {}
    f.profMenu = menu
    local function OpenMenu(sel)
        if menu:IsShown() and menu.owner == sel then menu:Hide() return end
        menu.owner = sel
        local other = S.prof[3 - sel.slot]
        local list = { 0 }
        for _, id in ipairs(S.primaries) do list[#list + 1] = id end
        for i, id in ipairs(list) do
            local r = menu.rows[i]
            if not r then
                r = Button(menu, A_W - 100, 20, nil, "normal", C.green, "Interface\Icons\INV_Misc_QuestionMark")
                r:SetPoint("TOPLEFT", menu, "TOPLEFT", 2, -2 - (i - 1) * 21)
                menu.rows[i] = r
            end
            r.value = id
            r:SetLabel(id == 0 and T("Automatic (by class)") or ProfName(id))
            if id == 0 then r.icon:SetTexture("Interface\Icons\INV_Misc_QuestionMark")
            else r.icon:SetTexture(ProfIcon(id)) end
            r.icon:SetTexCoord(0.07, 0.93, 0.07, 0.93)
            r:SetActive((S.prof[sel.slot] or 0) == id)
            r:SetDisabled(id ~= 0 and id == other)   -- the other select has it already
            r.tipKey = (id ~= 0 and id == other) and "The other select has this profession already." or nil
            r.onClick = function(b)
                S.prof[sel.slot] = (b.value ~= 0) and b.value or nil
                menu:Hide()
                Refresh()
            end
            r:Show()
        end
        for i = #list + 1, #menu.rows do menu.rows[i]:Hide() end
        menu:SetHeight(#list * 21 + 3)
        menu:ClearAllPoints()
        menu:SetPoint("BOTTOMLEFT", sel, "TOPLEFT", 0, 2)
        menu:Show()
    end
    f.profSelects = {}
    for i = 1, 2 do
        local cap = Text(f, 11, C.muted, i == 1 and "Primary 1" or "Primary 2")
        cap:SetPoint("TOPLEFT", f, "TOPLEFT", A_X + 2, y - 27 - (i - 1) * 30)
        cap:SetWidth(90)
        if cap.SetWordWrap then cap:SetWordWrap(false) end
        local sel = Button(f, A_W - 96, 26, nil, "normal", C.green, "Interface\Icons\INV_Misc_QuestionMark")
        sel:SetPoint("TOPLEFT", f, "TOPLEFT", A_X + 96, y - 22 - (i - 1) * 30)
        sel.slot = i
        sel.tipKey = "Automatic: the server picks two professions that fit the class. Professions are learned when the bot is created."
        sel.onClick = OpenMenu
        f.profSelects[i] = sel
    end
    f.profNote = Text(f, 10, C.muted)
    f.profNote:SetPoint("TOPLEFT", f, "TOPLEFT", A_X + 2, y - 84)
    f.profNote:SetWidth(A_W - 4)
    f:HookScript("OnHide", function() menu:Hide() end)

    -- 3. class ----------------------------------------------------------------------------------------------------------------
    y = -60
    Heading(f, "3. Class", C.violet, B_W):SetPoint("TOPLEFT", f, "TOPLEFT", B_X, y)
    local third = (B_W - 12) / 3
    f.classButtons = {}
    for i = 1, 9 do
        local b = Button(f, third, 26, nil, "normal", C.violet, CLASS_TEX)
        b:SetPoint("TOPLEFT", f, "TOPLEFT", B_X + ((i - 1) % 3) * (third + 6), y - 22 - math.floor((i - 1) / 3) * 30)
        b.onClick = function(self)
            if S.cls == self.value then   -- a second click clears the pick
                S.cls, S.role = nil, nil
                RequestLooks()
                Refresh()
                return
            end
            S.cls = self.value
            local r, allowed = S.roles[S.cls] or {}, {}
            for _, d in ipairs(ROLE_DEF) do if r[d.key] then allowed[#allowed + 1] = d.id end end
            if #allowed == 1 then S.role = allowed[1]
            elseif S.role ~= nil then
                local still = false
                for _, id in ipairs(allowed) do if id == S.role then still = true end end
                if not still then S.role = nil end
            end
            RequestLooks()
            Refresh()
        end
        b:Hide()
        f.classButtons[i] = b
    end
    f.classHint = Text(f, 10, C.muted)
    f.classHint:SetPoint("TOPLEFT", f, "TOPLEFT", B_X + 2, y - 26)
    f.classHint:SetWidth(B_W)

    -- 4. role -------------------------------------------------------------------------------------------------------------------
    y = -178
    Heading(f, "4. Role", C.blue, B_W):SetPoint("TOPLEFT", f, "TOPLEFT", B_X, y)
    f.roleButtons = {}
    for i, d in ipairs(ROLE_DEF) do
        local b = Button(f, third, 26, d.text, "normal", d.color)
        b:SetPoint("TOPLEFT", f, "TOPLEFT", B_X + (i - 1) * (third + 6), y - 22)
        b.onClick = function() S.role = d.id; Refresh() end
        b.def = d
        b.tipKey = "Only the roles this class can play are shown."
        f.roleButtons[i] = b
    end

    -- 5. look -------------------------------------------------------------------------------------------------------------------
    y = -240
    Heading(f, "5. Look", C.amber, B_W):SetPoint("TOPLEFT", f, "TOPLEFT", B_X, y)
    local list = CreateFrame("Frame", nil, f)
    list:SetPoint("TOPLEFT", f, "TOPLEFT", B_X, y - 22)
    list:SetSize(B_W, LOOK_ROWS * LOOK_ROW_H + 4)
    Box(list, C.field)
    list:EnableMouseWheel(true)
    list:SetScript("OnMouseWheel", function(_, delta)
        S.lookOffset = math.max(0, math.min(math.max(0, #S.looks - LOOK_ROWS), S.lookOffset - delta))
        Refresh()
    end)
    f.lookRows = {}
    for i = 1, LOOK_ROWS do
        local row = CreateFrame("Frame", nil, list)
        row:SetSize(B_W - 4, LOOK_ROW_H)
        row:SetPoint("TOPLEFT", list, "TOPLEFT", 2, -2 - (i - 1) * LOOK_ROW_H)
        row.name = Text(row, 11, C.text)
        row.name:SetPoint("LEFT", 6, 0)
        row.name:SetWidth(B_W - 150)
        if row.name.SetWordWrap then row.name:SetWordWrap(false) end
        row.prev = Button(row, 20, 20, nil, "normal", C.amber)
        row.prev:SetLabel("<")
        row.value = Button(row, 82, 20, nil, "normal", C.amber)
        row.next = Button(row, 20, 20, nil, "normal", C.amber)
        row.next:SetLabel(">")
        row.next:SetPoint("RIGHT", row, "RIGHT", -4, 0)
        row.value:SetPoint("RIGHT", row.next, "LEFT", -2, 0)
        row.prev:SetPoint("RIGHT", row.value, "LEFT", -2, 0)
        row.value.tipKey = "0 = random. Click the arrows, or the value for random."
        local function Step(d)
            local idx = row.index
            local o = idx and S.looks[idx]
            if not o then return end
            local v = (S.lookVals[idx] or 0) + d
            if v < 0 then v = o.choices elseif v > o.choices then v = 0 end
            S.lookVals[idx] = v
            Refresh()
            LookChanged()
        end
        row.prev.onClick = function() Step(-1) end
        row.next.onClick = function() Step(1) end
        row.value.onClick = function() if row.index then S.lookVals[row.index] = 0; Refresh(); LookChanged() end end
        f.lookRows[i] = row
    end
    f.lookHint = Text(list, 10, C.muted)
    f.lookHint:SetPoint("TOPLEFT", list, "TOPLEFT", 8, -8)
    f.lookHint:SetWidth(B_W - 16)
    f.lookHint:SetJustifyV("TOP")
    f.allRandom = Button(f, B_W, 24, "All random", "normal", C.amber)
    f.allRandom:SetPoint("TOPLEFT", list, "BOTTOMLEFT", 0, -6)
    f.allRandom.tipKey = "Click to make every option random."
    f.allRandom.onClick = function() for i = 1, #S.looks do S.lookVals[i] = 0 end; Refresh(); LookChanged() end

    -- 6. preview --------------------------------------------------------------------------------------------------------------
    y = -60
    Heading(f, "Preview", C.gold, P_W):SetPoint("TOPLEFT", f, "TOPLEFT", P_X, y)
    local pv = CreateFrame("Frame", nil, f)
    pv:SetPoint("TOPLEFT", f, "TOPLEFT", P_X, y - 22)
    pv:SetSize(P_W, 396)
    Box(pv, C.field)
    local glow = Tex(pv, "BORDER", { 1, 1, 1 })
    glow:SetPoint("TOPLEFT", 1, -1)
    glow:SetPoint("BOTTOMRIGHT", -1, 1)
    Gradient(glow, { 0.03, 0.035, 0.045, 1 }, { 0.12, 0.11, 0.09, 1 })
    local floor = Tex(pv, "ARTWORK", C.gold, 0.25)
    floor:SetHeight(1)
    floor:SetPoint("BOTTOMLEFT", 20, 40)
    floor:SetPoint("BOTTOMRIGHT", -20, 40)
    pv.model = CreateFrame("PlayerModel", nil, pv)
    pv.model:SetPoint("TOPLEFT", 2, -2)
    pv.model:SetPoint("BOTTOMRIGHT", -2, 30)
    pv.model:Hide()
    pv.note = Text(pv, 10, C.muted)
    pv.note:SetPoint("BOTTOM", pv, "BOTTOM", 0, 10)
    pv.note:SetWidth(P_W - 20)
    pv.note:SetJustifyH("CENTER")
    pv.hint = Text(pv, 9, C.muted, "Drag: turn · Wheel: zoom")
    pv.hint:SetPoint("TOP", pv, "TOP", 0, -8)
    pv.hint:SetJustifyH("CENTER")
    pv.facing, pv.zoom = 0, 1
    -- face up close (the portrait camera) or the whole body: hair, face and eyes are easier to pick up close
    pv.faceButton = Button(pv, 96, 20, "Face", "normal", C.amber)
    pv.faceButton:SetPoint("TOPRIGHT", pv, "TOPRIGHT", -6, -22)
    pv.faceButton.tipKey = "Shows the face up close, to pick hair and face. Click again for the whole body."
    pv.faceButton.onClick = function(b)
        pv.face = not pv.face
        pv.zoom = 1
        b:SetLabel(T(pv.face and "Whole body" or "Face"))
        b:SetActive(pv.face)
        local m = pv.model
        if m.SetPortraitZoom then pcall(m.SetPortraitZoom, m, pv.face and 1 or 0) end
        if m.SetCamDistanceScale then pcall(m.SetCamDistanceScale, m, 1) end
    end
    pv.faceButton:Hide()
    pv:EnableMouse(true)
    pv:EnableMouseWheel(true)
    pv:SetScript("OnMouseDown", function(self, btn)
        if btn ~= "LeftButton" then return end
        self.dragX = GetCursorPosition()
        self:SetScript("OnUpdate", function(s)
            local x = GetCursorPosition()
            s.facing = s.facing + (x - s.dragX) * 0.012
            s.dragX = x
            pcall(s.model.SetFacing, s.model, s.facing)
        end)
    end)
    pv:SetScript("OnMouseUp", function(self) self:SetScript("OnUpdate", nil) end)
    pv:SetScript("OnHide", function(self) self:SetScript("OnUpdate", nil) end)
    pv:SetScript("OnMouseWheel", function(self, delta)
        self.zoom = math.max(0.4, math.min(3, self.zoom - delta * 0.15))
        if self.model.SetCamDistanceScale then pcall(self.model.SetCamDistanceScale, self.model, self.zoom) end
    end)
    f.preview = pv

    -- action row: what is still missing, then Create bot ----------------------------------------------------------------------
    local sep = Tex(f, "ARTWORK", C.border)
    sep:SetPoint("BOTTOMLEFT", f, "BOTTOMLEFT", 1, FOOT_H + 58)
    sep:SetPoint("BOTTOMRIGHT", f, "BOTTOMRIGHT", -1, FOOT_H + 58)
    sep:SetHeight(1)
    f.status = Text(f, 12, C.text)
    f.status:SetPoint("BOTTOMLEFT", f, "BOTTOMLEFT", A_X, FOOT_H + 22)
    f.status:SetWidth(W - 420)
    f.create = Button(f, 220, 40, "Create bot", "primary", C.gold)
    f.create:SetPoint("BOTTOMRIGHT", f, "BOTTOMRIGHT", -16, FOOT_H + 10)
    f.create.tipKey = "Creates the bot on your account. It is saved for good and comes to you."
    f.create.onClick = Create
    f.again = Button(f, 140, 24, "Try again", "normal", C.gold)
    f.again:SetPoint("BOTTOMRIGHT", f.create, "BOTTOMLEFT", -8, 8)
    f.again.onClick = Load
    f.again:Hide()
    f.another = Button(f, 160, 24, "Make another", "normal", C.ok)
    f.another:SetPoint("BOTTOMRIGHT", f.create, "BOTTOMLEFT", -8, 8)
    f.another.onClick = Reset
    f.another:Hide()

    -- footer: credit left, bots and cost right
    local foot = CreateFrame("Frame", nil, f)
    foot:SetPoint("BOTTOMLEFT", 1, 1)
    foot:SetPoint("BOTTOMRIGHT", -1, 1)
    foot:SetHeight(FOOT_H)
    Tex(foot, "BACKGROUND", C.side):SetAllPoints()
    local fline = Tex(foot, "ARTWORK", C.border)
    fline:SetPoint("TOPLEFT")
    fline:SetPoint("TOPRIGHT")
    fline:SetHeight(1)
    f.credit = Text(foot, 11, C.muted)
    f.credit:SetPoint("LEFT", 12, 0)
    f.info = Text(foot, 11, C.muted)
    f.info:SetPoint("RIGHT", -12, 0)
    f.info:SetJustifyH("RIGHT")

    -- while open: the cooldown counts down, the preview finds the new bot once it joins
    f:SetScript("OnUpdate", function(self, elapsed)
        self.t = (self.t or 0) + elapsed
        if self.t >= 0.5 then
            self.t = 0
            if S.caps and (S.caps.cooldownUntil or 0) > Now() - 1 then Refresh() end
            if S.made then ShowPreview() end
        end
    end)
    f:SetScript("OnShow", function()
        for _, s in ipairs(statics) do s.fs:SetText(T(s.key)) end   -- the panel's language may have changed
        Load()
        if PlaySound and SOUNDKIT and SOUNDKIT.IG_CHARACTER_INFO_OPEN then pcall(PlaySound, SOUNDKIT.IG_CHARACTER_INFO_OPEN) end
    end)
    f:Hide()
    return f
end

---------------------------------------------------------------------------------------------------- refresh
function Refresh()
    if not win then return end
    local f = win
    local ready = S.loaded and S.caps and S.caps.on and S.caps.create and not S.failed

    f.name:SetLight(S.nameState)
    local nc = (S.nameState == "ok" and C.ok) or (S.nameState == "bad" and C.bad) or C.muted
    f.nameMsg:SetTextColor(nc[1], nc[2], nc[3])
    f.nameMsg:SetText(S.nameMsg or "")
    f.name:SetEnabled(ready and true or false)
    local sOk, s, sWhy = SurnameState()
    local surnamesOn = S.caps and S.caps.surnames and S.caps.surnameSwitch
    f.surname:SetEnabled((ready and surnamesOn) and true or false)
    f.surname:SetAlpha((ready and surnamesOn) and 1 or 0.5)
    if S.loaded and not surnamesOn then
        f.surnameMsg:SetTextColor(C.muted[1], C.muted[2], C.muted[3])
        f.surnameMsg:SetText(T("Surnames are off on this realm."))
    else
        local col = sOk and C.muted or C.bad
        f.surnameMsg:SetTextColor(col[1], col[2], col[3])
        f.surnameMsg:SetText(sOk and ("%d / 48"):format(ULen(s)) or sWhy)
    end
    f.surname:SetLight(s ~= "" and (sOk and "ok" or "bad") or nil)

    local slots, own, other = {}, 0, 0
    for _, r in ipairs(S.races) do
        if r.other then other = other + 1; slots[5 + other] = r
        else own = own + 1; slots[own] = r end
    end
    for i, b in ipairs(f.raceButtons) do
        local r = slots[i]
        if r and ready then
            b.value = r.id
            b:SetLabel(RaceName(r.id))
            local fits = not r.other and (not S.cls or ClassAllowed(r.id, S.cls))
            b:SetActive(S.race == r.id)
            b:SetDisabled(S.busy or not fits)
            b.tipKey = r.other and "This race belongs to the other faction."
                or not fits and "This race cannot be the picked class."
                or "Pick race or class first, in any order. Click a choice again to clear it."
            b:Show()
        else
            b:Hide()
        end
    end
    for _, b in ipairs(f.genders) do
        b:SetActive(S.gender == b.value)
        b:SetDisabled(not ready or S.busy)
    end

    local classes = AllClasses()
    for i, b in ipairs(f.classButtons) do
        local cls = classes[i]
        if cls and ready then
            b.value = cls
            b:SetLabel(ClassName(cls))
            local tc = CLASS_ICON_TCOORDS and CLASS_ICON_TCOORDS[CLASS_TOKEN[cls] or ""]
            if tc then b.icon:SetTexCoord(tc[1], tc[2], tc[3], tc[4]); b.icon:Show() else b.icon:Hide() end
            b.accent = ClassColor(cls)
            local fits = not S.race or ClassAllowed(S.race, cls)
            b:SetActive(S.cls == cls)
            b:SetDisabled(S.busy or not fits)
            b.tipKey = not fits and "The picked race cannot be this class."
                or "Pick race or class first, in any order. Click a choice again to clear it."
            b:Show()
        else
            b:Hide()
        end
    end
    f.classHint:SetText("")

    local allowed = S.cls and S.roles[S.cls] or nil
    for _, b in ipairs(f.roleButtons) do
        local ok = ready and allowed and allowed[b.def.key]
        b:SetActive(ok and S.role == b.def.id)
        b:SetDisabled(not ok or S.busy)
    end

    local n = #S.looks
    S.lookOffset = math.max(0, math.min(math.max(0, n - LOOK_ROWS), S.lookOffset))
    for i, row in ipairs(f.lookRows) do
        local idx = i + S.lookOffset
        local o = S.looks[idx]
        if o and ready then
            row.index = idx
            row.name:SetText(T(FBP_LOOK_NAMES and FBP_LOOK_NAMES[o.name] or o.name))   -- the server sends its own data language
            local v = S.lookVals[idx] or 0
            row.value:SetLabel(v == 0 and T("Random") or (v .. " / " .. o.choices))
            row.value:SetActive(v ~= 0)
            row:Show()
        else
            row.index = nil
            row:Hide()
        end
    end
    if not ready then f.lookHint:SetText("")
    elseif not (S.race and S.cls) then f.lookHint:SetText(T("Pick race, gender and class first."))
    elseif n == 0 then f.lookHint:SetText(S.lookKey and T("No look options for this choice: the server picks a look.") or T("Asking the server ..."))
    else f.lookHint:SetText("") end
    f.allRandom:SetDisabled(not ready or n == 0 or S.busy)

    local profsOn = ready and #S.primaries > 0
    for _, sel in ipairs(f.profSelects) do
        local id = S.prof[sel.slot]
        sel:SetLabel(id and ProfName(id) or T("Automatic (by class)"))
        sel.icon:SetTexture(id and ProfIcon(id) or "Interface\Icons\INV_Misc_QuestionMark")
        sel.icon:SetTexCoord(0.07, 0.93, 0.07, 0.93)
        sel:SetActive(id ~= nil)
        sel:SetDisabled(not profsOn or S.busy)
    end
    if not profsOn then f.profMenu:Hide() end
    if not ready then f.profNote:SetText("")
    elseif #S.primaries == 0 then f.profNote:SetText(T("This server picks the professions by class."))
    else
        local names = {}
        for _, id in ipairs(S.secondaries) do names[#names + 1] = ProfName(id) end
        f.profNote:SetText(#names > 0 and T("Always: %s"):format(table.concat(names, ", ")) or "")
    end

    ShowPreview()

    f.credit:SetText("ForeverBots Creator - " .. T("Created by Tempritscher (OxideGer)"))
    local caps = S.caps
    if caps and caps.on then
        local count = caps.max > 0 and T("Bots: %d of %d"):format(caps.owned, caps.max) or T("Bots: %d"):format(caps.owned)
        local cost = caps.cost > 0 and T("Cost: %s"):format(Money(caps.cost)) or T("Cost: free")
        f.info:SetText(count .. "   ·   " .. cost)
    else
        f.info:SetText("")
    end
    local missing = Missing()
    local c, text
    if S.busy then c, text = C.gold, T("Creating ...")
    elseif S.result then c, text = S.result.ok and C.ok or C.bad, S.result.text
    elseif missing then c, text = C.muted, missing
    else c, text = C.ok, T("Everything is set. Click Create bot.") end
    f.status:SetTextColor(c[1], c[2], c[3])
    f.status:SetText(text)
    f.create:SetLabel(S.busy and T("Creating ...") or T("Create bot"))
    f.create:SetDisabled(S.busy or missing ~= nil)
    f.again:SetShown(S.failed ~= nil)
    f.another:SetShown(S.result ~= nil and S.result.ok and not S.busy)
end

---------------------------------------------------------------------------------------------------- entry points
-- Opens only when the realm has the creator on (asked each time); closing always works.
function CR.Toggle()
    if win and win:IsShown() then win:Hide() return end
    if not (ns.Net and ns.Net.Ready()) then
        if ns.PrintT then ns.PrintT("the bot window needs the server's add-on line (prefix PBC), which this client refused.") end
        return
    end
    CR.QueryEnabled(function(on)
        if not on then
            if ns.PrintT then ns.PrintT(on == false and "The bot creator is not enabled on this realm." or NO_ANSWER) end
            return
        end
        if not win then win = Build() end
        win:Show()
    end)
end

-- whether the realm has the creator on (for the bot window's New Bot button): cb(on) with true, false or nil (no answer)
function CR.QueryEnabled(cb)
    if not (ns.Net and ns.Net.Ready()) then cb(nil) return end
    ns.Net.Request("CREATOR_CAPS_REQ", {}, function(f)
        if not f then cb(nil) return end
        local caps = ParseCaps(f)
        cb(caps.on and caps.create)
    end)
end

SLASH_FBPCREATOR1 = "/fbc"
SLASH_FBPCREATOR2 = "/botcreator"
SlashCmdList.FBPCREATOR = function() CR.Toggle() end
