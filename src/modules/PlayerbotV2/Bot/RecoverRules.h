// Pure rules for "is it safe to sit down and eat / drink" (Classic::SafeToRecover), kept free of snapshot types so the
// thresholds can be tested.

#pragma once

namespace Playerbot::Classic {

// A hostile blocks sitting down only when it is engaged with the bot's side (its victim is the bot or a group member) and
// close enough to join in. The old rule counted every enemy with any victim within 45 y, so a dungeon healer never sat:
// some pack member or patrol is always within 45 y (Deadmines, live 2026-10-10: priest at 87 % "not_safe_to_sit", started
// the next fights at 64 % and was dry two pulls later).
constexpr float kRecoverEnemyRange = 30.0f;      // aggro reach (20 y at most for same-level mobs) plus a margin
constexpr float kRecoverMemberFightRange = 45.0f;

inline bool EnemyBlocksRecovery(bool victim_is_bot_or_group, float dist2)
{
    return victim_is_bot_or_group && dist2 < kRecoverEnemyRange * kRecoverEnemyRange;
}

inline bool MemberFightBlocksRecovery(float dist2)
{
    return dist2 < kRecoverMemberFightRange * kRecoverMemberFightRange;
}

// A player's bots rest like the player would (the owner, 2026-10-29: "they sit down, stand up, sit down, stand up ... I want them to look
// a wee bit more lifelike"; "it's only the bots that need it, a rogue or warrior has no need to sit down"). In UBRS on RC5 the dungeon
// healer drank at 81-87 % mana every time the group stopped (Harmony 12 drinks in 7 minutes), the casters below 70 %, and the
// personality's food mark sent fighters to eat at up to 90 % health; every step of the player stood them up and the next stop sat them
// down with a new item. The rule:
//   - sit only when it is needed: a drink below kLedDrinkBelowManaPct, food below kLedEatBelowHpPct (a rogue or warrior has no mana
//     and only eats when properly hurt);
//   - stay down until full (PickRecovery's 95 %);
//   - not while the player (or the tank the bot keeps to) is walking on, and not again within kLedResitMs of standing up, so a bot
//     the follow got up walks with the group instead of dropping back down at the next pause.
constexpr int kLedDrinkBelowManaPct = 60;
constexpr int kLedEatBelowHpPct = 55;
// The healer of a player's five-man the leading tank stops for on trash: out of mana, the "oom" a healer says. Above it the tank pulls
// on (no top-up waits, GitHub #23); below it the group stands, so the healer's drink (it waits for a still group) can start.
constexpr int kLedHealerOomManaPct = 25;
constexpr int kLedHealerOomDoneManaPct = 80;
// The leading tank of a player's five-man ("lead on") waits for mana on trash only for a healer this dry: it then holds the pull until
// the healer has drunk back to kLedDrinkBelowManaPct (State_Idle's pull gate). With no trash wait at all the tank pulled pack after
// pack, the healer never had the 5 s out of combat it needs to sit down, and went dry (tanklead-1206 AFTER, Sunken Temple: the
// priest at 25 % then 1 %, healer_oom, the tank dead in the Atal'ai Deathwalker room). A player's tank waits for an "oom" healer too.
// Since bug 648 a bot healer is waited for from kLedDrinkBelowManaPct (LedMemberHoldsPull below), so this mark is the one for a PLAYER
// healer who has not sat down to drink: the tank waits for an "oom" player healer as well, not for one at 31-59 %.
constexpr int kLedTrashHealerManaPct = 30;
constexpr unsigned kLedResitMs = 20000;
// The player stood this long: the group has stopped. 3 s on top of the 5 s combat-flicker gate kept a player's bots standing for most of
// the pause after a fight (TheOlz, Discord 2026-12-15: "they often wait a few seconds after dropping combat to decide to drink").
constexpr unsigned kLedAnchorStillMs = 1500;

struct LedRestInputs
{
    bool resting = false;              // already eating / drinking: the hold decides, not this
    unsigned since_stood_ms = ~0u;     // since the bot last got up from eating / drinking (~0u: never)
    unsigned since_anchor_moved_ms = ~0u;   // since the player / anchor last moved (~0u: unknown, taken as still)
};

// Where the player who leads the bot (its owner, else the group's leader) last was, looked at every tick whatever rule runs. The
// follow's anchor tracker is fed only where the follow code runs and forgets a player it has not seen for 3 s, after which it read
// "standing still": in the Violet Hold (2026-11-08) Askara sat down to drink while the owner walked on, the follow stood her straight
// up and the drink was lost. A new or first-seen leader counts as just moved, so nobody sits before he has really stood kLedAnchorStillMs.
struct LeaderStillTracker
{
    unsigned long long leader = 0;   // the leader's guid counter (0: none seen)
    float x = 0.f, y = 0.f;          // where he was when last seen to move
    unsigned moved_ms = 0;           // when he last moved (game ms, never 0 once seen)

    void note(unsigned long long id, float px, float py, unsigned now_ms)
    {
        unsigned const stamp = now_ms ? now_ms : 1u;
        if (id == 0)
        {
            leader = 0;
            moved_ms = 0;
            return;
        }
        float const dx = px - x, dy = py - y;
        if (id != leader || dx * dx + dy * dy > 1.0f)
        {
            leader = id;
            x = px;
            y = py;
            moved_ms = stamp;
        }
    }
    // Since he last moved (~0u: no leader seen).
    unsigned since_moved_ms(unsigned now_ms) const
    {
        return moved_ms != 0 && now_ms >= moved_ms ? now_ms - moved_ms : ~0u;
    }
};

// The rest rule's "since the player / anchor moved": the more recent of the follow's anchor and the leader tracker.
inline unsigned SinceLeaderMovedMs(unsigned since_anchor_ms, unsigned since_leader_ms)
{
    return since_anchor_ms < since_leader_ms ? since_anchor_ms : since_leader_ms;
}

// May a player's bot sit down to eat or drink now (the thresholds are the caller's pick)?
inline bool LedMaySitDown(LedRestInputs const& in)
{
    if (in.resting)
        return true;
    if (in.since_stood_ms < kLedResitMs)
        return false;
    return in.since_anchor_moved_ms >= kLedAnchorStillMs;
}

// The rest leash: a player's bot that already sits with food or a drink is not stood up by the follow the moment he walks on. It stays
// down while he is within kLedRestLeashYd and for at most kLedRestLeashMs after he set off, then gets up and catches up (TheOlz, Discord
// 2026-12-15: "they break it almost as soon as I move ... with AzerothCore bots I can run away a bit and they continue drinking").
// The follow, the slot move and the recall stand down for it (State_InGroup's movement_owned_elsewhere); a mob on the group still
// stands the bot up first (ingroup:stand_to_defend).
constexpr float kLedRestLeashYd = 28.0f;
constexpr unsigned kLedRestLeashMs = 10000;

struct LedRestLeashInputs
{
    bool resting = false;              // eating or drinking now
    float anchor_dist_yd = 0.f;        // how far the player / anchor the bot follows is
    unsigned since_walk_off_ms = 0;    // since he first moved during this rest (0: he has not moved since the bot sat)
    int mana_pct = -1;                 // -1: no mana
    int hp_pct = 100;
};

// Does the bot keep its seat this tick (the follow leaves it alone)?
inline bool LedRestKeepsSeat(LedRestLeashInputs const& in)
{
    if (!in.resting)
        return false;
    if (in.since_walk_off_ms == 0)   // he has not moved since the bot sat: the rest rule's own hold decides
        return true;
    // Drinking or eating runs to full (PickRecovery's 95 %), so no early stand-up mark here: the leash alone ends it.
    return in.anchor_dist_yd <= kLedRestLeashYd && in.since_walk_off_ms < kLedRestLeashMs;
}

// "Tank leads" in a five-man: the mana wait before a pull. GitHub #23 took the trash wait out, because the 90 % party mark stopped the group
// at nearly every pack; 81712ebbc5 brought it back for a nearly dry healer (kLedTrashHealerManaPct). Karrz 2026-12-10 took VempirE's idea on
// bug 648: the tank pulled on while the bot healer and the casters were low or still sitting with a drink. A member holds the pull when it
// is a bot mana user (healer or not) under the mark its own drink starts at (kLedDrinkBelowManaPct), or anyone, bot or player, who sits
// with a drink and is not yet at kLedDrinkDoneManaPct. A player who is not drinking watches his own mana; only a nearly dry player healer
// holds the tank (kLedTrashHealerManaPct, State_Idle's pull gate).
constexpr int kLedDrinkDoneManaPct = 95;           // PickRecovery's to_full mark: a player's bots drink to here
// One drink from empty to kLedDrinkDoneManaPct, with the sit-down and the stand-up: the wait for a caster's drink ends after this. A caster
// with nothing to drink is not waited on longer. The healer's wait keeps the five-man healer cap (Classic::kPullReadyDungeonHealerHoldCapMs).
// lead648-1210 r2 on dev (10 Dec): a level 15 mage drank from 1 % and stood at 79 % when 30 s ran out; empty to 95 % is about 36 s.
constexpr unsigned kLedDpsDrinkHoldCapMs = 45000;

// mana_pct < 0: the member has no mana.
inline bool LedMemberHoldsPull(bool is_bot, int mana_pct, bool drinking)
{
    if (mana_pct < 0)
        return false;
    if (drinking && mana_pct < kLedDrinkDoneManaPct)
        return true;
    return is_bot && mana_pct < kLedDrinkBelowManaPct;
}

} // namespace Playerbot::Classic
