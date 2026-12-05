// German bot surnames (deDE): what a German player puts after the name. Food and beer, Kleinbürger humour (Kehrwoche,
// Bausparvertrag), fairy tales, dwarven smith names and classic "-meier" puns. Not consumed: bots may share a surname.

#include "../BotLocaleNames.h"

namespace Playerbot::V2::Fleet::LocaleNames {

std::vector<Name> const& GermanSurnames()
{
    static std::vector<Name> const names = {
        // ---- food and drink -------------------------------------------------------------------------------------------
        { "Bierbauch", kAny }, { "Hopfenberg", kAny }, { "Bierfurt", kAny }, { "Schnitzelmeier", kAny }, { "Wurstbrot", kAny },
        { "Kartoffelpuffer", kAny }, { "Sauerkraut", kAny }, { "Leberkäs", kAny }, { "Weißwurst", kAny }, { "Currywurst", kAny },
        { "Spätzle", kAny }, { "Knödelkönig", kAny }, { "Apfelstrudel", kAny }, { "Pfefferkorn", kAny }, { "Salzstange", kAny },
        { "Brezelbäck", kAny }, { "Kuchenkrümel", kAny }, { "Kaffeeklatsch", kAny }, { "Dosenbier", kAny }, { "Feierabendbier", kAny },
        { "Schaumkrone", kAny }, { "Humpenstemmer", kAny }, { "Zapfhahn", kAny }, { "Malzbier", kAny }, { "Bratkartoffel", kAny },
        { "Senfgurke", kAny }, { "Mettbrötchen", kAny }, { "Zwiebelmett", kAny }, { "Rollmops", kAny }, { "Gulaschkanone", kAny },
        // ---- Kleinbürger and office -------------------------------------------------------------------------------------
        { "Kehrwoche", kAny }, { "Bausparvertrag", kAny }, { "Steuererklärung", kAny }, { "Dienstweg", kAny }, { "Formularheld", kAny },
        { "Stempelkissen", kAny }, { "Aktenordner", kAny }, { "Mülltrenner", kAny }, { "Pfandflasche", kAny }, { "Gartenzwerg", kAny },
        { "Schrebergarten", kAny }, { "Sockenschuss", kAny }, { "Gummistiefel", kAny }, { "Lederhose", kAny }, { "Sandalensocke", kAny },
        { "Stammtisch", kAny }, { "Kneipenkönig", kAny }, { "Mittagsschlaf", kAny }, { "Langschläfer", kAny }, { "Frühaufsteher", kAny },
        // ---- characters -------------------------------------------------------------------------------------------------
        { "Pechvogel", kAny }, { "Glückspilz", kAny }, { "Dickkopf", kAny }, { "Sturkopf", kAny }, { "Hitzkopf", kAny },
        { "Querkopf", kAny }, { "Schlaumeier", kAny }, { "Besserwisser", kAny }, { "Neunmalklug", kAny }, { "Tausendsassa", kAny },
        { "Hansdampf", kAny }, { "Wirbelwind", kAny }, { "Donnerwetter", kAny }, { "Hasenfuß", kAny }, { "Angsthase", kAny },
        { "Plattfuß", kAny }, { "Zahnlücke", kAny }, { "Wackelzahn", kAny }, { "Dorfschreck", kAny }, { "Hinterwäldler", kAny },
        // ---- heroic and dwarven ----------------------------------------------------------------------------------------
        { "Eisenfaust", kAny }, { "Donnerkeil", kAny }, { "Sturmhaube", kAny }, { "Hammerhart", kAny }, { "Klingenbrecher", kAny },
        { "Drachentöter", kAny }, { "Wolfsherz", kAny }, { "Rabenschwinge", kAny }, { "Nebelwald", kAny }, { "Schattenfell", kAny },
        { "Eisenbart", kAny }, { "Rotbart", kAny }, { "Graubart", kAny }, { "Frostbart", kAny }, { "Flammenbart", kAny },
        { "Runenschmied", kAny }, { "Silberklinge", kAny }, { "Goldzahn", kAny }, { "Eisenherz", kAny }, { "Löwenmut", kAny },
        { "Bärenstark", kAny }, { "Grubenlampe", kAny }, { "Kohlenpott", kAny }, { "Hammerschmied", kAny }, { "Felsenfest", kAny },
        // ---- fairy tales -------------------------------------------------------------------------------------------------
        { "Aschenputtel", kAny }, { "Dornröschen", kAny }, { "Rumpelkammer", kAny }, { "Lebkuchenhaus", kAny }, { "Siebenmeilen", kAny },
        { "Froschkönig", kAny }, { "Sterntaler", kAny }, { "Hexenhaus", kAny }, { "Zauberbohne", kAny }, { "Spindelstich", kAny },
    };
    return names;
}

} // namespace Playerbot::V2::Fleet::LocaleNames
