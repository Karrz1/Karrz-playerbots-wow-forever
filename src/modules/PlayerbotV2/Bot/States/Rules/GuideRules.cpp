// GuideRules - idle:guide_follow (Scoon's Polestar patch). Drives a character with a Polestar guide on (Bot/Guide) to the
// current goal of its leveling guide: walks to the quest giver / ender / trainer / flight master / spot, takes and hands
// in the guide's quests, learns from the trainer, picks up flight paths, binds the hearthstone and takes the guide's
// flights. Kill / collect / use goals are walked to; the native quest and combat rules do the work there (the objective
// picker prefers the guide's quests, and the offer scan only shows the guide's quests).
//
// Priority 699: below quest_accept (701) / quest_turnin (702), which grab an in-range offer or turn-in first, and above
// pursue_quest_goal (698), so the guide decides where the character goes next.

#include "Bot/IdleRule.h"
#include "Group/GroupSnapshot.h"
#include "Bot/BotAI.h"
#include "Bot/BotSnapshotView.h"
#include "Bot/BotIntentEmitter.h"
#include "Bot/ClassicUpkeep.h"
#include "Bot/Guide/GuideFollower.h"
#include "Bot/Guide/GuideView.h"
#include "Bot/BotSnapshot.h"
#include "Bot/States/MaintainHelpers.h"
#include "Travel/RegionMapper.h"
#include "UnitDefines.h"
#include "Log.h"
#include "Services.h"
#include "Bot/BotRegistry.h"
#include <cmath>
#include <limits>
#include <mutex>
#include <unordered_map>

namespace Playerbot {

namespace {

constexpr float kUseRange = 4.5f;    // accept / turn in / train / bind / flight master: emit inside this

struct Found { bool ok = false; ObjectGuid guid; float x = 0.f, y = 0.f, z = 0.f; };

Found FindNpc(BotSnapshotView const& s, uint32 entry)
{
    Found f;
    if (!entry) return f;
    float bx, by, bz; s.position(bx, by, bz);
    float best = std::numeric_limits<float>::max();
    for (auto const& u : s.raw().combat.nearby_friends)
    {
        if (u.entry != entry) continue;
        float const d = (u.x - bx) * (u.x - bx) + (u.y - by) * (u.y - by);
        if (d < best) { best = d; f.ok = true; f.guid = u.guid; f.x = u.x; f.y = u.y; f.z = u.z; }
    }
    return f;
}

Found FindObject(BotSnapshotView const& s, uint32 entry)
{
    Found f;
    if (!entry) return f;
    float bx, by, bz; s.position(bx, by, bz);
    float best = std::numeric_limits<float>::max();
    for (auto const& o : s.raw().world_objects.nearby_objects)
    {
        if (o.entry != entry) continue;
        float const d = (o.x - bx) * (o.x - bx) + (o.y - by) * (o.y - by);
        if (d < best) { best = d; f.ok = true; f.guid = o.guid; f.x = o.x; f.y = o.y; f.z = o.z; }
    }
    return f;
}

float Dist2d(BotSnapshotView const& s, float x, float y)
{
    float bx, by, bz; s.position(bx, by, bz);
    return std::sqrt((x - bx) * (x - bx) + (y - by) * (y - by));
}

// Walk toward a point: the travel graph for another map / landmass or a long trip (flights, boats, trams), the chunked
// walk for a same-map trip, a plain path for the last leg.
bool WalkTo(BotSnapshotView const& s, BotAI& ai, BotIntentEmitter& emit, uint32 map, float x, float y, float z,
            char const* tag, uint32 now_ms)
{
    float bx, by, bz; s.position(bx, by, bz);
    bool const other_land = map != s.map_id()
        || ::Playerbot::V2::Travel::RegionForPosition(s.map_id(), bx, by) != ::Playerbot::V2::Travel::RegionForPosition(map, x, y);
    float const d = map == s.map_id() ? std::sqrt((x - bx) * (x - bx) + (y - by) * (y - by)) : 1e9f;
    if (other_land || d > 900.f)
    {
        if (States::DriveTravelPlanTo(s, ai, emit, bx, by, bz, map, x, y, z, /*quest_goal=*/false))
        {
            ai.set_last_rule_fired(tag);
            return true;
        }
        if (other_land) return false;   // no route there: the goal times out and the guide moves on
    }
    if (d > 250.f)
        return States::ChunkedWalkToward(s, ai, emit, x, y, z, tag, now_ms);
    if (ai.check_anchor_wedge(tag, s.path_blocked_count(), now_ms))
        return false;
    emit.move_to(x, y, z, /*run*/ true);
    ai.set_last_rule_fired(tag);
    return true;
}

// [guide_step] lines: at most one per character per 5 s.
bool GuideLogDue(uint64 guid, uint32 now_ms)
{
    static std::mutex mx;
    static std::unordered_map<uint64, uint32> last;
    std::lock_guard<std::mutex> lk(mx);
    uint32& t = last[guid];
    if (t && now_ms - t < 5000u) return false;
    t = now_ms | 1u;
    return true;
}

// Go to the npc / object of the goal and run `act` on it once in range. Returns whether the tick was used.
template <typename Act>
bool AtTarget(BotSnapshotView const& s, BotAI& ai, BotIntentEmitter& emit, GuideView const& v, char const* tag, uint32 now_ms, Act&& act)
{
    Found f = FindNpc(s, v.npc);
    if (!f.ok) f = FindObject(s, v.object);
    if (f.ok)
    {
        float const d = Dist2d(s, f.x, f.y);
        if (d <= kUseRange)
        {
            emit.face_target(f.guid);
            act(f.guid);
            if (GuideLogDue(s.guid().GetCounter(), now_ms))
                TC_LOG_INFO("playerbot.v2", "[guide_step] {} {} quest={} target={} dist={:.1f}", s.name(), tag, v.quest, f.guid.GetEntry(), d);
            ai.grant_detour(s.published_at_ms());
            ai.set_last_rule_fired(tag);
            return true;
        }
        return WalkTo(s, ai, emit, s.map_id(), f.x, f.y, f.z, tag, now_ms);
    }
    if (!v.has_pos) return false;
    if (v.map == s.map_id() && Dist2d(s, v.x, v.y) < 6.f)
    {
        if (GuideLogDue(s.guid().GetCounter(), now_ms))
            TC_LOG_INFO("playerbot.v2", "[guide_step] {} {} quest={} npc={} object={}: at the spot, nobody there", s.name(), tag, v.quest, v.npc, v.object);
        return false;   // at the spot and nobody there: the goal times out
    }
    return WalkTo(s, ai, emit, v.map, v.x, v.y, v.z, tag, now_ms);
}

bool GuideFollowGate(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, uint32)
{
    GuideView const& v = s.raw().guide;
    if (!v.active || v.act == GuideAct::None || v.act == GuideAct::Grind) return false;
    if (s.in_combat() || s.is_casting()) return false;
    if (s.is_in_dungeon()) return false;
    if (ai.in_profession_mode(s.published_at_ms())) return false;
    if (Classic::RecoverBeforeWalking(s)) return false;   // eat / drink / heal before walking on
    return true;
}

bool GuideFollowFire(BotSnapshotView const& s, BotAI& ai, GroupSnapshotView const&, BotIntentEmitter& emit, uint32 now_ms)
{
    GuideView const& v = s.raw().guide;
    uint64 const guid = s.guid().GetCounter();
    switch (v.act)
    {
        case GuideAct::Accept:
            return AtTarget(s, ai, emit, v, "idle:guide_accept", now_ms, [&](ObjectGuid g) { emit.accept_quest(g, v.quest); });
        case GuideAct::Turnin:
            return AtTarget(s, ai, emit, v, "idle:guide_turnin", now_ms, [&](ObjectGuid g) { emit.complete_quest(g, v.quest, 0xFF); });
        case GuideAct::Train:
            return AtTarget(s, ai, emit, v, "idle:guide_train", now_ms, [&](ObjectGuid g)
            {
                emit.trainer_buy_all(g);
                Guide::MarkGoalDone(guid, v.gen, v.step, v.goal);
            });
        case GuideAct::GetFp:
            return AtTarget(s, ai, emit, v, "idle:guide_getfp", now_ms, [&](ObjectGuid g) { emit.discover_taxi_node(g); });
        case GuideAct::SetHome:
            return AtTarget(s, ai, emit, v, "idle:guide_sethome", now_ms, [&](ObjectGuid g)
            {
                emit.bind_homebind(g);
                ai.set_last_homebind_innkeeper(g);
                ai.set_hearth_zone(s.zone_id());
                Guide::MarkGoalDone(guid, v.gen, v.step, v.goal);
            });
        case GuideAct::Fly:
        {
            NearbyUnit const* fm = s.nearest_npc_with_flag(UNIT_NPC_FLAG_FLIGHTMASTER);
            if (!fm || Dist2d(s, fm->x, fm->y) > 60.f)
            {
                // No flight master here: the next goal walks (or rides the travel graph) instead.
                Guide::MarkGoalDone(guid, v.gen, v.step, v.goal);
                return false;
            }
            if (Dist2d(s, fm->x, fm->y) > kUseRange)
                return WalkTo(s, ai, emit, s.map_id(), fm->x, fm->y, fm->z, "idle:guide_fly", now_ms);
            if (s.is_mounted()) emit.dismount();
            emit.fly_to_node(fm->guid, v.node);
            Guide::MarkGoalDone(guid, v.gen, v.step, v.goal);
            ai.set_last_rule_fired("idle:guide_fly");
            return true;
        }
        case GuideAct::Abandon:
            emit.abandon_quest(v.quest);
            ai.set_last_rule_fired("idle:guide_abandon");
            return true;
        case GuideAct::Goto:
            if (!v.has_pos) return false;
            return WalkTo(s, ai, emit, v.map, v.x, v.y, v.z, "idle:guide_goto", now_ms);
        case GuideAct::Work:
        {
            // Scoon 2026-12-01: the guide does the work itself, step by step, instead of handing the spot to the native questing (which
            // attacked anything in reach and walked to quest-map points on cliffs):
            //  1. a quest target in reach (a mob of an unfinished kill objective, or one that drops an item the log still needs):
            //     attack it. Nothing else is attacked; a mob that attacks the bot is fought by the combat state as always.
            //  2. a quest object in reach (a node to loot / use): the native quest_use_go rules take it.
            //  3. otherwise patrol the goal's hotspots (Polestar's spots, snapped onto real spawns): walk to the nearest one, and
            //     from there on to the next, so the bot sweeps the camp the way a player does.
            // Corpses waiting to be looted first: idle:loot_drain (priority 222) takes them (it starved while this act always fired).
            if (Services::Registry().peek_loot_size(s.bot_id()) > 0) return false;
            float bx, by, bz; s.position(bx, by, bz);
            uint32 const now = s.published_at_ms();
            NearbyUnit const* target = nullptr;
            float target_d = 45.f * 45.f;
            ObjectGuid const recent = ai.last_engage_target();
            bool const recent_active = !recent.IsEmpty() && now - ai.last_engage_at_ms() < 8000u;
            for (auto const& u : s.raw().combat.nearby_enemies)
            {
                if (!u.guid.IsCreature() || u.hp <= 0 || u.untargetable || u.is_pacified) continue;
                if (u.victim != ObjectGuid::Empty && u.victim != s.guid()) continue;   // someone else's fight
                if (u.level > s.level() + 4u) continue;
                if (recent_active && u.guid == recent) continue;   // the engage that was just refused
                if (!Guide::IsQuestTargetMob(s.raw(), u.entry)) continue;
                float const d = (u.x - bx) * (u.x - bx) + (u.y - by) * (u.y - by);
                if (d < target_d) { target_d = d; target = &u; }
            }
            if (target)
            {
                if (!emit.start_attack(target->guid)) return true;
                ai.note_engage(target->guid, now);
                ai.set_last_rule_fired("idle:guide_work_kill");
                return true;
            }
            for (auto const& o : s.raw().world_objects.nearby_objects)
            {
                float const d = (o.x - bx) * (o.x - bx) + (o.y - by) * (o.y - by);
                if (d <= 45.f * 45.f && Guide::IsQuestTargetObject(s.raw(), o.entry))
                    return false;   // the native quest_use_go / loot rules take the node
            }
            // Patrol the hotspots.
            if (!v.spots.empty())
            {
                size_t near_i = 0;
                float near_d = std::numeric_limits<float>::max();
                for (size_t i = 0; i < v.spots.size(); ++i)
                {
                    float const d = (v.spots[i][0] - bx) * (v.spots[i][0] - bx) + (v.spots[i][1] - by) * (v.spots[i][1] - by);
                    if (d < near_d) { near_d = d; near_i = i; }
                }
                size_t pick = near_i;
                if (near_d <= 20.f * 20.f)
                {
                    if (v.spots.size() == 1) return false;   // one spot, reached: wait for a respawn (the native rules may wander)
                    pick = (near_i + 1) % v.spots.size();     // reached: on to the next spot
                }
                auto const& sp = v.spots[pick];
                return WalkTo(s, ai, emit, s.map_id(), sp[0], sp[1], sp[2] != 0.f ? sp[2] : bz, "idle:guide_work_patrol", now);
            }
            if (v.has_pos)
            {
                if (v.map != s.map_id() || Dist2d(s, v.x, v.y) > 20.f)
                    return WalkTo(s, ai, emit, v.map, v.x, v.y, v.z, "idle:guide_work_travel", now);
                return false;   // at the goal's map point with nothing to fight: the native picker looks further
            }
            return false;   // no spot and no map point: the native picker (focused on the guide's quest) takes it
        }
        default:
            return false;
    }
}

} // namespace

void RegisterGuideRules(IdleRuleRegistry& r)
{
    IdleRule rule;
    rule.name = "idle:guide_follow";
    rule.priority = 699;
    rule.gate = &GuideFollowGate;
    rule.fire = &GuideFollowFire;
    rule.min_interval_ms = 700;
    r.register_rule(std::move(rule));
}

} // namespace Playerbot
