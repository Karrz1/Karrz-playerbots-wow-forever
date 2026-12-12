#include "GuildOrders.h"

#include "PlayerCraftOrders.h"
#include "../Bot/BotIntent.h"
#include "../Bot/BotIntentEmitter.h"
#include "../Bot/BotRegistry.h"
#include "../Bot/GuildOrder.h"
#include "../Services.h"
#include "../Threading/IntentQueue.h"
#include "OwnerRegistry.h"

#include "Config.h"
#include "GameTime.h"
#include "DB2Stores.h"
#include "AsyncCallbackProcessor.h"
#include "DatabaseEnv.h"
#include "GameObjectData.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "Log.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SharedDefines.h"
#include "CreatureData.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "World.h"

#include <algorithm>
#include <fmt/format.h>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Playerbot::V2::GuildOrders {
namespace {

namespace go = ::Playerbot::V2::GuildOrder;

constexpr std::uint32_t kMailWaitMs = 15000;
constexpr std::uint32_t kMaxRange = 3000;   // yards: a farm spot further than this on the bot's map is not planned

struct Order
{
    std::uint64_t bot = 0;
    ObjectGuid player;
    std::string player_name;
    std::uint32_t item = 0;
    std::uint32_t want = 0;
    std::uint32_t map = 0;
    std::vector<go::Spot> spots;
    std::unordered_set<std::uint32_t> nodes;   // node entries that give the item
    std::unordered_set<std::uint32_t> mobs;    // creature entries that drop it (a hunt order: no node gives it, or none the bot can pick)
    std::size_t spot = 0;
    std::uint32_t started_ms = 0;
    std::uint32_t last_gain_ms = 0;
    std::uint32_t spot_since_ms = 0;
    std::uint32_t offline_since_ms = 0;
    std::uint32_t last_have = 0;
    std::uint32_t mail_ms = 0;
    std::uint32_t before_mail = 0;
    bool mailing = false;
};

struct Inbox { ObjectGuid player, bot; std::string text; };

std::mutex g_mutex;                                 // guards g_orders (read by rules and the API on other threads) and g_inbox
std::unordered_map<std::uint64_t, Order> g_orders;  // bot guid counter -> its order (one per bot)
std::vector<Inbox> g_inbox;
// The loot lookup of an order runs on the world database's async worker, not on the world thread (creature_loot_template has no index
// on Item: a full table walk). World thread only, like Handle and Plan.
QueryCallbackProcessor g_queries;
std::unordered_set<std::uint64_t> g_planning;      // bots whose order waits for its loot lookup (guarded by g_mutex)

bool Enabled()
{
    return sConfigMgr->GetBoolDefault("Playerbot.GuildOrders.Enable", false, true);
}

std::uint32_t MaxCount()
{
    return std::uint32_t(std::clamp(sConfigMgr->GetIntDefault("Playerbot.GuildOrders.MaxCount", 100, true), 1, 1000));
}

bool Push(Player const* bot, auto body)
{
    BotId const id = bot->GetGUID().GetCounter();
    IntentQueue* q = Services::Registry().intents(id);
    IntentId* next = Services::Registry().next_intent_id(id);
    if (!q || !next)
        return false;
    BotIntentEmitter emit(q, id, /*source*/ 0, next);
    return emit.emit(WrapForIntentBody(std::move(body)));
}

void Say(Player const* bot, std::string const& to, std::string text)
{
    TC_LOG_INFO("playerbot.v2", "[guild_order] {} tells {}: {}", bot->GetName(), to, text);
    Push(bot, WhisperIntent{ to, std::move(text) });
}

std::string Link(std::uint32_t entry)
{
    ItemTemplate const* t = sObjectMgr->GetItemTemplate(entry);
    return t ? fmt::format("[{}]", t->GetName(sWorld->GetDefaultDbcLocale())) : fmt::format("item {}", entry);
}

std::string LowerName(ItemTemplate const& t)
{
    std::string s = t.GetName(sWorld->GetDefaultDbcLocale());
    for (char& c : s)
        if (c >= 'A' && c <= 'Z')
            c = char(c - 'A' + 'a');
    return s;
}

// The item a name stands for: an exact name first, then the shortest name that starts with it, then the shortest that holds it.
std::uint32_t FindItemByName(std::string const& name)
{
    std::uint32_t best = 0;
    int best_rank = 4;
    std::size_t best_len = 0;
    for (auto const& [entry, t] : sObjectMgr->GetItemTemplateStore())
    {
        std::string const n = LowerName(t);
        int const rank = n == name ? 1 : n.rfind(name, 0) == 0 ? 2 : n.find(name) != std::string::npos ? 3 : 4;
        if (rank == 4)
            continue;
        if (rank < best_rank || (rank == best_rank && (n.size() < best_len || (n.size() == best_len && entry < best))))
        {
            best = entry;
            best_rank = rank;
            best_len = n.size();
        }
    }
    return best;
}

std::string ZoneName(Player const* bot, go::Spot const& s)
{
    if (!bot->GetMap())
        return "the wild";
    std::uint32_t const zone = bot->GetMap()->GetZoneId(bot->GetPhaseShift(), s.x, s.y, s.z);
    if (AreaTableEntry const* a = sAreaTableStore.LookupEntry(zone))
        return a->AreaName[sWorld->GetDefaultDbcLocale()];
    return "the wild";
}

// The herb and ore nodes (a chest locked by Herbalism or Mining) whose loot holds the item, with the skill each asks for.
struct NodeKind { std::uint32_t entry = 0; std::uint16_t skill = 0; std::uint32_t req = 0; };

std::vector<NodeKind> NodeKindsForLoot(std::unordered_set<std::uint32_t> const& loot_ids)
{
    std::vector<NodeKind> out;
    if (loot_ids.empty())
        return out;
    for (auto const& [entry, gt] : sObjectMgr->GetGameObjectTemplates())
    {
        if (gt.type != GAMEOBJECT_TYPE_CHEST || !loot_ids.count(gt.GetLootId()))
            continue;
        LockEntry const* lock = sLockStore.LookupEntry(gt.GetLockId());
        if (!lock)
            continue;
        for (std::uint8_t li = 0; li < MAX_LOCK_CASE; ++li)
        {
            if (lock->Type[li] != LOCK_KEY_SKILL)
                continue;
            SkillType const sk = SkillByLockType(LockType(lock->Index[li]));
            if (sk != SKILL_HERBALISM && sk != SKILL_MINING)
                continue;
            out.push_back({ entry, std::uint16_t(sk), std::uint32_t(lock->Skill[li]) });
            break;
        }
    }
    return out;
}

// The same for one item, read straight from the database: the dev command's (PickTestPair) synchronous path.
std::vector<NodeKind> NodeKindsFor(std::uint32_t item)
{
    std::unordered_set<std::uint32_t> loot_ids;
    if (QueryResult r = WorldDatabase.PQuery(
            "SELECT CAST(Entry AS UNSIGNED) FROM gameobject_loot_template WHERE ItemType = 0 AND Item = {}", item))
        do loot_ids.insert(std::uint32_t(r->Fetch()[0].GetUInt64()));
        while (r->NextRow());
    return NodeKindsForLoot(loot_ids);
}

// Of those, the ones the bot can pick now. `skill_low` is set when such nodes exist but all of them ask for more skill than the bot
// has (the lowest skill they ask for).
struct Nodes { std::unordered_set<std::uint32_t> entries; std::uint32_t skill_low = 0; std::uint16_t skill = 0; };

Nodes UsableNodes(Player const* bot, std::vector<NodeKind> const& kinds)
{
    Nodes out;
    std::uint32_t lowest_missing = 0;
    for (NodeKind const& k : kinds)
    {
        std::uint16_t const have = bot->GetSkillValue(k.skill);
        out.skill = k.skill;
        if (have > 0 && have >= k.req)
            out.entries.insert(k.entry);
        else if (lowest_missing == 0 || k.req < lowest_missing)
            lowest_missing = std::max<std::uint32_t>(k.req, 1u);
    }
    if (out.entries.empty())
        out.skill_low = lowest_missing;
    return out;
}

std::vector<go::Spot> FarmSpots(Player const* bot, std::unordered_set<std::uint32_t> const& entries)
{
    std::vector<go::Spawn> spawns;
    for (auto const& [low, d] : sObjectMgr->GetAllGameObjectData())
        if (d.mapId == bot->GetMapId() && entries.count(d.id))
            spawns.push_back({ d.spawnPoint.GetPositionX(), d.spawnPoint.GetPositionY(), d.spawnPoint.GetPositionZ() });
    return go::PickSpots(spawns, bot->GetPositionX(), bot->GetPositionY(), float(kMaxRange));
}

// ---- Hunting: the creatures that drop the item ----------------------------------------------------------------------------------
// A drop counts when it comes at least kMinDropChance of kills, and only the creatures giving at least a quarter of the best one's
// chance are hunted (a bot asked for Linen Cloth hunts the humanoids that drop it often, not every creature with a rare reference roll).
constexpr float kMinDropChance = 0.03f;
constexpr std::uint32_t kHuntOverLevel = 2;   // creatures more than this above the bot are too strong to farm alone

// Drop chance (0..1) from a loot row: Chance 0 in a group is an equal share of the group, unknown here: a conservative 0.3.
float DropChance(float chance, std::uint32_t group)
{
    if (chance > 0.f)
        return std::min(chance, 100.f) / 100.f;
    return group ? 0.3f : 1.0f;
}

// The level a creature spawns at, read as Creature::ApplyLevelScaling does (the Classic range of the spawn, then of the entry, then
// ContentTuning), the way Bot/World/ZonePicker.cpp reads it. 0 when unknown.
std::uint32_t SpawnLevel(ObjectGuid::LowType spawn_id, CreatureData const& data, CreatureTemplate const& t)
{
    std::pair<std::uint8_t, std::uint8_t> const* classic = sObjectMgr->GetCreatureClassicSpawnLevel(spawn_id);
    if (!classic)
        classic = sObjectMgr->GetCreatureClassicLevel(data.id);
    if (classic)
        return std::max<std::uint32_t>(classic->first, classic->second);
    if (CreatureDifficulty const* cd = t.GetDifficulty(DIFFICULTY_NONE))
        if (Optional<ContentTuningLevels> lv = sDB2Manager.GetContentTuningData(cd->ContentTuningID, {}); lv && lv->MinLevel > 0)
            return std::uint32_t(std::max<int>(lv->MinLevel, lv->MaxLevel));
    return 0;
}

struct Hunt
{
    std::unordered_set<std::uint32_t> mobs;   // the creature entries hunted
    std::vector<go::Spot> spots;
    std::string mob_name;                     // the best dropper, for the reply
    bool too_strong = false;                  // droppers exist on the bot's map, all above its level
};

// `drops` is creature loot id -> chance of the item per kill.
Hunt PlanHunt(Player const* bot, std::unordered_map<std::uint32_t, float> const& drops)
{
    Hunt h;
    if (drops.empty())
        return h;
    // creature entry -> chance, through every difficulty's loot id
    std::unordered_map<std::uint32_t, float> by_entry;
    float best = 0.f;
    for (auto const& [entry, ct] : sObjectMgr->GetCreatureTemplates())
        for (auto const& [diff, cd] : ct.difficultyStore)
        {
            auto const d = cd.LootID ? drops.find(cd.LootID) : drops.end();
            if (d == drops.end() || d->second < kMinDropChance)
                continue;
            float& c = by_entry[entry];
            c = std::max(c, d->second);
            best = std::max(best, c);
        }
    if (by_entry.empty())
        return h;
    FactionTemplateEntry const* mine = bot->GetFactionTemplateEntry();
    std::uint32_t const max_level = bot->GetLevel() + kHuntOverLevel;
    std::vector<go::Spawn> spawns;
    std::unordered_map<std::uint32_t, std::uint32_t> spawns_of;
    for (auto const& [spawn_id, data] : sObjectMgr->GetAllCreatureData())
    {
        if (data.mapId != bot->GetMapId())
            continue;
        auto const e = by_entry.find(data.id);
        if (e == by_entry.end() || e->second < best * 0.25f)
            continue;
        CreatureTemplate const* t = sObjectMgr->GetCreatureTemplate(data.id);
        if (!t || t->Classification != CreatureClassifications::Normal || t->type == CREATURE_TYPE_CRITTER)
            continue;
        FactionTemplateEntry const* ft = sFactionTemplateStore.LookupEntry(t->faction);
        if (!ft || !mine || !(ft->IsHostileTo(mine) || mine->IsHostileTo(ft)))
            continue;
        std::uint32_t const level = SpawnLevel(spawn_id, data, *t);
        if (!level)
            continue;
        if (level > max_level)
        {
            h.too_strong = true;
            continue;
        }
        spawns.push_back({ data.spawnPoint.GetPositionX(), data.spawnPoint.GetPositionY(), data.spawnPoint.GetPositionZ() });
        h.mobs.insert(data.id);
        ++spawns_of[data.id];
    }
    h.spots = go::PickSpots(spawns, bot->GetPositionX(), bot->GetPositionY(), float(kMaxRange));
    if (h.spots.empty())
    {
        h.mobs.clear();
        return h;
    }
    // the reply names the creature with the most spawns among the hunted
    std::uint32_t top = 0, top_n = 0;
    for (auto const& [entry, n] : spawns_of)
        if (n > top_n || (n == top_n && entry < top))
        {
            top = entry;
            top_n = n;
        }
    if (CreatureTemplate const* t = sObjectMgr->GetCreatureTemplate(top))
        h.mob_name = t->Name;
    return h;
}

bool KnowsRecipeFor(Player const* bot, std::uint32_t item)
{
    for (auto const& [spell, state] : bot->GetSpellMap())
    {
        if (state.state == PLAYERSPELL_REMOVED || state.disabled)
            continue;
        SpellInfo const* si = sSpellMgr->GetSpellInfo(spell, DIFFICULTY_NONE);
        if (!si)
            continue;
        for (SpellEffectInfo const& eff : si->GetEffects())
            if (eff.Effect == SPELL_EFFECT_CREATE_ITEM && eff.ItemType == item)
                return true;
    }
    return false;
}

void Plan(ObjectGuid player_guid, ObjectGuid bot_guid, std::uint32_t item, std::uint32_t want, QueryResult rows);

void Handle(Inbox const& in, std::uint32_t now_ms)
{
    Player* player = ObjectAccessor::FindConnectedPlayer(in.player);
    Player* bot = ObjectAccessor::FindConnectedPlayer(in.bot);
    if (!player || !bot)
        return;
    std::string const to = player->GetName();
    go::Request const req = go::ParseRequest(in.text, MaxCount());
    if (req.type == go::Kind::None)
        return;
    std::uint64_t const id = bot->GetGUID().GetCounter();

    go::Who who;
    who.enabled = Enabled();
    who.bot_owned = Services::Owners().GetOwner(id).account_id != 0;
    who.bot_in_group = bot->GetGroup() != nullptr;
    who.bot_guild = bot->GetGuildId();
    who.player_guild = player->GetGuildId();
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        auto it = g_orders.find(id);
        who.busy_for_other = it != g_orders.end() && it->second.player != in.player;
        if (req.type == go::Kind::List && go::Refusal(who) == nullptr)
        {
            if (it == g_orders.end())
                Say(bot, to, "I'm not working on an order.");
            else
                Say(bot, to, fmt::format("Working on {} for you: {} of {} so far.", Link(it->second.item),
                                         std::min(bot->GetItemCount(it->second.item, false), it->second.want), it->second.want));
            return;
        }
        if (req.type == go::Kind::Cancel && go::Refusal(who) == nullptr)
        {
            if (it == g_orders.end())
                Say(bot, to, "I'm not working on an order.");
            else
            {
                g_orders.erase(it);
                Say(bot, to, "Ok, I stopped your order.");
            }
            return;
        }
    }
    if (char const* why = go::Refusal(who))
    {
        std::string_view const w = why;
        if (w == "disabled")
            return;   // a server without guild orders: the bot ignores the word like any other chatter
        Say(bot, to, w == "owned"     ? "Sorry, I only take orders from the player I belong to."
                   : w == "not_guild" ? "I only take orders from my own guild."
                   : w == "in_group"  ? "I'm busy with my group right now, ask me later."
                                      : "I'm already working on an order for someone else.");
        return;
    }

    std::uint32_t const item = req.item_entry ? req.item_entry : FindItemByName(req.name);
    ItemTemplate const* t = item ? sObjectMgr->GetItemTemplate(item) : nullptr;
    if (!t)
    {
        Say(bot, to, "I don't know that item. Send me a link to it.");
        return;
    }
    if (t->GetBonding() == BIND_ON_ACQUIRE || t->GetBonding() == BIND_QUEST)
    {
        Say(bot, to, fmt::format("{} binds when picked up, I can't give it to you.", Link(item)));
        return;
    }

    std::uint32_t const want = req.count;
    std::uint32_t const have = bot->GetItemCount(item, false);
    if (have >= want)
    {
        Order o;
        o.bot = id;
        o.player = in.player;
        o.player_name = to;
        o.item = item;
        o.want = want;
        o.map = bot->GetMapId();
        o.started_ms = o.last_gain_ms = o.spot_since_ms = now_ms;
        o.last_have = have;
        Say(bot, to, fmt::format("I already have {} x{}, mailing them to you.", Link(item), want));
        TC_LOG_INFO("playerbot.v2", "[guild_order] {} takes {} x{} for {} from its bags", bot->GetName(), item, want, to);
        std::lock_guard<std::mutex> lock(g_mutex);
        g_orders[id] = std::move(o);
        return;
    }

    // Where the item comes from: a herb or ore node (gameobject loot), a creature's drop (its own loot or one reference level down).
    // The first SELECT names every column: the result set refuses two columns with the same name (Chance twice crashed dev 12-08).
    // Read on the database's async worker; Plan finishes the order on the world thread when the rows are in.
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (!g_planning.insert(id).second)
            return;   // the bot is still looking up its last order word
    }
    std::string const sql = fmt::format(
        "SELECT 0 AS src, CAST(Entry AS UNSIGNED) AS entry, Chance AS chance, CAST(GroupId AS UNSIGNED) AS grp, Chance AS ref_chance, CAST(GroupId AS UNSIGNED) AS ref_grp "
        "FROM gameobject_loot_template WHERE ItemType = 0 AND Item = {0} "
        "UNION ALL SELECT 1, CAST(Entry AS UNSIGNED), Chance, CAST(GroupId AS UNSIGNED), Chance, CAST(GroupId AS UNSIGNED) "
        "FROM creature_loot_template WHERE ItemType = 0 AND Item = {0} "
        "UNION ALL SELECT 2, CAST(l.Entry AS UNSIGNED), l.Chance, CAST(l.GroupId AS UNSIGNED), rl.Chance, CAST(rl.GroupId AS UNSIGNED) "
        "FROM creature_loot_template l JOIN reference_loot_template rl ON rl.Entry = l.Item AND rl.ItemType = 0 "
        "WHERE l.ItemType = 1 AND rl.Item = {0}", item);
    ObjectGuid const player_guid = in.player, bot_guid = in.bot;
    g_queries.AddCallback(WorldDatabase.AsyncQuery(sql.c_str()).WithCallback(
        [player_guid, bot_guid, item, want](QueryResult r) { Plan(player_guid, bot_guid, item, want, r); }));
}

// The second half of an order word: the loot rows are in. Gather, make, hunt, or say why not.
void Plan(ObjectGuid player_guid, ObjectGuid bot_guid, std::uint32_t item, std::uint32_t want, QueryResult rows)
{
    std::uint64_t const id = bot_guid.GetCounter();
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_planning.erase(id);
    }
    Player* player = ObjectAccessor::FindConnectedPlayer(player_guid);
    Player* bot = ObjectAccessor::FindConnectedPlayer(bot_guid);
    if (!player || !bot || bot->GetGroup())
        return;
    std::string const to = player->GetName();
    std::uint32_t const now_ms = GameTime::GetGameTimeMS();
    std::uint32_t const have = bot->GetItemCount(item, false);

    std::unordered_set<std::uint32_t> go_loot;
    std::unordered_map<std::uint32_t, float> creature_loot;   // loot id -> chance per kill
    if (rows)
        do
        {
            Field* f = rows->Fetch();
            std::uint32_t const kind = std::uint32_t(f[0].GetUInt64());
            std::uint32_t const loot = std::uint32_t(f[1].GetUInt64());
            // a reference row: the reference's own roll (0 = always) times the item's chance inside the reference
            float const ref_roll = f[2].GetFloat() > 0.f ? std::min(f[2].GetFloat(), 100.f) / 100.f : 1.f;
            float const chance = kind == 2 ? ref_roll * DropChance(f[4].GetFloat(), std::uint32_t(f[5].GetUInt64()))
                                           : DropChance(f[2].GetFloat(), std::uint32_t(f[3].GetUInt64()));
            if (kind == 0)
                go_loot.insert(loot);
            else
            {
                float& c = creature_loot[loot];
                c = std::min(1.f, c + chance);   // a direct row and a reference roll of one table add up
            }
        } while (rows->NextRow());

    Order o;
    o.bot = id;
    o.player = player_guid;
    o.player_name = to;
    o.item = item;
    o.want = want;
    o.map = bot->GetMapId();
    o.started_ms = o.last_gain_ms = o.spot_since_ms = now_ms;
    o.last_have = have;

    Nodes const n = UsableNodes(bot, NodeKindsForLoot(go_loot));
    if (!n.entries.empty())
    {
        o.nodes = n.entries;
        o.spots = FarmSpots(bot, n.entries);
        if (o.spots.empty())
        {
            Say(bot, to, fmt::format("There's nowhere on this continent near me where I can gather {}.", Link(item)));
            return;
        }
        Say(bot, to, fmt::format("On it: {} x{}. I have {}, I'll gather the rest in {} and mail them to you.", Link(item), want, have,
                                 ZoneName(bot, o.spots.front())));
    }
    else if (KnowsRecipeFor(bot, item))
    {
        // made, not gathered: the craft order code does it with what the bot carries and mails it
        PlayerCraftOrders::Order(player, bot, fmt::format("craft |hitem:{}|h[x]|h x{}", item, want - have));
        return;
    }
    else
    {
        Hunt h = PlanHunt(bot, creature_loot);
        if (h.spots.empty())
        {
            if (n.skill_low)
                Say(bot, to, fmt::format("I need {} {} skill to gather {}, I'm not there yet.", n.skill_low,
                                         n.skill == SKILL_MINING ? "Mining" : "Herbalism", Link(item)));
            else if (h.too_strong)
                Say(bot, to, fmt::format("What drops {} around here is too strong for me to farm alone.", Link(item)));
            else
                Say(bot, to, fmt::format("I can't get {} yet. I can gather herbs and ore, hunt for drops, or make things I know the "
                                         "recipe for.", Link(item)));
            return;
        }
        o.mobs = std::move(h.mobs);
        o.spots = std::move(h.spots);
        Say(bot, to, fmt::format("On it: {} x{}. I have {}, I'll hunt {} in {} for the rest and mail them to you.", Link(item), want, have,
                                 h.mob_name.empty() ? std::string("for it") : h.mob_name, ZoneName(bot, o.spots.front())));
    }

    TC_LOG_INFO("playerbot.v2", "[guild_order] {} takes {} x{} for {} (has {}, {} spots, {} node kinds, {} creature kinds)", bot->GetName(),
                item, want, to, have, o.spots.size(), o.nodes.size(), o.mobs.size());
    std::lock_guard<std::mutex> lock(g_mutex);
    g_orders[id] = std::move(o);
}

// Pushes the mails for `o.want` of the item. False: nothing could be sent.
bool MailOut(Player* bot, Order& o, std::uint32_t now_ms)
{
    std::uint32_t left = o.want;
    std::uint32_t sent = 0;
    o.before_mail = bot->GetItemCount(o.item, false);
    for (Item* it : bot->GetItemListByEntry(o.item, false))
    {
        if (!left)
            break;
        if (it->IsSoulBound())
            continue;
        std::uint32_t const n = std::min(left, it->GetCount());
        if (Push(bot, MailSendItemIntent{ o.player_name, it->GetGUID(), n, 0, 0, "Your guild order", "Gathered for you." }))
        {
            left -= n;
            sent += n;
        }
    }
    o.mailing = sent > 0;
    o.mail_ms = now_ms;
    return sent > 0;
}

} // namespace

bool IsOrderText(std::string const& text)
{
    if (!Enabled())
        return false;
    std::size_t i = text.find_first_not_of(" \t");
    if (i == std::string::npos || text.size() - i < 5)
        return false;
    std::string w = text.substr(i, 6);
    for (char& c : w)
        if (c >= 'A' && c <= 'Z')
            c = char(c - 'A' + 'a');
    return w.rfind("order", 0) == 0 && (w.size() == 5 || w[5] == ' ');
}

void Submit(ObjectGuid player, ObjectGuid bot, std::string const& text)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_inbox.size() < 256)
        g_inbox.push_back({ player, bot, text });
}

void Tick(std::uint32_t now_ms)
{
    std::vector<Inbox> inbox;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        inbox.swap(g_inbox);
    }
    for (Inbox const& in : inbox)
        Handle(in, now_ms);
    g_queries.ProcessReadyCallbacks();

    std::lock_guard<std::mutex> lock(g_mutex);
    for (auto it = g_orders.begin(); it != g_orders.end();)
    {
        Order& o = it->second;
        Player* bot = ObjectAccessor::FindConnectedPlayer(ObjectGuid::Create<HighGuid::Player>(o.bot));
        Player* player = ObjectAccessor::FindConnectedPlayer(o.player);
        auto tell = [&](std::string const& text) {
            if (bot && player)
                Say(bot, o.player_name, text);
            TC_LOG_INFO("playerbot.v2", "[guild_order] bot {} for {}: {}", o.bot, o.player_name, text);
        };

        if (o.mailing)
        {
            std::uint32_t const have = bot ? bot->GetItemCount(o.item, false) : 0;
            std::uint32_t const gone = o.before_mail > have ? o.before_mail - have : 0;
            if (bot && gone >= o.want)
            {
                tell(fmt::format("Done: mailed you {} x{}.", Link(o.item), o.want));
                it = g_orders.erase(it);
                continue;
            }
            if (now_ms - o.mail_ms > kMailWaitMs)
            {
                tell(fmt::format("I have your {} but the mail failed. Ask me with \"order\" again, or trade me.", Link(o.item)));
                it = g_orders.erase(it);
                continue;
            }
            ++it;
            continue;
        }

        go::State s;
        s.want = o.want;
        s.online = bot != nullptr;
        s.now_ms = now_ms;
        s.started_ms = o.started_ms;
        s.spot = o.spot;
        s.spots = o.spots.size();
        if (bot)
        {
            o.offline_since_ms = 0;
            s.have = bot->GetItemCount(o.item, false);
            if (s.have > o.last_have)
                o.last_gain_ms = now_ms;
            o.last_have = s.have;
            // the order is for this continent: a bot that left it (a boat, a hearth to another capital) gives up the spots
            if (bot->GetMapId() != o.map && !o.spots.empty() && s.have < o.want)
            {
                tell(fmt::format("I had to leave for another continent, so I stopped gathering {} ({} of {}).", Link(o.item),
                                 s.have, o.want));
                it = g_orders.erase(it);
                continue;
            }
        }
        else if (o.offline_since_ms == 0)
            o.offline_since_ms = now_ms ? now_ms : 1u;
        s.last_gain_ms = o.last_gain_ms;
        s.spot_since_ms = o.spot_since_ms;
        s.offline_since_ms = o.offline_since_ms;
        switch (go::Next(s))
        {
            case go::Step::Deliver:
                if (!bot || !MailOut(bot, o, now_ms))
                {
                    tell(fmt::format("I have your {} x{} but couldn't mail it. Trade me and I'll hand it over.", Link(o.item), o.want));
                    it = g_orders.erase(it);
                    continue;
                }
                break;
            case go::Step::NextSpot:
                ++o.spot;
                o.spot_since_ms = now_ms;
                TC_LOG_INFO("playerbot.v2", "[guild_order] bot {} item {}: spot {} gave nothing for a while, next spot", o.bot, o.item, o.spot);
                break;
            case go::Step::EndNoSource:
                tell(fmt::format("I couldn't find more {} ({} of {}). Order ended, I keep what I have for you: ask me again later.",
                                 Link(o.item), s.have, o.want));
                it = g_orders.erase(it);
                continue;
            case go::Step::EndTimeout:
                tell(fmt::format("I'm giving up on {} for now ({} of {}).", Link(o.item), s.have, o.want));
                it = g_orders.erase(it);
                continue;
            case go::Step::EndGone:
                TC_LOG_INFO("playerbot.v2", "[guild_order] bot {} stayed offline, order for {} dropped", o.bot, o.player_name);
                it = g_orders.erase(it);
                continue;
            case go::Step::Farm:
                break;
        }
        ++it;
    }
}

bool Holds(std::uint64_t bot_low, std::uint32_t item_entry)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    auto it = g_orders.find(bot_low);
    return it != g_orders.end() && it->second.item == item_entry;
}

bool FarmSpot(std::uint64_t bot_low, std::uint32_t map_id, float& x, float& y, float& z)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    auto it = g_orders.find(bot_low);
    if (it == g_orders.end() || it->second.mailing || it->second.map != map_id || it->second.spot >= it->second.spots.size())
        return false;
    go::Spot const& s = it->second.spots[it->second.spot];
    x = s.x;
    y = s.y;
    z = s.z;
    return true;
}

bool IsOrderNode(std::uint64_t bot_low, std::uint32_t go_entry)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    auto it = g_orders.find(bot_low);
    return it != g_orders.end() && it->second.nodes.count(go_entry) != 0;
}

bool IsOrderMob(std::uint64_t bot_low, std::uint32_t creature_entry)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    auto it = g_orders.find(bot_low);
    return it != g_orders.end() && !it->second.mailing && it->second.mobs.count(creature_entry) != 0;
}

std::string Describe(std::uint64_t bot_low)
{
    Player* bot = ObjectAccessor::FindConnectedPlayer(ObjectGuid::Create<HighGuid::Player>(bot_low));
    std::lock_guard<std::mutex> lock(g_mutex);
    auto it = g_orders.find(bot_low);
    if (it == g_orders.end())
        return "no order";
    Order const& o = it->second;
    std::string where = "bags/craft";
    if (o.spot < o.spots.size())
        where = fmt::format("spot {}/{} ({:.0f},{:.0f},{:.0f}) map {}", o.spot + 1, o.spots.size(), o.spots[o.spot].x, o.spots[o.spot].y,
                            o.spots[o.spot].z, o.map);
    float dist = -1.0f;
    if (bot && o.spot < o.spots.size() && bot->GetMapId() == o.map)
        dist = bot->GetExactDist2d(o.spots[o.spot].x, o.spots[o.spot].y);
    return fmt::format("item {} {} of {} for {}, {}, bot {:.0f} y from it, {}, running {} s, last new item {} s ago",
                       o.item, bot ? std::min(bot->GetItemCount(o.item, false), o.want) : 0u, o.want, o.player_name, where, dist,
                       o.mailing ? "mailing" : "working", (GameTime::GetGameTimeMS() - o.started_ms) / 1000u,
                       (GameTime::GetGameTimeMS() - o.last_gain_ms) / 1000u);
}

std::vector<std::uint64_t> OrderBots()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    std::vector<std::uint64_t> out;
    for (auto const& [bot, o] : g_orders)
        out.push_back(bot);
    return out;
}

bool PickTestPair(std::uint32_t item, std::string& bot_name, std::string& requester_name, std::string& why)
{
    // No herb or ore node gives the item: any free guild bot will do, its order word plans the hunt (or says why it can't).
    std::vector<NodeKind> const kinds = NodeKindsFor(item);
    bool const hunt = kinds.empty();
    std::vector<Player*> online;
    {
        std::shared_lock<std::shared_mutex> lock(*HashMapHolder<Player>::GetLock());
        for (auto const& [guid, p] : ObjectAccessor::GetPlayers())
            if (p && p->IsInWorld())
                online.push_back(p);
    }
    std::uint32_t gatherers = 0, in_guild = 0;
    for (Player* b : online)
    {
        std::uint64_t const id = b->GetGUID().GetCounter();
        if (!Services::Registry().has(id) || Services::Owners().GetOwner(id).account_id != 0 || b->GetGroup() || !b->IsAlive()
            || !b->GetMap() || b->GetMap()->Instanceable())
            continue;
        Nodes const n = hunt ? Nodes{} : UsableNodes(b, kinds);
        if (!hunt && n.entries.empty())
            continue;
        ++gatherers;
        if (!b->GetGuildId())
            continue;
        ++in_guild;
        Player* mate = nullptr;
        for (Player* m : online)
            if (m != b && m->GetGuildId() == b->GetGuildId())
            {
                mate = m;
                break;
            }
        if (!mate || (!hunt && FarmSpots(b, n.entries).empty()))
            continue;
        bot_name = b->GetName();
        requester_name = mate->GetName();
        return true;
    }
    why = hunt ? fmt::format("{} free world bots, {} of them in a guild, none with an online guild mate", gatherers, in_guild)
               : fmt::format("{} free world bots can gather it, {} of them in a guild, none with an online guild mate and a patch on its continent",
                             gatherers, in_guild);
    return false;
}

std::uint32_t Pending()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    return std::uint32_t(g_orders.size());
}

} // namespace Playerbot::V2::GuildOrders
