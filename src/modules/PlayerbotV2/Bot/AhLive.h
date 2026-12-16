// AhLive - the auction house the way live players use it (Playerbot.World.AhLikeLive).
//
// Numbers from the live captures and full auction house scans (private, never shipped as data):
//  - At a capital's auction house about 28% of the players around stand at an auctioneer (12 y): 50-90 at once in the
//    afternoon and evening. 69% of the players who come by stop for 5 s or more; those stay 5 s .. 4 min, median 50 s.
//  - Gear on sale: the second-cheapest listing has the same price as the cheapest for 7 in 10 items (sellers match the lowest
//    price, they rarely undercut). Time left of all gear listings: very long 13%, long 63%, medium 19%, short 5%, which is what
//    posts of 2 h / 8 h / 24 h in the shares 5 / 69 / 26 leave on the shelf.
//  - The middle listing of an item is 1.31 x its cheapest; a buyer rarely pays far above the market price.
//
// Pure part (stay, duration, asking price, buy limit) + the keys. The rules are in Bot/States/Rules/AuctionRules.cpp
// (posting, buying) and AmbientRules.cpp (the auction house errand). Tested in tests/game/ClassicAhLive.cpp.

#pragma once

#include "Config.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <mutex>
#include <unordered_map>

namespace Playerbot::V2::AhLive
{

struct Config
{
    bool          enabled = false;      // Playerbot.World.AhLikeLive
    std::uint32_t spot_cap = 30;        // .AhSpotCap: bots standing at one auction house cell at once
    std::uint32_t fixture = 8;          // .AhFixture: bots an auction house cell keeps at least, through the errand steering
    std::uint32_t share_pct = 25;       // .AhSharePct: the city's bots the auction house keeps (live: 25-28% of the players around)
    std::uint32_t max_listings = 8;     // .AhMaxListings: own listings a bot keeps up at once
    std::uint32_t buy_max_pct = 150;    // .AhBuyMaxPct: never pay more per unit than this % of the live market price
    float         reach_yards = 600.f;  // .AhReachYards: how far across a capital a bot goes to its auction house (live players come
                                        // from every corner of the city; the other errands keep Playerbot.World.Town.ErrandRadius)
};

inline Config const& Cfg()
{
    static Config const c = []
    {
        Config k;
        k.enabled      = sConfigMgr->GetBoolDefault("Playerbot.World.AhLikeLive", false, true);
        k.spot_cap     = std::uint32_t(std::clamp<int>(sConfigMgr->GetIntDefault("Playerbot.World.AhSpotCap", 30, true), 1, 60));
        k.fixture      = std::uint32_t(std::clamp<int>(sConfigMgr->GetIntDefault("Playerbot.World.AhFixture", 8, true), 0, 60));
        k.share_pct    = std::uint32_t(std::clamp<int>(sConfigMgr->GetIntDefault("Playerbot.World.AhSharePct", 25, true), 0, 100));
        k.max_listings = std::uint32_t(std::clamp<int>(sConfigMgr->GetIntDefault("Playerbot.World.AhMaxListings", 8, true), 1, 100));
        k.buy_max_pct  = std::uint32_t(std::clamp<int>(sConfigMgr->GetIntDefault("Playerbot.World.AhBuyMaxPct", 150, true), 100, 1000));
        k.reach_yards  = float(std::clamp<int>(sConfigMgr->GetIntDefault("Playerbot.World.AhReachYards", 600, true), 100, 1000));
        return k;
    }();
    return c;
}

// How many bots one auction house spot (a 20 y cell of the city's auctioneers) keeps: the city's share spread over its spots,
// never under the fixed fixture, never over the spot cap.
inline std::uint32_t CellTarget(std::uint32_t city_bots, std::uint32_t cells, std::uint32_t share_pct, std::uint32_t fixture, std::uint32_t cap)
{
    std::uint32_t const want = (city_bots * share_pct + 99u) / 100u;
    std::uint32_t const per = (want + std::max(cells, 1u) - 1u) / std::max(cells, 1u);
    return std::min(std::max(per, fixture), cap);
}

// Where a bot stands at an auctioneer, drawn from where live players stand (still for 5 s or more, 58k samples in 29 captures):
// 1.4 to 4.4 y from the auctioneer (deciles 1.36 1.67 1.97 2.27 2.61 2.97 3.39 4.03 4.39), in a cone in front of it (the
// angle off its facing: deciles 5 10 15 19 25 31 38 47 59 degrees, either side), packed tight (the next player median 0.4 y
// away, often overlapping). `u_dist`, `u_angle`, `u_side` in [0, 1); out: the distance and the angle off the facing (radians).
inline void LiveStandSpot(float u_dist, float u_angle, float u_side, float& dist, float& angle)
{
    static constexpr std::array<float, 11> kDist = { 1.2f, 1.36f, 1.67f, 1.97f, 2.27f, 2.61f, 2.97f, 3.39f, 4.03f, 4.39f, 5.0f };
    static constexpr std::array<float, 11> kDeg = { 0.0f, 5.2f, 10.3f, 14.8f, 18.9f, 24.5f, 30.6f, 38.1f, 46.8f, 59.1f, 80.0f };
    auto lerp = [](std::array<float, 11> const& t, float u)
    {
        u = std::clamp(u, 0.0f, 0.9999f);
        float const f = u * 10.0f;
        std::size_t const i = std::size_t(f);
        return t[i] + (t[i + 1] - t[i]) * (f - float(i));
    };
    dist = lerp(kDist, u_dist);
    angle = lerp(kDeg, u_angle) * 0.017453293f * (u_side < 0.5f ? -1.0f : 1.0f);
}

// World bots per capital zone, counted every 10 minutes by the world spawner (WorldBotSpawner::QuestReport).
class CapitalCounts
{
public:
    static CapitalCounts& Get() { static CapitalCounts c; return c; }
    void Set(std::unordered_map<std::uint32_t, std::uint32_t> counts)
    {
        std::lock_guard<std::mutex> g(m_);
        counts_ = std::move(counts);
    }
    std::uint32_t Of(std::uint32_t zone) const
    {
        std::lock_guard<std::mutex> g(m_);
        auto const it = counts_.find(zone);
        return it == counts_.end() ? 0u : it->second;
    }
private:
    mutable std::mutex m_;
    std::unordered_map<std::uint32_t, std::uint32_t> counts_;
};

// How long a player who stops at an auctioneer stays there (ms), drawn from the live spread: deciles 5, 10.6, 18.4, 26.9,
// 37.1, 50, 67.2, 92.8, 136.1, 230.4 s, the top tenth up to 6 minutes. `u` in [0, 1).
inline std::uint32_t StayMs(float u)
{
    static constexpr std::array<float, 11> kSec = { 5.0f, 10.6f, 18.4f, 26.9f, 37.1f, 50.0f, 67.2f, 92.8f, 136.1f, 230.4f, 360.0f };
    u = std::clamp(u, 0.0f, 0.9999f);
    float const f = u * 10.0f;
    std::size_t const i = std::size_t(f);
    float const s = kSec[i] + (kSec[i + 1] - kSec[i]) * (f - float(i));
    return std::uint32_t(s * 1000.0f);
}

// A post's duration in minutes: 2 h / 8 h / 24 h in the live shares 5 / 69 / 26.
inline std::uint32_t PostMinutes(float u)
{
    if (u < 0.05f) return 2u * 60u;
    if (u < 0.74f) return 8u * 60u;
    return 24u * 60u;
}

inline std::uint64_t SilverDown(std::uint64_t c) { return c - (c % 100u); }

// The asking price (per unit, copper, silver-aligned) of a seller who knows the market:
//  - the lowest listing on the shelf is a sane price (60% .. 200% of the market): 7 times in 10 match it, else 1 silver under;
//  - no sane lowest listing: the market price up to 30% over it (the spread of the shelf above the cheapest);
//  - never below `floor` (what a vendor pays), never below 1 silver.
// `market` 0 = no live price: returns 0, the caller keeps its own pricing.
inline std::uint64_t AskPrice(std::uint64_t market, std::uint64_t lowest, std::uint64_t floor, float u)
{
    if (market == 0) return 0;
    std::uint64_t ask;
    if (lowest != 0 && lowest * 100u >= market * 60u && lowest * 100u <= market * 200u)
        ask = u < 0.7f ? SilverDown(lowest) : (lowest > 200u ? SilverDown(lowest - 100u) : SilverDown(lowest));
    else
        ask = SilverDown(market + std::uint64_t(float(market) * 0.30f * std::clamp(u, 0.0f, 1.0f)));
    ask = std::max(ask, SilverDown(floor + 99u));
    return std::max<std::uint64_t>(ask, 100u);
}

// May a buyer who knows the market pay `unit_price` per unit? No live price: yes (the caller's own guards decide).
inline bool BuyOk(std::uint64_t market, std::uint64_t unit_price, std::uint32_t max_pct)
{
    return market == 0 || unit_price * 100u <= market * std::uint64_t(max_pct);
}

} // namespace Playerbot::V2::AhLive
