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

#include "../../src/modules/PlayerbotV2/Api/RemotePrepRules.h"

#include <string>

using namespace Playerbot::V2::RemotePrep;

namespace {

// A warrior-like bot, fully stocked, everything sold nearby.
Facts Stocked()
{
    Facts f;
    f.durability_pct = 90;
    f.repair_cost = 500;
    f.copper = 100000;
    f.repairer = true;
    f.free_slots = 10;
    f.have = { 20, 0, 5, 0, 0 };
    f.sold = { true, true, true, true, true };
    return f;
}

Mark M(Report const& r, Check c) { return r.marks[std::size_t(c)]; }

} // namespace

TEST_CASE("RemotePrep: a stocked bot needs nothing", "[remoteprep]")
{
    Report const r = Assess(Stocked());
    REQUIRE_FALSE(HasOrder(r.order));
    REQUIRE_FALSE(Any(r, Mark::Fetch));
    REQUIRE_FALSE(Any(r, Mark::You));
    // no mana, no First Aid: drink, mana potions and bandages are not wanted
    REQUIRE(M(r, Check::Drink) == Mark::Skip);
    REQUIRE(M(r, Check::ManaPot) == Mark::Skip);
    REQUIRE(M(r, Check::Bandage) == Mark::Skip);
}

TEST_CASE("RemotePrep: consumables are bought up to the buy commands' amounts below half", "[remoteprep]")
{
    Facts f = Stocked();
    f.uses_mana = true;
    f.first_aid = true;
    f.have = { 10, 9, 2, 3, 0 };   // food at its low mark stays, drink one short of it
    Report const r = Assess(f);
    REQUIRE(M(r, Check::Food) == Mark::Ok);
    REQUIRE(r.order.buy[std::size_t(Kind::Food)] == 0);
    REQUIRE(M(r, Check::Drink) == Mark::Fetch);
    REQUIRE(r.order.buy[std::size_t(Kind::Drink)] == 11);      // up to buyfood's 20
    REQUIRE(r.order.buy[std::size_t(Kind::HealPot)] == 3);     // up to buypot's 5
    REQUIRE(r.order.buy[std::size_t(Kind::ManaPot)] == 0);
    REQUIRE(r.order.buy[std::size_t(Kind::Bandage)] == 10);    // up to buybandage's 10
    REQUIRE(HasOrder(r.order));
}

TEST_CASE("RemotePrep: what nobody of this map sells is left to you", "[remoteprep]")
{
    Facts f = Stocked();
    f.have[std::size_t(Kind::HealPot)] = 0;
    f.sold[std::size_t(Kind::HealPot)] = false;
    Report const r = Assess(f);
    REQUIRE(M(r, Check::HealPot) == Mark::You);
    REQUIRE(r.order.buy[std::size_t(Kind::HealPot)] == 0);
    REQUIRE_FALSE(HasOrder(r.order));
}

TEST_CASE("RemotePrep: repair below the mark, at a repairer, with the gold for it", "[remoteprep]")
{
    Facts f = Stocked();
    f.durability_pct = 49;
    Report r = Assess(f);
    REQUIRE(M(r, Check::Repair) == Mark::Fetch);
    REQUIRE(r.order.repair);

    f.durability_pct = 80;
    f.broken = true;   // one item at 0 is enough even when the worst percentage is read elsewhere
    REQUIRE(Assess(f).order.repair);

    f.copper = 10;     // cannot pay: no run for it
    r = Assess(f);
    REQUIRE(M(r, Check::Repair) == Mark::You);
    REQUIRE(std::string(r.gold) == "gold");
    REQUIRE_FALSE(r.order.repair);

    f.copper = 100000;
    f.repairer = false;
    REQUIRE(M(Assess(f), Check::Repair) == Mark::You);

    f = Stocked();
    f.durability_pct = 60;
    REQUIRE(M(Assess(f, 70), Check::Repair) == Mark::Fetch);   // the panel's own mark
}

TEST_CASE("RemotePrep: bag room, tools and camp are yours to fix", "[remoteprep]")
{
    Facts f = Stocked();
    f.free_slots = 3;
    f.tools_missing = 1;
    f.camp_missing = 2;
    Report const r = Assess(f);
    REQUIRE(M(r, Check::BagRoom) == Mark::You);
    REQUIRE(M(r, Check::Tools) == Mark::You);
    REQUIRE(M(r, Check::Camp) == Mark::You);
    REQUIRE_FALSE(HasOrder(r.order));
    REQUIRE(M(Assess(f, kMinDurabilityPct, 3), Check::BagRoom) == Mark::Ok);
}

TEST_CASE("RemotePrep: the slots a run's buys take", "[remoteprep]")
{
    Order o;
    o.buy = { 20, 11, 3, 0, 10 };
    REQUIRE(SlotsFor(o, { 20, 20, 5, 5, 20 }) == 4);   // one stack per kind bought
    REQUIRE(SlotsFor(o, { 5, 5, 5, 5, 20 }) == 4 + 3 + 1 + 1);
    REQUIRE(SlotsFor(o, { 0, 0, 0, 0, 0 }) == 20 + 11 + 3 + 10);   // a 0 stack counts as 1
    REQUIRE(SlotsFor(Order{}, { 20, 20, 5, 5, 20 }) == 0);
}

TEST_CASE("RemotePrep: the camp status, worst first", "[remoteprep]")
{
    CampFacts f;
    REQUIRE(Decide(f) == CampState::Ready);

    f.fire = true;
    f.wanted = 2;
    f.wanted_placed = 1;
    REQUIRE(Decide(f) == CampState::Ready);
    f.wanted_placed = 2;
    REQUIRE(Decide(f) == CampState::FullyEquipped);

    f.bots_you = 1;
    REQUIRE(Decide(f) == CampState::PrepRequired);
    f.bots_you = 0;
    f.bots_fetch = 2;
    REQUIRE(Decide(f) == CampState::PrepRequired);

    f.plan_supply = 3;   // not counted while no plan is known
    REQUIRE(Decide(f) == CampState::PrepRequired);
    f.plan_known = true;
    REQUIRE(Decide(f) == CampState::ResupplyRequired);
    f.plan_unmet = 1;
    REQUIRE(Decide(f) == CampState::MissingMaterials);

    REQUIRE(std::string(CampWord(CampState::MissingMaterials)) == "missing");
    REQUIRE(std::string(CampWord(CampState::FullyEquipped)) == "equipped");
}

TEST_CASE("RemotePrep: words", "[remoteprep]")
{
    REQUIRE(std::string(CheckWord(CheckOf(Kind::Food))) == "food");
    REQUIRE(std::string(CheckWord(CheckOf(Kind::Bandage))) == "bandage");
    REQUIRE(std::string(KindWord(Kind::ManaPot)) == "manapot");
    REQUIRE(MarkChar(Mark::Fetch) == 'f');
    REQUIRE(MarkChar(Mark::Skip) == '-');
}
