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

// The test scenarios of the ForeverBots Remote specification (section 14), numbered as there, on the pure rules of the camp
// manager, the camp supply and Prepare for Adventure. What needs a running world (a bot disconnecting mid-run, the cancel itself)
// is in the in-game checklists of the phase docs; here only its pure part (a run that hears nothing ends, a token runs once).

#include "tc_catch2.h"

#include "../../src/modules/PlayerbotV2/Api/RemoteCampRules.h"
#include "../../src/modules/PlayerbotV2/Api/RemoteInventoryRules.h"
#include "../../src/modules/PlayerbotV2/Api/RemotePrepRules.h"
#include "../../src/modules/PlayerbotV2/Api/RemoteSupplyRules.h"

#include <string>
#include <vector>

namespace RC = Playerbot::V2::RemoteCamp;
namespace RS = Playerbot::V2::RemoteSupply;
namespace RP = Playerbot::V2::RemoteProfession;
namespace RX = Playerbot::V2::RemotePrep;
namespace RI = Playerbot::V2::RemoteInventory;

namespace {

constexpr uint32_t kCloth = 2589, kWood = 4470, kFlint = 4471;   // Linen Cloth, Simple Wood, Flint and Tinder

RS::ItemNeed Need(uint32_t item, uint64_t per_set, uint64_t user, uint64_t price, uint32_t stack = 20)
{
    RS::ItemNeed n;
    n.item = item;
    n.per_set = per_set;
    n.user = user;
    n.price_each = price;
    n.stack = stack;
    return n;
}

RS::BotState Bot(uint64_t id, uint32_t slots, uint64_t copper, std::map<uint32_t, uint64_t> have = {})
{
    RS::BotState b;
    b.bot = id;
    b.free_slots = slots;
    b.copper = copper;
    b.have = std::move(have);
    return b;
}

RS::Limits Reserve(uint8_t r)
{
    RS::Limits l;
    l.reserve = r;
    return l;
}

// A bot that knows the feature, has it all, your fire with room, close by.
RC::Facts CampReady()
{
    RC::Facts f;
    f.knows = true;
    f.fire_near_you = true;
    f.bot_in_reach = true;
    return f;
}

RS::Run OneLeg(uint32_t start)
{
    RS::Run r;
    r.legs = 1;
    r.started_ms = r.leg_started_ms = start;
    return r;
}

} // namespace

TEST_CASE("Scenario 1: a bot carries all camping materials", "[remotescenario]")
{
    // 2 per set at 3x = 6, the placing bot carries 6: nothing handed over, nothing bought
    RS::Plan const p = RS::MakePlan({ Need(kWood, 2, 1, 10) }, { Bot(1, 10, 1000, { { kWood, 6 } }) }, Reserve(3));
    REQUIRE(p.lines.size() == 1);
    REQUIRE(p.lines[0].unmet == 0);
    REQUIRE(p.lines[0].buy_count == 0);
    REQUIRE(p.lines[0].transfer_total == 0);
    REQUIRE(p.lines[0].source == RS::Source::Have);
    REQUIRE(p.cost == 0);
    REQUIRE(RC::Decide(CampReady()).status == RC::Status::ReadyToPlace);
}

TEST_CASE("Scenario 2: a bot carries only part of the materials", "[remotescenario]")
{
    RS::Plan const p = RS::MakePlan({ Need(kWood, 2, 1, 10) }, { Bot(1, 10, 1000, { { kWood, 2 } }) }, Reserve(3));
    REQUIRE(p.lines[0].buy_bot == 1);
    REQUIRE(p.lines[0].buy_count == 4);      // only the rest
    REQUIRE(p.lines[0].cost == 40);
    REQUIRE(p.lines[0].source == RS::Source::Vendor);
}

TEST_CASE("Scenario 3: the materials are spread over several bots", "[remotescenario]")
{
    RS::Plan const p = RS::MakePlan({ Need(kWood, 2, 1, 10) },
        { Bot(1, 10, 1000, { { kWood, 1 } }), Bot(2, 10, 1000, { { kWood, 3 } }), Bot(3, 10, 1000, { { kWood, 2 } }) }, Reserve(3));
    RS::Line const& l = p.lines[0];
    REQUIRE(l.have_all == 6);
    REQUIRE(l.transfer_total == 5);          // to the placing bot, the biggest holder first
    REQUIRE(l.transfers.size() == 2);
    REQUIRE(l.transfers[0].bot == 2);
    REQUIRE(l.transfers[0].count == 3);
    REQUIRE(l.transfers[1].bot == 3);
    REQUIRE(l.transfers[1].count == 2);
    REQUIRE(l.buy_count == 0);               // nothing bought that the group has
    REQUIRE(l.source == RS::Source::Transfer);
}

TEST_CASE("Scenario 4: the materials are missing completely", "[remotescenario]")
{
    RS::Plan const p = RS::MakePlan({ Need(kWood, 2, 1, 0) }, { Bot(1, 10, 1000) }, Reserve(3));
    REQUIRE(p.lines[0].unmet == 6);
    REQUIRE(p.lines[0].source == RS::Source::None);
    RC::Facts f = CampReady();
    f.reagents_ok = false;
    REQUIRE(RC::Decide(f).status == RC::Status::MissingMaterials);
}

TEST_CASE("Scenario 5: a vendor right next to the bot", "[remotescenario]")
{
    RS::Run r = OneLeg(1000);
    REQUIRE(RS::AdvanceRun(r, 1000, 3.0f) == RS::RunAction::Buy);   // in reach: buys at once, no walk
}

TEST_CASE("Scenario 6: the vendor is farther away", "[remotescenario]")
{
    RS::Run r = OneLeg(1000);
    REQUIRE(RS::AdvanceRun(r, 1000, 600.0f) == RS::RunAction::Move);
    REQUIRE(RS::AdvanceRun(r, 2000, 550.0f) == RS::RunAction::None);       // the walk order is not repeated every tick
    REQUIRE(RS::AdvanceRun(r, 1000 + RS::kMoveRepeatMs, 500.0f) == RS::RunAction::Move);
    REQUIRE(RS::AdvanceRun(r, 120000, 4.0f) == RS::RunAction::Buy);         // arrives within the leg's time

    RS::Run lost = OneLeg(1000);
    RS::AdvanceRun(lost, 1000, 900.0f);
    REQUIRE(RS::AdvanceRun(lost, 1000 + RS::kLegTimeoutMs + 1, 800.0f) == RS::RunAction::Fail);
    REQUIRE(std::string(lost.reason) == "path");                            // no endless walking
}

TEST_CASE("Scenario 7: the vendor does not sell every material", "[remotescenario]")
{
    RS::Plan const p = RS::MakePlan({ Need(kWood, 2, 1, 10), Need(kFlint, 1, 1, 0) }, { Bot(1, 10, 1000) }, Reserve(3));
    REQUIRE(p.lines.size() == 2);
    RS::Line const& wood = p.lines[0].item == kWood ? p.lines[0] : p.lines[1];
    RS::Line const& flint = p.lines[0].item == kFlint ? p.lines[0] : p.lines[1];
    REQUIRE(wood.buy_count == 6);
    REQUIRE(wood.source == RS::Source::Vendor);
    REQUIRE(flint.buy_count == 0);
    REQUIRE(flint.unmet == 3);
    REQUIRE(flint.source == RS::Source::None);   // reported, not invented
}

TEST_CASE("Scenario 8: a bot does not have enough gold", "[remotescenario]")
{
    // 6 wanted at 10 copper, the only bot has 25: it buys the 2 it can pay, 4 stay missing
    RS::Plan const p = RS::MakePlan({ Need(kWood, 2, 1, 10) }, { Bot(1, 10, 25) }, Reserve(3));
    REQUIRE(p.lines[0].buy_count == 2);
    REQUIRE(p.lines[0].cost == 20);
    REQUIRE(p.lines[0].unmet == 4);
    REQUIRE(std::string(p.lines[0].trimmed) == "room");

    // Prepare for Adventure: a repair it cannot pay is left to you
    RX::Facts f;
    f.durability_pct = 10;
    f.repairer = true;
    f.repair_cost = 5000;
    f.copper = 100;
    f.free_slots = 10;
    RX::Report const r = RX::Assess(f);
    REQUIRE(r.marks[size_t(RX::Check::Repair)] == RX::Mark::You);
    REQUIRE(std::string(r.gold) == "gold");
    REQUIRE_FALSE(r.order.repair);
}

TEST_CASE("Scenario 9: a bot has no free bag slot", "[remotescenario]")
{
    // the placing bot is full: a bot with room buys it
    RS::Plan p = RS::MakePlan({ Need(kWood, 2, 1, 10) }, { Bot(1, 0, 1000), Bot(2, 5, 1000) }, Reserve(3));
    REQUIRE(p.lines[0].buy_bot == 2);
    REQUIRE(p.lines[0].buy_count == 6);
    // all bots full: nothing is bought into a full bag
    p = RS::MakePlan({ Need(kWood, 2, 1, 10) }, { Bot(1, 0, 1000), Bot(2, 0, 1000) }, Reserve(3));
    REQUIRE(p.lines[0].buy_count == 0);
    REQUIRE(p.lines[0].unmet == 6);

    RX::Facts f;
    f.free_slots = 0;
    REQUIRE(RX::Assess(f).marks[size_t(RX::Check::BagRoom)] == RX::Mark::You);
    RX::Order o;
    o.buy[size_t(RX::Kind::Food)] = 20;
    REQUIRE(RX::SlotsFor(o, { 20, 20, 5, 5, 20 }) == 1);   // PREP_RUN buys nothing when this is more than the free slots
}

TEST_CASE("Scenario 10: a bot can gather the material itself", "[remotescenario]")
{
    RS::ItemNeed n = Need(kWood, 2, 1, 0);
    n.gatherable = true;
    RS::Plan const p = RS::MakePlan({ n }, { Bot(1, 10, 1000) }, Reserve(3));
    REQUIRE(p.lines[0].unmet == 6);
    REQUIRE(p.lines[0].source == RS::Source::Gather);   // SUPPLY_RUN gather 1 gives that bot "gather on"
}

TEST_CASE("Scenario 11: a recipe needs several different materials", "[remotescenario]")
{
    std::vector<RP::Need> const merged = RP::Merge({ { kCloth, 4 }, { kWood, 2 }, { kFlint, 1 } });
    REQUIRE(merged.size() == 3);
    RS::Plan const p = RS::MakePlan({ Need(kCloth, 4, 1, 5), Need(kWood, 2, 1, 10), Need(kFlint, 1, 1, 0) },
        { Bot(1, 10, 1000, { { kCloth, 12 } }) }, Reserve(3));
    REQUIRE(p.lines.size() == 3);
    uint32_t have = 0, vendor = 0, none = 0;
    for (RS::Line const& l : p.lines)
        (l.source == RS::Source::Have ? have : l.source == RS::Source::Vendor ? vendor : none)++;
    REQUIRE(have == 1);     // cloth carried
    REQUIRE(vendor == 1);   // wood bought
    REQUIRE(none == 1);     // flint nobody sells
}

TEST_CASE("Scenario 12: several camp features need the same material", "[remotescenario]")
{
    std::vector<RP::Need> const merged = RP::Merge({ { kWood, 2 }, { kCloth, 1 }, { kWood, 3 } });
    REQUIRE(merged.size() == 2);
    for (RP::Need const& n : merged)
        if (n.entry == kWood)
            REQUIRE(n.count == 5);   // asked for once, summed
    RS::Plan const p = RS::MakePlan({ Need(kWood, 5, 1, 10) }, { Bot(1, 10, 1000) }, Reserve(3));
    REQUIRE(p.lines.size() == 1);
    REQUIRE(p.lines[0].buy_count == 15);
}

TEST_CASE("Scenario 13: the reserve goes from 3x to 2x", "[remotescenario]")
{
    std::vector<RS::BotState> const bots{ Bot(1, 10, 10000, { { kWood, 2 } }) };
    RS::Plan const three = RS::MakePlan({ Need(kWood, 4, 1, 10) }, bots, Reserve(3));
    RS::Plan const two = RS::MakePlan({ Need(kWood, 4, 1, 10) }, bots, Reserve(2));
    REQUIRE(three.lines[0].target == 12);
    REQUIRE(three.lines[0].buy_count == 10);
    REQUIRE(two.lines[0].target == 8);
    REQUIRE(two.lines[0].buy_count == 6);
    REQUIRE(two.cost < three.cost);
    REQUIRE(RS::ClampReserve(0) == RS::kDefaultReserve);   // an empty or bad value is the default 3x
    REQUIRE(RS::ClampReserve(7) == 3);
}

TEST_CASE("Scenario 14: a buy order is cancelled", "[remotescenario]")
{
    // The cancel itself ends the run on the world thread (SUPPLY_CANCEL / PREP_CANCEL: Stay released, "cancelled" pushed).
    // Its pure part: the same request token is done once, so a resent run or cancel never runs twice.
    RI::TokenLedger ledger(8);
    REQUIRE(ledger.Claim(1, "run-7"));
    REQUIRE_FALSE(ledger.Claim(1, "run-7"));
    REQUIRE(ledger.Claim(2, "run-7"));   // per account
}

TEST_CASE("Scenario 15: a bot loses its connection during an order", "[remotescenario]")
{
    // The tick ends a run whose bot is no longer online ("failed:offline", RemoteSupply::Tick). Even when nothing answers, a run
    // never outlives its time limit.
    RS::Run r = OneLeg(1000);
    RS::AdvanceRun(r, 1000, 900.0f);
    REQUIRE(RS::AdvanceRun(r, 1000 + RS::kRunTimeoutMs + 1, 3.0f) == RS::RunAction::Fail);
    REQUIRE(std::string(r.reason) == "time");
}

TEST_CASE("Scenario 16: several bots ask for the same item", "[remotescenario]")
{
    // never more taken from a holder than it has, never more handed over than is missing
    RP::Allocation const a = RP::Allocate(5, { { 2, 3 }, { 3, 4 }, { 4, 0 } });
    REQUIRE(a.unmet == 0);
    REQUIRE(a.takes.size() == 2);
    REQUIRE(a.takes[0].bot == 3);
    REQUIRE(a.takes[0].count == 4);
    REQUIRE(a.takes[1].bot == 2);
    REQUIRE(a.takes[1].count == 1);
    // two features of two bots wanting the same item are one line: one buy order, not two
    RS::Plan const p = RS::MakePlan({ Need(kWood, 3, 1, 10) }, { Bot(1, 10, 1000), Bot(2, 10, 1000) }, Reserve(1));
    REQUIRE(p.lines.size() == 1);
    REQUIRE(p.lines[0].buy_count == 3);
    // and the camp manager picks one bot to place a feature
    REQUIRE(RC::PickBot({ { 5, RC::Status::ReadyToPlace, 8.0f }, { 4, RC::Status::ReadyToPlace, 3.0f } }) == 4);
}

TEST_CASE("Scenario 17: a camp place is already taken", "[remotescenario]")
{
    REQUIRE_FALSE(RC::FireHasRoom(2, 2, false));
    REQUIRE(RC::FireHasRoom(2, 2, true));      // a feature replacing one that stands takes its place
    REQUIRE(RC::FireHasRoom(0, 9, false));     // a world campfire has no limit
    RC::Facts f = CampReady();
    f.fire_has_room = false;
    RC::Verdict const v = RC::Decide(f);
    REQUIRE(v.status == RC::Status::Unavailable);
    REQUIRE(std::string(v.reason) == "full");
    f.placed_here = true;                      // the same feature stands there already
    REQUIRE(RC::Decide(f).status == RC::Status::Placed);
}

TEST_CASE("Scenario 18: a camp feature cannot be placed for want of its prerequisites", "[remotescenario]")
{
    RC::Facts f = CampReady();
    f.tools_ok = false;
    REQUIRE(std::string(RC::Decide(f).reason) == "tools");
    f = CampReady();
    f.knows = false;
    REQUIRE(RC::Decide(f).status == RC::Status::Unavailable);
    f = CampReady();
    f.fire_near_you = false;
    REQUIRE(std::string(RC::Decide(f).reason) == "nofire");
    f = CampReady();
    f.reagents_ok = false;
    f.reagents_craftable = true;
    REQUIRE(RC::Decide(f).status == RC::Status::CraftingRequired);
    f = CampReady();
    f.realm_has = false;
    REQUIRE(std::string(RC::Decide(f).reason) == "norealm");
    // the camp status says so too
    RX::CampFacts c;
    c.plan_known = true;
    c.plan_unmet = 1;
    REQUIRE(RX::Decide(c) == RX::CampState::MissingMaterials);
}
