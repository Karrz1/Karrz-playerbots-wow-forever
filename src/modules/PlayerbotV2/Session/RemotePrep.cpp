// SPDX-License-Identifier: GPL-2.0-or-later
// RemotePrep - see RemotePrep.h for the wire format and the rules.

#include "RemotePrep.h"

#include "AddonRemoteAccess.h"
#include "RemoteCamp.h"
#include "RemoteSupply.h"
#include "Api/ClassicSupplies.h"
#include "Api/RemoteInventoryRules.h"
#include "Api/RemotePrepRules.h"
#include "Fleet/PlayerCraftOrders.h"
#include "Services.h"
#include "Util/ConfigReader.h"

#include "GameTime.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "WorldSession.h"

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <map>
#include <optional>

namespace Playerbot::V2::RemotePrep {

namespace {

namespace RI = ::Playerbot::V2::RemoteInventory;
namespace CS = ::Playerbot::Classic;
using AddonRemote::Access;

constexpr char const* kReq        = "PREP_REQ";
constexpr char const* kResp       = "PREP_RESP";
constexpr char const* kRun        = "PREP_RUN";
constexpr char const* kRunResp    = "PREP_RUN_RESP";
constexpr char const* kCancel     = "PREP_CANCEL";
constexpr char const* kCancelResp = "PREP_CANCEL_RESP";

constexpr uint32 kRankTries = 3;   // ranks tried with the vendor search per kind (best usable first)

RI::TokenLedger g_tokens(64);
RI::RateGate    g_req_gate(2, 1000);
RI::RateGate    g_act_gate(4, 1000);

// The supply family of each kind (Api/ClassicSupplies.cpp): the ranks the restock gives bots and that count here.
constexpr std::array<char const*, kKinds> kFamily{ "Food", "Water", "Healing Potion", "Mana Potion", "Bandage" };

// The hand tools of the professions (the same items the bots' station show and the setup pipeline use: State_Idle.cpp
// SkillupToolEntry, BotSetupPipeline.cpp grant_tool), by skill line.
struct ToolOf { uint32 skill; uint32 item; };
constexpr std::array<ToolOf, 4> kTools{ { { 164, 5956 },    // Blacksmithing: Blacksmith Hammer
                                          { 202, 6219 },    // Engineering: Arclight Spanner
                                          { 186, 2901 },    // Mining: Mining Pick
                                          { 393, 7005 } } };// Skinning: Skinning Knife

uint64 ParseU64(std::vector<std::string> const& f, size_t i)
{
    return i < f.size() ? std::strtoull(f[i].c_str(), nullptr, 10) : 0;
}

// What the bot needs to buy one kind: the best rank its level allows and it can use, that a vendor of this map sells.
struct Buy
{
    uint32 item = 0;
    uint32 stack = 1;
    std::optional<RemoteSupply::Stop> stop;
};

// One bot, read for the rules.
struct BotRead
{
    Facts facts;
    Report report;
    std::array<Buy, kKinds> buy{};
    std::optional<RemoteSupply::Stop> repairer;
    std::vector<ToolOf> tools_missing;
};

uint32 Carried(Player* bot, CS::SupplyFamily const& fam)
{
    uint32 n = 0;
    for (CS::SupplyRank const& r : fam.ranks)
        if (r.min_level <= bot->GetLevel())
            n += bot->GetItemCount(r.item, false);
    return n;
}

Buy FindBuy(Player* bot, CS::SupplyFamily const& fam)
{
    Buy b;
    uint32 tries = 0;
    for (auto it = fam.ranks.rbegin(); it != fam.ranks.rend() && tries < kRankTries; ++it)
    {
        if (it->min_level > bot->GetLevel())
            continue;
        ItemTemplate const* t = sObjectMgr->GetItemTemplate(it->item);
        if (!t || bot->CanUseItem(t) != EQUIP_ERR_OK)
            continue;
        ++tries;
        if (std::optional<RemoteSupply::Stop> s = RemoteSupply::VendorStop(bot, it->item))
        {
            b.item = it->item;
            b.stack = std::max<uint32>(t->GetMaxStackSize(), 1);
            b.stop = std::move(s);
            return b;
        }
    }
    return b;
}

BotRead Read(Player* bot, RemoteCamp::Summary const& camp)
{
    BotRead r;
    Facts& f = r.facts;
    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
    {
        Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
        if (!item)
            continue;
        uint32 const max = *item->m_itemData->MaxDurability;
        if (!max)
            continue;
        uint32 const cur = *item->m_itemData->Durability;
        f.durability_pct = std::min<uint8>(f.durability_pct, uint8(100 * cur / max));
        f.broken = f.broken || cur == 0;
        f.repair_cost += item->CalculateDurabilityRepairCost(bot, 1.0f);
    }
    f.free_slots = bot->GetFreeInventorySlotCount(ItemSearchLocation::Inventory);
    f.copper = bot->GetMoney();
    uint8 const cls = bot->GetClass();
    for (size_t i = 0; i < kKinds; ++i)
    {
        CS::SupplyFamily const* fam = CS::FindSupplyFamily(kFamily[i]);
        if (!fam)
            continue;
        f.have[i] = Carried(bot, *fam);
        bool const for_class = CS::SupplyFamilyForClass(*fam, cls);
        if (Kind(i) == Kind::Drink || Kind(i) == Kind::ManaPot)
            f.uses_mana = f.uses_mana || for_class;
        if (Kind(i) == Kind::Bandage)
            f.first_aid = for_class && bot->HasSkill(CS::SUPPLY_SKILL_FIRST_AID);
    }
    auto const& cfg = Services::Config();
    uint8 const min_dur = cfg.remote_prep_min_durability();
    // the vendor search (pathfinder) only for what is short
    if (f.broken || f.durability_pct < min_dur)
    {
        r.repairer = RemoteSupply::RepairStop(bot);
        f.repairer = r.repairer.has_value();
    }
    for (size_t i = 0; i < kKinds; ++i)
    {
        if (!Wanted(f, Kind(i)) || f.have[i] >= kWants[i].low)
            continue;
        if (CS::SupplyFamily const* fam = CS::FindSupplyFamily(kFamily[i]))
        {
            r.buy[i] = FindBuy(bot, *fam);
            f.sold[i] = r.buy[i].stop.has_value();
        }
    }
    for (ToolOf const& t : kTools)
        if (bot->HasSkill(t.skill) && !bot->HasItemCount(t.item, 1, false))
            r.tools_missing.push_back(t);
    f.tools_missing = uint32(r.tools_missing.size());
    auto m = camp.missing_by_bot.find(bot->GetGUID().GetCounter());
    f.camp_missing = m != camp.missing_by_bot.end() ? m->second : 0;
    r.report = Assess(f, min_dur, cfg.remote_prep_min_free_slots());
    return r;
}

std::vector<RemoteSupply::Stop> StopsOf(BotRead const& r)
{
    std::vector<RemoteSupply::Stop> out;
    if (r.report.order.repair && r.repairer)
        out.push_back(*r.repairer);
    for (size_t i = 0; i < kKinds && out.size() < kMaxStops; ++i)
        if (uint32 const n = r.report.order.buy[i]; n && r.buy[i].stop)
        {
            RemoteSupply::Stop s = *r.buy[i].stop;
            for (uint32 left = n; left; )   // the buy intent takes one stack at a time
            {
                uint32 const k = std::min(left, r.buy[i].stack);
                s.items.emplace_back(r.buy[i].item, k);
                left -= k;
            }
            out.push_back(std::move(s));
        }
    return out;
}

// ---- PREP_REQ ------------------------------------------------------------------------------------------------------------
void HandleReq(WorldSession* sess, uint32 seq, std::vector<std::string> const& f, AddonRemote::Wire const& wire)
{
    uint32 const page = std::max<uint32>(1, uint32(ParseU64(f, 0)));
    if (!g_req_gate.Allow(sess->GetAccountId(), GameTime::GetGameTimeMS()))
        return wire.send(sess, seq, kResp, { RI::Answer::Busy });
    if (!Services::Initialized() || !Services::Config().remote_enable())
        return wire.send(sess, seq, kResp, { RI::Answer::Off });
    Player* me = sess->GetPlayer();
    if (!me || !me->IsInWorld())
        return wire.send(sess, seq, kResp, { RI::Answer::BadArgs });

    RemoteCamp::Summary const camp = RemoteCamp::Summarize(sess);
    std::optional<RemoteSupply::PlanSummary> const plan = RemoteSupply::LastPlan(sess->GetAccountId());
    std::vector<Access> const bots = AddonRemote::OwnOnlineBots(sess);

    CampFacts cf;
    cf.fire = camp.fire;
    if (plan)
    {
        cf.plan_known = true;
        cf.plan_supply = plan->supply;
        cf.plan_unmet = plan->unmet;
        cf.wanted = uint32(plan->spells.size());
        for (uint32 spell : plan->spells)
            if (std::find(camp.placed_spells.begin(), camp.placed_spells.end(), spell) != camp.placed_spells.end())
                ++cf.wanted_placed;
    }

    std::vector<std::string> recs;
    std::vector<std::string> bot_recs;
    for (Access const& a : bots)
    {
        Player* bot = a.bot;
        uint64 const low = a.guid.GetCounter();
        BotRead const r = Read(bot, camp);
        Facts const& fa = r.facts;
        if (Any(r.report, Mark::Fetch))
            ++cf.bots_fetch;
        if (Any(r.report, Mark::You))
            ++cf.bots_you;
        std::string marks;
        for (Mark m : r.report.marks)
            marks.push_back(MarkChar(m));
        char const* tag = RemoteSupply::RunningTag(low);
        bot_recs.push_back(fmt::format("B,{},{},{},{},{},{},{},{},{},{}", low, marks, fa.durability_pct, fa.repair_cost, fa.free_slots,
            fa.copper, tag ? tag : "-", PlayerCraftOrders::PendingFor(low), fa.camp_missing, r.report.gold));
        for (size_t i = 0; i < kKinds; ++i)
        {
            if (!Wanted(fa, Kind(i)))
                continue;
            Buy const& b = r.buy[i];
            bot_recs.push_back(fmt::format("H,{},{},{},{},{},{},{},{},{:.0f}", low, KindWord(Kind(i)), fa.have[i], kWants[i].low,
                kWants[i].stock, b.item, r.report.order.buy[i], b.stop ? b.stop->creature : 0,
                b.stop ? bot->GetExactDist(b.stop->x, b.stop->y, b.stop->z) : 0.0f));
        }
        if (r.repairer)
            bot_recs.push_back(fmt::format("R,{},{},{:.0f}", low, r.repairer->creature,
                bot->GetExactDist(r.repairer->x, r.repairer->y, r.repairer->z)));
        for (ToolOf const& t : r.tools_missing)
            bot_recs.push_back(fmt::format("T,{},{},{}", low, t.skill, t.item));
    }
    for (auto const& [low, spell] : camp.jobs)
        bot_recs.push_back(fmt::format("J,{},{}", low, spell));

    CampState const state = Decide(cf);
    recs.push_back(fmt::format("C,{},{},{},{},{},{},{},{},{},{}", camp.fire_entry, camp.limit, camp.placed, plan ? plan->id : 0,
        plan ? plan->age_ms / 1000 : 0, plan ? plan->lines : 0, cf.plan_supply, cf.plan_unmet, cf.wanted, cf.wanted_placed));
    if (plan)
        for (uint32 spell : plan->spells)
            recs.push_back(fmt::format("W,{},{}", spell,
                std::find(camp.placed_spells.begin(), camp.placed_spells.end(), spell) != camp.placed_spells.end() ? 1 : 0));
    for (std::string& s : bot_recs)
        recs.push_back(wire.escape(s));
    AddonRemote::SendPaged(sess, seq, wire, kResp, { "ok", CampWord(state) }, {}, page, recs);
}

// ---- PREP_RUN ------------------------------------------------------------------------------------------------------------
void HandleRun(WorldSession* sess, uint32 seq, std::vector<std::string> const& f, AddonRemote::Wire const& wire)
{
    std::string const token = !f.empty() ? f[0].substr(0, 32) : std::string();
    uint64 const only = ParseU64(f, 1);
    bool const supply = ParseU64(f, 2) != 0;
    auto reply = [&](char const* answer, uint32 started, std::string const& detail)
    {
        wire.send(sess, seq, kRunResp, { wire.escape(token), answer, std::to_string(started), wire.escape(detail) });
    };
    uint32 const account = sess->GetAccountId();
    if (!g_act_gate.Allow(account, GameTime::GetGameTimeMS()))
        return reply(RI::Answer::Busy, 0, "");
    if (!Services::Initialized() || !Services::Config().remote_enable())
        return reply(RI::Answer::Off, 0, "");
    Player* me = sess->GetPlayer();
    if (!me || !me->IsInWorld())
        return reply(RI::Answer::BadArgs, 0, "");
    if (!g_tokens.Claim(account, token))
        return reply(RI::Answer::Dup, 0, "");

    std::vector<Access> bots;
    if (only)
    {
        Access const a = AddonRemote::ResolveBot(sess, only);
        if (a.answer || !a.bot)
            return reply(a.answer ? a.answer : RI::Answer::Offline, 0, "");
        bots.push_back(a);
    }
    else
        bots = AddonRemote::OwnOnlineBots(sess);

    RemoteCamp::Summary const camp;   // the camp check only reports (y), it orders nothing: not scanned for a run
    uint32 started = 0;
    std::string skipped;
    auto skip = [&](uint64 low, char const* why) { skipped += fmt::format("{}{}:{}", skipped.empty() ? "" : ";", low, why); };
    for (Access const& a : bots)
    {
        uint64 const low = a.guid.GetCounter();
        if (char const* why = AddonRemote::BotStateBlock(a.bot))
        {
            skip(low, why);
            continue;
        }
        if (RemoteSupply::Running(low))
        {
            skip(low, RI::Answer::State);
            continue;
        }
        BotRead const r = Read(a.bot, camp);
        std::vector<RemoteSupply::Stop> stops = StopsOf(r);
        std::array<uint32, kKinds> stacks{};
        for (size_t i = 0; i < kKinds; ++i)
            stacks[i] = r.buy[i].stack;
        if (!stops.empty() && SlotsFor(r.report.order, stacks) > r.facts.free_slots)
        {
            // nothing is bought into a full bag; the repair alone still goes
            stops.erase(std::remove_if(stops.begin(), stops.end(), [](RemoteSupply::Stop const& s) { return !s.repair; }), stops.end());
            skip(low, "room");
        }
        if (supply)
            for (RemoteSupply::Stop& s : RemoteSupply::PlanStops(account, low))
                stops.push_back(std::move(s));
        if (stops.empty())
            continue;   // nothing it can fetch (its y marks stay in PREP_REQ)
        if (char const* why = RemoteSupply::StartErrand(me, account, a.bot, std::move(stops), "prep"))
        {
            skip(low, why);
            continue;
        }
        ++started;
    }
    TC_LOG_INFO("playerbot.v2", "[remote_prep] {}: prepare for adventure, {} run(s), skipped {}", me->GetName(), started,
        skipped.empty() ? "-" : skipped);
    reply(started ? RI::Answer::Ok : RI::Answer::Refused, started, skipped);
}

void HandleCancel(WorldSession* sess, uint32 seq, std::vector<std::string> const& f, AddonRemote::Wire const& wire)
{
    std::string const token = !f.empty() ? f[0].substr(0, 32) : std::string();
    uint32 const account = sess->GetAccountId();
    if (!g_act_gate.Allow(account, GameTime::GetGameTimeMS()))
        return wire.send(sess, seq, kCancelResp, { wire.escape(token), RI::Answer::Busy, "0" });
    uint32 const stopped = RemoteSupply::CancelErrands(account, ParseU64(f, 1), "prep");
    wire.send(sess, seq, kCancelResp, { wire.escape(token), stopped ? RI::Answer::Ok : RI::Answer::State, std::to_string(stopped) });
}

} // namespace

bool Handles(std::string const& mtype)
{
    return mtype == kReq || mtype == kRun || mtype == kCancel;
}

void Dispatch(WorldSession* sess, uint32 seq, std::string const& mtype, std::vector<std::string> const& fields,
              AddonRemote::Wire const& wire)
{
    if (!sess || !wire.send || !wire.escape)
        return;
    RemoteSupply::UseWire(wire);   // the prep runs' events
    if (mtype == kReq)
        HandleReq(sess, seq, fields, wire);
    else if (mtype == kRun)
        HandleRun(sess, seq, fields, wire);
    else if (mtype == kCancel)
        HandleCancel(sess, seq, fields, wire);
}

void OnSessionLogout(uint32 account)
{
    g_tokens.Forget(account);
    g_req_gate.Forget(account);
    g_act_gate.Forget(account);
    // the runs are the camp supply's (RemoteSupply::OnSessionLogout ends them)
}

} // namespace Playerbot::V2::RemotePrep
