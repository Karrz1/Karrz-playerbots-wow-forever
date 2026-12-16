// SPDX-License-Identifier: GPL-2.0-or-later
// RemoteSupply - see RemoteSupply.h for the wire format and the rules.

#include "RemoteSupply.h"

#include "AddonRemoteAccess.h"
#include "RemoteCamp.h"
#include "Api/RemoteInventoryRules.h"
#include "Api/RemoteSupplyRules.h"
#include "Bot/BotAI.h"
#include "Bot/BotIntent.h"
#include "Bot/BotIntentEmitter.h"
#include "Bot/BotRegistry.h"
#include "Fleet/PlayerCraftOrders.h"
#include "Services.h"
#include "Session/BotSessionMgr.h"
#include "Threading/IntentQueue.h"
#include "Util/ConfigReader.h"

#include "Creature.h"
#include "CreatureData.h"
#include "DB2Stores.h"
#include "DatabaseEnv.h"
#include "GameObjectData.h"
#include "GameTime.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "Log.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "PathGenerator.h"
#include "Player.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "WorldSession.h"

#include <fmt/format.h>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <tuple>
#include <map>
#include <optional>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace Playerbot::V2::RemoteSupply {

namespace {

namespace RI = ::Playerbot::V2::RemoteInventory;
namespace RP = ::Playerbot::V2::RemoteProfession;
using AddonRemote::Access;

constexpr char const* kPlan       = "SUPPLY_PLAN";
constexpr char const* kPlanResp   = "SUPPLY_RESP";
constexpr char const* kRun        = "SUPPLY_RUN";
constexpr char const* kRunResp    = "SUPPLY_RUN_RESP";
constexpr char const* kCancel     = "SUPPLY_CANCEL";
constexpr char const* kCancelResp = "SUPPLY_CANCEL_RESP";

constexpr size_t kMaxPlanSpells = 16;
constexpr uint32 kPlanShelfMs = 300000;     // a plan can be run for 5 minutes, then it is asked for again
constexpr uint32 kVendorCandidates = 3;     // nearest vendors tried with the pathfinder per item

constexpr uint32 SKILL_HERBALISM = 182, SKILL_MINING = 186, SKILL_SKINNING = 393;

RI::TokenLedger g_tokens(64);
RI::RateGate    g_req_gate(2, 1000);
RI::RateGate    g_act_gate(4, 1000);
AddonRemote::Wire g_wire;

// ---- vendors: the loaded spawns and vendor lists --------------------------------------------------------------------------
struct VendorSpot
{
    uint64 spawn = 0;
    uint32 creature = 0;
    uint32 map = 0;
    float x = 0, y = 0, z = 0;
    uint32 faction = 0;
};

std::unordered_map<uint32, std::vector<VendorSpot>> const& VendorsByItem()
{
    static std::unordered_map<uint32, std::vector<VendorSpot>> const index = []
    {
        std::unordered_map<uint32, std::vector<VendorSpot>> out;
        size_t spots = 0;
        for (auto const& [spawn, data] : sObjectMgr->GetAllCreatureData())
        {
            CreatureTemplate const* ct = sObjectMgr->GetCreatureTemplate(data.id);
            if (!ct || !((data.npcflag ? *data.npcflag : ct->npcflag) & UNIT_NPC_FLAG_VENDOR))
                continue;
            VendorItemData const* items = sObjectMgr->GetNpcVendorItemList(data.id);
            if (!items || items->Empty())
                continue;
            VendorSpot const spot{ spawn, data.id, data.mapId, data.spawnPoint.GetPositionX(), data.spawnPoint.GetPositionY(),
                data.spawnPoint.GetPositionZ(), ct->faction };
            ++spots;
            for (uint32 i = 0; i < items->GetItemCount(); ++i)
                if (VendorItem const* vi = items->GetItem(i); vi && vi->item && !vi->ExtendedCost)   // gold only
                    out[vi->item].push_back(spot);
        }
        TC_LOG_INFO("playerbot.v2", "[remote_supply] vendor index: {} vendor spawns, {} items", spots, out.size());
        return out;
    }();
    return index;
}

std::vector<VendorSpot> const& Repairers()
{
    static std::vector<VendorSpot> const index = []
    {
        std::vector<VendorSpot> out;
        for (auto const& [spawn, data] : sObjectMgr->GetAllCreatureData())
        {
            CreatureTemplate const* ct = sObjectMgr->GetCreatureTemplate(data.id);
            if (ct && ((data.npcflag ? *data.npcflag : ct->npcflag) & UNIT_NPC_FLAG_REPAIR))
                out.push_back(VendorSpot{ spawn, data.id, data.mapId, data.spawnPoint.GetPositionX(), data.spawnPoint.GetPositionY(),
                    data.spawnPoint.GetPositionZ(), ct->faction });
        }
        TC_LOG_INFO("playerbot.v2", "[remote_supply] repair index: {} repair vendor spawns", out.size());
        return out;
    }();
    return index;
}

// Of `spots`, the one nearest to `from` on its map that is not hostile to it, in range, and that the pathfinder reaches.
// Pathfinder answers, kept a short while (spec 13: no needless pathfinding): a plan, a PREP_REQ and the run after it ask the
// same question from about the same place. Keyed by the vendor spawn and the asker's map and 30-yard cell.
constexpr uint32 kPathCacheMs = 120000;
constexpr float kPathCell = 30.0f;
constexpr size_t kPathCacheMax = 4096;

struct PathAnswer
{
    bool ok = false;
    uint32 at_ms = 0;
};
std::map<std::tuple<uint64, uint32, int32, int32>, PathAnswer> g_path_cache;

bool Reachable(Player* from, VendorSpot const& v)
{
    uint32 const now = GameTime::GetGameTimeMS();
    auto const key = std::make_tuple(v.spawn, from->GetMapId(), int32(std::floor(from->GetPositionX() / kPathCell)),
        int32(std::floor(from->GetPositionY() / kPathCell)));
    if (auto it = g_path_cache.find(key); it != g_path_cache.end() && now - it->second.at_ms < kPathCacheMs)
        return it->second.ok;
    if (g_path_cache.size() >= kPathCacheMax)
        for (auto it = g_path_cache.begin(); it != g_path_cache.end();)
            it = now - it->second.at_ms >= kPathCacheMs ? g_path_cache.erase(it) : std::next(it);
    if (g_path_cache.size() >= kPathCacheMax)
        g_path_cache.clear();
    PathGenerator path(from);
    bool const ok = path.CalculatePath(v.x, v.y, v.z) && !(path.GetPathType() & (PATHFIND_NOPATH | PATHFIND_INCOMPLETE));
    g_path_cache[key] = PathAnswer{ ok, now };
    return ok;
}

std::optional<VendorSpot> NearestReachable(Player* from, std::vector<VendorSpot> const& spots, float range)
{
    FactionTemplateEntry const* mine = from->GetFactionTemplateEntry();
    std::vector<std::pair<float, VendorSpot const*>> near;
    for (VendorSpot const& v : spots)
    {
        if (v.map != from->GetMapId())
            continue;
        FactionTemplateEntry const* theirs = sFactionTemplateStore.LookupEntry(v.faction);
        if (mine && theirs && theirs->IsHostileTo(mine))
            continue;
        float const d = from->GetExactDist(v.x, v.y, v.z);
        if (d <= range)
            near.emplace_back(d, &v);
    }
    std::sort(near.begin(), near.end(), [](auto const& a, auto const& b) { return a.first < b.first; });
    for (size_t i = 0; i < near.size() && i < kVendorCandidates; ++i)
        if (Reachable(from, *near[i].second))
            return *near[i].second;
    return std::nullopt;
}

// The vendor for `item` nearest to `from` (NearestReachable).
std::optional<VendorSpot> VendorFor(Player* from, uint32 item, float range)
{
    auto it = VendorsByItem().find(item);
    if (it == VendorsByItem().end())
        return std::nullopt;
    return NearestReachable(from, it->second, range);
}

uint64 PriceEach(ItemTemplate const* t)
{
    if (!t || t->GetBuyPrice() == 0)
        return 0;
    uint32 const per = std::max<uint32>(t->GetBuyCount(), 1);
    return (uint64(t->GetBuyPrice()) + per - 1) / per;
}

uint32 id_of(uint32 id) { return id; }
uint32 id_of(std::pair<uint32 const, uint8> const& p) { return p.first; }

// ---- gathering: herb and ore node loot, skinning loot (world loot tables, read once) --------------------------------------
std::unordered_map<uint32, uint8> const& GatherSkillsByItem()   // item -> 1 herbalism, 2 mining, 4 skinning
{
    static std::unordered_map<uint32, uint8> const index = []
    {
        std::unordered_map<uint32, uint8> out;
        std::unordered_map<uint32, uint8> node_loot;   // gameobject loot id -> skill bit
        for (auto const& [entry, gt] : sObjectMgr->GetGameObjectTemplates())
        {
            LockEntry const* lock = sLockStore.LookupEntry(gt.GetLockId());
            uint32 const loot = gt.GetLootId();
            if (!lock || !loot)
                continue;
            for (uint8 i = 0; i < MAX_LOCK_CASE; ++i)
            {
                if (lock->Type[i] != LOCK_KEY_SKILL)
                    continue;
                if (lock->Index[i] == LOCKTYPE_HERBALISM)
                    node_loot[loot] |= 1;
                else if (lock->Index[i] == LOCKTYPE_MINING || lock->Index[i] == LOCKTYPE_MINING_2)
                    node_loot[loot] |= 2;
            }
        }
        std::unordered_set<uint32> skin_loot;
        for (auto const& [entry, ct] : sObjectMgr->GetCreatureTemplates())
            for (auto const& [diff, cd] : ct.difficultyStore)
                if (cd.SkinLootID)
                    skin_loot.insert(cd.SkinLootID);

        // One loot table with one reference level, as QuestObjectiveLocations reads them.
        auto read = [&](char const* table, auto const& ids, auto bit_of)
        {
            if (ids.empty())
                return;
            std::string list;
            for (auto const& id : ids)
            {
                if (!list.empty()) list.push_back(',');
                list += std::to_string(uint32(id_of(id)));
            }
            std::unordered_map<uint32, uint8> refs;
            if (QueryResult r = WorldDatabase.PQuery("SELECT CAST(Entry AS UNSIGNED), CAST(Item AS UNSIGNED), CAST(ItemType AS UNSIGNED) "
                    "FROM {} WHERE Entry IN ({}) AND ItemType IN (0, 1)", table, list))
                do
                {
                    Field* f = r->Fetch();
                    uint8 const bit = bit_of(uint32(f[0].GetUInt64()));
                    if (f[2].GetUInt64() == 0)
                        out[uint32(f[1].GetUInt64())] |= bit;
                    else
                        refs[uint32(f[1].GetUInt64())] |= bit;
                } while (r->NextRow());
            if (refs.empty())
                return;
            std::string ref_list;
            for (auto const& [ref, bit] : refs)
            {
                if (!ref_list.empty()) ref_list.push_back(',');
                ref_list += std::to_string(ref);
            }
            if (QueryResult r = WorldDatabase.PQuery("SELECT CAST(Entry AS UNSIGNED), CAST(Item AS UNSIGNED) FROM reference_loot_template "
                    "WHERE Entry IN ({}) AND ItemType = 0", ref_list))
                do
                {
                    Field* f = r->Fetch();
                    out[uint32(f[1].GetUInt64())] |= refs[uint32(f[0].GetUInt64())];
                } while (r->NextRow());
        };
        read("gameobject_loot_template", node_loot, [&](uint32 id) { auto it = node_loot.find(id); return it == node_loot.end() ? uint8(0) : it->second; });
        read("skinning_loot_template", skin_loot, [](uint32) { return uint8(4); });
        TC_LOG_INFO("playerbot.v2", "[remote_supply] gather index: {} node loots, {} skinning loots, {} items", node_loot.size(),
            skin_loot.size(), out.size());
        return out;
    }();
    return index;
}

uint8 GatherBitsOf(Player* bot)
{
    return uint8((bot->HasSkill(SKILL_HERBALISM) ? 1 : 0) | (bot->HasSkill(SKILL_MINING) ? 2 : 0) | (bot->HasSkill(SKILL_SKINNING) ? 4 : 0));
}

// ---- plans -----------------------------------------------------------------------------------------------------------------
struct BuyOrder
{
    uint64 bot = 0;
    uint32 item = 0;
    uint32 count = 0;
    VendorSpot vendor;
};

struct StoredPlan
{
    uint32 id = 0;
    uint32 made_ms = 0;
    std::vector<BuyOrder> buys;
    std::vector<uint64> gatherers;   // bots whose skill gathers a missing material
    std::vector<uint32> spells;      // the camp features planned
    uint32 lines = 0, supply = 0, unmet = 0;
};

std::map<uint32, StoredPlan> g_plans;   // account -> its last plan
uint32 g_next_plan = 1;

// What the bot carries and could hand over, by item (bags, not worn, not bound).
std::map<uint32, uint64> Holdings(Player* bot, std::set<uint32> const& items)
{
    std::map<uint32, uint64> out;
    for (uint32 entry : items)
    {
        uint64 n = 0;
        for (Item* item : bot->GetItemListByEntry(entry, false))
            if (!Player::IsEquipmentPos(item->GetPos()) && !item->IsSoulBound())
                n += item->GetCount();
        if (n)
            out[entry] = n;
    }
    return out;
}

uint64 ParseU64(std::vector<std::string> const& f, size_t i)
{
    return i < f.size() ? std::strtoull(f[i].c_str(), nullptr, 10) : 0;
}

void HandlePlan(WorldSession* sess, uint32 seq, std::vector<std::string> const& f, AddonRemote::Wire const& wire)
{
    auto refuse = [&](char const* answer) { wire.send(sess, seq, kPlanResp, { answer }); };
    if (!g_req_gate.Allow(sess->GetAccountId(), GameTime::GetGameTimeMS()))
        return refuse(RI::Answer::Busy);
    if (!Services::Initialized() || !Services::Config().remote_enable())
        return refuse(RI::Answer::Off);
    Player* me = sess->GetPlayer();
    if (!me || !me->IsInWorld() || f.size() < 4 || f.size() > 3 + kMaxPlanSpells)
        return refuse(RI::Answer::BadArgs);

    auto const& cfg = Services::Config();
    Limits limits;
    limits.reserve = f[0].empty() ? cfg.remote_supply_reserve() : ClampReserve(uint32(ParseU64(f, 0)));
    limits.max_copper = f[1].empty() ? cfg.remote_supply_max_copper() : ParseU64(f, 1);
    limits.max_stacks = f[2].empty() ? cfg.remote_supply_max_stacks() : uint32(ParseU64(f, 2));
    float const range = cfg.remote_supply_vendor_yards();

    std::vector<Access> const bots = AddonRemote::OwnOnlineBots(sess);
    std::vector<std::string> recs;
    std::vector<RP::Need> merged_in;
    std::map<uint32, uint64> user_of;   // item -> the bot placing the first feature that needs it
    std::vector<uint32> planned;        // the camp features asked for (PREP_REQ's camp status)

    for (size_t i = 3; i < f.size(); ++i)
    {
        uint32 const spell = uint32(std::strtoul(f[i].c_str(), nullptr, 10));
        size_t const colon = f[i].find(':');
        uint32 const sets = std::clamp<uint32>(colon == std::string::npos ? 1u : uint32(std::strtoul(f[i].c_str() + colon + 1, nullptr, 10)),
            1u, 10u);
        SpellInfo const* si = sSpellMgr->GetSpellInfo(spell, DIFFICULTY_NONE);
        if (!si || !RemoteCamp::IsCampSpell(spell))
        {
            recs.push_back(fmt::format("X,{},notcamp", spell));
            continue;
        }
        // the placer: your bot that knows the spell, nearest to you
        Player* placer = nullptr;
        for (Access const& a : bots)
            if (a.bot->HasSpell(spell) && (!placer || a.bot->GetDistance(me) < placer->GetDistance(me)))
                placer = a.bot;
        recs.push_back(fmt::format("P,{},{},{}", spell, sets, placer ? placer->GetGUID().GetCounter() : 0));
        planned.push_back(spell);
        if (!placer)
            recs.push_back(fmt::format("X,{},nobot", spell));
        for (int32 t : si->Totem)
            if (t > 0)
                recs.push_back(fmt::format("T,{},i{},{}", spell, t, placer && placer->GetItemCount(uint32(t), false) ? 1 : 0));
        for (uint16 c : si->TotemCategory)
            if (c)
                recs.push_back(fmt::format("T,{},c{},{}", spell, c, placer && placer->HasItemTotemCategory(c) ? 1 : 0));
        for (size_t r = 0; r < si->Reagent.size(); ++r)
            if (si->Reagent[r] > 0 && si->ReagentCount[r] > 0)
            {
                uint32 const item = uint32(si->Reagent[r]);
                merged_in.push_back(RP::Need{ item, uint64(si->ReagentCount[r]) * sets });
                if (!user_of.count(item))
                    user_of[item] = placer ? placer->GetGUID().GetCounter() : 0;
            }
    }

    std::vector<RP::Need> const merged = RP::Merge(merged_in);
    std::set<uint32> items;
    for (RP::Need const& n : merged)
        items.insert(n.entry);

    std::set<uint32> craftable;
    uint8 gather_bits = 0;
    std::vector<BotState> states;
    for (Access const& a : bots)
    {
        for (::Playerbot::V2::PlayerCraft::Option const& o : PlayerCraftOrders::KnownOptions(a.bot))
            craftable.insert(o.item);
        gather_bits |= GatherBitsOf(a.bot);
        BotState s;
        s.bot = a.guid.GetCounter();
        s.free_slots = a.bot->GetFreeInventorySlotCount(ItemSearchLocation::Inventory);
        s.copper = a.bot->GetMoney();
        s.have = Holdings(a.bot, items);
        states.push_back(std::move(s));
    }

    std::map<uint32, VendorSpot> vendor_of;
    std::vector<ItemNeed> needs;
    for (RP::Need const& n : merged)
    {
        ItemTemplate const* t = sObjectMgr->GetItemTemplate(n.entry);
        ItemNeed in;
        in.item = n.entry;
        in.per_set = n.count;
        in.user = user_of[n.entry];
        in.stack = t ? std::max<uint32>(t->GetMaxStackSize(), 1) : 1;
        Player* from = me;
        for (Access const& a : bots)
            if (a.guid.GetCounter() == in.user)
                from = a.bot;
        if (std::optional<VendorSpot> v = VendorFor(from, n.entry, range))
        {
            in.price_each = std::max<uint64>(PriceEach(t), 1);
            vendor_of[n.entry] = *v;
        }
        auto g = GatherSkillsByItem().find(n.entry);
        in.gatherable = g != GatherSkillsByItem().end() && (g->second & gather_bits);
        in.craftable = craftable.count(n.entry) != 0;
        needs.push_back(in);
    }

    Plan const plan = MakePlan(needs, states, limits);
    StoredPlan stored;
    stored.id = g_next_plan++;
    stored.made_ms = GameTime::GetGameTimeMS();
    stored.spells = std::move(planned);
    std::set<uint64> gatherers;
    for (Line const& l : plan.lines)
    {
        auto v = vendor_of.find(l.item);
        recs.push_back(fmt::format("L,{},{},{},{},{},{},{},{},{},{},{},{},{},{},{:.0f}", l.item, l.per_set, l.target, l.user, l.have_user,
            l.have_all, l.transfer_total, l.buy_bot, l.buy_count, l.cost, l.unmet, char(l.source), l.trimmed,
            v != vendor_of.end() ? v->second.creature : 0, v != vendor_of.end() ? me->GetExactDist(v->second.x, v->second.y, v->second.z) : 0.0f));
        for (RP::Take const& t : l.transfers)
            recs.push_back(fmt::format("G,{},{},{}", l.item, t.bot, t.count));
        ++stored.lines;
        if (l.unmet)
            ++stored.unmet;
        else if (l.transfer_total || l.buy_count)
            ++stored.supply;
        if (l.buy_count && v != vendor_of.end())
            stored.buys.push_back(BuyOrder{ l.buy_bot, l.item, uint32(std::min<uint64>(l.buy_count, 100000)), v->second });
        if (l.unmet && l.source == Source::Gather)
            if (auto g = GatherSkillsByItem().find(l.item); g != GatherSkillsByItem().end())
                for (Access const& a : bots)
                    if (GatherBitsOf(a.bot) & g->second)
                        gatherers.insert(a.guid.GetCounter());
    }
    stored.gatherers.assign(gatherers.begin(), gatherers.end());
    uint32 const id = stored.id;
    g_plans[sess->GetAccountId()] = std::move(stored);
    AddonRemote::SendPaged(sess, seq, wire, kPlanResp, { "ok", std::to_string(id), std::to_string(limits.reserve), std::to_string(plan.cost),
        std::to_string(plan.stacks) }, {}, 1, recs);
}

// ---- runs ------------------------------------------------------------------------------------------------------------------
struct Leg
{
    VendorSpot vendor;
    std::vector<std::pair<uint32, uint32>> items;   // item, count
    std::map<uint32, uint32> before;                // counts when buying started
    bool repair = false;                            // repair there too (Prepare for Adventure)
    uint64 copper_before = 0;
};

struct RunRec
{
    Run run;
    std::vector<Leg> legs;
    ObjectGuid owner;
    uint32 account = 0;
    uint32 map = 0;
    uint32 told_leg = ~0u;      // the leg whose walk was reported
    bool told_return = false;
    char const* tag = "supply"; // the event tag: "supply" (SUPPLY_RUN) or "prep" (PREP_RUN)
};

std::map<uint64, RunRec> g_runs;

template <class T>
bool Push(Player const* bot, T body)
{
    BotId const id = bot->GetGUID().GetCounter();
    IntentQueue* q = Services::Registry().intents(id);
    IntentId* next = Services::Registry().next_intent_id(id);
    if (!q || !next)
        return false;
    BotIntentEmitter emit(q, id, /*source*/ 0, next);
    return emit.emit(WrapForIntentBody(std::move(body)));
}

void Tell(ObjectGuid owner, uint64 bot, std::string const& detail, char const* tag = "supply")
{
    if (!g_wire.push)
        return;
    if (Player* me = ObjectAccessor::FindConnectedPlayer(owner); me && me->GetSession())
        g_wire.push(me->GetSession(), "info", std::to_string(bot), tag, detail);
}

void Release(uint64 bot_low)
{
    if (BotAI* ai = Services::Registry().ai(BotId(bot_low)))
        ai->exit_manual();
}

void HandleRun(WorldSession* sess, uint32 seq, std::vector<std::string> const& f, AddonRemote::Wire const& wire)
{
    std::string const token = !f.empty() ? f[0].substr(0, 32) : std::string();
    uint32 const plan_id = uint32(ParseU64(f, 1));
    bool const gather = ParseU64(f, 2) != 0;
    auto reply = [&](char const* answer, uint32 started, std::string const& detail)
    {
        wire.send(sess, seq, kRunResp, { wire.escape(token), answer, std::to_string(started), wire.escape(detail) });
    };
    uint32 const account = sess->GetAccountId();
    uint32 const now = GameTime::GetGameTimeMS();
    if (!g_act_gate.Allow(account, now))
        return reply(RI::Answer::Busy, 0, "");
    if (!Services::Initialized() || !Services::Config().remote_enable())
        return reply(RI::Answer::Off, 0, "");
    Player* me = sess->GetPlayer();
    auto p = g_plans.find(account);
    if (!me || !me->IsInWorld() || p == g_plans.end() || p->second.id != plan_id)
        return reply(RI::Answer::Changed, 0, "plan again");
    if (now - p->second.made_ms > kPlanShelfMs)
        return reply(RI::Answer::Changed, 0, "plan too old: plan again");
    if (!g_tokens.Claim(account, token))
        return reply(RI::Answer::Dup, 0, "");

    // one run per buying bot, its vendors nearest first
    std::map<uint64, std::vector<BuyOrder const*>> by_bot;
    for (BuyOrder const& b : p->second.buys)
        by_bot[b.bot].push_back(&b);
    uint32 started = 0;
    std::string skipped;
    for (auto const& [bot_low, orders] : by_bot)
    {
        Access const a = AddonRemote::ResolveBot(sess, bot_low);
        char const* why = a.answer ? a.answer : !a.bot ? RI::Answer::Offline : AddonRemote::BotStateBlock(a.bot);
        if (!why && g_runs.count(bot_low))
            why = RI::Answer::State;
        if (!why && a.bot->GetMapId() != me->GetMapId())
            why = RI::Answer::TooFar;
        if (why)
        {
            skipped += fmt::format("{}{}:{}", skipped.empty() ? "" : ";", bot_low, why);
            continue;
        }
        RunRec rec;
        std::map<uint64, Leg> legs;
        for (BuyOrder const* o : orders)
        {
            Leg& leg = legs[o->vendor.spawn];
            leg.vendor = o->vendor;
            leg.items.emplace_back(o->item, o->count);
        }
        for (auto& [spawn, leg] : legs)
            rec.legs.push_back(std::move(leg));
        Player* bot = a.bot;
        std::sort(rec.legs.begin(), rec.legs.end(), [bot](Leg const& x, Leg const& y)
        {
            return bot->GetExactDist(x.vendor.x, x.vendor.y, x.vendor.z) < bot->GetExactDist(y.vendor.x, y.vendor.y, y.vendor.z);
        });
        rec.run.legs = uint32(rec.legs.size());
        rec.run.started_ms = rec.run.leg_started_ms = now;
        rec.owner = me->GetGUID();
        rec.account = account;
        rec.map = me->GetMapId();
        g_runs[bot_low] = std::move(rec);
        if (BotAI* ai = Services::Registry().ai(BotId(bot_low)))
            ai->enter_manual(BotAI::OwnerCommand::Stay, ObjectGuid::Empty, now, kRunTimeoutMs + kLegTimeoutMs);
        ++started;
        TC_LOG_INFO("playerbot.v2", "[remote_supply] {} -> {}: vendor run, {} vendor(s), plan {}", me->GetName(), bot->GetName(),
            g_runs[bot_low].legs.size(), plan_id);
    }
    if (gather)
        for (uint64 bot_low : p->second.gatherers)
        {
            Access const a = AddonRemote::ResolveBot(sess, bot_low);
            if (a.answer || !a.bot)
                continue;
            if (BotAI* ai = Services::Registry().ai(BotId(bot_low)))
            {
                ai->set_gather_ordered(true);   // the owner's "gather on": picks nodes near it as it follows (memory only)
                Tell(me->GetGUID(), bot_low, "gather:on");
            }
        }
    reply(started || gather ? RI::Answer::Ok : RI::Answer::Refused, started, skipped);
}

void HandleCancel(WorldSession* sess, uint32 seq, std::vector<std::string> const& f, AddonRemote::Wire const& wire)
{
    std::string const token = !f.empty() ? f[0].substr(0, 32) : std::string();
    uint64 const only = ParseU64(f, 1);
    uint32 const account = sess->GetAccountId();
    if (!g_act_gate.Allow(account, GameTime::GetGameTimeMS()))
        return wire.send(sess, seq, kCancelResp, { wire.escape(token), RI::Answer::Busy, "0" });
    uint32 stopped = 0;
    for (auto it = g_runs.begin(); it != g_runs.end();)
    {
        if (it->second.account == account && (only == 0 || it->first == only) && std::string(it->second.tag) == "supply")
        {
            Release(it->first);
            Tell(it->second.owner, it->first, "cancelled");
            it = g_runs.erase(it);
            ++stopped;
        }
        else
            ++it;
    }
    wire.send(sess, seq, kCancelResp, { wire.escape(token), stopped ? RI::Answer::Ok : RI::Answer::State, std::to_string(stopped) });
}

void BuyLeg(Player* bot, Leg& leg, ObjectGuid owner, char const* tag)
{
    Creature* vendor = bot->FindNearestCreature(leg.vendor.creature, 15.0f, true);
    bool const sells = vendor && bot->GetNPCIfCanInteractWith(vendor->GetGUID(), UNIT_NPC_FLAG_VENDOR, UNIT_NPC_FLAG_2_NONE);
    bool const repairs = vendor && leg.repair && bot->GetNPCIfCanInteractWith(vendor->GetGUID(), UNIT_NPC_FLAG_REPAIR, UNIT_NPC_FLAG_2_NONE);
    if (!sells && !repairs)
    {
        Tell(owner, bot->GetGUID().GetCounter(), fmt::format("novendor:{}", leg.vendor.creature), tag);
        leg.repair = false;   // what it should have bought is reported as 0 got
        return;
    }
    if (bot->IsMounted())
        Push(bot, DismountIntent{});
    leg.copper_before = bot->GetMoney();
    if (repairs)
        Push(bot, RepairAllIntent{ vendor->GetGUID(), false });   // the panel's Repair: the game's repair, paid by the bot
    else
        leg.repair = false;
    if (!sells)
        return;
    for (auto const& [item, count] : leg.items)
    {
        leg.before[item] = bot->GetItemCount(item, false);
        ItemTemplate const* t = sObjectMgr->GetItemTemplate(item);
        uint32 const stack = t ? std::max<uint32>(t->GetMaxStackSize(), 1) : 1;
        for (uint32 left = count; left; )
        {
            uint32 const n = std::min(left, stack);
            Push(bot, VendorBuyByEntryIntent{ vendor->GetGUID(), item, n });
            left -= n;
        }
    }
}

void CheckLeg(Player* bot, Leg const& leg, ObjectGuid owner, char const* tag)
{
    if (leg.repair)
    {
        uint64 const now = bot->GetMoney();
        Tell(owner, bot->GetGUID().GetCounter(), fmt::format("repaired:{}", leg.copper_before > now ? leg.copper_before - now : 0), tag);
    }
    for (auto const& [item, count] : leg.items)
    {
        auto b = leg.before.find(item);
        uint32 const before = b != leg.before.end() ? b->second : bot->GetItemCount(item, false);
        uint32 const now = bot->GetItemCount(item, false);
        uint32 const got = now > before ? now - before : 0;
        Tell(owner, bot->GetGUID().GetCounter(), fmt::format("bought:{}:{}/{}", item, got, count), tag);
        TC_LOG_INFO("playerbot.v2", "[remote_supply] {} bought {} x{} of {}", bot->GetName(), item, got, count);
    }
}

} // namespace

bool Handles(std::string const& mtype)
{
    return mtype == kPlan || mtype == kRun || mtype == kCancel;
}

void Dispatch(WorldSession* sess, uint32 seq, std::string const& mtype, std::vector<std::string> const& fields,
              AddonRemote::Wire const& wire)
{
    if (!sess || !wire.send || !wire.escape)
        return;
    g_wire = wire;
    if (mtype == kPlan)
        HandlePlan(sess, seq, fields, wire);
    else if (mtype == kRun)
        HandleRun(sess, seq, fields, wire);
    else if (mtype == kCancel)
        HandleCancel(sess, seq, fields, wire);
}

bool Running(uint64 bot_low)
{
    return g_runs.count(bot_low) != 0;
}

void UseWire(AddonRemote::Wire const& wire)
{
    g_wire = wire;
}

char const* RunningTag(uint64 bot_low)
{
    auto it = g_runs.find(bot_low);
    return it != g_runs.end() ? it->second.tag : nullptr;
}

namespace {
Stop StopAt(VendorSpot const& v)
{
    Stop s;
    s.spawn = v.spawn;
    s.creature = v.creature;
    s.x = v.x; s.y = v.y; s.z = v.z;
    return s;
}
float Range() { return Services::Initialized() ? Services::Config().remote_supply_vendor_yards() : 1000.0f; }
} // namespace

std::optional<Stop> VendorStop(Player* from, uint32 item)
{
    if (!from)
        return std::nullopt;
    if (std::optional<VendorSpot> v = VendorFor(from, item, Range()))
        return StopAt(*v);
    return std::nullopt;
}

std::optional<Stop> RepairStop(Player* from)
{
    if (!from)
        return std::nullopt;
    if (std::optional<VendorSpot> v = NearestReachable(from, Repairers(), Range()))
    {
        Stop s = StopAt(*v);
        s.repair = true;
        return s;
    }
    return std::nullopt;
}

std::optional<PlanSummary> LastPlan(uint32 account)
{
    auto p = g_plans.find(account);
    uint32 const now = GameTime::GetGameTimeMS();
    if (p == g_plans.end() || now - p->second.made_ms > kPlanShelfMs)
        return std::nullopt;
    PlanSummary s;
    s.id = p->second.id;
    s.age_ms = now - p->second.made_ms;
    s.spells = p->second.spells;
    s.lines = p->second.lines;
    s.supply = p->second.supply;
    s.unmet = p->second.unmet;
    return s;
}

std::vector<Stop> PlanStops(uint32 account, uint64 bot_low)
{
    std::vector<Stop> out;
    auto p = g_plans.find(account);
    if (p == g_plans.end() || GameTime::GetGameTimeMS() - p->second.made_ms > kPlanShelfMs)
        return out;
    for (BuyOrder const& b : p->second.buys)
        if (b.bot == bot_low)
        {
            Stop s = StopAt(b.vendor);
            s.items.emplace_back(b.item, b.count);
            out.push_back(std::move(s));
        }
    return out;
}

char const* StartErrand(Player* owner, uint32 account, Player* bot, std::vector<Stop> stops, char const* tag)
{
    if (!owner || !bot || stops.empty())
        return RI::Answer::Refused;
    uint64 const low = bot->GetGUID().GetCounter();
    if (g_runs.count(low))
        return RI::Answer::State;
    if (bot->GetMapId() != owner->GetMapId())
        return RI::Answer::TooFar;
    std::map<uint64, Leg> legs;
    for (Stop const& s : stops)
    {
        Leg& leg = legs[s.spawn];
        leg.vendor = VendorSpot{ s.spawn, s.creature, bot->GetMapId(), s.x, s.y, s.z, 0 };
        leg.repair = leg.repair || s.repair;
        for (auto const& it : s.items)
            leg.items.push_back(it);
    }
    uint32 const now = GameTime::GetGameTimeMS();
    RunRec rec;
    for (auto& [spawn, leg] : legs)
        rec.legs.push_back(std::move(leg));
    std::sort(rec.legs.begin(), rec.legs.end(), [bot](Leg const& x, Leg const& y)
    {
        return bot->GetExactDist(x.vendor.x, x.vendor.y, x.vendor.z) < bot->GetExactDist(y.vendor.x, y.vendor.y, y.vendor.z);
    });
    rec.run.legs = uint32(rec.legs.size());
    rec.run.started_ms = rec.run.leg_started_ms = now;
    rec.owner = owner->GetGUID();
    rec.account = account;
    rec.map = owner->GetMapId();
    rec.tag = tag && std::string(tag) == "prep" ? "prep" : "supply";
    g_runs[low] = std::move(rec);
    if (BotAI* ai = Services::Registry().ai(BotId(low)))
        ai->enter_manual(BotAI::OwnerCommand::Stay, ObjectGuid::Empty, now, kRunTimeoutMs + kLegTimeoutMs);
    TC_LOG_INFO("playerbot.v2", "[remote_supply] {} -> {}: {} run, {} vendor(s)", owner->GetName(), bot->GetName(), g_runs[low].tag,
        g_runs[low].legs.size());
    return nullptr;
}

uint32 CancelErrands(uint32 account, uint64 only, char const* tag)
{
    uint32 stopped = 0;
    for (auto it = g_runs.begin(); it != g_runs.end();)
    {
        if (it->second.account == account && (only == 0 || it->first == only) && (!tag || std::string(it->second.tag) == tag))
        {
            Release(it->first);
            Tell(it->second.owner, it->first, "cancelled", it->second.tag);
            it = g_runs.erase(it);
            ++stopped;
        }
        else
            ++it;
    }
    return stopped;
}

void Tick(uint32 now_ms)
{
    for (auto it = g_runs.begin(); it != g_runs.end();)
    {
        auto const cur = it++;
        uint64 const low = cur->first;
        RunRec& r = cur->second;
        ObjectGuid const guid = ObjectGuid::Create<HighGuid::Player>(low);
        Player* bot = ObjectAccessor::FindConnectedPlayer(guid);
        Player* owner = ObjectAccessor::FindConnectedPlayer(r.owner);
        auto end = [&](bool ok, char const* why)
        {
            Tell(r.owner, low, ok ? (why && *why ? fmt::format("done:{}", why) : std::string("done")) : fmt::format("failed:{}", why ? why : ""), r.tag);
            TC_LOG_INFO("playerbot.v2", "[remote_supply] bot {} run {} {}", low, ok ? "done" : "failed", why ? why : "");
            Release(low);
            g_runs.erase(cur);
        };
        if (!bot || !Services::SessionMgr().IsHeadless(guid) || !Services::HasIntents(BotId(low)))
        {
            end(false, "offline");
            continue;
        }
        if (!bot->IsInWorld() || bot->GetMapId() != r.map || !bot->IsAlive() || bot->IsInCombat() || bot->IsInFlight())
        {
            end(false, "state");
            continue;
        }
        bool const returning = r.run.phase == RunPhase::Return;
        if (returning && (!owner || !owner->IsInWorld() || owner->GetMapId() != r.map))
        {
            end(true, "away");
            continue;
        }
        float dist = 0.0f;
        float gx = 0, gy = 0, gz = 0;
        if (returning)
        {
            gx = owner->GetPositionX(); gy = owner->GetPositionY(); gz = owner->GetPositionZ();
        }
        else if (r.run.leg < r.legs.size())
        {
            Leg const& leg = r.legs[r.run.leg];
            gx = leg.vendor.x; gy = leg.vendor.y; gz = leg.vendor.z;
        }
        dist = bot->GetExactDist(gx, gy, gz);
        uint32 const leg_before = r.run.leg;
        switch (AdvanceRun(r.run, now_ms, dist))
        {
            case RunAction::Move:
                Push(bot, MoveToIntent{ gx, gy, gz, /*run=*/true });
                if (r.run.phase == RunPhase::Return && !r.told_return)
                {
                    r.told_return = true;
                    Tell(r.owner, low, "returning", r.tag);
                }
                else if (r.run.phase == RunPhase::ToVendor && r.told_leg != r.run.leg && r.run.leg < r.legs.size())
                {
                    r.told_leg = r.run.leg;
                    Tell(r.owner, low, fmt::format("walking:{}", r.legs[r.run.leg].vendor.creature), r.tag);
                }
                break;
            case RunAction::Buy:
                BuyLeg(bot, r.legs[r.run.leg], r.owner, r.tag);
                break;
            case RunAction::Check:
                CheckLeg(bot, r.legs[leg_before], r.owner, r.tag);
                break;
            case RunAction::Done:
                end(true, r.run.reason);
                break;
            case RunAction::Fail:
                end(false, r.run.reason);
                break;
            default:
                break;
        }
    }
}

void OnSessionLogout(uint32 account)
{
    g_tokens.Forget(account);
    g_req_gate.Forget(account);
    g_act_gate.Forget(account);
    g_plans.erase(account);
    for (auto it = g_runs.begin(); it != g_runs.end();)
    {
        if (it->second.account == account)
        {
            Release(it->first);
            it = g_runs.erase(it);
        }
        else
            ++it;
    }
}

} // namespace Playerbot::V2::RemoteSupply
