local _, ns = ...
local Shortcuts = {}
ns.Shortcuts = Shortcuts

local DIRECT = {
    { "ATTACK", "g:attack", "Attack" },
    { "PULL", "g:pull", "Pull" },
    { "STOP", "g:disengage", "Stop" },
    { "FOLLOW", "g:follow", "Follow" },
    { "STAY", "g:stay", "Stay" },
    { "RETREAT", "g:fall back", "Retreat" },
    { "COME", "g:come", "To Me" },
}
local byOrder, byPin = {}, {}
Shortcuts.BindingForPin = {}
for _, entry in ipairs(DIRECT) do
    local suffix, pin = entry[1], entry[2]
    byOrder[suffix:lower()], byPin[pin] = pin, suffix
    Shortcuts.BindingForPin[pin] = "FBP_" .. suffix
end

function Shortcuts.Run(order)
    local pin = byOrder[order]
    if pin then ns.Mini.Run(pin) end
end

local function InCombat()
    return InCombatLockdown and InCombatLockdown()
end

local function MacroName(pin)
    if byPin[pin] then return "FBP " .. byPin[pin] end
    local hash = 5381
    for i = 1, #pin do hash = (hash * 33 + pin:byte(i)) % 4294967296 end
    return "FBP " .. pin:sub(3):gsub("[^%w]", ""):sub(1, 5) .. string.format("%06x", hash % 16777216)
end

local function EnsureMacro(pin)
    if not ns.MiniAPI.PIN[pin] then return end
    if InCombat() or not (CreateMacro and GetMacroIndexByName and GetMacroInfo and PickupMacro) then
        ns.PrintT("Macros are unavailable here.")
        return
    end
    local name = MacroName(pin)
    local body = byPin[pin] and ("/fbp order " .. byPin[pin]:lower()) or ("/fbp run " .. pin)
    local index = GetMacroIndexByName(name)
    if index and index > 0 then
        local _, _, existing = GetMacroInfo(index)
        if existing ~= body then
            ns.PrintT("A different macro already uses the name %s.", name)
            return
        end
    else
        local icon = ns.Mini.OrderIcon(pin)
        if type(icon) == "string" and GetFileIDFromPath then icon = GetFileIDFromPath(icon .. ".blp") end
        local ok, created = pcall(CreateMacro, name, icon or 134400, body, false)
        if not ok or not created or created == 0 then
            ns.PrintT("Could not create the macro. Check your free macro slots.")
            return
        end
        index = created
    end
    return index
end

local function PlaceMacro(pin)
    if GetCursorInfo and GetCursorInfo() then return end
    local index = EnsureMacro(pin)
    if index then PickupMacro(index) end
end

function Shortcuts.EnableMacroDrag(button)
    button:RegisterForDrag("LeftButton")
    button:SetScript("OnDragStart", function(self) PlaceMacro(self.id) end)
end

local function ChangeBinding(button, key)
    if InCombat() or not (GetBindingKey and GetBindingAction and SetBinding and SaveBindings and GetCurrentBindingSet) then return end
    local old = GetBindingKey(button.binding)
    if old == key then return end
    if key then
        local action = GetBindingAction(key)
        if action and action ~= "" then
            if action ~= button.binding then ns.PrintT("That key is already bound.") end
            return
        end
    end
    if key and button.id and not byPin[button.id] and not EnsureMacro(button.id) then return end
    if old and not SetBinding(old) then return end
    if key and not SetBinding(key, button.binding) then
        if old then SetBinding(old, button.binding) end
        return
    end
    SaveBindings(GetCurrentBindingSet())
end

local page, rows, catalog, matches, offset, capture
local filters = {
    { key = "all", label = "All" }, { key = "combat", label = "Combat" },
    { key = "move", label = "Movement" }, { key = "team", label = "Team" },
    { key = "bound", label = "Bound keys" }, { key = "favourites", label = "Favourites" },
}
local filterIndex = 1

local function EntryAction(entry)
    local id = entry.id or (entry.slot and ns.Mini.Favourite(entry.slot))
    return id, id and ns.MiniAPI.PIN[id]
end

local function CommandText(action)
    local detail = action and action.word
    if type(detail) == "function" then return detail() end
    return detail
end

local ROW_H = 46
local function Refresh()
    if not page then return end
    local T, UI, K = ns.T, ns.UI, ns.Manager.Kit
    page.hint:SetText(T("Click to bind a key. Right-click to clear the first key."))
    page.searchHint:SetText(T("Search commands"))
    for index, button in ipairs(page.filters) do
        button.active = index == filterIndex
        UI.Paint(button)
    end
    page.empty:SetText(T("No commands match."))
    page.empty:SetShown(#matches == 0)
    for i, row in ipairs(rows) do
        local entry = matches[offset + i]
        row:SetShown(entry ~= nil)
        if entry then
            local id, action = EntryAction(entry)
            local label = entry.slot and T("Mini bar: favourite %d"):format(entry.slot) or T(entry.label)
            if entry.slot then label = label .. "  ·  " .. T(action and action.label or "Empty") end
            row.label:SetText(label)
            local detail = CommandText(action)
            local description = action and T(action.tip or action.label) or label
            if entry.slot then description = T("Move the order to the adjacent favourite slot.") end
            row.tip = description
            if entry.id and entry.id:sub(1, 2) == "w:" then
                detail = (detail or label) .. "  ·  " .. T("whisper to your target")
            end
            row.detail:SetText(detail or description)
            row.icon:SetTexture(id and ns.Mini.OrderIcon(id) or "Interface\\Icons\\INV_Misc_Book_09")
            row.macro.id, row.key.id = entry.id, entry.id
            row.macro:SetShown(entry.id ~= nil)
            row.slot = entry.slot
            row.up:SetShown(entry.slot ~= nil)
            row.down:SetShown(entry.slot ~= nil)
            K.Enable(row.up, entry.slot and id and ns.Mini.Favourite(entry.slot - 1))
            K.Enable(row.down, entry.slot and id and ns.Mini.Favourite(entry.slot + 1))
            row.key.binding = entry.binding
            local key = GetBindingKey and GetBindingKey(entry.binding)
            row.key.active = row.key == capture
            row.key.label:SetText(row.key.active and T("Press a key") or (key and (GetBindingText and GetBindingText(key, "KEY_") or key) or T("Bind key")))
            if ns.FitButton then ns.FitButton(row.key) end
            UI.Paint(row.key)
        end
    end
end

local function Capture(button)
    capture = button
    page:EnableKeyboard(button ~= nil)
    Refresh()
end

local function Filter(reset)
    local key = filters[filterIndex].key
    local lower = strlower or string.lower
    local query = lower(page.search:GetText() or "")
    matches = {}
    for _, entry in ipairs(catalog) do
        local id, action = EntryAction(entry)
        local category = id and (ns.Mini.CommandCategory(id) or (action and action.category))
        local label = entry.slot and ns.T("Mini bar: favourite %d"):format(entry.slot) or ns.T(entry.label)
        local include = key == "all" or (key == "bound" and GetBindingKey and GetBindingKey(entry.binding))
            or (key == "favourites" and entry.slot) or (entry.id and category == key)
        if include and (lower(label):find(query, 1, true)
            or lower(action and ns.T(action.label) or ""):find(query, 1, true)
            or lower(CommandText(action) or id or ""):find(query, 1, true)) then
            matches[#matches + 1] = entry
        end
    end
    local limit = math.max(0, #matches - #rows)
    offset = reset and 0 or math.min(offset, limit)
    page.slider:SetMinMaxValues(0, math.max(1, limit))
    page.slider:SetValue(offset)
    page.slider:SetShown(limit > 0)
    Capture(nil)
end

local function Build(f)
    local UI, theme, K = ns.UI, ns.UI.THEME, ns.Manager.Kit
    page, rows, catalog, matches, offset = f, {}, {}, {}, 0
    local function Add(id, label, binding, slot)
        catalog[#catalog + 1] = { id = id, label = label, binding = binding, slot = slot }
    end
    for _, direct in ipairs(DIRECT) do
        if ns.MiniAPI.PIN[direct[2]] then Add(direct[2], direct[3], "FBP_" .. direct[1]) end
    end
    local ids = {}
    for id in pairs(ns.MiniAPI.PIN) do if not byPin[id] then ids[#ids + 1] = id end end
    table.sort(ids)
    for _, id in ipairs(ids) do Add(id, ns.MiniAPI.PIN[id].label, "MACRO " .. MacroName(id)) end
    for i = 1, 12 do Add(nil, nil, "FBP_FAV" .. i, i) end
    Add(nil, "Show / hide the panel", "FBP_TOGGLE")
    Add(nil, "Full panel / mini bar", "FBP_MODE")

    local toolbar = K.Box(f, theme.header)
    toolbar:SetPoint("TOPLEFT")
    toolbar:SetPoint("TOPRIGHT")
    toolbar:SetHeight(84)
    K.Section(toolbar, -7, "Macros", theme.gold)
    f.hint = UI.NewText(toolbar, 10, theme.muted)
    f.hint:SetPoint("TOPLEFT", 12, -28)
    local searchBox = K.Box(toolbar, theme.bg)
    searchBox:SetSize(164, 24)
    searchBox:SetPoint("TOPLEFT", 12, -50)
    local search = CreateFrame("EditBox", nil, searchBox)
    f.search = search
    search:SetPoint("TOPLEFT", 7, 0)
    search:SetPoint("BOTTOMRIGHT", -7, 0)
    search:SetFontObject("ChatFontNormal")
    search:SetAutoFocus(false)
    search:SetScript("OnEscapePressed", function(self) self:ClearFocus() end)
    search:SetScript("OnEnterPressed", function(self) self:ClearFocus() end)
    search:SetScript("OnEditFocusGained", function() UI.SetTex(searchBox.bd, theme.gold) end)
    search:SetScript("OnEditFocusLost", function() UI.SetTex(searchBox.bd, theme.border) end)
    f.searchHint = UI.NewText(search, 11, theme.muted)
    f.searchHint:SetPoint("LEFT", 0, 0)
    f.filters = {}
    local filterWidth = math.floor((K.FULL_W - 196) / #filters)
    for index, filter in ipairs(filters) do
        local button = K.Button(toolbar, filterWidth - 3, 24, filter.label, theme.gold, nil, function()
            filterIndex = index
            Filter(true)
        end)
        button.isSegment = true
        button:SetPoint("LEFT", searchBox, "RIGHT", 8 + (index - 1) * filterWidth, 0)
        f.filters[index] = button
    end
    f.empty = UI.NewText(f, 12, theme.muted)
    f.empty:SetPoint("TOPLEFT", 12, -102)
    local count = math.max(1, math.floor((K.FULL_H - 102) / ROW_H))
    for i = 1, count do
        local r = K.Box(f, i % 2 == 1 and theme.header or theme.bg)
        r:SetPoint("TOPLEFT", 8, -96 - (i - 1) * ROW_H)
        r:SetPoint("TOPRIGHT", -30, -96 - (i - 1) * ROW_H)
        r:SetHeight(ROW_H - 3)
        r:EnableMouse(true)
        r:SetScript("OnEnter", function(self)
            UI.SetTex(self.bd, theme.gold, 0.6)
            UI.ShowTip(self, self.label:GetText(), self.tip, theme.gold)
        end)
        r:SetScript("OnLeave", function(self)
            UI.SetTex(self.bd, theme.border)
            GameTooltip:Hide()
        end)
        local iconFrame = UI.Tex(r, "ARTWORK", theme.border)
        iconFrame:SetSize(34, 34)
        iconFrame:SetPoint("LEFT", 5, 0)
        r.icon = r:CreateTexture(nil, "OVERLAY")
        r.icon:SetSize(30, 30)
        r.icon:SetPoint("CENTER", iconFrame)
        r.icon:SetTexCoord(.08, .92, .08, .92)
        r.key = K.Button(r, 126, 25, "Bind key", UI.TEAL, "Click to bind a key. Right-click to clear the first key.")
        r.key:SetPoint("RIGHT", -6, 0)
        r.key:RegisterForClicks("LeftButtonUp", "RightButtonUp")
        r.key:SetScript("OnClick", function(self, mouse)
            if InCombat() then return end
            if mouse == "RightButton" then Capture(nil); ChangeBinding(self); Refresh()
            else
                search:ClearFocus()
                if f.SetPropagateKeyboardInput then f:SetPropagateKeyboardInput(false) end
                Capture(self)
            end
        end)
        r.macro = K.IconButton(r, 90, 25, "Macro", theme.gold, "Interface\\Icons\\INV_Misc_Book_09",
            "Drag to place a macro on your action bar.", function(self) PlaceMacro(self.id) end)
        r.macro:SetPoint("RIGHT", r.key, "LEFT", -5, 0)
        Shortcuts.EnableMacroDrag(r.macro)
        for _, direction in ipairs({ -1, 1 }) do
            local arrow = K.Button(r, 39, 25, direction == -1 and "↑" or "↓", theme.gold,
                "Move the order to the adjacent favourite slot.", function()
                    ns.Mini.MoveFavourite(r.slot, direction)
                    Filter(false)
                end)
            arrow:SetPoint("RIGHT", r.key, "LEFT", direction == -1 and -48 or -5, 0)
            if direction == -1 then r.up = arrow else r.down = arrow end
        end
        for _, spec in ipairs({ {"label", 12, theme.text, -6}, {"detail", 10, theme.muted, -24} }) do
            local t = UI.NewText(r, spec[2], spec[3])
            t:SetPoint("TOPLEFT", 44, spec[4])
            t:SetPoint("TOPRIGHT", -234, spec[4])
            t:SetJustifyH("LEFT")
            t:SetWordWrap(false)
            r[spec[1]] = t
        end
        rows[i] = r
    end
    local slider = CreateFrame("Slider", nil, f)
    slider:SetOrientation("VERTICAL")
    slider:SetPoint("TOPRIGHT", -8, -96)
    slider:SetPoint("BOTTOMRIGHT", -8, 8)
    slider:SetWidth(13)
    slider:EnableMouse(true)
    local track = UI.Tex(slider, "BACKGROUND", theme.border)
    track:SetWidth(3)
    track:SetPoint("TOP", slider, "TOP", 0, 0)
    track:SetPoint("BOTTOM", slider, "BOTTOM", 0, 0)
    slider:SetThumbTexture("Interface\\Buttons\\WHITE8X8")
    local thumb = slider:GetThumbTexture()
    thumb:SetSize(8, 24)
    thumb:SetVertexColor(theme.gold[1], theme.gold[2], theme.gold[3])
    slider:SetValueStep(1)
    slider:SetScript("OnValueChanged", function(_, value)
        offset = math.max(0, math.min(math.max(0, #matches - #rows), math.floor(value + .5)))
        Capture(nil)
    end)
    f.slider = slider
    search:SetScript("OnTextChanged", function(self)
        f.searchHint:SetShown((self:GetText() or "") == "")
        Filter(true)
    end)
    f:EnableMouseWheel(true)
    f:SetScript("OnMouseWheel", function(_, delta) slider:SetValue(math.max(0, math.min(math.max(0, #matches - #rows), offset - delta * 3))) end)
    f:SetScript("OnKeyDown", function(_, key)
        if not capture or InCombat() then return end
        if key == "ESCAPE" then Capture(nil); return end
        if key:match("SHIFT$") or key:match("CTRL$") or key:match("ALT$") or key:match("META$") then return end
        local button = capture
        if IsMetaKeyDown and IsMetaKeyDown() then key = "META-" .. key end
        if IsShiftKeyDown() then key = "SHIFT-" .. key end
        if IsControlKeyDown() then key = "CTRL-" .. key end
        if IsAltKeyDown() then key = "ALT-" .. key end
        Capture(nil)
        ChangeBinding(button, key)
        Refresh()
    end)
    local events = CreateFrame("Frame")
    events:RegisterEvent("UPDATE_BINDINGS")
    events:RegisterEvent("PLAYER_REGEN_DISABLED")
    events:SetScript("OnEvent", function(_, event)
        if event == "PLAYER_REGEN_DISABLED" then Capture(nil) else Filter(false) end
    end)
    f:SetScript("OnHide", function() Capture(nil) end)
    Filter(true)
end

ns.Manager.AddSection("macros", { build = Build, refresh = function() Filter(false) end, request = function() end },
    "Macros", "Interface\\Icons\\INV_Misc_Book_09", "Macros & Key Bindings")

function Shortcuts.Open() ns.Manager.OpenSection("macros") end
