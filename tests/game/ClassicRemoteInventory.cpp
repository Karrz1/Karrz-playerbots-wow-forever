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

#include "../../src/modules/PlayerbotV2/Api/RemoteInventoryRules.h"

using namespace Playerbot::V2::RemoteInventory;

namespace {
// Catch2 cannot print an optional of these: compare to a bool.
template <class T>
bool Is(std::optional<T> const& got, T const& want) { return got.has_value() && *got == want; }
}

TEST_CASE("RemoteInventory: the scope setting decides between companions and alts", "[remoteinv]")
{
    CHECK(ScopeAllows(SCOPE_ALL, true));
    CHECK(ScopeAllows(SCOPE_ALL, false));
    CHECK(ScopeAllows(SCOPE_ALTS, true));
    CHECK_FALSE(ScopeAllows(SCOPE_ALTS, false));
    CHECK(ScopeAllows(SCOPE_COMPANIONS, false));
    CHECK_FALSE(ScopeAllows(SCOPE_COMPANIONS, true));
    CHECK_FALSE(ScopeAllows(0, true));
    CHECK_FALSE(ScopeAllows(0, false));
}

TEST_CASE("RemoteInventory: wire places map to the engine's bag and slot", "[remoteinv]")
{
    CHECK(Is(ToEngine({ Wire::BACKPACK, 0 }), EnginePos{ 255, 35 }));
    CHECK(Is(ToEngine({ Wire::BACKPACK, 15 }), EnginePos{ 255, 50 }));
    CHECK(Is(ToEngine({ 1, 3 }), EnginePos{ 30, 3 }));
    CHECK(Is(ToEngine({ 4, 17 }), EnginePos{ 33, 17 }));
    CHECK(Is(ToEngine({ Wire::EQUIPMENT, 15 }), EnginePos{ 255, 15 }));
    CHECK(Is(ToEngine({ Wire::BANK_FIRST, 5 }), EnginePos{ 63, 5 }));
    CHECK(Is(ToEngine({ Wire::BANK_LAST, 2 }), EnginePos{ 71, 2 }));
    CHECK(Is(ToEngine({ Wire::KEYRING, 31 }), EnginePos{ 255, 143 }));
}

TEST_CASE("RemoteInventory: impossible wire places are refused", "[remoteinv]")
{
    CHECK_FALSE(ToEngine({ Wire::BACKPACK, 28 }).has_value());       // the backpack has 28 slots at most
    CHECK_FALSE(ToEngine({ Wire::EQUIPMENT, 19 }).has_value());      // past the last worn slot (no profession tool slots on 1.60)
    CHECK_FALSE(ToEngine({ Wire::KEYRING, 32 }).has_value());
    CHECK_FALSE(ToEngine({ 5, 0 }).has_value());
    CHECK_FALSE(ToEngine({ 99, 0 }).has_value());
    CHECK_FALSE(ToEngine({ 209, 0 }).has_value());
    CHECK_FALSE(ToEngine({ 301, 0 }).has_value());
}

TEST_CASE("RemoteInventory: engine places round-trip to the wire", "[remoteinv]")
{
    for (Place p : { Place{ 0, 0 }, Place{ 0, 27 }, Place{ 2, 9 }, Place{ 100, 0 }, Place{ 100, 18 }, Place{ 200, 0 }, Place{ 205, 7 },
                     Place{ 300, 0 } })
    {
        auto e = ToEngine(p);
        REQUIRE(e.has_value());
        CHECK(Is(FromEngine(*e), p));
    }
    // the bag slots themselves, buyback and child equipment are not shown
    CHECK_FALSE(FromEngine({ 255, 30 }).has_value());
    CHECK_FALSE(FromEngine({ 255, 72 }).has_value());
    CHECK_FALSE(FromEngine({ 255, 85 }).has_value());
}

TEST_CASE("RemoteInventory: a bag's own container code", "[remoteinv]")
{
    CHECK(ContainerOfBagSlot(30) == 1);
    CHECK(ContainerOfBagSlot(33) == 4);
    CHECK(ContainerOfBagSlot(63) == 200);
    CHECK(ContainerOfBagSlot(71) == 208);
    CHECK(ContainerOfBagSlot(34) == 0xFFFF);
    CHECK(ContainerOfBagSlot(35) == 0xFFFF);
}

TEST_CASE("RemoteInventory: only known action words", "[remoteinv]")
{
    CHECK(ParseOp("move") == Op::Move);
    CHECK(ParseOp("split") == Op::Split);
    CHECK(ParseOp("equip") == Op::Equip);
    CHECK(ParseOp("unequip") == Op::Unequip);
    CHECK(ParseOp("give") == Op::Give);
    CHECK(ParseOp("enchant") == Op::Enchant);
    CHECK(ParseOp("delete") == Op::None);
    CHECK(ParseOp("") == Op::None);
    CHECK(ParseOp("MOVE") == Op::None);
}

TEST_CASE("RemoteInventory: a repeated token is done once", "[remoteinv]")
{
    TokenLedger ledger(3);
    CHECK(ledger.Claim(1, "a"));
    CHECK_FALSE(ledger.Claim(1, "a"));
    CHECK(ledger.Claim(2, "a"));          // per account
    CHECK(ledger.Claim(1, "b"));
    CHECK(ledger.Claim(1, "c"));
    CHECK(ledger.Claim(1, "d"));          // "a" falls out of the window of 3
    CHECK(ledger.Claim(1, "a"));
    CHECK(ledger.Claim(1, ""));           // no token, no protection
    CHECK(ledger.Claim(1, ""));
    ledger.Forget(1);
    CHECK(ledger.Claim(1, "d"));
}

TEST_CASE("RemoteInventory: the rate gate lets a burst through, then waits for the window", "[remoteinv]")
{
    RateGate gate(3, 1000);
    CHECK(gate.Allow(7, 0));
    CHECK(gate.Allow(7, 10));
    CHECK(gate.Allow(7, 20));
    CHECK_FALSE(gate.Allow(7, 30));
    CHECK(gate.Allow(8, 30));             // per account
    CHECK(gate.Allow(7, 1000));           // the first hit left the window
    CHECK_FALSE(gate.Allow(7, 1005));
}

TEST_CASE("RemoteInventory: an item that moved, merged or changed is not acted on", "[remoteinv]")
{
    Expected e{ 4242, Place{ 1, 3 }, 20 };
    CHECK(StillMatches(e, 4242, Place{ 1, 3 }, 20));
    CHECK_FALSE(StillMatches(e, 4243, Place{ 1, 3 }, 20));     // another item
    CHECK_FALSE(StillMatches(e, 4242, Place{ 1, 4 }, 20));     // moved
    CHECK_FALSE(StillMatches(e, 4242, Place{ 1, 3 }, 19));     // stack changed
    CHECK_FALSE(StillMatches(e, 4242, std::nullopt, 20));      // in a place the panel cannot show
}

TEST_CASE("RemoteInventory: a split takes part of a stack, never all or nothing", "[remoteinv]")
{
    CHECK(ValidSplit(20, 1));
    CHECK(ValidSplit(20, 19));
    CHECK_FALSE(ValidSplit(20, 20));
    CHECK_FALSE(ValidSplit(20, 0));
    CHECK_FALSE(ValidSplit(1, 1));
}

TEST_CASE("RemoteInventory: a bot-to-bot hand-over is armed for that pair only, both ways, for one window", "[remoteinv]")
{
    TransferArms arms;
    arms.Arm(10, 20, 1000);
    CHECK(arms.Expects(10, 20, 1000));
    CHECK(arms.Expects(20, 10, 5000));
    CHECK_FALSE(arms.Expects(10, 30, 1000));      // another partner
    CHECK_FALSE(arms.Expects(30, 10, 1000));      // another bot
    CHECK_FALSE(arms.Expects(10, 20, 1000 + kTransferArmMs));   // expired
    arms.Disarm(20);
    CHECK_FALSE(arms.Expects(10, 20, 2000));
    CHECK_FALSE(arms.Expects(20, 10, 2000));
    CHECK(arms.Size() == 0);
}

TEST_CASE("RemoteInventory: old arms are swept when a new pair is armed", "[remoteinv]")
{
    TransferArms arms;
    arms.Arm(1, 2, 0);
    arms.Arm(3, 4, kTransferArmMs + 1);
    CHECK(arms.Size() == 2);
    CHECK(arms.Expects(3, 4, kTransferArmMs + 2));
}
