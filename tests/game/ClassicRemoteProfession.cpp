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

#include "../../src/modules/PlayerbotV2/Api/RemoteProfessionRules.h"

#include <vector>

using namespace Playerbot::V2::RemoteProfession;

TEST_CASE("RemoteProfession: casts round up to the recipe's yield", "[remoteprof]")
{
    CHECK(CastsFor(0, 1) == 0);
    CHECK(CastsFor(5, 1) == 5);
    CHECK(CastsFor(5, 5) == 1);
    CHECK(CastsFor(6, 5) == 2);
    CHECK(CastsFor(3, 0) == 3);   // a yield of 0 counts as 1
}

TEST_CASE("RemoteProfession: missing never goes below zero", "[remoteprof]")
{
    CHECK(Missing(10, 4) == 6);
    CHECK(Missing(4, 10) == 0);
    CHECK(Missing(0, 0) == 0);
}

TEST_CASE("RemoteProfession: shared reagents are asked for once", "[remoteprof]")
{
    std::vector<Need> const merged = Merge({ { 2589, 2 }, { 2592, 1 }, { 2589, 3 }, { 0, 9 }, { 2996, 0 } });
    REQUIRE(merged.size() == 2);
    CHECK(merged[0].entry == 2589);
    CHECK(merged[0].count == 5);
    CHECK(merged[1].entry == 2592);
    CHECK(merged[1].count == 1);
}

TEST_CASE("RemoteProfession: the biggest holder gives first, never more than it has", "[remoteprof]")
{
    Allocation const a = Allocate(25, { { 11, 5 }, { 12, 20 }, { 13, 0 }, { 14, 20 } });
    REQUIRE(a.takes.size() == 2);
    CHECK(a.takes[0].bot == 12);    // ties: lower guid first
    CHECK(a.takes[0].count == 20);
    CHECK(a.takes[1].bot == 14);
    CHECK(a.takes[1].count == 5);
    CHECK(a.unmet == 0);
}

TEST_CASE("RemoteProfession: what nobody has stays unmet", "[remoteprof]")
{
    Allocation const a = Allocate(10, { { 11, 3 }, { 0, 50 } });
    REQUIRE(a.takes.size() == 1);
    CHECK(a.takes[0].count == 3);
    CHECK(a.unmet == 7);

    Allocation const none = Allocate(0, { { 11, 3 } });
    CHECK(none.takes.empty());
    CHECK(none.unmet == 0);
}
