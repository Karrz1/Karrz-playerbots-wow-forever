-- ForeverGM Panel — page "Console": any GM command, the history of what you sent, and your saved commands.

local ADDON, ns = ...
local C = ns.C
local T = function(s) return ns.T(s) end
local I = "Interface\\Icons\\"

ns.AddPage({
    key = "console", icon = I .. "INV_Misc_Note_01", label = "Console",
    tip = "Type any GM command; history and saved commands.",
    build = function(f)
        local W = ns.PAGE_W
        local h1 = ns.Heading(f, "COMMAND", C.gold, W)
        h1:SetPoint("TOPLEFT", 0, 0)
        local box = ns.Input(f, W - 2 * 96 - 12, 28, "Any GM command, e.g. .npc info — the dot is optional")
        box:SetPoint("TOPLEFT", 0, -22)
        local run = ns.Button(f, 96, 28, "Run", "primary")
        run:SetPoint("LEFT", box, "RIGHT", 6, 0)
        run.tipTitle, run.tipText = "Run", "Sends the command as if you typed it. Dangerous commands ask first. Enter does the same."
        local keep = ns.Button(f, 96, 28, "Save", "normal", I .. "INV_Jewelry_Talisman_04")
        keep:SetPoint("LEFT", run, "RIGHT", 6, 0)
        keep.tipTitle, keep.tipText = "Save", "Keeps the command in Saved Commands for later."
        local function Go()
            local c = box:Value()
            if c == "" then return end
            if ns.Run(c) then box:SetText("") end
        end
        run.onClick = Go
        box.onEnter = Go
        keep.onClick = function()
            local c = ns.Normalize(box:Value())
            if c == "" or c == "." then return end
            ns.PushList("savedCmds", c, 60)
        end
        local help = ns.Text(f, 10, C.muted, "Tip: .help <command> shows the server's own help, .commands lists everything your account may use.")
        help:SetPoint("TOPLEFT", 0, -56)
        help:SetWidth(W)

        local hw = math.floor((W - 12) / 2)
        local ly = -80
        local h2 = ns.Heading(f, "HISTORY", C.teal, hw)
        h2:SetPoint("TOPLEFT", 0, ly)
        local h3 = ns.Heading(f, "SAVED COMMANDS", C.violet, hw)
        h3:SetPoint("TOPLEFT", hw + 12, ly)
        local listH = ns.PAGE_H + ly - 22 - 22
        local hist = ns.List(f, hw, listH, {
            rowH = 24, icon = false, empty = "Nothing sent yet.",
            onSelect = function(it, right)
                if right then box:SetText(it.rec); box:SetFocus() else ns.Run(it.rec) end
            end,
            onEnter = function(row, it) ns.Tip(row, it.rec, T("Left click: send again. Right click: edit in the field.")) end,
        })
        hist:SetPoint("TOPLEFT", 0, ly - 22)
        local saved = ns.List(f, hw, listH, {
            rowH = 24, icon = false, empty = "Type a command above and click Save to keep it here.",
            onSelect = function(it, right)
                if right then
                    for i, c in ipairs(ns.DB.savedCmds) do if c == it.rec then table.remove(ns.DB.savedCmds, i) break end end
                    ns.Fire("LISTS", "savedCmds")
                else
                    ns.Run(it.rec)
                end
            end,
            onEnter = function(row, it) ns.Tip(row, it.rec, T("Left click: send. Right click: remove from the list.")) end,
        })
        saved:SetPoint("TOPLEFT", hw + 12, ly - 22)
        local clear = ns.Button(f, 120, 20, "Clear History", "normal")
        clear:SetPoint("TOPLEFT", hist, "BOTTOMLEFT", 0, -2)
        clear.onClick = function() wipe(ns.DB.history); ns.Fire("LISTS", "history") end

        local function Fill(list, src)
            local items = {}
            for i, c in ipairs(src) do items[#items + 1] = { key = i, title = "|cff" .. ns.HEX.info .. c .. "|r", rec = c } end
            list:SetItems(items, true)
        end
        local function Refresh() Fill(hist, ns.DB.history); Fill(saved, ns.DB.savedCmds) end
        ns.On("LISTS", function(key) if key == "history" or key == "savedCmds" then Refresh() end end)
        Refresh()
    end,
})
