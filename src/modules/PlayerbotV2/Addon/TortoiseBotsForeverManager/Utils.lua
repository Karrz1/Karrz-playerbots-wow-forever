-- TortoiseBotsManager/Utils.lua — pure, testable helpers. No frame creation.
local TB = TortoiseBots
local C = TB.C

-- strings
-- Disabled controls carry a player-facing reason; their tooltip shows it
-- while they are disabled instead of the normal help text.
function TB.SetDisabledReason(control, reason)
    if not control then return end
    if reason and reason ~= "" then
        control._tbDisabledReason = reason
    else
        control._tbDisabledReason = nil
    end
    if control.SetMotionScriptsWhileDisabled then control:SetMotionScriptsWhileDisabled(true) end
end

function TB.DisabledReason(control)
    if not control then return nil end
    if control.IsEnabled and control:IsEnabled() then return nil end
    local reason = control._tbDisabledReason
    if reason and reason ~= "" then return reason end
    return nil
end

function TB.Trim(s)
    if _G.issecretvalue and _G.issecretvalue(s) then return "" end
    s = s or ""
    s = string.gsub(s, "^%s+", "")
    return string.gsub(s, "%s+$", "")
end

function TB.NormalizeName(s)
    s = TB.Trim(s)
    if s == "" then return nil end
    s = string.lower(s)
    s = string.gsub(s, "^%l", string.upper) -- capitalize
    return s
end

-- colors / ui helpers (no side effects beyond frame)
function TB.SetTextColor(fs, rgb)
    if fs and rgb then fs:SetTextColor(rgb[1], rgb[2], rgb[3]) end
end

-- ── Theme ──────────────────────────────────────────────────────────────────
-- One flat look for every window: a 1px frame on a solid fill (WHITE8X8),
-- a lighter step per depth, gold kept for what is picked or important.
local FLAT_BACKDROP = {
    bgFile = "Interface\\Buttons\\WHITE8X8",
    edgeFile = "Interface\\Buttons\\WHITE8X8",
    edgeSize = 1,
    insets = { left = 1, right = 1, top = 1, bottom = 1 },
}
TB.FLAT_BACKDROP = FLAT_BACKDROP
local SHEEN_ALPHA = 0.07

-- The shipped Media textures load only after a full client restart (not
-- /reload). SetTexture returns nil when the file is missing, so each use has
-- a fallback: stock art, or nothing for pure decoration.
function TB.SetMediaTexture(tex, name, fallback)
    if not tex then return false end
    if tex:SetTexture((C.MEDIA or "") .. name) then return true end
    if fallback then tex:SetTexture(fallback) end
    return false
end

local function theme(key)
    return (C.THEME and C.THEME[key]) or { 0.08, 0.08, 0.09, 1 }
end
TB.Theme = theme

local function setColors(frame, fill, edge, fillA, edgeA)
    frame:SetBackdropColor(fill[1], fill[2], fill[3], fillA or fill[4] or 1)
    frame:SetBackdropBorderColor(edge[1], edge[2], edge[3], edgeA or edge[4] or 1)
end

-- Surfaces by depth: "window" (top level), "card" (a group inside a
-- window), "row" (a list line), "input" (an edit box well).
function TB.ApplySurface(frame, kind)
    TB.EnsureBackdrop(frame)
    if not frame or not frame.SetBackdrop then return frame end
    frame:SetBackdrop(FLAT_BACKDROP)
    kind = kind or "card"
    if kind == "window" then setColors(frame, theme("window"), theme("windowEdge"))
    elseif kind == "row" then setColors(frame, theme("row"), theme("rowEdge"))
    elseif kind == "input" then setColors(frame, theme("input"), theme("inputEdge"))
    else setColors(frame, theme("card"), theme("cardEdge")) end
    frame.surface = kind
    return frame
end

-- Older call sites pass an alpha pair: near-opaque means a window, the
-- rest are cards and rows inside one.
function TB.ApplyBackdrop(frame, alpha, borderA)
    if (alpha or 0.96) >= 0.9 then
        return TB.ApplySurface(frame, "window")
    end
    return TB.ApplySurface(frame, "card")
end

-- Window chrome: a lighter header band with a hairline under it and a thin
-- gold rule along the top edge. Height covers title (and subtitle) rows.
function TB.AddWindowHeader(frame, height)
    if not frame or frame.headerBand then return end
    local band = frame:CreateTexture(nil, "BACKGROUND")
    local h = theme("header")
    TB.SetColorTexture(band, h[1], h[2], h[3], h[4] or 1)
    band:SetPoint("TOPLEFT", frame, "TOPLEFT", 1, -1)
    band:SetPoint("TOPRIGHT", frame, "TOPRIGHT", -1, -1)
    band:SetHeight(height or 30)
    frame.headerBand = band
    local rule = frame:CreateTexture(nil, "BORDER")
    local a = C.COLOR.accent
    TB.SetColorTexture(rule, a[1], a[2], a[3], 0.85)
    rule:SetPoint("TOPLEFT", frame, "TOPLEFT", 1, -1)
    rule:SetPoint("TOPRIGHT", frame, "TOPRIGHT", -1, -1)
    rule:SetHeight(1)
    frame.headerRule = rule
    local line = frame:CreateTexture(nil, "BORDER")
    local hl = theme("hairline")
    TB.SetColorTexture(line, 0, 0, 0, 0.55)
    line:SetPoint("TOPLEFT", band, "BOTTOMLEFT", 0, 0)
    line:SetPoint("TOPRIGHT", band, "BOTTOMRIGHT", 0, 0)
    line:SetHeight(1)
    frame.headerLine = line
    local lite = frame:CreateTexture(nil, "BORDER")
    TB.SetColorTexture(lite, hl[1], hl[2], hl[3], hl[4])
    lite:SetPoint("TOPLEFT", line, "BOTTOMLEFT", 0, 0)
    lite:SetPoint("TOPRIGHT", line, "BOTTOMRIGHT", 0, 0)
    lite:SetHeight(1)
end

-- A 1px divider line across a frame at y (from its top), inset x.
function TB.AddHairline(frame, y, inset, alpha)
    local line = frame:CreateTexture(nil, "ARTWORK")
    local hl = theme("hairline")
    TB.SetColorTexture(line, hl[1], hl[2], hl[3], alpha or hl[4])
    line:SetPoint("TOPLEFT", frame, "TOPLEFT", inset or 0, y or 0)
    line:SetPoint("TOPRIGHT", frame, "TOPRIGHT", -(inset or 0), y or 0)
    line:SetHeight(1)
    return line
end

-- Window titles: the client's large font is 16px and crowds the header;
-- 14px reads as a title without shouting. Font strings take SetFont.
function TB.StyleTitle(fs, size)
    if not fs then return fs end
    if fs.SetFont then fs:SetFont("Fonts\\FRIZQT__.TTF", size or 14) end
    return fs
end

-- Flat buttons: the panel template keeps its behaviour (text, clicks,
-- enable/disable); its red art gives way to a solid fill with a 1 px frame
-- and a soft top sheen. Labels are light, not gold: gold marks what is
-- picked (filled) or primary (outlined), so it still means something.
local BUTTON_FILL = { 0.135, 0.14, 0.155, 1 }
local BUTTON_EDGE = { 0.27, 0.27, 0.29, 1 }
local ACTIVE_FILL = { 0.34, 0.24, 0.06, 1 }
local ACTIVE_EDGE = { 0.98, 0.78, 0.36, 1 }
local WAITING_EDGE = { 0.42, 0.34, 0.18, 1 }
-- Pending uses a cool blue: gold stays reserved for active/primary controls.
local FEEDBACK_COLORS = {
    waiting = { fill = { 0.08, 0.17, 0.26, 1 }, edge = { 0.35, 0.78, 1.00, 1 } },
    ok = { fill = { 0.07, 0.24, 0.11, 1 }, edge = { 0.30, 0.90, 0.45, 1 } },
    error = { fill = { 0.28, 0.08, 0.07, 1 }, edge = { 1.00, 0.34, 0.28, 1 } },
}
TB.FEEDBACK_COLORS = FEEDBACK_COLORS
-- Modes (formations, stances, filters) are outlined; actions are solid.
local MODE_FILL = { 0.075, 0.078, 0.088, 0.95 }
local MODE_EDGE = { 0.22, 0.22, 0.235, 1 }
local PRIMARY_FILL = { 0.21, 0.16, 0.065, 1 }
local PRIMARY_EDGE = { 0.72, 0.54, 0.20, 1 }
local DANGER_FILL = { 0.14, 0.105, 0.10, 1 }
local DANGER_EDGE = { 0.40, 0.19, 0.17, 1 }
local DISABLED_FILL = { 0.07, 0.072, 0.08, 0.9 }
local DISABLED_EDGE = { 0.15, 0.15, 0.16, 1 }

local function paint(button, fill, edge)
    button:SetBackdropColor(fill[1], fill[2], fill[3], fill[4])
    button:SetBackdropBorderColor(edge[1], edge[2], edge[3], edge[4])
end

-- Picked (gold), disabled (grey), else the kind's own look.
function TB.PaintButton(button)
    if not button or not button.SetBackdropColor then return end
    if button.isTab then
        -- A tab: no box, a faint wash and a gold underline when open.
        local open = button.isActive or button.flatDisabled
        local a = C.COLOR.accent
        button:SetBackdropColor(a[1], a[2], a[3], open and 0.10 or 0)
        button:SetBackdropBorderColor(0, 0, 0, 0)
        if button.underline then if open then button.underline:Show() else button.underline:Hide() end end
        if button.sheen then button.sheen:SetVertexColor(1, 1, 1, 0) end
        if button.SetTextColor and not button.flatDisabled then
            if button.isActive then button:SetTextColor(1, 0.94, 0.80) else button:SetTextColor(0.62, 0.60, 0.56) end
        end
        return
    end
    if button.isNavItem then
        local blocked = button.contextDisabled and true or false
        local open = not blocked and (button.isActive or button.flatDisabled)
        local a = C.COLOR.accent
        button:SetBackdropColor(a[1], a[2], a[3], open and 0.16 or 0)
        button:SetBackdropBorderColor(a[1], a[2], a[3], open and 0.35 or 0)
        if button.navBar then if open then button.navBar:Show() else button.navBar:Hide() end end
        if button.sheen then button.sheen:SetVertexColor(1, 1, 1, 0) end
        if button.navLabel then
            if blocked then button.navLabel:SetTextColor(0.47, 0.46, 0.43)
            elseif open then button.navLabel:SetTextColor(1, 0.94, 0.80)
            else button.navLabel:SetTextColor(0.72, 0.70, 0.65) end
        end
        if button.navIcon and button.navIcon.SetAlpha then
            button.navIcon:SetAlpha(blocked and 0.32 or (open and 1 or 0.72))
        end
        return
    end
    local feedback = button.feedbackState and FEEDBACK_COLORS[button.feedbackState]
    if feedback then
        paint(button, feedback.fill, feedback.edge)
    elseif button.flatDisabled and button._foreverWaiting then
        paint(button, { 0.08, 0.08, 0.095, 0.92 }, WAITING_EDGE)
    elseif button.flatDisabled and button.isActive and button.flatKind == "mode" and not button._foreverMarked then
        -- A locked mode switch keeps a muted gold fill so the picked side
        -- stays readable while the run locks the choice.
        paint(button, { 0.22, 0.16, 0.05, 0.92 }, { 0.65, 0.50, 0.22, 1 })
    elseif button.flatDisabled then
        paint(button, DISABLED_FILL, DISABLED_EDGE)
    elseif button.isActive then paint(button, ACTIVE_FILL, ACTIVE_EDGE)
    elseif button.flatKind == "mode" then paint(button, MODE_FILL, MODE_EDGE)
    elseif button.flatKind == "primary" then paint(button, PRIMARY_FILL, PRIMARY_EDGE)
    elseif button.flatKind == "danger" then paint(button, DANGER_FILL, DANGER_EDGE)
    else paint(button, BUTTON_FILL, BUTTON_EDGE) end
    -- On 1.12 a texture's SetAlpha replaces its vertex alpha, so the sheen
    -- strength is set here only, never through SetAlpha.
    if button.sheen then
        button.sheen:SetVertexColor(1, 1, 1, button.flatDisabled and 0.02 or SHEEN_ALPHA)
    end
    if button.SetDisabledTextColor then
        if button.flatDisabled and button.isActive and button.flatKind == "mode" then
            button:SetDisabledTextColor(1, 0.94, 0.80)
        elseif button.flatKind == "mode" then
            button:SetDisabledTextColor(0.62, 0.60, 0.56)
        end
    end
end

-- Label size follows the button: 12px on regular buttons, 10px on compact
-- ones (under 20px tall), the same size in every state so hover never
-- makes the text jump. The font-object setters are guarded: a client
-- without them keeps the template's font.
local function fontObject(name)
    return _G[name]
end
function TB.SetButtonFont(button)
    if not button then return end
    local small = button.smallLabel
        or (button.height or (button.GetHeight and button:GetHeight()) or 22) < 20
    local normal = fontObject(small and "GameFontHighlightSmall" or "GameFontHighlight")
    local disabled = fontObject(small and "GameFontDisableSmall" or "GameFontDisable")
    if normal then
        if button.SetTextFontObject then button:SetTextFontObject(normal) end
        if button.SetHighlightFontObject then button:SetHighlightFontObject(normal) end
    end
    if disabled and button.SetDisabledFontObject then button:SetDisabledFontObject(disabled) end
    if button.isTab then
        -- The open tab is the disabled one: it reads bright, the rest muted.
        if normal and button.SetDisabledFontObject then button:SetDisabledFontObject(normal) end
        if button.SetTextColor then button:SetTextColor(0.62, 0.60, 0.56) end
        if button.SetDisabledTextColor then button:SetDisabledTextColor(1, 0.94, 0.80) end
        if button.SetHighlightTextColor then button:SetHighlightTextColor(1, 1, 1) end
        return
    end
    if button.SetTextColor then button:SetTextColor(0.93, 0.91, 0.86) end
    if button.SetDisabledTextColor then button:SetDisabledTextColor(0.52, 0.52, 0.52) end
    if button.SetHighlightTextColor then button:SetHighlightTextColor(1, 1, 1) end
end

function TB.StyleButton(button, kind)
    if not button or not button.GetNormalTexture then return button end
    if button.SetMotionScriptsWhileDisabled then button:SetMotionScriptsWhileDisabled(true) end
    local c = C.COLOR
    for _, get in ipairs({ "GetNormalTexture", "GetPushedTexture", "GetDisabledTexture" }) do
        local tex = button[get](button)
        if tex then tex:SetTexture(nil) end
    end
    -- The modern UIPanelButtonTemplate paints its red face with three pieces.
    for _, piece in ipairs({ "Left", "Middle", "Right" }) do
        if button[piece] and button[piece].Hide then button[piece]:Hide() end
    end
    local pushed = button:GetPushedTexture()
    if pushed then TB.SetColorTexture(pushed, 0, 0, 0, 0.35) end
    local hl = button:GetHighlightTexture()
    if hl then
        TB.SetColorTexture(hl, c.accent[1], c.accent[2], c.accent[3], 0.16)
        hl:ClearAllPoints()
        hl:SetPoint("TOPLEFT", button, "TOPLEFT", 1, -1)
        hl:SetPoint("BOTTOMRIGHT", button, "BOTTOMRIGHT", -1, 1)
    end
    TB.EnsureBackdrop(button)
    button:SetBackdrop(FLAT_BACKDROP)
    button.flatKind = kind or button.flatKind or "action"
    if not button.sheen and button.CreateTexture then
        local sheen = button:CreateTexture(nil, "BACKGROUND")
        if not TB.SetMediaTexture(sheen, "gradient") then TB.SetColorTexture(sheen, 1, 1, 1, 0) end
        sheen:SetVertexColor(1, 1, 1, SHEEN_ALPHA)
        sheen:SetPoint("TOPLEFT", button, "TOPLEFT", 1, -1)
        sheen:SetPoint("BOTTOMRIGHT", button, "BOTTOMRIGHT", -1, 1)
        button.sheen = sheen
    end
    -- Enable/Disable repaint, so a disabled action greys out its frame too.
    local enable, disable = button.Enable, button.Disable
    button.Enable = function(self) enable(self); self.flatDisabled = false; TB.PaintButton(self) end
    button.Disable = function(self) disable(self); self.flatDisabled = true; TB.PaintButton(self) end
    -- The label size follows the height, which callers set after styling.
    local setHeight = button.SetHeight
    if setHeight then
        button.SetHeight = function(self, h) setHeight(self, h); TB.SetButtonFont(self); TB.PaintButton(self) end
    end
    TB.SetButtonFont(button)
    TB.PaintButton(button)
    return button
end

-- ── Action button feedback ──────────────────────────────────────────────────
-- A click on an action button shows a short "waiting" look, then a green
-- flash on the ACK or a red flash on ACTION_ERR. A missing answer clears
-- the waiting look after ACTION_TIMEOUT seconds. One small table drives
-- both sets of buttons: the Fight/Camp buttons by intent, the mini bar
-- icons by the same intent.
TB.actionFeedback = TB.actionFeedback or {}

local function stripBotCountSuffix(text)
    return TB.Trim(string.gsub(text or "", "%s*%(%d+%s+bot%(s%)%)%s*$", ""))
end

-- Normalises a command payload, ACK intent, or an already canonical key to
-- the control feedback key. Every write and lookup goes through here so a
-- button and its server reply always meet on the same key.
function TB.ActionFeedbackKey(text)
    if not text then return nil end
    local trimmed = TB.Trim(text)
    if trimmed == "" then return nil end
    local lower = string.lower(trimmed)

    -- Canonical internal keys pass through (and re-normalise their target).
    if string.sub(lower, 1, 6) == "quest:" then return lower end
    if string.sub(lower, 1, 6) == "equip:" then
        local bot = TB.Trim(string.sub(trimmed, 7))
        return "equip:" .. (TB.NormalizeName(bot) or string.lower(bot))
    end
    if string.sub(lower, 1, 5) == "role:" then
        local rest = TB.Trim(string.sub(trimmed, 6))
        local target, token = string.match(rest, "^([^:]+):(.+)$")
        if target and token then
            if string.lower(target) == "self" then return "role:self:" .. string.lower(token) end
            return "role:" .. (TB.NormalizeName(target) or target) .. ":" .. string.lower(token)
        end
        if string.lower(rest) == "self" then return "role:self" end
        return "role:" .. (TB.NormalizeName(rest) or rest)
    end
    if string.sub(lower, 1, 9) == "behavior:" then
        local bot, key = string.match(string.sub(trimmed, 10), "^([^:]+):(.+)$")
        if bot and key then
            return "behavior:" .. (TB.NormalizeName(bot) or bot) .. ":" .. string.lower(key)
        end
        return lower
    end
    if string.sub(lower, 1, 9) == "autogear:" then
        local bot = TB.Trim(string.sub(trimmed, 10))
        if bot ~= "" then return "autogear:" .. (TB.NormalizeName(bot) or bot) end
        return "autogear"
    end
    if string.sub(lower, 1, 12) == "maintenance:" then
        local bot = TB.Trim(string.sub(trimmed, 13))
        if bot ~= "" then return "maintenance:" .. (TB.NormalizeName(bot) or bot) end
        return "maintenance"
    end

    -- Non-action verbs that drive UI controls directly.
    if string.sub(lower, 1, 4) == "run " or lower == "run"
        or string.sub(lower, 1, 10) == "commander " or lower == "commander" then
        local verb, sub = string.match(lower, "^(%S+)%s+(%S+)")
        if verb and sub then return verb .. " " .. sub end
        return lower
    end
    if string.sub(lower, 1, 9) == "strategy " then
        local change = string.lower(stripBotCountSuffix(string.sub(trimmed, 10)))
        change = string.gsub(change, "^[~%+%-]+%s*", "")
        if change == "" then return nil end
        return "strategy " .. change
    end
    if lower == "formation" then return "formation" end
    if string.sub(lower, 1, 10) == "formation " then
        local rest = stripBotCountSuffix(string.sub(trimmed, 11))
        local _, last = string.match(rest, "^(%S+)%s+(%S+)$")
        return "formation " .. string.lower(last or rest)
    end
    if lower == "totem drop" or lower == "totem party drop" or string.sub(lower, 1, 11) == "totem party" then
        return "totem party drop"
    end
    if lower == "downtime" then return "downtime" end
    if lower == "hire" or string.sub(lower, 1, 5) == "hire " then return "hire" end
    if string.sub(lower, 1, 9) == "autogear " or lower == "autogear" then
        local bot = string.match(trimmed, "^%S+%s+(%S+)")
        return bot and ("autogear:" .. TB.NormalizeName(bot)) or "autogear"
    end
    if string.sub(lower, 1, 12) == "maintenance " or lower == "maintenance" then
        local bot = string.match(trimmed, "^%S+%s+(%S+)")
        return bot and ("maintenance:" .. TB.NormalizeName(bot)) or "maintenance"
    end
    if string.sub(lower, 1, 9) == "behavior " then
        local rest = stripBotCountSuffix(string.sub(trimmed, 10))
        if rest == "" then return nil end
        local target, key = string.match(rest, "^(%S+)%s+(%S+)")
        if target then
            local tl, kl = string.lower(target), string.lower(key)
            if tl == "party" or tl == "raid" then
                if TB.PartyToggleKey then
                    local pk = TB.PartyToggleKey("behavior " .. kl) or TB.PartyToggleKey(kl)
                    if pk then return pk end
                end
                if kl == "spread" then return "spread" end
                return "behavior " .. tl .. " " .. kl
            end
            return "behavior:" .. (TB.NormalizeName(target) or target) .. ":" .. kl
        end
        if TB.PartyToggleKey then
            local pk = TB.PartyToggleKey(rest) or TB.PartyToggleKey("behavior " .. string.lower(rest))
            if pk then return pk end
        end
        return "behavior " .. string.lower(rest)
    end
    if string.sub(lower, 1, 5) == "role " then
        local rest = stripBotCountSuffix(trimmed)
        local target, token = string.match(rest, "^%S+%s+(%S+)%s*(%S*)")
        if target then
            local normTarget = string.lower(target) == "self" and "self"
                or (TB.NormalizeName(target) or target)
            if token and token ~= "" then
                return "role:" .. normTarget .. ":" .. string.lower(token)
            end
            return "role:" .. normTarget
        end
    end
    if string.sub(lower, 1, 8) == "command " then
        local bot, sub = string.match(trimmed, "^%S+%s+(%S+)%s+(.+)$")
        if bot and sub then
            local words = string.lower(TB.Trim(sub))
            if words == "accept" then return "quest:accept" end
            if words == "share" then return "quest:share" end
            if words == "d equip upgrades" then
                return "equip:" .. (TB.NormalizeName(bot) or bot)
            end
        end
    end
    if string.sub(lower, 1, 5) == "raid " then
        return lower
    end

    local rest = TB.Trim(string.gsub(trimmed, "^%s*action%s+", ""))
    if rest == "" then return nil end
    if TB.PartyToggleKey then
        -- Toggle switches answer under their key ("auto cc" -> "autocc",
        -- "aoe on" -> "aoe", "behavior party spread on" -> "spread").
        if TB.PartyToggleKey(rest) then return TB.PartyToggleKey(rest) end
        local bare = string.gsub(rest, "%s+on$", "")
        if bare == rest then bare = string.gsub(rest, "%s+off$", "") end
        if bare == rest then bare = string.gsub(rest, "%s+mixed$", "") end
        if bare ~= rest and TB.PartyToggleKey(bare) then return TB.PartyToggleKey(bare) end
        local _, _, last = string.find(bare, "(%S+)%s*$")
        if last and last ~= bare and TB.PartyToggleKey(last) then return TB.PartyToggleKey(last) end
        local verb = string.lower(string.gsub(rest, "%s+.*", ""))
        if verb ~= rest and TB.PartyToggleKey(verb) then return TB.PartyToggleKey(verb) end
    end
    -- Timed pulls send seconds after the intent ("pull 10").
    local verb = string.lower(string.gsub(rest, "%s+.*", ""))
    if verb == "pull" or verb == "pullback" then return verb end
    -- The release button sends "corpse run" once the party are ghosts.
    if verb == "corpse" then return "release" end
    return rest
end

-- Player-facing label for a feedback key; internal keys never reach the
-- status line.
local FEEDBACK_LABELS = {
    ["strategy kite"] = "Kite",
    ["strategy mark rti"] = "Auto Mark",
    ["strategy focus"] = "Focus Fire",
    ["strategy aoe fear"] = "AoE Fear",
    ["strategy grind"] = "Grind",
    ["strategy reset"] = "Reset tactics",
    spread = "Spread",
    autocc = "Auto CC",
    aoe = "AoE",
    loot = "Loot",
    sap = "Sap",
    ["quest:accept"] = "Accept quest",
    ["quest:share"] = "Share quest",
    ["totem party drop"] = "Drop totems",
    downtime = "Downtime",
    hire = "Hire",
    formation = "Formation",
    ["run list"] = "Plans",
    ["run start"] = "Start",
    ["run pause"] = "Pause",
    ["run resume"] = "Resume",
    ["run skip"] = "Skip",
    ["run stop"] = "Stop",
    ["run status"] = "Status",
    ["commander bind"] = "Bind",
    ["commander unbind"] = "Unbind",
    ["commander status"] = "Party status",
}
function TB.FeedbackLabel(key)
    if not key then return "Order" end
    local text = TB.Trim(tostring(key))
    if text == "" then return "Order" end
    local canonical = TB.ActionFeedbackKey(text) or text
    local fixed = FEEDBACK_LABELS[canonical] or FEEDBACK_LABELS[text]
    if fixed then return fixed end
    local def = TB.GetActionDefinition and (TB.GetActionDefinition(canonical) or TB.GetActionDefinition(text))
    if def and def.label then return def.label end
    local bkey = string.match(canonical, "^behavior:[^:]+:(.+)$")
    if bkey then
        for _, b in ipairs((TB.C and TB.C.BEHAVIORS) or {}) do
            if b.key == bkey then return b.label end
        end
        return bkey
    end
    if string.sub(canonical, 1, 6) == "equip:" then return "Equip upgrades" end
    if string.sub(canonical, 1, 5) == "role:" or canonical == "role" then return "Role" end
    if string.sub(canonical, 1, 8) == "autogear" then return "AutoGear" end
    if string.sub(canonical, 1, 11) == "maintenance" then return "Upkeep" end
    if string.sub(canonical, 1, 9) == "strategy " then
        local name = string.sub(canonical, 10)
        return string.upper(string.sub(name, 1, 1)) .. string.sub(name, 2)
    end
    if string.sub(canonical, 1, 10) == "formation " then return "Formation" end
    if string.sub(canonical, 1, 7) == "stance " then return "Stance" end
    local labels = (TB.C and TB.C.ACTION_LABELS) or {}
    local label = labels[canonical] or labels[text]
    if label and not string.find(label, ":", 1, true) then return label end
    if string.find(canonical, ":", 1, true) then
        local head = string.match(canonical, "^([^:]+)") or canonical
        if head == "behavior" then return "Behaviour" end
        if head == "quest" then return "Quest" end
        if head == "role" then return "Role" end
        if head == "equip" then return "Equip upgrades" end
        if head == "autogear" then return "AutoGear" end
        if head == "maintenance" then return "Upkeep" end
        return "Order"
    end
    return text
end

function TB.NoteActionFeedback(intent, state, opts)
    intent = TB.Trim(intent or "")
    if intent == "" then return end
    intent = TB.ActionFeedbackKey(intent) or intent
    local now = (GetTime and GetTime()) or 0
    local timeout = (TB.C and TB.C.ACTION_TIMEOUT) or 8
    local flash = (TB.C and TB.C.ACTION_FLASH) or 1.5
    if state == "clear" then
        TB.actionFeedback[intent] = nil
    elseif state == "ok" or state == "error" then
        TB.actionFeedback[intent] = { state = state, untilAt = now + flash }
    else
        -- A queued command has not reached the server yet, so its reply
        -- timeout starts only once it is actually sent.
        local untilAt = (opts and opts.defer) and math.huge or (now + timeout)
        TB.actionFeedback[intent] = { state = "waiting", untilAt = untilAt }
    end
    if TB.PaintActionFeedback then TB.PaintActionFeedback(intent) end
    if TB.RefreshMiniBar then TB.RefreshMiniBar() end
end

-- True while the waiting / flash look still applies; expired entries read
-- as cleared so a missed answer cannot stick a button.
function TB.ActionFeedbackState(intent)
    if not intent then return nil end
    intent = TB.ActionFeedbackKey(intent) or intent
    local entry = intent and TB.actionFeedback[intent] or nil
    if not entry then return nil end
    local now = (GetTime and GetTime()) or 0
    if (entry.untilAt or 0) <= now then
        TB.actionFeedback[intent] = nil
        return nil
    end
    return entry.state
end

local function ensureFeedbackPip(button)
    if not button or button.feedbackPip or not button.CreateTexture then return button and button.feedbackPip end
    local pip = button:CreateTexture(nil, "OVERLAY")
    pip:SetWidth(5); pip:SetHeight(5)
    pip:SetPoint("TOPRIGHT", button, "TOPRIGHT", -3, -3)
    pip:Hide()
    button.feedbackPip = pip
    return pip
end

-- Paints the waiting / answer state onto any control button.
function TB.SetButtonFeedback(button, state)
    if not button or not button.SetBackdropColor then return end
    button.feedbackState = state
    local pip = (state == "waiting" or state == "ok" or state == "error") and ensureFeedbackPip(button) or button.feedbackPip
    local colors = FEEDBACK_COLORS[state]
    if colors then
        paint(button, colors.fill, colors.edge)
        if pip then TB.SetColorTexture(pip, colors.edge[1], colors.edge[2], colors.edge[3], 1); pip:Show() end
    else
        button.feedbackState = nil
        if pip then pip:Hide() end
        TB.PaintButton(button)
    end
end

-- Left-rail vertical navigation button with icon, label, and active gold bar.
function TB.StyleNavItem(button, iconPath, label)
    if not button then return button end
    button.isNavItem = true
    button.smallLabel = true
    TB.StyleButton(button)
    local hl = button.GetHighlightTexture and button:GetHighlightTexture()
    if hl then TB.SetColorTexture(hl, 1, 1, 1, 0.06) end
    if not button.navBar and button.CreateTexture then
        local bar = button:CreateTexture(nil, "OVERLAY")
        local a = C.COLOR.accentHi
        TB.SetColorTexture(bar, a[1], a[2], a[3], 1)
        bar:SetPoint("TOPLEFT", button, "TOPLEFT", 1, -3)
        bar:SetPoint("BOTTOMLEFT", button, "BOTTOMLEFT", 1, 3)
        bar:SetWidth(3)
        bar:Hide()
        button.navBar = bar
    end
    if iconPath and not button.navIcon and button.CreateTexture then
        local ic = button:CreateTexture(nil, "ARTWORK")
        ic:SetWidth(15); ic:SetHeight(15)
        ic:SetPoint("LEFT", button, "LEFT", 8, 0)
        ic:SetTexture(iconPath)
        ic:SetTexCoord(0.08, 0.92, 0.08, 0.92)
        button.navIcon = ic
    end
    if label and not button.navLabel and button.CreateFontString then
        local fs = button:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
        fs:SetPoint("LEFT", button, "LEFT", iconPath and 26 or 10, 0)
        fs:SetPoint("RIGHT", button, "RIGHT", -6, 0)
        fs:SetJustifyH("LEFT")
        fs:SetText(label)
        button.navLabel = fs
        button.text = fs
    end
    TB.PaintButton(button)
    return button
end

-- A panel button as a tab: the window code keeps opening tabs with
-- Disable() (the open tab cannot be clicked again), so the disabled state
-- is drawn as "open": bright label and a gold underline, never grey.
function TB.StyleTab(button)
    if not button then return button end
    button.isTab = true
    button.smallLabel = true
    TB.StyleButton(button)
    local hl = button.GetHighlightTexture and button:GetHighlightTexture()
    if hl then TB.SetColorTexture(hl, 1, 1, 1, 0.05) end
    if not button.underline and button.CreateTexture then
        local u = button:CreateTexture(nil, "OVERLAY")
        local a = C.COLOR.accentHi
        TB.SetColorTexture(u, a[1], a[2], a[3], 1)
        u:SetPoint("BOTTOMLEFT", button, "BOTTOMLEFT", 4, 0)
        u:SetPoint("BOTTOMRIGHT", button, "BOTTOMRIGHT", -4, 0)
        u:SetHeight(2)
        u:Hide()
        button.underline = u
    end
    TB.SetButtonFont(button)
    TB.PaintButton(button)
    return button
end

-- A flat button's picked look (a mode switch): filled gold, bright frame.
function TB.SetButtonActive(button, active)
    if not button or not button.SetBackdropColor then return end
    button.isActive = active and true or false
    TB.PaintButton(button)
    if (button.actionIntent or button.feedbackKey) and button.feedbackState and TB.SetButtonFeedback then
        TB.SetButtonFeedback(button, button.feedbackState)
    end
end

-- The close button keeps UIPanelCloseButton's behaviour (hide the parent);
-- its red art becomes a small square with a drawn X that warms on hover.
function TB.StyleCloseButton(button, x, y, size)
    if not button then return button end
    size = size or 18
    for _, get in ipairs({ "GetNormalTexture", "GetPushedTexture", "GetDisabledTexture", "GetHighlightTexture" }) do
        local tex = button[get] and button[get](button)
        if tex then tex:SetTexture(nil) end
    end
    button:SetWidth(size); button:SetHeight(size)
    if x or y then
        button:ClearAllPoints()
        button:SetPoint("TOPRIGHT", button:GetParent(), "TOPRIGHT", x or -6, y or -6)
    end
    TB.EnsureBackdrop(button)
    if button.SetBackdrop then
        button:SetBackdrop(FLAT_BACKDROP)
        button:SetBackdropColor(0.11, 0.115, 0.13, 1)
        button:SetBackdropBorderColor(0.25, 0.25, 0.27, 1)
    end
    local glyph = button:CreateTexture(nil, "ARTWORK")
    glyph:SetWidth(size - 2); glyph:SetHeight(size - 2)
    -- Without the Media file, the stock close art (it ships with 1.12).
    if TB.SetMediaTexture(glyph, "close", "Interface\\Buttons\\UI-Panel-MinimizeButton-Up") then
        glyph:SetVertexColor(0.78, 0.76, 0.72, 1)
    else
        glyph:SetWidth(size + 6); glyph:SetHeight(size + 6)
    end
    glyph:SetPoint("CENTER", button, "CENTER", 0, 0)
    button.glyph = glyph
    local hl = button.GetHighlightTexture and button:GetHighlightTexture()
    if hl then
        TB.SetColorTexture(hl, 0.85, 0.25, 0.18, 0.45)
        hl:ClearAllPoints()
        hl:SetPoint("TOPLEFT", button, "TOPLEFT", 1, -1)
        hl:SetPoint("BOTTOMRIGHT", button, "BOTTOMRIGHT", -1, 1)
    end
    return button
end

-- InputBoxTemplate's three-piece art becomes one flat well with an inner
-- text margin. With a placeholder, a muted hint shows while it is empty.
function TB.StyleEditBox(box, placeholder, noSearch)
    if not box then return box end
    local name = box.GetName and box:GetName()
    if name then
        for _, part in ipairs({ "Left", "Middle", "Right", "Mid" }) do
            local tex = _G[name .. part]
            if tex and tex.Hide then tex:Hide() end
        end
    end
    if box.GetRegions then
        local regions = { box:GetRegions() }
        for _, r in ipairs(regions) do
            if r and r.GetObjectType and r:GetObjectType() == "Texture" and r.Hide then r:Hide() end
        end
    end
    if box.SetBackdrop then
        TB.ApplySurface(box, "input")
    end
    if box.SetTextInsets then box:SetTextInsets((placeholder and not noSearch) and 18 or 6, 6, 0, 0) end
    if box.SetTextColor then box:SetTextColor(0.93, 0.91, 0.86) end
    if placeholder and box.CreateFontString then
        if not noSearch then
            local icon = box:CreateTexture(nil, "ARTWORK")
            if not TB.SetMediaTexture(icon, "search") then icon:Hide() end
            icon:SetWidth(12); icon:SetHeight(12)
            icon:SetPoint("LEFT", box, "LEFT", 4, 0)
            icon:SetVertexColor(0.55, 0.54, 0.52, 1)
        end
        local hint = box:CreateFontString(nil, "ARTWORK", "GameFontDisableSmall")
        hint:SetPoint("LEFT", box, "LEFT", noSearch and 6 or 19, 0)
        hint:SetText(placeholder)
        hint:SetJustifyH("LEFT")
        box.placeholder = hint
        local function update()
            local text = box.GetText and box:GetText() or ""
            if text == nil or text == "" then hint:Show() else hint:Hide() end
        end
        box.UpdatePlaceholder = update
        -- The hint follows the text whichever OnTextChanged the window sets,
        -- before or after this call: wrap the current one and any later one.
        if box.SetScript then
            local setScript = box.SetScript
            local function wrapped(fn)
                return function(...)
                    update()
                    if fn then fn(...) end
                end
            end
            local changed = box.GetScript and box:GetScript("OnTextChanged") or nil
            setScript(box, "OnTextChanged", wrapped(changed))
            box.SetScript = function(self, name, fn)
                if name == "OnTextChanged" then return setScript(self, name, wrapped(fn)) end
                return setScript(self, name, fn)
            end
        end
        update()
    end
    return box
end

-- UICheckButtonTemplate's yellow box becomes a 14px flat square with a
-- drawn gold check, centred in the template's hit area.
function TB.StyleCheckButton(check)
    if not check then return check end
    for _, get in ipairs({ "GetNormalTexture", "GetPushedTexture", "GetDisabledTexture", "GetHighlightTexture" }) do
        local tex = check[get] and check[get](check)
        if tex then tex:SetTexture(nil) end
    end
    local edge = check:CreateTexture(nil, "BACKGROUND")
    TB.SetColorTexture(edge, 0.30, 0.30, 0.32, 1)
    edge:SetWidth(14); edge:SetHeight(14)
    edge:SetPoint("CENTER", check, "CENTER", 0, 0)
    local well = check:CreateTexture(nil, "BORDER")
    TB.SetColorTexture(well, 0.04, 0.042, 0.05, 1)
    well:SetWidth(12); well:SetHeight(12)
    well:SetPoint("CENTER", check, "CENTER", 0, 0)
    check.box, check.well = edge, well
    local mark = check.GetCheckedTexture and check:GetCheckedTexture()
    if mark then
        TB.SetMediaTexture(mark, "check", "Interface\\Buttons\\UI-CheckBox-Check")
        mark:SetVertexColor(C.COLOR.accentHi[1], C.COLOR.accentHi[2], C.COLOR.accentHi[3], 1)
        mark:ClearAllPoints()
        mark:SetWidth(16); mark:SetHeight(16)
        mark:SetPoint("CENTER", check, "CENTER", 0, 0)
    end
    local hl = check.GetHighlightTexture and check:GetHighlightTexture()
    if hl then
        TB.SetColorTexture(hl, C.COLOR.accent[1], C.COLOR.accent[2], C.COLOR.accent[3], 0.35)
        hl:ClearAllPoints()
        hl:SetWidth(12); hl:SetHeight(12)
        hl:SetPoint("CENTER", check, "CENTER", 0, 0)
    end
    return check
end

function TB.StatusColor(st)
    local c = C.COLOR
    if not st then return c.muted end
    if st.status == C.STATUS.FAILED then return c.red end
    if st.status == C.STATUS.UNKNOWN then return c.red end
    if st.status == C.STATUS.ONLINE then return c.green end
    if st.status == C.STATUS.QUEUED or st.status == C.STATUS.COMMANDING
        or st.status == C.STATUS.STARTING or st.status == C.STATUS.SUMMONING
        or st.status == C.STATUS.INVITING or st.status == C.STATUS.KICKING
        or st.status == C.STATUS.REMOVING then
        return c.yellow
    end
    return c.muted
end

function TB.StatusText(st, inGroup)
    local S = C.STATUS
    if not st then return "Offline" end
    if st.operation and st.operation.verb == "status" then return "Checking…" end
    if st.status == S.FAILED then return "Failed" end
    if st.status == S.UNKNOWN then return "Unknown" end
    if st.status == S.QUEUED then return "Queued" end
    if st.status == S.SUMMONING then return "Summoning…" end
    if st.status == S.INVITING then return "Inviting…" end
    if st.status == S.KICKING then return "Kicking…" end
    if st.status == S.REMOVING then return "Removing…" end
    if st.status == S.COMMANDING then return "Working…" end
    if not st or not st.online then
        if st and st.status == S.STARTING  then return "Starting" end
        if st and st.status == S.OFFLINE_PENDING then return "Checking…" end
        return "Offline"
    end
    if st.enteredWorld == false then return "Starting" end
    if st.altBot then return "Alt-bot · Playing alone" end
    if st.movement and st.movement ~= "" and st.movement ~= "custom" then
        local movement = string.gsub(st.movement, "^%l", string.upper)
        if inGroup then return "Online · Group · " .. movement end
        return "Online · " .. movement
    end
    if inGroup then return "Online · Group" end
    return "Online"
end

function TB.FindGroupUnit(name)
    local target = TB.NormalizeName(name)
    if not target or not UnitName then return nil end
    local raid = TB.RaidCount()
    if raid > 0 then
        for i = 1, raid do
            local unit = "raid" .. i
            if TB.NormalizeName(UnitName(unit)) == target then return unit end
        end
    end
    local party = TB.PartyCount()
    for i = 1, party do
        local unit = "party" .. i
        if TB.NormalizeName(UnitName(unit)) == target then return unit end
    end
    return nil
end

function TB.GetClassName(classId, serverClassName, botName)
    if classId and C.CLASS_NAMES and C.CLASS_NAMES[classId] then
        return C.CLASS_NAMES[classId]
    end
    local trimmed = TB.Trim(serverClassName or "")
    if trimmed ~= "" and trimmed ~= "-" then
        return trimmed
    end
    if botName and UnitClass then
        local unit = TB.FindGroupUnit(botName)
        if unit then
            local unitClass = UnitClass(unit)
            if unitClass and unitClass ~= "" and unitClass ~= "Unknown" then
                return unitClass
            end
        end
    end
    return "Unknown class"
end

function TB.GetClassColor(classId)
    local colors = (C and C.CLASS_COLORS) or {}
    if classId and colors[classId] then
        return colors[classId]
    end
    return { 0.92, 0.90, 0.84, hex = "ffebe6d6" }
end

-- Point a texture at a class's icon; falls back to a question mark when unknown.
function TB.SetClassIcon(tex, classId)
    if not tex then return false end
    local coords = C.CLASS_ICON_TCOORDS and C.CLASS_ICON_TCOORDS[classId]
    if not coords then
        tex:SetTexture("Interface\\Icons\\INV_Misc_QuestionMark")
        tex:SetTexCoord(0.08, 0.92, 0.08, 0.92)
        tex:Show()
        return false
    end
    tex:SetTexture(C.CLASS_ICON_FILE)
    -- Trim the art's soft rim so the square icon has crisp edges.
    local w, h = coords[2] - coords[1], coords[4] - coords[3]
    tex:SetTexCoord(coords[1] + w * 0.06, coords[2] - w * 0.06, coords[3] + h * 0.06, coords[4] - h * 0.06)
    tex:Show()
    return true
end

function TB.StatusBadge(st, inGroup)
    local S = C.STATUS
    if not st then return "|cff757575○ Offline|r" end
    if st.operation and st.operation.verb == "status" then return "|cffffb300● Checking…|r" end
    if st.status == S.FAILED then return "|cffff5555● Failed|r" end
    if st.status == S.UNKNOWN then return "|cffff5555● Unknown|r" end
    if st.status == S.QUEUED then return "|cffffb300● Queued|r" end
    if st.status == S.SUMMONING then return "|cffffb300● Summoning…|r" end
    if st.status == S.INVITING then return "|cffffb300● Inviting…|r" end
    if st.status == S.KICKING then return "|cffffb300● Kicking…|r" end
    if st.status == S.REMOVING then return "|cffffb300● Removing…|r" end
    if st.status == S.COMMANDING then return "|cffffb300● Working…|r" end
    if not st.online then
        if st.status == S.STARTING then return "|cffffb300● Starting|r" end
        if st.status == S.OFFLINE_PENDING then return "|cffffb300● Checking…|r" end
        return "|cff757575○ Offline|r"
    end
    if st.enteredWorld == false then return "|cffffb300● Starting|r" end
    if st.altBot then return "|cffb388ff● Alt-bot|r · Playing alone" end
    if inGroup then
        if st.movement and st.movement ~= "" and st.movement ~= "custom" then
            local mv = string.gsub(st.movement, "^%l", string.upper)
            return "|cff42a5f5● Group|r · " .. mv
        end
        return "|cff42a5f5● Group|r"
    end
    if st.movement and st.movement ~= "" and st.movement ~= "custom" then
        local mv = string.gsub(st.movement, "^%l", string.upper)
        return "|cff4ecb5a● Online|r · " .. mv
    end
    return "|cff4ecb5a● Online|r"
end

-- table
function TB.CountKeys(t)
    local n = 0; for _ in pairs(t or {}) do n = n + 1 end; return n
end

-- ── Unified Role Policy ─────────────────────────────────────────────────────
TB.Roles = {}

-- `spec` is the server's `.bot role <bot> <spec>` id for the row (shaman Enh
-- Tank stays on the plain `tank` role); `strat` is only read back to find the
-- current row from the live BOTSTATE specs.
TB.Roles.CLASS_ROLES = {
    [1] = { -- Warrior
        { id = "tank", spec = "protection", label = "Protection", strat = "+protection,-arms,-fury" },
        { id = "dps", spec = "arms", label = "Arms", strat = "+arms,-protection,-fury" },
        { id = "fury", spec = "fury", label = "Fury", strat = "+fury,-protection,-arms" },
    },
    [2] = { -- Paladin
        { id = "tank", spec = "protection", label = "Protection", strat = "+protection,-holy,-retribution" },
        { id = "heal", spec = "holy", label = "Holy", strat = "+holy,-protection,-retribution" },
        { id = "dps", spec = "retribution", label = "Retribution", strat = "+retribution,-protection,-holy" },
    },
    [3] = { -- Hunter
        { id = "bm", spec = "bm", label = "Beastmaster", strat = "+beast mastery,-marksmanship,-survival" },
        { id = "mm", spec = "mm", label = "Marksman", strat = "+marksmanship,-beast mastery,-survival" },
        { id = "survival", spec = "survival", label = "Survival", strat = "+survival,-beast mastery,-marksmanship" },
    },
    [4] = { -- Rogue
        { id = "combat", spec = "combat", label = "Combat", strat = "+combat,-assassination,-subtlety" },
        { id = "assa", spec = "assa", label = "Assassination", strat = "+assassination,-combat,-subtlety" },
        { id = "subtlety", spec = "subtlety", label = "Subtlety", strat = "+subtlety,-combat,-assassination" },
    },
    [5] = { -- Priest
        { id = "heal", spec = "holy", label = "Holy", strat = "+holy,-discipline,-shadow" },
        { id = "disc", spec = "discipline", label = "Discipline", strat = "+discipline,-holy,-shadow" },
        { id = "dps", spec = "shadow", label = "Shadow", strat = "+shadow,-holy,-discipline,-offdps" },
    },
    [7] = { -- Shaman
        { id = "heal", spec = "restoration", label = "Restoration", strat = "+restoration,-elemental,-enhancement" },
        { id = "ele", spec = "ele", label = "Elemental", strat = "+elemental,-restoration,-enhancement" },
        { id = "enh", spec = "enh", label = "Enhancement", strat = "+enhancement,-restoration,-elemental" },
        { id = "tank", spec = "tank", label = "Enh Tank", strat = "+tank shaman,-restoration,-elemental,-enhancement" },
    },
    [8] = { -- Mage
        { id = "frost", spec = "frost", label = "Frost", strat = "+frost,-fire,-arcane" },
        { id = "fire", spec = "fire", label = "Fire", strat = "+fire,-frost,-arcane" },
        { id = "arcane", spec = "arcane", label = "Arcane", strat = "+arcane,-frost,-fire" },
    },
    [9] = { -- Warlock
        { id = "affliction", spec = "affliction", label = "Affliction", strat = "+affliction,-demonology,-destruction" },
        { id = "demonology", spec = "demonology", label = "Demonology", strat = "+demonology,-affliction,-destruction" },
        { id = "destruction", spec = "destruction", label = "Destruction", strat = "+destruction,-affliction,-demonology" },
    },
    [11] = { -- Druid
        { id = "tank", spec = "bear", label = "Feral Bear", strat = "+tank feral,-dps feral,-restoration,-balance" },
        { id = "cat", spec = "cat", label = "Feral Cat", strat = "+dps feral,-tank feral,-restoration,-balance" },
        { id = "heal", spec = "restoration", label = "Restoration", strat = "+restoration,-tank feral,-dps feral,-balance" },
        { id = "boomkin", spec = "boomkin", label = "Balance", strat = "+balance,-tank feral,-dps feral,-restoration" },
    },
}

TB.C = TB.C or {}
TB.C.CLASS_ROLES = TB.Roles.CLASS_ROLES

function TB.Roles.GetClassRoles(classId)
    if type(classId) == "string" and TB.C and TB.C.CLASS_NAME_TO_ID then
        classId = TB.C.CLASS_NAME_TO_ID[classId] or classId
    end
    return (TB.Roles.CLASS_ROLES and TB.Roles.CLASS_ROLES[classId]) or {}
end

function TB.Roles.FindRole(classId, roleId)
    if not roleId and type(classId) == "string" then
        roleId = classId
        classId = nil
    end
    if not roleId then return nil end
    local lowerRole = type(roleId) == "string" and string.lower(roleId) or nil
    if classId then
        local roles = TB.Roles.GetClassRoles(classId)
        for _, r in ipairs(roles) do
            if r.id == roleId or (lowerRole and r.label and string.lower(r.label) == lowerRole) then
                return r
            end
        end
        return nil
    end
    if TB.Roles.CLASS_ROLES then
        for _, roles in pairs(TB.Roles.CLASS_ROLES) do
            for _, r in ipairs(roles) do
                if r.id == roleId or (lowerRole and r.label and string.lower(r.label) == lowerRole) then
                    return r
                end
            end
        end
    end
    return nil
end

-- The role whose strategies match the bot's live specs (BOTSTATE specs=):
-- every "+" strategy present and no "-" one; failing that, the first role
-- none of whose "-" strategies is present (a fury warrior is DPS).
local function roleFromSpecs(roles, specs)
    local have = {}
    for spec in string.gmatch(specs, "[^+]+") do have[spec] = true end
    for pass = 1, 2 do
        for _, role in ipairs(roles) do
            local matches = true
            for sign, strat in string.gmatch(role.strat or "", "([+-])([^,]+)") do
                if (sign == "-" or pass == 1) and (sign == "+") ~= (have[strat] == true) then
                    matches = false
                    break
                end
            end
            if matches then return role.id end
        end
    end
    return nil
end

-- The server writes each bot's talent spec at the start of its guild public
-- note ("Ret 4/0/40 Eg201"). With no role picked, a bot fights as that spec.
-- Druid "Feral" stays nil: the note cannot tell Bear from Cat.
local NOTE_SPEC_ROLES = {
    [1] = { Arms = "dps", Fury = "fury", Prot = "tank" },
    [2] = { Holy = "heal", Prot = "tank", Ret = "dps" },
    [3] = { BM = "bm", MM = "mm", Surv = "survival" },
    [4] = { Assn = "assa", Combat = "combat", Sub = "subtlety" },
    [5] = { Disc = "disc", Holy = "heal", Shadow = "dps" },
    [7] = { Elem = "ele", Enh = "enh", Resto = "heal" },
    [8] = { Arc = "arcane", Fire = "fire", Frost = "frost" },
    [9] = { Affl = "affliction", Demo = "demonology", Destro = "destruction" },
    [11] = { Bal = "boomkin", Resto = "heal" },
}

-- One roster pass serves every row of a refresh; the guild view redraws often.
local noteSpecs, noteSpecsAt = {}, nil

local function roleFromGuildNote(botName, classId)
    if type(classId) == "string" and TB.C and TB.C.CLASS_NAME_TO_ID then
        classId = TB.C.CLASS_NAME_TO_ID[classId] or classId
    end
    local specRoles = NOTE_SPEC_ROLES[classId]
    if not (specRoles and GetNumGuildMembers and GetGuildRosterInfo) then return nil end
    local t = (GetTime and GetTime()) or 0
    if not noteSpecsAt or t - noteSpecsAt > 2 then
        noteSpecs, noteSpecsAt = {}, t
        for i = 1, GetNumGuildMembers(true) or 0 do
            local member, _, _, _, _, _, note = GetGuildRosterInfo(i)
            local key = member and TB.NormalizeName(member)
            local _, spec
            if key and note then _, _, spec = string.find(note, "^(%a+) %d+/%d+/%d+") end
            if spec then noteSpecs[key] = spec end
        end
    end
    local spec = noteSpecs[TB.NormalizeName(botName)]
    return spec and specRoles[spec] or nil
end

-- Live specs (party bots) first, then the player's pick, then the talent
-- spec from the guild note.
function TB.Roles.GetBotRole(botName, classId)
    local roles = TB.Roles.GetClassRoles(classId)
    local state = TB.GetBotState and TB.GetBotState(botName)
    local currentId = state and state.specs and roleFromSpecs(roles, state.specs)
    if not currentId then
        local dbRoles = (TortoiseBotsDB and TortoiseBotsDB.botRoles) or {}
        currentId = dbRoles[botName]
    end
    if not currentId then
        currentId = roleFromGuildNote(botName, classId)
    end
    if not currentId and roles[1] then
        currentId = roles[1].id
    end
    return currentId, TB.Roles.FindRole(classId, currentId)
end

-- The player's spec is theirs; bots only need to know which role they fill.
TB.Roles.PLAYER_ROLES = {
    { id = "tank", label = "Tank" },
    { id = "heal", label = "Healer" },
    { id = "dps", label = "DPS" },
}

local function findPlayerRole(roleId)
    for _, r in ipairs(TB.Roles.PLAYER_ROLES) do
        if r.id == roleId then return r end
    end
    return nil
end

function TB.Roles.GetPlayerRole()
    local roleId = TortoiseBotsDB and TortoiseBotsDB.playerRole
    -- Older saves stored a class spec id (e.g. "boomkin").
    if roleId and not findPlayerRole(roleId) then
        roleId = TB.Roles.GetPlayerRoleToken(roleId) == "healer" and "heal" or TB.Roles.GetPlayerRoleToken(roleId)
    end
    return roleId, findPlayerRole(roleId)
end

function TB.Roles.GetRoleLabel(classId, roleId, fallback)
    if not roleId and type(classId) == "string" then
        roleId = classId
        classId = nil
    end
    local role = TB.Roles.FindRole(classId, roleId)
    if role then return role.label end
    return fallback or roleId or "Default"
end

-- Display-only short tokens for narrow role buttons (Party/Guild rows).
-- Full labels stay in Constants and tooltips; only overlong labels map.
local SHORT_ROLE_LABELS = {
    ["Assassination"] = "Assassin",
    ["Beastmaster"] = "BM",
    ["Destruction"] = "Destro",
    ["Protection"] = "Prot",
    ["Retribution"] = "Ret",
    ["Restoration"] = "Resto",
    ["Discipline"] = "Disc",
    ["Elemental"] = "Ele",
    ["Enhancement"] = "Enh",
    ["Feral Bear"] = "Bear",
    ["Feral Cat"] = "Cat",
}
function TB.Roles.ShortLabel(label)
    return SHORT_ROLE_LABELS[label] or label
end

function TB.Roles.GetPlayerRoleToken(roleId)
    if roleId == "tank" then return "tank" end
    if roleId == "heal" then return "healer" end
    return "dps"
end

function TB.Roles.SetPlayerRole(role)
    local roleDef = type(role) == "table" and role or findPlayerRole(role)
    if not roleDef then return false end
    TortoiseBotsDB = TortoiseBotsDB or {}
    TortoiseBotsDB.playerRole = roleDef.id
    local token = TB.Roles.GetPlayerRoleToken(roleDef.id)
    TB.SendBotCommand("role self " .. token)
    if TB.Print then TB.Print("Your role set to " .. roleDef.label) end
    return true
end

function TB.Roles.GetSentRoleToken(botName, roleDef)
    if not roleDef then return nil end
    if not botName or string.lower(botName) == "self" then
        return TB.Roles.GetPlayerRoleToken(roleDef.id)
    end
    if TB.Forever and not TB.Forever.Native("role " .. botName .. " tank") then
        return TB.Roles.GetPlayerRoleToken(roleDef.id)
    end
    return roleDef.spec or roleDef.id
end

function TB.Roles.SetBotRole(botName, role, classId)
    local roleDef = type(role) == "table" and role or TB.Roles.FindRole(classId, role)
    if not roleDef or not botName then return false end
    TortoiseBotsDB = TortoiseBotsDB or {}
    TortoiseBotsDB.botRoles = TortoiseBotsDB.botRoles or {}
    local state = TB.GetBotState and TB.GetBotState(botName)
    TortoiseBotsDB.botRoles[botName] = roleDef.id
    -- Show the pick until the next roster snapshot reports the new specs.
    if state then state.specs = nil end

    -- The server rebuilds the whole kit for the spec, off-spec default
    -- included; the bot's behaviour switches go back to their defaults.
    local roleToken = TB.Roles.GetSentRoleToken(botName, roleDef)
    TB.SendBotCommand("role " .. botName .. " " .. roleToken)
    if TB.Print then TB.Print(botName .. " role set to " .. roleDef.label) end
    return true
end

function TB.Roles.CycleBotRole(botName, classId)
    local roles = TB.Roles.GetClassRoles(classId)
    local roleCount = #roles
    if roleCount == 0 then return nil end
    local currentId = TB.Roles.GetBotRole(botName, classId)
    local nextIndex = 1
    for idx, r in ipairs(roles) do
        if r.id == currentId then
            nextIndex = math.fmod(idx, roleCount) + 1
            break
        end
    end
    local newRole = roles[nextIndex]
    TB.Roles.SetBotRole(botName, newRole, classId)
    return newRole
end

