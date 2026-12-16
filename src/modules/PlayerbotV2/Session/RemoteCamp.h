// SPDX-License-Identifier: GPL-2.0-or-later
// RemoteCamp - the panel's camp manager over the PBC add-on channel (ForeverBots Remote, phase 5).
//
//   CAMP_REQ  <page>
//   CAMP_RESP <state>|<page>|<pages>|<rec>...      state "ok" or an answer code (then nothing follows)
//            rec  F,<fire object entry>,<fire spell>,<limit>,<features placed>      your campfire (absent when none is near you)
//                 K,<spell>,<object entry>,<kind>,<skill line>,<replaces a:b>,<realm 0/1>,<kits i;i>,<reagents item:count;..>,<tools>,
//                   <placed at your fire 0/1>
//                   kind: f feature (gameobject), r feature (creature: Reagent Bot), c campfire.  tools "i<item>" / "c<tool category>"
//                 S,<spell>,<bot>,<status>,<reason>,<missing item:count;..>,<distance yd>     for each of your bots that knows it
//                   (or carries a kit for it, or has a job / an error for it). status: RemoteCampRules.h StatusWord.
//   CAMP_ACT  <token>|place|<spell>|<bot guid low, 0 = the nearest ready one>
//   CAMP_ACT  <token>|cancel|<spell>|<bot>
//   CAMP_ACT_RESP <token>|<answer>|<spell>|<bot>|<status>|<reason>
//   EVENT_PUSH info|<bot>|camp|<spell>:<step>[:<reason>]   step: moving, casting, placed, failed, cancelled
//
// The catalog is the game's own camp: the placement spells and what replaces what (Spells/ClassicCampPlacements.h, the same table
// the placement script counts the fire's limit with), the objects they summon (spell effects), the kit items that cast them
// (item effects), and the campfire spells (a summoned object whose spell focus is the campfire). Nothing is placed but by the bot
// casting the game's own spell where you stand; the game's own checks (focus, limit, reagents) decide.

#pragma once

#include "AddonRemote.h"

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace Playerbot::V2::RemoteCamp {

bool Handles(std::string const& mtype);
void Dispatch(WorldSession* sess, uint32 seq, std::string const& mtype, std::vector<std::string> const& fields,
              AddonRemote::Wire const& wire);
// World thread, about once a second: the Place Here jobs.
void Tick(uint32 now_ms);
void OnSessionLogout(uint32 account);
// The spell is one of the camp catalog's (a feature or a campfire): the camp supply plans only these.
bool IsCampSpell(uint32 spell);

// What PREP_REQ's camp status reads (phase 7): the fire where you stand, the features standing at it, and per bot the camp
// features it knows but cannot place for want of reagents or tools (status missing or craft).
struct Summary
{
    bool fire = false;
    uint32 fire_entry = 0;
    int32 limit = 0;
    int32 placed = 0;
    std::vector<uint32> placed_spells;
    std::map<uint64, uint32> missing_by_bot;
    std::vector<std::pair<uint64, uint32>> jobs;   // your Place Here jobs: bot, spell
};
Summary Summarize(WorldSession* sess);

} // namespace Playerbot::V2::RemoteCamp
