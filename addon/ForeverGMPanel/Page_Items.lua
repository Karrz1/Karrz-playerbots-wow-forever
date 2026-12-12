-- ForeverGM Panel — page "Items": search (server), favourites, recently given; live preview (armour and weapons are
-- tried on your character), give to you / your target / a player, or send by mail.

local ADDON, ns = ...
local C = ns.C
local T = function(s) return ns.T(s) end
local I = "Interface\\Icons\\"

local QUALITY_NAMES = { [0] = "Poor", "Common", "Uncommon", "Rare", "Epic", "Legendary", "Artifact", "Heirloom" }

local function QualityHex(q)
    local c = ns.QUALITY[q or 1] or ns.QUALITY[1]
    return ("%02x%02x%02x"):format(c[1] * 255, c[2] * 255, c[3] * 255)
end

ns.AddPage({
    key = "items", icon = I .. "INV_Misc_Bag_08", label = "Items",
    tip = "Find any item of the server, see it on your character and give it out.",
    build = function(f)
        local LW = 392
        local sel                       -- { id, name }
        local detail = {}

        local qualityMin = ns.DB.itemQuality or 0
        local itemCategory = "all"
        local br
        br = ns.Browser(f, {
            kind = "item", favKey = "favItems", x = 0, y = 0, w = LW, h = ns.PAGE_H,
            placeholder = "Item name or ID — Shift+click an item to insert it",
            tabs = {
                { key = "search", label = "Search", icon = I .. "INV_Misc_Spyglass_02" },
                { key = "fav", label = "Favourites", icon = I .. "INV_Jewelry_Talisman_04",
                  empty = "No favourites yet. Select an item and click the star." },
                { key = "recent", label = "Recently Given", icon = I .. "INV_Misc_Note_01",
                  empty = "Items you give out appear here." },
            },
            extra = function() return ns.DB.recentItems end,
            toItem = function(rec)
                local info = ns.ItemInfo(rec.id)
                if not info then return nil end
                if not info.name then ns.RequestItem(rec.id) end
                local name = info.name or rec.name or ("#" .. rec.id)
                local sub = "ID " .. rec.id
                if info.ilvl and info.ilvl > 0 then sub = sub .. "  ·  " .. T("item level") .. " " .. info.ilvl end
                if info.reqLevel and info.reqLevel > 1 then sub = sub .. "  ·  " .. T("requires level") .. " " .. info.reqLevel end
                if info.subType and info.subType ~= "" then sub = sub .. "  ·  " .. info.subType end
                return { key = rec.id, icon = info.icon, title = name, color = ns.QUALITY[info.quality or 1],
                         sub = sub, quality = info.quality, classID = info.classID, subClassID = info.subClassID,
                         right = ns.IsFav("favItems", rec.id) and "|cffffd100*|r" or nil }
            end,
            filter = function(it)
                if it.quality ~= nil and it.quality < qualityMin then return false end
                if itemCategory == "armor" then return it.classID == 4 end
                if itemCategory == "weapons" then return it.classID == 2 end
                if itemCategory == "mounts" then return it.classID == 15 and it.subClassID == 5 end
                return true
            end,
            onSelect = function(rec, item, right)
                if right and IsShiftKeyDown() then
                    local info = ns.ItemInfo(rec.id)
                    if info and info.link and ChatEdit_InsertLink then ChatEdit_InsertLink(info.link) end
                    return
                end
                sel = { id = rec.id, name = item.title }
                detail.Show()
            end,
            onEnter = function(row, item)
                GameTooltip:SetOwner(row, "ANCHOR_RIGHT")
                if not pcall(GameTooltip.SetItemByID, GameTooltip, tonumber(item.rec.id)) then
                    GameTooltip:SetText(item.title)
                end
                GameTooltip:AddLine(" ")
                GameTooltip:AddLine(T("Click: preview and give"), 0.62, 0.83, 1)
                GameTooltip:Show()
            end,
        })
        -- quality filter under the list, next to the status line
        local qItems = {}
        for q = 0, 5 do qItems[#qItems + 1] = { value = q, key = q == 0 and "All qualities" or (QUALITY_NAMES[q] .. " +"), color = ns.QUALITY[q] } end
        local qdd = ns.Dropdown(f, 130, 20, qItems, function() return qualityMin end,
            function(v) qualityMin = v; ns.DB.itemQuality = v; br:Refresh() end)
        qdd:SetPoint("TOPRIGHT", br.list, "BOTTOMRIGHT", 0, -2)
        qdd.tipTitle, qdd.tipText = "Quality", "Shows only items of this quality or better."
        local categoryItems = {
            { value = "all", key = "All item types" },
            { value = "armor", key = "Armor" },
            { value = "weapons", key = "Weapons" },
            { value = "mounts", key = "Mounts" },
        }
        local categoryDD = ns.Dropdown(f, 126, 20, categoryItems, function() return itemCategory end,
            function(v) itemCategory = v; br:Refresh() end)
        categoryDD:SetPoint("RIGHT", qdd, "LEFT", -6, 0)
        categoryDD.tipTitle, categoryDD.tipText = "Item type", "Filters by the item class reported by the game client."
        br.status:SetWidth(LW - 270)

        -- detail -------------------------------------------------------------------------------------
        local X, W = LW + 12, ns.PAGE_W - LW - 12           -- 296
        local card = ns.Card(f, W, ns.PAGE_H)
        card:SetPoint("TOPLEFT", X, 0)
        local model = ns.ModelView(card, W - 16, 220)
        model:SetPoint("TOP", 0, -8)
        model:SetScript("OnEnter", function(self)
            if sel then
                GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
                pcall(GameTooltip.SetItemByID, GameTooltip, tonumber(sel.id))
                GameTooltip:Show()
            end
        end)
        model:SetScript("OnLeave", ns.HideTip)
        local undress = ns.Button(card, 92, 20, "Undress", "normal")
        undress:SetPoint("TOPRIGHT", model, "TOPRIGHT", -6, -6)
        undress.tipTitle, undress.tipText = "Undress", "Shows the item on your bare character (your gear is not touched)."
        undress.onClick = function()
            model.undress = not model.undress
            undress:SetActive(model.undress)
            if sel then model:ShowItem(sel.id) end
        end

        local nameFS = ns.Text(card, 14, C.text)
        nameFS:SetPoint("TOPLEFT", model, "BOTTOMLEFT", 2, -10)
        nameFS:SetWidth(W - 50)
        if nameFS.SetWordWrap then nameFS:SetWordWrap(false) end
        local star = ns.IconButton(card, 22, I .. "INV_Jewelry_Talisman_04", "Favourite", "Adds the item to your favourites or removes it.")
        star:SetPoint("TOPRIGHT", model, "BOTTOMRIGHT", 0, -6)
        local infoFS = ns.Text(card, 11, C.muted)
        infoFS:SetPoint("TOPLEFT", nameFS, "BOTTOMLEFT", 0, -4)
        infoFS:SetWidth(W - 20)

        local y = -300
        local cntLbl = ns.Text(card, 11, C.text, "Count")
        cntLbl:SetPoint("TOPLEFT", 10, y - 5)
        local count = ns.Stepper(card, 110, 24, 1, 1000, 1)
        count:SetPoint("TOPLEFT", 90, y)
        local stack = ns.Button(card, 72, 24, "Stack", "normal")
        stack:SetPoint("LEFT", count, "RIGHT", 6, 0)
        stack.tipTitle, stack.tipText = "Stack", "Sets the count to one full stack of this item."
        stack.onClick = function()
            if not sel then return end
            local get = (C_Item and C_Item.GetItemMaxStackSizeByID) or nil
            local n = get and get(tonumber(sel.id)) or select(8, ((C_Item and C_Item.GetItemInfo) or GetItemInfo)(tonumber(sel.id)))
            count:Set(tonumber(n) or 1)
        end
        y = y - 32

        local recipient = "me"
        local RECIP = { { value = "me", key = "Me" }, { value = "target", key = "My target" }, { value = "name", key = "Player name" } }
        local toLbl = ns.Text(card, 11, C.text, "Give to")
        toLbl:SetPoint("TOPLEFT", 10, y - 5)
        local who = ns.Input(card, 0, 24, "Name")
        local dd = ns.Dropdown(card, 110, 24, RECIP, function() return recipient end, function(v)
            recipient = v
            who:SetShown(v == "name")
        end)
        dd:SetPoint("TOPLEFT", 90, y)
        who:SetPoint("LEFT", dd, "RIGHT", 6, 0)
        who:SetWidth(W - 90 - 110 - 6 - 10)
        who:Hide()
        y = y - 34

        -- target of the command: "to Name" or the selected player
        local function ToName(quiet)
            if recipient == "me" then return UnitName("player") end
            if recipient == "name" then
                local n = ns.CleanName(who:GetText())
                if n == "" then if not quiet then ns.PrintT("Type the player's name first.") end; return nil end
                return n
            end
            local t = ns.TargetName()
            if not t then if not quiet then ns.PrintT("Target a player first.") end; return nil end
            return t
        end
        local function GiveCmd(quiet)
            if not sel then return nil end
            local n = ToName(quiet)
            if not n then return nil end
            return ".additem to " .. n .. " " .. sel.id .. " " .. count:Get()
        end
        local function MailCmd(quiet)
            if not sel then return nil end
            local n = ToName(quiet)
            if not n then return nil end
            local subj = T("A gift from the Game Master"):gsub('"', "'")
            return '.send items ' .. n .. ' "' .. subj .. '" "' .. subj .. '" ' .. sel.id .. ":" .. count:Get()
        end
        local function Remember()
            ns.PushList("recentItems", { id = sel.id, name = sel.name }, 30, function(a, b) return a.id == b.id end)
        end

        local give = ns.Button(card, W - 20, 30, "Give Item", "primary", I .. "INV_Misc_Gift_02")
        give:SetPoint("TOPLEFT", 10, y)
        give.tipTitle, give.tipText = "Give Item", "Puts the item into the bags of the chosen player (they must be online)."
        give.tipCmd = function() return GiveCmd(true) end
        give.onClick = function() local c = GiveCmd(); if c and ns.Run(c) == true then Remember() end end
        y = y - 36
        local hw = math.floor((W - 26) / 2)
        local mail = ns.Button(card, hw, 26, "Send by Mail", "normal", I .. "INV_Letter_15")
        mail:SetPoint("TOPLEFT", 10, y)
        mail.tipTitle, mail.tipText = "Send by Mail", "Sends the item by mail — works for players who are offline too."
        mail.tipCmd = function() return MailCmd(true) end
        mail.onClick = function() local c = MailCmd(); if c and ns.Run(c) == true then Remember() end end
        local where = ns.Button(card, hw, 26, "Who Has It?", "normal", I .. "INV_Misc_Spyglass_02")
        where:SetPoint("LEFT", mail, "RIGHT", 6, 0)
        where.tipTitle, where.tipText = "Who Has It?", "Lists where this item exists: bags, banks, mail, auction house (answer in chat)."
        where.tipCmd = function() return sel and (".list item " .. sel.id) end
        where.onClick = function() if sel then ns.Run(".list item " .. sel.id) end end

        local buttons = { give, mail, where, stack, star }
        function detail.Show()
            local on = sel ~= nil
            for _, b in ipairs(buttons) do if b.SetDisabled then b:SetDisabled(not on) end end
            star:SetAlpha(on and 1 or 0.4)
            if not sel then
                model:Clear("Choose an item on the left.")
                nameFS:SetText("")
                infoFS:SetText("")
                return
            end
            local info = ns.ItemInfo(sel.id) or {}
            if not info.name then ns.RequestItem(sel.id) end
            model:ShowItem(sel.id)
            nameFS:SetText("|cff" .. QualityHex(info.quality) .. (info.name or sel.name or ("#" .. sel.id)) .. "|r")
            local lines = { "ID " .. sel.id }
            if info.typeName then lines[#lines + 1] = info.typeName .. (info.subType and info.subType ~= info.typeName and (" / " .. info.subType) or "") end
            if info.ilvl and info.ilvl > 0 then lines[#lines + 1] = T("item level") .. " " .. info.ilvl end
            if info.reqLevel and info.reqLevel > 1 then lines[#lines + 1] = T("requires level") .. " " .. info.reqLevel end
            infoFS:SetText(table.concat(lines, "  ·  "))
            star.icon:SetDesaturated(not ns.IsFav("favItems", sel.id))
        end
        star.onClick = function()
            if not sel then return end
            ns.ToggleFav("favItems", sel.id, sel.name)
            detail.Show()
            br:Refresh(true)
        end

        -- item data arrives later for items the client has not seen yet
        ns.On("ITEMINFO", function()
            if not f:IsVisible() then return end
            if f.pendingRefresh then return end
            f.pendingRefresh = true
            C_Timer.After(0.2, function()
                f.pendingRefresh = false
                br:Refresh(true)
                if sel then
                    local info = ns.ItemInfo(sel.id)
                    if info and info.name then sel.name = info.name end
                    detail.Show()
                end
            end)
        end)
        ns.On("LANG", function() detail.Show() end)

        -- Shift+click an item (bags, chat, character) while the search field has the focus: the ID goes in
        local function OnLink(link)
            if type(link) ~= "string" or not br.box:HasFocus() then return end
            local id = link:match("item:(%d+)")
            if id then br.box:SetText(id); br.box.onEnter(br.box) end
        end
        if type(ChatEdit_InsertLink) == "function" then pcall(hooksecurefunc, "ChatEdit_InsertLink", OnLink) end
        if type(HandleModifiedItemClick) == "function" then
            pcall(hooksecurefunc, "HandleModifiedItemClick", function(link) if IsShiftKeyDown() then OnLink(link) end end)
        end

        br:Refresh()
        detail.Show()
    end,
})
