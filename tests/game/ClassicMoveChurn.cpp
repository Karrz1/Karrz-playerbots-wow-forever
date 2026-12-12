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

// [move_churn] (Diagnostics/MoveChurn.h): the per-bot count of new move splines and who launched them.

#include "tc_catch2.h"

#include "../../src/modules/PlayerbotV2/Diagnostics/MoveChurn.h"

using namespace Playerbot::Diagnostics::MoveChurn;

TEST_CASE("MoveChurn reports only bots over the threshold, busiest first", "[MoveChurn]")
{
    Tracker t;
    for (int i = 0; i < 40; ++i)
        t.Note(1, "idle:inn_walk/MoveTo", i % 2 == 1);
    for (int i = 0; i < 10; ++i)
        t.Note(1, "generator:14", false);
    for (int i = 0; i < 31; ++i)
        t.Note(2, "idle:wander/MoveTo", false);
    for (int i = 0; i < 5; ++i)
        t.Note(3, "idle:wander/MoveTo", false);

    std::vector<BotReport> const r = t.Flush(30, 10, 4);
    REQUIRE(r.size() == 2);
    CHECK(r[0].bot == 1);
    CHECK(r[0].splines == 50);
    CHECK(r[0].stops == 20);
    REQUIRE(r[0].top.size() == 2);
    CHECK(r[0].top[0].source == "idle:inn_walk/MoveTo");
    CHECK(r[0].top[0].stops == 20);
    CHECK(SourcesText(r[0].top) == "idle:inn_walk/MoveTo 40 (stops 20), generator:14 10 (stops 0)");
    CHECK(r[1].bot == 2);

    // The window starts over.
    CHECK(t.Flush(1, 10, 4).empty());
}

TEST_CASE("MoveChurn caps bots and sources", "[MoveChurn]")
{
    Tracker t;
    for (uint64 bot = 1; bot <= 5; ++bot)
        for (int s = 0; s < 6; ++s)
            for (uint64 n = 0; n < bot + 10; ++n)
                t.Note(bot, "src" + std::to_string(s), false);
    std::vector<BotReport> const r = t.Flush(1, 3, 2);
    REQUIRE(r.size() == 3);
    CHECK(r[0].bot == 5);
    CHECK(r[2].bot == 3);
    CHECK(r[0].top.size() == 2);
    CHECK(r[0].top[0].source == "src0");   // equal counts: by name
}

TEST_CASE("MoveChurn names a stop's code and a path's length", "[MoveChurn]")
{
    CHECK(SiteLabel("stop@", "C:/src/modules/PlayerbotV2/Bot/States/State_Idle.cpp", 5176) == "stop@State_Idle.cpp:5176");
    CHECK(SiteLabel("stop@", "C:\\src\\Bot\\States\\State_InGroup.cpp", 599) == "stop@State_InGroup.cpp:599");
    CHECK(SiteLabel("stop@", "BotAI.cpp", 681) == "stop@BotAI.cpp:681");
    CHECK(LengthTag(true, 5000).empty());
    CHECK(LengthTag(false, 400) == " <1s");
    CHECK(LengthTag(false, 1000) == " 1-3s");
    CHECK(LengthTag(false, 3000) == " 1-3s");
    CHECK(LengthTag(false, 3001) == " >3s");
}
