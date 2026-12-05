// BlackrockDepthsScript — Blackrock Depths (map 230, vanilla 50-60).
// Massive multi-wing dungeon. ~17 bosses including arena event,
// Emperor Thaurissan, Princess Moira, Lord Roccor, Bael'Gar, etc.
//
// Authoritative spell IDs from TC source:
//   src/server/scripts/EasternKingdoms/BlackrockMountain/BlackrockDepths/boss_*.cpp

#include "../DungeonScript.h"

namespace Playerbot {

namespace {

class BlackrockDepthsScript final : public DungeonScript
{
public:
    uint32_t  map_id() const override { return 230; }
    char const* name() const override { return "blackrock_depths"; }
    // Zero static spawns in the Classic creature data: raised by an event the bots never trigger, so a full clear does not wait for it.
    std::vector<uint32_t> event_summoned_bosses() const override
    {
        return {
            9537,   // Hurley Blackbreath: Ribbly Screwspigot event
        };
    }

    // The Grim Guzzler's Bar Door (170571, lock 739, no key) to Ambassador Flamelash opens only after Plugger Spazzring's event: a
    // player steals his Dark Iron Ale Mugs or Grim Guzzler Boars (classic_go_bar_ale_mug), and at the third theft he attacks. His death
    // wakes Phalanx and the patrol that opens the door. Plugger, Ribbly and Phalanx stand friendly until then, so the route waives
    // them and the tank stands at Plugger, a few yards from the mugs, where he takes them.
    std::vector<uint32_t> key_chests() const override { return { 165738, 165739 }; }

    DungeonAdvice get_advice(BotSnapshotView const& /*s*/) const override
    {
        DungeonAdvice a;
        // The Tomb of the Seven: the exit door (170577, lock 85) on the way to the Lyceum opens when Doom'rel dies. A player starts the
        // fight with "Your bondage is at an end, Doom'rel. I challenge you!" (gossip 1947, classic_boss_doomrel); the six dwarves come
        // one by one, then Doom'rel himself. Asked once Flamelash is dead, with Doom'rel alive.
        a.door_talks = {
            { 9039, 1281.14f, -282.15f, -78.14f, 9039, { 9156 } },   // Doom'rel -> the Tomb of the Seven
        };
        // The Ring of Law: a player walking into the arena (area trigger 1526, its centre) starts it; High Justice Grimstone sends in
        // the beasts and a gladiator, and when they are dead the north gate (ArenaGate03, 161524) opens to the stands and Pyromancer
        // Loregrain's shrine. Without the Shadowforge Key that is the way to him, and the route takes it (0072).
        a.enter_area_triggers = { 1526 };
        // The Shadowforge Lock (161460, lock 680) opens the Giant Doors (its SmartAI activates them), which the route goes through
        // on the way to Lord Incendius (seq 59-61) and again later; no other way leads there. It stands 66 y from the route, behind
        // the East Garrison Door (170570, the same key). The route passes that door at 11 y (seq 50), just inside the hand-door
        // reach, so it is listed too: the tank walks up to it and opens it on his way.
        // The two Shadowforge Braziers in the Lyceum (lock 799): the first lit sets the Lyceum going, the second opens the Golem Rooms
        // to Magmus (classic_go_shadowforge_brazier); the far one is 82 y from the route. The Shadowforge Torch drops from the
        // Lyceum's Shadowforge Flame Keepers.
        a.key_uses = {
            { 170570,  560.53f,  -51.82f, -60.09f, 11000 },   // the East Garrison Door, with the Shadowforge Key
            { 161460,  615.61f,  -49.78f, -60.06f, 11000 },   // the Shadowforge Lock, with the Shadowforge Key
            { 174744, 1330.14f, -508.86f, -88.87f, 11885 },   // Shadowforge Brazier (west), with a Shadowforge Torch
            { 174745, 1431.13f, -508.94f, -88.87f, 11885 },   // Shadowforge Brazier (east)
        };
        a.high_priority_kill_entries = {
            8894,   // Anvilrage Medic
            8904,   // Shadowforge Senator
            8913,   // Twilight Emissary
            8915,   // Twilight's Hammer Ambassador
            8900,   // Doomforge Arcanasmith
            8910,   // Blazing Fireguard
            8911,   // Fireguard Destroyer
            8895,   // Anvilrage Officer
            8898,   // Anvilrage Marshal
        };
        a.mandatory_interrupt_spells = {
            // High Interrogator Gerstahn
            10894,  // Shadow Word: Pain
            10876,  // Mana Burn
            8122,   // Psychic Scream
            22417,  // Shadow Shield
            // Plugger Spazzring (Black-Iron event)
            15573,  // Fireblast
            // Emperor Thaurissan
            17492,  // Hand of Thaurissan
            // Phalanx
            14099,  // Mighty Blow
            9080,   // Hamstring
            20691,  // Cleave
            // Houndmaster Grebmar dogs
            13900,  // Fiery Burst
            // Imperial Priests
            10917,  // Heal
            10929,  // Renew
            10901,  // Power Word: Shield
            10947,  // Mind Blast
            10934,  // Smite
            // Warlock bosses
            15245,  // Shadow Bolt Volley
            12742,  // Immolate
            12493,  // Curse of Weakness
            13787,  // Demon Armor
            15092,  // Summon Voidwalkers
            // Classic spell ids from the VMaNGOS spell_template / converted mob casts
            15585,   // Prayer of Healing
            15586,   // Heal
            11642,   // Heal
            15587,   // Mind Blast
            12471,   // Shadow Bolt
            14034,   // Fireball
            12466,   // Fireball
            15043,   // Frostbolt
            13745,   // Arcane Explosion
            13952,   // Holy Light
            15493,   // Holy Light
        };
        a.cc_priority_entries = {
            8894,   // Anvilrage Medic
            8904,   // Shadowforge Senator
            8900,   // Doomforge Arcanasmith
            8913,   // Twilight Emissary
            8915,   // Twilight's Hammer Ambassador
            8902,   // Shadowforge Citizen
        };
        a.dangerous_auras = {
            // Bael'Gar
            15636,  // Avatar of Flame
            // Phalanx
            8269,   // Frenzy (general boss enrage)
            // Houndmaster's hounds
            24375,  // War Stomp
            // Plugger
            47310,  // Direbrew Disarm (Coren Direbrew event)
            47442,  // Barreled
            15529,  // Gout of Flame
        };
        // Boss progression — BRD has 16+ encounters in a sprawling layout.
        // Tank-advance picks closest alive; multi-hour clears need
        // progression_waypoints to truly automate.
        // The boss route is index for index with the waypoints below: the owed boss is steered to by its waypoint. A boss with no
        // static spawn (event_summoned_bosses) has no waypoint and is not on it; with one in, every later waypoint answered the
        // wrong boss.
        a.bosses = {
            9018,   // High Interrogator Gerstahn
            9025,   // Lord Roccor
            9319,   // Houndmaster Grebmar
            // Ring of Law: random gladiator (9027-9032, script-spawned by arena event)
            9024,   // Pyromancer Loregrain
            9017,   // Lord Incendius
            9041,   // Warder Stilgiss
            9056,   // Fineous Darkvire
            9016,   // Bael'Gar
            9033,   // General Angerforge
            8983,   // Golem Lord Argelmach
            9502,   // Phalanx
            9543,   // Ribbly Screwspigot
            9499,   // Plugger Spazzring
            9156,   // Ambassador Flamelash
            9039,   // Doom'rel (leader of The Seven / Tomb of the Seven event)
            9938,   // Magmus
            9019,   // Emperor Dagran Thaurissan (final)
            8929,   // Princess Moira Bronzebeard (faction-based)
        };
        // Progression waypoints — boss spawn positions from world.creature
        // (map 230), in encounter order. Ring of Law gladiators are
        // arena-spawned and Princess Moira (8929) has no creature row;
        // both are omitted.
        // Boss spawn positions from the Classic creature data (VMaNGOS spawn table, map 230), in encounter order; bosses a script
        // summons (no static spawn) are left out. Replaces hand-typed coordinates that did not match the map.
        a.progression_waypoints = {
            { 310.6f, -146.3f, -70.3f },   // High Interrogator Gerstahn
            { 615.5f, -267.4f, -83.6f },   // Lord Roccor
            { 607.7f, -174.8f, -84.5f },   // Houndmaster Grebmar
            { 530.2f, -243.9f, -43.0f },   // Pyromancer Loregrain
            { 893.5f, -267.1f, -71.9f },   // Lord Incendius
            { 823.4f, -342.3f, -50.1f },   // Warder Stilgiss
            { 963.3f, -343.7f, -71.7f },   // Fineous Darkvire
            { 702.4f, 184.5f, -72.0f },   // Bael'Gar
            { 652.4f, 21.4f, -60.0f },   // General Angerforge
            { 846.8f, 16.3f, -53.6f },   // Golem Lord Argelmach
            { 847.8f, -230.1f, -43.6f },   // Phalanx
            { 867.1f, -174.0f, -49.8f },   // Ribbly Screwspigot
            { 888.5f, -177.9f, -43.0f },   // Plugger Spazzring
            { 1009.8f, -239.0f, -61.3f },   // Ambassador Flamelash
            { 1281.1f, -282.2f, -78.1f },   // Doom'rel
            { 1380.7f, -659.3f, -92.0f },   // Magmus
            { 1380.2f, -831.6f, -87.6f },   // Emperor Dagran Thaurissan
            { 1384.6f, -831.5f, -87.6f },   // Princess Moira Bronzebeard
        };
        return a;
    }
};

} // anonymous

std::unique_ptr<DungeonScript> MakeBlackrockDepthsScript()
{
    return std::make_unique<BlackrockDepthsScript>();
}

} // namespace Playerbot
