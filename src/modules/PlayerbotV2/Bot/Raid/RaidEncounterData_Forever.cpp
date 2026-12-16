#include "RaidEncounters.h"

// The Forever raids: Hyjal Summit (map 2981) and The Barrow Deeps (map 3052), 10 players. Their bosses are the live ids or stand-ins
// of scripts/Custom/Classic/instances/forever_raids (classic_instance_forever_raids.cpp keeps the same lists); the casts are that
// file's spell scripts and the world SQL's SmartAI. A raid map with no rules here is left out of the raid layer altogether (no
// threat hold, no hazard moves, no spread: RaidBrain buckets only the maps RulesForMap names), so both maps are registered even
// where a boss has no row of its own: the generic raid play then covers it.

namespace Playerbot::Raid {

    void RegisterHyjalSummit(RaidRules& r)
    {
        r.name = "Hyjal Summit";
        r.bosses = { 249790, 250070, 263564,             // Bandalar, Old Gloomlurker, Time-Lost Battalion
                     257638, 8387004,                    // Sylvestris Dusksong and Stormwraith
                     249787, 253861, 250074,             // Anara (Priestess of the Eclipse), Elder Minderel, Tracker Stillwind
                     250076, 250075, 250077,             // Ancient of Decay, Gharalis, Kathris
                     8387011, 8387012, 8387013,          // the Council of Thorns
                     250078, 8387015 };                  // Nythus, the Wild King
    }

    void RegisterBarrowDeeps(RaidRules& r)
    {
        r.name = "The Barrow Deeps";
        r.bosses = { 259867, 259904,                     // Chillhowl, Elder Tangleclaw
                     259902, 271308,                     // Khalith the Dreadspinner and Broodweaver Arrax
                     259866, 259907, 8387025,            // Well of Sorrow, Amethrax, Del'lynar
                     8387023, 8387024, 8387026 };        // Ravus and Darlissa, Sonya

        // ---------------------------------------------------------------------------------------------------------------
        // CHILLHOWL (259867). Stalagmite Upheaval 1302987 every 9-12 s marks one player with 1310274; when the mark runs out a stalagmite
        // lands where that player stands then, 1305105, frost to everyone within 5 y (classic_spell_chillhowl_stalagmite_upheaval). The
        // marked one walks off its spot, clear of the raid, and nobody walks onto it. The tank is marked too: it steps out and he follows.
        // Run 5 (raids-early-1210 bot raid, 12-14): with the raid in one heap, one landing hit 8 of 9 bots for 1.8-2.1k at once.
        r.carrierRun.push_back({ 1310274, 8.0f, Who::Anyone });
        r.avoidCarrier.push_back({ 1310274, 6.5f, Who::Anyone });
        // Snowlder Toss 1302770 at a random target (SmartAI target 5), its landing 1302846 knocks back and hurts everyone within 5 y of the
        // spot (client SpellEffect: radius index 8); Furious Smash 1304936 on his victim reached 6 raiders in run 5 (radius not in the data we
        // hold: INFERRED wide). The ranged and the healers spread and keep off him, so the throw and the smash take one each.
        r.spread.push_back({ 259867, 7.0f, Who::Ranged });
        r.spread.push_back({ 259867, 7.0f, Who::Healer });
        r.avoidEnemy.push_back({ 259867, 12.0f, Who::Ranged });
        r.avoidEnemy.push_back({ 259867, 12.0f, Who::Healer });

        // ---------------------------------------------------------------------------------------------------------------
        // KHALITH (259902) and Broodweaver Arrax (271308): Coiled Gallows wraps a player in a web 264331 that the raid kills to free them.
        r.priority.push_back({ 264331, 4 });
    }

} // namespace Playerbot::Raid
