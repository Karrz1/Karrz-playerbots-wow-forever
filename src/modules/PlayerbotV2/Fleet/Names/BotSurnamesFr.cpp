// French bot surnames (frFR): cheese, bakery and terroir, noble-sounding puns written as one word (Dufromage, Delapatate),
// French gamer slang and a few heroic ones. One word each, like the core's own surnames. Not consumed: bots may share one.

#include "../BotLocaleNames.h"

namespace Playerbot::V2::Fleet::LocaleNames {

std::vector<Name> const& FrenchSurnames()
{
    static std::vector<Name> const names = {
        // ---- cheese, bakery and terroir -----------------------------------------------------------------------------
        { "Camembert", kAny }, { "Fromageot", kAny }, { "Dupain", kAny }, { "Baguette", kAny }, { "Croissant", kAny },
        { "Tartiflette", kAny }, { "Raclette", kAny }, { "Cassoulet", kAny }, { "Ratatouille", kAny }, { "Painperdu", kAny },
        { "Saucisson", kAny }, { "Roquefort", kAny }, { "Comté", kAny }, { "Brioche", kAny }, { "Chocolatine", kAny },
        { "Crêpier", kAny }, { "Gratin", kAny }, { "Potaufeu", kAny }, { "Escargot", kAny }, { "Vinrouge", kAny },
        // ---- nobility puns joined into one word ---------------------------------------------------------------------
        { "Delapatate", kAny }, { "Delaraclette", kAny }, { "Dufromage", kAny }, { "Duroquefort", kAny }, { "Dupinard", kAny },
        { "Delasieste", kAny }, { "Duloot", kAny }, { "Delacave", kAny }, { "Dubistrot", kAny }, { "Saintpull", kAny },
        { "Montwipe", kAny }, { "Delafondue", kAny }, { "Dugratin", kAny }, { "Bourguignon", kAny }, { "Lemagnifique", kAny },
        // ---- characters ---------------------------------------------------------------------------------------------
        { "Lebourrin", kAny }, { "Grosbras", kAny }, { "Bonvivant", kAny }, { "Fortiche", kAny }, { "Lepoilu", kAny },
        { "Lagrogne", kAny }, { "Râleur", kAny }, { "Flemmard", kAny }, { "Bricoleur", kAny }, { "Débrouillard", kAny },
        { "Gaffeur", kAny }, { "Rigolo", kAny }, { "Farceur", kAny }, { "Ronchon", kAny }, { "Pantouflard", kAny },
        { "Étourdi", kAny }, { "Fonceur", kAny }, { "Cassecou", kAny }, { "Finelame", kAny }, { "Grosmalin", kAny },
        // ---- gamer slang --------------------------------------------------------------------------------------------
        { "Kikoolol", kAny }, { "Noobinet", kAny }, { "Lootard", kAny }, { "Afkiste", kAny }, { "Wipeur", kAny },
        { "Pulleur", kAny }, { "Tankard", kAny }, { "Soigneau", kAny }, { "Critique", kAny }, { "Rezurrect", kAny },
        // ---- heroic -------------------------------------------------------------------------------------------------
        { "Coeurdelion", kAny }, { "Brisefer", kAny }, { "Ventdenord", kAny }, { "Montfort", kAny }, { "Lamebrûlée", kAny },
        { "Fleurdelys", kAny }, { "Ombrelune", kAny }, { "Ferdragon", kAny }, { "Clairbois", kAny }, { "Sombreval", kAny },
    };
    return names;
}

} // namespace Playerbot::V2::Fleet::LocaleNames
