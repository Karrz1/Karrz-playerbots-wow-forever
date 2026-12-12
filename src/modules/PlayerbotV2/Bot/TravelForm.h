// TravelForm - a shaman's Ghost Wolf and a druid's Travel Form as the ride of a bot without a mount. Live players use them a lot:
// at first sight 30% of shamans are in Ghost Wolf and about 1 in 10 druids in Travel Form (14 sniffs, our-bots-live-1211).
// Cast for a long walk out of combat (State_Idle), dropped when the bot arrives or a fight starts (State_InCombat).
#pragma once

#include "Bot/BotSnapshotView.h"
#include "SharedDefines.h"

#include <cstdint>

namespace Playerbot::V2::TravelForm
{
constexpr uint32_t kGhostWolf = 2645, kGhostWolfLive = 1238640;   // the trainers teach 1238640 since live build 70888
constexpr uint32_t kTravelForm = 783;

// The aura of a travel form the bot is in, or 0.
inline uint32_t Active(::Playerbot::BotSnapshotView const& s)
{
    for (uint32_t id : { kGhostWolf, kGhostWolfLive, kTravelForm })
        if (s.has_aura(id))
            return id;
    return 0;
}

// The travel form this bot can cast, or 0.
inline uint32_t Known(::Playerbot::BotSnapshotView const& s)
{
    if (s.cls() == CLASS_SHAMAN)
    {
        if (s.knows_spell(kGhostWolfLive)) return kGhostWolfLive;
        if (s.knows_spell(kGhostWolf)) return kGhostWolf;
    }
    if (s.cls() == CLASS_DRUID && s.knows_spell(kTravelForm))
        return kTravelForm;
    return 0;
}
} // namespace Playerbot::V2::TravelForm
