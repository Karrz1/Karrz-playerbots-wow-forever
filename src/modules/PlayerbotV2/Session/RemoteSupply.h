// SPDX-License-Identifier: GPL-2.0-or-later
// RemoteSupply - the camp supply over the PBC add-on channel (ForeverBots Remote, phase 6).
//
//   SUPPLY_PLAN <reserve 1-3, empty = config>|<max copper, empty = config>|<max stacks, empty = config>|<spell>[:<sets>]|...
//            the camp features you want (placement spells of CAMP_RESP, up to 16), each <sets> times (default 1). Read only.
//   SUPPLY_RESP <state>|<plan id>|<reserve>|<copper to spend>|<stacks to buy>|<page>|<pages>|<rec>...
//            rec  P,<spell>,<sets>,<placing bot or 0>                     X,<spell>,<why>  (not a camp spell / no bot knows it)
//                 T,<spell>,<i item | c tool category>,<placing bot has it 0/1>
//                 L,<item>,<per set>,<target>,<user bot>,<user has>,<all bots have>,<handed over>,<buy bot>,<buy count>,<copper>,
//                   <still missing>,<source h t v g c n>,<cut by: gold stacks room>,<vendor creature entry>,<vendor yd>
//                 G,<item>,<from bot>,<count>                              a hand-over to the user bot (INV_ACT give does it)
//            source: h carried, t handed over, v bought, g gather (a bot has the skill), c craft (a bot knows a recipe), n none
//   SUPPLY_RUN  <token>|<plan id>|<gather 0/1>        the buys of the plan: each buying bot walks to its vendors on this map,
//                                                    buys, comes back (time limits). gather 1 also gives "gather on" to the bots
//                                                    whose skill gathers a missing material.
//   SUPPLY_RUN_RESP <token>|<answer>|<runs started>|<detail>
//   SUPPLY_CANCEL <token>|<bot, 0 = all yours>     ->   SUPPLY_CANCEL_RESP <token>|<answer>|<runs stopped>
//   EVENT_PUSH info|<bot>|supply|<step>      walking:<vendor entry>, bought:<item>:<got>/<wanted>, novendor:<vendor entry>,
//                                            returning, done[:noreturn], failed:<reason>, cancelled, gather:on
//
// Vendors are the world's own spawns and vendor lists as the server loaded them (no invented stock): same map, not hostile, a
// path the pathfinder finds, within Playerbot.Remote.Supply.VendorYards. Gatherable means a herb or ore node's loot or a skinning
// loot gives the item (world loot tables, read once). Nothing is teleported, nothing is spawned, buying is the game's own.

#pragma once

#include "AddonRemote.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

class Player;

namespace Playerbot::V2::RemoteSupply {

bool Handles(std::string const& mtype);
void Dispatch(WorldSession* sess, uint32 seq, std::string const& mtype, std::vector<std::string> const& fields,
              AddonRemote::Wire const& wire);
void Tick(uint32 now_ms);
void OnSessionLogout(uint32 account);
// The bot is on a vendor run now (the camp manager shows it as Traveling to Vendor). A supply run or a preparation run.
bool Running(uint64 bot_low);
// The tag of the bot's run ("supply" / "prep"), nullptr when none.
char const* RunningTag(uint64 bot_low);

// ---- for Prepare for Adventure (RemotePrep, phase 7): the same vendor runs ----------------------------------------------
// A vendor of the bot's map: buy these items there, and/or repair there.
struct Stop
{
    uint64 spawn = 0;
    uint32 creature = 0;
    float x = 0, y = 0, z = 0;
    bool repair = false;
    std::vector<std::pair<uint32, uint32>> items;   // item, count
};

// The nearest vendor of the bot's map selling `item` for gold (not hostile, in Playerbot.Remote.Supply.VendorYards, a path
// the pathfinder finds); the nearest such repair vendor.
std::optional<Stop> VendorStop(Player* from, uint32 item);
std::optional<Stop> RepairStop(Player* from);

// Your last supply plan as PREP_REQ's camp status reads it.
struct PlanSummary
{
    uint32 id = 0;
    uint32 age_ms = 0;
    std::vector<uint32> spells;     // the camp features it plans
    uint32 lines = 0;
    uint32 supply = 0;              // lines hand-overs or buys still fill
    uint32 unmet = 0;               // lines missing even after those
};
// Nullopt when there is none or it is too old to run (SUPPLY_RUN would refuse it).
std::optional<PlanSummary> LastPlan(uint32 account);
// That plan's buys for one bot, as stops (empty when the bot buys nothing in it).
std::vector<Stop> PlanStops(uint32 account, uint64 bot_low);

// Starts a run of the bot (same rules as a supply run: Stay, walk, buy/repair, come back to you, time limits). Stops at the same
// spawn are merged, the nearest first. nullptr when it started, else an answer code (RemoteInventoryRules Answer).
char const* StartErrand(Player* owner, uint32 account, Player* bot, std::vector<Stop> stops, char const* tag);
// Ends your runs of that tag (nullptr: all), of one bot or all (0). Returns how many.
uint32 CancelErrands(uint32 account, uint64 only, char const* tag);
// The channel the runs' EVENT_PUSH goes out on (set by any SUPPLY_* / PREP_* request).
void UseWire(AddonRemote::Wire const& wire);

} // namespace Playerbot::V2::RemoteSupply
