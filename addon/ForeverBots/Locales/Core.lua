-- WoW Forever Bots 1.0.0 Remastered: language registry. Loaded first; every Locales\<code>.lua adds its table to
-- ForeverBotsLocales, and Select.lua (loaded last) picks the one in use.
ForeverBotsLocales = ForeverBotsLocales or {}

-- Every language the game client supports. "native" is the name in that language, "label" the Latin-script text used on the
-- button (a client font that lacks Cyrillic, Korean or Chinese glyphs would draw boxes), "font" the client font that has them.
ForeverBotsLanguages = {
    { code = "enUS", native = "English",             label = "English" },
    { code = "deDE", native = "Deutsch",             label = "Deutsch" },
    { code = "frFR", native = "Français",            label = "Français" },
    { code = "esES", native = "Español (España)",    label = "Español (EU)" },
    { code = "esMX", native = "Español (Latinoamérica)", label = "Español (LA)" },
    { code = "itIT", native = "Italiano",            label = "Italiano" },
    { code = "ptBR", native = "Português (Brasil)",  label = "Português (BR)" },
    { code = "ruRU", native = "Русский",             label = "Russian",    font = "Fonts\\FRIZQT___CYR.TTF" },
    { code = "koKR", native = "한국어",               label = "Korean",     font = "Fonts\\2002.TTF" },
    { code = "zhCN", native = "简体中文",             label = "Chinese (S)", font = "Fonts\\ARKai_T.TTF" },
    { code = "zhTW", native = "繁體中文",             label = "Chinese (T)", font = "Fonts\\bLEI00D.TTF" },
}

-- The game's own locale mapped onto one of the codes above.
function ForeverBotsClientLocale()
    local l = GetLocale and GetLocale() or "enUS"
    if l == "enGB" then return "enUS" end
    if l == "ptPT" then return "ptBR" end
    return l
end
