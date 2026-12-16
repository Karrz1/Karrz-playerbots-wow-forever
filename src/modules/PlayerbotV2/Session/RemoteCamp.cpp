// SPDX-License-Identifier: GPL-2.0-or-later
// RemoteCamp - see RemoteCamp.h for the wire format and the rules.

#include "RemoteCamp.h"
#include "RemoteSupply.h"

#include "AddonRemoteAccess.h"
#include "Api/RemoteCampRules.h"
#include "Api/RemoteInventoryRules.h"
#include "Bot/BotAI.h"
#include "Bot/BotIntent.h"
#include "Bot/BotIntentEmitter.h"
#include "Bot/BotRegistry.h"
#include "Fleet/PlayerCraftOrders.h"
#include "Services.h"
#include "Session/BotSessionMgr.h"
#include "Threading/IntentQueue.h"
#include "Util/ConfigReader.h"

#include "CellImpl.h"
#include "ClassicCampPlacements.h"
#include "Creature.h"
#include "GameObject.h"
#include "GameTime.h"
#include "GridNotifiersImpl.h"
#include "ItemTemplate.h"
#include "Log.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "WorldSession.h"

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <list>
#include <map>
#include <set>
#include <unordered_map>

namespace Playerbot::V2::RemoteCamp {

namespace {

namespace RI = ::Playerbot::V2::RemoteInventory;
using AddonRemote::Access;

constexpr char const* kCampReq     = "CAMP_REQ";
constexpr char const* kCampResp    = "CAMP_RESP";
constexpr char const* kCampAct     = "CAMP_ACT";
constexpr char const* kCampActResp = "CAMP_ACT_RESP";

constexpr uint32 kErrorShownMs = 120000;   // a failed job shows as Error this long

// World thread only (add-on messages and the module's world update): no locks.
RI::TokenLedger g_tokens(64);
RI::RateGate    g_req_gate(4, 1000);
RI::RateGate    g_act_gate(4, 1000);
AddonRemote::Wire g_wire;   // the send helpers, kept from the last message for the job events

// ---- catalog -----------------------------------------------------------------------------------------------------------
struct Entry
{
    uint32 spell = 0;
    uint32 object = 0;               // gameobject (kind f, c) or creature (kind r) the spell summons
    char kind = 'f';
    uint32 skill = 0;                // SkillLineAbility of the spell, 0 = none
    std::array<uint32, 2> replaces{};
    uint32 replaces_npc = 0;         // or the camp feature creature it may be placed over (the Repair Bot over a Reagent Bot)
    bool realm = false;              // the server can make the object on this realm
    std::vector<uint32> kits;        // items whose use casts the spell
    uint32 cast_ms = 0;
};

// As the placement script decides them (classic_spell_camp_feature_placement): a camp feature creature is alive and was made by
// one of the placement spells, and a feature that summons a creature the server cannot make (no template, or a model without
// creature_model_info) is refused there, so it is not offered here either.
bool IsCampFeatureCreature(Creature const* creature)
{
    return creature->IsAlive() && ClassicCamp::FindCampPlacement(*creature->m_unitData->CreatedBySpell);
}

bool CanMakeCreature(uint32 entry)
{
    CreatureTemplate const* creature = sObjectMgr->GetCreatureTemplate(entry);
    if (!creature || !creature->GetFirstValidModel())
        return false;
    for (CreatureModel const& model : creature->Models)
        if (model.CreatureDisplayID && !sObjectMgr->GetCreatureModelInfo(model.CreatureDisplayID))
            return false;
    return true;
}

uint32 SkillOf(uint32 spell)
{
    auto const bounds = sSpellMgr->GetSkillLineAbilityMapBounds(spell);
    return bounds.first != bounds.second ? uint32(bounds.first->second->SkillLine) : 0u;
}

std::vector<Entry> BuildCatalog()
{
    std::unordered_map<uint32, std::vector<uint32>> kits_of;   // spell -> items that cast it on use
    for (auto const& [id, tpl] : sObjectMgr->GetItemTemplateStore())
        for (ItemEffectEntry const* e : tpl.Effects)
            if (e && e->TriggerType == ITEM_SPELLTRIGGER_ON_USE && e->SpellID > 0)
                kits_of[uint32(e->SpellID)].push_back(id);

    std::vector<Entry> out;
    auto finish = [&](Entry& e, SpellInfo const* si)
    {
        e.skill = SkillOf(e.spell);
        if (auto it = kits_of.find(e.spell); it != kits_of.end())
            e.kits = it->second;
        e.cast_ms = si ? si->CalcCastTime() : 0u;
        out.push_back(std::move(e));
    };

    // The camp features: the placement script's own table.
    for (ClassicCamp::CampPlacement const& p : ClassicCamp::CampPlacements)
    {
        Entry e;
        e.spell = p.SpellId;
        e.replaces = p.Replaces;
        e.replaces_npc = p.ReplacesNpc;
        SpellInfo const* si = sSpellMgr->GetSpellInfo(p.SpellId, DIFFICULTY_NONE);
        if (si)
            for (SpellEffectInfo const& eff : si->GetEffects())
            {
                if (eff.Effect == SPELL_EFFECT_TRANS_DOOR && eff.MiscValue > 0)
                {
                    e.object = uint32(eff.MiscValue);
                    e.realm = sObjectMgr->GetGameObjectTemplate(e.object) != nullptr;
                    break;
                }
                if (eff.Effect == SPELL_EFFECT_SUMMON && eff.MiscValue > 0)
                {
                    e.kind = 'r';
                    e.object = uint32(eff.MiscValue);
                    e.realm = CanMakeCreature(e.object);
                    break;
                }
            }
        finish(e, si);
    }

    // The campfires: a spell a player can have (a profession's, or one an item casts) that summons an object whose spell focus is
    // the campfire.
    sSpellMgr->ForEachSpellInfo([&](SpellInfo const* si)
    {
        if (si->Difficulty != DIFFICULTY_NONE || ClassicCamp::FindCampPlacement(si->Id))
            return;
        for (SpellEffectInfo const& eff : si->GetEffects())
        {
            if (eff.Effect != SPELL_EFFECT_TRANS_DOOR || eff.MiscValue <= 0)
                continue;
            GameObjectTemplate const* go = sObjectMgr->GetGameObjectTemplate(uint32(eff.MiscValue));
            if (!go || go->GetSpellFocusType() != ClassicCamp::SPELL_FOCUS_CAMPFIRE_TYPE)
                continue;
            if (!SkillOf(si->Id) && kits_of.find(si->Id) == kits_of.end())
                return;
            Entry e;
            e.spell = si->Id;
            e.object = uint32(eff.MiscValue);
            e.kind = 'c';
            e.realm = true;
            finish(e, si);
            return;
        }
    });
    std::sort(out.begin(), out.end(), [](Entry const& a, Entry const& b)
    {
        return a.kind != b.kind ? a.kind == 'c' : a.spell < b.spell;   // campfires first
    });
    TC_LOG_INFO("playerbot.v2", "[remote_camp] catalog: {} camp spells", out.size());
    return out;
}

std::vector<Entry> const& Catalog()
{
    static std::vector<Entry> const catalog = BuildCatalog();   // built on the world thread at the first request
    return catalog;
}

Entry const* FindEntry(uint32 spell)
{
    for (Entry const& e : Catalog())
        if (e.spell == spell)
            return &e;
    return nullptr;
}

// ---- the fire you stand at ---------------------------------------------------------------------------------------------
struct Fire
{
    GameObject* go = nullptr;
    uint32 spell = 0;
    int32 limit = 0;    // features it allows (0: no limit, a world campfire)
    int32 placed = 0;
};

// As the placement script counts it (classic_spell_camp_feature_placement::CheckCast).
Fire FireNear(Player* me)
{
    Fire f;
    Trinity::GameObjectFocusCheck check(me, ClassicCamp::SPELL_FOCUS_CAMPFIRE_TYPE);
    Trinity::GameObjectSearcher<Trinity::GameObjectFocusCheck> searcher(me, f.go, check);
    Cell::VisitGridObjects(me, searcher, ClassicCamp::CAMPFIRE_RANGE);
    if (!f.go)
        return f;
    f.spell = f.go->GetSpellId();
    if (SpellInfo const* si = f.spell ? sSpellMgr->GetSpellInfo(f.spell, DIFFICULTY_NONE) : nullptr; si && !si->GetEffects().empty())
        f.limit = si->GetEffect(EFFECT_0).CalcValue();
    std::list<GameObject*> objects;
    f.go->GetGameObjectListWithEntryInGrid(objects, 0, ClassicCamp::CAMP_FEATURE_RANGE);
    for (GameObject const* o : objects)
        if (o->isSpawned() && ClassicCamp::FindCampPlacement(o->GetSpellId()))
            ++f.placed;
    // the Reagent Bot, Repair Bot and Seed Hybridizer are creatures
    std::list<Creature*> creatures;
    f.go->GetCreatureListWithEntryInGrid(creatures, 0, ClassicCamp::CAMP_FEATURE_RANGE);
    for (Creature const* c : creatures)
        if (IsCampFeatureCreature(c))
            ++f.placed;
    return f;
}

bool StandsAt(Fire const& f, Entry const& e)
{
    if (!f.go || !e.object)
        return false;
    if (e.kind == 'c')
        return f.go->GetEntry() == e.object;
    if (e.kind == 'r')
        return f.go->FindNearestCreature(e.object, ClassicCamp::CAMP_FEATURE_RANGE, true) != nullptr;
    GameObject const* go = f.go->FindNearestGameObject(e.object, ClassicCamp::CAMP_FEATURE_RANGE);
    return go && go->isSpawned();
}

bool ReplacesOneAt(Fire const& f, Entry const& e)
{
    if (!f.go)
        return false;
    for (uint32 r : e.replaces)
        if (r)
            if (GameObject const* old = f.go->FindNearestGameObject(r, ClassicCamp::CAMP_FEATURE_RANGE); old && old->GetSpellId())
                return true;
    if (e.replaces_npc)
        if (Creature const* old = f.go->FindNearestCreature(e.replaces_npc, ClassicCamp::CAMP_FEATURE_RANGE); old && IsCampFeatureCreature(old))
            return true;
    return false;
}

// ---- jobs ----------------------------------------------------------------------------------------------------------------
struct JobRec
{
    Job job;
    uint32 spell = 0;
    Entry const* entry = nullptr;
    uint32 kit = 0;            // used instead of casting when the bot does not know the spell
    ObjectGuid owner;
    uint32 account = 0;
    uint32 map = 0;
    float x = 0, y = 0, z = 0;
    bool told_moving = false;
};

struct Failure
{
    uint32 spell = 0;
    char const* reason = "";
    uint32 at_ms = 0;
};

std::map<uint64, JobRec> g_jobs;       // bot guid low -> its job (one at a time)
std::map<uint64, Failure> g_failed;    // bot guid low -> its last failed job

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

void Tell(ObjectGuid owner, uint64 bot, std::string const& detail)
{
    if (!g_wire.push)
        return;
    if (Player* me = ObjectAccessor::FindConnectedPlayer(owner); me && me->GetSession())
        g_wire.push(me->GetSession(), "info", std::to_string(bot), "camp", detail);
}

void Release(uint64 bot_low)
{
    if (BotAI* ai = Services::Registry().ai(BotId(bot_low)))
        ai->exit_manual();
}

// ---- status --------------------------------------------------------------------------------------------------------------
struct Missing
{
    bool tools_ok = true;
    std::vector<std::pair<uint32, uint32>> reagents;   // item, missing count
};

Missing MissingFor(Player* bot, SpellInfo const* si)
{
    Missing m;
    if (!si)
        return m;
    for (size_t i = 0; i < si->Reagent.size(); ++i)
    {
        if (si->Reagent[i] <= 0 || si->ReagentCount[i] <= 0)
            continue;
        uint32 const have = bot->GetItemCount(uint32(si->Reagent[i]), false);
        if (have < uint32(si->ReagentCount[i]))
            m.reagents.emplace_back(uint32(si->Reagent[i]), uint32(si->ReagentCount[i]) - have);
    }
    for (int32 t : si->Totem)
        if (t > 0 && bot->GetItemCount(uint32(t), false) == 0)
            m.tools_ok = false;
    for (uint16 c : si->TotemCategory)
        if (c && !bot->HasItemTotemCategory(c))
            m.tools_ok = false;
    return m;
}

uint32 KitCarried(Player* bot, Entry const& e)
{
    for (uint32 kit : e.kits)
        if (bot->GetItemCount(kit, false) > 0)
            return kit;
    return 0;
}

struct BotView
{
    Verdict verdict;
    bool shown = false;        // the bot knows it, carries a kit, or has a job / an error for it
    uint32 kit = 0;            // the kit it would use (does not know the spell)
    float distance = 0.0f;
    std::string missing;       // item:count;...
};

BotView ViewOf(Player* me, Player* bot, Entry const& e, Fire const& fire, std::set<uint32> const& craftable, uint32 now_ms)
{
    BotView v;
    uint64 const low = bot->GetGUID().GetCounter();
    SpellInfo const* si = sSpellMgr->GetSpellInfo(e.spell, DIFFICULTY_NONE);
    Facts f;
    auto job = g_jobs.find(low);
    f.job_running = job != g_jobs.end() && job->second.spell == e.spell;
    f.vendor_run = RemoteSupply::Running(low);
    auto failed = g_failed.find(low);
    f.job_failed = failed != g_failed.end() && failed->second.spell == e.spell && now_ms - failed->second.at_ms < kErrorShownMs;
    f.realm_has = e.realm && si;
    bool const knows = bot->HasSpell(e.spell);
    v.kit = knows ? 0 : KitCarried(bot, e);
    f.knows = knows || v.kit;
    f.placed_here = StandsAt(fire, e);
    Missing const m = MissingFor(bot, si);
    f.tools_ok = m.tools_ok;
    f.reagents_ok = m.reagents.empty();
    f.reagents_craftable = !m.reagents.empty() && std::all_of(m.reagents.begin(), m.reagents.end(),
        [&](auto const& r) { return craftable.count(r.first) != 0; });
    f.is_campfire = e.kind == 'c';
    f.fire_near_you = fire.go != nullptr;
    f.fire_has_room = FireHasRoom(fire.limit, fire.placed, ReplacesOneAt(fire, e));
    v.distance = bot->GetMap() == me->GetMap() ? bot->GetDistance(me) : -1.0f;
    f.bot_in_reach = v.distance >= 0.0f && v.distance <= kReachYards;
    v.verdict = Decide(f);
    if (f.job_failed && v.verdict.status == Status::Error)
        v.verdict.reason = failed->second.reason;
    v.shown = f.knows || f.job_running || f.job_failed || f.vendor_run;
    for (auto const& [item, count] : m.reagents)
    {
        if (!v.missing.empty()) v.missing.push_back(';');
        v.missing += fmt::format("{}:{}", item, count);
    }
    return v;
}

// Items any of these bots can make ("craft"), for Crafting Required.
std::set<uint32> CraftableBy(std::vector<Access> const& bots)
{
    std::set<uint32> out;
    for (Access const& a : bots)
        for (::Playerbot::V2::PlayerCraft::Option const& o : PlayerCraftOrders::KnownOptions(a.bot))
            out.insert(o.item);
    return out;
}

std::string Joined(std::vector<uint32> const& v, char sep)
{
    std::string out;
    for (uint32 x : v)
    {
        if (!out.empty()) out.push_back(sep);
        out += std::to_string(x);
    }
    return out;
}

// ---- CAMP_REQ ------------------------------------------------------------------------------------------------------------
void HandleCampReq(WorldSession* sess, uint32 seq, std::vector<std::string> const& f, AddonRemote::Wire const& wire)
{
    uint32 const page = std::max<uint32>(1, f.empty() ? 1u : uint32(std::strtoul(f[0].c_str(), nullptr, 10)));
    if (!g_req_gate.Allow(sess->GetAccountId(), GameTime::GetGameTimeMS()))
        return wire.send(sess, seq, kCampResp, { RI::Answer::Busy });
    if (!Services::Initialized() || !Services::Config().remote_enable())
        return wire.send(sess, seq, kCampResp, { RI::Answer::Off });
    Player* me = sess->GetPlayer();
    if (!me || !me->IsInWorld())
        return wire.send(sess, seq, kCampResp, { RI::Answer::BadArgs });

    uint32 const now = GameTime::GetGameTimeMS();
    Fire const fire = FireNear(me);
    std::vector<Access> const bots = AddonRemote::OwnOnlineBots(sess);
    std::set<uint32> const craftable = CraftableBy(bots);

    std::vector<std::string> recs;
    if (fire.go)
        recs.push_back(fmt::format("F,{},{},{},{}", fire.go->GetEntry(), fire.spell, fire.limit, fire.placed));
    for (Entry const& e : Catalog())
    {
        SpellInfo const* si = sSpellMgr->GetSpellInfo(e.spell, DIFFICULTY_NONE);
        std::string reagents, tools;
        if (si)
        {
            for (size_t i = 0; i < si->Reagent.size(); ++i)
                if (si->Reagent[i] > 0 && si->ReagentCount[i] > 0)
                {
                    if (!reagents.empty()) reagents.push_back(';');
                    reagents += fmt::format("{}:{}", si->Reagent[i], si->ReagentCount[i]);
                }
            for (int32 t : si->Totem)
                if (t > 0) { if (!tools.empty()) tools.push_back(';'); tools += fmt::format("i{}", t); }
            for (uint16 c : si->TotemCategory)
                if (c) { if (!tools.empty()) tools.push_back(';'); tools += fmt::format("c{}", c); }
        }
        recs.push_back(wire.escape(fmt::format("K,{},{},{},{},{}:{},{},{},{},{},{}", e.spell, e.object, e.kind, e.skill, e.replaces[0],
            e.replaces[1], e.realm && si ? 1 : 0, Joined(e.kits, ';'), reagents, tools, StandsAt(fire, e) ? 1 : 0)));
        for (Access const& a : bots)
        {
            BotView const v = ViewOf(me, a.bot, e, fire, craftable, now);
            if (!v.shown)
                continue;
            recs.push_back(wire.escape(fmt::format("S,{},{},{},{},{},{:.0f}", e.spell, a.guid.GetCounter(), StatusWord(v.verdict.status),
                v.verdict.reason, v.missing, v.distance)));
        }
    }
    AddonRemote::SendPaged(sess, seq, wire, kCampResp, { "ok" }, {}, page, recs);
}

// ---- CAMP_ACT ------------------------------------------------------------------------------------------------------------
void HandleCampAct(WorldSession* sess, uint32 seq, std::vector<std::string> const& f, AddonRemote::Wire const& wire)
{
    std::string const token = !f.empty() ? f[0].substr(0, 32) : std::string();
    std::string const verb = f.size() > 1 ? f[1] : std::string();
    uint32 const spell = f.size() > 2 ? uint32(std::strtoul(f[2].c_str(), nullptr, 10)) : 0;
    uint64 bot_low = f.size() > 3 ? std::strtoull(f[3].c_str(), nullptr, 10) : 0;
    auto reply = [&](char const* answer, char const* status, std::string const& reason)
    {
        wire.send(sess, seq, kCampActResp, { wire.escape(token), answer, std::to_string(spell), std::to_string(bot_low), status,
            wire.escape(reason) });
    };
    uint32 const account = sess->GetAccountId();
    uint32 const now = GameTime::GetGameTimeMS();
    if (!g_act_gate.Allow(account, now))
        return reply(RI::Answer::Busy, "", "");
    if (!Services::Initialized() || !Services::Config().remote_enable())
        return reply(RI::Answer::Off, "", "");
    Player* me = sess->GetPlayer();
    Entry const* entry = FindEntry(spell);
    if (!me || !me->IsInWorld() || !entry || (verb != "place" && verb != "cancel"))
        return reply(RI::Answer::BadArgs, "", "");

    if (verb == "cancel")
    {
        auto it = g_jobs.find(bot_low);
        if (it == g_jobs.end() || it->second.spell != spell || it->second.account != account)
            return reply(RI::Answer::State, "", "no job");
        Release(bot_low);
        g_jobs.erase(it);
        Tell(me->GetGUID(), bot_low, fmt::format("{}:cancelled", spell));
        return reply(RI::Answer::Ok, StatusWord(Status::Available), "cancelled");
    }

    Fire const fire = FireNear(me);
    std::vector<Access> const bots = AddonRemote::OwnOnlineBots(sess);
    std::set<uint32> const craftable = CraftableBy(bots);
    Player* bot = nullptr;
    BotView view;
    if (bot_low == 0)
    {
        std::vector<Candidate> candidates;
        for (Access const& a : bots)
        {
            BotView const v = ViewOf(me, a.bot, *entry, fire, craftable, now);
            candidates.push_back(Candidate{ a.guid.GetCounter(), v.verdict.status, v.distance });
        }
        bot_low = PickBot(candidates);
        if (bot_low == 0)
            return reply(RI::Answer::Refused, StatusWord(Status::Unavailable), "no bot is ready to place it");
    }
    Access const a = AddonRemote::ResolveBot(sess, bot_low);
    if (a.answer)
        return reply(a.answer, "", "");
    if (!a.bot)
        return reply(RI::Answer::Offline, "", "");
    bot = a.bot;
    if (char const* block = AddonRemote::BotStateBlock(bot))
        return reply(block, "", "");
    if (g_jobs.count(bot_low))
        return reply(RI::Answer::State, StatusWord(Status::Preparing), "busy");
    view = ViewOf(me, bot, *entry, fire, craftable, now);
    if (view.verdict.status != Status::ReadyToPlace)
        return reply(RI::Answer::Refused, StatusWord(view.verdict.status), view.verdict.reason);
    if (!g_tokens.Claim(account, token))
        return reply(RI::Answer::Dup, "", "");

    JobRec j;
    j.job.started_ms = now;
    j.job.cast_time_ms = entry->cast_ms;
    j.spell = spell;
    j.entry = entry;
    j.kit = view.kit;
    j.owner = me->GetGUID();
    j.account = account;
    j.map = me->GetMapId();
    j.x = me->GetPositionX();
    j.y = me->GetPositionY();
    j.z = me->GetPositionZ();
    g_failed.erase(bot_low);
    g_jobs[bot_low] = j;
    // The bot stays put for the job (its follow would walk it away again); Release() hands it back to its rules.
    if (BotAI* ai = Services::Registry().ai(BotId(bot_low)))
        ai->enter_manual(BotAI::OwnerCommand::Stay, ObjectGuid::Empty, now, kMoveTimeoutMs + 30000);
    TC_LOG_INFO("playerbot.v2", "[remote_camp] {} -> {}: place {} ({:.0f} yd away)", me->GetName(), bot->GetName(), spell, view.distance);
    reply(RI::Answer::Ok, StatusWord(Status::Preparing), "");
}

// The bot's own feature from this spell now stands near it.
bool PlacedBy(Player* bot, JobRec const& j)
{
    Entry const& e = *j.entry;
    if (e.kind == 'r')
    {
        std::list<Creature*> list;
        bot->GetCreatureListWithEntryInGrid(list, e.object, ClassicCamp::CAMP_FEATURE_RANGE);
        for (Creature const* c : list)
            if (c->IsAlive() && uint32(*c->m_unitData->CreatedBySpell) == e.spell && c->GetCreatorGUID() == bot->GetGUID())
                return true;
        return false;
    }
    std::list<GameObject*> list;
    bot->GetGameObjectListWithEntryInGrid(list, e.object, ClassicCamp::CAMP_FEATURE_RANGE);
    for (GameObject const* go : list)
        if (go->isSpawned() && go->GetSpellId() == e.spell && go->GetOwnerGUID() == bot->GetGUID())
            return true;
    return false;
}

void Finish(std::map<uint64, JobRec>::iterator it, bool ok, char const* reason, uint32 now)
{
    uint64 const low = it->first;
    JobRec const& j = it->second;
    if (ok)
        Tell(j.owner, low, fmt::format("{}:placed", j.spell));
    else
    {
        g_failed[low] = Failure{ j.spell, reason, now };
        Tell(j.owner, low, fmt::format("{}:failed:{}", j.spell, reason));
    }
    TC_LOG_INFO("playerbot.v2", "[remote_camp] bot {}: place {} -> {} {}", low, j.spell, ok ? "placed" : "failed", reason);
    Release(low);
    g_jobs.erase(it);
}

} // namespace

bool Handles(std::string const& mtype)
{
    return mtype == kCampReq || mtype == kCampAct;
}

bool IsCampSpell(uint32 spell)
{
    return FindEntry(spell) != nullptr;
}

Summary Summarize(WorldSession* sess)
{
    Summary out;
    Player* me = sess ? sess->GetPlayer() : nullptr;
    if (!me || !me->IsInWorld())
        return out;
    uint32 const now = GameTime::GetGameTimeMS();
    Fire const fire = FireNear(me);
    out.fire = fire.go != nullptr;
    out.fire_entry = fire.go ? fire.go->GetEntry() : 0;
    out.limit = fire.limit;
    out.placed = fire.placed;
    std::vector<Access> const bots = AddonRemote::OwnOnlineBots(sess);
    std::set<uint32> const craftable = CraftableBy(bots);
    for (Entry const& e : Catalog())
    {
        if (fire.go && e.kind != 'c' && StandsAt(fire, e))
            out.placed_spells.push_back(e.spell);
        for (Access const& a : bots)
        {
            BotView const v = ViewOf(me, a.bot, e, fire, craftable, now);
            if (v.shown && (v.verdict.status == Status::MissingMaterials || v.verdict.status == Status::CraftingRequired))
                ++out.missing_by_bot[a.guid.GetCounter()];
        }
    }
    for (auto const& [low, j] : g_jobs)
        if (j.account == sess->GetAccountId())
            out.jobs.push_back(std::make_pair(low, j.spell));
    return out;
}

void Dispatch(WorldSession* sess, uint32 seq, std::string const& mtype, std::vector<std::string> const& fields,
              AddonRemote::Wire const& wire)
{
    if (!sess || !wire.send || !wire.escape)
        return;
    g_wire = wire;
    if (mtype == kCampReq)
        HandleCampReq(sess, seq, fields, wire);
    else if (mtype == kCampAct)
        HandleCampAct(sess, seq, fields, wire);
}

void Tick(uint32 now_ms)
{
    for (auto it = g_jobs.begin(); it != g_jobs.end();)
    {
        auto const cur = it++;
        uint64 const low = cur->first;
        JobRec& j = cur->second;
        ObjectGuid const guid = ObjectGuid::Create<HighGuid::Player>(low);
        Player* bot = ObjectAccessor::FindConnectedPlayer(guid);
        if (!bot || !Services::SessionMgr().IsHeadless(guid) || !Services::HasIntents(BotId(low)))
        {
            Finish(cur, false, "offline", now_ms);
            continue;
        }
        if (!bot->IsInWorld() || bot->GetMapId() != j.map || !bot->IsAlive() || bot->IsInCombat() || bot->IsInFlight())
        {
            Finish(cur, false, "state", now_ms);
            continue;
        }
        float const dist = bot->GetExactDist(j.x, j.y, j.z);
        switch (Advance(j.job, now_ms, dist, PlacedBy(bot, j), bot->IsNonMeleeSpellCast(false)))
        {
            case Action::Move:
                Push(bot, MoveToIntent{ j.x, j.y, j.z, /*run=*/true });
                if (!j.told_moving)
                {
                    j.told_moving = true;
                    Tell(j.owner, low, fmt::format("{}:moving", j.spell));
                }
                break;
            case Action::Cast:
                if (bot->IsMounted())
                    Push(bot, DismountIntent{});
                if (j.kit)
                    Push(bot, UseItemByEntryIntent{ j.kit, bot->GetGUID() });
                else
                    Push(bot, CastSpellIntent{ j.spell, bot->GetGUID() });
                Tell(j.owner, low, fmt::format("{}:casting", j.spell));
                break;
            case Action::Done:
                Finish(cur, true, "", now_ms);
                break;
            case Action::Fail:
                Finish(cur, false, j.job.reason, now_ms);
                break;
            default:
                break;
        }
    }
    for (auto it = g_failed.begin(); it != g_failed.end();)
        it = now_ms - it->second.at_ms > kErrorShownMs ? g_failed.erase(it) : std::next(it);
}

void OnSessionLogout(uint32 account)
{
    g_tokens.Forget(account);
    g_req_gate.Forget(account);
    g_act_gate.Forget(account);
    for (auto it = g_jobs.begin(); it != g_jobs.end();)
    {
        if (it->second.account == account)
        {
            Release(it->first);
            it = g_jobs.erase(it);
        }
        else
            ++it;
    }
}

} // namespace Playerbot::V2::RemoteCamp
