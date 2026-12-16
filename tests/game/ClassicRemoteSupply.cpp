/*
 * This file is part of the TrinityCore Project. See AUTHORS file for Copyright information
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation; either version 2 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#include "tc_catch2.h"

#include "../../src/modules/PlayerbotV2/Api/RemoteSupplyRules.h"

#include <string>
#include <vector>

using namespace Playerbot::V2::RemoteSupply;

namespace {

constexpr uint32_t kIronBar = 3575, kCoarseStone = 2836, kHeavyLeather = 4234;

ItemNeed Need(uint32_t item, uint64_t per_set, uint64_t user, uint64_t price, uint32_t stack = 20)
{
    ItemNeed n;
    n.item = item;
    n.per_set = per_set;
    n.user = user;
    n.price_each = price;
    n.stack = stack;
    return n;
}

BotState Bot(uint64_t id, uint32_t free, uint64_t copper, std::map<uint32_t, uint64_t> have = {})
{
    BotState b;
    b.bot = id;
    b.free_slots = free;
    b.copper = copper;
    b.have = std::move(have);
    return b;
}

Line const& LineOf(Plan const& p, uint32_t item)
{
    for (Line const& l : p.lines)
        if (l.item == item)
            return l;
    static Line const none;
    return none;
}

} // namespace

TEST_CASE("RemoteSupply: the reserve multiplies the need (specification example)", "[remotesupply]")
{
    Limits lim;   // default 3x
    Plan const p = MakePlan({ Need(kIronBar, 4, 1, 0), Need(kCoarseStone, 2, 1, 0), Need(kHeavyLeather, 3, 1, 0) },
        { Bot(1, 10, 0) }, lim);
    CHECK(LineOf(p, kIronBar).target == 12);
    CHECK(LineOf(p, kCoarseStone).target == 6);
    CHECK(LineOf(p, kHeavyLeather).target == 9);

    lim.reserve = 1;
    CHECK(LineOf(MakePlan({ Need(kIronBar, 4, 1, 0) }, { Bot(1, 10, 0) }, lim), kIronBar).target == 4);
    lim.reserve = 2;
    CHECK(LineOf(MakePlan({ Need(kIronBar, 4, 1, 0) }, { Bot(1, 10, 0) }, lim), kIronBar).target == 8);
    CHECK(ClampReserve(0) == 3);
    CHECK(ClampReserve(7) == 3);
}

TEST_CASE("RemoteSupply: what the bots carry is counted, only the rest is bought", "[remotesupply]")
{
    Limits lim;
    // target 12: the user has 5, bot 2 has 4 to hand over, 3 are bought
    Plan const p = MakePlan({ Need(kIronBar, 4, 1, 100) }, { Bot(1, 10, 100000, { { kIronBar, 5 } }), Bot(2, 10, 0, { { kIronBar, 4 } }) }, lim);
    Line const& l = LineOf(p, kIronBar);
    CHECK(l.have_user == 5);
    CHECK(l.have_all == 9);
    REQUIRE(l.transfers.size() == 1);
    CHECK(l.transfers[0].bot == 2);
    CHECK(l.transfer_total == 4);
    CHECK(l.buy_bot == 1);
    CHECK(l.buy_count == 3);
    CHECK(l.cost == 300);
    CHECK(l.unmet == 0);
    CHECK(p.cost == 300);
}

TEST_CASE("RemoteSupply: enough already carried buys nothing", "[remotesupply]")
{
    Plan const p = MakePlan({ Need(kIronBar, 4, 1, 100) }, { Bot(1, 10, 100000, { { kIronBar, 20 } }) }, Limits{});
    Line const& l = LineOf(p, kIronBar);
    CHECK(l.buy_count == 0);
    CHECK(l.transfers.empty());
    CHECK(static_cast<char>(l.source) == 'h');
    CHECK(p.cost == 0);
}

TEST_CASE("RemoteSupply: the gold limit cuts the buy to whole items", "[remotesupply]")
{
    Limits lim;
    lim.max_copper = 550;
    Plan const p = MakePlan({ Need(kIronBar, 4, 1, 100) }, { Bot(1, 10, 100000) }, lim);
    Line const& l = LineOf(p, kIronBar);
    CHECK(l.buy_count == 5);
    CHECK(l.unmet == 7);
    CHECK(std::string(l.trimmed) == "gold");
    CHECK(p.cost <= 550);
}

TEST_CASE("RemoteSupply: the stack limit holds over the whole plan", "[remotesupply]")
{
    Limits lim;
    lim.reserve = 1;
    lim.max_stacks = 1;
    Plan const p = MakePlan({ Need(kIronBar, 30, 1, 1), Need(kCoarseStone, 5, 1, 1) }, { Bot(1, 10, 100000) }, lim);
    // items are planned by item id: the Coarse Stone (2836) takes the one stack, nothing is left for the Iron Bars (3575)
    CHECK(LineOf(p, kCoarseStone).buy_count == 5);
    CHECK(LineOf(p, kIronBar).buy_count == 0);
    CHECK(std::string(LineOf(p, kIronBar).trimmed) == "stacks");
    CHECK(p.stacks == 1);

    Plan const one = MakePlan({ Need(kIronBar, 30, 1, 1) }, { Bot(1, 10, 100000) }, lim);
    CHECK(LineOf(one, kIronBar).buy_count == 20);           // one stack of 20
    CHECK(std::string(LineOf(one, kIronBar).trimmed) == "stacks");
}

TEST_CASE("RemoteSupply: a full user hands the buy to a bot with room", "[remotesupply]")
{
    Limits lim;
    lim.reserve = 1;
    Plan const p = MakePlan({ Need(kIronBar, 40, 1, 10) }, { Bot(1, 0, 100000), Bot(2, 1, 100000), Bot(3, 5, 100000) }, lim);
    Line const& l = LineOf(p, kIronBar);
    CHECK(l.buy_bot == 3);
    CHECK(l.buy_count == 40);
}

TEST_CASE("RemoteSupply: nobody with room or gold buys what fits", "[remotesupply]")
{
    Limits lim;
    lim.reserve = 1;
    Plan const p = MakePlan({ Need(kIronBar, 100, 1, 10) }, { Bot(1, 2, 100000) }, lim);
    Line const& l = LineOf(p, kIronBar);
    CHECK(l.buy_count == 40);   // two stacks of 20
    CHECK(l.unmet == 60);
    CHECK(std::string(l.trimmed) == "room");
}

TEST_CASE("RemoteSupply: what nobody sells is gathered, crafted or reported", "[remotesupply]")
{
    Limits lim;
    ItemNeed herb = Need(2447, 2, 1, 0);
    herb.gatherable = true;
    ItemNeed bar = Need(kIronBar, 2, 1, 0);
    bar.craftable = true;
    ItemNeed rare = Need(12345, 1, 1, 0);
    Plan const p = MakePlan({ herb, bar, rare }, { Bot(1, 10, 0) }, lim);
    CHECK(static_cast<char>(LineOf(p, 2447).source) == 'g');
    CHECK(static_cast<char>(LineOf(p, kIronBar).source) == 'c');
    CHECK(static_cast<char>(LineOf(p, 12345).source) == 'n');
    CHECK(LineOf(p, 12345).unmet == 3);
}

TEST_CASE("RemoteSupply: a vendor run walks, buys, walks back", "[remotesupply]")
{
    Run r;
    r.legs = 2;
    r.started_ms = r.leg_started_ms = 1000;
    CHECK(AdvanceRun(r, 1000, 200.0f) == RunAction::Move);
    CHECK(AdvanceRun(r, 2000, 150.0f) == RunAction::None);
    CHECK(AdvanceRun(r, 4000, 3.0f) == RunAction::Buy);
    CHECK(AdvanceRun(r, 5000, 3.0f) == RunAction::None);    // the buy orders go through
    CHECK(AdvanceRun(r, 6000, 3.0f) == RunAction::Check);
    CHECK(r.phase == RunPhase::ToVendor);
    CHECK(r.leg == 1);
    CHECK(AdvanceRun(r, 6000, 50.0f) == RunAction::Move);
    CHECK(AdvanceRun(r, 9000, 2.0f) == RunAction::Buy);
    CHECK(AdvanceRun(r, 11000, 2.0f) == RunAction::Check);
    CHECK(r.phase == RunPhase::Return);
    CHECK(AdvanceRun(r, 11000, 80.0f) == RunAction::Move);
    CHECK(AdvanceRun(r, 20000, 6.0f) == RunAction::Done);
    CHECK(r.phase == RunPhase::Done);
}

TEST_CASE("RemoteSupply: no endless walking", "[remotesupply]")
{
    Run r;
    r.legs = 1;
    CHECK(AdvanceRun(r, 0, 300.0f) == RunAction::Move);
    CHECK(AdvanceRun(r, kLegTimeoutMs + 1, 300.0f) == RunAction::Fail);
    CHECK(std::string(r.reason) == "path");

    Run back;
    back.legs = 0;
    CHECK(AdvanceRun(back, 0, 300.0f) == RunAction::Move);
    CHECK(AdvanceRun(back, kLegTimeoutMs + 1, 300.0f) == RunAction::Done);
    CHECK(std::string(back.reason) == "noreturn");
}
