#pragma once
// The group's tank holds its next pull for mana (State_Idle's group-ready gate: lead_wait "mana"). The tank notes it here each time
// its gate holds for mana; the group's casters read it: crowd control on an idle mob before a pull is the pull, and a pull the tank
// is holding is not coming (rfc_oggleflint_tanklead on dev 10 Dec: the mage at 4 % mana sheeped an idle Ragefire Shaman from the
// dungeon script's list 18 times while the tank waited on its mana; every sheep put the group in a 10 s "fight" and it never drank).
#include "Define.h"

#include <mutex>
#include <unordered_map>

namespace Playerbot::LeadManaWait {

inline constexpr uint32 kFreshMs = 3000;   // the gate runs every tick while it holds; a note older than this is a hold that ended

namespace detail {
inline std::mutex& Mutex() { static std::mutex m; return m; }
inline std::unordered_map<uint64, uint32>& Map() { static std::unordered_map<uint64, uint32> m; return m; }   // group -> last note
}

// The tank's gate held for mana this tick.
inline void Note(uint64 group_low, uint32 now_ms)
{
    std::lock_guard<std::mutex> lk(detail::Mutex());
    detail::Map()[group_low] = now_ms ? now_ms : 1u;
}

// The group's tank is holding its pull for mana now.
inline bool Holding(uint64 group_low, uint32 now_ms)
{
    std::lock_guard<std::mutex> lk(detail::Mutex());
    auto& m = detail::Map();
    auto it = m.find(group_low);
    if (it == m.end()) return false;
    if (uint32(now_ms - it->second) > kFreshMs) { m.erase(it); return false; }
    return true;
}

} // namespace Playerbot::LeadManaWait
