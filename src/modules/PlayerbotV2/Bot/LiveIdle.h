#pragma once
// Playerbot.World.LiveIdle: world bots stand around like the real players in the live captures (1-9 Dec 2026, 28 captures, 67 hours,
// 2355 player-hours of other players in sight; private miner openworld.py). What live players do while they stand:
//  - one-shot emotes are rare: about 1.2 per player-hour in the open world (wave 3 is two thirds of them, then laugh, talk, rude,
//    kiss, chicken, shout, flex, bow, applaud, shy) and far fewer in the capitals; a player who stands still never hops (stand jumps
//    p75 = 0) and nobody dances. Our ambient emote / fidget / state emote rules fired every 20 s - 8 min (tens per hour).
//  - 6.3 % of the open-world players and 4.8 % of the capital players are sitting when they come into sight, 0.8 % / 0.15 % lie down.
//    Ours sat only to eat or drink.
// Applies only to world bots (no owner character): companions and hired bots keep their old behaviour. Off: nothing changes.
#include "Define.h"
#include "Config.h"
#include "Bot/BotSnapshotView.h"
#include "Bot/BotAI.h"
#include <algorithm>
#include <cstddef>

namespace Playerbot::LiveIdle {

struct Cfg
{
    bool   on;
    float  emotes_per_hour;   // Playerbot.World.LiveIdle.EmotesPerHour: one-shot emotes per hour of standing still
    uint32 sit_pct;           // Playerbot.World.LiveIdle.SitPct: share of standstills (20 s+) that end in sitting down
    uint32 sleep_pct;         // Playerbot.World.LiveIdle.SleepPct: share that end in lying down (rested areas and the open world)
    uint32 sit_after_ms;      // Playerbot.World.LiveIdle.SitAfterSec: how long a bot stands still before it may sit
};

inline Cfg const& Config()
{
    // Read once: the rules run on many threads and a reload of the bot conf is a restart on the dev realm.
    static Cfg const c = []
    {
        Cfg k;
        k.on              = sConfigMgr->GetBoolDefault("Playerbot.World.LiveIdle", false, true);
        k.emotes_per_hour = std::clamp(sConfigMgr->GetFloatDefault("Playerbot.World.LiveIdle.EmotesPerHour", 1.2f, true), 0.0f, 60.0f);
        k.sit_pct         = uint32(std::clamp(sConfigMgr->GetIntDefault("Playerbot.World.LiveIdle.SitPct", 20, true), 0, 100));
        k.sleep_pct       = uint32(std::clamp(sConfigMgr->GetIntDefault("Playerbot.World.LiveIdle.SleepPct", 2, true), 0, 100));
        k.sit_after_ms    = uint32(std::clamp(sConfigMgr->GetIntDefault("Playerbot.World.LiveIdle.SitAfterSec", 20, true), 5, 600)) * 1000u;
        if (k.sit_pct + k.sleep_pct > 100) k.sleep_pct = 100 - k.sit_pct;
        return k;
    }();
    return c;
}

// The bot is a world bot and the live idle mode is on.
inline bool Applies(BotSnapshotView const& s)
{
    return Config().on && !s.has_owner_character();
}

inline uint32 Mix(uint32 a, uint32 b)
{
    uint32 h = a * 2654435761u ^ (b + 0x9E3779B9u + (a << 6) + (a >> 2));
    h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; h *= 3266489917u; h ^= h >> 16;
    return h;
}

// Gap until this bot's next ambient emote: spread 0.25x .. 1.75x of the mean (60 / EmotesPerHour minutes), a fresh draw after each one.
inline uint32 EmoteGapMs(BotSnapshotView const& s, uint32 last_emote_ms)
{
    float const rate = Config().emotes_per_hour;
    if (rate <= 0.0f) return 0xFFFFFFFFu;
    float const mean_ms = 3600000.0f / rate;
    float const f = 0.25f + 1.5f * float(Mix(uint32(s.bot_id()), last_emote_ms) % 1000u) / 1000.0f;
    return uint32(std::min(mean_ms * f, 4.0e9f));
}

// An ambient emote is due for this world bot. A bot that never emoted starts its clock at its first standstill.
inline bool EmoteDue(BotSnapshotView const& s, BotAI& ai, uint32 now_ms)
{
    uint32 last = ai.last_ambient_emote_ms();
    if (last == 0)
    {
        // First look: put the clock at a random point of a gap, so a crowd of fresh bots does not wave at the same minute.
        uint32 const gap = EmoteGapMs(s, 1u);
        last = now_ms - std::min(now_ms, gap == 0xFFFFFFFFu ? 0u : Mix(uint32(s.bot_id()), 7u) % std::max(gap, 1u));
        ai.set_last_ambient_emote_ms(std::max(last, 1u));
        return false;
    }
    uint32 const gap = EmoteGapMs(s, last);
    return gap != 0xFFFFFFFFu && now_ms - last >= gap;
}

// Live open-world mix (one-shot emote ids, counts from the captures).
inline uint32 PickEmote(BotSnapshotView const& s, uint32 now_ms)
{
    struct W { uint32 emote, weight; };
    static constexpr W kMix[] = {
        { 3, 179 } /*wave*/, { 11, 25 } /*laugh*/, { 1, 18 } /*talk*/, { 14, 15 } /*rude*/, { 17, 5 } /*kiss*/, { 19, 4 } /*chicken*/,
        { 22, 4 } /*shout*/, { 23, 3 } /*flex*/, { 2, 3 } /*bow*/, { 21, 2 } /*applaud*/, { 24, 2 } /*shy*/,
    };
    uint32 total = 0;
    for (W const& w : kMix) total += w.weight;
    uint32 roll = Mix(uint32(s.bot_id()), now_ms / 1000u) % total;
    for (W const& w : kMix)
    {
        if (roll < w.weight) return w.emote;
        roll -= w.weight;
    }
    return 3;
}

// A gesture at an NPC (talk, bow, point at a vendor, banker, station): live players do not animate at NPCs, so a world bot keeps one
// in NpcGesturePct (default 12) of the times the old rules would have made one. Old behaviour when off.
inline uint32 NpcGesturePct()
{
    static uint32 const v = uint32(std::clamp(sConfigMgr->GetIntDefault("Playerbot.World.LiveIdle.NpcGesturePct", 12, true), 0, 100));
    return v;
}

inline bool NpcGestureOk(BotSnapshotView const& s, uint32 now_ms)
{
    if (!Applies(s)) return true;
    return Mix(uint32(s.bot_id()) ^ 0x6E57u, now_ms / 1000u) % 100u < NpcGesturePct();
}

enum class Settle : uint8 { Stand, Sit, Sleep };

// What a world bot does at the end of a standstill that began at `still_since_ms` (one roll per standstill).
inline Settle SettleRoll(BotSnapshotView const& s, uint32 still_since_ms)
{
    uint32 const r = Mix(uint32(s.bot_id()) ^ 0x5EA7u, still_since_ms) % 100u;
    Cfg const& c = Config();
    if (r < c.sit_pct) return Settle::Sit;
    if (r < c.sit_pct + c.sleep_pct) return Settle::Sleep;
    return Settle::Stand;
}

} // namespace Playerbot::LiveIdle
