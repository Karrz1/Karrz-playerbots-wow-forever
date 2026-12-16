// SPDX-License-Identifier: GPL-2.0-or-later
// AddonRemote - see AddonRemote.h for the wire format and the rules.

#include "AddonRemote.h"
#include "AddonRemoteAccess.h"
#include "RemoteCamp.h"
#include "RemotePrep.h"
#include "RemoteSupply.h"

#include "Api/BotItemScorer.h"
#include "Api/BotTradeShop.h"
#include "Api/PlayerbotAPI.h"
#include "Api/RemoteEquipRules.h"
#include "Api/RemoteInventoryRules.h"
#include "Api/RemoteProfessionRules.h"
#include "Bot/RecipeDifficulty.h"
#include "Fleet/PlayerCraftOrders.h"
#include "Fleet/OwnerRegistry.h"
#include "Services.h"
#include "Session/BotSessionMgr.h"
#include "Util/ConfigReader.h"

#include "Bag.h"
#include "CharacterCache.h"
#include "Creature.h"
#include "DB2Stores.h"
#include "DatabaseEnv.h"
#include "GameTime.h"
#include "Group.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "Log.h"
#include "ObjectAccessor.h"
#include "ObjectGuid.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "QueryCallback.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "TradeData.h"
#include "TradePackets.h"
#include "WorldSession.h"

#include <fmt/format.h>

#include <algorithm>
#include <cstdlib>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>

namespace Playerbot::V2::AddonRemote {

namespace RI = ::Playerbot::V2::RemoteInventory;

// The pure header mirrors these engine constants; a core change must show up here, not as a wrong slot.
static_assert(RI::Engine::BAG_0 == INVENTORY_SLOT_BAG_0);
static_assert(RI::Engine::EQUIPMENT_END == EQUIPMENT_SLOT_END);
static_assert(RI::Engine::BAG_SLOT_START == INVENTORY_SLOT_BAG_START && RI::Engine::BAG_SLOT_END == INVENTORY_SLOT_BAG_END);
static_assert(RI::Engine::PACK_START == INVENTORY_SLOT_ITEM_START && RI::Engine::PACK_END == INVENTORY_SLOT_ITEM_END);
static_assert(RI::Engine::BANK_BAG_START == BANK_SLOT_BAG_START && RI::Engine::BANK_BAG_END == BANK_SLOT_BAG_END);
static_assert(RI::Engine::KEYRING_START == KEYRING_SLOT_START && RI::Engine::KEYRING_END == KEYRING_SLOT_END);

namespace {

constexpr char const* kInvReq     = "INV_REQ";
constexpr char const* kInvResp    = "INV_RESP";
constexpr char const* kInvAct     = "INV_ACT";
constexpr char const* kInvActResp = "INV_ACT_RESP";
constexpr char const* kEquipReq     = "EQUIP_REQ";
constexpr char const* kEquipResp    = "EQUIP_RESP";
constexpr char const* kEquipCmp     = "EQUIP_CMP";
constexpr char const* kEquipCmpResp = "EQUIP_CMP_RESP";
constexpr char const* kProfReq       = "PROF_REQ";
constexpr char const* kProfResp      = "PROF_RESP";
constexpr char const* kMatFind       = "MAT_FIND";
constexpr char const* kMatResp       = "MAT_RESP";
constexpr char const* kCraftPlan     = "CRAFT_PLAN";
constexpr char const* kCraftPlanResp = "CRAFT_PLAN_RESP";
constexpr char const* kCraftOrder    = "CRAFT_ORDER";
constexpr char const* kCraftOrdResp  = "CRAFT_ORDER_RESP";

constexpr uint32 kAreaBags    = 1;
constexpr uint32 kAreaBank    = 2;
constexpr uint32 kAreaKeyRing = 4;

// The panel takes at most 64 parts of 240 bytes; a page stays well under that.
constexpr size_t kPageBytes = 11000;

// World thread only (add-on messages are PROCESS_THREADUNSAFE): no locks.
RI::TokenLedger g_tokens(64);
RI::RateGate    g_act_gate(8, 1000);     // actions: 8 a second per account
RI::RateGate    g_req_gate(6, 1000);     // reads: 6 a second per account

uint64 ParseU64(std::vector<std::string> const& f, size_t i)
{
    return i < f.size() ? std::strtoull(f[i].c_str(), nullptr, 10) : 0;
}

// ---- reading -----------------------------------------------------------------------------------------------------------
std::string Bonuses(Item const* item)
{
    std::string out;
    for (int32 b : item->GetBonusListIDs())
    {
        if (!out.empty()) out.push_back(':');
        out.append(std::to_string(b));
    }
    return out;
}

uint32 ItemFlags(Item const* item)
{
    uint32 f = 0;
    if (item->IsSoulBound()) f |= 1;
    if (item->CanBeTraded(false, true)) f |= 2;
    return f;
}

} // namespace

// Records are packed into pages of about kPageBytes; the panel asks for the next page by number. Sends <head>|<page>|<pages>|<after>|
// then that page's records.
void SendPaged(WorldSession* sess, uint32 seq, Wire const& wire, char const* mtype, std::vector<std::string> head,
               std::vector<std::string> const& after, uint32 page, std::vector<std::string> const& recs)
{
    std::vector<std::pair<size_t, size_t>> pages;   // [begin, end) into recs
    size_t begin = 0, bytes = 0;
    for (size_t i = 0; i < recs.size(); ++i)
    {
        if (bytes + recs[i].size() + 1 > kPageBytes && i > begin)
        {
            pages.emplace_back(begin, i);
            begin = i;
            bytes = 0;
        }
        bytes += recs[i].size() + 1;
    }
    pages.emplace_back(begin, recs.size());
    uint32 const total = uint32(pages.size());
    uint32 const p = std::clamp<uint32>(page, 1, total);

    std::vector<std::string> fields = std::move(head);
    fields.reserve(fields.size() + 2 + after.size() + pages[p - 1].second - pages[p - 1].first);
    fields.push_back(std::to_string(p));
    fields.push_back(std::to_string(total));
    fields.insert(fields.end(), after.begin(), after.end());
    for (size_t i = pages[p - 1].first; i < pages[p - 1].second; ++i)
        fields.push_back(recs[i]);
    wire.send(sess, seq, mtype, fields);
}

namespace {

void SendPages(WorldSession* sess, uint32 seq, Wire const& wire, uint64 bot_low, char const* state, uint32 page, uint64 copper,
               uint32 free_slots, bool alt, std::vector<std::string> const& recs)
{
    SendPaged(sess, seq, wire, kInvResp, { std::to_string(bot_low), state },
        { std::to_string(copper), std::to_string(free_slots), alt ? "1" : "0" }, page, recs);
}

void SendRefusal(WorldSession* sess, uint32 seq, Wire const& wire, uint64 bot_low, char const* answer)
{
    wire.send(sess, seq, kInvResp, { std::to_string(bot_low), answer });
}

// The live inventory of a logged-in bot.
void SendLive(WorldSession* sess, uint32 seq, Wire const& wire, Player* bot, bool alt, uint32 areas, uint32 page)
{
    std::vector<std::string> recs;
    uint32 free_slots = 0;
    auto item_rec = [&](RI::Place place, Item const* item)
    {
        uint32 dur = 100;
        uint32 const dur_max = *item->m_itemData->MaxDurability;
        if (dur_max)
            dur = 100 * uint32(*item->m_itemData->Durability) / dur_max;
        recs.push_back(wire.escape(fmt::format("I,{},{},{},{},{},{},{},{},{},{},{}", place.container, place.slot,
            item->GetGUID().GetCounter(), item->GetEntry(), item->GetCount(), item->GetQuality(), item->GetItemLevel(bot),
            item->GetEnchantmentId(PERM_ENCHANTMENT_SLOT), Bonuses(item), dur, ItemFlags(item))));
    };
    auto container = [&](uint8 bag_slot, bool count_free)
    {
        Bag const* bag = bot->GetBagByPos(bag_slot);
        if (!bag)
            return;
        uint16 const code = RI::ContainerOfBagSlot(bag_slot);
        uint32 const free_here = bag->GetFreeSlots();
        if (count_free)
            free_slots += free_here;
        recs.push_back(wire.escape(fmt::format("C,{},{},{},{}", code, bag->GetEntry(), bag->GetBagSize(), free_here)));
        for (uint32 s = 0; s < bag->GetBagSize(); ++s)
            if (Item const* item = bag->GetItemByPos(uint8(s)))
                item_rec(RI::Place{ code, uint8(s) }, item);
    };

    if (areas & kAreaBags)
    {
        for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
            if (Item const* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                item_rec(RI::Place{ RI::Wire::EQUIPMENT, slot }, item);
        uint8 const pack = bot->GetInventorySlotCount();
        uint32 pack_free = 0;
        for (uint8 s = 0; s < pack; ++s)
        {
            if (Item const* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, uint8(INVENTORY_SLOT_ITEM_START + s)))
                item_rec(RI::Place{ RI::Wire::BACKPACK, s }, item);
            else
                ++pack_free;
        }
        free_slots += pack_free;
        recs.push_back(wire.escape(fmt::format("C,{},0,{},{}", RI::Wire::BACKPACK, pack, pack_free)));
        for (uint8 b = INVENTORY_SLOT_BAG_START; b < INVENTORY_SLOT_BAG_END; ++b)
            container(b, true);
    }
    else
    {
        free_slots = bot->GetFreeInventorySlotCount(ItemSearchLocation::Inventory);
    }
    if (areas & kAreaBank)
        for (uint8 b = BANK_SLOT_BAG_START; b < BANK_SLOT_BAG_END; ++b)
            container(b, false);
    if (areas & kAreaKeyRing)
        for (uint8 s = 0; s < KEYRING_SLOT_END - KEYRING_SLOT_START; ++s)
            if (Item const* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, uint8(KEYRING_SLOT_START + s)))
                item_rec(RI::Place{ RI::Wire::KEYRING, s }, item);

    SendPages(sess, seq, wire, bot->GetGUID().GetCounter(), "live", page, bot->GetMoney(), free_slots, alt, recs);
}

// The stored inventory of a character that is not logged in as a bot: read only, from the character database, asynchronously.
// Containers are found by their item guid (character_inventory.bag), their size from the item template.
void SendSaved(WorldSession* sess, uint32 seq, Wire const& wire, ObjectGuid guid, bool alt, uint32 areas, uint32 page)
{
    uint64 const low = guid.GetCounter();
    std::string const sql = fmt::format(
        "SELECT c.money, ci.bag, ci.slot, ci.item, ii.itemEntry, ii.count, ii.flags FROM characters c "
        "LEFT JOIN character_inventory ci ON ci.guid = c.guid LEFT JOIN item_instance ii ON ii.guid = ci.item WHERE c.guid = {}", low);
    sess->GetQueryProcessor().AddCallback(CharacterDatabase.AsyncQuery(sql.c_str()).WithCallback(
        [sess, seq, wire, low, alt, areas, page](QueryResult result)
    {
        if (!result)
        {
            SendRefusal(sess, seq, wire, low, RI::Answer::Auth);   // deleted since
            return;
        }
        struct Row { uint64 bag; uint8 slot; uint64 item; uint32 entry; uint32 count; uint32 flags; };
        std::vector<Row> rows;
        uint64 money = 0;
        do
        {
            Field* f = result->Fetch();
            money = f[0].GetUInt64();
            if (f[3].IsNull() || f[4].IsNull())
                continue;
            rows.push_back(Row{ f[1].GetUInt64(), f[2].GetUInt8(), f[3].GetUInt64(), f[4].GetUInt32(), f[5].GetUInt32(), f[6].GetUInt32() });
        } while (result->NextRow());

        std::map<uint64, uint8> bag_slot_of;   // container item guid -> the slot it sits in on the character
        for (Row const& r : rows)
            if (r.bag == 0 && RI::ContainerOfBagSlot(r.slot) != 0xFFFF)
                bag_slot_of[r.item] = r.slot;

        auto wanted = [areas](RI::Area a)
        {
            switch (a)
            {
                case RI::Area::Bank:    return (areas & kAreaBank) != 0;
                case RI::Area::KeyRing: return (areas & kAreaKeyRing) != 0;
                default:                return (areas & kAreaBags) != 0;
            }
        };
        std::vector<std::string> recs;
        uint32 free_slots = 0;
        std::map<uint16, uint32> used;           // container -> items in it
        for (Row const& r : rows)
        {
            std::optional<RI::Place> place;
            if (r.bag == 0)
                place = RI::FromEngine(RI::EnginePos{ INVENTORY_SLOT_BAG_0, r.slot });
            else if (auto it = bag_slot_of.find(r.bag); it != bag_slot_of.end())
                place = RI::Place{ RI::ContainerOfBagSlot(it->second), r.slot };
            if (!place || !wanted(RI::AreaOf(place->container)))
                continue;
            ++used[place->container];
            ItemTemplate const* proto = sObjectMgr->GetItemTemplate(r.entry);
            uint32 const quality = proto ? uint32(proto->GetQuality()) : 0;
            uint32 const flags = (r.flags & ITEM_FIELD_FLAG_SOULBOUND) ? 1u : 0u;
            recs.push_back(wire.escape(fmt::format("I,{},{},{},{},{},{},,,,,{}", place->container, place->slot, r.item, r.entry, r.count,
                quality, flags)));
        }
        if (areas & kAreaBags)
        {
            // Classic 1.60 backpack: 16 slots (Player::GetInventorySlotCount needs the live player; stored characters use the base).
            uint32 const pack = 16;
            uint32 const pack_free = pack > used[RI::Wire::BACKPACK] ? pack - used[RI::Wire::BACKPACK] : 0;
            free_slots += pack_free;
            recs.push_back(wire.escape(fmt::format("C,{},0,{},{}", RI::Wire::BACKPACK, pack, pack_free)));
        }
        for (auto const& [item_guid, bag_slot] : bag_slot_of)
        {
            uint16 const code = RI::ContainerOfBagSlot(bag_slot);
            if (!wanted(RI::AreaOf(code)))
                continue;
            uint32 entry = 0;
            for (Row const& r : rows)
                if (r.item == item_guid) { entry = r.entry; break; }
            ItemTemplate const* proto = sObjectMgr->GetItemTemplate(entry);
            uint32 const size = proto ? proto->GetContainerSlots() : 0;
            uint32 const free_here = size > used[code] ? size - used[code] : 0;
            if (RI::AreaOf(code) == RI::Area::Bags)
                free_slots += free_here;
            recs.push_back(wire.escape(fmt::format("C,{},{},{},{}", code, entry, size, free_here)));
        }
        SendPages(sess, seq, wire, low, "saved", page, money, free_slots, alt, recs);
    }));
}

void HandleInvReq(WorldSession* sess, uint32 seq, std::vector<std::string> const& f, Wire const& wire)
{
    uint64 const bot_low = ParseU64(f, 0);
    uint32 areas = uint32(ParseU64(f, 1)) & (kAreaBags | kAreaBank | kAreaKeyRing);
    if (!areas) areas = kAreaBags;
    uint32 const page = std::max<uint32>(1, uint32(ParseU64(f, 2)));
    if (!g_req_gate.Allow(sess->GetAccountId(), GameTime::GetGameTimeMS()))
    {
        SendRefusal(sess, seq, wire, bot_low, RI::Answer::Busy);
        return;
    }
    Access a = ResolveBot(sess, bot_low);
    if (a.answer)
    {
        SendRefusal(sess, seq, wire, bot_low, a.answer);
        return;
    }
    if (a.bot)
        SendLive(sess, seq, wire, a.bot, a.alt, areas, page);
    else if (ObjectAccessor::FindConnectedPlayer(a.guid))
        SendRefusal(sess, seq, wire, bot_low, RI::Answer::Offline);   // played on a real client: its own client shows it
    else
        SendSaved(sess, seq, wire, a.guid, a.alt, areas, page);
}

// ---- acting ------------------------------------------------------------------------------------------------------------
struct ActResult
{
    char const* answer = RI::Answer::Refused;
    std::string detail;
};

// A banker the bot can use from where it stands (the bank is opened by talking to one, as for a player).
bool BankerInReach(Player* bot)
{
    std::list<Creature*> near;
    FindCreatureOptions opts;
    opts.IsAlive = FindCreatureAliveState::Alive;
    bot->GetCreatureListWithOptionsInGrid(near, INTERACTION_DISTANCE, opts);
    for (Creature* c : near)
        if (bot->GetNPCIfCanInteractWith(c->GetGUID(), UNIT_NPC_FLAG_BANKER | UNIT_NPC_FLAG_ACCOUNT_BANKER, UNIT_NPC_FLAG_2_NONE))
            return true;
    return false;
}

std::optional<RI::Place> PlaceOf(Item const* item)
{
    return RI::FromEngine(RI::EnginePos{ item->GetBagSlot(), item->GetSlot() });
}

// The item the panel means, if it is still exactly what the panel saw.
Item* ExpectedItem(Player* bot, RI::Expected const& e)
{
    Item* item = bot->GetItemByGuid(ObjectGuid::Create<HighGuid::Item>(e.guid));
    if (!item || !RI::StillMatches(e, item->GetGUID().GetCounter(), PlaceOf(item), item->GetCount()))
        return nullptr;
    return item;
}

// A wire destination as an engine position the bot really has (a bag slot past the bag's size is refused here).
std::optional<RI::EnginePos> Destination(Player* bot, std::vector<std::string> const& f, size_t i)
{
    if (f.size() <= i + 1)
        return std::nullopt;
    RI::Place p{ uint16(ParseU64(f, i)), uint8(ParseU64(f, i + 1)) };
    if (ParseU64(f, i + 1) > 255)
        return std::nullopt;
    auto e = RI::ToEngine(p);
    if (!e || !bot->IsValidPos(e->bag, e->slot, true))
        return std::nullopt;
    return e;
}

bool TouchesBank(uint16 a, uint16 b = 0)
{
    return Player::IsBankPos(a) || (b && Player::IsBankPos(b));
}

ActResult DoMove(Player* bot, Item* item, std::vector<std::string> const& f)
{
    auto dst = Destination(bot, f, 7);
    if (!dst)
        return { RI::Answer::BadArgs, "destination" };
    uint16 const src = item->GetPos();
    if (dst->Packed() == src)
        return { RI::Answer::Ok, "" };
    if (TouchesBank(src, dst->Packed()) && !BankerInReach(bot))
        return { RI::Answer::NeedBanker, "" };
    uint32 const count = item->GetCount();
    bot->SwapItem(src, dst->Packed());
    // The game refuses with an error packet to the bot's own (headless) session; read the outcome from the bags instead.
    Item const* at_src = bot->GetItemByPos(src);
    if (at_src == item && item->GetCount() == count)
        return { RI::Answer::Refused, "" };
    return { RI::Answer::Ok, "" };
}

ActResult DoSplit(Player* bot, Item* item, std::vector<std::string> const& f)
{
    uint32 const take = uint32(ParseU64(f, 7));
    if (!RI::ValidSplit(item->GetCount(), take))
        return { RI::Answer::BadArgs, "amount" };
    auto dst = Destination(bot, f, 8);
    if (!dst || dst->Packed() == item->GetPos())
        return { RI::Answer::BadArgs, "destination" };
    if (TouchesBank(item->GetPos(), dst->Packed()) && !BankerInReach(bot))
        return { RI::Answer::NeedBanker, "" };
    uint32 const before = item->GetCount();
    bot->SplitItem(item->GetPos(), dst->Packed(), take);
    if (bot->GetItemByGuid(item->GetGUID()) != item || item->GetCount() != before - take)
        return { RI::Answer::Refused, "" };
    return { RI::Answer::Ok, "" };
}

ActResult DoEquip(Player* bot, Item* item)
{
    if (Player::IsEquipmentPos(item->GetPos()))
        return { RI::Answer::Ok, "" };
    if (Player::IsBankPos(item->GetPos()) && !BankerInReach(bot))
        return { RI::Answer::NeedBanker, "" };
    uint16 dest = 0;
    InventoryResult const msg = bot->CanEquipItem(NULL_SLOT, dest, item, !item->IsBag());
    if (msg != EQUIP_ERR_OK)
        return { RI::Answer::Refused, fmt::format("{}", uint32(msg)) };
    // The bots' own equip path: renderable check, bag swaps, refusal back-off (PlayerbotAPI::equip_item).
    API api(bot);
    Result const r = api.equip_item(item->GetBagSlot(), item->GetSlot(), uint8(dest & 255));
    if (r != Result::Ok || item->GetPos() != dest)
        return { RI::Answer::Refused, "" };
    return { RI::Answer::Ok, "" };
}

ActResult DoUnequip(Player* bot, Item* item, std::vector<std::string> const& f)
{
    uint16 const src = item->GetPos();
    if (!Player::IsEquipmentPos(src))
        return { RI::Answer::BadArgs, "not worn" };
    uint16 dst = 0;
    if (f.size() > 8)
    {
        auto d = Destination(bot, f, 7);
        if (!d || !(Player::IsInventoryPos(d->Packed()) || Player::IsBankPos(d->Packed())) || bot->GetItemByPos(d->Packed()))
            return { RI::Answer::BadArgs, "destination" };
        dst = d->Packed();
    }
    else
    {
        ItemPosCountVec dest;
        if (bot->CanStoreItem(NULL_BAG, NULL_SLOT, dest, item, false) != EQUIP_ERR_OK || dest.empty())
            return { RI::Answer::Refused, "bags full" };
        dst = dest.front().pos;
    }
    if (TouchesBank(dst) && !BankerInReach(bot))
        return { RI::Answer::NeedBanker, "" };
    bot->SwapItem(src, dst);
    if (item->GetPos() == src)
        return { RI::Answer::Refused, "" };
    return { RI::Answer::Ok, "" };
}

// A trade window, as "trade me" opens one (BotBridge RunTrade): the bot proposes it, TradeShop puts the item in and accepts once the
// partner has. Nothing changes hands until both accept; a cancelled or timed-out window changes nothing.
ActResult DoGive(WorldSession* sess, Player* bot, Item* item, std::vector<std::string> const& f)
{
    if (Player::IsEquipmentPos(item->GetPos()) || Player::IsBankPos(item->GetPos()))
        return { RI::Answer::BadArgs, "take it out of the bank or off first" };
    if (item->IsSoulBound() || !item->CanBeTraded(false, true))
        return { RI::Answer::Bound, "" };
    Player* me = sess->GetPlayer();
    uint64 const partner_low = ParseU64(f, 7);
    Player* partner = me;
    bool to_bot = false;
    if (partner_low != 0 && partner_low != me->GetGUID().GetCounter())
    {
        Access p = ResolveBot(sess, partner_low);
        if (p.answer || !p.bot || p.bot == bot)
            return { RI::Answer::Target, "" };
        // A bot takes a trade from another bot only when both are in the owner's group (it is how he sees them) and armed below.
        Group const* g = me->GetGroup();
        if (!g || !g->IsMember(bot->GetGUID()) || !g->IsMember(p.bot->GetGUID()))
            return { RI::Answer::Target, "both bots must be in your group" };
        if (char const* block = BotStateBlock(p.bot))
            return { block, "partner" };
        partner = p.bot;
        to_bot = true;
    }
    if (partner->GetTradeData() || bot->GetTradeData())
        return { RI::Answer::State, "trading" };
    if (partner->GetMap() != bot->GetMap() || !bot->IsWithinDistInMap(partner, TRADE_DISTANCE - 1.0f))
        return { RI::Answer::TooFar, partner->GetMap() == bot->GetMap() ? fmt::format("{:.0f}", bot->GetDistance(partner)) : "" };

    if (to_bot)
        RI::ArmTransfer(bot->GetGUID().GetCounter(), partner->GetGUID().GetCounter(), GameTime::GetGameTimeMS());
    TradeShop::StoreGift(bot, partner->GetGUID(), { item->GetGUID() });
    WorldPacket packet(CMSG_INITIATE_TRADE);
    WorldPackets::Trade::InitiateTrade init(std::move(packet));
    init.Guid = partner->GetGUID();
    bot->GetSession()->HandleInitiateTradeOpcode(init);
    if (!bot->GetTradeData())
    {
        if (to_bot)
            RI::DisarmTransfer(bot->GetGUID().GetCounter());
        return { RI::Answer::Refused, "the trade did not open" };
    }
    return { RI::Answer::Ok, to_bot ? "trade opened between the bots" : "trade opened: accept it" };
}

// The owner's enchant on one of the bot's pieces, as the "enchant" order does it (TradeShop::BeginEnchant): the bot opens a trade with
// you and puts the piece in the "will not be traded" slot; you cast your enchant on it and accept. Nothing changes hands.
ActResult DoEnchant(WorldSession* sess, Player* bot, Item* item)
{
    if (Player::IsBankPos(item->GetPos()))
        return { RI::Answer::BadArgs, "take it out of the bank first" };
    Player* me = sess->GetPlayer();
    switch (TradeShop::BeginEnchant(bot, me, item))
    {
        case TradeShop::EnchantStart::Ok:           return { RI::Answer::Ok, "trade opened: put your enchant on it and accept" };
        case TradeShop::EnchantStart::BotTrading:   return { RI::Answer::State, "bot trading" };
        case TradeShop::EnchantStart::OwnerTrading: return { RI::Answer::State, "you are trading" };
        case TradeShop::EnchantStart::TooFar:
            return { RI::Answer::TooFar, me->GetMap() == bot->GetMap() ? fmt::format("{:.0f}", bot->GetDistance(me)) : "" };
        case TradeShop::EnchantStart::BadPiece:     return { RI::Answer::BadArgs, "piece" };
        default:                                    return { RI::Answer::Refused, "the trade did not open" };
    }
}

void HandleInvAct(WorldSession* sess, uint32 seq, std::vector<std::string> const& f, Wire const& wire)
{
    uint64 const bot_low = ParseU64(f, 0);
    std::string const token = f.size() > 1 ? f[1].substr(0, 32) : std::string();
    auto reply = [&](char const* answer, std::string const& detail)
    {
        wire.send(sess, seq, kInvActResp, { std::to_string(bot_low), wire.escape(token), answer, wire.escape(detail) });
    };
    uint32 const account = sess->GetAccountId();
    if (!g_act_gate.Allow(account, GameTime::GetGameTimeMS()))
        return reply(RI::Answer::Busy, "");
    RI::Op const op = f.size() > 2 ? RI::ParseOp(f[2]) : RI::Op::None;
    if (op == RI::Op::None || f.size() < 7 || ParseU64(f, 5) > 255)
        return reply(RI::Answer::BadArgs, "");
    Access a = ResolveBot(sess, bot_low);
    if (a.answer)
        return reply(a.answer, "");
    if (!a.bot)
        return reply(RI::Answer::Offline, "");
    if (char const* block = BotStateBlock(a.bot))
        return reply(block, "");
    RI::Expected const expected{ ParseU64(f, 3), RI::Place{ uint16(ParseU64(f, 4)), uint8(ParseU64(f, 5)) }, uint32(ParseU64(f, 6)) };
    Item* item = ExpectedItem(a.bot, expected);
    if (!item)
        return reply(RI::Answer::Changed, "");
    // Claimed only now: a request refused above may be sent again with the same token once the bot can act.
    if (!g_tokens.Claim(account, token))
        return reply(RI::Answer::Dup, "");

    ActResult r;
    switch (op)
    {
        case RI::Op::Move:    r = DoMove(a.bot, item, f); break;
        case RI::Op::Split:   r = DoSplit(a.bot, item, f); break;
        case RI::Op::Equip:   r = DoEquip(a.bot, item); break;
        case RI::Op::Unequip: r = DoUnequip(a.bot, item, f); break;
        case RI::Op::Give:    r = DoGive(sess, a.bot, item, f); break;
        case RI::Op::Enchant: r = DoEnchant(sess, a.bot, item); break;
        default: break;
    }
    TC_LOG_INFO("playerbot.v2", "[remote_inv] {} -> {}: {} item {} ({}) -> {} {}", sess->GetPlayer() ? sess->GetPlayer()->GetName() : "?",
        a.bot->GetName(), f[2], expected.guid, expected.count, r.answer, r.detail);
    reply(r.answer, r.detail);
}

// ---- equipment (phase 3) ----------------------------------------------------------------------------------------------
namespace RE = ::Playerbot::V2::RemoteEquip;

uint32 DurabilityPct(Item const* item)
{
    uint32 const dur_max = *item->m_itemData->MaxDurability;
    return dur_max ? 100 * uint32(*item->m_itemData->Durability) / dur_max : 100;
}

// EQUIP_REQ <page>: the worn gear of every bot of yours that is logged in as a bot (the overview; one bot's bags are INV_REQ).
void HandleEquipReq(WorldSession* sess, uint32 seq, std::vector<std::string> const& f, Wire const& wire)
{
    uint32 const page = std::max<uint32>(1, uint32(ParseU64(f, 0)));
    if (!g_req_gate.Allow(sess->GetAccountId(), GameTime::GetGameTimeMS()))
        return wire.send(sess, seq, kEquipResp, { RI::Answer::Busy });
    if (!Services::Initialized() || !Services::Config().remote_enable())
        return wire.send(sess, seq, kEquipResp, { RI::Answer::Off });
    Player* me = sess->GetPlayer();
    if (!me)
        return wire.send(sess, seq, kEquipResp, { RI::Answer::BadArgs });

    std::vector<std::string> recs;
    for (Access const& a : OwnOnlineBots(sess))
    {
        Player* bot = a.bot;
        uint64 const low = a.guid.GetCounter();
        uint32 ilvl_sum = 0, worn = 0, dur_min = 100;
        std::vector<std::string> items;
        for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
        {
            Item const* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
            if (!item)
                continue;
            uint32 const ilvl = item->GetItemLevel(bot);
            uint32 const dur = DurabilityPct(item);
            if (slot != EQUIPMENT_SLOT_BODY && slot != EQUIPMENT_SLOT_TABARD)   // shirts and tabards carry no stats
            {
                ilvl_sum += ilvl;
                ++worn;
            }
            if (*item->m_itemData->MaxDurability)
                dur_min = std::min(dur_min, dur);
            items.push_back(wire.escape(fmt::format("E,{},{},{},{},{},{},{},{}", low, slot, item->GetGUID().GetCounter(), item->GetEntry(),
                ilvl, item->GetQuality(), item->GetEnchantmentId(PERM_ENCHANTMENT_SLOT), dur)));
        }
        recs.push_back(wire.escape(fmt::format("B,{},{},{},{},{},{},{}", low, bot->GetName(), bot->GetClass(), bot->GetLevel(),
            worn ? ilvl_sum / worn : 0, dur_min, a.alt ? 1 : 0)));
        recs.insert(recs.end(), items.begin(), items.end());
    }
    SendPaged(sess, seq, wire, kEquipResp, { "ok" }, {}, page, recs);
}

// The equipment slot a candidate would go into on this bot: the game's own choice (Player::FindEquipSlot); of two slots that take
// the same kind (rings, trinkets, one-handers of a dual wielder) the weaker or the empty one.
uint8 TargetSlot(Player* bot, Item const* cand)
{
    uint8 const first = bot->FindEquipSlot(cand, NULL_SLOT, true);
    uint8 second = NULL_SLOT;
    if (first == EQUIPMENT_SLOT_FINGER1)
        second = EQUIPMENT_SLOT_FINGER2;
    else if (first == EQUIPMENT_SLOT_TRINKET1)
        second = EQUIPMENT_SLOT_TRINKET2;
    else if (first == EQUIPMENT_SLOT_MAINHAND && cand->GetTemplate()->GetInventoryType() == INVTYPE_WEAPON && bot->CanDualWield())
        second = EQUIPMENT_SLOT_OFFHAND;
    if (second == NULL_SLOT)
        return first;
    Item const* a = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, first);
    Item const* b = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, second);
    // An off hand holding a shield or an off-hand item is not a one-hander to replace.
    if (second == EQUIPMENT_SLOT_OFFHAND && b && b->GetTemplate()->GetInventoryType() != INVTYPE_WEAPON &&
        b->GetTemplate()->GetInventoryType() != INVTYPE_WEAPONOFFHAND)
        return first;
    int32 const sa = a ? Gear::ScoreItemForBot(a->GetTemplate(), bot) : 0;
    int32 const sb = b ? Gear::ScoreItemForBot(b->GetTemplate(), bot) : 0;
    return RE::WeakerOfPair(!a, sa, !b, sb) == 0 ? first : second;
}

// EQUIP_CMP <bot>|<source guid low (0 = you)>|<item guid low>: how an item you (or one of your bots) carries compares with what the
// bot wears, by the bots' own gear scorer. Read only.
void HandleEquipCmp(WorldSession* sess, uint32 seq, std::vector<std::string> const& f, Wire const& wire)
{
    uint64 const bot_low = ParseU64(f, 0);
    uint64 const source_low = ParseU64(f, 1);
    uint64 const item_low = ParseU64(f, 2);
    auto reply = [&](char const* answer, std::vector<std::string> rest = {})
    {
        std::vector<std::string> fields{ std::to_string(bot_low), std::to_string(item_low), answer };
        fields.insert(fields.end(), rest.begin(), rest.end());
        wire.send(sess, seq, kEquipCmpResp, fields);
    };
    if (!g_req_gate.Allow(sess->GetAccountId(), GameTime::GetGameTimeMS()))
        return reply(RI::Answer::Busy);
    if (item_low == 0)
        return reply(RI::Answer::BadArgs);
    Access a = ResolveBot(sess, bot_low);
    if (a.answer)
        return reply(a.answer);
    if (!a.bot)
        return reply(RI::Answer::Offline);
    Player* me = sess->GetPlayer();
    Player* holder = me;
    if (source_low != 0 && source_low != me->GetGUID().GetCounter())
    {
        Access s = ResolveBot(sess, source_low);
        if (s.answer || !s.bot)
            return reply(RI::Answer::Target);
        holder = s.bot;
    }
    Item* cand = holder->GetItemByGuid(ObjectGuid::Create<HighGuid::Item>(item_low));
    if (!cand)
        return reply(RI::Answer::Changed);
    Player* bot = a.bot;
    ItemTemplate const* tpl = cand->GetTemplate();
    uint32 const cand_ilvl = cand->GetItemLevel(bot);
    int32 const cand_score = Gear::ScoreItemForBot(tpl, bot);

    auto verdict_only = [&](RE::Verdict v, std::string const& reason)
    {
        reply(RE::VerdictWord(v), { "", "", "", std::to_string(cand_ilvl), "", std::to_string(cand_score), reason });
    };
    InventoryResult const use = bot->CanUseItem(tpl);
    if (use != EQUIP_ERR_OK)
        return verdict_only(TradeShop::IsForLater(bot, tpl) ? RE::Verdict::Later : RE::Verdict::Unusable, fmt::format("{}", uint32(use)));
    uint8 const slot = TargetSlot(bot, cand);
    if (slot >= EQUIPMENT_SLOT_END)
        return verdict_only(RE::Verdict::Unusable, "slot");

    Item const* worn = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
    int32 worn_score = worn ? Gear::ScoreItemForBot(worn->GetTemplate(), bot) : 0;
    bool empty = !worn;
    // A two-hander takes the off hand too: it has to beat both.
    if (tpl->GetInventoryType() == INVTYPE_2HWEAPON && slot == EQUIPMENT_SLOT_MAINHAND)
        if (Item const* off = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND))
        {
            worn_score += Gear::ScoreItemForBot(off->GetTemplate(), bot);
            empty = false;
        }
    RE::Verdict const v = RE::Compare(empty, worn_score, cand_score);
    reply(RE::VerdictWord(v), { std::to_string(slot), worn ? std::to_string(worn->GetEntry()) : "0",
        worn ? std::to_string(worn->GetItemLevel(bot)) : "0", std::to_string(cand_ilvl), std::to_string(worn_score),
        std::to_string(cand_score), "" });
}

// ---- professions (phase 4) ---------------------------------------------------------------------------------------------
namespace RP = ::Playerbot::V2::RemoteProfession;
namespace PC = ::Playerbot::V2::PlayerCraft;

char const* RemoteOn()
{
    return Services::Initialized() && Services::Config().remote_enable() ? nullptr : RI::Answer::Off;
}

// What the bot could hand over of `entry` now: in its bags, not worn, not bound (a trade takes nothing else).
uint64 Givable(Player* bot, uint32 entry)
{
    uint64 n = 0;
    for (Item* item : bot->GetItemListByEntry(entry, false))
        if (!Player::IsEquipmentPos(item->GetPos()) && !item->IsSoulBound() && item->CanBeTraded(false, true))
            n += item->GetCount();
    return n;
}

// Tools and focus of a recipe: "i<item>:<has>" for a tool item, "c<category>:<has>" for a tool category, ';' between them.
std::string ToolsOf(Player* bot, SpellInfo const* si, bool& all_there)
{
    std::string out;
    all_there = true;
    auto add = [&](char kind, uint32 id, bool has)
    {
        if (!out.empty()) out.push_back(';');
        out += fmt::format("{}{}:{}", kind, id, has ? 1 : 0);
        all_there = all_there && has;
    };
    for (int32 t : si->Totem)
        if (t > 0)
            add('i', uint32(t), bot->GetItemCount(uint32(t), false) > 0);
    for (uint16 c : si->TotemCategory)
        if (c)
            add('c', c, bot->HasItemTotemCategory(c));
    return out;
}

// The profession skills (primary and secondary) the bot has.
void ProfessionRecords(Player* bot, Wire const& wire, std::vector<std::string>& recs)
{
    uint64 const low = bot->GetGUID().GetCounter();
    for (SkillLineEntry const* line : sSkillLineStore)
    {
        if (!line || line->ParentSkillLineID != 0 ||
            (line->CategoryID != SKILL_CATEGORY_PROFESSION && line->CategoryID != SKILL_CATEGORY_SECONDARY) || !bot->HasSkill(line->ID))
            continue;
        recs.push_back(wire.escape(fmt::format("P,{},{},{},{}", low, line->ID, bot->GetSkillValue(line->ID), bot->GetMaxSkillValue(line->ID))));
    }
}

// PROF_REQ <bot guid low, 0 = all>|<page>: professions of your bots; one bot also gets its recipes (the list "craft" works from).
void HandleProfReq(WorldSession* sess, uint32 seq, std::vector<std::string> const& f, Wire const& wire)
{
    uint64 const bot_low = ParseU64(f, 0);
    uint32 const page = std::max<uint32>(1, uint32(ParseU64(f, 1)));
    auto refuse = [&](char const* answer) { wire.send(sess, seq, kProfResp, { answer, std::to_string(bot_low) }); };
    if (!g_req_gate.Allow(sess->GetAccountId(), GameTime::GetGameTimeMS()))
        return refuse(RI::Answer::Busy);
    if (char const* off = RemoteOn())
        return refuse(off);
    if (!sess->GetPlayer())
        return refuse(RI::Answer::BadArgs);

    std::vector<Access> bots;
    if (bot_low == 0)
        bots = OwnOnlineBots(sess);
    else
    {
        Access a = ResolveBot(sess, bot_low);
        if (a.answer)
            return refuse(a.answer);
        if (!a.bot)
            return refuse(RI::Answer::Offline);
        bots.push_back(a);
    }

    std::vector<std::string> recs;
    for (Access const& a : bots)
    {
        Player* bot = a.bot;
        uint64 const low = a.guid.GetCounter();
        recs.push_back(wire.escape(fmt::format("B,{},{},{},{},{}", low, bot->GetName(), bot->GetClass(), bot->GetLevel(), a.alt ? 1 : 0)));
        ProfessionRecords(bot, wire, recs);
        if (bot_low == 0)
            continue;
        for (PC::Option const& o : PlayerCraftOrders::KnownOptions(bot))
        {
            SpellInfo const* si = sSpellMgr->GetSpellInfo(o.spell, DIFFICULTY_NONE);
            if (!si)
                continue;
            RecipeMeta const* meta = FindRecipeMeta(o.spell);
            uint32 const skill = meta ? meta->skill_line_id : 0;
            uint32 const color = uint32(ResolveRecipeColor(o.spell, skill ? bot->GetSkillValue(skill) : 0));
            std::string reagents;
            for (size_t i = 0; i < si->Reagent.size(); ++i)
            {
                if (si->Reagent[i] <= 0 || si->ReagentCount[i] <= 0)
                    continue;
                if (!reagents.empty()) reagents.push_back(';');
                reagents += fmt::format("{}:{}:{}", si->Reagent[i], si->ReagentCount[i], bot->GetItemCount(uint32(si->Reagent[i]), false));
            }
            bool tools_ok = true;
            std::string const tools = ToolsOf(bot, si, tools_ok);
            ItemTemplate const* t = sObjectMgr->GetItemTemplate(o.item);
            bool const binds = t && t->GetBonding() == BIND_ON_ACQUIRE;
            recs.push_back(wire.escape(fmt::format("R,{},{},{},{},{},{},{},{},{},{}", o.spell, skill, o.item, o.yield, color,
                std::min<uint32>(PlayerCraftOrders::CastsNow(bot, o.spell), 1000), reagents, tools, si->RequiresSpellFocus, binds ? 1 : 0)));
        }
    }
    SendPaged(sess, seq, wire, kProfResp, { "ok", std::to_string(bot_low) }, {}, page, recs);
}

// MAT_FIND <item entry>|<wanted>: who of your bots carries it, and who would hand over how much of `wanted`. Read only.
void HandleMatFind(WorldSession* sess, uint32 seq, std::vector<std::string> const& f, Wire const& wire)
{
    uint32 const entry = uint32(ParseU64(f, 0));
    uint64 const wanted = std::min<uint64>(ParseU64(f, 1), 100000);
    auto refuse = [&](char const* answer) { wire.send(sess, seq, kMatResp, { std::to_string(entry), answer }); };
    if (!g_req_gate.Allow(sess->GetAccountId(), GameTime::GetGameTimeMS()))
        return refuse(RI::Answer::Busy);
    if (char const* off = RemoteOn())
        return refuse(off);
    if (!entry || !sObjectMgr->GetItemTemplate(entry) || !sess->GetPlayer())
        return refuse(RI::Answer::BadArgs);

    std::vector<std::string> recs;
    std::vector<RP::Holder> holders;
    for (Access const& a : OwnOnlineBots(sess))
    {
        uint32 const bags = a.bot->GetItemCount(entry, false);
        uint32 const all = a.bot->GetItemCount(entry, true);
        if (!all)
            continue;
        uint64 const give = Givable(a.bot, entry);
        recs.push_back(wire.escape(fmt::format("H,{},{},{},{}", a.guid.GetCounter(), bags, all - bags, give)));
        holders.push_back(RP::Holder{ a.guid.GetCounter(), give });
    }
    RP::Allocation const alloc = RP::Allocate(wanted, holders);
    for (RP::Take const& t : alloc.takes)
        recs.push_back(fmt::format("A,{},{}", t.bot, t.count));
    wire.send(sess, seq, kMatResp, [&]
    {
        std::vector<std::string> out{ std::to_string(entry), "ok", std::to_string(wanted), std::to_string(alloc.unmet) };
        out.insert(out.end(), recs.begin(), recs.end());
        return out;
    }());
}

// CRAFT_PLAN <bot>|<page>|<item entry>:<count>|...: what the bot needs for these crafts, what it has, and which of your other bots
// would hand over the rest (shared reagents counted once). Read only: the hand-overs are INV_ACT give, the craft is CRAFT_ORDER.
void HandleCraftPlan(WorldSession* sess, uint32 seq, std::vector<std::string> const& f, Wire const& wire)
{
    uint64 const bot_low = ParseU64(f, 0);
    uint32 const page = std::max<uint32>(1, uint32(ParseU64(f, 1)));
    auto refuse = [&](char const* answer) { wire.send(sess, seq, kCraftPlanResp, { std::to_string(bot_low), answer }); };
    if (!g_req_gate.Allow(sess->GetAccountId(), GameTime::GetGameTimeMS()))
        return refuse(RI::Answer::Busy);
    if (f.size() < 3 || f.size() > 2 + RP::kMaxPlanItems)
        return refuse(RI::Answer::BadArgs);
    Access a = ResolveBot(sess, bot_low);
    if (a.answer)
        return refuse(a.answer);
    if (!a.bot)
        return refuse(RI::Answer::Offline);
    Player* bot = a.bot;

    std::vector<PC::Option> const options = PlayerCraftOrders::KnownOptions(bot);
    std::vector<std::string> recs;
    std::vector<RP::Need> needs;
    for (size_t i = 2; i < f.size(); ++i)
    {
        size_t const colon = f[i].find(':');
        uint32 const entry = uint32(std::strtoul(f[i].c_str(), nullptr, 10));
        uint32 const count = std::clamp<uint32>(colon == std::string::npos ? 1u : uint32(std::strtoul(f[i].c_str() + colon + 1, nullptr, 10)),
            1u, PlayerCraftOrders::MaxItems());
        PC::Request req;
        req.type = PC::Kind::Craft;
        req.item_entry = entry;
        req.count = count;
        int const idx = entry ? PC::Match(req, options, sess->GetPlayer()->GetLevel()) : -1;
        SpellInfo const* si = idx >= 0 ? sSpellMgr->GetSpellInfo(options[size_t(idx)].spell, DIFFICULTY_NONE) : nullptr;
        if (!si)
        {
            recs.push_back(fmt::format("X,{},norecipe", entry));
            continue;
        }
        PC::Option const& o = options[size_t(idx)];
        uint32 const casts = RP::CastsFor(count, o.yield);
        bool tools_ok = true;
        std::string const tools = ToolsOf(bot, si, tools_ok);
        recs.push_back(wire.escape(fmt::format("R,{},{},{},{},{},{},{}", entry, o.spell, count, casts, o.yield, tools_ok ? 1 : 0, tools)));
        for (size_t r = 0; r < si->Reagent.size(); ++r)
            if (si->Reagent[r] > 0 && si->ReagentCount[r] > 0)
                needs.push_back(RP::Need{ uint32(si->Reagent[r]), uint64(si->ReagentCount[r]) * casts });
    }

    std::vector<Access> const others = [&]
    {
        std::vector<Access> v = OwnOnlineBots(sess);
        v.erase(std::remove_if(v.begin(), v.end(), [&](Access const& o) { return o.bot == bot; }), v.end());
        return v;
    }();
    for (RP::Need const& n : RP::Merge(needs))
    {
        uint64 const have = bot->GetItemCount(n.entry, false);
        uint64 const missing = RP::Missing(n.count, have);
        std::vector<RP::Holder> holders;
        if (missing)
            for (Access const& o : others)
                if (uint64 const give = Givable(o.bot, n.entry))
                    holders.push_back(RP::Holder{ o.guid.GetCounter(), give });
        RP::Allocation const alloc = RP::Allocate(missing, holders);
        recs.push_back(fmt::format("M,{},{},{},{},{}", n.entry, n.count, have, missing, alloc.unmet));
        for (RP::Take const& t : alloc.takes)
            recs.push_back(fmt::format("A,{},{},{}", n.entry, t.bot, t.count));
    }
    SendPaged(sess, seq, wire, kCraftPlanResp, { std::to_string(bot_low), "ok" }, {}, page, recs);
}

// CRAFT_ORDER <bot>|<token>|<item entry>|<count>: the "craft" order (PlayerCraftOrders::Order) from the panel. The bot whispers its
// answer as for a typed order and sends the result by mail (or in a trade window when it cannot go by mail).
void HandleCraftOrder(WorldSession* sess, uint32 seq, std::vector<std::string> const& f, Wire const& wire)
{
    uint64 const bot_low = ParseU64(f, 0);
    std::string const token = f.size() > 1 ? f[1].substr(0, 32) : std::string();
    auto reply = [&](char const* answer, std::string const& detail)
    {
        wire.send(sess, seq, kCraftOrdResp, { std::to_string(bot_low), wire.escape(token), answer, wire.escape(detail) });
    };
    uint32 const account = sess->GetAccountId();
    if (!g_act_gate.Allow(account, GameTime::GetGameTimeMS()))
        return reply(RI::Answer::Busy, "");
    uint32 const entry = uint32(ParseU64(f, 2));
    uint32 const count = uint32(std::clamp<uint64>(ParseU64(f, 3), 1, PlayerCraftOrders::MaxItems()));
    if (f.size() < 4 || !entry || !sObjectMgr->GetItemTemplate(entry))
        return reply(RI::Answer::BadArgs, "");
    Access a = ResolveBot(sess, bot_low);
    if (a.answer)
        return reply(a.answer, "");
    if (!a.bot)
        return reply(RI::Answer::Offline, "");
    if (char const* block = BotStateBlock(a.bot))
        return reply(block, "");
    if (!g_tokens.Claim(account, token))
        return reply(RI::Answer::Dup, "");

    // The order as a link, so it names exactly this item whatever the server's language.
    std::string const order = fmt::format("craft |hitem:{}|h[]|h x{}", entry, count);
    uint32 const before = PlayerCraftOrders::Pending();
    PlayerCraftOrders::Order(sess->GetPlayer(), a.bot, order);
    bool const queued = PlayerCraftOrders::Pending() > before;
    TC_LOG_INFO("playerbot.v2", "[remote_prof] {} -> {}: craft {} x{} -> {}", sess->GetPlayer()->GetName(), a.bot->GetName(), entry, count,
        queued ? "queued" : "refused");
    reply(queued ? RI::Answer::Ok : RI::Answer::Refused, queued ? "queued" : "see the bot's whisper");
}

} // namespace

// ---- who (shared with RemoteCamp, AddonRemoteAccess.h) ------------------------------------------------------------------
// Whether the asking account may manage this character from the panel, and whether it is logged in as a bot now.
Access ResolveBot(WorldSession* sess, uint64 guid_low)
{
    Access a;
    if (!Services::Initialized() || !Services::Config().remote_enable())
    {
        a.answer = RI::Answer::Off;
        return a;
    }
    Player* me = sess->GetPlayer();
    if (!me || guid_low == 0)
    {
        a.answer = RI::Answer::BadArgs;
        return a;
    }
    a.guid = ObjectGuid::Create<HighGuid::Player>(guid_low);
    if (a.guid == me->GetGUID())
    {
        a.answer = RI::Answer::Auth;   // your own main is not a remote bot
        return a;
    }
    uint32 const account = sess->GetAccountId();
    a.alt = sCharacterCache->GetCharacterAccountIdByGuid(a.guid) == account;
    bool const owned = Services::Owners().GetOwner(BotId(guid_low)).account_id == account;
    if (!a.alt && !owned)
    {
        a.answer = RI::Answer::Auth;
        return a;
    }
    if (!RI::ScopeAllows(Services::Config().remote_scope(), a.alt))
    {
        a.answer = RI::Answer::Off;
        return a;
    }
    // Only a bot session is driven from here: the same character played on a real client belongs to that client.
    if (Player* p = ObjectAccessor::FindConnectedPlayer(a.guid); p && Services::SessionMgr().IsHeadless(a.guid))
        a.bot = p;
    return a;
}

// Every bot of the asking account that is logged in as a bot now and that ResolveBot lets it manage (scope included), by guid.
// The player list is copied under the HashMapHolder lock; the checks run outside it.
std::vector<Access> OwnOnlineBots(WorldSession* sess)
{
    std::vector<Access> out;
    Player* me = sess->GetPlayer();
    if (!me)
        return out;
    std::vector<ObjectGuid> online;
    {
        std::shared_lock<std::shared_mutex> lock(*HashMapHolder<Player>::GetLock());
        for (auto const& [guid, player] : ObjectAccessor::GetPlayers())
            if (player && player != me)
                online.push_back(guid);
    }
    std::sort(online.begin(), online.end());
    for (ObjectGuid const& guid : online)
    {
        if (!Services::SessionMgr().IsHeadless(guid))
            continue;
        Access a = ResolveBot(sess, guid.GetCounter());
        if (!a.answer && a.bot)
            out.push_back(a);
    }
    return out;
}

// The bot's state allows touching its bags (what a player could not do either, or what would race the bot's own hands).
char const* BotStateBlock(Player* bot)
{
    if (!bot->IsAlive() || bot->IsInCombat() || bot->IsInFlight() || bot->GetTradeData() || bot->IsNonMeleeSpellCast(false) ||
        bot->IsBeingTeleported() || bot->GetLootGUID() != ObjectGuid::Empty)
        return RI::Answer::State;
    return nullptr;
}

bool Handles(std::string const& mtype)
{
    return mtype == kInvReq || mtype == kInvAct || mtype == kEquipReq || mtype == kEquipCmp ||
        mtype == kProfReq || mtype == kMatFind || mtype == kCraftPlan || mtype == kCraftOrder || RemoteCamp::Handles(mtype) ||
        RemoteSupply::Handles(mtype) || RemotePrep::Handles(mtype);
}

void Dispatch(WorldSession* sess, uint32 seq, std::string const& mtype, std::vector<std::string> const& fields, Wire const& wire)
{
    if (!sess || !wire.send || !wire.escape)
        return;
    if (mtype == kInvReq)
        HandleInvReq(sess, seq, fields, wire);
    else if (mtype == kInvAct)
        HandleInvAct(sess, seq, fields, wire);
    else if (mtype == kEquipReq)
        HandleEquipReq(sess, seq, fields, wire);
    else if (mtype == kEquipCmp)
        HandleEquipCmp(sess, seq, fields, wire);
    else if (mtype == kProfReq)
        HandleProfReq(sess, seq, fields, wire);
    else if (mtype == kMatFind)
        HandleMatFind(sess, seq, fields, wire);
    else if (mtype == kCraftPlan)
        HandleCraftPlan(sess, seq, fields, wire);
    else if (mtype == kCraftOrder)
        HandleCraftOrder(sess, seq, fields, wire);
    else if (RemoteCamp::Handles(mtype))
        RemoteCamp::Dispatch(sess, seq, mtype, fields, wire);
    else if (RemoteSupply::Handles(mtype))
        RemoteSupply::Dispatch(sess, seq, mtype, fields, wire);
    else if (RemotePrep::Handles(mtype))
        RemotePrep::Dispatch(sess, seq, mtype, fields, wire);
}

void OnSessionLogout(uint32 account)
{
    g_tokens.Forget(account);
    g_act_gate.Forget(account);
    g_req_gate.Forget(account);
    RemoteCamp::OnSessionLogout(account);
    RemoteSupply::OnSessionLogout(account);
    RemotePrep::OnSessionLogout(account);
}

} // namespace Playerbot::V2::AddonRemote
