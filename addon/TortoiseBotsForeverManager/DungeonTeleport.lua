-- TortoiseBotsManager/DungeonTeleport.lua
-- Party-wide dungeon teleport (server feature "dungeon-teleport").
--
-- Player verb "dungeon", reachable on the addon channel and as ".bot dungeon"
-- chat fallback like summon/invite/revive:
--   dungeon list
--     TortoiseBots: dungeon list: <key> <minLevel> <maxLevel> <kind> <dest> <Name with spaces>
--     ... one line per dungeon, then
--     TortoiseBots: dungeon: ok <n> dungeons
--   dungeon <key>
--     TortoiseBots: dungeon <key>: ok started; <Name>, <n> bot(s) follow
--     TortoiseBots: dungeon: refused <code>: <text>
-- The server advertises the "dungeon-teleport" capability in TBM:CAPS and
-- sends the matching .bot features row. The control is hidden while the cap
-- is absent or the switch row is off (project visibility rule); in combat,
-- dead or on a taxi it stays visible, disabled, with a reason tooltip.

local TB = TortoiseBots
local C = TB.C or {}
local COL = C.COLOR or {}

local CAP = "dungeon-teleport"
local ROWS = 10
local ROW_H = 30
local WIN_W = 434
local WIN_H = 112 + ROWS * ROW_H

local entries = {}       -- committed list, already sorted
local pending = nil      -- { rows = { ... } } while a list stream is arriving
local listRequested = false
local listKnown = false
local page = 1
local win

local function trim(text) return TB.Trim(text or "") end
local function color(name) return COL[name] or { 1, 1, 1 } end
local function now() return (GetTime and GetTime()) or 0 end

function TB.HasDungeonTeleportCapability()
    return TB.HasServerCapability and TB.HasServerCapability(CAP) or false
end

-- Flag-gated: hidden unless the capability is advertised and the matching
-- server feature row (if any) does not say off.
function TB.IsDungeonTeleportEnabled()
    if TB.IsServerFeatureOn then return TB.IsServerFeatureOn(CAP) and true or false end
    return TB.HasDungeonTeleportCapability()
end

-- ── inbound lines ──────────────────────────────────────────────────────────
function TB.ParseDungeonListLine(msg)
    if not msg then return nil end
    local _, _, key, minLevel, maxLevel, kind, dest, name =
        string.find(msg, "^TortoiseBots:%s*dungeon%s+list:%s*(%S+)%s+(%d+)%s+(%d+)%s+(%S+)%s+(%S+)%s+(.+)$")
    if not key then return nil end
    name = trim(name)
    if name == "" then return nil end
    return {
        key = key,
        minLevel = tonumber(minLevel) or 0,
        maxLevel = tonumber(maxLevel) or 0,
        kind = string.lower(kind),
        dest = string.lower(dest),
        name = name,
    }
end

function TB.ParseDungeonListEnd(msg)
    if not msg then return nil end
    local _, _, count = string.find(msg, "^TortoiseBots:%s*dungeon:%s*ok%s+(%d+)%s+dungeons?%s*$")
    return count and tonumber(count) or nil
end

function TB.ParseDungeonOk(msg)
    if not msg then return nil end
    local _, _, key, rest =
        string.find(msg, "^TortoiseBots:%s*dungeon%s+(%S+):%s*ok%s+started;%s*(.*)$")
    if not key then return nil end
    local _, _, name, bots = string.find(rest, "^(.-),%s*(%d+)%s+bot%(s%)%s+follow")
    return {
        key = key,
        text = rest,
        name = name and trim(name) or nil,
        bots = bots and tonumber(bots) or nil,
        line = msg,
    }
end

function TB.ParseDungeonRefusal(msg)
    if not msg then return nil end
    local _, _, code, text =
        string.find(msg, "^TortoiseBots:%s*dungeon:%s*refused%s+([^:%s]+):?%s*(.*)$")
    if not code then return nil end
    return { code = code, text = trim(text) }
end

-- Pure helpers for the menu view and tests.
function TB.DungeonLevelBand(entry)
    if not entry then return nil end
    local minLevel = tonumber(entry.minLevel) or 0
    local maxLevel = tonumber(entry.maxLevel) or 0
    if minLevel == 0 and maxLevel == 0 then return nil end
    return tostring(minLevel) .. "-" .. tostring(maxLevel)
end

function TB.IsLevelInDungeonBand(entry, level)
    if not entry then return false end
    local minLevel = tonumber(entry.minLevel) or 0
    local maxLevel = tonumber(entry.maxLevel) or 0
    level = tonumber(level)
    if not level or minLevel == 0 or maxLevel == 0 then return false end
    return level >= minLevel and level <= maxLevel
end

function TB.GetPlayerLevel()
    if not UnitLevel then return nil end
    local ok, level = pcall(UnitLevel, "player")
    if not ok then return nil end
    if TB.PlainNumber then level = TB.PlainNumber(level) end
    return tonumber(level)
end

-- Dungeons before raids; inside each group by minLevel, then display name.
function TB.SortDungeons(list)
    local out = {}
    for i, row in ipairs(list or {}) do out[i] = row end
    table.sort(out, function(a, b)
        local aRaid = string.lower(a.kind or "") == "raid" and 1 or 0
        local bRaid = string.lower(b.kind or "") == "raid" and 1 or 0
        if aRaid ~= bRaid then return aRaid < bRaid end
        local aMin = tonumber(a.minLevel) or 0
        local bMin = tonumber(b.minLevel) or 0
        if aMin ~= bMin then return aMin < bMin end
        local aName = string.lower(a.name or a.key or "")
        local bName = string.lower(b.name or b.key or "")
        if aName ~= bName then return aName < bName end
        return tostring(a.key or "") < tostring(b.key or "")
    end)
    return out
end

function TB.GetDungeons()
    return entries
end

function TB.DungeonListLoaded()
    return listKnown
end

-- Called from OnSystemMessage before the generic "refused" fallback.
function TB.ParseDungeonMessage(msg)
    if not msg or string.sub(msg, 1, 13) ~= "TortoiseBots:" then return false end

    local row = TB.ParseDungeonListLine(msg)
    if row then
        pending = pending or { rows = {} }
        pending.rows[#pending.rows + 1] = row
        return true
    end

    local total = TB.ParseDungeonListEnd(msg)
    if total then
        local batch = pending
        pending = nil
        if batch and #batch.rows == total then
            entries = TB.SortDungeons(batch.rows)
            listKnown = true
            page = 1
            if TB.SetStatus then TB.SetStatus("Dungeons · " .. #entries, "ok") end
        end
        if TB.RefreshDungeonMenu then TB.RefreshDungeonMenu() end
        return true
    end

    local refused = TB.ParseDungeonRefusal(msg)
    if refused then
        TB.lastDungeonRefusal = {
            code = refused.code,
            text = refused.text,
            at = now(),
        }
        local text = refused.text
        if text == "" then text = "Dungeon teleport refused (" .. refused.code .. ")." end
        if TB.SetStatus then TB.SetStatus(text, "warn") end
        if TB.NoteActionFeedback then TB.NoteActionFeedback("dungeon", "error") end
        if TB.RefreshDungeonMenu then TB.RefreshDungeonMenu() end
        return true
    end

    local ok = TB.ParseDungeonOk(msg)
    if ok then
        TB.lastDungeonAck = {
            key = ok.key,
            name = ok.name,
            bots = ok.bots,
            text = ok.text,
            at = now(),
        }
        if TB.SetStatus then TB.SetStatus(msg, "ok") end
        if TB.NoteActionFeedback then TB.NoteActionFeedback("dungeon", "ok") end
        if TB.RefreshDungeonMenu then TB.RefreshDungeonMenu() end
        return true
    end
    return false
end

-- ── player context ─────────────────────────────────────────────────────────
function TB.DungeonGroupSize()
    local party = TB.PartyCount and TB.PartyCount() or 0
    local raid = TB.RaidCount and TB.RaidCount() or 0
    -- PartyCount excludes the player; RaidCount (when present) is the whole
    -- raid including the player. Both forms are normalized to a member count.
    return math.max(party + 1, raid)
end

function TB.DungeonTeleportBlockReason()
    if InCombatLockdown and InCombatLockdown() then
        return "Cannot teleport in combat."
    end
    if UnitAffectingCombat and UnitAffectingCombat("player") then
        return "Cannot teleport in combat."
    end
    if UnitIsDead and UnitIsDead("player") then
        return "Cannot teleport while dead."
    end
    if UnitIsGhost and UnitIsGhost("player") then
        return "Cannot teleport while dead."
    end
    if UnitOnTaxi and UnitOnTaxi("player") then
        return "Cannot teleport while on a taxi."
    end
    if TB.DungeonGroupSize() < 5 then
        return "Needs a full group of 5: 1 tank, 1 healer, 3 damage"
    end
    return nil
end

-- ── sends ──────────────────────────────────────────────────────────────────
function TB.RequestDungeonList(force)
    if not TB.IsDungeonTeleportEnabled() then return false end
    if force then
        entries = {}
        listKnown = false
        page = 1
    end
    pending = nil
    listRequested = true
    local sent = TB.SendBotCommand("dungeon list")
    if TB.RefreshDungeonMenu then TB.RefreshDungeonMenu() end
    return sent
end

function TB.SendDungeonTeleport(key)
    key = trim(key)
    if key == "" then return false end
    if not TB.IsDungeonTeleportEnabled() then return false end
    local reason = TB.DungeonTeleportBlockReason()
    if reason then
        if TB.SetStatus then TB.SetStatus(reason, "warn") end
        return false
    end
    if TB.SetStatus then TB.SetStatus("Teleporting to dungeon…", "pending") end
    local sent = TB.SendBotCommand("dungeon " .. key)
    TB.CloseDungeonTeleportMenu()
    return sent
end

-- ── UI ─────────────────────────────────────────────────────────────────────
local function createWindow()
    if win then return win end
    win = CreateFrame("Frame", "TortoiseBotsManagerDungeonTeleport", UIParent,
        BackdropTemplateMixin and "BackdropTemplate" or nil)
    win:SetWidth(WIN_W); win:SetHeight(WIN_H)
    win:SetFrameStrata("DIALOG")
    win:EnableMouse(true)
    win:SetMovable(true)
    win:SetClampedToScreen(true)
    win:RegisterForDrag("LeftButton")
    win:SetScript("OnDragStart", function(self) self:StartMoving() end)
    win:SetScript("OnDragStop", function(self)
        self:StopMovingOrSizing()
        local left, top = self:GetLeft(), self:GetTop()
        if left and top then
            self:ClearAllPoints()
            self:SetPoint("TOPLEFT", UIParent, "BOTTOMLEFT", left, top)
        end
    end)
    if UISpecialFrames then table.insert(UISpecialFrames, "TortoiseBotsManagerDungeonTeleport") end
    TB.ApplySurface(win, "window")
    TB.AddWindowHeader(win, 30)

    local title = win:CreateFontString(nil, "OVERLAY", "GameFontNormalLarge")
    title:SetPoint("TOPLEFT", win, "TOPLEFT", 12, -9)
    title:SetText("Dungeon teleport")
    TB.StyleTitle(title, 14)
    TB.SetTextColor(title, color("title"))
    win.title = title

    local subtitle = win:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    subtitle:SetPoint("TOPLEFT", win, "TOPLEFT", 12, -36)
    subtitle:SetWidth(WIN_W - 24); subtitle:SetJustifyH("LEFT")
    subtitle:SetText("Teleport you and every bot in your party to a dungeon.")
    TB.SetTextColor(subtitle, color("muted"))
    win.subtitle = subtitle

    local close = CreateFrame("Button", nil, win, "UIPanelCloseButton")
    TB.StyleCloseButton(close, -7, -6)
    close:SetScript("OnClick", function(self, button) TB.CloseDungeonTeleportMenu() end)

    win.rows = {}
    for i = 1, ROWS do
        local row = CreateFrame("Button", nil, win, BackdropTemplateMixin and "BackdropTemplate" or nil)
        row:SetWidth(WIN_W - 24)
        row:SetHeight(ROW_H - 3)
        row:SetPoint("TOPLEFT", win, "TOPLEFT", 12, -(64 + (i - 1) * ROW_H))
        TB.ApplySurface(row, "row")

        row.marker = row:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
        row.marker:SetPoint("LEFT", row, "LEFT", 8, 0)
        row.marker:SetWidth(14); row.marker:SetJustifyH("CENTER")
        TB.SetTextColor(row.marker, color("green"))

        row.name = row:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
        row.name:SetPoint("LEFT", row.marker, "RIGHT", 4, 0)
        row.name:SetWidth(206); row.name:SetJustifyH("LEFT")
        TB.SetTextColor(row.name, color("text"))

        row.band = row:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
        row.band:SetPoint("LEFT", row.name, "RIGHT", 4, 0)
        row.band:SetWidth(58); row.band:SetJustifyH("LEFT")
        TB.SetTextColor(row.band, color("muted"))

        row.tag = row:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
        row.tag:SetPoint("LEFT", row.band, "RIGHT", 2, 0)
        row.tag:SetWidth(34); row.tag:SetJustifyH("LEFT")
        TB.SetTextColor(row.tag, color("title"))

        row.dest = row:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
        row.dest:SetPoint("RIGHT", row, "RIGHT", -8, 0)
        row.dest:SetWidth(64); row.dest:SetJustifyH("RIGHT")
        TB.SetTextColor(row.dest, color("muted"))

        row:SetScript("OnClick", function(self, button)
            if self.entry then TB.SendDungeonTeleport(self.entry.key) end
        end)
        row:SetScript("OnEnter", function(self, motion)
            local entry = self.entry
            if not entry then return end
            GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
            GameTooltip:SetText(entry.name or entry.key)
            local band = TB.DungeonLevelBand(entry)
            GameTooltip:AddLine(band and ("Levels " .. band) or "Level range unknown", 0.9, 0.9, 0.9, 1)
            GameTooltip:AddLine(entry.kind == "raid" and "Raid" or "Dungeon", 0.9, 0.9, 0.9, 1)
            GameTooltip:AddLine(entry.dest == "entrance"
                and "Lands outside the entrance." or "Lands at the meeting stone.",
                0.9, 0.9, 0.9, 1)
            if self.inBand then
                GameTooltip:AddLine("Your level is in this range.", 0.30, 0.90, 0.45, 1)
            end
            GameTooltip:AddLine("Click to teleport you and your bots here.", 0.65, 0.65, 0.65, 1)
            GameTooltip:Show()
        end)
        row:SetScript("OnLeave", function(self) GameTooltip:Hide() end)
        win.rows[i] = row
    end

    win.empty = win:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    win.empty:SetPoint("TOPLEFT", win, "TOPLEFT", 14, -(72))
    win.empty:SetWidth(WIN_W - 28); win.empty:SetJustifyH("LEFT")
    TB.SetTextColor(win.empty, color("muted"))

    local y = -(70 + ROWS * ROW_H)
    win.prev = TB.StyleButton(CreateFrame("Button", nil, win, "UIPanelButtonTemplate"))
    win.prev:SetWidth(26); win.prev:SetHeight(22)
    win.prev:SetPoint("TOPLEFT", win, "TOPLEFT", 12, y)
    win.prev:SetText("<")
    win.prev:SetScript("OnClick", function(self, button)
        page = math.max(1, page - 1)
        TB.RefreshDungeonMenu()
    end)

    win.pageText = win:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    win.pageText:SetPoint("LEFT", win.prev, "RIGHT", 6, 0)
    win.pageText:SetWidth(60); win.pageText:SetJustifyH("CENTER")
    TB.SetTextColor(win.pageText, color("muted"))

    win.next = TB.StyleButton(CreateFrame("Button", nil, win, "UIPanelButtonTemplate"))
    win.next:SetWidth(26); win.next:SetHeight(22)
    win.next:SetPoint("LEFT", win.pageText, "RIGHT", 6, 0)
    win.next:SetText(">")
    win.next:SetScript("OnClick", function(self, button)
        page = page + 1
        TB.RefreshDungeonMenu()
    end)

    win.refreshBtn = TB.StyleButton(CreateFrame("Button", nil, win, "UIPanelButtonTemplate"))
    win.refreshBtn:SetWidth(78); win.refreshBtn:SetHeight(22)
    win.refreshBtn:SetPoint("BOTTOMRIGHT", win, "BOTTOMRIGHT", -12, 10)
    win.refreshBtn:SetText("Refresh")
    win.refreshBtn:SetScript("OnClick", function(self, button)
        if not TB.IsDungeonTeleportEnabled() then return end
        pending = nil
        entries = {}
        listKnown = false
        page = 1
        listRequested = true
        TB.SendBotCommand("dungeon list")
        TB.RefreshDungeonMenu()
    end)

    win:Hide()
    TB.dungeonTeleportWindow = win
    return win
end

function TB.RefreshDungeonMenu()
    if not win then return end
    if not TB.IsDungeonTeleportEnabled() then
        win:Hide()
        return
    end
    local total = #entries
    local pages = math.max(1, math.ceil(total / ROWS))
    if page > pages then page = pages end
    if page < 1 then page = 1 end
    local level = TB.GetPlayerLevel()
    for i, row in ipairs(win.rows or {}) do
        local entry = entries[(page - 1) * ROWS + i]
        row.entry = entry
        if entry then
            row:Show()
            row.name:SetText(entry.name or entry.key or "")
            local band = TB.DungeonLevelBand(entry)
            row.band:SetText(band or "")
            if band then row.band:Show() else row.band:Hide() end
            local isRaid = string.lower(entry.kind or "") == "raid"
            row.tag:SetText(isRaid and "raid" or "")
            if isRaid then row.tag:Show() else row.tag:Hide() end
            local inBand = TB.IsLevelInDungeonBand(entry, level)
            row.inBand = inBand
            row.marker:SetText(inBand and "●" or "")
            if inBand then row.marker:Show() else row.marker:Hide() end
            row.dest:SetText(entry.dest == "entrance" and "entrance" or "stone")
        else
            row.entry = nil
            row.inBand = false
            row.marker:SetText("")
            row.marker:Hide()
            row:Hide()
        end
    end
    if win.pageText then win.pageText:SetText(page .. " / " .. pages) end
    if win.prev then
        if page > 1 then win.prev:Enable() else win.prev:Disable() end
    end
    if win.next then
        if page < pages then win.next:Enable() else win.next:Disable() end
    end
    if win.empty then
        if total == 0 then
            if listKnown then
                win.empty:SetText("No dungeons are available.")
            elseif listRequested then
                win.empty:SetText("Asking the server…")
            else
                win.empty:SetText("Open this menu to ask the server.")
            end
            win.empty:Show()
        else
            win.empty:Hide()
        end
    end
end

function TB.OpenDungeonTeleportMenu(owner)
    if not TB.IsDungeonTeleportEnabled() then return false end
    createWindow()
    if not listRequested then TB.RequestDungeonList(false) end
    win:ClearAllPoints()
    if TB.frame and TB.frame.GetRight then
        win:SetPoint("TOPLEFT", TB.frame, "TOPRIGHT", 4, 0)
    else
        win:SetPoint("CENTER", UIParent, "CENTER", 0, 0)
    end
    win:Show()
    TB.RefreshDungeonMenu()
    return true
end

function TB.CloseDungeonTeleportMenu()
    if win then win:Hide() end
    return true
end

function TB.ToggleDungeonTeleportMenu(owner)
    if not TB.IsDungeonTeleportEnabled() then return false end
    if win and win:IsVisible() then
        TB.CloseDungeonTeleportMenu()
        return false
    end
    return TB.OpenDungeonTeleportMenu(owner)
end

-- Keeps the Party button and the open menu in step with CAPS and feature rows.
function TB.UpdateDungeonTeleportButton()
    local btn = TB.partyFrame and TB.partyFrame.dungeonBtn
    if not btn then return end
    if not TB.IsDungeonTeleportEnabled() then
        btn:Hide()
        btn:Disable()
        TB.SetDisabledReason(btn, nil)
        return
    end
    btn:Show()
    local reason = TB.DungeonTeleportBlockReason()
    if reason then
        btn:Disable()
        TB.SetDisabledReason(btn, reason)
    else
        btn:Enable()
        TB.SetDisabledReason(btn, nil)
    end
end

function TB.NoteDungeonTeleportCaps()
    if not TB.IsDungeonTeleportEnabled() then
        entries = {}
        pending = nil
        listRequested = false
        listKnown = false
        page = 1
        if win then win:Hide() end
    end
    if TB.UpdateDungeonTeleportButton then TB.UpdateDungeonTeleportButton() end
end
