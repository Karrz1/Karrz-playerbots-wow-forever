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

#include "../../src/modules/PlayerbotV2/Api/RemoteCampRules.h"

#include <string>
#include <vector>

using namespace Playerbot::V2::RemoteCamp;

namespace {

Facts Ready()
{
    Facts f;
    f.knows = true;
    f.fire_near_you = true;
    f.bot_in_reach = true;
    return f;
}

std::string Word(Facts const& f) { return StatusWord(Decide(f).status); }
std::string Why(Facts const& f) { return Decide(f).reason; }

} // namespace

TEST_CASE("RemoteCamp: a bot that knows it, has it all and stands near is ready", "[remotecamp]")
{
    CHECK(Word(Ready()) == "ready");
}

TEST_CASE("RemoteCamp: a profession alone is not enough", "[remotecamp]")
{
    Facts f = Ready();
    f.knows = false;
    CHECK(Word(f) == "unavailable");
    CHECK(Why(f) == "unknown");

    f = Ready();
    f.realm_has = false;
    CHECK(Why(f) == "norealm");
}

TEST_CASE("RemoteCamp: missing reagents are craft or missing, tools first", "[remotecamp]")
{
    Facts f = Ready();
    f.reagents_ok = false;
    CHECK(Word(f) == "missing");
    f.reagents_craftable = true;
    CHECK(Word(f) == "craft");
    f.tools_ok = false;
    CHECK(Word(f) == "missing");
    CHECK(Why(f) == "tools");
}

TEST_CASE("RemoteCamp: a feature needs your fire with room, a campfire does not", "[remotecamp]")
{
    Facts f = Ready();
    f.fire_near_you = false;
    CHECK(Word(f) == "available");
    CHECK(Why(f) == "nofire");
    f.is_campfire = true;
    CHECK(Word(f) == "ready");

    f = Ready();
    f.fire_has_room = false;
    CHECK(Word(f) == "unavailable");
    CHECK(Why(f) == "full");

    f = Ready();
    f.bot_in_reach = false;
    CHECK(Why(f) == "far");
}

TEST_CASE("RemoteCamp: placed, preparing and error win over the rest", "[remotecamp]")
{
    Facts f = Ready();
    f.reagents_ok = false;
    f.placed_here = true;
    CHECK(Word(f) == "placed");
    f.job_running = true;
    CHECK(Word(f) == "preparing");

    f = Ready();
    f.job_failed = true;
    CHECK(Word(f) == "error");

    f = Ready();
    f.vendor_run = true;
    CHECK(Word(f) == "vendor");
}

TEST_CASE("RemoteCamp: the fire's limit, and a replacing feature takes a place", "[remotecamp]")
{
    CHECK(FireHasRoom(3, 2, false));
    CHECK_FALSE(FireHasRoom(3, 3, false));
    CHECK(FireHasRoom(3, 3, true));
    CHECK(FireHasRoom(0, 50, false));    // a world campfire has no limit
}

TEST_CASE("RemoteCamp: the nearest ready bot places it", "[remotecamp]")
{
    CHECK(PickBot({}) == 0);
    CHECK(PickBot({ { 5, Status::Available, 1.0f } }) == 0);
    CHECK(PickBot({ { 5, Status::ReadyToPlace, 9.0f }, { 7, Status::ReadyToPlace, 3.0f }, { 6, Status::Placed, 1.0f } }) == 7);
    CHECK(PickBot({ { 9, Status::ReadyToPlace, 3.0f }, { 8, Status::ReadyToPlace, 3.0f } }) == 8);
}

TEST_CASE("RemoteCamp: a job walks, casts and is done when the feature stands", "[remotecamp]")
{
    Job j;
    j.started_ms = 1000;
    j.cast_time_ms = 3000;
    CHECK(Advance(j, 1000, 30.0f, false, false) == Action::Move);
    CHECK(Advance(j, 2000, 20.0f, false, false) == Action::None);      // the walk order is not repeated at once
    CHECK(Advance(j, 3600, 10.0f, false, false) == Action::Move);
    CHECK(Advance(j, 5000, 4.0f, false, false) == Action::Cast);
    CHECK(j.phase == Phase::Casting);
    CHECK(Advance(j, 6000, 4.0f, false, true) == Action::None);
    CHECK(Advance(j, 8000, 4.0f, true, false) == Action::Done);
    CHECK(j.phase == Phase::Done);
    CHECK(Advance(j, 9000, 4.0f, true, false) == Action::None);
}

TEST_CASE("RemoteCamp: a job gives up on a walk or a cast that does not work", "[remotecamp]")
{
    Job walk;
    walk.started_ms = 0;
    CHECK(Advance(walk, 0, 50.0f, false, false) == Action::Move);
    CHECK(Advance(walk, kMoveTimeoutMs + 1, 50.0f, false, false) == Action::Fail);
    CHECK(std::string(walk.reason) == "path");

    Job cast;
    cast.started_ms = 0;
    cast.cast_time_ms = 1000;
    CHECK(Advance(cast, 100, 1.0f, false, false) == Action::Cast);
    CHECK(Advance(cast, 100 + 1000 + kCastGraceMs, 1.0f, false, false) == Action::None);
    CHECK(Advance(cast, 100 + 1001 + kCastGraceMs, 1.0f, false, false) == Action::Cast);   // one more try
    CHECK(cast.casts == 2);
    CHECK(Advance(cast, 100 + 2 * (1001 + kCastGraceMs), 1.0f, false, false) == Action::Fail);
    CHECK(std::string(cast.reason) == "cast");
}
