-- ForeverGM Panel — the search browser used by the Items, Creatures and Objects pages:
-- tabs (search / favourites / a third list), search field, result list with icons, status line.
-- The search asks the server (.lookup ...), so it always matches the server's own database, custom content included.
-- A number typed into the field is taken as an ID at once.

local ADDON, ns = ...
local C = ns.C
local T = function(s) return ns.T(s) end

-- cfg: kind ("item" | "creature" | "object"), favKey, placeholder, tabs = { { key, label } x3 },
--      x, y, w, h, toItem(rec, tabKey) -> list item, extra(tabKey) -> list of records (non-search tabs),
--      onSelect(rec, item, right), onTab(tabKey) (optional), filter(item) (optional), headerRight (optional frame)
function ns.Browser(parent, cfg)
    local br = { tab = cfg.tabs[1].key, cfg = cfg }
    local x, y, w, h = cfg.x, cfg.y, cfg.w, cfg.h

    -- tabs
    local tabW = math.floor((w - 2 * 4) / 3)
    br.tabButtons = {}
    for i, t in ipairs(cfg.tabs) do
        local b = ns.Button(parent, tabW, 24, t.label, "normal", t.icon, C.gold)
        b:SetPoint("TOPLEFT", parent, "TOPLEFT", x + (i - 1) * (tabW + 4), y)
        b.onClick = function() br:SetTab(t.key) end
        b.tipTitle, b.tipText = t.label, t.tip
        b.key = t.key
        br.tabButtons[i] = b
    end

    -- search row
    local sy = y - 32
    local box = ns.Input(parent, w - 92, 26, cfg.placeholder)
    box:SetPoint("TOPLEFT", parent, "TOPLEFT", x, sy)
    local go = ns.Button(parent, 86, 26, "Search", "primary")
    go:SetPoint("LEFT", box, "RIGHT", 6, 0)
    go.tipTitle, go.tipText = "Search", "Asks the server for every match (a number is taken as an ID). Enter in the field does the same."
    br.box = box

    -- list + status
    local ly = sy - 34
    local listH = h - (y - ly) - 20
    br.list = ns.List(parent, w, listH, {
        rowH = 36,
        empty = function() return br:EmptyText() end,
        onSelect = function(item, right) if cfg.onSelect then cfg.onSelect(item.rec, item, right) end end,
        onEnter = function(row, item) if cfg.onEnter then cfg.onEnter(row, item) end end,
    })
    br.list:SetPoint("TOPLEFT", parent, "TOPLEFT", x, ly)
    br.status = ns.Text(parent, 10, C.muted)
    br.status:SetPoint("TOPLEFT", br.list, "BOTTOMLEFT", 2, -5)
    br.status:SetWidth(w - 4)
    if br.status.SetWordWrap then br.status:SetWordWrap(false) end

    function br:EmptyText()
        if self.tab ~= "search" then
            local t
            for _, d in ipairs(cfg.tabs) do if d.key == self.tab then t = d end end
            return t and t.empty and T(t.empty) or ""
        end
        local st = ns.LookupState(cfg.kind)
        if st.state == "searching" then return T("Searching ...") end
        if st.state == "empty" then return T("Nothing found. Try a shorter part of the name.") end
        return T("Type a name or an ID and press Enter.")
    end

    function br:Records()
        if self.tab == "search" then return ns.LookupState(cfg.kind).results end
        if self.tab == "fav" then return ns.DB[cfg.favKey] end
        return cfg.extra and cfg.extra(self.tab) or {}
    end

    function br:Refresh(keepScroll)
        local items = {}
        for _, rec in ipairs(self:Records()) do
            local it = cfg.toItem(rec, self.tab)
            if it and (not cfg.filter or cfg.filter(it)) then
                it.rec = rec
                items[#items + 1] = it
            end
        end
        self.list:SetItems(items, keepScroll)
        for _, b in ipairs(self.tabButtons) do b:SetActive(b.key == self.tab) end
        local st = ns.LookupState(cfg.kind)
        if self.tab == "search" then
            if st.state == "searching" then
                ns.SetLabel(self.status, "Searching ... %d so far", #st.results)
            elseif st.state == "done" then
                ns.SetLabel(self.status, "%d results. Mouse wheel scrolls, Shift + wheel a whole page.", #items)
            else
                ns.SetLabel(self.status, "The search runs on the server: custom content is found too.")
            end
        else
            ns.SetLabel(self.status, "%d entries.", #items)
        end
    end

    function br:SetTab(key)
        self.tab = key
        if cfg.onTab then cfg.onTab(key) end
        self:Refresh()
    end

    local function Search()
        local q = box:Value()
        box:ClearFocus()
        br.tab = "search"
        if q:match("^%d+$") then
            local st = ns.LookupState(cfg.kind)
            wipe(st.results); wipe(st.keys)
            ns.AddResult(cfg.kind, q, "#" .. q)
            st.state, st.query = "done", q
            br:Refresh()
            local first = br.list.items[1]
            if first then
                br.list.selected = first.key
                br.list:Refresh()
                if cfg.onSelect then cfg.onSelect(first.rec, first, false) end
            end
            return
        end
        ns.Lookup(cfg.kind, q)
        br:Refresh()
    end
    box.onEnter = Search
    go.onClick = Search

    ns.On("LOOKUP", function(kind) if kind == cfg.kind and br.tab == "search" then br:Refresh(true) end end)
    ns.On("LISTS", function(key) if key == cfg.favKey and br.tab == "fav" then br:Refresh(true) end end)
    ns.On("LANG", function() br:Refresh(true) end)
    return br
end

-- a small row of exclusive buttons (detail panes: "Preview" / "Targeted NPC" ...)
function ns.Segments(parent, x, y, w, h, defs, onChange)
    local seg = { buttons = {} }
    local n = #defs
    local bw = math.floor((w - (n - 1) * 4) / n)
    for i, d in ipairs(defs) do
        local b = ns.Button(parent, (i == n) and (w - (n - 1) * (bw + 4)) or bw, h, d.label, "normal", d.icon, d.color or C.gold)
        b:SetPoint("TOPLEFT", parent, "TOPLEFT", x + (i - 1) * (bw + 4), y)
        b.tipTitle, b.tipText, b.tipCmd = d.label, d.tip, d.cmd
        b.onClick = function() if onChange(d.key, d) ~= false then seg:Set(d.key) end end
        b.key = d.key
        seg.buttons[i] = b
    end
    function seg:Set(key)
        self.value = key
        for _, b in ipairs(self.buttons) do b:SetActive(b.key == key) end
    end
    return seg
end
