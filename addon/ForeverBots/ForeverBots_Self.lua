-- ForeverBots_Self.lua - Scoon's Polestar patch: a small panel for the self-bot (your own character played by the bot logic).
-- Shows whether the self-bot is on, whether it quests on its own or follows a guide, its stop limits and guide step, what it is
-- doing right now (its announcements), and the session summary when it is turned off. "Say" cycles where it announces: to you
-- only, in party chat, or off. Buttons send the same dot commands you can type:
--   .bot self go      (on + questing: the Polestar guide when one fits, else its own questing in level-fitting zones)
--   .bot self stop    (hold: fights and follows only)      .bot self off   (gives you the character back, prints the summary)
-- Open with /fbself. The server's replies are system lines starting with "Self-bot"; the panel reads them.
local _, ns = ...

local Self = {}
ns.SelfPanel = Self

local state = { attached = "?", questing = "?", guide = "?", announce = "me", limits = "", guideLine = "", last = "", doing = "" }

local function Send(text)
    -- Grouped: an add-on message on the group channel (ns.Queue). Alone, from a click: a whisper to yourself, which the server runs
    -- as the command and never delivers (the same route as the main window's buttons).
    if IsInGroup and IsInGroup() and ns.Queue then
        ns.Queue(text)
        return
    end
    local me = UnitName("player")
    local send = SendChatMessage or (C_ChatInfo and C_ChatInfo.SendChatMessage)
    if not (me and send and pcall(send, text, "WHISPER", nil, me)) then
        print("|cff33ff99ForeverBots|r: type " .. text .. " in chat.")
    end
end

local function Command(text)
    Send(text)
    Send(".bot self status")
end

local frame, lines, buttons
local function Refresh()
    if not frame then return end
    local function color(v) return (v == "on" or v == "yes") and "|cff40ff40" .. v .. "|r" or "|cffff6060" .. tostring(v) .. "|r" end
    lines[1]:SetText("Self-bot: " .. color(state.attached) .. "   Questing: " .. color(state.questing) .. "   Guide: " .. color(state.guide))
    lines[2]:SetText(state.limits ~= "" and state.limits ~= "none" and ("Limits: " .. state.limits) or "Limits: none")
    lines[3]:SetText(state.guideLine ~= "" and state.guideLine or " ")
    lines[4]:SetText(state.doing ~= "" and state.doing or "Doing: -")
    lines[5]:SetText(state.last ~= "" and state.last or " ")
    buttons.announce:SetText(state.announce == "off" and "Say: off" or state.announce == "party" and "Say: party" or "Say: me")
    local going = state.attached == "yes" and (state.questing == "on" or state.guide == "on")
    buttons.go:SetText(going and "|cff40ff40GO|r" or "GO")
    buttons.stop:SetText((state.attached == "yes" and not going) and "|cffffd100Stop|r" or "Stop")
end

local function Build()
    if frame then return end
    frame = CreateFrame("Frame", "ForeverBotsSelfPanel", UIParent, BackdropTemplateMixin and "BackdropTemplate" or nil)
    frame:SetSize(380, 190)
    frame:SetPoint("CENTER", 0, 180)
    frame:SetMovable(true)
    frame:EnableMouse(true)
    frame:RegisterForDrag("LeftButton")
    frame:SetScript("OnDragStart", frame.StartMoving)
    frame:SetScript("OnDragStop", frame.StopMovingOrSizing)
    frame:SetClampedToScreen(true)
    if frame.SetBackdrop then
        frame:SetBackdrop({ bgFile = "Interface\\DialogFrame\\UI-DialogBox-Background", edgeFile = "Interface\\Tooltips\\UI-Tooltip-Border",
                            tile = true, tileSize = 16, edgeSize = 14, insets = { left = 3, right = 3, top = 3, bottom = 3 } })
    end
    local title = frame:CreateFontString(nil, "OVERLAY", "GameFontNormal")
    title:SetPoint("TOPLEFT", 10, -8)
    title:SetText("ForeverBots - Self-bot")
    local close = CreateFrame("Button", nil, frame, "UIPanelCloseButton")
    close:SetPoint("TOPRIGHT", 0, 0)
    lines = {}
    for i = 1, 5 do
        local fs = frame:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
        fs:SetPoint("TOPLEFT", 10, -12 - i * 15)
        fs:SetWidth(360)
        fs:SetJustifyH("LEFT")
        fs:SetWordWrap(false)
        lines[i] = fs
    end
    buttons = {}
    local function button(key, label, x, onClick)
        local b = CreateFrame("Button", nil, frame, "UIPanelButtonTemplate")
        b:SetSize(86, 22)
        b:SetPoint("BOTTOMLEFT", x, 10)
        b:SetText(label)
        b:SetScript("OnClick", onClick)
        buttons[key] = b
    end
    button("go", "GO", 8, function() Command(".bot self go") end)
    button("stop", "Stop", 98, function() Command(".bot self stop") end)
    button("off", "Off", 188, function() Command(".bot self off") end)
    button("status", "Refresh", 278, function() Send(".bot self status") end)
    local b = CreateFrame("Button", nil, frame, "UIPanelButtonTemplate")
    b:SetSize(86, 22)
    b:SetPoint("BOTTOMLEFT", 8, 36)
    b:SetText("Say: me")
    b:SetScript("OnClick", function()
        local nextMode = state.announce == "me" and "party" or state.announce == "party" and "off" or "me"
        Command(".bot self announce " .. nextMode)
    end)
    buttons.announce = b
    frame:Hide()
end

function Self.Toggle()
    Build()
    if frame:IsShown() then frame:Hide() return end
    frame:Show()
    Refresh()
    Send(".bot self status")
end

-- The server's "Self-bot ..." system lines.
local events = CreateFrame("Frame")
events:RegisterEvent("CHAT_MSG_SYSTEM")
events:SetScript("OnEvent", function(_, _, msg)
    -- The client hands some system lines over as secret values (battlegrounds); they cannot be parsed.
    if type(msg) ~= "string" or (issecretvalue and issecretvalue(msg)) or not msg:find("^Self%-bot") then return end
    local attached, questing, guide, announce, limits = msg:match("^Self%-bot questing: attached=(%a+) questing=(%a+) guide=(%a+) announce=(%a+) limits=(.*)$")
    if attached then
        state.attached, state.questing, state.guide, state.announce, state.limits = attached, questing, guide, announce, limits
        if guide ~= "on" then state.guideLine = "" end
    elseif msg:find("^Self%-bot doing: ") then
        state.doing = msg:gsub("^Self%-bot doing: ", "Doing: ")
    elseif msg:find("^Self%-bot announce: ") then
        local m = msg:match("^Self%-bot announce: (.-)%.$") or ""
        state.announce = m == "OFF" and "off" or m == "in party chat" and "party" or "me"
    elseif msg:find("^Self%-bot guide: ") then
        state.guideLine = msg:gsub("^Self%-bot guide: ", "Guide: ")
    elseif msg:find("^Self%-bot session: ") then
        state.last = msg:gsub("^Self%-bot session: ", "Last session: ")
        state.attached, state.questing, state.guide, state.limits, state.guideLine, state.doing = "no", "off", "off", "", "", ""
    elseif msg:find("^Self%-bot: questing stopped") then
        state.questing, state.limits = "off", ""
        state.last = msg:gsub("^Self%-bot: ", "")
        if frame and not frame:IsShown() then frame:Show() end
    elseif msg:find("^Self%-bot: ON") or msg:find("^Self%-bot ON") then
        state.attached, state.questing = "yes", "off"
    elseif msg:find("^Self%-bot: OFF") then
        state.attached, state.questing = "no", "off"
    elseif msg:find("^Self%-bot GO: ") then
        state.attached = "yes"
        if msg:find("Polestar guide") and not msg:find("no Polestar") then state.guide = "on" else state.questing = "on" end
    elseif msg:find("^Self%-bot: holding") then
        state.questing, state.guide = "off", "off"
    elseif msg:find("^Self%-bot questing: ON") then
        state.questing = "on"
    elseif msg:find("^Self%-bot questing: OFF") then
        state.questing = "off"
    end
    Refresh()
end)

SLASH_FOREVERBOTSSELF1 = "/fbself"
SlashCmdList.FOREVERBOTSSELF = function() Self.Toggle() end
