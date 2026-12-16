// WorldMountPace - how often a free world bot may summon a mount (or take a travel form), whatever rule asks for it.
//
// Live capitals: about 7 mount summons per player-hour (2,519 player-hours of capital captures). Ours in Orgrimmar: 30.6 per bot-hour,
// 17.7 after mountcalm (long walks only), 20.4 after mountcalm2 (travel too): rpg city trips and travel-plan rejoins mounted for any
// 150 y walk every 30 s, inside the capital as well. One gate for every mounting rule of a free world bot: none inside a capital (a
// capital's riders rode in, on RideLikeLive walk orders, which keep their own rates), and at most one in kGapMs.
// Companions, hired bots and players' own characters are not free world bots and keep their old behaviour.
#pragma once

#include "Bot/BotAI.h"
#include "Bot/BotSnapshotView.h"
#include "Bot/World/ZonePicker.h"
#include "Services.h"
#include "Util/ConfigReader.h"

#include <atomic>
#include <cstdint>

namespace Playerbot::V2::WorldMountPace
{
constexpr uint32_t kGapMs = 5u * 60u * 1000u;

enum Source : uint8_t { LongWalk, Travel, RpgTrip, Rejoin, kSources };
inline std::atomic<uint64_t> g_mounts[kSources]{};   // free world bot mounts let through, since start ([world_mounts])

inline bool Ok(::Playerbot::BotSnapshotView const& s, ::Playerbot::BotAI const& ai, uint32_t now_ms)
{
    if (!s.is_free_world_bot())
        return true;
    if (::Playerbot::V2::World::IsVanillaCapitalZone(s.zone_id()))
        return false;
    // Open world: Playerbot.World.OpenRideGapSec (default 300 s = kGapMs). Live open-world 40+ players are mounted at first sight 45-67%
    // of the time; one summon in 5 minutes left ours at 10-35% (deathfix runs, [world_mounts] now: open world 40-49 2-4 of ~30).
    return ai.last_long_walk_mount_ms() == 0 || now_ms - ai.last_long_walk_mount_ms() >= ::Playerbot::Services::Config().world_open_ride_gap_ms();
}

inline void Note(::Playerbot::BotSnapshotView const& s, ::Playerbot::BotAI& ai, uint32_t now_ms, Source src)
{
    if (!s.is_free_world_bot())
        return;
    ai.set_last_long_walk_mount_ms(now_ms);
    g_mounts[src].fetch_add(1, std::memory_order_relaxed);
}
}
