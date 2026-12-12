#pragma once
// Levels of the world bots put around a player, drawn like the real players of the live captures (Playerbot.World.LiveLevelMix).
// Measured 11 Dec from 14 live sniffs (5,827 other real players, our-bots-live-1211/tools/mine_fields.py, counts only):
//   - Orgrimmar: 46% of the players are level 60; the rest rise with level (fewer level 10s than level 50s). Darnassus: 8% at 60.
//   - Open-world zones: 48% within two levels of the zone's range, 37% above it (not 60: passing through, gathering, a quest chain
//     elsewhere) and 14% at 60. Hardly anyone below the range (1%).
// Without the mix every resident of a zone is inside its range and a capital's are spread evenly 10-60 (the 8 Dec dev run: Stormwind
// residents averaged level 38; Orgrimmar on live has a median of 57). Pure: the spawner passes the rolls in. Start zones keep their own
// rule (only the races and levels that start there).
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Playerbot::V2::Fleet {

struct LiveLevelMixCfg
{
    bool     enable = false;
    uint32_t above_pct = 35;          // open world: share above the zone's range (not max level)
    uint32_t max_pct = 15;            // open world: share at max level
    uint32_t capital_max_pct = 45;    // Stormwind / Orgrimmar: share at max level
    uint32_t small_capital_max_pct = 15;   // Ironforge, Undercity, Thunder Bluff, Darnassus
};

enum class MixClass : uint8_t { Window, Above, Max };

// Which part of the mix a level belongs to, for a window lo..hi (a capital's window is everything below max).
inline MixClass ClassOfLevel(int level, int hi, int max_level)
{
    if (level >= max_level) return MixClass::Max;
    if (level > hi) return MixClass::Above;
    return MixClass::Window;
}

// One resident's level. lo..hi: the spawner's usual window (AnchorLevelWindow). roll: 0-99, u1/u2: 0..1.
// capital_pct: the max-level share of this capital, or -1 when the anchor is not in a capital.
inline int RollLiveLevel(LiveLevelMixCfg const& c, int lo, int hi, int max_level, int capital_pct, int roll, float u1, float u2)
{
    lo = std::max(1, lo);
    hi = std::max(lo, std::min(hi, max_level));
    auto uniform = [](int a, int b, float u) { return a + std::min(b - a, int(u * float(b - a + 1))); };
    if (capital_pct >= 0)
    {
        if (roll < capital_pct || lo >= max_level) return max_level;
        // Rising with level like Orgrimmar's (13% of the non-60s in their 10s, 26% in their 50s): density 1 + x over lo..max-1, twice as
        // high at the top as at the bottom (inverse of its CDF: x = sqrt(1 + 3u) - 1).
        int const top = max_level - 1;
        float const x = std::sqrt(1.0f + 3.0f * std::clamp(u1, 0.0f, 1.0f)) - 1.0f;
        return lo + std::min(top - lo, int(x * float(top - lo + 1)));
    }
    if (roll < int(c.max_pct) && hi < max_level) return max_level;
    if (roll < int(c.max_pct + c.above_pct))
    {
        int const a = hi + 3, b = std::min(hi + 15, max_level - 1);
        if (a <= b) return uniform(a, b, u2);
    }
    return uniform(lo, hi, u1);
}

} // namespace Playerbot::V2::Fleet
