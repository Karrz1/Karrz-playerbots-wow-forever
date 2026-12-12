-- ForeverGM Panel — page "Events": find world events (festivals, Darkmoon Faire ...) and start or stop them.
-- The server can't list every event at once: .lookup event needs a search text, .event activelist only shows
-- the running ones. Commands go out as chat, which WoW only allows on a real click, so the status shown after
-- Start / Stop is the panel's own note until you click "Show Active Events" again.

local ADDON, ns = ...
local C = ns.C
local T = function(s) return ns.T(s) end
local I = "Interface\\Icons\\"
local EVENT_ICON = I .. "INV_Misc_Ticket_Tarot_Madness"

-- quick picks: key = label in the panel (translated in Locales\Events.lua), query = search text sent to the
-- server. Event names in the server database are English, so the query stays English in every language.
local QUICK = {
    -- recurring all year: first
    { key = "Darkmoon Faire",                     query = "Darkmoon" },
    { key = "Stranglethorn Fishing Extravaganza", query = "Fishing" },
    -- then the festivals in calendar order
    { key = "Lunar Festival",                     query = "Lunar" },
    { key = "Love is in the Air",                 query = "Love is" },
    { key = "Noblegarden",                        query = "Noblegarden" },
    { key = "Children's Week",                    query = "Children" },
    { key = "Midsummer Fire Festival",            query = "Midsummer" },
    { key = "Fireworks Spectacular",              query = "Fireworks" },
    { key = "Harvest Festival",                   query = "Harvest" },
    { key = "Brewfest",                           query = "Brewfest" },
    { key = "Hallow's End",                       query = "Hallow" },
    { key = "Feast of Winter Veil",               query = "Winter Veil" },
}

ns.AddPage({
    key = "events", icon = EVENT_ICON, label = "Events",
    tip = "Find world events and start or stop them for the whole server.",
    build = function(f)
        local LEFT_W = 318
        local source = "event"            -- which result list is shown: "event" (search) or "activeevent"
        local selected, quickSel = nil, 0
        local noted = {}                  -- id -> true / false: running state after Start / Stop in this session
        local RefreshList, ShowDetails

        local box = ns.Input(f, LEFT_W - 92, 26, "Event, e.g. Darkmoon")
        box:SetPoint("TOPLEFT", 0, 0)
        local go = ns.Button(f, 86, 26, "Search", "primary")
        go:SetPoint("LEFT", box, "RIGHT", 6, 0)

        local quickItems = { { value = 0, key = "Quick pick: festival ..." } }
        for i, q in ipairs(QUICK) do quickItems[#quickItems + 1] = { value = i, key = q.key } end
        local quickDD = ns.Dropdown(f, LEFT_W, 24, quickItems, function() return quickSel end, function(v)
            quickSel = v
            local q = QUICK[v]
            if not q then return end
            box:SetText(q.query)
            source = "event"
            ns.Lookup("event", q.query)
            RefreshList()
        end)
        quickDD:SetPoint("TOPLEFT", 0, -32)
        quickDD.tipTitle, quickDD.tipText = "Quick pick", "Searches the server for a well-known festival."
        quickDD:SetShown(#QUICK > 0)

        local activeBtn = ns.Button(f, LEFT_W, 26, "Show Active Events", "normal", I .. "Spell_Holy_SurgeOfLight")
        activeBtn:SetPoint("TOPLEFT", 0, -62)
        activeBtn.tipTitle, activeBtn.tipText, activeBtn.tipCmd = "Show Active Events", "Lists the events running right now.", ".event activelist"

        local list = ns.List(f, LEFT_W, ns.PAGE_H - 118, {
            rowH = 32,
            empty = function()
                local st = ns.LookupState(source).state
                if st == "searching" then return T("Searching ...") end
                if st == "empty" then
                    return T(source == "activeevent" and "No event is running right now." or "Nothing found.")
                end
                return T("Search an event by name or pick a festival.")
            end,
            onSelect = function(item)
                selected = item.rec
                ShowDetails()
            end,
        })
        list:SetPoint("TOPLEFT", 0, -96)
        local status = ns.Text(f, 10, C.muted)
        status:SetPoint("TOPLEFT", list, "BOTTOMLEFT", 2, -5)
        status:SetWidth(LEFT_W - 4)

        -- right card ---------------------------------------------------------------------------------
        local rightW = ns.PAGE_W - LEFT_W - 12
        local card = ns.Card(f, rightW, ns.PAGE_H)
        card:SetPoint("TOPLEFT", LEFT_W + 12, 0)
        local iconFrame = ns.Card(card, 72, 72)
        iconFrame:SetPoint("TOPLEFT", 12, -12)
        local icon = iconFrame:CreateTexture(nil, "ARTWORK")
        icon:SetPoint("CENTER")
        icon:SetSize(60, 60)
        ns.SetIcon(icon, EVENT_ICON)
        local name = ns.Text(card, 16, C.text)
        name:SetPoint("TOPLEFT", iconFrame, "TOPRIGHT", 12, -8)
        name:SetWidth(rightW - 122)
        local sub = ns.Text(card, 11, C.muted)
        sub:SetPoint("TOPLEFT", name, "BOTTOMLEFT", 0, -8)
        sub:SetWidth(rightW - 122)
        local state = ns.Text(card, 11, C.muted)
        state:SetPoint("TOPLEFT", sub, "BOTTOMLEFT", 0, -6)
        state:SetWidth(rightW - 122)
        local note = ns.Text(card, 10, C.muted, "Event names come from the server database. Starting an event spawns its creatures and objects for every player; stopping it removes them again.")
        note:SetPoint("TOPLEFT", 14, -104)
        note:SetWidth(rightW - 28)
        note:SetWordWrap(true)
        note:SetHeight(72)
        local sep = ns.Tex(card, "ARTWORK", C.border)
        sep:SetHeight(1)
        sep:SetPoint("TOPLEFT", 12, -190)
        sep:SetPoint("TOPRIGHT", -12, -190)

        local startBtn = ns.Button(card, rightW - 28, 34, "Start Event", "primary", I .. "Spell_Holy_SurgeOfLight")
        startBtn:SetPoint("TOPLEFT", 14, -210)
        startBtn.tipTitle, startBtn.tipText = "Start Event", "Starts the event for the whole server. You confirm it first."
        startBtn.tipCmd = function() return selected and (".event start " .. selected.id) or ".event start <id>" end
        local stopBtn = ns.Button(card, rightW - 28, 34, "Stop Event", "danger", I .. "Spell_Shadow_SacrificialShield")
        stopBtn:SetPoint("TOPLEFT", startBtn, "BOTTOMLEFT", 0, -10)
        stopBtn.tipTitle, stopBtn.tipText = "Stop Event", "Stops the event for the whole server. You confirm it first."
        stopBtn.tipCmd = function() return selected and (".event stop " .. selected.id) or ".event stop <id>" end
        local infoBtn = ns.Button(card, rightW - 28, 30, "Show Details in Chat", "normal", I .. "INV_Misc_Note_06")
        infoBtn:SetPoint("TOPLEFT", stopBtn, "BOTTOMLEFT", 0, -10)
        infoBtn.tipTitle, infoBtn.tipText = "Show Details in Chat", "Start time, length and next start of the event (answer in chat)."
        infoBtn.tipCmd = function() return selected and (".event info " .. selected.id) or ".event info <id>" end
        local hint = ns.Text(card, 10, C.muted, "Start and Stop change the world for every player. The panel can't check the status on its own: click Show Active Events to see what is really running.")
        hint:SetPoint("TOPLEFT", infoBtn, "BOTTOMLEFT", 2, -10)
        hint:SetWidth(rightW - 32)
        hint:SetWordWrap(true)

        -- true = running, false = not running, nil = unknown
        local function IsRunning(rec)
            if noted[rec.id] ~= nil then return noted[rec.id] end
            if source == "activeevent" then return true end
            return rec.active
        end

        local function StateText(running)
            if running == true then return T("Running"), C.green end
            if running == false then return T("Not running"), C.muted end
            return T("Status unknown"), C.muted
        end

        ShowDetails = function()
            if not selected then
                ns.SetIcon(icon, EVENT_ICON)
                name:SetText(T("Choose an event from the list."))
                sub:SetText("")
                state:SetText("")
            else
                name:SetText(selected.name)
                sub:SetText(T("Event #%s"):format(selected.id))
                local text, color = StateText(IsRunning(selected))
                state:SetText(text)
                state:SetTextColor(color[1], color[2], color[3])
            end
            local running = selected and IsRunning(selected)
            startBtn:SetDisabled(not selected or running == true)
            stopBtn:SetDisabled(not selected or running == false)
            infoBtn:SetDisabled(not selected)
        end

        RefreshList = function()
            local st = ns.LookupState(source)
            local items = {}
            for _, rec in ipairs(st.results) do
                local text = StateText(IsRunning(rec))
                items[#items + 1] = { key = rec.id, rec = rec, icon = EVENT_ICON, title = rec.name,
                    sub = text, right = "#" .. rec.id, color = IsRunning(rec) and C.green or C.text }
            end
            list:SetItems(items, true)
            if st.state == "searching" then
                ns.SetLabel(status, "Searching ... %d so far", #items)
            elseif source == "activeevent" then
                ns.SetLabel(status, "%d events running.", #items)
            elseif st.state == "done" then
                ns.SetLabel(status, "%d events found.", #items)
            else
                ns.SetLabel(status, "The server shows at most its lookup limit per search.")
            end
            ShowDetails()
        end

        local function Act(start)
            if not selected then return end
            local rec = selected
            ns.Run((start and ".event start " or ".event stop ") .. rec.id, {
                danger = true, icon = EVENT_ICON,
                title = T(start and "Start this event?" or "Stop this event?"),
                text = rec.name,
                after = function()
                    noted[rec.id] = start and true or false
                    RefreshList()
                end,
            })
        end
        startBtn.onClick = function() Act(true) end
        stopBtn.onClick = function() Act(false) end
        infoBtn.onClick = function() if selected then ns.Run(".event info " .. selected.id) end end

        local function Search()
            box:ClearFocus()
            source, selected = "event", nil
            if ns.Lookup("event", box:Value()) then RefreshList() end
        end
        box.onEnter = Search
        go.onClick = Search
        activeBtn.onClick = function()
            source, selected = "activeevent", nil
            ns.Lookup("activeevent")
            RefreshList()
        end

        ns.On("LOOKUP", function(kind)
            if kind ~= source then return end
            -- the active list is the server's own answer: it replaces the notes taken after Start / Stop
            if kind == "activeevent" and ns.LookupState(kind).state ~= "searching" then wipe(noted) end
            RefreshList()
        end)
        ns.On("LANG", function()
            quickDD:Refresh()
            RefreshList()
        end)

        RefreshList()
    end,
})
