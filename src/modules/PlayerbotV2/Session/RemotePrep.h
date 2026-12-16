// SPDX-License-Identifier: GPL-2.0-or-later
// RemotePrep - Prepare for Adventure and the camp's status over the PBC add-on channel (ForeverBots Remote, phase 7).
//
//   PREP_REQ  <page>
//   PREP_RESP <state>|<camp status>|<page>|<pages>|<rec>...     state "ok" or an answer code (then nothing follows)
//            camp status: ready, preparation, resupply, missing, equipped (RemotePrepRules.h CampWord)
//            rec  C,<fire object entry or 0>,<limit>,<features placed>,<plan id or 0>,<plan age s>,<plan lines>,<lines to supply>,
//                   <lines missing>,<features planned>,<of those placed>                                  the camp, once
//                 W,<spell>,<placed at your fire 0/1>                                   a feature of your last SUPPLY_PLAN
//                 B,<bot>,<marks>,<worst durability %>,<repair copper>,<free slots>,<copper>,<run: supply prep ->,
//                   <crafting orders>,<camp features it cannot place>,<gold>
//                   marks: one character per check in this order: repair food drink healpot manapot bandage bagroom tools camp,
//                   o ok, f the bot fetches it (PREP_RUN), y only you can (no vendor of this map, no gold, bags, tools), - not wanted
//                   (drink and mana potion without mana, bandage without First Aid). gold: "gold" when its copper does not pay
//                   the repair.
//                 H,<bot>,<kind>,<have>,<low>,<stock>,<buy item or 0>,<buy count>,<vendor creature entry or 0>,<vendor yd>
//                   kind food drink healpot manapot bandage, wanted ones only
//                 R,<bot>,<repair vendor creature entry>,<vendor yd>                    when it needs a repair and one is reachable
//                 T,<bot>,<skill line>,<tool item>                                      a tool of its profession it does not carry
//                 J,<bot>,<spell>                                                       a Place Here job of the camp manager
//   PREP_RUN  <token>|<bot guid low, 0 = all yours>|<supply 0/1>
//            each bot with an f mark walks to the repair vendor / the vendors of the map that sell what it lacks, repairs (the
//            panel's Repair), buys (the amounts of Buy Food / Buy Pots / Buy Bandages) and comes back (the camp supply's vendor run:
//            same map, time limits, Stay meanwhile). supply 1 also runs your last SUPPLY_PLAN's buys of the same bots in that run.
//   PREP_RUN_RESP <token>|<answer>|<runs started>|<skipped: bot:why;...>
//   PREP_CANCEL <token>|<bot, 0 = all yours>     ->   PREP_CANCEL_RESP <token>|<answer>|<runs stopped>
//   EVENT_PUSH info|<bot>|prep|<step>     walking:<vendor entry>, repaired:<copper paid>, bought:<item>:<got>/<wanted>,
//                                         novendor:<vendor entry>, returning, done[:noreturn], failed:<reason>, cancelled
//
// What counts is the game's own: the ranks of the vanilla supply families (Api/ClassicSupplies.h: Food, Water, Healing Potion,
// Mana Potion, Bandage) the bot's level allows, the vendors and vendor lists the server loaded, the game's repair and buy.
// Nothing is given for free, nothing is spawned or teleported; what a bot cannot fetch is reported, not made up.

#pragma once

#include "AddonRemote.h"

#include <string>
#include <vector>

namespace Playerbot::V2::RemotePrep {

bool Handles(std::string const& mtype);
void Dispatch(WorldSession* sess, uint32 seq, std::string const& mtype, std::vector<std::string> const& fields,
              AddonRemote::Wire const& wire);
void OnSessionLogout(uint32 account);

} // namespace Playerbot::V2::RemotePrep
