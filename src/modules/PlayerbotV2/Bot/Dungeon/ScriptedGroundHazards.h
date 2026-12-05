// ScriptedGroundHazards - ground objects that burn whoever stands in them because a boss script says so, not because they are a
// trap. The snapshot's trap feed (BotSnapshotBuilder, combat.ground_hazards) reads a TRAP object's own spell, so an object whose
// damage comes from a script tick is invisible to the bots' step-out ([raid_hazard]) and they stand in it until they die.
//
// City of Dalaran (map 2959), Fel Ancient: Fel Timbers drops two Fel Cracks (553754, a GENERIC object, no spell) under random
// players; classic_boss_cod_fel_ancient burns everyone within 4 y of each one with Felfire (24530) every second for 15 s. cod_full
// af132 (30 Nov): the mage and the priest died standing in them in 2 of 3 runs.
//
// Only a summoned object counts (spawn id 0, an owner hostile to the bot): the world spawn of the same Fel Cracks (guid 55375400)
// lies under the Fel Ancient as decoration and burns nobody, and treating it as a hazard would push the tank and melee off the boss.
//
// Pure data and lookups on plain values, tested in tests/game/ClassicScriptedGroundHazards.cpp. The caller (BotSnapshotBuilder)
// does the grid search and the owner check.

#pragma once

#include <cstdint>

namespace Playerbot::ScriptedGroundHazards {

struct Def
{
    uint32_t map_id;
    uint32_t go_entry;
    float    radius;    // the script's damage radius
    uint32_t spell;     // the spell the script deals its damage with (for the [raid_hazard] log)
};

// radius: classic_boss_cod_fel_ancient::PoolRadius (keep the two the same).
inline constexpr Def kDefs[] = {
    { 2959, 553754, 4.0f, 24530 },   // City of Dalaran: Fel Ancient's Fel Cracks, Felfire every second
};

inline bool MapHas(uint32_t map_id)
{
    for (Def const& d : kDefs)
        if (d.map_id == map_id)
            return true;
    return false;
}

inline Def const* Find(uint32_t map_id, uint32_t go_entry)
{
    for (Def const& d : kDefs)
        if (d.map_id == map_id && d.go_entry == go_entry)
            return &d;
    return nullptr;
}

// A found object burns only when the script made it (spawn id 0) and its owner is hostile to the bot.
inline bool Burns(uint64_t spawn_id, bool has_owner, bool owner_friendly)
{
    return spawn_id == 0 && has_owner && !owner_friendly;
}

} // namespace Playerbot::ScriptedGroundHazards
