// SPDX-License-Identifier: GPL-2.0-or-later
// RemotePrepRules - the pure rules of Prepare for Adventure and of the camp's status (ForeverBots Remote, phase 7).
//
// No game types: the world-thread glue (Session/RemotePrep.cpp) reads a bot into Facts, these rules say what it lacks, what of
// that the bots can fetch themselves (repair, buy at a vendor of this map) and what stays for you (bag room, tools, materials
// nobody sells). The thresholds and the amounts bought are the panel's existing Repair / Buy Food / Buy Pots / Buy Bandages
// (buyfood 20, buypot 5, buybandage 10): a kind is bought up to that amount once the bot has less than half of it.

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

namespace Playerbot::V2::RemotePrep {

// ---- consumables ----------------------------------------------------------------------------------------------------------
enum class Kind : std::uint8_t { Food, Drink, HealPot, ManaPot, Bandage };
constexpr std::size_t kKinds = 5;

constexpr char const* KindWord(Kind k)
{
    switch (k)
    {
        case Kind::Food:    return "food";
        case Kind::Drink:   return "drink";
        case Kind::HealPot: return "healpot";
        case Kind::ManaPot: return "manapot";
        case Kind::Bandage: return "bandage";
    }
    return "?";
}

// Buy up to `stock`; it is short below `low`.
struct Want
{
    std::uint32_t low = 0;
    std::uint32_t stock = 0;
};

// The amounts of the existing buy commands (BotCommandParser: buyfood 20, buypot 5, buybandage 10); drinks as food, mana
// potions as healing potions.
constexpr std::array<Want, kKinds> kWants{ { { 10, 20 }, { 10, 20 }, { 3, 5 }, { 3, 5 }, { 5, 10 } } };

constexpr std::uint8_t kMinDurabilityPct = 50;   // below this the gear needs a repair (the panel's Repair)
constexpr std::uint32_t kMinFreeSlots = 4;       // room for loot on the way

// ---- one bot --------------------------------------------------------------------------------------------------------------
struct Facts
{
    std::uint8_t durability_pct = 100;            // the worst worn item (100 when nothing worn has durability)
    bool broken = false;                          // a worn item at 0
    std::uint64_t repair_cost = 0;                // copper
    std::array<std::uint32_t, kKinds> have{};     // usable ones carried, by Kind
    std::array<bool, kKinds> sold{};              // a vendor of this map sells a usable one (within the vendor range)
    bool uses_mana = false;                       // drinks and mana potions are only wanted then
    bool first_aid = false;                       // bandages are only wanted when it can use them
    bool repairer = false;                        // a repair vendor of this map is reachable
    std::uint32_t free_slots = 0;
    std::uint64_t copper = 0;
    std::uint32_t tools_missing = 0;              // tools of its own professions it does not carry
    std::uint32_t camp_missing = 0;               // camp features it is responsible for and cannot place (camp status missing)
};

enum class Check : std::uint8_t { Repair, Food, Drink, HealPot, ManaPot, Bandage, BagRoom, Tools, Camp };
constexpr std::size_t kChecks = 9;

constexpr char const* CheckWord(Check c)
{
    switch (c)
    {
        case Check::Repair:  return "repair";
        case Check::Food:    return "food";
        case Check::Drink:   return "drink";
        case Check::HealPot: return "healpot";
        case Check::ManaPot: return "manapot";
        case Check::Bandage: return "bandage";
        case Check::BagRoom: return "bagroom";
        case Check::Tools:   return "tools";
        case Check::Camp:    return "camp";
    }
    return "?";
}

constexpr Check CheckOf(Kind k) { return Check(std::uint8_t(k) + 1); }

// How a check stands: ok, fetch (the bot fixes it itself: repair or buy), you (nothing the bot can do: bag room, tools, a
// vendor nobody of this map has, no gold).
enum class Mark : std::uint8_t { Ok, Fetch, You, Skip };   // Skip: not wanted for this bot (no mana, no First Aid)

constexpr char MarkChar(Mark m)
{
    switch (m)
    {
        case Mark::Ok:    return 'o';
        case Mark::Fetch: return 'f';
        case Mark::You:   return 'y';
        case Mark::Skip:  return '-';
    }
    return '?';
}

struct Order
{
    bool repair = false;
    std::array<std::uint32_t, kKinds> buy{};     // how many of each kind to buy
};

struct Report
{
    std::array<Mark, kChecks> marks{};
    Order order;                                 // what a PREP_RUN would have the bot fetch
    char const* gold = "";                       // "gold" when its copper does not cover the repair
};

inline bool Wanted(Facts const& f, Kind k)
{
    switch (k)
    {
        case Kind::Drink:
        case Kind::ManaPot: return f.uses_mana;
        case Kind::Bandage: return f.first_aid;
        default:            return true;
    }
}

inline Report Assess(Facts const& f, std::uint8_t min_dur_pct = kMinDurabilityPct, std::uint32_t min_free = kMinFreeSlots)
{
    Report r;
    // repair: what the panel's Repair does, at a repair vendor of this map
    bool const worn = f.broken || f.durability_pct < min_dur_pct;
    Mark& rep = r.marks[std::size_t(Check::Repair)];
    if (!worn)
        rep = Mark::Ok;
    else if (!f.repairer)
        rep = Mark::You;
    else if (f.copper < f.repair_cost)
    {
        rep = Mark::You;
        r.gold = "gold";
    }
    else
    {
        rep = Mark::Fetch;
        r.order.repair = true;
    }
    // consumables: Buy Food / Buy Pots / Buy Bandages, up to their amounts
    for (std::size_t i = 0; i < kKinds; ++i)
    {
        Kind const k = Kind(i);
        Mark& m = r.marks[std::size_t(CheckOf(k))];
        if (!Wanted(f, k))
        {
            m = Mark::Skip;
            continue;
        }
        if (f.have[i] >= kWants[i].low)
        {
            m = Mark::Ok;
            continue;
        }
        if (!f.sold[i])
        {
            m = Mark::You;
            continue;
        }
        m = Mark::Fetch;
        r.order.buy[i] = kWants[i].stock - f.have[i];
    }
    r.marks[std::size_t(Check::BagRoom)] = f.free_slots >= min_free ? Mark::Ok : Mark::You;
    r.marks[std::size_t(Check::Tools)] = f.tools_missing == 0 ? Mark::Ok : Mark::You;
    r.marks[std::size_t(Check::Camp)] = f.camp_missing == 0 ? Mark::Ok : Mark::You;
    return r;
}

inline bool Any(Report const& r, Mark m)
{
    return std::any_of(r.marks.begin(), r.marks.end(), [m](Mark x) { return x == m; });
}

inline bool HasOrder(Order const& o)
{
    return o.repair || std::any_of(o.buy.begin(), o.buy.end(), [](std::uint32_t n) { return n != 0; });
}

// Bag slots the buys take at most (stacks, one kind may need two when its stack is small): the run is refused for a bot with
// less room than that, so nothing is bought into a full bag.
inline std::uint32_t SlotsFor(Order const& o, std::array<std::uint32_t, kKinds> const& stack)
{
    std::uint32_t slots = 0;
    for (std::size_t i = 0; i < kKinds; ++i)
        if (o.buy[i])
        {
            std::uint32_t const s = std::max<std::uint32_t>(stack[i], 1);
            slots += (o.buy[i] + s - 1) / s;
        }
    return slots;
}

// ---- the camp's status (spec section 9) -----------------------------------------------------------------------------------
enum class CampState : std::uint8_t { Ready, PrepRequired, ResupplyRequired, MissingMaterials, FullyEquipped };

constexpr char const* CampWord(CampState s)
{
    switch (s)
    {
        case CampState::Ready:            return "ready";
        case CampState::PrepRequired:     return "preparation";
        case CampState::ResupplyRequired: return "resupply";
        case CampState::MissingMaterials: return "missing";
        case CampState::FullyEquipped:    return "equipped";
    }
    return "?";
}

struct CampFacts
{
    std::uint32_t bots_fetch = 0;      // bots with a check the bot can fix itself (repair, buy)
    std::uint32_t bots_you = 0;        // bots with a check only you can fix (bag room, tools, no vendor, gold)
    bool plan_known = false;           // a supply plan was asked for (SUPPLY_PLAN) and is not too old
    std::uint32_t plan_supply = 0;     // its lines that hand-overs or buys still fill
    std::uint32_t plan_unmet = 0;      // its lines missing even after those (gather, craft, nobody sells it, a limit)
    bool fire = false;                 // a campfire where you stand
    std::uint32_t wanted = 0;          // the plan's camp features
    std::uint32_t wanted_placed = 0;   // of those, standing at your fire
};

// The worst first: materials nobody can fetch, then what a supply run fetches, then the bots' own preparation; with all of
// that done the camp is ready, and equipped when the fire burns and every feature of the plan stands at it. A bot short of
// what only you can give (bags, tools) also keeps it at Preparation Required.
inline CampState Decide(CampFacts const& f)
{
    if (f.plan_known && f.plan_unmet)
        return CampState::MissingMaterials;
    if (f.plan_known && f.plan_supply)
        return CampState::ResupplyRequired;
    if (f.bots_fetch || f.bots_you)
        return CampState::PrepRequired;
    if (f.fire && f.wanted && f.wanted_placed >= f.wanted)
        return CampState::FullyEquipped;
    return CampState::Ready;
}

// ---- the preparation run's stops ------------------------------------------------------------------------------------------
constexpr std::size_t kMaxStops = 6;   // vendors one bot visits on one run (a kind no stop sells is left out)

} // namespace Playerbot::V2::RemotePrep
