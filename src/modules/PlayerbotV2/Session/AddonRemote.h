// SPDX-License-Identifier: GPL-2.0-or-later
// AddonRemote - ForeverBots Remote management over the PBC add-on channel (phase 2: the remote inventory; phase 3: equipment; phase 4:
// professions).
//
//   INV_REQ  <bot guid low>|<areas>|<page>
//            areas: bit 1 = bags and worn gear, bit 2 = bank, bit 4 = key ring (0 = bags and gear). page: 1-based.
//   INV_RESP <bot>|<state>|<page>|<pages>|<copper>|<free bag slots>|<alt 0/1>|<rec>...
//            state: "live" (the logged-in bot, read from the game), "saved" (stored state of a bot that is not logged in, read
//            only) or an answer code of RemoteInventoryRules.h (auth, off, ...), then nothing follows.
//            rec  C,<container>,<bag item entry>,<slots>,<free>                      a container (0 = backpack: entry 0)
//                 I,<container>,<slot>,<item guid low>,<entry>,<count>,<quality>,<ilvl>,<perm enchant>,<bonus:bonus>,<dur %>,<flags>
//                 flags: 1 soulbound, 2 can be traded now. Saved records leave ilvl, enchant, bonus and durability empty.
//   INV_ACT  <bot>|<token>|<op>|<item guid low>|<container>|<slot>|<count>|<args>...
//            move    <dst container>|<dst slot>         (swap, stack onto, put on: Player::SwapItem)
//            split   <amount>|<dst container>|<dst slot> (Player::SplitItem)
//            equip                                       (the slot the game picks, PlayerbotAPI::equip_item)
//            unequip [<dst container>|<dst slot>]        (first free bag place when none is named)
//            give    <partner guid low>                  (0 = you; else one of your bots in your group: a trade window)
//            enchant                                     (your enchant on a worn or carried piece: the bot opens a trade with
//                                                         you, the piece in the "will not be traded" slot: TradeShop::BeginEnchant)
//   INV_ACT_RESP <bot>|<token>|<answer>|<detail>
//   EQUIP_REQ  <page>
//   EQUIP_RESP <state>|<page>|<pages>|<rec>...    state "ok" or an answer code (then nothing follows)
//            rec  B,<bot>,<name>,<class>,<level>,<avg ilvl, no shirt/tabard>,<lowest durability %>,<alt 0/1>
//                 E,<bot>,<slot>,<item guid low>,<entry>,<ilvl>,<quality>,<perm enchant>,<dur %>    (worn, after its B)
//   EQUIP_CMP  <bot>|<holder guid low (0 = you, or one of your bots)>|<item guid low>
//   EQUIP_CMP_RESP <bot>|<item>|<verdict>|<slot>|<worn entry>|<worn ilvl>|<cand ilvl>|<worn score>|<cand score>|<reason>
//            verdict: upgrade, side, down, later, unusable (RemoteEquipRules.h) or an answer code (then nothing follows).
//            Scores are Gear::ScoreItemForBot; a two-hander is weighed against main and off hand together.
//   PROF_REQ  <bot (0 = all your bots online)>|<page>
//   PROF_RESP <state>|<bot>|<page>|<pages>|<rec>...       state "ok" or an answer code (then only <bot> follows)
//            rec  B,<bot>,<name>,<class>,<level>,<alt 0/1>
//                 P,<bot>,<skill line>,<value>,<max>                   primary and secondary professions
//                 R,<spell>,<skill line>,<item>,<yield>,<colour>,<casts now>,<reagents>,<tools>,<focus>,<binds 0/1>   (one bot only)
//                 reagents "<item>:<per cast>:<carried>;..."  tools "i<item>:<has>;c<tool category>:<has>"  colour: RecipeColor
//                 (0 unknown, 1 orange, 2 yellow, 3 green, 4 grey)  focus: SpellInfo::RequiresSpellFocus (0 = none)
//   MAT_FIND  <item entry>|<wanted>
//   MAT_RESP  <entry>|<state>|<wanted>|<unmet>|H,<bot>,<bags>,<bank>,<can hand over>...|A,<bot>,<take>...
//   CRAFT_PLAN <bot>|<page>|<item>:<count>|...            (up to 8 items; read only)
//   CRAFT_PLAN_RESP <bot>|<state>|<page>|<pages>|<rec>...
//            rec  R,<item>,<spell>,<count>,<casts>,<yield>,<tools ok 0/1>,<tools>     X,<item>,norecipe
//                 M,<reagent>,<needed>,<carried>,<missing>,<unmet>    A,<reagent>,<from bot>,<count>   (shared reagents once)
//   CRAFT_ORDER <bot>|<token>|<item entry>|<count>         (the "craft" order: PlayerCraftOrders::Order, result by mail/trade)
//   CRAFT_ORDER_RESP <bot>|<token>|<answer>|<detail>       ok = queued; refused = the bot whispered why
//
// Every request: Playerbot.Remote.Enable, the bot belongs to the asking account (OwnerRegistry, or a character of the same
// account), Playerbot.Remote.Scope, and acts only on a bot that is logged in as a bot. Actions use the game's own inventory
// functions on the world thread (add-on messages are PROCESS_THREADUNSAFE), name the item by guid + place + count (changed =
// refused), are done once per token and rate limited per account. Nothing is ever written to the database directly.

#pragma once

#include "Define.h"

#include <string>
#include <string_view>
#include <vector>

class WorldSession;

namespace Playerbot::V2::AddonRemote {

// AddonControl's send helpers (they live in its anonymous namespace).
struct Wire
{
    void (*send)(WorldSession*, uint32_t, std::string_view, std::vector<std::string> const&) = nullptr;
    std::string (*escape)(std::string_view) = nullptr;
    // EVENT_PUSH <severity>|<bot>|<event>|<detail> (fields escaped by it)
    void (*push)(WorldSession*, std::string_view, std::string_view, std::string_view, std::string_view) = nullptr;
};

bool Handles(std::string const& mtype);
void Dispatch(WorldSession* sess, uint32 seq, std::string const& mtype, std::vector<std::string> const& fields, Wire const& wire);
void OnSessionLogout(uint32 account);

} // namespace Playerbot::V2::AddonRemote
