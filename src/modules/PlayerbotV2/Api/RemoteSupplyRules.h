// SPDX-License-Identifier: GPL-2.0-or-later
// RemoteSupplyRules - the pure part of the camp supply (ForeverBots Remote, phase 6): the material list for the chosen camp
// features times the reserve (1x / 2x / 3x), what the bots already carry counted in, who hands over what, who buys the rest within
// the gold and stack limits, what is left to gather or craft, and the steps of one bot's vendor run (walk there, buy, walk back,
// with time limits). No engine types; tested in tests/game/ClassicRemoteSupply.cpp. The game side is Session/RemoteSupply.cpp.

#pragma once

#include "RemoteProfessionRules.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <vector>

namespace Playerbot::V2::RemoteSupply {

constexpr std::uint8_t kMinReserve = 1;
constexpr std::uint8_t kMaxReserve = 3;
constexpr std::uint8_t kDefaultReserve = 3;   // the specification's default

constexpr std::uint8_t ClampReserve(std::uint32_t r)
{
    return r < kMinReserve ? kDefaultReserve : (r > kMaxReserve ? kMaxReserve : std::uint8_t(r));
}

constexpr std::uint32_t StacksFor(std::uint64_t count, std::uint32_t stack_size)
{
    std::uint32_t const s = stack_size ? stack_size : 1u;
    return std::uint32_t((count + s - 1u) / s);
}

// One material of the chosen features (all features that need it summed: asked for once).
struct ItemNeed
{
    std::uint32_t item = 0;
    std::uint64_t per_set = 0;       // for one of each chosen feature
    std::uint64_t user = 0;          // the bot that places the feature that uses it (it should carry it), 0 = any
    std::uint32_t stack = 1;         // max stack size
    std::uint64_t price_each = 0;    // copper per item at the vendor chosen for it, 0 = no vendor reachable sells it
    bool gatherable = false;         // one of your bots has the gathering skill whose nodes or skins give it
    bool craftable = false;          // one of your bots knows a recipe that makes it
};

struct BotState
{
    std::uint64_t bot = 0;
    std::uint32_t free_slots = 0;
    std::uint64_t copper = 0;
    std::map<std::uint32_t, std::uint64_t> have;   // what it carries and could hand over (bags, not bound)
};

struct Limits
{
    std::uint8_t reserve = kDefaultReserve;
    std::uint64_t max_copper = 0;    // for the whole plan, 0 = no limit
    std::uint32_t max_stacks = 0;    // stacks bought in the whole plan, 0 = no limit
};

enum class Source : char { Have = 'h', Transfer = 't', Vendor = 'v', Gather = 'g', Craft = 'c', None = 'n' };

struct Line
{
    std::uint32_t item = 0;
    std::uint64_t per_set = 0;
    std::uint64_t target = 0;        // per_set * reserve
    std::uint64_t user = 0;
    std::uint64_t have_user = 0;
    std::uint64_t have_all = 0;      // all bots together
    std::vector<RemoteProfession::Take> transfers;   // from other bots to the user
    std::uint64_t transfer_total = 0;
    std::uint64_t buy_bot = 0;
    std::uint64_t buy_count = 0;
    std::uint64_t cost = 0;
    std::uint64_t unmet = 0;         // still missing after hand-overs and buying
    Source source = Source::Have;    // where the rest comes from (the first that applies)
    char const* trimmed = "";        // "gold", "stacks", "room": the buy was cut by a limit
};

struct Plan
{
    std::vector<Line> lines;
    std::uint64_t cost = 0;
    std::uint32_t stacks = 0;
};

namespace detail {

inline std::uint64_t HaveOf(BotState const& b, std::uint32_t item)
{
    auto it = b.have.find(item);
    return it == b.have.end() ? 0u : it->second;
}

} // namespace detail

// The whole plan. `needs` merged by item (RemoteProfession::Merge first); `bots` are your bots online now. Buying goes to the user of
// the material when it has the room and the gold, else to the bot with the most room that has the gold; the limits cut what is
// bought (whole items), the plan never buys more than is missing.
inline Plan MakePlan(std::vector<ItemNeed> needs, std::vector<BotState> bots, Limits const& limits)
{
    Plan plan;
    std::uint8_t const reserve = ClampReserve(limits.reserve);
    std::sort(needs.begin(), needs.end(), [](ItemNeed const& a, ItemNeed const& b) { return a.item < b.item; });
    auto bot_ref = [&](std::uint64_t id) -> BotState*
    {
        for (BotState& b : bots)
            if (b.bot == id)
                return &b;
        return nullptr;
    };

    for (ItemNeed const& n : needs)
    {
        if (!n.item || !n.per_set)
            continue;
        Line l;
        l.item = n.item;
        l.per_set = n.per_set;
        l.target = n.per_set * reserve;
        l.user = n.user;
        for (BotState const& b : bots)
            l.have_all += detail::HaveOf(b, n.item);
        BotState const* user = bot_ref(n.user);
        l.have_user = user ? detail::HaveOf(*user, n.item) : 0u;
        std::uint64_t missing = RemoteProfession::Missing(l.target, user ? l.have_user : l.have_all);

        // What other bots carry goes to the user (no buying what the group already has).
        if (missing && user)
        {
            std::vector<RemoteProfession::Holder> holders;
            for (BotState const& b : bots)
                if (b.bot != n.user)
                    if (std::uint64_t const h = detail::HaveOf(b, n.item))
                        holders.push_back({ b.bot, h });
            RemoteProfession::Allocation const a = RemoteProfession::Allocate(missing, holders);
            l.transfers = a.takes;
            for (RemoteProfession::Take const& t : a.takes)
                l.transfer_total += t.count;
            missing = a.unmet;
        }

        if (missing && n.price_each)
        {
            std::uint64_t count = missing;
            // limits: gold for the whole plan, then stacks for the whole plan
            if (limits.max_copper)
            {
                std::uint64_t const left = limits.max_copper > plan.cost ? limits.max_copper - plan.cost : 0u;
                if (count * n.price_each > left)
                {
                    count = left / n.price_each;
                    l.trimmed = "gold";
                }
            }
            if (limits.max_stacks)
            {
                std::uint32_t const left = limits.max_stacks > plan.stacks ? limits.max_stacks - plan.stacks : 0u;
                if (StacksFor(count, n.stack) > left)
                {
                    count = std::min<std::uint64_t>(count, std::uint64_t(left) * std::max<std::uint32_t>(n.stack, 1u));
                    l.trimmed = "stacks";
                }
            }
            // who buys: the user if it has room and gold, else the bot with the most room that has the gold
            BotState* buyer = nullptr;
            auto fits = [&](BotState const& b, std::uint64_t c)
            {
                return b.free_slots >= StacksFor(c, n.stack) && b.copper >= c * n.price_each;
            };
            if (count)
            {
                if (BotState* u = bot_ref(n.user); u && fits(*u, count))
                    buyer = u;
                else
                    for (BotState& b : bots)
                        if (fits(b, count) && (!buyer || b.free_slots > buyer->free_slots ||
                            (b.free_slots == buyer->free_slots && b.bot < buyer->bot)))
                            buyer = &b;
                if (!buyer)
                {
                    // nobody can take it all: the one with the most room buys what fits its room and gold
                    for (BotState& b : bots)
                        if (!buyer || b.free_slots > buyer->free_slots || (b.free_slots == buyer->free_slots && b.bot < buyer->bot))
                            buyer = &b;
                    if (buyer)
                    {
                        std::uint64_t const by_room = std::uint64_t(buyer->free_slots) * std::max<std::uint32_t>(n.stack, 1u);
                        std::uint64_t const by_gold = buyer->copper / n.price_each;
                        std::uint64_t const can = std::min({ count, by_room, by_gold });
                        if (can < count)
                            l.trimmed = "room";
                        count = can;
                    }
                }
            }
            if (buyer && count)
            {
                l.buy_bot = buyer->bot;
                l.buy_count = count;
                l.cost = count * n.price_each;
                std::uint32_t const st = StacksFor(count, n.stack);
                buyer->free_slots -= std::min(buyer->free_slots, st);
                buyer->copper -= l.cost;
                plan.cost += l.cost;
                plan.stacks += st;
                missing -= count;
            }
        }
        l.unmet = missing;
        if (!l.unmet)
            l.source = l.buy_count ? Source::Vendor : l.transfer_total ? Source::Transfer : Source::Have;
        else
            // what is still missing: gathered or crafted when a bot can, else it stays the vendor's (cut by a limit) or nobody's
            l.source = n.gatherable ? Source::Gather : n.craftable ? Source::Craft : l.buy_count ? Source::Vendor : Source::None;
        plan.lines.push_back(std::move(l));
    }
    return plan;
}

// ---- one bot's vendor run ------------------------------------------------------------------------------------------------
constexpr float kVendorYards = 4.5f;              // in reach to buy (INTERACTION_DISTANCE is 5)
constexpr float kReturnYards = 10.0f;             // back with you
constexpr std::uint32_t kLegTimeoutMs = 180000;   // one walk (to a vendor or back)
constexpr std::uint32_t kRunTimeoutMs = 600000;   // the whole run
constexpr std::uint32_t kMoveRepeatMs = 2500;
constexpr std::uint32_t kBuyWaitMs = 2000;        // for the buy orders to go through before the next leg

enum class RunPhase : std::uint8_t { ToVendor, Buying, Return, Done, Failed };
enum class RunAction : std::uint8_t { None, Move, Buy, Check, Done, Fail };

struct Run
{
    RunPhase phase = RunPhase::ToVendor;
    std::uint32_t legs = 0;          // vendors to visit
    std::uint32_t leg = 0;
    std::uint32_t started_ms = 0;
    std::uint32_t leg_started_ms = 0;
    std::uint32_t last_move_ms = 0;
    std::uint32_t bought_ms = 0;
    char const* reason = "";
};

// One step: `distance` to the current goal (the vendor of this leg, or you on the way back). Check = the leg's buying is done,
// count what came in (then the run goes on to the next vendor or back).
inline RunAction AdvanceRun(Run& r, std::uint32_t now_ms, float distance)
{
    auto fail = [&](char const* why)
    {
        r.phase = RunPhase::Failed;
        r.reason = why;
        return RunAction::Fail;
    };
    auto move = [&]()
    {
        if (r.last_move_ms == 0 || now_ms - r.last_move_ms >= kMoveRepeatMs)
        {
            r.last_move_ms = now_ms == 0 ? 1 : now_ms;
            return RunAction::Move;
        }
        return RunAction::None;
    };
    if ((r.phase == RunPhase::ToVendor || r.phase == RunPhase::Buying) && now_ms - r.started_ms > kRunTimeoutMs)
        return fail("time");
    switch (r.phase)
    {
        case RunPhase::ToVendor:
            if (r.legs == 0)
            {
                r.phase = RunPhase::Return;
                r.leg_started_ms = now_ms;
                r.last_move_ms = 0;
                return move();
            }
            if (distance <= kVendorYards)
            {
                r.phase = RunPhase::Buying;
                r.bought_ms = now_ms;
                return RunAction::Buy;
            }
            if (now_ms - r.leg_started_ms > kLegTimeoutMs)
                return fail("path");
            return move();
        case RunPhase::Buying:
            if (now_ms - r.bought_ms < kBuyWaitMs)
                return RunAction::None;
            ++r.leg;
            r.leg_started_ms = now_ms;
            r.last_move_ms = 0;
            r.phase = r.leg < r.legs ? RunPhase::ToVendor : RunPhase::Return;
            return RunAction::Check;
        case RunPhase::Return:
            if (distance <= kReturnYards)
            {
                r.phase = RunPhase::Done;
                return RunAction::Done;
            }
            if (now_ms - r.leg_started_ms > kLegTimeoutMs)
            {
                // what was bought stays bought; the bot just did not make it back (its follow takes over)
                r.phase = RunPhase::Done;
                r.reason = "noreturn";
                return RunAction::Done;
            }
            return move();
        default:
            return RunAction::None;
    }
}

} // namespace Playerbot::V2::RemoteSupply
