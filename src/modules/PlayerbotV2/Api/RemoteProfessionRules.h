// SPDX-License-Identifier: GPL-2.0-or-later
// RemoteProfessionRules - the pure part of the panel's profession manager (ForeverBots Remote, phase 4): how much of each reagent a
// set of crafts needs, how much is missing on the crafter, and which of the owner's other bots could hand over the rest. No engine
// types; tested in tests/game/ClassicRemoteProfession.cpp. The game side is Session/AddonRemote.cpp (PROF_REQ, MAT_FIND, CRAFT_PLAN,
// CRAFT_ORDER); recipes, reagents and the order itself are the bots' own (PlayerCraftOrders, SpellInfo).

#pragma once

#include <algorithm>
#include <cstdint>
#include <map>
#include <vector>

namespace Playerbot::V2::RemoteProfession {

constexpr std::uint32_t kMaxPlanItems = 8;    // recipes in one CRAFT_PLAN
constexpr std::uint32_t kMaxOrderItems = 20;  // what one craft order makes (PlayerCraftOrders kMaxItems)

struct Need
{
    std::uint32_t entry = 0;
    std::uint64_t count = 0;
};

// Casts for `wanted` items when one cast makes `yield` (rounded up). 0 wanted = 0 casts.
constexpr std::uint32_t CastsFor(std::uint32_t wanted, std::uint32_t yield)
{
    std::uint32_t const y = yield ? yield : 1u;
    return wanted ? (wanted + y - 1u) / y : 0u;
}

constexpr std::uint64_t Missing(std::uint64_t need, std::uint64_t have)
{
    return need > have ? need - have : 0u;
}

// Several recipes that share a reagent ask for it once, summed: the plan never asks twice for the same item. Ordered by entry.
inline std::vector<Need> Merge(std::vector<Need> const& needs)
{
    std::map<std::uint32_t, std::uint64_t> sum;
    for (Need const& n : needs)
        if (n.entry && n.count)
            sum[n.entry] += n.count;
    std::vector<Need> out;
    out.reserve(sum.size());
    for (auto const& [entry, count] : sum)
        out.push_back(Need{ entry, count });
    return out;
}

struct Holder
{
    std::uint64_t bot = 0;    // guid low
    std::uint64_t have = 0;   // what it can hand over now (its bags, not its bank)
};

struct Take
{
    std::uint64_t bot = 0;
    std::uint64_t count = 0;
};

struct Allocation
{
    std::vector<Take> takes;
    std::uint64_t unmet = 0;   // nobody has it
};

// Who hands over how much of `missing`: the fewest trades first (the biggest holder first; ties by the lower guid, so the answer is
// stable), never more than a holder has, nothing from a holder with none.
inline Allocation Allocate(std::uint64_t missing, std::vector<Holder> holders)
{
    Allocation a;
    std::sort(holders.begin(), holders.end(), [](Holder const& x, Holder const& y)
    {
        return x.have != y.have ? x.have > y.have : x.bot < y.bot;
    });
    for (Holder const& h : holders)
    {
        if (missing == 0)
            break;
        if (h.have == 0 || h.bot == 0)
            continue;
        std::uint64_t const take = std::min(missing, h.have);
        a.takes.push_back(Take{ h.bot, take });
        missing -= take;
    }
    a.unmet = missing;
    return a;
}

} // namespace Playerbot::V2::RemoteProfession
