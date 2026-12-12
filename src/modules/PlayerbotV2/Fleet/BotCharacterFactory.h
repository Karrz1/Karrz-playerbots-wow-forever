// BotCharacterFactory - One-shot character creation for V2 testing.
//
// The core HandleCharCreateOpcode flow is ~400 LOC of validation +
// chained async DB callbacks meant for client-driven creation. For GM
// commands ("here, give me a fresh test bot"), we run a direct synchronous
// path: validate → Player::Create → SaveToDB → mark-as-bot. The result is a
// character row that can be loaded by `BotSessionMgr::LoginBot`.
//
// All work runs on the world thread (the only thread that calls GM
// commands), which is also the only legal Player::Create caller.

#pragma once

#include "Common.h"
#include "ObjectGuid.h"
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

class WorldSession;

namespace Playerbot::V2 {

class BotCharacterFactory
{
public:
    struct Result
    {
        bool        ok = false;
        std::string reason;     // populated when ok == false
        ObjectGuid  guid;       // populated when ok == true
        bool        poolExhausted = false;   // ok == false because no bot-pool account slot could be had
    };

    // Create a bot character on a pool account (NOT ownerSession's account).
    // ownerSession is used only for locale resolution during name validation
    // and as audit info in the log line. Pass nullptr from headless callers
    // (auto-spawn-on-boot) — the factory falls back to LOCALE_enUS.
    //
    // Defaults: gender=0 (male). The character spawns at the race/class
    // start location at the start level for that race+class.
    //
    // `surname` (Classic 1.60 "Name Surname"): stored on characters.surname
    // in the same transaction as the character row — mirroring the core's
    // HandleCharCreateOpcode, which appends the surname UPDATE to the
    // create transaction rather than letting Player::Create write it.
    static Result Create(
        WorldSession*      ownerSession,
        std::string const& name,
        uint8              race,
        uint8              charClass,
        uint8              gender = 0,
        std::string const& surname = "");

    // What the ForeverBot Creator (Creator/) asks of a creation beyond the plain call above. Default-constructed it is
    // exactly the plain call.
    struct CreateOptions
    {
        // The appearance the player chose: one value per option in the order the character creator lists the options
        // (AppearanceOptions), each the 1-based number of the choice in that option; 0 or a missing value is rolled.
        // Empty = everything rolled. A value the race/sex/class cannot take is refused before any account slot is taken.
        std::vector<uint32> customization;
        // Primary professions the player picked in the Creator (skill lines of Creator/CreatorProfessions.h, already
        // checked): their Apprentice ranks, tools and starter recipes are learned before the first save. Empty = none;
        // the setup pipeline then gives the class pairing at level 10.
        std::vector<uint16> professions;
        // false: the name was typed by a player, not drawn from BotNamePool. It is then never bound to or released
        // into the pool (a typed name that happens to be an unused pool row must not be pushed into the pool twice).
        bool nameFromPool = true;
        // Set: the character transaction is committed with AsyncCommitTransaction and this runs on the world thread
        // (ProcessCommitCallbacks) once the database has answered: true = the characters row is stored, false = the
        // commit failed. The caller logs the bot in from here, never before (a login racing the asynchronous INSERT
        // loads no row). Unset: the old fire-and-forget commit.
        std::function<void(bool committed)> onCommitted;
    };

    static Result Create(
        WorldSession*        ownerSession,
        std::string const&   name,
        uint8                race,
        uint8                charClass,
        uint8                gender,
        std::string const&   surname,
        CreateOptions const& options);

    // Runs the onCommitted callbacks whose transaction has finished. World thread, once per world update
    // (Module::OnWorldUpdate).
    static void ProcessCommitCallbacks();

    // The appearance options a character of (race, gender, class) may use, in the order the character creator lists
    // them, each with the number of choices it has. `name` is the option's name in `locale` (enUS when that is empty).
    struct AppearanceOption
    {
        uint32      optionId = 0;
        std::string name;
        uint32      choices = 0;
    };
    static std::vector<AppearanceOption> AppearanceOptions(uint8 race, uint8 gender, uint8 cls, LocaleConstant locale);

    // The display the ForeverBot Creator window previews for (race, gender, class) and the chosen values (`wanted` as in
    // CreateOptions::customization, 0 = random). An in-game model cannot take customization choices before the character
    // exists, so this is the textured NPC display of the same body that shows most of the chosen values (the hair, skin or
    // eyes the player picked, as far as such an NPC exists). Never one baked with a choice this race cannot take. Falls back
    // to the bare ChrModel display; 0 when the race and sex have no model.
    static uint32 PreviewDisplay(uint8 race, uint8 gender, uint8 cls, std::vector<uint32> const& wanted);
    // The exact look as a display made for this one client (hotfix rows sent to sess first); 0 when it cannot be made.
    static uint32 ExactPreviewDisplay(WorldSession* sess, uint8 race, uint8 gender, uint8 cls, std::vector<uint32> const& wanted);

    // A full appearance for (race, gender, class): the `wanted` values as in CreateOptions::customization, the rest
    // rolled around them so every dependency between choices holds. False with `error` set when a value does not fit.
    // `out` is (option id, choice id) sorted by option id, the shape character_customizations stores.
    static bool PickAppearance(uint8 race, uint8 gender, uint8 cls, std::vector<uint32> const& wanted, LocaleConstant locale,
                               std::vector<std::pair<uint32, uint32>>& out, std::string& error);

    // The creator numbers (as in CreateOptions::customization) of a stored appearance, one per AppearanceOptions entry; 0 where
    // the stored set has no choice for that option or one the option does not offer.
    static std::vector<uint32> AppearanceNumbers(uint8 race, uint8 gender, uint8 cls, std::vector<std::pair<uint32, uint32>> const& current);

    // Whether this stored appearance is one a bot of (race, gender, class) may carry (the rule RepairAppearances
    // applies at start-up).
    static bool IsAppearanceValid(uint8 race, uint8 gender, uint8 cls, std::vector<std::pair<uint32, uint32>> const& current);

    // Re-roll the appearance of every bot character whose customizations the
    // client could reject (options or choices it doesn't offer) or that has
    // none at all. Run at module init, before any bot logs in. Returns how many
    // were rewritten.
    static uint32 RepairAppearances();
};

} // namespace Playerbot::V2
