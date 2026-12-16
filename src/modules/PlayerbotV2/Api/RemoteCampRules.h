// SPDX-License-Identifier: GPL-2.0-or-later
// RemoteCampRules - the pure part of the panel's camp manager (ForeverBots Remote, phase 5): the status of a camp feature for a bot,
// whether the owner's fire has room for it, which bot places it, and the steps of a "Place X Here" job. No engine types; tested in
// tests/game/ClassicRemoteCamp.cpp. The game side is Session/RemoteCamp.cpp; the camp itself (placement spells, limit per fire, what
// replaces what) is the game's own (Spells/ClassicCampPlacements.h, scripts/Custom/Classic/world/classic_go_scripts.cpp).

#pragma once

#include <cstdint>
#include <vector>

namespace Playerbot::V2::RemoteCamp {

// The statuses of the specification. TravelingToVendor: the bot is on a camp supply vendor run (phase 6).
enum class Status : std::uint8_t
{
    Available,          // the bot can place it, but not here and now (no fire next to you, the bot too far)
    MissingMaterials,   // reagents or tools are missing and none of your bots can make them
    CraftingRequired,   // reagents are missing that one of your bots can make
    TravelingToVendor,
    Preparing,          // a Place Here job runs
    ReadyToPlace,
    Placed,             // it already stands at your fire
    Unavailable,        // the bot does not know it, the realm has no object for it, or the fire is full
    Error               // the last Place Here job failed (reason given)
};

constexpr char const* StatusWord(Status s)
{
    switch (s)
    {
        case Status::Available:         return "available";
        case Status::MissingMaterials:  return "missing";
        case Status::CraftingRequired:  return "craft";
        case Status::TravelingToVendor: return "vendor";
        case Status::Preparing:         return "preparing";
        case Status::ReadyToPlace:      return "ready";
        case Status::Placed:            return "placed";
        case Status::Unavailable:       return "unavailable";
        default:                        return "error";
    }
}

struct Facts
{
    bool job_running = false;     // a Place Here job of this bot for this feature
    bool job_failed = false;      // the last one failed (recently)
    bool vendor_run = false;      // the bot is on a camp supply vendor run
    bool realm_has = true;        // the object it summons exists on this realm
    bool knows = false;           // the bot knows the placement spell
    bool placed_here = false;     // one stands at your fire already
    bool tools_ok = true;
    bool reagents_ok = true;
    bool reagents_craftable = false;   // what is missing, one of your bots can make
    bool is_campfire = false;     // the feature is a campfire itself (needs no fire)
    bool fire_near_you = false;
    bool fire_has_room = true;
    bool bot_in_reach = false;    // same map, close enough to walk to you
};

struct Verdict
{
    Status status = Status::Unavailable;
    char const* reason = "";
};

constexpr Verdict Decide(Facts const& f)
{
    if (f.job_running)        return { Status::Preparing, "" };
    if (f.vendor_run)         return { Status::TravelingToVendor, "" };
    if (!f.realm_has)         return { Status::Unavailable, "norealm" };
    if (!f.knows)             return { Status::Unavailable, "unknown" };
    if (f.placed_here)        return { Status::Placed, "" };
    if (f.job_failed)         return { Status::Error, "failed" };
    if (!f.tools_ok)          return { Status::MissingMaterials, "tools" };
    if (!f.reagents_ok)       return f.reagents_craftable ? Verdict{ Status::CraftingRequired, "reagents" } : Verdict{ Status::MissingMaterials, "reagents" };
    if (!f.is_campfire)
    {
        if (!f.fire_near_you) return { Status::Available, "nofire" };
        if (!f.fire_has_room) return { Status::Unavailable, "full" };
    }
    if (!f.bot_in_reach)      return { Status::Available, "far" };
    return { Status::ReadyToPlace, "" };
}

// The fire's limit of features (0 or less: none, a world campfire), how many stand there, and whether this one replaces one that
// stands there (it takes that one's place, the count stays the same: the placement script's rule).
constexpr bool FireHasRoom(std::int32_t limit, std::int32_t placed, bool replaces_one)
{
    return limit <= 0 || replaces_one || placed < limit;
}

struct Candidate
{
    std::uint64_t bot = 0;
    Status status = Status::Unavailable;
    float distance = 0.0f;
};

// The bot that places a feature when the panel names none: one that is ready, the nearest (ties: lower guid). 0 when none is ready.
inline std::uint64_t PickBot(std::vector<Candidate> const& candidates)
{
    std::uint64_t best = 0;
    float best_dist = 0.0f;
    for (Candidate const& c : candidates)
    {
        if (c.status != Status::ReadyToPlace || c.bot == 0)
            continue;
        if (best == 0 || c.distance < best_dist || (c.distance == best_dist && c.bot < best))
        {
            best = c.bot;
            best_dist = c.distance;
        }
    }
    return best;
}

// ---- the Place Here job ------------------------------------------------------------------------------------------------
constexpr float kReachYards = 100.0f;          // a bot farther than this from you is not walked over (no long trips in phase 5)
constexpr float kPlaceYards = 5.0f;            // close enough to "here" to cast
constexpr std::uint32_t kMoveTimeoutMs = 45000;
constexpr std::uint32_t kMoveRepeatMs = 2500;  // the walk order is given again this often (follow or another rule may take over)
constexpr std::uint32_t kCastGraceMs = 5000;   // after the spell's cast time, before a cast counts as failed
constexpr std::uint8_t  kMaxCasts = 2;

enum class Phase : std::uint8_t { Moving, Casting, Done, Failed };

struct Job
{
    Phase phase = Phase::Moving;
    std::uint32_t started_ms = 0;
    std::uint32_t last_move_ms = 0;
    std::uint32_t cast_at_ms = 0;
    std::uint32_t cast_time_ms = 0;   // the spell's cast time
    std::uint8_t casts = 0;
    char const* reason = "";
};

enum class Action : std::uint8_t { None, Move, Cast, Done, Fail };

// One step of a job: `distance` from the bot to the place, `placed` whether the bot's feature now stands there, `casting` whether
// the bot is casting now. Elapsed times are taken with unsigned wrap-around (game time in ms).
inline Action Advance(Job& j, std::uint32_t now_ms, float distance, bool placed, bool casting)
{
    switch (j.phase)
    {
        case Phase::Moving:
            if (placed)
            {
                j.phase = Phase::Done;
                return Action::Done;
            }
            if (distance <= kPlaceYards)
            {
                j.phase = Phase::Casting;
                j.cast_at_ms = now_ms;
                j.casts = 1;
                return Action::Cast;
            }
            if (now_ms - j.started_ms > kMoveTimeoutMs)
            {
                j.phase = Phase::Failed;
                j.reason = "path";
                return Action::Fail;
            }
            if (j.last_move_ms == 0 || now_ms - j.last_move_ms >= kMoveRepeatMs)
            {
                j.last_move_ms = now_ms == 0 ? 1 : now_ms;
                return Action::Move;
            }
            return Action::None;
        case Phase::Casting:
            if (placed)
            {
                j.phase = Phase::Done;
                return Action::Done;
            }
            if (casting || now_ms - j.cast_at_ms <= j.cast_time_ms + kCastGraceMs)
                return Action::None;
            if (j.casts < kMaxCasts)
            {
                ++j.casts;
                j.cast_at_ms = now_ms;
                return Action::Cast;
            }
            j.phase = Phase::Failed;
            j.reason = "cast";
            return Action::Fail;
        default:
            return Action::None;
    }
}

} // namespace Playerbot::V2::RemoteCamp
