// GuideFollower - Polestar leveling guides for the self-bot (Scoon's Polestar patch).
//
// Polestar (GPL-3.0, polestar.guide) is a WoW Forever leveling-guide add-on. tools/polestar/ps_to_sql.py turns its compiled
// guides into the world tables scoon_guide / scoon_guide_step / scoon_guide_frame. This follower walks a character through them:
// the world thread works out the current step and goal (BuildView, quest state read from the Player), idle:guide_follow
// walks to it and does the step, and the native quest rules do the accepting, turning in and killing, restricted to the
// guide's quests. Progress is kept per character in scoon_guide_progress.
#pragma once

#include "Define.h"
#include <string>

class Player;

namespace Playerbot {

struct GuideView;
struct BotSnapshot;

namespace Guide {

// Loads the guide tables (once; on first use). False when the tables are missing.
bool EnsureLoaded();
// Reloads the guide tables (`.playerbot self guide reload`).
void Reload();

// World thread: fill `out` for this character (out.active stays false when it has no guide on).
void BuildView(Player const* p, GuideView& out);

// Bot-logic side: a goal the follower did (trainer visit, hearth bind, flight) counts as done.
void MarkGoalDone(uint64 guid, uint32 gen, uint16 step, uint8 goal);

// Commands (world thread). Return a line for the player.
std::string Enable(Player* p, std::string const& guide_id);   // empty id = pick the guide for the character's race and level
std::string Disable(Player* p);
std::string Status(Player const* p);
std::string Skip(Player* p);
bool IsEnabled(uint64 guid);

// Self-bot activation (Scoon's Polestar patch). A self bot (`.playerbot self on`) plays the person's own character but goes nowhere
// on its own: no questing, travel, grinding, vendor or hearth runs until the person turns one of them on - `.playerbot self quest on`
// (native questing in zones that fit the character's level) or `.playerbot self guide on` (a Polestar guide). Kept in memory only:
// `self off` and logging out clear it, so every session starts held.
void SetRoam(uint64 guid, bool on);   // off also clears the limits and the zone lock
bool RoamEnabled(uint64 guid);
// Stop conditions for `.playerbot self quest until <level> | <N>h`: questing turns itself off at that level or that time (0 = none).
void SetRoamLimits(uint64 guid, uint8 until_level, uint32 until_unix);
// `.playerbot self quest zone <name>`: questing stays in this zone (0 = any zone that fits the level).
void SetRoamZone(uint64 guid, uint32 zone_id);
uint32 RoamZone(uint64 guid);
std::string RoamLimitsText(uint64 guid);   // "until level 60, 1h 20m left, zone Winterspring" or empty

// Self-bot session (from `self on` to `self off` / logout): counters for the summary, and the guards that turn questing off on their
// own - the stop limits above, 3 deaths in 10 minutes, bags full for 10 minutes, or a real player attacking (PvP guard). Ticked from
// the snapshot builder on the world thread.
void SelfSessionStart(Player const* p);
std::string SelfSessionEnd(Player const* p);   // the summary line; empty when no session ran
void SelfTick(Player* p);

// Self-bot announcements: what it is doing, said when that changes (a new quest, a trip to a new zone, a vendor run, a guide step).
// Mode 0 off, 1 to you only (system line "Self-bot doing: ..."), 2 in party chat. Default 1.
void SetAnnounce(uint64 guid, uint8 mode);
uint8 AnnounceMode(uint64 guid);
// Called by the idle rule registry (bot worker thread) when a rule fired for a self bot; queues the line, SelfTick sends it.
void SelfAnnounce(BotSnapshot const& s, std::string const& rule);

// Quest targets (Scoon 2026-12-01): does a creature / gameobject of this entry advance an unfinished objective of a quest in the
// log - a kill (or a kill-credit alias), or a drop / loot of a quest item? A questing self bot fights only these, and whatever
// attacks it; the guide's Work goals attack them and patrol the goal's hotspots in between instead of grinding.
bool IsQuestTargetMob(BotSnapshot const& s, uint32 creature_entry);
bool IsQuestTargetObject(BotSnapshot const& s, uint32 go_entry);

} // namespace Guide
} // namespace Playerbot
