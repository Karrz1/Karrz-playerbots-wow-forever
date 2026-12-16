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

#include "../../src/modules/PlayerbotV2/Bot/RecoverRules.h"
#include "../../src/modules/PlayerbotV2/Bot/Dungeon/LeadManaWait.h"

using namespace Playerbot::Classic;

// Deadmines, live 2026-10-10: the priest at 87 % mana never sat because some mob with a victim was always within 45 y.
TEST_CASE("An enemy only blocks sitting down when it is engaged with the bot's side and close", "[ClassicRecoverRules]")
{
    CHECK_FALSE(EnemyBlocksRecovery(false, 10.0f * 10.0f));   // fighting someone else (a pet, another pack)
    CHECK_FALSE(EnemyBlocksRecovery(true, 35.0f * 35.0f));    // engaged but out of reach
    CHECK(EnemyBlocksRecovery(true, 25.0f * 25.0f));
    CHECK(MemberFightBlocksRecovery(40.0f * 40.0f));
    CHECK_FALSE(MemberFightBlocksRecovery(50.0f * 50.0f));
}

TEST_CASE("RecoverRules: a player's bot sits only when the group has stopped, and not straight back down", "[ClassicRecoverRules]")
{
    using namespace Playerbot::Classic;
    LedRestInputs in;
    CHECK(LedMaySitDown(in));                          // never stood up, the player has not moved
    in.since_anchor_moved_ms = 500;                     // the player walks on: no sitting
    CHECK_FALSE(LedMaySitDown(in));
    in.since_anchor_moved_ms = kLedAnchorStillMs;       // he has stood 1.5 s: the group has stopped
    CHECK(LedMaySitDown(in));
    in.since_stood_ms = 4000;                           // the follow got it up 4 s ago (UBRS RC5: Harmony re-drank every stop)
    CHECK_FALSE(LedMaySitDown(in));
    in.since_stood_ms = kLedResitMs;
    CHECK(LedMaySitDown(in));
    in.resting = true;                                  // already eating / drinking: stays down
    in.since_anchor_moved_ms = 0;
    in.since_stood_ms = 0;
    CHECK(LedMaySitDown(in));
    // Only the bots that need it: a drink well under the old 90 % dungeon-healer mark, food only when properly hurt.
    CHECK(kLedDrinkBelowManaPct <= 60);
    CHECK(kLedEatBelowHpPct <= 60);
}

// TheOlz, Discord 2026-12-15: a player's bots broke their drink as soon as he moved. A seated bot keeps its seat for a while after he walks
// on (the rest leash) and catches up once he is far off or the leash time has run out.
TEST_CASE("RecoverRules: the rest leash keeps a drinking bot down while the player is close, for a while", "[ClassicRecoverRules]")
{
    using namespace Playerbot::Classic;
    LedRestLeashInputs in;
    in.resting = true;
    in.mana_pct = 30;
    in.hp_pct = 100;
    in.anchor_dist_yd = 3.f;
    CHECK(LedRestKeepsSeat(in));                        // he has not moved since the bot sat
    in.since_walk_off_ms = 2000;
    in.anchor_dist_yd = 12.f;                           // he walked on 12 y two seconds ago: still drinking
    CHECK(LedRestKeepsSeat(in));
    in.anchor_dist_yd = kLedRestLeashYd + 1.f;          // out of the leash: up and after him
    CHECK_FALSE(LedRestKeepsSeat(in));
    in.anchor_dist_yd = 12.f;
    in.since_walk_off_ms = kLedRestLeashMs;             // the leash time is over
    CHECK_FALSE(LedRestKeepsSeat(in));
    in.resting = false;                                 // not sitting: nothing to keep
    in.since_walk_off_ms = 0;
    CHECK_FALSE(LedRestKeepsSeat(in));
}

// Violet Hold 2026-11-08: Askara sat down to drink while her owner walked on (the follow's anchor tracker had not looked at him for
// 3 s and read him as standing), the follow stood her straight up and the drink was lost. The leader is now looked at every tick.
TEST_CASE("RecoverRules: the player leading the bot is looked at every tick for the rest rule", "[ClassicRecoverRules]")
{
    using namespace Playerbot::Classic;
    LeaderStillTracker t;
    CHECK(t.since_moved_ms(1000) == ~0u);              // no leader seen
    t.note(42, 10.f, 10.f, 1000);                      // first seen: counts as just moved, no sitting yet
    CHECK(t.since_moved_ms(1000) == 0u);
    t.note(42, 10.5f, 10.f, 2000);                     // shuffling on the spot (under 1 y) is standing
    CHECK(t.since_moved_ms(4000) == 3000u);
    CHECK(LedMaySitDown({ false, ~0u, SinceLeaderMovedMs(~0u, t.since_moved_ms(4000)) }));
    t.note(42, 14.f, 10.f, 4100);                      // he walks on: no sitting, even when the follow's tracker reads "still"
    CHECK_FALSE(LedMaySitDown({ false, ~0u, SinceLeaderMovedMs(~0u, t.since_moved_ms(4200)) }));
    CHECK(LedMaySitDown({ false, ~0u, SinceLeaderMovedMs(~0u, t.since_moved_ms(4100 + kLedAnchorStillMs)) }));
    t.note(7, 14.f, 10.f, 9000);                       // another leader (the owner left the map): counts as just moved
    CHECK(t.since_moved_ms(9000) == 0u);
    t.note(0, 0.f, 0.f, 9500);                         // no player leads it: unknown, taken as still
    CHECK(t.since_moved_ms(9500) == ~0u);
    CHECK(SinceLeaderMovedMs(500u, 9000u) == 500u);    // the more recent of the two trackers wins
}

// Bug 648 (VempirE, 2026-12-10): under "lead on" the tank pulled on while the bot healer and the casters were low or still drinking.
TEST_CASE("RecoverRules: the leading tank waits for a low bot or anyone drinking, not for a player who is not drinking", "[ClassicRecoverRules]")
{
    using namespace Playerbot::Classic;
    CHECK(LedMemberHoldsPull(true, kLedDrinkBelowManaPct - 1, false));    // a low bot caster or healer: it sits down when the tank stops
    CHECK_FALSE(LedMemberHoldsPull(true, kLedDrinkBelowManaPct, false));  // at the mark its drink starts at: no wait (GitHub #23)
    CHECK(LedMemberHoldsPull(true, 80, true));                            // a bot still drinking: let it finish
    CHECK_FALSE(LedMemberHoldsPull(true, kLedDrinkDoneManaPct, true));    // its drink is done
    CHECK_FALSE(LedMemberHoldsPull(false, 10, false));                    // a player who is not drinking (a dry player healer: kLedTrashHealerManaPct)
    CHECK(LedMemberHoldsPull(false, 40, true));                           // a player who sat down to drink is waited for
    CHECK_FALSE(LedMemberHoldsPull(true, -1, true));                      // no mana at all (a warrior or rogue eating)
    CHECK(kLedTrashHealerManaPct < kLedDrinkBelowManaPct);                // the player healer's mark is the lower one
    CHECK(kLedDpsDrinkHoldCapMs >= 36000u);                                // one drink from empty to kLedDrinkDoneManaPct (dev, 10 Dec)
}

TEST_CASE("LeadManaWait: the tank's hold for mana is seen by its group while the gate keeps noting it, and ends a few seconds after (bug 648)",
          "[recoverrules]")
{
    using namespace Playerbot;
    uint64 const group = 0xC0FFEEull, other = 0xBEEFull;
    CHECK_FALSE(LeadManaWait::Holding(group, 1000));
    LeadManaWait::Note(group, 1000);
    CHECK(LeadManaWait::Holding(group, 1000));
    CHECK(LeadManaWait::Holding(group, 1000 + LeadManaWait::kFreshMs));
    CHECK_FALSE(LeadManaWait::Holding(other, 1000));                          // another group's tank
    CHECK_FALSE(LeadManaWait::Holding(group, 1001 + LeadManaWait::kFreshMs)); // the gate stopped noting: the hold ended
    CHECK_FALSE(LeadManaWait::Holding(group, 1000));                          // and the note is gone
}
