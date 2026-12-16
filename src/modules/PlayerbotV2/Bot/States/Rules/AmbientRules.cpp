// AmbientRules - Refactor #3 pass 11/12. Migrates top-level ambient/PvP rules
// out of the State_Idle tail:
//   - idle:assist_friend_pvp  : grouped bot's friend is being attacked by a
//                                hostile player -> start_attack on the attacker.
//   - idle:pvp_help_callout   : bot in low-HP open-world PvP attack -> /say
//                                "help! pvp <zone>" with a 5-min lockout.
//   - idle:yell_lfg           : solo level-60+ bot in a rested area (city/inn)
//                                /yells a role-flavored LFG line every ~22 min.
//   - idle:ambient_emote      : Roleplay-personality bot in a rested area emits
//                                a flavor /wave / /cheer / /salute targeted at
//                                a random groupmate (or untargeted solo).
//                                Added in pass 12 after IdleRule signature was
//                                extended to thread GroupSnapshotView.

#include <atomic>
#include <cstring>
#include <mutex>
#include "StringFormat.h"
#include "Bot/IdleRule.h"
#include "Group/GroupSnapshot.h"
#include "Bot/BotAI.h"
#include "Bot/BotSnapshotView.h"
#include "Bot/BotIntentEmitter.h"
#include "Bot/BotIntent.h"
#include "Bot/BotTextMgr.h"
#include "Bot/LiveIdle.h"
#include "DB2Stores.h"
#include "World.h"
#include "Util/ConfigReader.h"
#include "Services.h"
#include "Bot/DeathHotspots.h"
#include "Bot/States/MaintainHelpers.h"   // States::ChunkedWalkToward
#include "Travel/QuestHubDatabase.h"
#include "Travel/TownNpcIndex.h"
#include "Travel/ReachMemory.h"
#include "GameTime.h"
#include "Bot/TownLife.h"
#include "Bot/AhLive.h"
#include "Bot/States/Rules/AhUpgradeCount.h"
#include "Bot/TownErrand.h"
#include "Bot/TownErrandConfig.h"
#include "Bot/ClassicUpkeep.h"
#include "Bot/RecipeDifficulty.h"
#include "Combat/Apl/ApClassicHeal.h"   // idle:kind_heal: the class heal and its rank
#include "ClassicSpec.h"                // Classic::IsSingleSpecClass
#include "SharedDefines.h"
#include "Player.h"   // EQUIPMENT_SLOT_MAINHAND for the station-tool swap
#include "GameObjectData.h"
#include "ObjectMgr.h"
#include "Item.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "Fleet/GateDuels.h"
#include "Fleet/Gathering.h"
#include "Fleet/StrangerBoard.h"
#include "Random.h"
#include "Bot/ClassicUpkeep.h"
#include "Bot/ShareMobs.h"
#include "Bot/ChannelTalk.h"
#include "Bot/ChannelChat.h"
#include "Bot/PartyLink.h"
#include "Bot/BotRegistry.h"
#include "Bot/BotBridge.h"
#include "Bot/Gear/BotGearGenerator.h"   // Gear::IsFishingPole
#include "Fleet/BotPool.h"
#include "Fleet/OwnerRegistry.h"
#include "Fleet/WorldPvpConfig.h"
#include "Util.h"
#include "Log.h"
#include "Config.h"
#include "Bot/World/ZonePicker.h"
#include "GameTime.h"
#include "WorldStateMgr.h"   // idle:scourge_invasion reads the realm "zone invaded" states
#include "UnitDefines.h"   // UNIT_NPC_FLAG_FLIGHTMASTER / _QUESTGIVER

#include <string>

namespace Playerbot {

namespace {

// ---------- idle:assist_friend_pvp ----------
bool AssistFriendPvpGate(BotSnapshotView const& s, BotAI&, GroupSnapshotView const&,uint32)
{
    if (!s.is_alive()) return false;
    if (!s.in_group()) return false;
    if (s.in_combat()) return false;
    if (s.in_battleground() || s.is_in_dungeon()) return false;
    if (s.is_casting()) return false;
    return true;
}

bool AssistFriendPvpFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&,BotIntentEmitter& emit, uint32)
{
    float self_xa = 0.f, self_ya = 0.f, self_za = 0.f;
    s.position(self_xa, self_ya, self_za);
    ObjectGuid best_attacker;
    float      best_d2 = 1e9f;
    for (auto const& e : s.nearby_enemies())
    {
        if (!e.is_player) continue;
        if (e.hp <= 0) continue;
        if (e.victim.IsEmpty()) continue;
        if (e.victim == s.raw().guid) continue;
        bool victim_is_friend = false;
        for (auto const& f : s.nearby_friends())
        {
            if (!f.is_player) continue;
            if (f.guid != e.victim) continue;
            if (f.hp <= 0) continue;
            victim_is_friend = true;
            break;
        }
        if (!victim_is_friend) continue;
        const float dx = e.x - self_xa;
        const float dy = e.y - self_ya;
        const float dz = e.z - self_za;
        const float d2 = dx*dx + dy*dy + dz*dz;
        if (d2 < best_d2)
        {
            best_d2 = d2;
            best_attacker = e.guid;
        }
    }
    if (best_attacker.IsEmpty() || best_d2 >= 40.0f * 40.0f) return false;
    if (!emit.start_attack(best_attacker)) return false;
    ai.set_last_rule_fired("idle:assist_friend_pvp");
    return true;
}

// ---------- idle:world_pvp_flag / idle:world_pvp_ambush ----------
// World PvP of the world bots on a PvP or free-for-all realm (Fleet/WorldPvp.h). A flagged bot keeps its PvP flag on as a player who
// typed /pvp; a hunter (a flagged bot too) sometimes attacks an enemy it sees, a roll per enemy every RollMinutes. Only free world
// bots: never a companion, a hired bot or a bot in a group, never in a battleground, dungeon, raid or capital.
namespace F = ::Playerbot::V2::Fleet;

static bool FreeWorldBotForPvp(BotSnapshotView const& s)
{
    return s.is_alive() && !s.has_owner_character() && !s.in_group() && !s.in_battleground() && !s.is_in_instance()
        && !s.is_in_dungeon() && !s.is_sanctuary() && !::Playerbot::V2::World::IsVanillaCapitalZone(s.zone_id());
}

// The PvP button of the bot follows its temper: on for a flagged bot (it stays flagged everywhere); off for the others, which then
// carry the flag only where the realm puts it on everyone (hostile territory), and lose it 5 minutes after leaving it, as a player.
// A bot whose button was turned on here and whose temper is no longer flagged (the setting changed, a normal realm now) turns it off.
static bool WantsPvpFlag(BotSnapshotView const& s)
{
    F::LiveWorldPvp const w = F::CurrentWorldPvp();
    return F::IsPvpFlagged(w.cfg, w.realm, uint64(s.bot_id()));
}

bool WorldPvpFlagGate(BotSnapshotView const& s, BotAI&, GroupSnapshotView const&, uint32)
{
    if (s.in_combat() || s.has_owner_character() || s.in_group() || !s.is_alive() || s.in_battleground()) return false;
    return WantsPvpFlag(s) != s.pvp_wanted();
}

bool WorldPvpFlagFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, BotIntentEmitter& emit, uint32)
{
    if (!emit.set_pvp(WantsPvpFlag(s))) return false;
    ai.set_last_rule_fired("idle:world_pvp_flag");
    return true;
}

bool WorldPvpAmbushGate(BotSnapshotView const& s, BotAI&, GroupSnapshotView const&, uint32)
{
    if (s.in_combat() || s.is_casting() || !FreeWorldBotForPvp(s)) return false;
    if (s.hp_pct() < 80 || s.raw().movement.is_mounted) return false;
    F::LiveWorldPvp const w = F::CurrentWorldPvp();
    return F::IsPvpHunter(w.cfg, w.realm, uint64(s.bot_id()));
}

bool WorldPvpAmbushFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, BotIntentEmitter& emit, uint32 now_ms)
{
    F::LiveWorldPvp const w = F::CurrentWorldPvp();
    uint64 const now_s = uint64(GameTime::GetGameTime());
    float bx, by, bz;
    s.position(bx, by, bz);
    NearbyUnit const* best = nullptr;
    float best_d = 35.0f;   // what a player sees coming: a rogue still has to walk in from here
    auto consider = [&](NearbyUnit const& u)
    {
        if (!u.is_player || u.hp <= 0 || u.untargetable || !u.in_los || u.guid == s.raw().guid) return;
        if (!F::LevelOk(w.cfg, uint32(s.level()), uint32(u.level))) return;
        bool const is_bot = Services::Registry().has(BotId(u.guid.GetCounter()));
        if (is_bot && !w.cfg.attack_bots) return;
        if (ai.start_attack_recently_refused(u.guid.GetCounter(), now_ms)) return;
        float const d = std::hypot(u.x - bx, u.y - by);
        if (d >= best_d || std::fabs(u.z - bz) > 12.0f) return;
        if (!F::AttackRoll(w.cfg, w.realm, uint64(s.bot_id()), u.guid.GetCounter(), now_s)) return;
        best = &u;
        best_d = d;
    };
    for (auto const& u : s.nearby_enemies())
        consider(u);
    // Free-for-all: the bot's own faction is fair game too (start_attack is refused by the server where it is not, and that
    // target is then left alone for a while).
    if (w.realm == F::RealmPvp::Ffa)
        for (auto const& u : s.nearby_friends())
            if (!u.is_in_group)
                consider(u);
    if (!best) return false;
    // The class's own first hit (F::PvpOpeners): the first one known, ready and in range. A caster that opens with a spell does not
    // also start a melee swing (it would run in); a warrior's Charge and every class without a fitting opener start the attack.
    bool const in_form = s.has_aura(768) || s.has_aura(5487) || s.has_aura(9634);   // cat, bear, dire bear
    F::PvpOpener const* list = nullptr;
    int const n = F::PvpOpeners(s.cls(), in_form, list);
    bool const has_seal = s.has_aura(21084) || s.has_aura(20375) || s.has_aura(20165) || s.has_aura(20166) || s.has_aura(21082);
    uint32 opener = 0;
    for (int i = 0; i < n && !opener; ++i)
    {
        F::PvpOpener const& o = list[i];
        if (best_d < o.min_yards || best_d > o.max_yards || (o.needs_seal && !has_seal)) continue;
        if (s.knows_spell(o.spell) && s.is_ready(o.spell)) opener = o.spell;
    }
    bool const melee_too = !opener || opener == 100;   // Charge, or no opener: swing as well
    if (opener && !emit.cast(opener, best->guid)) opener = 0;
    if ((melee_too || !opener) && !emit.start_attack(best->guid) && !opener) return false;
    ai.set_last_rule_fired("idle:world_pvp_ambush");
    TC_LOG_INFO("playerbot.v2", "[world_pvp] {} lvl={} cls={} zone={} attacks {} {} lvl={} at {:.0f} y, opener {} ({} realm)", s.name(),
                uint32(s.level()), uint32(s.cls()), s.zone_id(), Services::Registry().has(BotId(best->guid.GetCounter())) ? "bot" : "player",
                best->guid.GetCounter(), uint32(best->level), best_d, opener, w.realm == F::RealmPvp::Ffa ? "free-for-all" : "PvP");
    return true;
}

// ---------- idle:assist_group_pve ----------
// PvE mirror of assist_friend_pvp: a group member is in combat with
// a creature but the bot is OOC. Real players see "my groupmate is
// being attacked" and open up. Without this, a hunter who pulls a
// mob solo while two other hunters stand 20y away gets no support.
//
// Open-world only for v1. BG scripts and dungeon scripts own their
// own engagement choreography (skull mark, tank pull, etc.) — a
// generic assist would risk pulling extra mobs the script doesn't
// want pulled. Re-evaluate dungeon scope only with evidence that
// the existing tank/heal/engage chain misses cases.
bool AssistGroupPveGate(BotSnapshotView const& s, BotAI& ai,
                        GroupSnapshotView const& g, uint32)
{
    if (!s.is_alive()) return false;
    // Told to stay: keep the spot (it still fights back when attacked).
    if (ai.is_manual_mode(s.published_at_ms()) && ai.owner_command() == BotAI::OwnerCommand::Stay) return false;
    if (!g.exists()) return false;
    if (s.in_combat()) return false;
    if (s.is_casting()) return false;
    if (s.raw().movement.is_mounted) return false;
    if (s.in_battleground() || s.is_in_dungeon()) return false;
    return true;
}

bool AssistGroupPveFire(BotSnapshotView const& s, BotAI& ai,
                        GroupSnapshotView const& g,
                        BotIntentEmitter& emit, uint32)
{
    auto const* members = g.members();
    if (!members || members->empty()) return false;
    float bx, by, bz; s.position(bx, by, bz);
    ObjectGuid best_attacker;
    float      best_d2 = 40.0f * 40.0f;     // engage range cap
    for (auto const& e : s.nearby_enemies())
    {
        if (e.is_player)        continue;   // PvE flavour only
        if (e.hp <= 0)          continue;
        if (e.victim.IsEmpty()) continue;
        if (e.victim == s.raw().guid) continue;  // already on us → in_combat
        // e.victim must be a live group member on our map (excluding self).
        bool victim_is_groupmate = false;
        for (auto const& m : *members)
        {
            if (m.guid == s.raw().guid) continue;
            if (m.guid != e.victim)     continue;
            if (m.hp <= 0)              continue;
            if (m.map_id != s.map_id()) continue;
            victim_is_groupmate = true;
            break;
        }
        if (!victim_is_groupmate) continue;
        const float dx = e.x - bx, dy = e.y - by, dz = e.z - bz;
        const float d2 = dx*dx + dy*dy + dz*dz;
        if (d2 < best_d2) { best_d2 = d2; best_attacker = e.guid; }
    }
    if (best_attacker.IsEmpty()) return false;
    if (!emit.start_attack(best_attacker)) return false;
    ai.set_last_rule_fired("idle:assist_group_pve");
    return true;
}

// ---------- idle:pvp_help_callout ----------
bool PvpHelpCalloutGate(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&,uint32)
{
    if (!s.is_alive()) return false;
    if (!s.in_group()) return false;
    if (s.in_battleground()) return false;
    if (!s.under_player_attack()) return false;
    if (s.hp_pct() >= 40) return false;
    const uint32 pw_now_ms = s.published_at_ms();
    const uint64 pw_key = (uint64(7) << 32) | uint64(0xDEADu);
    return !ai.action_recently_tried(BotAI::ActionKind::BgCallout, pw_key, pw_now_ms);
}

bool PvpHelpCalloutFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&,BotIntentEmitter& emit, uint32)
{
    uint32 const area_id = s.area_id();
    std::string area_name;
    if (auto const* ae = sAreaTableStore.LookupEntry(area_id))
        area_name = ae->AreaName[sWorld->GetDefaultDbcLocale()];
    if (area_name.empty())
        area_name = std::to_string(area_id);
    const std::string msg = "help! pvp " + area_name;
    if (!emit.say(msg)) return false;
    const uint32 pw_now_ms = s.published_at_ms();
    const uint64 pw_key = (uint64(7) << 32) | uint64(0xDEADu);
    ai.note_action_retry(BotAI::ActionKind::BgCallout, pw_key, pw_now_ms);
    ai.set_last_rule_fired("idle:pvp_help_callout");
    return true;
}

// Playerbot.World.TownLife (default 1): the shows below and the level-gated LFG yells. Read once at start.
bool TownLifeEnabled()
{
    static bool const on = sConfigMgr->GetBoolDefault("Playerbot.World.TownLife", true, true);
    return on;
}

// ---------- idle:yell_lfg ----------
// A solo bot in a rested area (town / inn) now and then calls for a group. The level-60 bots call for any group; a bot of a dungeon's
// level names that dungeon, but only a few take part at a time. Nothing here forms a group: a bot joins one only when a real player
// invites it (the invite rules), so a dungeon is never run by bots alone and costs no RAM until a player asks for it.
bool YellLfgGate(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&,uint32)
{
    if (s.in_group()) return false;
    if (s.level() < 13) return false;
    if (s.has_owner_character()) return false;
    // A rested place (an inn or a city: the resting flag; the rested pool stays after the bot leaves town), or a capital.
    if (!s.raw().identity.in_rest_area && !::Playerbot::V2::World::IsVanillaCapitalZone(s.zone_id())) return false;
    if (ai.personality().verbosity == Verbosity::Silent) return false;
    if (s.is_moving() || s.in_combat() || s.is_casting()) return false;
    if (s.raw().movement.is_mounted) return false;
    constexpr uint32 kYellThrottleMs = 22u * 60u * 1000u;   // one call per bot per 22 minutes (the realm-wide 20 s faction slot still holds)
    const uint32 yell_now_ms = s.published_at_ms();
    // Below level 60 only a share of the bots call at a time (a different set every 22 minutes).
    if (s.level() < 60 && (!TownLifeEnabled() || !V2::TownLife::TakesPart(s.bot_id(), 3u, yell_now_ms, 15u, kYellThrottleMs))) return false;

    if (ai.last_yell_lfg_ms() == 0)
    {
        const uint32 stagger = (s.bot_id() * 9173u) % kYellThrottleMs;
        const uint32 base = yell_now_ms > kYellThrottleMs
                            ? yell_now_ms - kYellThrottleMs
                            : 0u;
        ai.set_last_yell_lfg_ms(base + stagger);
    }
    const uint32 last_yell = ai.last_yell_lfg_ms();
    return yell_now_ms != 0 && yell_now_ms >= last_yell &&
           (yell_now_ms - last_yell) >= kYellThrottleMs;
}

bool YellLfgFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&,BotIntentEmitter& emit, uint32)
{
    const uint32 yell_now_ms = s.published_at_ms();
    const Role role = ai.effective_role(s);
    uint8 const role_bit = role == Role::Tank ? V2::ChannelTalk::kTank : role == Role::Healer ? V2::ChannelTalk::kHealer : V2::ChannelTalk::kDps;
    const uint32 sel_seed = (s.bot_id() ^ (yell_now_ms / (22u * 60u * 1000u)));
    // A bot of a dungeon's level names the dungeon.
    char const* dungeon = s.level() < 60 ? V2::TownLife::LfgDungeonFor(s.level(), sel_seed) : nullptr;
    // Playerbot.Chatter.LfgChannel: the call goes to the LookingForGroup channel (or the zone's General), like a player's, with many
    // shapes and never a line that went out a moment ago; one call per faction per 20 s realm-wide. 0 = the old /yell in town.
    if (Services::Config().chatter_lfg_channel())
    {
        uint32 const lfg = V2::ChannelChat::LfgChannelId();
        uint32 const channel = (lfg && urand(0, 99) < 60) ? lfg : 1u;
        std::string line;
        for (uint32 attempt = 0; attempt < 4 && line.empty(); ++attempt)
        {
            line = V2::ChannelTalk::LfgCallLine(role_bit, dungeon, s.level(), urand(0, 0xFFFFFF));
            if (!V2::ChannelChat::LfgCallSlot(s.is_alliance(), line, yell_now_ms))
                line.clear();
        }
        ai.set_last_yell_lfg_ms(yell_now_ms);   // a refused slot waits for the bot's next turn as well
        if (line.empty())
            return false;
        V2::TownLife::Counters().lfg_calls.fetch_add(1, std::memory_order_relaxed);
        emit.emit(ChatIntent{ ChannelChatIntent{ uint8(channel), std::move(line) } });
        ai.set_last_rule_fired("idle:yell_lfg");
        return true;
    }
    std::string line = V2::ChannelTalk::LfgCallLine(role_bit, dungeon, s.level(), sel_seed);
    V2::TownLife::Counters().lfg_calls.fetch_add(1, std::memory_order_relaxed);
    emit.yell_world(line);
    ai.set_last_yell_lfg_ms(yell_now_ms);
    ai.set_last_rule_fired("idle:yell_lfg");
    return true;
}

// ---------- idle:ambient_sit ----------
// No longer sits: a bot sits only while it eats or drinks (idle:ooc_eat_food), never to wait or regenerate. The rule stays because its
// gate keeps ai.last_moving_ms() current, which the fidget, look-around and wander-pause rules read as "has stood still a while".
bool AmbientSitGate(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, uint32)
{
    if (s.is_moving())
        ai.set_last_moving_ms(s.published_at_ms());
    else if (ai.last_moving_ms() == 0)
        ai.set_last_moving_ms(s.published_at_ms());   // just spawned: count the standstill from now
    return false;
}

bool AmbientSitFire(BotSnapshotView const&, BotAI&, GroupSnapshotView const&, BotIntentEmitter&, uint32)
{
    return false;
}

// ---------- idle:live_sit ----------
// Playerbot.World.LiveIdle (Bot/LiveIdle.h): a world bot that has stood still SitAfterSec rolls once per standstill and sits down
// (SitPct) or lies down (SleepPct), as 6 % of the open-world players and 5 % of the capital players on live are sitting when they come
// into sight. It gets up when it moves or casts (the API stands a sitting or lying bot up first). Its own clock and a priority above the
// town and rpg errands: the bots that stand longest are the ones lingering at a banker or vendor, and those rules hold the tick then
// (the first meter run had the roll at priority 90 and it never came).
bool LiveSitGate(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, uint32)
{
    if (!LiveIdle::Applies(s)) return false;
    uint32 const now_ms = s.published_at_ms();
    if (s.is_moving() || !s.is_alive() || s.in_combat())
    {
        ai.set_live_still_since_ms(0);
        return false;
    }
    if (ai.live_still_since_ms() == 0)
    {
        ai.set_live_still_since_ms(std::max(now_ms, 1u));
        return false;
    }
    uint32 const still_since = ai.live_still_since_ms();
    if (ai.live_settle_rolled_for_ms() == still_since) return false;
    if (now_ms < still_since || now_ms - still_since < LiveIdle::Config().sit_after_ms) return false;
    if (s.is_casting() || s.raw().movement.is_mounted) return false;
    if (s.in_battleground() || s.is_in_dungeon() || s.is_in_raid() || s.is_in_instance()) return false;
    if (s.is_underwater() || s.is_swimming()) return false;
    if (s.raw().social_events.has_duel_request) return false;
    if (s.enemies_within(30.0f) > 0) return false;
    if (ai.active_emote_state() != 0) return false;   // holding a pose already
    if (Classic::IsEating(s) || Classic::IsDrinking(s)) return false;   // already sitting at food or drink
    return true;
}

bool LiveSitFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, BotIntentEmitter& emit, uint32)
{
    uint32 const still_since = ai.live_still_since_ms();
    ai.set_live_settle_rolled_for_ms(still_since);   // one roll per standstill
    LiveIdle::Settle const what = LiveIdle::SettleRoll(s, still_since);
    if (what == LiveIdle::Settle::Stand)
        return false;
    // Lying down only where a player would: a rested area or out in the open, not in a capital's street crowd.
    bool const lie = what == LiveIdle::Settle::Sleep && !::Playerbot::V2::World::IsVanillaCapitalZone(s.zone_id());
    if (lie)
        emit.emit(SetStandStateIntent{3 /*UNIT_STAND_STATE_SLEEP*/});
    else
        emit.sit();
    // One line per bot per standstill, rare by design (SitPct of the 20 s+ stops): INFO so the PC run can count them.
    TC_LOG_INFO("playerbot.v2", "[live_idle] {} {} after {} s still (zone {})", s.name(), lie ? "lies down" : "sits down",
                (s.published_at_ms() - still_since) / 1000u, s.zone_id());
    ai.set_last_rule_fired("idle:live_sit");
    return true;
}

// ---------- idle:live_craft ----------
// Playerbot.World.LiveIdle (Bot/LiveIdle.h CraftConfig): a world bot standing still in a capital crafts a run of one recipe (bandages,
// cloth bolts, blasting powder) about once an hour, as live players do at the bank and the auction house. The run holds the bot while it
// lasts (above the town errands, which would walk it off mid-run); moving, a fight or 3 minutes end it. Reagents it lacks are put in the
// bags once per run, like the station stock of idle:town_errand.
static bool LiveCraftPlaceOk(BotSnapshotView const& s, BotAI& ai)
{
    if (s.in_combat() || !s.is_alive() || s.raw().movement.is_mounted) return false;
    if (s.in_battleground() || s.is_in_dungeon() || s.is_in_raid() || s.is_in_instance()) return false;
    if (s.is_underwater() || s.is_swimming()) return false;
    if (s.raw().social_events.has_duel_request) return false;
    if (s.enemies_within(30.0f) > 0) return false;
    if (ai.active_emote_state() != 0) return false;
    return ::Playerbot::V2::World::IsVanillaCapitalZone(s.zone_id());
}

// Disenchanting (live capitals: 2.7 casts a player-hour, by 900+ players): an enchanter turns the green weapons and armour in its bags
// that it can't wear and its skill reaches into dust at the bank, one after another. Real items only, nothing conjured.
constexpr uint32 kDisenchant = 13262;
constexpr uint16 kEnchanting = 333;

static InventoryItem const* NextToDisenchant(BotSnapshotView const& s, ObjectGuid skip)
{
    if (!s.has_skill(kEnchanting)) return nullptr;
    uint16 const skill = s.skill_value(kEnchanting);
    for (InventoryItem const& it : s.bag_items())
    {
        if (it.quality != ITEM_QUALITY_UNCOMMON || it.is_quest_item || it.equip_slot != 0xFF || it.guid == skip) continue;
        if (it.item_class != ITEM_CLASS_WEAPON && it.item_class != ITEM_CLASS_ARMOR) continue;
        ItemTemplate const* t = sObjectMgr->GetItemTemplate(it.entry);
        if (!t) continue;
        ItemDisenchantLootEntry const* de = Item::GetBaseDisenchantLoot(t, it.quality, it.item_level);
        if (de && de->SkillRequired <= skill)
            return &it;
    }
    return nullptr;
}

static uint32 CountToDisenchant(BotSnapshotView const& s)
{
    uint32 n = 0;
    ObjectGuid none;
    if (!NextToDisenchant(s, none)) return 0;
    uint16 const skill = s.skill_value(kEnchanting);
    for (InventoryItem const& it : s.bag_items())
    {
        if (it.quality != ITEM_QUALITY_UNCOMMON || it.is_quest_item || it.equip_slot != 0xFF) continue;
        if (it.item_class != ITEM_CLASS_WEAPON && it.item_class != ITEM_CLASS_ARMOR) continue;
        if (ItemTemplate const* t = sObjectMgr->GetItemTemplate(it.entry))
            if (ItemDisenchantLootEntry const* de = Item::GetBaseDisenchantLoot(t, it.quality, it.item_level); de && de->SkillRequired <= skill)
                ++n;
    }
    return n;
}

bool LiveCraftGate(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, uint32)
{
    if (!LiveIdle::Applies(s) || LiveIdle::CraftConfig().batches_per_hour <= 0.0f) return false;
    uint32 const now_ms = std::max(s.published_at_ms(), 1u);
    BotAI::LiveCraft& c = ai.live_craft();
    if (c.left > 0)
    {
        // A run in progress holds the tick until it ends.
        bool const over = s.is_moving() || !LiveCraftPlaceOk(s, ai) || now_ms - c.started_ms > 180000u
                       || (c.last_cast_ms == 0 && now_ms - c.started_ms > 15000u);   // never got a cast off: no recipe, no stock
        if (!over) return true;
        TC_LOG_INFO("playerbot.v2", "[live_craft] {} stops spell {} with {} left", s.name(), c.spell, c.left);
        c.left = 0;
        c.next_due_ms = now_ms + LiveIdle::CraftGapMs(s, now_ms);
        return false;
    }
    if (c.next_due_ms == 0)
    {
        c.next_due_ms = now_ms + LiveIdle::FirstDueMs(s, now_ms, LiveIdle::CraftConfig().batches_per_hour, 0xF1C7u);   // first sight
        if (c.next_due_ms == 0) c.next_due_ms = 1;
        return false;
    }
    if (now_ms < c.next_due_ms) return false;
    uint32 const still_since = ai.live_still_since_ms();   // kept by idle:live_sit's gate (priority 145), checked on every tick
    if (still_since == 0 || s.is_moving() || now_ms - still_since < LiveIdle::CraftConfig().after_ms) return false;
    if (s.is_casting() || !LiveCraftPlaceOk(s, ai)) return false;
    return true;
}

bool LiveCraftFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, BotIntentEmitter& emit, uint32)
{
    uint32 const now_ms = std::max(s.published_at_ms(), 1u);
    BotAI::LiveCraft& c = ai.live_craft();
    ai.set_last_rule_fired("idle:live_craft");
    if (c.left == 0)
    {
        uint32 const to_de = CountToDisenchant(s);
        uint32 const spell = to_de ? kDisenchant : LiveIdle::PickCraftRun(s, now_ms);
        if (!spell)
        {
            c.next_due_ms = now_ms + LiveIdle::CraftGapMs(s, now_ms);   // nothing this bot can make: try again next time
            return false;
        }
        LiveIdle::CraftCfg const& k = LiveIdle::CraftConfig();
        c = BotAI::LiveCraft{};
        c.spell = spell;
        c.left = k.batch_min + uint32(ai.rng().int_range(0, int32(k.batch_max - k.batch_min) + 1));
        if (spell == kDisenchant)
            c.left = std::min(c.left, to_de);
        c.started_ms = now_ms;
        if (!s.knows_spell(spell))
            emit.learn_spell(spell);   // the trainer recipe for the bot's skill; the run casts once it lands
        TC_LOG_INFO("playerbot.v2", "[live_craft] {} crafts spell {} x{} (zone {})", s.name(), spell, c.left, s.zone_id());
        return true;
    }
    if (s.is_casting() || !s.knows_spell(c.spell)) return true;   // the last cast is running, or the recipe is still coming
    if (c.spell == kDisenchant)
    {
        // The item just cast on is still in the bags a few seconds on: the server refused it. Skip it; no item left ends the run.
        ObjectGuid const skip = (!c.last_item.IsEmpty() && now_ms - c.last_cast_ms > 3000u) ? c.last_item : ObjectGuid::Empty;
        InventoryItem const* it = NextToDisenchant(s, skip);
        if (!it || (it->guid == c.last_item && now_ms - c.last_cast_ms <= 3000u))
        {
            if (!it)
            {
                c.left = 0;
                c.next_due_ms = now_ms + LiveIdle::CraftGapMs(s, now_ms);
                return false;
            }
            return true;   // the last one is still going to dust
        }
        if (!s.is_ready(kDisenchant)) return true;
        if (emit.cast_on_item(kDisenchant, it->guid))
        {
            c.last_cast_ms = now_ms;
            c.last_item = it->guid;
            if (--c.left == 0)
                c.next_due_ms = now_ms + LiveIdle::CraftGapMs(s, now_ms);
        }
        return true;
    }
    if (!s.has_reagents(c.spell))
    {
        if (!c.stocked)
        {
            if (s.bag_free_slots() < 2u)
            {
                c.left = 0;
                c.next_due_ms = now_ms + LiveIdle::CraftGapMs(s, now_ms);
                return false;
            }
            bool all = true;
            if (SpellInfo const* si = sSpellMgr->GetSpellInfo(c.spell, DIFFICULTY_NONE))
                for (uint8 r = 0; r < MAX_SPELL_REAGENTS; ++r)
                    if (si->Reagent[r] > 0 && si->ReagentCount[r] > 0)
                        all &= emit.give_item(uint32(si->Reagent[r]), uint16(std::min<uint32>(uint32(si->ReagentCount[r]) * c.left, 200u)));
            c.stocked = all;   // a full intent queue retries next tick
            return true;
        }
        if (c.last_cast_ms != 0)
        {
            c.left = 0;   // ran out part-way: the run is over
            c.next_due_ms = now_ms + LiveIdle::CraftGapMs(s, now_ms);
            return false;
        }
        return true;   // the stock is on its way
    }
    if (!s.is_ready(c.spell)) return true;
    if (emit.cast(c.spell))
    {
        c.last_cast_ms = now_ms;
        if (--c.left == 0)
            c.next_due_ms = now_ms + LiveIdle::CraftGapMs(s, now_ms);
    }
    return true;
}

// ---------- idle:look_at_npc ----------
// Real players don't stand staring at their pet's tail — they
// idle-rotate their camera and "look at" nearby quest-givers /
// vendors / mailboxes. Without this, bots are eerily still in a hub,
// always facing whatever they last targeted. The rule picks a
// random nearby_friend with NPC flags (vendor/quest/banker/etc.)
// every ~30–60s (jittered per-bot) and emits face_target — pure
// cosmetic, no behaviour impact. Skipped while moving/in combat/
// casting/mounted.
//
// I-P3d: cadence is tracked via ai.last_look_around_ms() (added to
// BotAI mirroring last_ambient_emote_ms_). A per-bot jitter spreads
// the fire window across 30–60s so a hub full of bots doesn't all
// snap their heads at the same NPC on the same tick. Personality
// verbosity gate same as emote.
bool LookAroundGate(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, uint32)
{
    if (ai.personality().verbosity < Verbosity::Normal) return false;
    if (s.is_moving() || s.in_combat() || s.is_casting()) return false;
    if (s.raw().movement.is_mounted) return false;
    if (!s.is_alive()) return false;
    // Need at least one NPC-flagged friendly in range.
    bool any = false;
    for (auto const& f : s.nearby_friends())
        if (f.npc_flags != 0) { any = true; break; }
    if (!any) return false;

    // I-P3d: jittered 30–60s cadence. Base 30s + a stable per-bot 0–30s
    // offset (deterministic from bot_id so the same bot keeps a steady
    // personal rhythm rather than re-rolling every tick).
    const uint32 now_ms = s.published_at_ms();
    const uint32 jitter = (s.bot_id() * 2654435761u) % 30000u;     // 0–30s
    const uint32 interval_ms = 30000u + jitter;                    // 30–60s
    const uint32 last_ms = ai.last_look_around_ms();
    return now_ms == 0 || last_ms == 0 || (now_ms - last_ms) >= interval_ms;
}

bool LookAroundFire(BotSnapshotView const& s, BotAI& ai,
                    GroupSnapshotView const&,
                    BotIntentEmitter& emit, uint32)
{
    const uint32 now_ms = s.published_at_ms();
    // I-P3c: pick ONE candidate via an up-front index, then select it
    // in a second pass. The old `% candidate_count` reservoir was buggy:
    // it picks index i only when (seed % (i+1)) == 0, which for any seed
    // is overwhelmingly biased toward the first candidate (i=0 always
    // matches since seed % 1 == 0) — so the bot almost always faced the
    // nearest NPC. Count first, derive a single random index, select it.
    uint32 candidate_count = 0;
    for (auto const& f : s.nearby_friends())
        if (f.npc_flags != 0) ++candidate_count;
    if (candidate_count == 0) return false;
    const uint32 idx = (now_ms ^ (s.bot_id() * 2654435761u)) % candidate_count;
    uint32 seen = 0;
    ObjectGuid pick;
    for (auto const& f : s.nearby_friends())
    {
        if (f.npc_flags == 0) continue;
        if (seen == idx) { pick = f.guid; break; }
        ++seen;
    }
    if (pick.IsEmpty()) return false;
    if (!emit.face_target(pick)) return false;
    ai.set_last_look_around_ms(now_ms);
    ai.set_last_rule_fired("idle:look_at_npc");
    return true;
}

// ---------- idle:ambient_emote ----------
bool AmbientEmoteGate(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, uint32)
{
    // Pre-fix: Roleplay-only. Result: Normal/Chatty bots in capital
    // cities sat in dead silence indefinitely, looking like a mannequin
    // display rather than a living city. Now: Normal+ (so Silent/Terse
    // still stay quiet). Cadence varies by personality so Chatty bots
    // emote more often than Normal.
    if (LiveIdle::Applies(s))
    {
        // Live mode: any place, any temper, at the live rate (one-shot emotes about 1.2 per player-hour on live).
        if (s.is_moving() || s.in_combat() || s.is_casting() || !s.is_alive()) return false;
        if (s.raw().movement.is_mounted || s.raw().social_events.has_duel_request) return false;
        if (s.in_battleground() || s.is_in_dungeon() || s.is_in_raid()) return false;
        return LiveIdle::EmoteDue(s, ai, s.published_at_ms());
    }
    if (ai.personality().verbosity < Verbosity::Normal) return false;
    if (!s.raw().identity.in_rest_area) return false;   // in an inn or a city (the rested pool stays after the bot leaves town)
    if (s.is_moving() || s.in_combat() || s.is_casting()) return false;
    if (s.raw().movement.is_mounted) return false;
    if (s.raw().social_events.has_duel_request) return false;
    const uint32 kThrottleMs =
        ai.personality().verbosity == Verbosity::Roleplay ? 2u * 60u * 1000u :
        ai.personality().verbosity == Verbosity::Chatty   ? 3u * 60u * 1000u :
                                                            5u * 60u * 1000u;
    const uint32 now_ms = s.published_at_ms();
    const uint32 last_ms = ai.last_ambient_emote_ms();
    return now_ms == 0 || (now_ms - last_ms) >= kThrottleMs;
}

bool AmbientEmoteFire(BotSnapshotView const& s, BotAI& ai,
                      GroupSnapshotView const& g,
                      BotIntentEmitter& emit, uint32)
{
    const uint32 now_ms = s.published_at_ms();
    if (LiveIdle::Applies(s))
    {
        emit.emit(PerformEmoteIntent{LiveIdle::PickEmote(s, now_ms), ObjectGuid::Empty});
        ai.set_last_ambient_emote_ms(std::max(now_ms, 1u));
        ai.set_last_rule_fired("idle:ambient_emote");
        return true;
    }
    // Pool expanded 2026-05-21: 3=wave, 4=bow, 34=cheer, 39=flex, 66=hug,
    // 113=love, 25=point ("window shopping"), 16=talk (chat to NPCs/
    // bystanders), 21=shy. Mixed-personality pool — humans browse
    // vendors, point at things, chat at NPCs, not just wave/hug.
    constexpr uint32 kEmotePool[] = {
        3, 4, 66, 34, 39, 113, 25, 16, 21,
    };
    constexpr uint32 kPoolSize = sizeof(kEmotePool) / sizeof(uint32);
    const uint32 sel = ((now_ms / 1000u) + s.bot_id()) % kPoolSize;
    ObjectGuid target;
    if (g.exists())
    {
        if (auto const* members = g.members())
        {
            // I-P3c: same reservoir bug as look_at_npc — `% (seen+1)`
            // biases hard toward the first eligible member. Count the
            // eligible (online, same-map, non-self) members, derive one
            // random index up-front, then select that index in a second
            // pass so the emote target is uniformly random.
            uint32 eligible = 0;
            for (auto const& m : *members)
            {
                if (m.guid == s.raw().guid) continue;
                if (!m.online || m.map_id != s.map_id()) continue;
                ++eligible;
            }
            if (eligible > 0)
            {
                const uint32 idx =
                    (now_ms ^ (s.bot_id() * 2654435761u)) % eligible;
                uint32 seen = 0;
                for (auto const& m : *members)
                {
                    if (m.guid == s.raw().guid) continue;
                    if (!m.online || m.map_id != s.map_id()) continue;
                    if (seen == idx) { target = m.guid; break; }
                    ++seen;
                }
            }
        }
    }
    emit.emit(PerformEmoteIntent{kEmotePool[sel], target});
    ai.set_last_ambient_emote_ms(now_ms);
    ai.set_last_rule_fired("idle:ambient_emote");
    return true;
}

// ---------- idle:ambient_state_emote ----------
// I-P3e: the existing ambient_emote pool is all ONESHOT emotes (wave,
// bow, cheer...) — a quick animation that immediately resets. Real
// players who park in a hub for a while strike SUSTAINED state emotes:
// they dance on the mailbox, sit at the inn, lie down ("sleep") in a
// quiet corner. Without a sustained emote the city looks like everyone
// is perpetually fidgeting but never settling.
//
// This rule emits a single low-frequency state emote when the bot has
// been settled in a hub for a good while. State emotes persist
// server-side until the unit moves (WoW clears EMOTE_STATE on any
// movement), and the gate already bails on movement/combat, so we never
// re-emit while moving — the animation clears itself the instant the
// bot walks. Conservative cadence (~8 min) so a tavern isn't a rave.
bool AmbientStateEmoteGate(BotSnapshotView const& s, BotAI& ai,
                           GroupSnapshotView const&, uint32)
{
    if (LiveIdle::Applies(s)) return false;   // live: nobody dances; lying down is idle:ambient_sit's roll
    if (ai.personality().verbosity < Verbosity::Normal) return false;
    if (!s.is_alive()) return false;
    if (s.is_moving() || s.in_combat() || s.is_casting()) return false;
    if (s.raw().movement.is_mounted) return false;
    if (s.raw().social_events.has_duel_request) return false;
    // Hub-only — sustained emotes look out of place mid-world.
    if (!s.in_city() && !s.in_village()) return false;
    // Don't strike a pose with anything hostile around.
    if (s.enemies_within(40.0f) > 0) return false;
    // Require a sustained standstill (reuses the ambient_sit move tracker).
    const uint32 now_ms = s.published_at_ms();
    const uint32 last_move = ai.last_moving_ms();
    if (last_move == 0 || (now_ms - last_move) < 30u * 1000u) return false;

    constexpr uint32 kThrottleMs = 8u * 60u * 1000u;   // ~8 min
    const uint32 last_ms = ai.last_ambient_state_emote_ms();
    return now_ms == 0 || last_ms == 0 || (now_ms - last_ms) >= kThrottleMs;
}

bool AmbientStateEmoteFire(BotSnapshotView const& s, BotAI& ai,
                           GroupSnapshotView const&,
                           BotIntentEmitter& emit, uint32)
{
    const uint32 now_ms = s.published_at_ms();
    // Sustained "state" emote ids (persist until movement), verified
    // against SharedDefines.h Emote enum:
    //   10 = EMOTE_STATE_DANCE, 12 = EMOTE_STATE_SLEEP, 13 = EMOTE_STATE_SIT.
    // DANCE reads most "alive"; weight the pool toward it.
    constexpr uint32 kStatePool[] = { 10 /*dance*/, 10 /*dance*/, 12 /*sleep*/ };
    constexpr uint32 kPoolSize = sizeof(kStatePool) / sizeof(uint32);
    const uint32 sel = (now_ms ^ (s.bot_id() * 2654435761u)) % kPoolSize;
    emit.emit(PerformEmoteIntent{kStatePool[sel], ObjectGuid::Empty});
    ai.set_last_ambient_state_emote_ms(now_ms);
    ai.set_last_rule_fired("idle:ambient_state_emote");
    return true;
}

// ---------- idle:fidget ----------
// Playerbot.Behavior.Fidget: a bot standing still out of combat does the small things a
// person does while waiting: a hop, a short emote, now and then a dance or a sit. The rule
// is evaluated every 20 s (min_interval_ms) and fires on a per-bot, per-window hash with
// probability 1/3, so each bot's next fidget lands 20-90 s after the last, never in step
// with its neighbours. Unlike ambient_emote this is not limited to rested areas or to
// chatty personalities. Stateless: no BotAI field. Never in combat, never while anything
// hostile is near or the group is fighting, never mounted / in a BG / dungeon / raid.
bool FidgetGate(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const& g, uint32)
{
    if (!Services::Config().behavior_fidget()) return false;
    if (LiveIdle::Applies(s)) return false;   // live players standing still never hop (stand jumps p75 = 0); emotes come from ambient_emote
    if (!s.is_alive() || s.in_combat() || s.is_casting() || s.is_moving()) return false;
    if (s.raw().movement.is_mounted) return false;
    if (s.in_battleground() || s.is_in_dungeon() || s.is_in_raid()) return false;
    if (s.raw().social_events.has_duel_request) return false;
    if (s.enemies_within(40.0f) > 0) return false;
    if (auto const* members = g.members())
        for (auto const& m : *members)
            if (m.guid != s.raw().guid && m.online && m.in_combat && m.map_id == s.map_id())
                return false;
    // Settled for at least 10 s (the ambient_sit gate maintains last_moving_ms).
    const uint32 now_ms = s.published_at_ms();
    const uint32 last_move = ai.last_moving_ms();
    if (last_move == 0 || now_ms < last_move || (now_ms - last_move) < 10u * 1000u) return false;
    const uint32 window = now_ms / 20000u;
    const uint32 h = (s.bot_id() * 2654435761u) ^ (window * 2246822519u);
    return ((h >> 7) % 3u) == 0u;
}

bool FidgetFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&,
                BotIntentEmitter& emit, uint32)
{
    const uint32 now_ms = s.published_at_ms();
    const uint32 h = ((s.bot_id() + 1u) * 2654435761u) ^ ((now_ms / 20000u) * 3266489917u);
    const uint32 pick = (h >> 11) % 20u;
    if (pick < 5)
        emit.jump(2.0f);                                          // a little hop
    else if (pick < 8)
        emit.perform_emote(6 /*QUESTION*/, ObjectGuid::Empty);    // looks about, puzzled
    else if (pick < 11)
        emit.perform_emote(24 /*SHY*/, ObjectGuid::Empty);
    else if (pick < 14)
        emit.perform_emote(11 /*LAUGH*/, ObjectGuid::Empty);
    else if (pick < 16)
        emit.perform_emote(23 /*FLEX*/, ObjectGuid::Empty);
    else
        emit.perform_emote(10 /*DANCE*/, ObjectGuid::Empty);
    ai.set_last_rule_fired("idle:fidget");
    return true;
}

// ---------- idle:react_to_passerby ----------
// I-P3h: bots never acknowledged real players walking past — they'd
// stand frozen next to a human who waved at them, which immediately
// breaks the illusion. This rule occasionally faces and /waves at a
// nearby NON-grouped player.
//
// Bot-on-bot spam guard: there is currently no is_bot flag on
// NearbyUnit, so we cannot positively exclude other bots. We therefore
// (a) only react to is_player units that are NOT in our group, and
// (b) rate-limit HARD — the rule's coarse 30s min_interval_ms (one
// greet attempt per bot per 30s at most) plus a per-target 10-min
// lockout (ActionKind::GreetPlayer). Even if two bots greet each other,
// the per-target lockout caps it to one wave per pair per 10 min, which
// reads as natural rather than spammy.
// I-P3h: needs a NearbyUnit.is_bot flag (owned by BotSnapshotBuilder)
// to fully suppress bot-on-bot greets — until then the hard rate-limit
// keeps it from looking robotic.
//
// 2026-11-09: on a live realm a stranger walking through Stormwind is greeted now and then, not by every bot he passes (with fifty
// bots in town the old per-bot lockout made five waves a minute, which read as robotic). So a real player is greeted by at most one
// bot every two and a half to four minutes, realm-wide (TakePasserbySlot); bots never greet each other this way (they are in the
// registry); the greeting varies (a wave, a nod, a bow, a salute); and with a program writing the bots' talk (Playerbot.Bridge.Talk)
// one greeting in two also comes with a short /say line to him (BotBridge::QueueGreet).
std::mutex g_passerby_mtx;
std::unordered_map<uint64, uint32> g_passerby_ms;   // real player guid low -> when a bot last greeted him

bool PasserbySlotFree(uint64 player, uint32 now_ms)
{
    uint32 const gap = 150000u + uint32((player * 2654435761ull) % 90000u);
    std::lock_guard<std::mutex> lk(g_passerby_mtx);
    auto it = g_passerby_ms.find(player);
    return it == g_passerby_ms.end() || now_ms - it->second >= gap;
}

bool TakePasserbySlot(uint64 player, uint32 now_ms)
{
    uint32 const gap = 150000u + uint32((player * 2654435761ull) % 90000u);
    std::lock_guard<std::mutex> lk(g_passerby_mtx);
    if (g_passerby_ms.size() > 4096)
        g_passerby_ms.clear();
    auto [it, fresh] = g_passerby_ms.try_emplace(player, now_ms);
    if (!fresh && now_ms - it->second < gap)
        return false;
    it->second = now_ms;
    return true;
}

bool ReactToPasserbyGate(BotSnapshotView const& s, BotAI& ai,
                         GroupSnapshotView const&, uint32)
{
    if (ai.personality().verbosity < Verbosity::Normal) return false;
    if (!s.is_alive()) return false;
    if (::Playerbot::Pool::IsScenarioBot(s.bot_id())) return false;   // a test squad does not greet the town
    if (s.is_moving() || s.in_combat() || s.is_casting()) return false;
    if (s.raw().movement.is_mounted) return false;
    if (s.raw().social_events.has_duel_request) return false;
    // Cheap pre-check: at least one eligible (real, non-grouped, alive)
    // player nearby. The actual rate-limiting is the rule's coarse 30s
    // min_interval_ms plus the per-target 10-min GreetPlayer lockout in
    // the fire — so we don't need a separate per-bot timestamp here.
    for (auto const& u : s.nearby_friends())
    {
        if (!u.is_player) continue;
        if (u.is_in_group) continue;     // skip grouped players (likely in a party)
        if (u.hp <= 0) continue;
        if (Services::Registry().has(u.guid.GetCounter())) continue;   // another bot
        if (!PasserbySlotFree(u.guid.GetCounter(), s.published_at_ms())) continue;
        return true;
    }
    return false;
}

bool ReactToPasserbyFire(BotSnapshotView const& s, BotAI& ai,
                         GroupSnapshotView const& g,
                         BotIntentEmitter& emit, uint32)
{
    const uint32 now_ms = s.published_at_ms();
    // Build a quick set of our own group member guids so we never greet
    // someone actually in our party (is_in_group is a coarse "in ANY
    // group" flag; this is the precise "in OUR group" exclusion).
    auto in_our_group = [&](ObjectGuid gid) -> bool
    {
        if (!g.exists()) return false;
        if (auto const* members = g.members())
            for (auto const& m : *members)
                if (m.guid == gid) return true;
        return false;
    };

    float bx, by, bz; s.position(bx, by, bz);
    ObjectGuid best;
    float best_d2 = 30.0f * 30.0f;       // only greet players within 30y
    for (auto const& u : s.nearby_friends())
    {
        if (!u.is_player) continue;
        if (u.is_in_group) continue;
        if (u.hp <= 0) continue;
        if (u.guid == s.raw().guid) continue;
        if (in_our_group(u.guid)) continue;
        if (Services::Registry().has(u.guid.GetCounter())) continue;
        if (!PasserbySlotFree(u.guid.GetCounter(), now_ms)) continue;
        // Per-target hard lockout (10 min, ActionKind::GreetPlayer).
        if (ai.action_recently_tried(BotAI::ActionKind::GreetPlayer,
                                     u.guid.GetCounter(), now_ms))
            continue;
        const float dx = u.x - bx, dy = u.y - by, dz = u.z - bz;
        const float d2 = dx*dx + dy*dy + dz*dz;
        if (d2 < best_d2) { best_d2 = d2; best = u.guid; }
    }
    if (best.IsEmpty()) return false;
    if (!TakePasserbySlot(best.GetCounter(), now_ms)) return false;   // another bot greeted him meanwhile
    // Face them, then a wave (3), a nod (273), a bow (2) or a salute (66), aimed at him.
    static constexpr uint32 kGreets[] = { 3, 3, 3, 273, 273, 2, 66 };
    emit.face_target(best);
    if (!emit.perform_emote(kGreets[urand(0, uint32(std::size(kGreets) - 1))], best)) return false;
    ai.note_action_retry(BotAI::ActionKind::GreetPlayer,
                         best.GetCounter(), now_ms);
    if (best_d2 <= 15.0f * 15.0f && urand(0, 1))
        BotBridge::QueueGreet(s.bot_id(), best);
    ai.set_last_rule_fired("idle:react_to_passerby");
    return true;
}

// ---------- idle:leave_death_hotspot ----------
// Wander and grind drift into places that have just killed several bots (DeathHotspots). A solo bot standing in such
// a cell, well below the killers' level, walks back to the nearest hub of its level instead of waiting for the next
// pull. Quest objectives inside a hotspot are dropped separately (idle:pursue_quest_goal).
bool LeaveHotspotGate(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, uint32 now_ms)
{
    if (!s.is_alive() || s.in_combat() || s.is_casting() || s.raw().movement.is_mounted) return false;
    if (s.in_group() || s.is_in_dungeon() || s.in_battleground()) return false;
    if (ai.in_post_rescue_grace(now_ms) || ai.in_charter_grace(now_ms)) return false;
    float bx, by, bz; s.position(bx, by, bz);
    return ::Playerbot::DeathHotspots::Instance().Dangerous(s.map_id(), bx, by, uint8(s.level()),
                                                            uint64(GameTime::GetGameTime()));
}

bool LeaveHotspotFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, BotIntentEmitter& emit, uint32 now_ms)
{
    auto const* hub = Services::Hubs().GetNearestQuestHub(s.raw());
    if (!hub || hub->mapId != s.map_id()) return false;
    float const hx = hub->location.GetPositionX(), hy = hub->location.GetPositionY(), hz = hub->location.GetPositionZ();
    uint64 const t = uint64(GameTime::GetGameTime());
    if (::Playerbot::DeathHotspots::Instance().Dangerous(s.map_id(), hx, hy, uint8(s.level()), t))
        return false;   // the hub is a hotspot too: nowhere better to go
    if (States::ChunkedWalkToward(s, ai, emit, hx, hy, hz, "idle:leave_death_hotspot", now_ms))
        return true;
    return false;
}

// ---------- idle:leave_water ----------
// A solo bot that ends up swimming inside a capital (a canal, a harbour) walks to the nearest hub to get out; capitals
// are the only place this applies, a swim in the open world is a river crossing and is left to the router.
bool LeaveWaterGate(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const& g, uint32 now_ms)
{
    if (!s.is_alive() || s.in_combat() || s.is_casting() || !s.is_swimming()) return false;
    // A group led by a bot gets out too, every member on its own: its leader is swimming as well, and following it kept the whole
    // party in the canal (live 244: four bots 490 s+ in the Stormwind canal behind their bot leader).
    if ((s.in_group() && !g.leader_is_bot()) || s.is_in_dungeon() || s.in_battleground()) return false;
    if (ai.in_post_rescue_grace(now_ms) || ai.in_charter_grace(now_ms)) return false;
    uint8 lo = 0, hi = 0;
    return !::Playerbot::V2::World::VanillaZoneLevelRange(s.zone_id(), lo, hi);
}

bool LeaveWaterFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, BotIntentEmitter& emit, uint32 now_ms)
{
    // The nearest dry footing first (the builder's water_escape point, a bank or a stair): this rule outranks idle:water_escape, and a
    // walk to a hub across the canal kept the bot swimming.
    if (s.water_escape_valid())
    {
        emit.move_to(s.water_escape_x(), s.water_escape_y(), s.water_escape_z(), /*run*/ true);
        ai.set_last_rule_fired("idle:leave_water");
        return true;
    }
    auto const* hub = Services::Hubs().GetNearestQuestHub(s.raw());
    if (!hub || hub->mapId != s.map_id()) return false;
    return States::ChunkedWalkToward(s, ai, emit, hub->location.GetPositionX(), hub->location.GetPositionY(),
                                     hub->location.GetPositionZ(), "idle:leave_water", now_ms);
}

// ---------- idle:inn_rest ----------
// In a capital a share of the bots (most at night) walk to the nearest inn and stand there for a while. One check of the town NPC index
// per tick, only for the bots whose turn it is. The inn holds Playerbot.World.Town.InnCap bots at once (TownErrand::Spots): with no cap
// every resting bot of the city stood in the one inn (48 bots in the Gilded Rose in 20 minutes, live 273). A bot turned away, or one a
// real player stands next to for PlayerNudgeSec, goes about its errands instead.
constexpr float kInnSearchYards = 150.0f;
constexpr float kInnStandYards = 4.5f;
constexpr uint32 kSpotHoldMs = 30000u;   // a claim not renewed for this long lapses (the bot walked off, logged out or died)

namespace TE = ::Playerbot::V2::TownErrand;

// Quest work in reach keeps a bot from the town's errands and shows, so the quest rules can do it. A bot in its town time (profession
// mode: every bot the spawner places in a capital, Playerbot.World.TownPct) has those rules switched off (quest accept, hub walk, goal
// pursuit, far travel), so for it the quest work never comes and nothing else may run either: it stood where it was placed, by the
// bank or the auction house, until the idle watch walked it to the next bank or auction house (Karrz, test realm 0.1.36: a heap of
// idle bots and their pets in the Stormwind Trade District and in Ironforge). Nearly every world bot in a city has quest work by this
// test (a quest giver in scan range, or the leveling zone it is to travel to). A turn-in still comes first for it: idle:quest_turnin
// runs far above the town rules and is not held by profession mode.
static bool QuestWorkFirst(BotSnapshotView const& s, BotAI const& ai, uint32 now_ms)
{
    return !ai.in_profession_mode(now_ms) && s.has_actionable_quest();
}

// One line per bot and outcome every five minutes, so a soak shows which bots reached the inn and which found no innkeeper (the counters
// above are bot-ticks and a few bots dominate them).
static void InnLog(BotSnapshotView const& s, char const* what, float x, float y)
{
    static std::mutex mx;
    static std::unordered_map<uint64, uint32> last;
    uint32 const now = s.published_at_ms() ? s.published_at_ms() : 1u;
    uint64 const key = (uint64(s.bot_id()) << 2) | (what[0] == 'r' ? 1u : what[0] == 'i' ? 2u : 0u);
    {
        std::lock_guard<std::mutex> lock(mx);
        uint32& at = last[key];
        if (at && now - at < 300000u)
            return;
        at = now;
    }
    TC_LOG_INFO("playerbot.v2", "[inn] {} {} (zone {}, {:.0f},{:.0f})", s.raw().identity.name, what, s.zone_id(), x, y);
}

// A real player (not a bot) standing within `yards` of the bot.
static bool RealPlayerWithin(BotSnapshotView const& s, float yards)
{
    if (yards <= 0.0f) return false;
    float bx, by, bz;
    s.position(bx, by, bz);
    for (auto const& u : s.nearby_friends())
    {
        if (!u.is_player || u.hp <= 0) continue;
        if (std::hypot(u.x - bx, u.y - by) > yards || std::fabs(u.z - bz) > 6.0f) continue;
        if (!Services::Registry().has(BotId(u.guid.GetCounter()))) return true;
    }
    return false;
}

// Tracks how long a real player has stood next to the standing bot; true once it is PlayerNudgeSec.
static bool PlayerNudgeDue(BotSnapshotView const& s, TE::State& st, uint32 now_ms)
{
    auto const& c = TE::Cfg();
    // AhLikeLive: at the auction house players stand shoulder to shoulder; a bot there is not shooed off by one.
    if (st.kind == TE::Kind::Auction && V2::AhLive::Cfg().enabled) { st.near_player_ms = 0; return false; }
    if (!RealPlayerWithin(s, c.nudge_yards)) { st.near_player_ms = 0; return false; }
    if (st.near_player_ms == 0) { st.near_player_ms = now_ms ? now_ms : 1u; return false; }
    return now_ms - st.near_player_ms >= c.nudge_ms;
}

bool InnRestGate(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, uint32)
{
    if (!TownLifeEnabled()) return false;
    if (!::Playerbot::V2::World::IsVanillaCapitalZone(s.zone_id())) return false;
    if (TE::Cfg().inn_cap == 0) return false;
    if (int32(ai.town_errand().inn_skip_until_ms - s.published_at_ms()) > 0) return false;
    int const hour = TimeBreakdown(GameTime::GetGameTime()).tm_hour;
    uint32 const pct = V2::TownLife::InnPercent(hour) * TE::Cfg().inn_share_pct / 100u;
    if (!V2::TownLife::TakesPart(s.bot_id(), 1u, s.published_at_ms(), pct, 15u * 60u * 1000u)) return false;
    if (!s.is_alive() || s.in_combat() || s.is_casting() || s.has_owner_character() || s.in_group()) return false;
    if (s.is_in_instance() || s.is_in_dungeon() || s.in_battleground() || s.raw().movement.is_mounted) return false;
    return s.enemies_within(40.0f) == 0 && !QuestWorkFirst(s, ai, s.published_at_ms());
}

bool InnRestFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, BotIntentEmitter& emit, uint32 now_ms)
{
    float bx, by, bz;
    s.position(bx, by, bz);
    auto const* inn = ::Playerbot::V2::Travel::TownNpcIndex::Instance().Nearest(
        s.map_id(), bx, by, bz, UNIT_NPC_FLAG_INNKEEPER, s.is_alliance(), kInnSearchYards);
    if (!inn)
    {
        V2::TownLife::Counters().inn_none.fetch_add(1, std::memory_order_relaxed);
        InnLog(s, "no innkeeper within reach", bx, by);
        return false;
    }
    auto& st = ai.town_errand();
    uint64 const place = TE::Spots::PlaceKey(s.map_id(), inn->x, inn->y);
    uint32 slot = 0;
    if (!TE::Spots::Get().Claim(place, s.bot_id(), now_ms, kSpotHoldMs, TE::Cfg().inn_cap, &slot))
    {
        // Full: this window goes to the errands instead.
        st.inn_skip_until_ms = now_ms + 15u * 60u * 1000u;
        V2::TownLife::Counters().inn_full.fetch_add(1, std::memory_order_relaxed);
        InnLog(s, "inn is full, goes on errands", bx, by);
        return false;
    }
    // Stand a few yards from the innkeeper on its customer side (the spawn's facing — the innkeeper looks at the
    // room, never into the counter or a wall), each bot in its own slot of a fan so they stand side by side.
    float tx, ty;
    TE::StandPoint(inn->x, inn->y, bx, by, kInnStandYards + float(slot / 5u) * 1.5f, slot, tx, ty, inn->orientation);
    // The stand point is a straight line from the innkeeper and can sit behind a wall; the inn is the goal, so a bot that is within a
    // few yards of the innkeeper, or that cannot get closer than a room's width, rests where it is.
    float const to_inn = std::hypot(bx - inn->x, by - inn->y);
    if (to_inn > kInnStandYards + 6.0f && std::hypot(bx - tx, by - ty) > 4.0f)
    {
        V2::TownLife::Counters().inn_walk.fetch_add(1, std::memory_order_relaxed);
        if (States::ChunkedWalkToward(s, ai, emit, tx, ty, inn->z, "idle:inn_rest", now_ms))
            return true;
        V2::TownLife::Counters().inn_stuck.fetch_add(1, std::memory_order_relaxed);
        if (to_inn > 20.0f) { TE::Spots::Get().Release(place, s.bot_id()); return false; }
    }
    V2::TownLife::Counters().inn_ticks.fetch_add(1, std::memory_order_relaxed);
    if (s.is_moving()) return false;
    // A real player standing next to the resting bot for a while: it gets up and goes about its business.
    if (PlayerNudgeDue(s, st, now_ms))
    {
        st.near_player_ms = 0;
        st.inn_skip_until_ms = now_ms + 15u * 60u * 1000u;
        TE::Spots::Get().Release(place, s.bot_id());
        V2::TownLife::Counters().player_nudges.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    InnLog(s, "rests at the inn", bx, by);
    // A bot sits only while it eats or drinks, so the inn visit is a stand.
    ai.set_last_rule_fired("idle:inn_rest");
    return true;
}

// ---------- idle:mailbox ----------
// A few bots in a town walk to the nearest mailbox and stand there a while, then the window turns over and they go back to their errands.
// The share is picked per time window by hash, so nothing is stored per bot. A mailbox takes Playerbot.World.Town.MailboxCap bots at once.
constexpr float kMailboxSearchYards = 120.0f;
constexpr float kMailboxStandYards = 2.5f;
constexpr uint32 kMailboxWindowMs = 90u * 1000u;

bool MailboxGate(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, uint32)
{
    if (!TownLifeEnabled()) return false;
    if (!::Playerbot::V2::World::IsVanillaCapitalZone(s.zone_id())) return false;
    if (TE::Cfg().mailbox_cap == 0) return false;
    if (!V2::TownLife::TakesPart(s.bot_id(), 5u, s.published_at_ms(), 4u, kMailboxWindowMs)) return false;
    if (!s.is_alive() || s.in_combat() || s.is_casting() || s.has_owner_character() || s.in_group()) return false;
    if (s.is_in_instance() || s.is_in_dungeon() || s.in_battleground() || s.raw().movement.is_mounted) return false;
    return s.enemies_within(40.0f) == 0 && !QuestWorkFirst(s, ai, s.published_at_ms());
}

bool MailboxFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, BotIntentEmitter& emit, uint32 now_ms)
{
    float bx, by, bz;
    s.position(bx, by, bz);
    auto const* box = ::Playerbot::V2::Travel::TownNpcIndex::Instance().NearestMailbox(s.map_id(), bx, by, bz, kMailboxSearchYards);
    if (!box) return false;
    uint64 const place = TE::Spots::PlaceKey(s.map_id(), box->x, box->y);
    uint32 slot = 0;
    if (!TE::Spots::Get().Claim(place, s.bot_id(), now_ms, kSpotHoldMs, TE::Cfg().mailbox_cap, &slot))
    {
        V2::TownLife::Counters().mailbox_full.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    V2::TownLife::Counters().mailbox_ticks.fetch_add(1, std::memory_order_relaxed);
    float tx, ty;
    TE::StandPoint(box->x, box->y, bx, by, kMailboxStandYards, slot, tx, ty);
    if (std::hypot(bx - box->x, by - box->y) > kMailboxStandYards + 1.5f)
        return States::ChunkedWalkToward(s, ai, emit, tx, ty, box->z, "idle:mailbox", now_ms);
    if (s.is_moving()) return false;
    ai.set_last_rule_fired("idle:mailbox");
    return true;
}

// ---------- idle:fishing ----------
// A free world bot that likes fishing (Playerbot.World.FishingShare percent of the bots, always the same ones) and stands by water it
// can fish in now and then stops for a while: the pole goes in its hand, it casts toward the water (the API turns it there), waits for
// the splash, reels the catch in (UseObject on its bobber: GameObject::Use rolls the catch, the API puts it in the bags) and casts
// again. When the session ends the weapon goes back on. Only where its skill reaches the zone's (Classic: no catch below it), not with
// a quest to do, not grouped, not with an enemy within 30 y. The pole holds the main hand off the gear rules (station_prop).
constexpr uint32 kFishMinMs = 3u * 60u * 1000u, kFishSpanMs = 5u * 60u * 1000u;     // a session: 3 to 8 minutes
constexpr uint32 kFishRestMinMs = 20u * 60u * 1000u, kFishRestSpanMs = 20u * 60u * 1000u;   // then 20 to 40 minutes before the next
constexpr uint32 kFishRecastMs = 2500u;

static bool LikesFishing(BotSnapshotView const& s)
{
    return ::Playerbot::LikesFishing(s.bot_id(), Services::Config().world_fishing_share());   // the builder picks the same bots
}

static bool FishingPoleInHand(BotSnapshotView const& s)
{
    return s.raw().inventory.equipped.size() > EQUIPMENT_SLOT_MAINHAND
        && ::Playerbot::V2::Gear::IsFishingPole(s.equipped(EQUIPMENT_SLOT_MAINHAND).entry);
}

static InventoryItem const* FishingPoleInBags(BotSnapshotView const& s)
{
    for (auto const& it : s.raw().inventory.bag_items)
        if (::Playerbot::V2::Gear::IsFishingPole(it.entry))
            return &it;
    return nullptr;
}

static bool EnemyNear(BotSnapshotView const& s, float yards)
{
    float bx, by, bz;
    s.position(bx, by, bz);
    for (auto const& u : s.nearby_enemies())
        if (u.hp > 0 && !u.untargetable && std::hypot(u.x - bx, u.y - by) <= yards)
            return true;
    return false;
}

// Why a bot that likes fishing is not fishing, the first that applies; nullptr when nothing stops it. need_water: the water must be in
// front of it now (a session), not only known nearby (the walk there).
static char const* FishingBlock(BotSnapshotView const& s, bool need_water)
{
    FishingState const& f = s.fishing();
    if (!Services::Config().world_fishing() || !f.cast_spell) return "no_cast";
    if (s.has_owner_character() || s.in_group() || s.is_in_instance() || s.in_battleground()) return "busy";
    if (!s.is_alive() || s.in_combat() || s.recently_in_combat(5000) || s.hp_pct() < 60) return "combat";
    if (s.has_actionable_quest()) return "quest";
    if (!FishingPoleInHand(s) && !FishingPoleInBags(s)) return "no_pole";
    if (EnemyNear(s, 30.0f)) return "enemy";
    if (need_water && !f.water && f.bobber.IsEmpty()) return f.spot ? "walk" : "no_water";
    if (need_water && !f.zone_ok) return "zone_low";   // only known where the bot stands: checked at the water, not on the way
    return nullptr;
}

// The conditions a session needs to go on (or start).
static bool CanFishHere(BotSnapshotView const& s)
{
    return FishingBlock(s, true) == nullptr;
}

// [fishing_why]: for the bots that like fishing and reach the fishing rules, once a minute each, what kept them from fishing; logged
// every 10 minutes. Tells a run with no fishing at all whether the bots never stood by water, were questing, or lacked the skill.
namespace FishWhy {
constexpr char const* kReasons[] = { "fishing", "rest", "no_cast", "busy", "combat", "quest", "no_pole", "enemy", "walk", "no_water",
    "zone_low", "walk_gave_up", "pole_bought", "pole_too_long", "pole_no_way" };
constexpr size_t kCount = sizeof(kReasons) / sizeof(kReasons[0]);
std::atomic<uint32> g_counts[kCount];
std::atomic<uint32> g_flush_ms{ 0 };

void Note(char const* why)
{
    for (size_t i = 0; i < kCount; ++i)
        if (std::strcmp(kReasons[i], why) == 0)
        {
            g_counts[i].fetch_add(1, std::memory_order_relaxed);
            return;
        }
}

void MaybeFlush(uint32 now_ms)
{
    uint32 last = g_flush_ms.load(std::memory_order_relaxed);
    if (last == 0)
    {
        g_flush_ms.compare_exchange_strong(last, now_ms ? now_ms : 1u, std::memory_order_relaxed);
        return;
    }
    if (now_ms - last < 10u * 60u * 1000u || !g_flush_ms.compare_exchange_strong(last, now_ms, std::memory_order_relaxed))
        return;
    std::string text;
    for (size_t i = 0; i < kCount; ++i)
        text += Trinity::StringFormat("{}{}={}", i ? " " : "", kReasons[i], g_counts[i].exchange(0, std::memory_order_relaxed));
    TC_LOG_INFO("playerbot.v2", "[fishing_why] bot-minutes in the last 10 min: {}", text);
}

// Once a minute per bot.
void Count(BotAI& ai, char const* why, uint32 now_ms)
{
    BotAI::FishSession& fs = ai.fish_session();
    if (fs.why_ms != 0 && now_ms - fs.why_ms < 60000u)
        return;
    fs.why_ms = now_ms ? now_ms : 1u;
    Note(why);
    MaybeFlush(now_ms);
}
} // namespace FishWhy

bool FishingGate(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, uint32 now_ms)
{
    BotAI::FishSession const& fs = ai.fish_session();
    bool const in_session = fs.until_ms != 0;
    if (in_session)
    {
        FishWhy::Count(ai, "fishing", now_ms);
        return true;   // the fire either fishes on or ends the session (the weapon goes back on)
    }
    if (!LikesFishing(s)) return false;
    if (int32(now_ms - fs.next_ms) < 0)
    {
        FishWhy::Count(ai, "rest", now_ms);
        return false;
    }
    char const* why = FishingBlock(s, true);
    if (why)
    {
        if (std::strcmp(why, "walk") != 0)   // idle:fishing_walk counts its own
            FishWhy::Count(ai, why, now_ms);
        return false;
    }
    return true;
}

bool FishingFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, BotIntentEmitter& emit, uint32 now_ms)
{
    BotAI::FishSession& fs = ai.fish_session();
    FishingState const& f = s.fishing();
    uint32 const h = uint32((uint64(s.bot_id()) * 2654435761ull) ^ (uint64(now_ms / 60000u) * 40503ull));
    if (fs.until_ms == 0)
    {
        uint32 const why_ms = fs.why_ms;
        fs = BotAI::FishSession{};
        fs.why_ms = why_ms;
        fs.until_ms = now_ms + kFishMinMs + h % kFishSpanMs;
        if (!fs.until_ms) fs.until_ms = 1u;
        TC_LOG_INFO("playerbot.v2", "[fishing] {} starts fishing for {} s (map {} zone {})", s.name(), (fs.until_ms - now_ms) / 1000u,
            s.map_id(), s.zone_id());
    }

    // The end: the time is up or the spot no longer fits (a quest came up, an enemy, a fight). The weapon goes back where the pole
    // was; a slot holding the pole means the hand was empty, nothing to put back.
    if (int32(now_ms - fs.until_ms) >= 0 || !CanFishHere(s))
    {
        if (FishingPoleInHand(s) && fs.pole_bag != 0xFF)
            for (auto const& it : s.raw().inventory.bag_items)
                if (it.bag == fs.pole_bag && it.slot == fs.pole_slot && !::Playerbot::V2::Gear::IsFishingPole(it.entry))
                {
                    emit.equip_item(it.bag, it.slot, EQUIPMENT_SLOT_MAINHAND);
                    break;
                }
        TC_LOG_INFO("playerbot.v2", "[fishing] {} stops fishing after {} casts", s.name(), fs.casts);
        uint32 const rest = kFishRestMinMs + (h >> 9) % kFishRestSpanMs;
        uint32 const why_ms = fs.why_ms;
        fs = BotAI::FishSession{};
        fs.why_ms = why_ms;
        fs.next_ms = now_ms + rest;
        ai.set_last_rule_fired("idle:fishing_end");
        return false;   // the rest of the cascade runs this tick
    }

    ai.station_prop_extend(now_ms);   // the pole stays in the hand: the gear rules leave the main hand alone
    if (s.raw().movement.is_mounted)
    {
        emit.dismount();
        ai.set_last_rule_fired("idle:fishing");
        return true;
    }
    if (!FishingPoleInHand(s))
    {
        if (InventoryItem const* pole = FishingPoleInBags(s))
            if (emit.equip_item(pole->bag, pole->slot, EQUIPMENT_SLOT_MAINHAND))
            {
                fs.pole_bag = pole->bag;
                fs.pole_slot = pole->slot;
                fs.pole_guid = pole->guid.GetCounter();
            }
        ai.set_last_rule_fired("idle:fishing_pole");
        return true;
    }
    if (!f.bobber.IsEmpty() && f.bobber_ready)
    {
        emit.use_game_object(f.bobber);
        ai.set_last_rule_fired("idle:fishing_reel");
        return true;
    }
    if (!f.bobber.IsEmpty() || s.is_casting() || now_ms - fs.cast_ms < kFishRecastMs)
    {
        ai.set_last_rule_fired("idle:fishing_wait");
        return true;   // the line is in the water: hold still
    }
    if (!f.water)
        return false;
    if (emit.cast(f.cast_spell))
    {
        fs.cast_ms = now_ms;
        ++fs.casts;
    }
    ai.set_last_rule_fired("idle:fishing_cast");
    return true;
}

// ---------- idle:fishing_walk ----------
// A bot that likes fishing, is free for it and has no water in front of it walks to the shore of the nearest water that holds fish
// (the builder's FishingState::spot: a fishing pool's spawn point within 150 y, the dry navmesh 8-16 y from it). There idle:fishing
// (above this rule) finds the water and starts the session. A walk that takes more than 3 minutes, or ends at a shore with no water to
// cast into, is given up and the bot rests as after a session, so it never paces between a shore and its quest.
constexpr uint32 kFishWalkMaxMs = 3u * 60u * 1000u;
constexpr uint32 kFishWalkGiveUpRestMs = 10u * 60u * 1000u;

// A walk that finds no way on gives up only after 30 s of that: right after a login or a teleport the tiles around the bot
// are still loading and the first paths fail (stress3fix 12-09: pole walks gave up in waves of 30-40 as a batch logged in).
static bool FishWalkBlocked(BotAI::FishSession& fs, uint32 now_ms)
{
    if (fs.move_fail_ms == 0)
    {
        fs.move_fail_ms = now_ms ? now_ms : 1u;
        return false;
    }
    return now_ms - fs.move_fail_ms >= 30000u;
}

static void FishWalkGiveUp(BotSnapshotView const& s, BotAI& ai, uint32 now_ms, char const* why)
{
    BotAI::FishSession& fs = ai.fish_session();
    TC_LOG_DEBUG("playerbot.v2", "[fishing] {} gives up the walk to the water ({})", s.name(), why);
    fs.walk_ms = 0;
    fs.move_fail_ms = 0;
    fs.next_ms = now_ms + kFishWalkGiveUpRestMs;
    FishWhy::Note("walk_gave_up");
}

bool FishingWalkGate(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, uint32 now_ms)
{
    BotAI::FishSession& fs = ai.fish_session();
    if (fs.until_ms != 0 || !LikesFishing(s) || int32(now_ms - fs.next_ms) < 0)
        return false;
    FishingState const& f = s.fishing();
    if (f.water || !f.spot || FishingBlock(s, false) != nullptr)
    {
        fs.walk_ms = 0;   // at the water, or the walk no longer fits: it starts afresh next time
        return false;
    }
    if (fs.walk_ms != 0 && now_ms - fs.walk_ms >= kFishWalkMaxMs)
    {
        FishWalkGiveUp(s, ai, now_ms, "too long");
        return false;
    }
    return true;
}

bool FishingWalkFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, BotIntentEmitter& emit, uint32 now_ms)
{
    BotAI::FishSession& fs = ai.fish_session();
    FishingState const& f = s.fishing();
    float bx, by, bz;
    s.position(bx, by, bz);
    if (std::hypot(f.spot_x - bx, f.spot_y - by) <= 2.5f)
    {
        if (!s.is_moving())
        {
            // At the shore and still no water to cast into (the builder looks again once the bot stood here a scan): a pool's shore
            // that faces only a sliver of water. Rest rather than stand here.
            if (fs.walk_ms != 0 && now_ms - fs.walk_ms >= 2u * BotAI::kFishScanMs)
                FishWalkGiveUp(s, ai, now_ms, "no water at the shore");
            ai.set_last_rule_fired("idle:fishing_walk");
            return true;
        }
    }
    if (fs.walk_ms == 0)
    {
        fs.walk_ms = now_ms ? now_ms : 1u;
        TC_LOG_DEBUG("playerbot.v2", "[fishing] {} walks {:.0f} y to the water at ({:.1f},{:.1f},{:.1f})", s.name(),
            std::hypot(f.spot_x - bx, f.spot_y - by), f.spot_x, f.spot_y, f.spot_z);
    }
    FishWhy::Count(ai, "walk", now_ms);
    if (s.is_moving() || emit.move_to(f.spot_x, f.spot_y, f.spot_z) || emit.move_already_emitted(f.spot_x, f.spot_y, f.spot_z)
        || States::ChunkedWalkToward(s, ai, emit, f.spot_x, f.spot_y, f.spot_z, "idle:fishing_walk", now_ms))
    {
        fs.move_fail_ms = 0;
        ai.set_last_rule_fired("idle:fishing_walk");
        return true;
    }
    if (FishWalkBlocked(fs, now_ms))
        FishWalkGiveUp(s, ai, now_ms, "no way there");
    return false;
}

// ---------- idle:live_fish_walk ----------
// Playerbot.World.LiveIdle: in a capital the walk to the water (idle:fishing_walk, priority 132) sits under the town errands, so no
// capital bot ever fished (live: 1.5 casts a player-hour there). A bot that likes fishing takes the same walk from a capital street
// LiveIdle::CapitalFishPerHour times an hour, above the errands, to water within kCapitalFishYards (the live bobber spots in
// Bot/BotSnapshotBuilder.cpp FishWater); idle:fishing (135, above the errands too) runs the session there.
constexpr float kCapitalFishYards = 250.0f;

bool LiveFishWalkGate(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const& g, uint32 now_ms)
{
    if (!LiveIdle::Applies(s) || LiveIdle::CapitalFishPerHour() <= 0.0f) return false;
    if (!::Playerbot::V2::World::IsVanillaCapitalZone(s.zone_id())) return false;
    uint32 const now = std::max(now_ms, 1u);
    if (ai.live_fish_due_ms() == 0)
    {
        ai.set_live_fish_due_ms(std::max(now + LiveIdle::FirstDueMs(s, now, LiveIdle::CapitalFishPerHour(), 0xF15Cu), 1u));   // first sight
        return false;
    }
    if (ai.fish_session().until_ms != 0)
    {
        ai.set_live_fish_due_ms(now + LiveIdle::CapitalFishGapMs(s, now));   // fishing now: the next trip after a gap
        return false;
    }
    if (int32(now - ai.live_fish_due_ms()) < 0) return false;
    FishingState const& f = s.fishing();
    float bx, by, bz;
    s.position(bx, by, bz);
    if (!f.spot || std::hypot(f.spot_x - bx, f.spot_y - by) > kCapitalFishYards)
    {
        ai.set_live_fish_due_ms(now + 5u * 60u * 1000u);   // no water near this street: look again later
        return false;
    }
    if (!FishingWalkGate(s, ai, g, now))
    {
        if (ai.fish_session().walk_ms == 0 && int32(now - ai.fish_session().next_ms) < 0)
            ai.set_live_fish_due_ms(now + LiveIdle::CapitalFishGapMs(s, now));   // the walk gave up: the next trip after a gap
        return false;
    }
    return true;
}

bool LiveFishWalkFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const& g, BotIntentEmitter& emit, uint32 now_ms)
{
    if (ai.fish_session().walk_ms == 0)
        TC_LOG_INFO("playerbot.v2", "[live_fish] {} walks to the water from the street (zone {})", s.name(), s.zone_id());
    return FishingWalkFire(s, ai, g, emit, now_ms);
}

// ---------- idle:fishing_buy_pole ----------
// A bot that likes fishing and has no pole (a bot set up before the setup grant, or whose bags were full then) buys one, as a
// player does: the builder names the nearest vendor on its map within 800 y that sells one for gold and is not hostile
// (FishingState::pole_*); the bot walks there and buys the cheapest pole it sells. Only when nothing else keeps it from fishing
// (free, no quest to do, no enemy near) and it has the money. A walk over 5 minutes is given up for 30 minutes.
constexpr uint32 kPoleWalkMaxMs = 5u * 60u * 1000u;
constexpr uint32 kPoleGiveUpRestMs = 30u * 60u * 1000u;

bool FishingBuyPoleGate(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, uint32 now_ms)
{
    BotAI::FishSession& fs = ai.fish_session();
    if (fs.until_ms != 0 || !LikesFishing(s) || int32(now_ms - fs.next_ms) < 0)
        return false;
    FishingState const& f = s.fishing();
    char const* why = FishingBlock(s, false);
    if (f.has_pole || f.pole_item == 0 || !why || std::strcmp(why, "no_pole") != 0 || s.gold() < int32(f.pole_price))
    {
        fs.buy_walk_ms = 0;
        return false;
    }
    if (fs.buy_ms != 0 && now_ms - fs.buy_ms < 60000u)
        return false;
    if (fs.buy_walk_ms != 0 && now_ms - fs.buy_walk_ms >= kPoleWalkMaxMs)
    {
        TC_LOG_DEBUG("playerbot.v2", "[fishing] {} gives up the walk to the pole vendor {}", s.name(), f.pole_vendor_entry);
        fs.buy_walk_ms = 0;
        fs.next_ms = now_ms + kPoleGiveUpRestMs;
        FishWhy::Note("pole_too_long");
        return false;
    }
    return true;
}

bool FishingBuyPoleFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, BotIntentEmitter& emit, uint32 now_ms)
{
    BotAI::FishSession& fs = ai.fish_session();
    FishingState const& f = s.fishing();
    float bx, by, bz;
    s.position(bx, by, bz);
    // Where the vendor stands (the builder's live position once the bot is within 40 y, its spawn point before that).
    float const tx = f.pole_vendor_x, ty = f.pole_vendor_y, tz = f.pole_vendor_z;
    if (fs.buy_walk_ms == 0)
    {
        fs.buy_walk_ms = now_ms ? now_ms : 1u;
        TC_LOG_DEBUG("playerbot.v2", "[fishing] {} walks {:.0f} y to buy a fishing pole (vendor {})", s.name(),
            std::hypot(tx - bx, ty - by), f.pole_vendor_entry);
    }
    if (std::hypot(tx - bx, ty - by) <= 4.0f && std::fabs(tz - bz) <= 4.0f)
    {
        if (f.pole_vendor_guid.IsEmpty())
        {
            // At the spawn point and the vendor not found yet (the builder looks every build this close): wait; the walk's
            // 5-minute limit ends it if the vendor never turns up.
            ai.set_last_rule_fired("idle:fishing_buy_pole");
            return true;
        }
        if (s.is_moving())
            emit.stop_movement();
        emit.vendor_buy_by_entry(f.pole_vendor_guid, f.pole_item, 1);
        fs.buy_ms = now_ms ? now_ms : 1u;
        fs.buy_walk_ms = 0;
        FishWhy::Note("pole_bought");
        TC_LOG_INFO("playerbot.v2", "[fishing] {} buys a fishing pole ({}) from vendor {} for {} copper", s.name(), f.pole_item,
            f.pole_vendor_entry, f.pole_price);
        ai.set_last_rule_fired("idle:fishing_buy_pole");
        return true;
    }
    if (s.is_moving() || emit.move_to(tx, ty, tz) || emit.move_already_emitted(tx, ty, tz)
        || States::ChunkedWalkToward(s, ai, emit, tx, ty, tz, "idle:fishing_buy_pole", now_ms))
    {
        fs.move_fail_ms = 0;
        ai.set_last_rule_fired("idle:fishing_buy_pole");
        return true;
    }
    if (!FishWalkBlocked(fs, now_ms))
        return false;   // no way on yet: other rules run, the walk tries again next tick
    TC_LOG_DEBUG("playerbot.v2", "[fishing] {} finds no way to the pole vendor {}", s.name(), f.pole_vendor_entry);
    fs.move_fail_ms = 0;
    fs.buy_walk_ms = 0;
    fs.next_ms = now_ms + kPoleGiveUpRestMs;
    FishWhy::Note("pole_no_way");
    return false;
}

// ---------- idle:town_errand ----------
// A capital's residents go about their business (Bot/TownErrand.h): each runs to a real place anywhere in the city (the auction house,
// the bank, its class trainer, the inn, a mailbox, the flight master, a vendor, a craft station, now and then the city gate), stops
// there a while — a few seconds at a trainer, half a minute at the bank or the auction house, a minute working at an anvil — and
// runs straight on to the next place. The walk is one pathed move to the place, so the bot runs a smooth line through the streets
// and past the player, instead of the 25 y random wander hops with a stop and a turn at each. Every place holds a few bots at once
// (SpotCap); a bot finding one full picks another. The Fixture.* counts keep a guaranteed share of bots at the places a living
// city never leaves empty — always someone at the bank, never the same someone for long.
constexpr uint32 kErrandWalkTimeoutMs = 120000u;
constexpr uint32 kErrandStaleMs = 180000u;
constexpr uint64 kGateKeyBase = 0xE0000000ull;

static bool HasGreyJunkItem(BotSnapshotView const& s)
{
    for (auto const& it : s.raw().inventory.bag_items)
        if (!it.guid.IsEmpty() && !it.is_quest_item && it.quality == ITEM_QUALITY_POOR)
            return true;
    return false;
}

static uint32 PlaceCap(TE::Kind k)
{
    auto const& c = TE::Cfg();
    if (k == TE::Kind::Inn) return std::max<uint32>(1u, c.inn_cap);
    if (k == TE::Kind::Mailbox) return std::max<uint32>(1u, c.mailbox_cap);
    if (k == TE::Kind::Exit) return c.spot_cap * 4u;   // a road: the bots leaving by it walk straight through
    if (k == TE::Kind::Auction && V2::AhLive::Cfg().enabled) return V2::AhLive::Cfg().spot_cap;   // live: a crowd at the counter
    return c.spot_cap;
}

// The bot's own trade skill makes the station it can really work at the more convincing visit (and lets the linger
// cast a real recipe): a smith at the anvil, a cook at the fire, a tailor at the loom or moonwell.
static bool CraftKindMatch(TE::Kind k, BotSnapshotView const& s)
{
    switch (k)
    {
        case TE::Kind::Forge:    return s.has_skill(164) || s.has_skill(202) || s.has_skill(186);  // blacksmithing, engineering, mining
        case TE::Kind::Cookfire: return s.has_skill(185);                                          // cooking
        case TE::Kind::Loom:     return s.has_skill(197);                                          // tailoring needs no station — the loom is a shop, not a requirement
        case TE::Kind::Moonwell: return s.skill_value(197) >= 250;                                 // moonwell work starts at Mooncloth (Tailoring 250)
        default:                 return false;
    }
}

// The places of the city within ErrandRadius of (bx, by) that this bot has a reason to go to.
static void TownDests(BotSnapshotView const& s, float bx, float by, float bz, std::vector<TE::Dest>& out)
{
    auto const& c = TE::Cfg();
    bool const need_vendor = HasGreyJunkItem(s) || (s.lowest_equipped_durability_pct() < 100 && s.gold() > 0);
    bool const has_mail = s.has_drainable_mail();
    // Stormwind stands on layers 20 y and more apart, joined only by steep faces (Fleet/CityLayer.h): a place on another layer is not
    // an errand.
    constexpr float kLayerYards = 18.0f;
    bool const ah_live = V2::AhLive::Cfg().enabled;
    ::Playerbot::V2::Travel::TownNpcIndex::Instance().ForEachNear(s.map_id(), bx, by, c.radius, [&](::Playerbot::V2::Travel::TownNpc const& n)
    {
        if (!n.usable_by(s.is_alliance()) || std::fabs(n.z - bz) > kLayerYards) return;
        uint32 const f = n.npc_flags;
        if (ah_live && (f & UNIT_NPC_FLAG_AUCTIONEER)) return;   // the pass below
        TE::Kind k = TE::Kind::None;
        float boost = 1.0f;
        if (f & UNIT_NPC_FLAG_AUCTIONEER) k = TE::Kind::Auction;
        else if (f & UNIT_NPC_FLAG_BANKER) k = TE::Kind::Bank;
        else if (f & UNIT_NPC_FLAG_INNKEEPER) k = TE::Kind::Inn;
        else if (f & UNIT_NPC_FLAG_FLIGHTMASTER) k = TE::Kind::Flight;
        else if ((f & UNIT_NPC_FLAG_BATTLEMASTER) && s.level() >= 10) k = TE::Kind::Battlemaster;
        else if ((f & UNIT_NPC_FLAG_STABLEMASTER) && s.cls() == CLASS_HUNTER) k = TE::Kind::Stable;
        else if ((f & UNIT_NPC_FLAG_TRAINER) && n.trainer_class != 0 && n.trainer_class == s.cls()) k = TE::Kind::Trainer;
        else if (f & (UNIT_NPC_FLAG_VENDOR_MASK | UNIT_NPC_FLAG_REPAIR)) { k = TE::Kind::Vendor; if (need_vendor) boost = 5.0f; }
        if (k == TE::Kind::None) return;
        out.push_back({ k, n.spawn_id, n.entry, n.x, n.y, n.z, TE::BaseWeight(k) * boost, 0u, n.orientation });
    });
    // AhLikeLive: the auction house draws from the whole city. Orgrimmar stands on terraces from z -20 to z 75 joined by ramps, its
    // auctioneers at z 20 in the Valley of Strength, and its valleys lie 300 to 450 y from them: the layer and radius rules above hid
    // the auction house from most of the city (2-9% of Orgrimmar's bots at it against 17% in Stormwind and 28% on live). Here the
    // height is no reason to leave it out; a place the path checks have found no walk to from around here is (Travel/ReachMemory.h:
    // Stormwind's unjoined layers fail the path gate's cliff test once or twice and are then skipped for every bot standing there).
    if (ah_live)
    {
        uint32 const now_ms = GameTime::GetGameTimeMS();
        float const reach = std::max(c.radius, V2::AhLive::Cfg().reach_yards);
        ::Playerbot::V2::Travel::TownNpcIndex::Instance().ForEachNear(s.map_id(), bx, by, reach, [&](::Playerbot::V2::Travel::TownNpc const& n)
        {
            if (!(n.npc_flags & UNIT_NPC_FLAG_AUCTIONEER) || !n.usable_by(s.is_alliance())) return;
            if (::Playerbot::V2::Travel::ReachMemory::Instance().KnownUnreachable(s.map_id(), bx, by, n.x, n.y, now_ms)) return;
            out.push_back({ TE::Kind::Auction, n.spawn_id, n.entry, n.x, n.y, n.z, TE::BaseWeight(TE::Kind::Auction), 0u, n.orientation });
        });
    }
    ::Playerbot::V2::Travel::TownNpcIndex::Instance().ForEachMailboxNear(s.map_id(), bx, by, c.radius, [&](::Playerbot::V2::Travel::TownNpc const& n)
    {
        if (std::fabs(n.z - bz) > kLayerYards) return;
        // Mail waiting (an auction bought, a piece won): the mailbox is where the bot goes next, as a player would.
        out.push_back({ TE::Kind::Mailbox, n.spawn_id, 0u, n.x, n.y, n.z, TE::BaseWeight(TE::Kind::Mailbox) * (has_mail ? 5.0f : 1.0f) });
    });
    // The craft stations (anvil, forge, cooking fire, loom, moonwell) the town's gameobjects carry: a bot stops
    // there to work like a player does — but only a bot with the trade for it, so the smith at the anvil is a
    // real smith (the tool in hand, a recipe it can really cast), never a priest miming.
    ::Playerbot::V2::Travel::TownNpcIndex::Instance().ForEachFocusNear(s.map_id(), bx, by, c.radius, [&](::Playerbot::V2::Travel::TownNpc const& n)
    {
        if (!n.focus_kind || std::fabs(n.z - bz) > kLayerYards) return;
        TE::Kind const k = TE::Kind(n.focus_kind);
        if (!CraftKindMatch(k, s)) return;
        out.push_back({ k, n.spawn_id, 0u, n.x, n.y, n.z, TE::BaseWeight(k) * 2.5f, n.focus_type });
    });
    if (c.exits)
    {
        V2::GateDuels::GateSpot gate;
        uint32 city = 0;
        if (V2::GateDuels::Board::Get().GateNear(s.map_id(), bx, by, c.radius, s.is_alliance(), gate, city))
            out.push_back({ TE::Kind::Exit, kGateKeyBase + city, 0u, gate.x, gate.y, gate.z, TE::BaseWeight(TE::Kind::Exit) });
    }
}

static uint32 StationToolEntry(TE::Kind kind, BotSnapshotView const& s);   // defined below with the recipe table

static void EndErrand(BotSnapshotView const& s, BotIntentEmitter& emit, TE::State& st, bool done)
{
    if (st.work_emote)
        emit.perform_emote(EMOTE_STATE_NONE);   // a looped work emote stops when the bot moves off
    if (st.tool_in_hand)
    {
        // The swap back: the displaced weapon sits in the tool's bag slot. An empty slot means the
        // mainhand was empty when the tool went in — nothing to restore. The slot holding the tool
        // itself means a gear rule already put the weapon back on — leave it alone.
        for (auto const& it : s.raw().inventory.bag_items)
            if (it.bag == st.tool_bag && it.slot == st.tool_slot && it.entry != StationToolEntry(st.kind, s))
            {
                emit.equip_item(st.tool_bag, st.tool_slot, EQUIPMENT_SLOT_MAINHAND);
                break;
            }
        emit.set_sheath(SHEATH_STATE_UNARMED);   // the show drew the weapons; hands away again at idle
    }
    if (st.place) TE::Spots::Get().Release(st.place, s.bot_id());
    if (st.key) st.recent.add(st.key);
    if (done) ++st.errands;
    bool const had_show = st.work_emote;
    st.Clear();
    // A visit that ran the work show ends on a beat — the smith wipes his hands before
    // he walks. Without it the next pick's move_to lands the same tick the emote drops
    // and the client slides him out of a mid-swing pose.
    if (had_show) st.pause_until_ms = s.published_at_ms() + 1500u;
}

// A bot placed in the town by the spawner (TownPct) is in its profession mode for 45-90 minutes and lives there. Any other bot in a
// capital runs errands in its town third of each hour (the rpg phase of RpgRules.cpp); out of it, its one errand is the walk out to the
// city gate, from where idle:grind_roam takes it to level (live 275: these bots stood in the city under idle:wander, 25 y hops with a
// stop and a turn at each, 406 of 507 wander lines in a capital).
static bool TownTime(BotSnapshotView const& s, BotAI& ai, uint32 now_ms)
{
    if (ai.in_profession_mode(now_ms)) return true;
    uint32 const seed = uint32(s.bot_id()) * 2654435761u;
    return ((seed % 61u) + now_ms / 60000u) % 61u <= 20u;
}

constexpr uint32 kLeaveMs = 10u * 60u * 1000u;   // out at the gate: this long with no errands, grind_roam leads the bot off

// Claim a stand slot at `d` and open the errand there. False when the place filled in the meantime.
static bool TakeErrand(BotSnapshotView const& s, TE::State& st, TE::Dest const& d, bool leaving, uint32 now_ms)
{
    float bx, by, bz;
    s.position(bx, by, bz);
    uint64 const place = TE::Spots::PlaceKey(s.map_id(), d.x, d.y);
    uint32 slot = 0;
    if (!TE::Spots::Get().Claim(place, s.bot_id(), now_ms, kSpotHoldMs, PlaceCap(d.kind), &slot))
        return false;
    st.Clear();
    if (d.kind == TE::Kind::Vendor) st.want_vendor = false;   // the sell the last visit couldn't do
    st.kind = d.kind; st.key = d.key; st.place = place; st.entry = d.entry; st.slot = slot;
    st.focus_type = d.focus_type;
    st.leaving = leaving;
    st.nx = d.x; st.ny = d.y; st.nz = d.z;
    float ring = 3.5f + float(slot / 5u) * 1.5f;
    if      (d.kind == TE::Kind::Mailbox) ring = 2.5f;
    else if (d.kind == TE::Kind::Exit)    ring = 3.0f + float(slot % 6u) * 1.5f;
    else if (TE::IsCraftKind(d.kind))     ring = 2.8f + float(slot % 3u) * 0.7f;   // right at the anvil: two smiths share the fire
    if (d.kind == TE::Kind::Auction && V2::AhLive::Cfg().enabled)
    {
        // where live players stand: a tight crowd 1.4-4.4 y in front of the auctioneer, in a cone off its facing (AhLive.h)
        uint64 h = s.bot_id() * 0x9E3779B97F4A7C15ull ^ (uint64(now_ms) << 17) ^ slot;
        auto next = [&h] { h ^= h >> 33; h *= 0xFF51AFD7ED558CCDull; h ^= h >> 33; return float(h >> 40) / float(1u << 24); };
        float dist = 0.f, off = 0.f;
        float const ud = next(), ua = next(), us = next();
        V2::AhLive::LiveStandSpot(ud, ua, us, dist, off);
        float const face = d.orientation >= 0.0f ? d.orientation : std::atan2(by - d.y, bx - d.x);
        st.tx = d.x + std::cos(face + off) * dist;
        st.ty = d.y + std::sin(face + off) * dist;
    }
    else
        TE::StandPoint(d.x, d.y, bx, by, ring, slot, st.tx, st.ty, d.orientation);
    st.tz = d.z;
    st.phase = 1;
    st.phase_start_ms = now_ms;
    // One bot in 16 logs its errands, so a soak shows where residents go without a line per errand of every bot.
    if (s.bot_id() % 16u == 0u)
        TC_LOG_INFO("playerbot.v2", "[town] {} -> {} ({:.0f},{:.0f}) {:.0f} y slot {} (zone {})",
                    s.name(), TE::KindName(d.kind), d.x, d.y, std::hypot(d.x - bx, d.y - by), slot, s.zone_id());
    return true;
}

// Goods a live player would take to the auction house (the same items idle:ah_post_surplus lists): level 25+, an unbound trade-good
// stack or an unbound green/blue/purple piece, and room for another auction.
static bool HasAhGoods(BotSnapshotView const& s)
{
    if (s.level() < 25) return false;
    if (s.raw().auction.auctions_owned.size() >= V2::AhLive::Cfg().max_listings) return false;
    for (auto const& it : s.raw().inventory.bag_items)
    {
        if (it.guid.IsEmpty() || it.is_quest_item || it.stats.is_soulbound || it.stats.bonding == 1) continue;
        if (it.item_class == 7 && it.count > 1) return true;                     // trade goods
        if (it.quality >= 2 && it.quality <= 4 && it.count == 1) return true;    // gear and the like
    }
    return false;
}

// Choose the next place and claim a stand slot there. False when the city offers nothing.
static bool PickErrand(BotSnapshotView const& s, BotAI& ai, TE::State& st, uint32 now_ms)
{
    float bx, by, bz;
    s.position(bx, by, bz);
    std::vector<TE::Dest> dests;
    dests.reserve(64);
    TownDests(s, bx, by, bz, dests);
    // AhLikeLive: a bot with goods to sell (loot greens, gathered mats) has come to town for the auction house, as live players do; that
    // trip comes before its time in town is up (the open-world sellers the world spawner brings in, Fleet/WorldBotSpawner.cpp).
    bool const sell_due = V2::AhLive::Cfg().enabled && Services::Config().economy_bot_auctions_enabled()
        && int32(now_ms - st.next_ah_sell_ms) >= 0 && HasAhGoods(s)
        && std::any_of(dests.begin(), dests.end(), [](TE::Dest const& d) { return d.kind == TE::Kind::Auction; });
    // Out of its town time a bot only leaves; with no gate known it keeps to the errands rather than wander on the spot.
    bool const leaving = !sell_due && !TownTime(s, ai, now_ms)
        && std::any_of(dests.begin(), dests.end(), [](TE::Dest const& d) { return d.kind == TE::Kind::Exit; });
    if (leaving)
        std::erase_if(dests, [](TE::Dest const& d) { return d.kind != TE::Kind::Exit; });
    // A kit visit that couldn't start for full bags sent the bot to sell first: the next
    // errand is a vendor when one's in reach (cleared when the vendor errand is taken).
    if (!leaving && st.want_vendor
        && std::any_of(dests.begin(), dests.end(), [](TE::Dest const& d) { return d.kind == TE::Kind::Vendor; }))
        std::erase_if(dests, [](TE::Dest const& d) { return d.kind != TE::Kind::Vendor; });
    if (dests.empty()) return false;
    uint64 const bot = s.bot_id();
    uint32 const map = s.map_id();
    auto full = [&](TE::Dest const& d) { return TE::Spots::Get().Full(TE::Spots::PlaceKey(map, d.x, d.y), bot, now_ms, PlaceCap(d.kind)); };
    // Only the auction house is ever listed past the errand radius (TownDests, AhLikeLive): the pick weighs it out to its own reach.
    float const pick_radius = V2::AhLive::Cfg().enabled ? std::max(TE::Cfg().radius, V2::AhLive::Cfg().reach_yards) : TE::Cfg().radius;
    // AhLikeLive: a bot that comes to town with goods to sell (loot greens, gathered mats) goes to the auction house first, as live
    // players do; at most once in 15 minutes, and only while it has room for more auctions and an auction house has room for it.
    if (!leaving && sell_due
        && std::any_of(dests.begin(), dests.end(), [&](TE::Dest const& d) { return d.kind == TE::Kind::Auction && !full(d); }))
    {
        st.next_ah_sell_ms = now_ms + 15u * 60u * 1000u;
        std::erase_if(dests, [](TE::Dest const& d) { return d.kind != TE::Kind::Auction; });
        ::Playerbot::NoteAhSellTrip();
    }
    // Home now (10 minutes in this city, not bound here): the next errand is an inn with room, where idle:homebind binds the
    // hearthstone. The walk to the innkeeper (idle:walk_to_innkeeper_rebind) leaves a capital's residents to this. Every inn full:
    // the usual errands, and the inn next time.
    if (!leaving && ai.hearth_rebind_due(s.zone_id())
        && std::any_of(dests.begin(), dests.end(), [&](TE::Dest const& d) { return d.kind == TE::Kind::Inn && !full(d); }))
        std::erase_if(dests, [](TE::Dest const& d) { return d.kind != TE::Kind::Inn; });
    // Fixture places (Playerbot.World.Town.Fixture.*): a bank, auction house or craft station below its guaranteed share of bots
    // draws the next errand before the usual weighted pick. The claim still decides: once `want` bots hold the place (bots on
    // their way there count), the steering stops, so the fill cannot over-shoot and the crowd at a place keeps rotating.
    if (!leaving)
    {
        // AhLikeLive: the auction house keeps its live share of the city's bots, spread over its spots (cells of auctioneers).
        uint32 ah_want = 0;
        if (V2::AhLive::Cfg().enabled)
        {
            std::vector<uint64> cells;
            for (TE::Dest const& d : dests)
                if (d.kind == TE::Kind::Auction)
                {
                    uint64 const c = TE::Spots::PlaceKey(map, d.x, d.y);
                    if (std::find(cells.begin(), cells.end(), c) == cells.end()) cells.push_back(c);
                }
            auto const& ac = V2::AhLive::Cfg();
            ah_want = V2::AhLive::CellTarget(V2::AhLive::CapitalCounts::Get().Of(s.zone_id()), uint32(cells.size()), ac.share_pct,
                                             ac.fixture, ac.spot_cap);
        }
        std::vector<TE::Dest> under;
        for (TE::Dest const& d : dests)
        {
            uint32 want = TE::FixtureTarget(TE::Cfg(), d.kind);
            if (d.kind == TE::Kind::Auction && V2::AhLive::Cfg().enabled) want = ah_want;
            if (!want) continue;
            uint64 const place = TE::Spots::PlaceKey(map, d.x, d.y);
            if (TE::Spots::Get().Count(place, now_ms) >= std::min(want, PlaceCap(d.kind))) continue;
            if (full(d)) continue;
            under.push_back(d);
        }
        if (!under.empty())
        {
            int const k = TE::Pick(under, bx, by, pick_radius, st.recent, float(ai.rng().unit()),
                                   [](TE::Dest const&) { return false; });
            if (k >= 0 && TakeErrand(s, st, under[size_t(k)], leaving, now_ms))
                return true;
        }
    }
    int const k = TE::Pick(dests, bx, by, pick_radius, leaving ? TE::Recent{} : st.recent, float(ai.rng().unit()), full);
    if (k < 0) return false;
    return TakeErrand(s, st, dests[size_t(k)], leaving, now_ms);
}

// A station of this focus type really stands within its spell-focus reach of the bot — the same check
// idle:craft_skillup makes before a real cast (SPELL_FOCUS gameobject whose type and radius fit).
static bool FocusInReach(BotSnapshotView const& s, uint32 focus_type)
{
    float bx = 0.f, by = 0.f, bz = 0.f;
    s.position(bx, by, bz);
    for (auto const& go : s.raw().world_objects.nearby_objects)
    {
        GameObjectTemplate const* info = sObjectMgr->GetGameObjectTemplate(go.entry);
        if (!info || info->type != GAMEOBJECT_TYPE_SPELL_FOCUS || uint32(info->GetSpellFocusType()) != focus_type)
            continue;
        float const dx = go.x - bx, dy = go.y - by, dz = go.z - bz;
        float const r = float(info->GetSpellFocusRadius());
        if (dx * dx + dy * dy + dz * dz <= r * r)
            return true;
    }
    return false;
}

// The best recipe the bot knows for this station: needs this focus — or none, a no-station recipe casts
// anywhere — still gives skill (orange over yellow over green), not on cooldown. Reagents are NOT part of the pick — the caller stocks the bags for the
// chosen recipe (a worker's kit is conjured once per visit), so a recipe it knows always leads to a real cast.
// 0 = no usable recipe at all — the station show then falls back to the work emote.
// The station's own trade only: a smith at the anvil casts smithing, never the leatherworking she
// also knows — the recipe needing no focus at all is not a license to work a foreign craft on this
// fixture (a leatherwork anim at the anvil while the smithing kit clangs was the tell). Same
// station -> skill mapping as CraftKindMatch.
static bool StationSkillMatch(TE::Kind k, uint32 skill_line)
{
    switch (k)
    {
        case TE::Kind::Forge:    return skill_line == 164 || skill_line == 202 || skill_line == 186;
        case TE::Kind::Cookfire: return skill_line == 185;
        case TE::Kind::Loom:
        case TE::Kind::Moonwell: return skill_line == 197;
        default:                 return false;
    }
}

static uint32 PickCraftSpell(BotSnapshotView const& s, uint32 focus_type, TE::Kind kind)
{
    if (!FocusInReach(s, focus_type))
        return 0;
    uint32      best = 0;
    RecipeColor best_color = RecipeColor::Unknown;
    uint16      best_skill = 0xFFFFu;
    for (uint32 spell_id : s.raw().spellbook.known_recipes)
    {
        RecipeMeta const* meta = FindRecipeMeta(spell_id);
        if (!meta || s.is_skill_capped(meta->skill_line_id)) continue;
        if (!StationSkillMatch(kind, meta->skill_line_id)) continue;
        SpellInfo const* si = sSpellMgr->GetSpellInfo(spell_id, DIFFICULTY_NONE);
        if (!si) continue;
        // The station's own focus — or none: vanilla recipes that need no station (the bolts,
        // the bandages) cast fine standing anywhere, so a tailor at the loom works for real.
        uint32 const need_focus = uint32(si->RequiresSpellFocus);
        if (need_focus != 0 && need_focus != focus_type) continue;
        uint16 const cur = s.skill_value(meta->skill_line_id);
        RecipeColor const c = ResolveRecipeColor(spell_id, cur);
        if (c == RecipeColor::Gray || c == RecipeColor::Unknown) continue;
        // Cooldown only — NOT is_ready: is_ready folds in has_reagents, and
        // missing reagents is precisely the case the caller conjures stock
        // for. The other readiness gates (casting / GCD / moving) are
        // re-checked on the cast beat itself.
        if (s.cd_remaining(spell_id).count() > 0) continue;
        bool const better = best == 0 || uint8(c) < uint8(best_color) || (c == best_color && cur < best_skill);
        if (better) { best = spell_id; best_color = c; best_skill = cur; }
    }
    return best;
}

// The tool of the trade in hand while it works: a smith hammers with a hammer, not a sword and an empty fist.
// The equip swap leaves the weapon in the tool's bag slot, so the same equip_item call in EndErrand puts the
// battle kit back on. A bot set up before the tool grant (DoLearnProfessions) has the skill but no tool: it is
// conjured into the bags once (a worker carries their own), and the next use-beat equips it.
static uint32 StationToolEntry(TE::Kind kind, BotSnapshotView const& s)
{
    if (kind != TE::Kind::Forge) return 0;   // cookfire, loom, moonwell need no tool in vanilla
    if (s.has_skill(164)) return 5956;       // Blacksmith Hammer
    if (s.has_skill(202)) return 6219;       // Arclight Spanner
    if (s.has_skill(186)) return 2901;       // Mining Pick — smelting
    return 0;
}

// The one starter recipe a station's trade casts from conjured stock, taught lazily at the station via a
// learn_spell intent — bots set up before DoLearnProfessions' grants (or whose grant missed) still craft
// for real. Mirrors CraftKindMatch's station -> skill mapping.
static uint32 StationRecipeEntry(TE::Kind kind, BotSnapshotView const& s)
{
    switch (kind)
    {
        case TE::Kind::Forge:
            if (s.has_skill(164)) return 2660;   // Rough Sharpening Stone
            if (s.has_skill(202)) return 3918;   // Rough Blasting Powder
            if (s.has_skill(186)) return 2657;   // Smelt Copper
            return 0;
        case TE::Kind::Cookfire: return s.has_skill(185) ? 8604 : 0;   // Herb Baked Egg
        case TE::Kind::Loom:     return s.has_skill(197) ? 2963 : 0;   // Bolt of Linen Cloth
        case TE::Kind::Moonwell: return s.has_skill(197) ? 18560 : 0;  // Mooncloth
        default:                  return 0;
    }
}

enum class KitResult { Working, Ready, Abort };

// The kit of the trade: the station's tool in the hand. The emit can't report an outcome — a refused
// give or swap is invisible to the bot thread — so the bags are the truth: an item that left the bags
// went into the hand (an equipment slot is not a bag), which is what confirms the swap, and an item
// still in the bags means the last emit didn't land and goes out again. Full bags make the give
// impossible outright: the worker goes to sell first (want_vendor steers the next errand to a vendor).
static KitResult StationKit(BotSnapshotView const& s, BotIntentEmitter& emit, TE::State& st)
{
    uint32 const tool_entry = StationToolEntry(st.kind, s);
    if (!tool_entry || st.tool_in_hand) return KitResult::Ready;
    // Already in the hand — left on from an earlier visit's empty-mainhand end. Counts as a
    // confirmed kit; without this the bags scan finds nothing and conjures a second tool.
    if (s.raw().inventory.equipped.size() > EQUIPMENT_SLOT_MAINHAND &&
        s.raw().inventory.equipped[EQUIPMENT_SLOT_MAINHAND].entry == tool_entry)
    {
        st.tool_in_hand = true;
        emit.set_sheath(SHEATH_STATE_MELEE);
        emit.emote_text("hefts their hammer.");   // debug anchor: the kit confirmed — the hand should show the tool now
        return KitResult::Ready;
    }
    for (auto const& it : s.raw().inventory.bag_items)
        if (it.entry == tool_entry)
        {
            // A swap is already in flight: only the tracked item counts — a second same-entry
            // tool in the bags (or the swap-back's spare) must not keep re-triggering swaps.
            if (st.tool_guid != 0)
            {
                if (it.guid.GetCounter() == st.tool_guid)
                {
                    if (emit.equip_item(it.bag, it.slot, EQUIPMENT_SLOT_MAINHAND))
                    {
                        st.tool_bag = it.bag;
                        st.tool_slot = it.slot;
                    }
                    return KitResult::Working;
                }
                continue;   // not our tool — keep looking
            }
            if (emit.equip_item(it.bag, it.slot, EQUIPMENT_SLOT_MAINHAND))
            {
                st.tool_bag = it.bag;
                st.tool_slot = it.slot;
                st.tool_guid = it.guid.GetCounter();
            }
            return KitResult::Working;
        }
    if (st.tool_bag != 0xFF)   // a swap went out and the tool left the bags: it's the hand now
    {
        st.tool_in_hand = true;
        emit.set_sheath(SHEATH_STATE_MELEE);   // hands stay sheathed at idle: draw the tool or the show looks empty-handed
        emit.emote_text("hefts their hammer.");   // debug anchor: the kit confirmed — the hand should show the tool now
        return KitResult::Ready;
    }
    if (s.bag_free_slots() < 2u)
    {
        // Nowhere for the kit to land — a worker with full bags sells before he stocks up.
        st.want_vendor = true;
        return KitResult::Abort;
    }
    if (emit.give_item(tool_entry))
        TC_LOG_INFO("playerbot.v2", "[town] {} has no tool: item {} given for the {}", s.name(), tool_entry, TE::KindName(st.kind));
    return KitResult::Working;
}

// A bot at a craft station "uses" it every 8-15 s of the linger: cast a known recipe that needs this focus when
// it can (the real smith hammering is the most convincing look there is; CraftCast=0 turns that off), else hold
// the looped work emote for the station.
static void CraftUse(BotSnapshotView const& s, BotAI& ai, BotIntentEmitter& emit, TE::State& st, uint32 now_ms)
{
    // The kit comes first, on a quicker cadence than the use-beat: a give or swap the
    // server refuses leaves no trace the bot thread can see, so each check retries the
    // step that's still short. A few failures and the visit ends — a worker who can't
    // get set up walks off; miming the station with empty hands was the tell.
    if (!st.kit_ready)
    {
        if (now_ms < st.next_kit_ms) return;
        st.next_kit_ms = now_ms + 2000u;
        KitResult const kit = StationKit(s, emit, st);
        TC_LOG_INFO("playerbot.v2", "[town-kit] {} attempt={} result={} kind={} guid={}", s.name(),
            uint32(st.kit_attempts), kit == KitResult::Ready ? "ready" : kit == KitResult::Abort ? "abort" : "working",
            TE::KindName(st.kind), st.tool_guid);
        if (kit == KitResult::Ready)
            st.kit_ready = true;
        else if (kit == KitResult::Abort || ++st.kit_attempts >= 6u)
        {
            EndErrand(s, emit, st, false);
            return;
        }
        else
            return;   // the kit's still coming together — the work show waits for it
    }
    // The tool displaces the weapon for the whole visit: keep the upgrade rule off the mainhand
    // the way the skillup path does — a staff swapped back in mid-hammer was the tell.
    if (st.tool_guid != 0 || st.tool_in_hand)
        ai.station_prop_extend(now_ms);
    // The work sound while the emote loops: the kit is a one-shot, so re-push it on the animation's
    // strike period (conf-tuned: the clang should land on the visible hit, a fixed period, no jitter).
    if (st.work_emote && now_ms >= st.next_sound_ms)
    {
        static int32 const beat_ms = sConfigMgr->GetIntDefault("Playerbot.World.Town.CraftSoundBeatMs", 1000, true);
        st.next_sound_ms = now_ms + uint32(beat_ms > 200 ? beat_ms : 200);
        if (uint32 const kit = TE::SoundKitFor(TE::Cfg(), st.kind))
            emit.emit(PlaySoundIntent{ kit });
    }
    if (now_ms < st.next_use_ms) return;
    st.next_use_ms = now_ms + 8000u + uint32(ai.rng().int_range(0, 70)) * 100u;
    // The work sound: the real cast carries whatever audio its visual kit owns, but the emote beats are
    // silent — push the station's own tradeskill kit (anvil clang, pot, loom) to earshot once a beat.
    if (uint32 const kit = TE::SoundKitFor(TE::Cfg(), st.kind))
        emit.emit(PlaySoundIntent{ kit });
    // Live mode: nobody cooks at a capital's fires on live (0.3 casts an hour against our ~40 from the fixture cook); the bot only stands
    // there, and may sit down by the fire (idle:live_sit).
    bool const live_cookfire = st.kind == TE::Kind::Cookfire && LiveIdle::Applies(s);
    if (TE::Cfg().craft_cast && !live_cookfire)
        if (uint32 const spell = PickCraftSpell(s, st.focus_type, st.kind))
        {
            if (s.has_reagents(spell))
            {
                if (s.is_ready(spell))
                {
                    if (st.work_emote)
                    {
                        emit.perform_emote(EMOTE_STATE_NONE);
                        st.work_emote = false;
                    }
                    if (s.bot_id() % 16u == 0u)
                        TC_LOG_INFO("playerbot.v2", "[town] {} crafts spell {} at the {}", s.name(), spell, TE::KindName(st.kind));
                    emit.cast(spell);
                    return;
                }
            }
            // The stock of the trade: enough reagents for a few casts, conjured into the bags once per visit
            // like the tool (a smith's bag holds the bars). What the visit leaves is the worker's kit — the
            // next station visit casts with it; what it makes the bot sells at its next vendor stop.
            else if (!st.stock_given)
            {
                bool all = true;
                if (SpellInfo const* si = sSpellMgr->GetSpellInfo(spell, DIFFICULTY_NONE))
                {
                    for (uint8 r = 0; r < MAX_SPELL_REAGENTS; ++r)
                        if (si->Reagent[r] > 0 && si->ReagentCount[r] > 0)
                            all &= emit.give_item(uint32(si->Reagent[r]), uint16(si->ReagentCount[r] * 3u));
                    if (s.bot_id() % 16u == 0u)
                        TC_LOG_INFO("playerbot.v2", "[town] {} stocked for spell {} at the {}", s.name(), spell, TE::KindName(st.kind));
                }
                else
                    all = true;   // unknown spell — don't retry every beat
                st.stock_given = all;   // a full intent queue just retries next beat
            }
            // This beat falls to the emote; the next one has the stock and casts for real.
        }
        // No usable recipe for this station: teach the starter once per visit. Covers bots set up
        // before DoLearnProfessions' grants — the recipe lands next drain and the next beat picks it.
        else if (!st.recipe_given)
            if (uint32 const recipe = StationRecipeEntry(st.kind, s))
                // Once per visit either way: a recipe already in the book is why the pick came
                // back empty (grey-capped or on cooldown) — nothing to teach it then.
                st.recipe_given = s.knows_spell(recipe) ? true : emit.learn_spell(recipe);
    // Live mode: a player at a station casts the recipe (the cast above) or just stands; nobody holds a crouch or hammer loop
    // (live capture 12-12: 78 of our Orgrimmar bots crouched at the cookfires in 20 minutes).
    if (!st.work_emote && !LiveIdle::Applies(s))
        if (uint32 const e = TE::WorkEmoteFor(st.kind))
        {
            emit.perform_emote(e);
            st.work_emote = true;
        }
}

// Half-way through a long stop at a banker or auctioneer the bot faces the NPC once more and talks at it —
// the "still doing business" tell of a player paging through bags at the counter.
static void FidgetAt(BotSnapshotView const& s, BotAI& ai, BotIntentEmitter& emit, TE::State& st, uint32 now_ms)
{
    if (!st.entry || !st.next_use_ms || now_ms < st.next_use_ms) return;
    st.next_use_ms = 0;   // once per stay
    for (auto const& u : s.nearby_friends())
    {
        if (u.is_player || u.entry != st.entry || std::hypot(u.x - st.nx, u.y - st.ny) > 15.0f) continue;
        emit.face_target(u.guid);
        if (ai.rng().chance(0.5) && LiveIdle::NpcGestureOk(s, now_ms))
        {
            static constexpr uint32 kTalk[] = { EMOTE_ONESHOT_TALK, EMOTE_ONESHOT_TALK, EMOTE_ONESHOT_QUESTION, EMOTE_ONESHOT_POINT };
            emit.perform_emote(kTalk[ai.rng().int_range(0, int32(std::size(kTalk)))], u.guid);
        }
        break;
    }
}

// At the place: face the NPC, sell the junk or repair at a vendor, one gesture now and then, and stop a while —
// how long depends on the place: an errand is seconds, the bank or the auction house half a minute, working at a
// craft station a minute or so (Playerbot.World.Town.Linger*Sec).
static void ArriveErrand(BotSnapshotView const& s, BotAI& ai, BotIntentEmitter& emit, TE::State& st, uint32 now_ms)
{
    float bx, by, bz;
    s.position(bx, by, bz);
    if (s.is_mounted())
        emit.dismount();
    if (st.entry)
    {
        for (auto const& u : s.nearby_friends())
        {
            if (u.is_player || u.entry != st.entry || std::hypot(u.x - st.nx, u.y - st.ny) > 15.0f) continue;
            emit.face_target(u.guid);
            uint64 const low = u.guid.GetCounter();
            bool const in_reach = std::hypot(u.x - bx, u.y - by) <= 5.0f;
            if (in_reach && (u.npc_flags & UNIT_NPC_FLAG_VENDOR_MASK)
                && !ai.action_recently_tried(BotAI::ActionKind::SellTrash, low, now_ms))
            {
                emit.vendor_sell_trash(u.guid);   // junk AND craft surplus — sell_trash decides what moves
                ai.note_action_retry(BotAI::ActionKind::SellTrash, low, now_ms);
            }
            if (in_reach && (u.npc_flags & UNIT_NPC_FLAG_REPAIR) && s.lowest_equipped_durability_pct() < 100 && s.gold() > 0
                && !ai.action_recently_tried(BotAI::ActionKind::Repair, low, now_ms))
            {
                emit.repair_all(u.guid);
                ai.note_action_retry(BotAI::ActionKind::Repair, low, now_ms);
            }
            if (ai.rng().chance(0.4) && LiveIdle::NpcGestureOk(s, now_ms))
            {
                static constexpr uint32 kTalk[] = { EMOTE_ONESHOT_TALK, EMOTE_ONESHOT_TALK, EMOTE_ONESHOT_BOW, EMOTE_ONESHOT_QUESTION, EMOTE_ONESHOT_POINT };
                emit.perform_emote(kTalk[ai.rng().int_range(0, int32(std::size(kTalk)))], u.guid);
            }
            break;
        }
    }
    auto const& c = TE::Cfg();
    uint32 lmin = 0, lmax = 0;
    TE::LingerRange(c, st.kind, lmin, lmax);
    uint32 linger = lmin;
    if (lmax > lmin)
        linger += uint32(ai.rng().int_range(0, int32((lmax - lmin) / 100u) + 1)) * 100u;
    if (st.kind == TE::Kind::Exit || st.kind == TE::Kind::Mailbox) linger /= 2u;   // a look out of the gate, a letter posted
    if (st.kind == TE::Kind::Auction && V2::AhLive::Cfg().enabled)
        linger = V2::AhLive::StayMs(float(ai.rng().unit()));   // live: 5 s .. 4 min at the auctioneer, median 50 s
    st.phase = 2;
    st.phase_start_ms = now_ms;
    st.linger_until_ms = now_ms + linger;
    st.near_player_ms = 0;
    // The first "use the place" beat: a craft station's first cast or work emote lands a breath after arrival; a
    // bank or auction-house stop repeats the face-and-talk gesture about halfway through the linger.
    if (TE::IsCraftKind(st.kind))
    {
        // Right at the station and turned to it: the nearest gameobject of the station's focus type is the anvil
        // the bot works at (face_target resolves gameobjects — the same SetFacingToObject the spell path uses).
        ObjectGuid station;
        float best_d2 = 12.0f * 12.0f;
        for (auto const& go : s.raw().world_objects.nearby_objects)
        {
            GameObjectTemplate const* info = sObjectMgr->GetGameObjectTemplate(go.entry);
            if (!info || uint32(info->GetSpellFocusType()) != st.focus_type) continue;
            float const dx = go.x - st.nx, dy = go.y - st.ny;
            float const d2 = dx * dx + dy * dy;
            if (d2 < best_d2) { best_d2 = d2; station = go.guid; }
        }
        if (!station.IsEmpty())
            emit.face_target(station);
        st.next_kit_ms = now_ms;   // the kit run starts on the first linger tick: give -> swap -> confirm
        st.next_use_ms = now_ms + 2000u + uint32(ai.rng().int_range(0, 20)) * 100u;
    }
    else if (st.entry)
        st.next_use_ms = now_ms + linger / 2u;
    V2::TownLife::Counters().errands.fetch_add(1, std::memory_order_relaxed);
}

bool TownErrandGate(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, uint32 now_ms)
{
    if (!TE::Cfg().errands) return false;
    if (int32(ai.town_errand().leave_until_ms - now_ms) > 0) return false;   // left by the gate: off to level
    // A member of a small party of world bots (Fleet/BotParties.h) goes where its leader goes: idle:party_follow sits under this rule.
    {
        std::shared_ptr<std::unordered_map<uint64, V2::Parties::Link> const> keep;
        if (V2::Parties::LinkOf(s, keep)) return false;
    }
    auto const& st = ai.town_errand();
    // A bot on its way out to the city gate is outside the capital's zone for the last yards; it finishes the errand.
    if (!::Playerbot::V2::World::IsVanillaCapitalZone(s.zone_id()) && !(st.phase != 0 && st.kind == TE::Kind::Exit)) return false;
    if (!s.is_alive() || s.in_combat() || s.is_casting() || s.is_stunned() || s.is_rooted()) return false;
    if (s.has_owner_character() || s.in_group() || s.on_transport()) return false;
    if (s.is_in_instance() || s.is_in_dungeon() || s.in_battleground()) return false;
    if (s.raw().social_events.has_duel_request || s.duel_in_progress()) return false;
    if (QuestWorkFirst(s, ai, now_ms) || Classic::RecoverBeforeWalking(s)) return false;   // quest work in reach, or hurt / mid-meal / dry
    return s.enemies_within(30.0f) == 0;
}

bool TownErrandFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, BotIntentEmitter& emit, uint32 now_ms)
{
    auto& st = ai.town_errand();
    // An errand left long ago (a fight, a quest, a show took over) is not resumed: the next place is chosen from here.
    if (st.phase != 0 && now_ms - st.phase_start_ms > kErrandStaleMs)
        EndErrand(s, emit, st, false);

    // Settle beat: a show that just ended stands a moment before the next errand starts.
    if (int32(st.pause_until_ms - now_ms) > 0) return true;

    if (st.phase == 2)
    {
        if (st.place) TE::Spots::Get().Claim(st.place, s.bot_id(), now_ms, kSpotHoldMs, PlaceCap(st.kind));
        bool const nudged = PlayerNudgeDue(s, st, now_ms);
        if (nudged) V2::TownLife::Counters().player_nudges.fetch_add(1, std::memory_order_relaxed);
        if (now_ms < st.linger_until_ms && !nudged)
        {
            if (TE::IsCraftKind(st.kind))
                CraftUse(s, ai, emit, st, now_ms);
            else
                FidgetAt(s, ai, emit, st, now_ms);
            ai.set_last_rule_fired("idle:town_linger");
            return true;
        }
        EndErrand(s, emit, st, true);   // done: straight on to the next place, this tick
    }

    if (st.phase == 0 && !PickErrand(s, ai, st, now_ms))
        return false;

    // On the way.
    float bx, by, bz;
    s.position(bx, by, bz);
    TE::Spots::Get().Claim(st.place, s.bot_id(), now_ms, kSpotHoldMs, PlaceCap(st.kind));
    float const d_npc = std::hypot(bx - st.nx, by - st.ny);
    float const d_stand = std::hypot(bx - st.tx, by - st.ty);
    float const ring = std::hypot(st.tx - st.nx, st.ty - st.ny);
    bool there = (d_stand <= 2.5f || d_npc <= ring + 1.0f) && std::fabs(bz - st.nz) < 6.0f;
    if (!there)
    {
        // No 3 y of progress in 8 s, standing or running against a wall.
        bool const stalled = st.issued && TE::Stalled(st, bx, by, now_ms);
        if (stalled && d_npc <= 15.0f && std::fabs(bz - st.nz) < 8.0f)
            there = true;   // in the room: the stand point is behind a counter or a table
        else if (stalled || now_ms - st.phase_start_ms > kErrandWalkTimeoutMs)
        {
            V2::TownLife::Counters().errand_gave_up.fetch_add(1, std::memory_order_relaxed);
            if (s.bot_id() % 16u == 0u)
                TC_LOG_INFO("playerbot.v2", "[town] {} gave up on the {} at ({:.0f},{:.0f}), {:.0f} y short", s.name(), TE::KindName(st.kind), st.nx, st.ny, d_npc);
            EndErrand(s, emit, st, false);
            return false;
        }
    }
    if (there && st.leaving)
    {
        // Out of the gate: no stop, the bot runs on to level (grind_roam, which lets it through the capital's edge until then).
        st.leave_until_ms = now_ms + kLeaveMs;
        V2::TownLife::Counters().errands.fetch_add(1, std::memory_order_relaxed);
        EndErrand(s, emit, st, true);
        return false;
    }
    if (there)
    {
        ArriveErrand(s, ai, emit, st, now_ms);
        ai.set_last_rule_fired("idle:town_errand");
        return true;
    }
    // One pathed move to the place (the navmesh route goes out as one spline: PlayerbotAPI MoveAlongRoute), re-sent only when the bot
    // has stopped short of it, so it runs through without a stop. The chunked walk is the fallback for a move the path call refused.
    if (!st.issued || (!s.is_moving() && now_ms - st.last_emit_ms >= 1500u))
    {
        if (!emit.move_to(st.tx, st.ty, st.tz, /*run*/ true) && !emit.move_already_emitted(st.tx, st.ty, st.tz))
            States::ChunkedWalkToward(s, ai, emit, st.tx, st.ty, st.tz, "idle:town_errand", now_ms);
        st.issued = true;
        st.last_emit_ms = now_ms;
    }
    ai.set_last_rule_fired("idle:town_errand");
    return true;
}

// ---------- idle:town_duel ----------
// A bot in a town challenges a nearby world bot of about its level (spell 7266, Duel); the other accepts (BotAI duel pact), the duel runs
// the usual way. A share of the bots take part, a pair at a time, at most once every 15 minutes per bot.
bool TownDuelGate(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, uint32)
{
    if (!TownLifeEnabled()) return false;
    if (!V2::TownLife::TakesPart(s.bot_id(), 2u, s.published_at_ms(), 6u, 20u * 60u * 1000u)) return false;
    if (!s.is_alive() || s.in_combat() || s.is_casting() || s.has_owner_character() || s.in_group()) return false;
    if (s.is_in_instance() || s.is_in_dungeon() || s.in_battleground() || s.raw().movement.is_mounted || s.is_moving()) return false;
    if (s.hp_pct() < 90 || s.level() < 6 || s.enemies_within(40.0f) > 0 || QuestWorkFirst(s, ai, s.published_at_ms())) return false;
    if (s.raw().social_events.has_duel_request || s.duel_in_progress()) return false;
    uint32 const now = s.published_at_ms();
    if (ai.last_town_show_ms() && now - ai.last_town_show_ms() < 15u * 60u * 1000u) return false;
    if (!V2::TownLife::TakesPart(s.bot_id(), 2u, now, 6u, 20u * 60u * 1000u)) return false;
    float bx, by, bz;
    s.position(bx, by, bz);
    return ::Playerbot::V2::World::IsVanillaCapitalZone(s.zone_id())
        || ::Playerbot::V2::Travel::TownNpcIndex::Instance().CountNear(s.map_id(), bx, by, 60.0f, s.is_alliance(), 0xFFFFFFFFu) >= 3;
}

bool TownDuelFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, BotIntentEmitter& emit, uint32)
{
    float bx, by, bz;
    s.position(bx, by, bz);
    for (auto const& u : s.nearby_friends())
    {
        if (!u.is_player || u.is_in_group || u.hp <= 0 || u.max_hp <= 0) continue;
        float const d = std::hypot(u.x - bx, u.y - by);
        if (d < 6.0f || d > 25.0f) continue;
        uint64 const other = u.guid.GetCounter();
        if (!Services::Registry().has(BotId(other)) || Services::Owners().GetOwner(BotId(other)).account_id != 0) continue;   // a world bot only
        int const other_hp = int((int64(u.hp) * 100) / u.max_hp);
        if (!V2::TownLife::DuelPartners(s.level(), s.hp_pct(), u.level, other_hp, s.bot_id(), other)) continue;
        uint32 const now = s.published_at_ms();
        V2::TownLife::PactSet(other, s.bot_id(), now);
        emit.cast(7266u, u.guid);   // Duel
        V2::TownLife::Counters().duels.fetch_add(1, std::memory_order_relaxed);
        ai.set_last_town_show_ms(now);
        ai.set_last_rule_fired("idle:town_duel");
        return true;
    }
    return false;
}

// ---------- idle:gate_duel ----------
// A world bot the gate-duel driver (WorldBotSpawner::DriveGateDuels, Fleet/GateDuels.h) put in a pair walks to its spot outside the
// capital's gate. The challenger asks the other for a duel (spell 7266, the game's own request: the other accepts through the duel
// pact in BotAI, the flag and countdown are the game's); an onlooker just stands. The duel is fought by the usual combat code.
bool GateDuelGate(BotSnapshotView const& s, BotAI&, GroupSnapshotView const&, uint32)
{
    if (!s.is_alive() || s.in_combat() || s.is_casting() || s.has_owner_character() || s.in_group()) return false;
    if (s.is_in_instance() || s.is_in_dungeon() || s.in_battleground() || s.raw().movement.is_mounted) return false;
    if (s.raw().social_events.has_duel_request || s.duel_in_progress()) return false;
    V2::GateDuels::Assignment a;
    return V2::GateDuels::Board::Get().Find(s.bot_id(), a);
}

bool GateDuelFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, BotIntentEmitter& emit, uint32)
{
    V2::GateDuels::Assignment a;
    if (!V2::GateDuels::Board::Get().Find(s.bot_id(), a)) return false;
    float bx, by, bz;
    s.position(bx, by, bz);
    uint32 const now = s.published_at_ms();
    if (std::hypot(a.x - bx, a.y - by) > 3.0f)
    {
        // The game's own navmesh route to the spot, one leg at a time (a leg ends where the path is cut; the next tick, with the bot standing,
        // routes the rest from there). The straight-line chunk walk is the fallback: it gives up on a goal it cannot step toward, which left
        // pairs standing in the city and then timing out (117: Sinan 252 yd away, moving=false for the whole 120 s).
        if (s.is_moving() || emit.move_to(a.x, a.y, a.z) || emit.move_already_emitted(a.x, a.y, a.z)
            || States::ChunkedWalkToward(s, ai, emit, a.x, a.y, a.z, "idle:gate_duel", now))
        {
            ai.set_last_rule_fired("idle:gate_duel");
            return true;
        }
    }
    if (a.role == V2::GateDuels::Role::Challenger && !s.is_moving())
    {
        // Ask once the pair stands together; at most every 8 s, so a pending request is not asked again.
        if (ai.last_town_show_ms() && now - ai.last_town_show_ms() < 8000u) { ai.set_last_rule_fired("idle:gate_duel"); return true; }
        for (auto const& u : s.nearby_friends())
        {
            if (u.guid.GetCounter() != a.partner || !u.is_player || u.hp <= 0) continue;
            float const d = std::hypot(u.x - bx, u.y - by);
            if (d < 2.0f || d > 12.0f) continue;
            V2::TownLife::PactSet(a.partner, s.bot_id(), now);
            emit.cast(7266u, u.guid);   // Duel
            ai.set_last_town_show_ms(now);
            break;
        }
    }
    else if (a.role == V2::GateDuels::Role::Onlooker && !s.is_moving()
             && (!ai.last_town_show_ms() || now - ai.last_town_show_ms() > 15000u) && urand(0, 99) < 30)
    {
        // An onlooker cheers, claps or laughs now and then.
        static constexpr uint32 kCheer[] = { 4u, 21u, 11u };   // cheer, applaud, laugh
        emit.perform_emote(kCheer[urand(0, 2)]);
        ai.set_last_town_show_ms(now);
    }
    ai.set_last_rule_fired("idle:gate_duel");
    return true;
}

// ---------- idle:gathering ----------
// A world bot the gathering driver (WorldBotSpawner::DriveGatherings, Fleet/Gathering.h) gave a seat outside a capital's gate walks to it
// and stays there; the driver turns it to the middle, sits it down at the fire and runs the talk. Held until the driver lets it go.
bool GatheringGate(BotSnapshotView const& s, BotAI&, GroupSnapshotView const&, uint32)
{
    if (!s.is_alive() || s.in_combat() || s.is_casting() || s.has_owner_character() || s.in_group()) return false;
    if (s.is_in_instance() || s.is_in_dungeon() || s.in_battleground() || s.raw().movement.is_mounted) return false;
    if (s.raw().social_events.has_duel_request || s.duel_in_progress()) return false;
    return V2::Gathering::Board::Get().Has(s.bot_id());
}

bool GatheringFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, BotIntentEmitter& emit, uint32)
{
    V2::Gathering::Spot a;
    if (!V2::Gathering::Board::Get().Find(s.bot_id(), a)) return false;
    float bx, by, bz;
    s.position(bx, by, bz);
    uint32 const now = s.published_at_ms();
    if (std::hypot(a.x - bx, a.y - by) > 2.0f)
    {
        if (s.is_moving() || emit.move_to(a.x, a.y, a.z) || emit.move_already_emitted(a.x, a.y, a.z)
            || States::ChunkedWalkToward(s, ai, emit, a.x, a.y, a.z, "idle:gathering", now))
        {
            ai.set_last_rule_fired("idle:gathering");
            return true;
        }
    }
    ai.set_last_rule_fired("idle:gathering");
    return true;
}

// ---------- idle:gate_challenge ----------
// Near a capital's gate a bot now and then challenges a real player of about its level to a duel (Playerbot.World.GateDuels.
// ChallengePlayers). A player is asked at most once every ChallengeCooldownSec, whoever asks; the player may say no.
bool GateChallengeGate(BotSnapshotView const& s, BotAI&, GroupSnapshotView const&, uint32)
{
    auto const& cfg = Services::Config();
    if (!cfg.gate_duels_enable() || !cfg.gate_duels_challenge()) return false;
    if (!s.is_alive() || s.in_combat() || s.is_casting() || s.has_owner_character() || s.in_group() || s.is_moving()) return false;
    if (s.is_in_instance() || s.is_in_dungeon() || s.in_battleground() || s.raw().movement.is_mounted) return false;
    if (s.hp_pct() < 90 || s.level() < 6 || s.enemies_within(40.0f) > 0) return false;
    if (s.raw().social_events.has_duel_request || s.duel_in_progress()) return false;
    if (!V2::TownLife::TakesPart(s.bot_id(), 6u, s.published_at_ms(), 5u, 60u * 1000u)) return false;
    float bx, by, bz;
    s.position(bx, by, bz);
    return V2::GateDuels::Board::Get().NearGate(s.map_id(), bx, by, cfg.gate_duels_radius(), s.is_alliance());
}

bool GateChallengeFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, BotIntentEmitter& emit, uint32)
{
    float bx, by, bz;
    s.position(bx, by, bz);
    for (auto const& u : s.nearby_friends())
    {
        if (!u.is_player || u.hp <= 0) continue;
        uint64 const id = u.guid.GetCounter();
        if (Services::Registry().has(BotId(id))) continue;   // a real player only
        float const d = std::hypot(u.x - bx, u.y - by);
        if (d < 4.0f || d > 20.0f || !V2::GateDuels::PlayerDuelOk(s.level(), u.level)) continue;
        if (!V2::GateDuels::Board::Get().ChallengeTake(id, s.published_at_ms(), Services::Config().gate_duels_challenge_cd_ms())) return false;
        emit.cast(7266u, u.guid);   // Duel
        V2::TownLife::Counters().gate_challenges.fetch_add(1, std::memory_order_relaxed);
        ai.set_last_rule_fired("idle:gate_challenge");
        return true;
    }
    return false;
}

// ---------- idle:grind_roam ----------
// Playerbot.World.Questing = 0: a bot of the world levels by killing, so with no mob of its level in reach it walks to the nearest place
// where such mobs stand (World::FindGrindSpotNear; the mobs themselves are taken by the usual engage rule, which runs below this one).
// Within 30 yd of the spot, or with a mob to fight in reach, it yields: the local wander and the engage rule do the rest.
// The bot is casting the mount its grind walk summoned (within the 3 s cast and a little slack).
bool GrindMountCasting(BotSnapshotView const& s, BotAI const& ai)
{
    return s.is_casting() && ai.last_long_walk_mount_ms() != 0 && s.published_at_ms() - ai.last_long_walk_mount_ms() < 5000u;
}

bool GrindRoamGate(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, uint32 now_ms)
{
    if (Services::Config().world_questing() || !s.is_free_world_bot()) return false;
    if (!s.is_alive() || s.in_combat() || s.hp_pct() < 60) return false;
    // Casting: only the mount this rule's walk just summoned (ChunkedWalkToward's MountLongWalks), which the rule holds still for. Any
    // other rule moving the bot meanwhile broke the 3 s summon: grindmove r1 had 396 long-walk summons an hour and ~5% of 40+ bots
    // mounted (idle:wander's next hop interrupted them).
    if (s.is_casting() && !GrindMountCasting(s, ai)) return false;
    if (s.is_in_instance() || s.is_in_dungeon() || s.in_battleground() || s.on_transport()) return false;
    // Mounted: only a bot that rode off on this rule's walk (ChunkedWalkToward's MountLongWalks mount) goes on riding it; before, the
    // mount it had just summoned shut this rule out, the bot stood mounted until the 45 s dismount and then walked the rest.
    if (s.raw().movement.is_mounted && (!Services::Config().world_grind_move_on_ms() || ai.last_long_walk_mount_ms() == 0)) return false;
    // A capital is no grinding ground, except for a bot idle:town_errand has just walked out to the gate (the gate spot can lie in the
    // capital's zone, the Gates of Stormwind do).
    if (V2::World::IsVanillaCapitalZone(s.zone_id()) && int32(ai.town_errand().leave_until_ms - now_ms) <= 0) return false;
    if (V2::Parties::Following(s)) return false;   // in a small party: the leader picks the spot (idle:party_follow)
    uint8 const lvl = s.level();
    for (auto const& u : s.nearby_enemies())
    {
        if (!u.guid.IsCreature() || u.no_xp_kill || u.is_pacified || u.untargetable) continue;
        if (u.level > lvl + 4u || u.hp_pct() < 50 || u.victim != ObjectGuid::Empty) continue;
        if (V2::ShareMobs::LeaveMob(s, u)) continue;   // a real player's: not ours to fight
        if (V2::ShareMobs::LeaveElite(s, u)) continue;   // elites and rares are left to players
        ai.set_grind_spot_idle_since_ms(0);   // the spot still has work: GrindMoveOn's clock starts again once it has none
        return false;   // something to fight in reach: the engage rule takes it
    }
    return true;
}

bool GrindRoamFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, BotIntentEmitter& emit, uint32)
{
    if (GrindMountCasting(s, ai))
    {
        ai.set_last_rule_fired("idle:grind_roam");   // hold still: the mount summon finishes, then the walk goes on mounted
        V2::World::g_grind_mount_holds.fetch_add(1, std::memory_order_relaxed);
        return true;
    }
    float bx, by, bz;
    s.position(bx, by, bz);
    float gx = 0.f, gy = 0.f, gz = 0.f;
    uint32 const now = s.published_at_ms();
    // Playerbot.World.GrindMoveOnSec: the bot's spot is picked with a salt it bumps to move on. Without it a bot kept one spot for good
    // (the pick hangs on its guid alone) and, once the spot was cleared, wandered 25 y hops there until the mobs came back: idle:wander
    // was the top rule of open-world bots on every run (deathfix r2-r5: 27-40 of ~200). Live players walk on to the next pack.
    uint32 const move_on_ms = Services::Config().world_grind_move_on_ms();
    float min_yards = 0.0f;
    bool moved_on = false;
    for (uint32 pass = 0; pass < 2; ++pass)
    {
        // A spot a real player is working is skipped for the next one (Playerbot.World.ShareMobs).
        uint64 const seed = s.guid().GetCounter() + uint64(ai.grind_spot_salt()) * 104729u;
        bool found = false;
        for (uint32 attempt = 0; attempt < 4 && !found; ++attempt)
        {
            if (!V2::World::FindGrindSpotNear(s.is_alliance(), s.map_id(), bx, by, s.level(), seed + attempt * 7919u, 700.0f, gx, gy, gz, min_yards))
                break;
            found = !V2::ShareMobs::SpotTaken(s, gx, gy);
        }
        if (!found)
            return false;
        if (std::hypot(gx - bx, gy - by) > 30.0f)
            break;
        if (s.raw().movement.is_mounted)
        {
            emit.dismount();   // rode here: down to fight, as players do
            ai.set_last_rule_fired("idle:grind_roam");
            return true;
        }
        // At the spot with nothing of its level in reach (the gate saw none): look round a while, then pick another spot, not this one.
        if (!move_on_ms || pass > 0)
            return false;
        if (ai.grind_spot_idle_since_ms() == 0)
            ai.set_grind_spot_idle_since_ms(now ? now : 1u);
        if (now - ai.grind_spot_idle_since_ms() < move_on_ms)
            return false;
        ai.next_grind_spot();
        V2::World::g_grind_move_ons.fetch_add(1, std::memory_order_relaxed);
        min_yards = 60.0f;
        moved_on = true;
    }
    // The idle clock is not cleared by a walk back to the spot: the local wander takes a bot 25 y hops out past the 30 y ring and this
    // rule walks it back, so clearing it here kept every bot from ever reaching GrindMoveOnSec (grindmove r1: 0 move-ons in an hour).
    // A mob to fight (the gate) or a new spot clears it.
    if (s.is_moving() || emit.move_to(gx, gy, gz) || emit.move_already_emitted(gx, gy, gz)
        || States::ChunkedWalkToward(s, ai, emit, gx, gy, gz, "idle:grind_roam", now))
    {
        ai.set_last_rule_fired(moved_on ? "idle:grind_move_on" : "idle:grind_roam");
        return true;
    }
    return false;
}

// ---------- idle:scourge_invasion ----------
// The Scourge Invasion world event (classic_world_event_scourge_invasion.cpp, off unless Classic.ScourgeInvasion = 1 or .scourge on):
// a free level 55+ bot in a zone under attack fights the camp minions near it and, with none in reach, walks to the nearest camp
// (the event's summoning circles, the same spots on every attack), so a small server still has people at the necropolises.
// The "invaded" world states are realm wide and WorldStateMgr locks them, so the gate may read them off the world thread.
// Playerbot.World.ScourgeInvasion = 0 keeps the bots out of it.
namespace
{
struct SiCamp { uint32 zone; uint32 map; float x, y, z; };
constexpr SiCamp kSiCamps[] =
{
    { 618, 1, 6052.6f, -4749.6f, 785.5f },
    { 618, 1, 7939.6f, -3870.9f, 695.4f },
    { 618, 1, 7822.9f, -4220.2f, 675.5f },
    { 618, 1, 7687.9f, -3877.7f, 687.2f },
    { 618, 1, 6782.0f, -3585.6f, 712.3f },
    { 618, 1, 6742.2f, -3352.3f, 688.4f },
    { 618, 1, 6547.4f, -3482.4f, 643.6f },
    { 618, 1, 6284.7f, -4782.2f, 757.3f },
    { 618, 1, 6072.1f, -5040.1f, 789.9f },
    { 440, 1, -8833.6f, -2600.4f, 21.7f },
    { 440, 1, -7246.0f, -3543.6f, 13.6f },
    { 440, 1, -7328.9f, -3970.2f, 11.0f },
    { 440, 1, -7632.0f, -3733.0f, 20.7f },
    { 440, 1, -8169.9f, -3803.6f, 14.9f },
    { 440, 1, -8333.9f, -4203.1f, 12.3f },
    { 440, 1, -8476.2f, -3826.0f, 16.6f },
    { 440, 1, -8533.5f, -2699.7f, 21.2f },
    { 440, 1, -8534.2f, -2298.9f, 28.6f },
    { 16, 1, 3086.5f, -4215.7f, 97.7f },
    { 16, 1, 3337.5f, -4516.6f, 97.7f },
    { 16, 1, 3366.3f, -5566.3f, 11.1f },
    { 16, 1, 3516.3f, -4151.8f, 106.9f },
    { 16, 1, 3518.3f, -5712.4f, 4.8f },
    { 16, 1, 3666.5f, -5533.4f, 20.6f },
    { 4, 0, -11548.5f, -3283.3f, 7.5f },
    { 4, 0, -11420.0f, -2816.9f, 0.8f },
    { 4, 0, -11347.7f, -3150.8f, 6.8f },
    { 4, 0, -11250.5f, -3350.8f, 9.9f },
    { 4, 0, -11181.7f, -2985.4f, 8.2f },
    { 4, 0, -11016.3f, -2783.4f, 4.4f },
    { 139, 0, 1599.8f, -3039.5f, 78.7f },
    { 139, 0, 1804.4f, -2842.5f, 72.9f },
    { 139, 0, 1938.6f, -4761.2f, 97.1f },
    { 139, 0, 1957.1f, -3101.7f, 83.6f },
    { 139, 0, 1963.3f, -5125.1f, 78.7f },
    { 139, 0, 2315.2f, -4933.1f, 83.0f },
    { 46, 0, -8399.8f, -1246.0f, 202.7f },
    { 46, 0, -8371.1f, -963.3f, 191.0f },
    { 46, 0, -8032.0f, -981.6f, 122.6f },
    { 46, 0, -7981.9f, -2433.3f, 129.8f },
    { 46, 0, -7732.9f, -2232.8f, 135.0f },
    { 46, 0, -7603.6f, -2596.4f, 135.7f },
};

int32 SiInvadedWorldState(uint32 zoneId)
{
    switch (zoneId)
    {
        case 618: return 2259;  // Winterspring
        case 16:  return 2260;  // Azshara
        case 4:   return 2261;  // Blasted Lands
        case 46:  return 2262;  // Burning Steppes
        case 440: return 2263;  // Tanaris
        case 139: return 2264;  // Eastern Plaguelands
        default:  return 0;
    }
}

bool SiIsMinion(uint32 entry)
{
    switch (entry)
    {
        case 16141: case 16298: case 16299:   // Ghoul Berserker, Spectral Soldier, Skeletal Shocktrooper
        case 14697: case 16379: case 16380:   // the rares (left to players by ShareMobs::LeaveElite when elite)
        case 16230:                           // Cultist Engineer
            return true;
        default:
            return false;
    }
}

bool SiBotsJoin()
{
    static bool const join = sConfigMgr->GetBoolDefault("Playerbot.World.ScourgeInvasion", true, true);
    return join;
}

bool SiZoneInvaded(uint32 zoneId)
{
    int32 const ws = SiInvadedWorldState(zoneId);
    return ws && WorldStateMgr::GetValue(ws, nullptr) > 0;
}
}

bool ScourgeInvasionGate(BotSnapshotView const& s, BotAI&, GroupSnapshotView const&, uint32)
{
    if (!s.is_free_world_bot() || s.level() < 55) return false;
    if (!s.is_alive() || s.in_combat() || s.is_casting() || s.hp_pct() < 70) return false;
    if (s.is_in_instance() || s.is_in_dungeon() || s.in_battleground()) return false;
    if (V2::Parties::Following(s)) return false;
    if (!SiBotsJoin() || !SiZoneInvaded(s.zone_id())) return false;
    return true;
}

bool ScourgeInvasionFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, BotIntentEmitter& emit, uint32)
{
    float bx, by, bz;
    s.position(bx, by, bz);

    // a minion or cultist in reach: fight it
    NearbyUnit const* best = nullptr;
    float bestDist = 50.0f;
    for (auto const& u : s.nearby_enemies())
    {
        if (!u.guid.IsCreature() || !SiIsMinion(u.entry) || u.hp <= 0 || u.untargetable || u.is_pacified) continue;
        if (u.victim != ObjectGuid::Empty && u.victim != s.guid()) continue;   // someone else's fight
        if (V2::ShareMobs::LeaveMob(s, u) || V2::ShareMobs::LeaveElite(s, u)) continue;
        float const d = std::hypot(u.x - bx, u.y - by);
        if (d < bestDist) { bestDist = d; best = &u; }
    }
    if (best)
    {
        if (s.raw().movement.is_mounted)
            emit.dismount();
        if (emit.start_attack(best->guid))
        {
            ai.set_last_rule_fired("idle:scourge_invasion");
            return true;
        }
        return false;
    }

    // none: to the nearest camp of this zone
    SiCamp const* camp = nullptr;
    float campDist = 700.0f;
    for (SiCamp const& c : kSiCamps)
    {
        if (c.zone != s.zone_id() || c.map != s.map_id()) continue;
        float const d = std::hypot(c.x - bx, c.y - by);
        if (d < campDist) { campDist = d; camp = &c; }
    }
    if (!camp || campDist <= 25.0f)
        return false;   // at the camp: the engage rule and the wander do the rest

    uint32 const now = s.published_at_ms();
    if (s.is_moving() || emit.move_to(camp->x, camp->y, camp->z) || emit.move_already_emitted(camp->x, camp->y, camp->z)
        || States::ChunkedWalkToward(s, ai, emit, camp->x, camp->y, camp->z, "idle:scourge_invasion", now))
    {
        ai.set_last_rule_fired("idle:scourge_invasion");
        return true;
    }
    return false;
}

// ---------- idle:campfire ----------
// Now and then a bot that stands still outdoors lights a Basic Campfire, the way players do on live Forever. 45 live captures
// (1-9 Dec 2026, 66.7 hours) hold 196 campfires that players lit: all the camping Basic Campfire (spell 1307227, object 529161),
// none of the old Cooking one (818). A quarter were in Stormwind and Orgrimmar (most by the Stormwind gate, Valley of Heroes), most
// of the rest by a town's inn (Goldshire, Brill, the Crossroads, Refuge Pointe, Freewind Post) or by the road; lit by players of
// level 6 to 60 (two thirds 30+), a fire burns 15 minutes, nobody lit a second one while in sight, and none were indoors. That is
// about one fire per player per ten hours, so a bot takes part rarely, in a town or a capital twice as often as in the field, and
// never lights one where a fire (or any other spell focus) already stands.
constexpr uint32 kSpellCampfireLive = 1307227;   // Basic Campfire (camping, Tier 1): object 529161, 15 minutes
constexpr uint32 kSpellCampfireOld = 818;        // Basic Campfire (Cooking), for data without the camping spell
constexpr uint32 kCampfireWindowMs = 30u * 60u * 1000u;
constexpr uint32 kCampfirePctTown = 4u;          // of the standing bots in a town or capital, per half hour
constexpr uint32 kCampfirePctField = 2u;         // of the standing bots in the open, per half hour
constexpr uint32 kCampfireBotGapMs = 4u * 60u * 60u * 1000u;   // one bot lights at most one fire in four hours
constexpr float kCampfireClearYards = 12.0f;     // no fire (or forge, or other spell focus) this close

static uint32 CampfireSpell()
{
    static uint32 const id = sSpellMgr->GetSpellInfo(kSpellCampfireLive, DIFFICULTY_NONE) ? kSpellCampfireLive
                           : sSpellMgr->GetSpellInfo(kSpellCampfireOld, DIFFICULTY_NONE) ? kSpellCampfireOld : 0u;
    return id;
}

static std::mutex s_campfire_mx;
static std::unordered_map<uint64, uint32> s_campfire_last_ms;   // bot -> when it last lit one

bool CampfireGate(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, uint32)
{
    if (!TownLifeEnabled() || !CampfireSpell()) return false;
    if (!s.is_alive() || s.in_combat() || s.is_casting() || s.has_owner_character() || s.in_group() || s.is_moving()) return false;
    if (s.is_in_instance() || s.is_in_dungeon() || s.in_battleground() || s.raw().movement.is_mounted || s.is_swimming()) return false;
    if (s.is_indoors() || s.enemies_within(40.0f) > 0) return false;
    uint32 const now = s.published_at_ms();
    if (ai.last_moving_ms() == 0 || now - ai.last_moving_ms() < 30u * 1000u) return false;   // has stood still a while
    if (ai.last_town_show_ms() && now - ai.last_town_show_ms() < 20u * 60u * 1000u) return false;
    // A town (an inn's rested area) or a capital, or a levelling zone; not an arena, a battleground's map or a sanctuary of its own.
    bool const town = s.raw().identity.in_rest_area || ::Playerbot::V2::World::IsVanillaCapitalZone(s.zone_id());
    uint8 lo = 0, hi = 0;
    if (!town && !::Playerbot::V2::World::VanillaZoneLevelRange(s.zone_id(), lo, hi)) return false;
    if (!V2::TownLife::TakesPart(s.bot_id(), 4u, now, town ? kCampfirePctTown : kCampfirePctField, kCampfireWindowMs)) return false;
    {
        std::lock_guard<std::mutex> lock(s_campfire_mx);
        auto const it = s_campfire_last_ms.find(s.bot_id());
        if (it != s_campfire_last_ms.end() && now - it->second < kCampfireBotGapMs) return false;
    }
    float bx, by, bz;
    s.position(bx, by, bz);
    for (auto const& o : s.nearby_objects())
        if (o.go_type == GAMEOBJECT_TYPE_SPELL_FOCUS && std::hypot(o.x - bx, o.y - by) < kCampfireClearYards && std::fabs(o.z - bz) < 6.0f)
            return false;
    return true;
}

bool CampfireFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, BotIntentEmitter& emit, uint32)
{
    uint32 const now = s.published_at_ms();
    ai.set_last_town_show_ms(now);
    {
        std::lock_guard<std::mutex> lock(s_campfire_mx);
        s_campfire_last_ms[s.bot_id()] = now ? now : 1u;
    }
    uint32 const spell = CampfireSpell();
    // Bots made before the camping spell came in (or by SetSkill alone) lack it: they learn it here, as a player does from the
    // Cooking trainer, and a reagent the spell asks for is put in the bags first (the bot's fire is a show, not a craft).
    auto const& known = s.raw().spellbook.known_spells;
    if (!std::binary_search(known.begin(), known.end(), spell))
        emit.learn_spell(spell);
    if (SpellInfo const* info = sSpellMgr->GetSpellInfo(spell, DIFFICULTY_NONE))
        for (size_t i = 0; i < info->Reagent.size(); ++i)
            if (info->Reagent[i] > 0 && info->ReagentCount[i] > 0)
                emit.give_item(uint32(info->Reagent[i]), uint16(info->ReagentCount[i]));
    emit.cast(spell);
    V2::TownLife::Counters().campfires.fetch_add(1, std::memory_order_relaxed);
    float bx, by, bz;
    s.position(bx, by, bz);
    TC_LOG_INFO("playerbot.v2", "[campfire] {} L{} lights a Basic Campfire ({}) in zone {} area {} ({:.0f},{:.0f}){}", s.raw().identity.name,
                uint32(s.level()), spell, s.zone_id(), s.raw().area.area_id, bx, by, s.raw().identity.in_rest_area ? ", rested area" : "");
    ai.set_last_rule_fired("idle:campfire");
    return true;
}

// ---------- idle:kind_buff / idle:kind_heal / idle:kind_help / idle:kind_rez ----------
// Small kindnesses of a world bot for a real player it passes (Playerbot.World.Kindness, Fleet/StrangerBoard.h): a priest's
// Fortitude, a mage's Intellect or a druid's Mark on a player who lacks it, a heal from a priest, druid, paladin or shaman for a hurt
// player, a hand against the mob of a player losing the fight, a resurrection for a player lying dead (not released) next to it. Each is rare: one per player per kind per cooldown, whoever
// gives it, and the bot's own rule interval on top.
constexpr float kKindBuffRange = 28.0f;
constexpr float kKindHelpRange = 35.0f;
constexpr float kKindRezRange  = 28.0f;
constexpr float kKindHealRange = 35.0f;   // heals reach 40: slack for the board's one-second cadence
constexpr int32 kKindHealManaPct = 40;
constexpr uint32 kKindRezCooldownMs  = 120000u;

bool KindFree(BotSnapshotView const& s)
{
    if (!Services::Config().kindness_enable() || !s.is_free_world_bot()) return false;
    if (!s.is_alive() || s.is_ghost() || s.is_casting() || s.raw().movement.is_mounted) return false;
    if (s.is_in_instance() || s.in_battleground()) return false;
    return true;
}

uint32 KindRezSpell(uint8 cls)
{
    switch (cls)
    {
        case CLASS_PRIEST:  return 2006;   // Resurrection
        case CLASS_PALADIN: return 7328;   // Redemption
        case CLASS_SHAMAN:  return 2008;   // Ancestral Spirit
        default:            return 0;
    }
}

V2::Strangers::Stranger const* KindBuffTarget(BotSnapshotView const& s, std::vector<V2::Strangers::Stranger> const& list, uint32& spell)
{
    float bx, by, bz; s.position(bx, by, bz);
    // The buff the bot has to give, for a player who holds none of the bots' buffs (the pick then skips the ones he holds).
    uint8 bit = 0;
    spell = Classic::PickStrangerBuff(s, 0, true, bit);
    if (!spell) return nullptr;
    V2::Strangers::Stranger const* t = V2::Strangers::PickBuffTarget(list, s.map_id(), s.is_alliance(), s.group_guid().GetCounter(), bx, by, kKindBuffRange, bit);
    if (!t) return nullptr;
    spell = Classic::PickStrangerBuff(s, t->buffs, t->has_mana, bit);
    return spell ? t : nullptr;
}

bool KindBuffGate(BotSnapshotView const& s, BotAI&, GroupSnapshotView const&, uint32)
{
    if (!KindFree(s) || s.in_combat() || s.power_pct(POWER_MANA) < 40) return false;
    auto const list = V2::Strangers::Board::Get().Current();
    uint32 spell = 0;
    return list && !list->empty() && KindBuffTarget(s, *list, spell);
}

bool KindBuffFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, BotIntentEmitter& emit, uint32)
{
    auto const list = V2::Strangers::Board::Get().Current();
    uint32 spell = 0;
    V2::Strangers::Stranger const* t = list ? KindBuffTarget(s, *list, spell) : nullptr;
    if (!t) return false;
    auto& board = V2::Strangers::Board::Get();
    if (!board.cooldowns.Take(t->guid, V2::Strangers::Kind::Buff, s.published_at_ms(), Services::Config().kindness_buff_cd_ms()))
    {
        board.cooldown_skips.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    ObjectGuid const target = ObjectGuid::Create<HighGuid::Player>(t->guid);
    emit.face_target(target);
    if (!emit.cast(spell, target))
    {
        board.cast_fails.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    board.buffs.fetch_add(1, std::memory_order_relaxed);
    TC_LOG_INFO("playerbot.v2", "[kindness] {} buffs a passing player (guid {}) with {}", s.name(), t->guid, spell);
    ai.set_last_rule_fired("idle:kind_buff");
    return true;
}

// The heal a passing healer-class bot gives (the out-of-combat top-up heal of its class, Combat/Apl/ApClassicHeal.h), 0 = none:
// not a healer class, in a druid form, short of mana or the spell not ready.
uint32 KindHealSpell(BotSnapshotView const& s)
{
    if (!Classic::IsSingleSpecClass(s.cls()) || s.power_pct(POWER_MANA) < kKindHealManaPct) return 0;
    if (s.cls() == CLASS_DRUID)
        for (uint32 form : { 768u, 5487u, 9634u, 783u, 1066u, 24858u })   // Cat, Bear, Dire Bear, Travel, Aquatic, Moonkin
            if (s.has_aura(form)) return 0;
    uint32 const spell = Combat::ClassicHeal::OocHealSpell(s);
    return spell && s.is_ready(spell) ? spell : 0;
}

V2::Strangers::Stranger const* KindHealTarget(BotSnapshotView const& s, std::vector<V2::Strangers::Stranger> const& list)
{
    uint32 const pct = Services::Config().kindness_heal_hp_pct();
    if (!pct) return nullptr;
    float bx, by, bz; s.position(bx, by, bz);
    return V2::Strangers::PickHealTarget(list, s.map_id(), s.is_alliance(), s.group_guid().GetCounter(), bx, by, kKindHealRange,
                                         uint8(pct), s.is_pvp());
}

bool KindHealGate(BotSnapshotView const& s, BotAI&, GroupSnapshotView const&, uint32)
{
    if (!KindFree(s) || s.in_combat() || !KindHealSpell(s)) return false;
    auto const list = V2::Strangers::Board::Get().Current();
    return list && !list->empty() && KindHealTarget(s, *list);
}

bool KindHealFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, BotIntentEmitter& emit, uint32)
{
    uint32 const spell = KindHealSpell(s);
    auto const list = V2::Strangers::Board::Get().Current();
    V2::Strangers::Stranger const* t = spell && list ? KindHealTarget(s, *list) : nullptr;
    if (!t) return false;
    // The rank for what he is missing, one the bot can pay (a stranger at 55% gets a small heal, not the top rank).
    float const missing = float(t->max_hp > t->hp ? t->max_hp - t->hp : 0u);
    uint32 const rank = Combat::ClassicHeal::AffordableRank(s, spell, Combat::ClassicHeal::PlanRank(s, spell, missing, true).rank);
    if (!rank) return false;
    auto& board = V2::Strangers::Board::Get();
    if (!board.cooldowns.Take(t->guid, V2::Strangers::Kind::Heal, s.published_at_ms(), Services::Config().kindness_heal_cd_ms()))
    {
        board.cooldown_skips.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    ObjectGuid const target = ObjectGuid::Create<HighGuid::Player>(t->guid);
    // A heal with a cast time is refused while the bot walks: it stops for it, as a player would, and walks on after.
    if (s.is_moving())
        emit.stop_movement(true);
    emit.face_target(target);
    if (!emit.cast_rank(rank, target))
    {
        board.cast_fails.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    if (urand(0, 3) == 0)
    {
        // Migration 0067: the text table's say_kindness_heal key first; the builtin pool otherwise.
        std::string line = BotTextMgr::instance().Get("say_kindness_heal");
        if (line.empty())
        {
            static constexpr char const* kLines[] = { "there you go", "patched you up", "heal inc", "careful out there", "you looked like you needed that" };
            line = kLines[urand(0, uint32(std::size(kLines)) - 1)];
        }
        emit.say_world(std::move(line));
    }
    board.heals.fetch_add(1, std::memory_order_relaxed);
    TC_LOG_INFO("playerbot.v2", "[kindness] {} heals a passing player (guid {}) at {}% with {}", s.name(), t->guid, t->hp_pct, rank);
    ai.set_last_rule_fired("idle:kind_heal");
    return true;
}

bool KindHelpGate(BotSnapshotView const& s, BotAI&, GroupSnapshotView const&, uint32)
{
    if (!KindFree(s) || s.in_combat() || s.hp_pct() < 60) return false;
    if (Services::Config().kindness_help_hp_pct() == 0) return false;   // HelpHpPct = 0: no help
    auto const list = V2::Strangers::Board::Get().Current();
    if (!list || list->empty()) return false;
    float bx, by, bz; s.position(bx, by, bz);
    return V2::Strangers::PickHelpTarget(*list, s.map_id(), s.is_alliance(), s.group_guid().GetCounter(), bx, by, kKindHelpRange,
                                         uint8(Services::Config().kindness_help_hp_pct()), uint8(s.level()), 3) != nullptr;
}

bool KindHelpFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, BotIntentEmitter& emit, uint32)
{
    auto const list = V2::Strangers::Board::Get().Current();
    if (!list) return false;
    float bx, by, bz; s.position(bx, by, bz);
    V2::Strangers::Stranger const* t = V2::Strangers::PickHelpTarget(*list, s.map_id(), s.is_alliance(), s.group_guid().GetCounter(), bx, by,
        kKindHelpRange, uint8(Services::Config().kindness_help_hp_pct()), uint8(s.level()), 3);
    if (!t) return false;
    // The mob on him, as the bot sees it.
    ObjectGuid const player = ObjectGuid::Create<HighGuid::Player>(t->guid);
    NearbyUnit const* mob = nullptr;
    for (auto const& u : s.nearby_enemies())
        if (u.guid.IsCreature() && u.victim == player && u.hp > 0 && !u.untargetable) { mob = &u; break; }
    if (!mob) return false;
    auto& board = V2::Strangers::Board::Get();
    if (!board.cooldowns.Take(t->guid, V2::Strangers::Kind::Help, s.published_at_ms(), Services::Config().kindness_help_cd_ms())) return false;
    if (!emit.start_attack(mob->guid)) return false;
    board.helps.fetch_add(1, std::memory_order_relaxed);
    TC_LOG_INFO("playerbot.v2", "[kindness] {} helps a player (guid {}) at {}% against {}", s.name(), t->guid, t->hp_pct, mob->entry);
    ai.set_last_rule_fired("idle:kind_help");
    return true;
}

bool KindRezGate(BotSnapshotView const& s, BotAI&, GroupSnapshotView const&, uint32)
{
    if (!KindFree(s) || s.in_combat()) return false;
    uint32 const rez = KindRezSpell(s.cls());
    if (!rez || !s.knows_spell(rez) || !s.is_ready(rez) || s.power_pct(POWER_MANA) < 30) return false;
    auto const list = V2::Strangers::Board::Get().Current();
    if (!list || list->empty()) return false;
    float bx, by, bz; s.position(bx, by, bz);
    return V2::Strangers::PickRezTarget(*list, s.map_id(), s.is_alliance(), s.group_guid().GetCounter(), bx, by, kKindRezRange) != nullptr;
}

bool KindRezFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, BotIntentEmitter& emit, uint32)
{
    auto const list = V2::Strangers::Board::Get().Current();
    if (!list) return false;
    float bx, by, bz; s.position(bx, by, bz);
    V2::Strangers::Stranger const* t = V2::Strangers::PickRezTarget(*list, s.map_id(), s.is_alliance(), s.group_guid().GetCounter(), bx, by, kKindRezRange);
    if (!t) return false;
    auto& board = V2::Strangers::Board::Get();
    if (!board.cooldowns.Take(t->guid, V2::Strangers::Kind::Rez, s.published_at_ms(), kKindRezCooldownMs)) return false;
    ObjectGuid const target = ObjectGuid::Create<HighGuid::Player>(t->guid);
    emit.face_target(target);
    if (!emit.cast(KindRezSpell(s.cls()), target)) return false;
    // Migration 0067: the text table's say_kindness_rez key first; the builtin pool otherwise.
    std::string rez_line = BotTextMgr::instance().Get("say_kindness_rez");
    if (rez_line.empty())
    {
        static constexpr char const* kLines[] = { "rez inc", "hold on, rezzing you", "got you", "rez coming", "don't release, rezzing" };
        rez_line = kLines[urand(0, uint32(std::size(kLines)) - 1)];
    }
    emit.say_world(std::move(rez_line));
    board.rezzes.fetch_add(1, std::memory_order_relaxed);
    TC_LOG_INFO("playerbot.v2", "[kindness] {} resurrects a player (guid {})", s.name(), t->guid);
    ai.set_last_rule_fired("idle:kind_rez");
    return true;
}

// ---------- idle:party_assist / idle:party_follow ----------
// Small parties of world bots (Playerbot.World.Parties, Fleet/BotParties.h): a member joins the fight of a mate within 45 yd, and a
// follower more than 15 yd behind its leader catches up to its place beside it. The leader pulls and picks the grind spot (the
// follower's grind_roam and engage stand down, State_Idle.cpp engage_nearby_mob).
constexpr float kPartyAssistRange = 45.0f;
constexpr float kPartyKeepUp = 15.0f;

bool PartyFree(BotSnapshotView const& s)
{
    if (!s.is_alive() || s.is_ghost() || s.is_casting() || s.in_combat() || s.raw().movement.is_mounted) return false;
    return !s.is_in_instance() && !s.in_battleground();
}

NearbyUnit const* PartyAssistTarget(BotSnapshotView const& s, V2::Parties::Link const& l)
{
    float bx, by, bz; s.position(bx, by, bz);
    for (V2::Parties::Mate const& m : l.mates)
    {
        if (!m.in_combat || !m.target || std::hypot(m.x - bx, m.y - by) > kPartyAssistRange) continue;
        for (auto const& u : s.nearby_enemies())
            if (u.guid.IsCreature() && u.guid.GetCounter() == m.target && u.hp > 0 && !u.untargetable && !u.is_pacified)
                return &u;
    }
    return nullptr;
}

bool PartyAssistGate(BotSnapshotView const& s, BotAI&, GroupSnapshotView const&, uint32)
{
    if (!PartyFree(s) || s.hp_pct() < 40) return false;
    std::shared_ptr<std::unordered_map<uint64, V2::Parties::Link> const> keep;
    V2::Parties::Link const* l = V2::Parties::LinkOf(s, keep);
    return l && PartyAssistTarget(s, *l);
}

bool PartyAssistFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, BotIntentEmitter& emit, uint32)
{
    std::shared_ptr<std::unordered_map<uint64, V2::Parties::Link> const> keep;
    V2::Parties::Link const* l = V2::Parties::LinkOf(s, keep);
    NearbyUnit const* mob = l ? PartyAssistTarget(s, *l) : nullptr;
    if (!mob || !emit.start_attack(mob->guid)) return false;
    V2::Parties::Board::Get().assists.fetch_add(1, std::memory_order_relaxed);
    ai.set_last_rule_fired("idle:party_assist");
    return true;
}

V2::Parties::Mate const* PartyLeader(V2::Parties::Link const& l)
{
    for (V2::Parties::Mate const& m : l.mates)
        if (m.guid == l.leader) return &m;
    return nullptr;
}

bool PartyFollowGate(BotSnapshotView const& s, BotAI&, GroupSnapshotView const&, uint32)
{
    if (!PartyFree(s)) return false;
    std::shared_ptr<std::unordered_map<uint64, V2::Parties::Link> const> keep;
    V2::Parties::Link const* l = V2::Parties::LinkOf(s, keep);
    if (!l || l->slot == 0) return false;
    V2::Parties::Mate const* lead = PartyLeader(*l);
    float bx, by, bz; s.position(bx, by, bz);
    return lead && std::hypot(lead->x - bx, lead->y - by) > kPartyKeepUp;
}

bool PartyFollowFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, BotIntentEmitter& emit, uint32)
{
    std::shared_ptr<std::unordered_map<uint64, V2::Parties::Link> const> keep;
    V2::Parties::Link const* l = V2::Parties::LinkOf(s, keep);
    V2::Parties::Mate const* lead = l ? PartyLeader(*l) : nullptr;
    if (!lead) return false;
    // Its place beside the leader: 4 yd off, the first follower on one side, the second on the other.
    float const a = l->slot == 1 ? 2.4f : -2.4f;
    float const tx = lead->x + 4.0f * std::cos(a), ty = lead->y + 4.0f * std::sin(a), tz = lead->z;
    uint32 const now = s.published_at_ms();
    if (emit.move_to(tx, ty, tz) || emit.move_already_emitted(tx, ty, tz)
        || States::ChunkedWalkToward(s, ai, emit, tx, ty, tz, "idle:party_follow", now))
    {
        V2::Parties::Board::Get().catchups.fetch_add(1, std::memory_order_relaxed);
        ai.set_last_rule_fired("idle:party_follow");
        return true;
    }
    return false;
}

} // anonymous namespace

void RegisterAmbientRules(IdleRuleRegistry& r)
{
    {
        IdleRule rule;
        rule.name     = "idle:party_assist";
        rule.priority = 138;   // under the kindnesses (141-143)
        rule.gate     = &PartyAssistGate;
        rule.fire     = &PartyAssistFire;
        rule.min_interval_ms = 1000;
        r.register_rule(std::move(rule));
    }
    {
        IdleRule rule;
        rule.name     = "idle:party_follow";
        rule.priority = 56;    // just above grind_roam (55), so a follower keeps up instead of picking its own spot
        rule.gate     = &PartyFollowGate;
        rule.fire     = &PartyFollowFire;
        rule.min_interval_ms = 1500;
        r.register_rule(std::move(rule));
    }
    {
        IdleRule rule;
        rule.name     = "idle:kind_rez";
        rule.priority = 143;   // above the town shows (inn rest, mailbox, duels: up to 140), below survival and upkeep
        rule.gate     = &KindRezGate;
        rule.fire     = &KindRezFire;
        rule.min_interval_ms = 5000;
        r.register_rule(std::move(rule));
    }
    {
        IdleRule rule;
        rule.name     = "idle:kind_heal";
        // Above the hand against his mob (142): a healer passing a player losing a fight heals him rather than hitting the mob.
        // Looked at every 2 s so a healer walking by (in reach for a few seconds) notices; the per-player cooldown keeps it rare.
        rule.priority = 144;
        rule.gate     = &KindHealGate;
        rule.fire     = &KindHealFire;
        rule.min_interval_ms = 2000;
        r.register_rule(std::move(rule));
    }
    {
        IdleRule rule;
        rule.name     = "idle:kind_help";
        rule.priority = 142;
        rule.gate     = &KindHelpGate;
        rule.fire     = &KindHelpFire;
        rule.min_interval_ms = 3000;
        r.register_rule(std::move(rule));
    }
    {
        IdleRule rule;
        rule.name     = "idle:kind_buff";
        // Above the town errands (133) and the town shows (inn rest 139, mailbox 138, gate duels 140): a capital resident is nearly
        // always on one of them and would never stop for a passing player. Looked at every 5 s, so a bot walking past a player
        // (in range for a few seconds) has a fair chance to see him; the per-player cooldown keeps it rare.
        rule.priority = 141;
        rule.gate     = &KindBuffGate;
        rule.fire     = &KindBuffFire;
        rule.min_interval_ms = 5000;
        r.register_rule(std::move(rule));
    }
    {
        IdleRule rule;
        rule.name     = "idle:leave_water";
        rule.priority = 888;   // just under the survival hazards, above everything a bot does for its own sake
        rule.gate     = &LeaveWaterGate;
        rule.fire     = &LeaveWaterFire;
        rule.min_interval_ms = 1000;
        r.register_rule(std::move(rule));
    }
    {
        // 709: above the quest funnel (698-730 band's lower part) and the assists; below survival hazards.
        IdleRule rule;
        rule.name     = "idle:leave_death_hotspot";
        rule.priority = 709;
        rule.gate     = &LeaveHotspotGate;
        rule.fire     = &LeaveHotspotFire;
        rule.min_interval_ms = 1000;
        r.register_rule(std::move(rule));
    }
    {
        // 706: just above assist_friend_pvp (705). PvE assist isn't
        // a higher emergency than PvP defense, but the cheaper gate
        // (no per-enemy player check) firing first avoids redundant
        // work when both want to run. Both still in survival band.
        IdleRule rule;
        rule.name     = "idle:assist_group_pve";
        rule.priority = 706;
        rule.gate     = &AssistGroupPveGate;
        rule.fire     = &AssistGroupPveFire;
        r.register_rule(std::move(rule));
    }
    {
        IdleRule rule;
        rule.name     = "idle:assist_friend_pvp";
        // Survival-tier priority (705). Was 215 — below mail/vendor/
        // gossip — which meant a bot whose groupmate was being killed
        // by an enemy player would run to the vendor / type "ding!" /
        // mail-thank first. World-PvP defense is an emergency, not
        // flavor. Sits just below the 880-900 survival hazards and
        // BG/dungeon dispatch (720/718) but above all utility/social.
        rule.priority = 705;
        rule.gate     = &AssistFriendPvpGate;
        rule.fire     = &AssistFriendPvpFire;
        r.register_rule(std::move(rule));
    }
    {
        IdleRule rule;
        rule.name     = "idle:world_pvp_ambush";
        // Just under the PvP defence of a friend (705): helping comes first, then the hunt. A roll per enemy per RollMinutes, so a
        // look every second is enough.
        rule.priority = 704;
        rule.min_interval_ms = 1000;
        rule.gate     = &WorldPvpAmbushGate;
        rule.fire     = &WorldPvpAmbushFire;
        r.register_rule(std::move(rule));
    }
    {
        IdleRule rule;
        rule.name     = "idle:world_pvp_flag";
        rule.priority = 140;
        rule.min_interval_ms = 30000;
        rule.gate     = &WorldPvpFlagGate;
        rule.fire     = &WorldPvpFlagFire;
        r.register_rule(std::move(rule));
    }
    {
        IdleRule rule;
        rule.name     = "idle:pvp_help_callout";
        rule.priority = 703;        // paired emergency with assist_friend
        rule.gate     = &PvpHelpCalloutGate;
        rule.fire     = &PvpHelpCalloutFire;
        r.register_rule(std::move(rule));
    }
    {
        IdleRule rule;
        rule.name     = "idle:yell_lfg";
        rule.priority = 100;
        rule.gate     = &YellLfgGate;
        rule.fire     = &YellLfgFire;
        // Yell-LFG has an internal 45min throttle; coarse 30s skip
        // saves the per-tick gate eval (rest_bonus_xp + in_group +
        // verbosity reads) for 149/150 ticks.
        rule.min_interval_ms = 30000;
        r.register_rule(std::move(rule));
    }
    {
        IdleRule rule;
        rule.name     = "idle:ambient_emote";
        rule.priority = 80;   // ambient flavor, lowest priority
        rule.gate     = &AmbientEmoteGate;
        rule.fire     = &AmbientEmoteFire;
        // Internal 5min throttle on emote cadence; 10s coarse skip.
        rule.min_interval_ms = 10000;
        r.register_rule(std::move(rule));
    }
    {
        // Look-around — face a random nearby NPC every 30s. Pure
        // cosmetic; pure side-effect (returns true but no movement).
        // Priority 70 (below ambient_emote 80) so emote wins when
        // both are ready. Throttle 30s.
        IdleRule rule;
        rule.name     = "idle:look_at_npc";
        rule.priority = 70;
        rule.gate     = &LookAroundGate;
        rule.fire     = &LookAroundFire;
        rule.min_interval_ms = 30000;
        r.register_rule(std::move(rule));
    }
    {
        // Playerbot.World.LiveIdle sit / lie roll: above the town errands (139-140), rpg visits (110-135) and the kindness rules
        // (141-144), below upkeep, quests and travel; it fires once per standstill at most, so it never holds the tick.
        IdleRule rule;
        rule.name     = "idle:live_sit";
        rule.priority = 145;
        rule.gate     = &LiveSitGate;
        rule.fire     = &LiveSitFire;
        r.register_rule(std::move(rule));
    }
    {
        // Playerbot.World.LiveIdle craft run in a capital: just above idle:live_sit, so a run comes before sitting down, and above the town
        // errands so a lingering bot is not walked off mid-run.
        IdleRule rule;
        rule.name     = "idle:live_craft";
        rule.priority = 146;
        rule.gate     = &LiveCraftGate;
        rule.fire     = &LiveCraftFire;
        r.register_rule(std::move(rule));
    }
    {
        // Priority 90 — above ambient_emote (80) so the sit emit fires
        // BEFORE the emote (matches legacy inline order). Fire returns
        // false so subsequent rules still run.
        IdleRule rule;
        rule.name     = "idle:ambient_sit";
        rule.priority = 90;
        rule.gate     = &AmbientSitGate;
        rule.fire     = &AmbientSitFire;
        r.register_rule(std::move(rule));
    }
    {
        // I-P3h: greet a nearby non-grouped real player. Priority 75 sits
        // between look_at_npc (70) and ambient_emote (80): reacting to a
        // passer-by matters more than idly facing an NPC but less than the
        // self-directed emote cadence. Coarse 30s skip; the heavy lifting
        // is the per-target 10-min GreetPlayer lockout inside the fire.
        IdleRule rule;
        rule.name     = "idle:react_to_passerby";
        rule.priority = 75;
        rule.gate     = &ReactToPasserbyGate;
        rule.fire     = &ReactToPasserbyFire;
        rule.min_interval_ms = 30000;
        r.register_rule(std::move(rule));
    }
    {
        // Fidget (Playerbot.Behavior.Fidget): below every other ambient rule (60), stateless
        // per-bot random cadence; see FidgetGate.
        IdleRule rule;
        rule.name     = "idle:fidget";
        rule.priority = 60;
        rule.gate     = &FidgetGate;
        rule.fire     = &FidgetFire;
        rule.min_interval_ms = 20000;
        r.register_rule(std::move(rule));
    }
    {
        // I-P3e: sustained state emote (dance/sleep) when settled in a hub.
        // Lowest priority (65) — pure ambient flavor, below look_at_npc.
        // Internal ~8min throttle; coarse 60s skip.
        IdleRule rule;
        rule.name     = "idle:ambient_state_emote";
        rule.priority = 65;
        rule.gate     = &AmbientStateEmoteGate;
        rule.fire     = &AmbientStateEmoteFire;
        rule.min_interval_ms = 60000;
        r.register_rule(std::move(rule));
    }
    {
        // Town life (Bot/TownLife.h): just above the rpg errands (110-135), so a bot whose turn it is does the show instead of strolling, and
        // below upkeep, quests and travel. Each takes part only for a share of the bots.
        IdleRule rule;
        rule.name     = "idle:inn_rest";
        rule.priority = 139;
        rule.gate     = &InnRestGate;
        rule.fire     = &InnRestFire;
        r.register_rule(std::move(rule));
    }
    {
        IdleRule rule;
        rule.name     = "idle:mailbox";
        rule.priority = 138;
        rule.gate     = &MailboxGate;
        rule.fire     = &MailboxFire;
        r.register_rule(std::move(rule));
    }
    {
        // Below the shows (136-140) and the AH trip (135), above the city trip (130), the rpg visits (110) and the wander (autoact, 50): a
        // capital resident with nothing else to do runs its errands.
        IdleRule rule;
        rule.name     = "idle:town_errand";
        rule.priority = 133;
        rule.gate     = &TownErrandGate;
        rule.fire     = &TownErrandFire;
        r.register_rule(std::move(rule));
    }
    {
        IdleRule rule;
        rule.name     = "idle:town_duel";
        rule.priority = 137;
        rule.gate     = &TownDuelGate;
        rule.fire     = &TownDuelFire;
        r.register_rule(std::move(rule));
    }
    {
        IdleRule rule;
        rule.name     = "idle:gate_duel";
        rule.priority = 140;   // above the other town shows: the driver chose this bot and spot
        rule.gate     = &GateDuelGate;
        rule.fire     = &GateDuelFire;
        r.register_rule(std::move(rule));
    }
    {
        IdleRule rule;
        rule.name     = "idle:gathering";
        rule.priority = 139;   // just under the gate duels (140): the driver chose this bot and seat
        rule.gate     = &GatheringGate;
        rule.fire     = &GatheringFire;
        r.register_rule(std::move(rule));
    }
    {
        IdleRule rule;
        rule.name     = "idle:grind_roam";
        rule.priority = 55;    // just above the autoact cascade (50), which fights what is in reach and wanders
        rule.gate     = &GrindRoamGate;
        rule.fire     = &GrindRoamFire;
        r.register_rule(std::move(rule));
    }
    {
        IdleRule rule;
        rule.name     = "idle:scourge_invasion";
        rule.priority = 57;    // above grind_roam (55) and party_follow's 56: a zone under attack is where a free bot goes
        rule.gate     = &ScourgeInvasionGate;
        rule.fire     = &ScourgeInvasionFire;
        r.register_rule(std::move(rule));
    }
    {
        IdleRule rule;
        rule.name     = "idle:gate_challenge";
        rule.priority = 134;
        rule.gate     = &GateChallengeGate;
        rule.fire     = &GateChallengeFire;
        r.register_rule(std::move(rule));
    }
    {
        // Fishing above the town errands (133) and the gate shows (134), under the campfire (136): a bot at the water with a free
        // afternoon fishes instead of running on, and the session holds once it started.
        IdleRule rule;
        rule.name     = "idle:fishing";
        rule.priority = 135;
        rule.gate     = &FishingGate;
        rule.fire     = &FishingFire;
        r.register_rule(std::move(rule));
    }
    {
        // The walk to the water under the town errands (133): a capital resident keeps its errands; out in the world a free bot that
        // likes fishing goes to the nearest fishing water, where idle:fishing takes over.
        IdleRule rule;
        rule.name     = "idle:fishing_walk";
        rule.priority = 132;
        rule.gate     = &FishingWalkGate;
        rule.fire     = &FishingWalkFire;
        r.register_rule(std::move(rule));
    }
    {
        // Playerbot.World.LiveIdle capital fishing trip: above the town errands (133-140) and the live sit (145), under the craft run (146).
        IdleRule rule;
        rule.name     = "idle:live_fish_walk";
        rule.priority = 144;
        rule.gate     = &LiveFishWalkGate;
        rule.fire     = &LiveFishWalkFire;
        r.register_rule(std::move(rule));
    }
    {
        // A bot that likes fishing and has no pole buys one first (the walk above needs a pole, so the two never compete).
        IdleRule rule;
        rule.name     = "idle:fishing_buy_pole";
        rule.priority = 131;
        rule.gate     = &FishingBuyPoleGate;
        rule.fire     = &FishingBuyPoleFire;
        r.register_rule(std::move(rule));
    }
    {
        IdleRule rule;
        rule.name     = "idle:campfire";
        rule.priority = 136;
        rule.gate     = &CampfireGate;
        rule.fire     = &CampfireFire;
        r.register_rule(std::move(rule));
    }
}

} // namespace Playerbot
