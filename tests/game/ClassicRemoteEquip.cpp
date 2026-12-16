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

#include "../../src/modules/PlayerbotV2/Api/RemoteEquipRules.h"

#include <string>

using namespace Playerbot::V2::RemoteEquip;

TEST_CASE("RemoteEquip: an empty slot takes anything the role values", "[remoteequip]")
{
    CHECK(Compare(true, 0, 10) == Verdict::Upgrade);
    CHECK(Compare(true, 999, 0) == Verdict::Sidegrade);
}

TEST_CASE("RemoteEquip: within five percent is a sidegrade, either way", "[remoteequip]")
{
    CHECK(Compare(false, 100, 104) == Verdict::Sidegrade);
    CHECK(Compare(false, 100, 96) == Verdict::Sidegrade);
    CHECK(Compare(false, 100, 100) == Verdict::Sidegrade);
    CHECK(Compare(false, 100, 105) == Verdict::Upgrade);
    CHECK(Compare(false, 100, 95) == Verdict::Downgrade);
    CHECK(Compare(false, 100, 300) == Verdict::Upgrade);
    CHECK(Compare(false, 100, 10) == Verdict::Downgrade);
}

TEST_CASE("RemoteEquip: a worn piece the role scores at nothing is replaced by anything better", "[remoteequip]")
{
    CHECK(Compare(false, 0, 1) == Verdict::Upgrade);
    CHECK(Compare(false, -50, -10) == Verdict::Upgrade);
    CHECK(Compare(false, 0, 0) == Verdict::Sidegrade);
    CHECK(Compare(false, 0, -5) == Verdict::Downgrade);
}

TEST_CASE("RemoteEquip: big scores do not overflow", "[remoteequip]")
{
    CHECK(Compare(false, 2000000000, 2100000001) == Verdict::Upgrade);
    CHECK(Compare(false, 2000000000, 1000000000) == Verdict::Downgrade);
}

TEST_CASE("RemoteEquip: of two ring or trinket slots the weaker or empty one is replaced", "[remoteequip]")
{
    CHECK(WeakerOfPair(true, 0, false, 50) == 0);
    CHECK(WeakerOfPair(false, 50, true, 0) == 1);
    CHECK(WeakerOfPair(false, 50, false, 40) == 1);
    CHECK(WeakerOfPair(false, 40, false, 50) == 0);
    CHECK(WeakerOfPair(false, 40, false, 40) == 0);
}

TEST_CASE("RemoteEquip: verdict words for the wire", "[remoteequip]")
{
    CHECK(std::string(VerdictWord(Verdict::Upgrade)) == "upgrade");
    CHECK(std::string(VerdictWord(Verdict::Sidegrade)) == "side");
    CHECK(std::string(VerdictWord(Verdict::Downgrade)) == "down");
    CHECK(std::string(VerdictWord(Verdict::Later)) == "later");
    CHECK(std::string(VerdictWord(Verdict::Unusable)) == "unusable");
}
