// SpiralDeaths - deaths of bots on one spot, counted on the world thread at the moment of death (Module::OnDeath).
//
// BotAI's own same-spot counter is fed from the bot tick's alive->dead edge, and a bot that spirit-resurrects among the mobs that
// killed it dies again before a tick sees it alive: the edge never comes, the counter stays put, and deathfix-1213's SpiralLogout
// never fired for bots that died 200+ times in an hour (Herrec 266, Detail 264, Chamel 259 on b4). This ledger counts every death.
// Read by WorldBotSpawner::DriveSpiralLogout (world thread too).
#pragma once

#include "Define.h"
#include <cmath>
#include <mutex>
#include <unordered_map>

namespace Playerbot::V2::SpiralDeaths
{
    struct Entry
    {
        float x = 0.f, y = 0.f;
        uint32 map = 0;
        uint32 count = 0;
        uint32 last_ms = 0;
    };

    constexpr float  kSpotYards  = 60.0f;              // a graveyard and the camp next to it are one spot
    constexpr uint32 kWindowMs   = 10u * 60u * 1000u;  // each death within 10 minutes of the last

    inline std::mutex& Mutex() { static std::mutex m; return m; }
    inline std::unordered_map<uint64, Entry>& Table() { static std::unordered_map<uint64, Entry> t; return t; }

    inline void Note(uint64 guid_low, uint32 map, float x, float y, uint32 now_ms)
    {
        std::lock_guard<std::mutex> lock(Mutex());
        Entry& e = Table()[guid_low];
        bool const same = e.count != 0 && e.map == map && now_ms - e.last_ms <= kWindowMs && std::hypot(x - e.x, y - e.y) <= kSpotYards;
        if (same)
            ++e.count;
        else
        {
            e.count = 1;
            e.map = map; e.x = x; e.y = y;
        }
        e.last_ms = now_ms ? now_ms : 1u;
    }

    // Deaths on one spot within the window, 0 once the window has passed. `now_ms` is on the same clock as Note's (GameTime ms, server
    // start): the spawner's own tick clock counts from the module's start and is behind it, so `now - last` wrapped to ~4e9 and every
    // count read 0 (deathfix4, 12-14: Detail 617 deaths on one spot, never over the limit at a scan).
    inline uint32 Count(uint64 guid_low, uint32 now_ms)
    {
        std::lock_guard<std::mutex> lock(Mutex());
        auto const it = Table().find(guid_low);
        if (it == Table().end() || now_ms - it->second.last_ms > kWindowMs)
            return 0;
        return it->second.count;
    }

    inline void Forget(uint64 guid_low)
    {
        std::lock_guard<std::mutex> lock(Mutex());
        Table().erase(guid_low);
    }
}
