// English bot surnames (enUS): MMO in-jokes as family names (Lootface, Wipeworth, Healsalot), pub and pantry puns, and a few
// heroic ones. English list names draw from here half the time and from the race surnames of the database pools otherwise.
// Not consumed: bots may share a surname.

#include "../BotLocaleNames.h"

namespace Playerbot::V2::Fleet::LocaleNames {

std::vector<Name> const& EnglishSurnames()
{
    static std::vector<Name> const names = {
        // ---- MMO in-jokes -------------------------------------------------------------------------------------------
        { "Lootface", kAny }, { "Wipeworth", kAny }, { "Pullsworth", kAny }, { "Healsalot", kAny }, { "Stabbington", kAny },
        { "Facetank", kAny }, { "Oomington", kAny }, { "Afkington", kAny }, { "Lagwell", kAny }, { "Ninjaloot", kAny },
        { "Needsalot", kAny }, { "Greedmore", kAny }, { "Repairbill", kAny }, { "Aggrobottom", kAny }, { "Standinfire", kAny },
        { "Mcwipe", kAny }, { "Rezplease", kAny }, { "Bagspace", kAny }, { "Vendortrash", kAny }, { "Hearthstone", kAny },
        { "Grindstone", kAny }, { "Flasksworth", kAny }, { "Critsworth", kAny }, { "Pullbackman", kAny }, { "Lfgson", kAny },
        { "Lootgoblin", kAny }, { "Corpserun", kAny }, { "Spiritwalker", kAny }, { "Tauntsalot", kAny }, { "Brbson", kAny },
        // ---- pantry and pub -----------------------------------------------------------------------------------------
        { "Butterfingers", kAny }, { "Thunderpants", kAny }, { "Muffinbane", kAny }, { "Cheeseborough", kAny }, { "Pickleton", kAny },
        { "Wafflestomp", kAny }, { "Puddingham", kAny }, { "Biscuitbarrel", kAny }, { "Alesworth", kAny }, { "Pintsize", kAny },
        { "Mugwort", kAny }, { "Crumpetson", kAny }, { "Beanbottom", kAny }, { "Gravyboat", kAny }, { "Sausageroll", kAny },
        { "Kettleworth", kAny }, { "Teacup", kAny }, { "Scone", kAny }, { "Marmalade", kAny }, { "Porridgepot", kAny },
        // ---- characters ---------------------------------------------------------------------------------------------
        { "Sparkleshine", kAny }, { "Noodlearms", kAny }, { "Wobblebottom", kAny }, { "Snorington", kAny }, { "Sillywalk", kAny },
        { "Fumblefoot", kAny }, { "Crankshaft", kAny }, { "Bumblesworth", kAny }, { "Featherbrain", kAny }, { "Grumbleguts", kAny },
        { "Sneezewell", kAny }, { "Doubletrouble", kAny }, { "Lucklesson", kAny }, { "Napsalot", kAny }, { "Oddsock", kAny },
        // ---- heroic -------------------------------------------------------------------------------------------------
        { "Ironbelly", kAny }, { "Goldtooth", kAny }, { "Stormborn", kAny }, { "Ravenhollow", kAny }, { "Dawnbreaker", kAny },
        { "Ashenvale", kAny }, { "Blackwood", kAny }, { "Steelheart", kAny }, { "Wolfsbane", kAny }, { "Thornwood", kAny },
        { "Brightblade", kAny }, { "Frostwhisper", kAny }, { "Embermane", kAny }, { "Duskwalker", kAny }, { "Oakbarrel", kAny },
    };
    return names;
}

} // namespace Playerbot::V2::Fleet::LocaleNames
