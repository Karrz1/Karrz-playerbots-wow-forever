-- WoW Forever Bots 1.0.0 Remastered: picks the language. ForeverBotsDB.lang is "auto" (the client's language, the default) or one
-- of the codes in ForeverBotsLanguages; the Languages tab sets it and reloads the interface.
local client = ForeverBotsClientLocale()
local want = ForeverBotsLangDB and ForeverBotsLangDB.lang   -- (ForeverBotsDB is not loaded yet at this point)
local active = client
if type(want) == "string" and want ~= "auto" then
    for _, lang in ipairs(ForeverBotsLanguages) do
        if lang.code == want then active = want break end
    end
end
ForeverBotsClientCode = client
ForeverBotsActiveCode = active
-- English has no table: ForeverBots.lua's L returns the English key itself for anything a table does not hold.
ForeverBotsLocale = ForeverBotsLocales[active] or {}
