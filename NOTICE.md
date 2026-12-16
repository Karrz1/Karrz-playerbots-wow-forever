# Notice and credits: WoW Forever Bots (this repository)

"WoW Forever Bots" by Karrz is the name of this bot system. Every upstream credit and license below stays in force.

This module is part of a TrinityCore-based tree and is distributed under the GNU General
Public License version 2 (`COPYING`), the same terms as TrinityCore.

- **PlayerbotV2** was written by agatho (https://github.com/agatho/TrinityCore, branch
  `playerbot-v2`), whose README states "GPL-2.0, same as TrinityCore". The core API, the
  module layout and most of the bot brain, travel and fleet code come from there.
- **Classic (1.12) adaptation, raid, battleground, world-population and auction house work**
  was added for WoW Forever by Karrz (Karrz1).
- **ike3 / cmangos playerbots** (ike3's mangosbot, https://github.com/ike3/mangosbot-bots, for cMaNGOS; GPL-2.0): several behaviours
  (raid brain, speech lines, rpg, battleground paths and objectives, travel) were ported from a
  VMaNGOS-based bot tree that derives from ike3 bots, VMaNGOS and cMaNGOS (all GPL-2.0).
  Source comments name the routines they follow.
- **mod-playerbots** (AzerothCore, AGPL-3.0) was read as a reference for behaviour ideas
  (for example dungeon dispersal and fleeing rules). Its code was not copied; the logic was
  re-written here. Comments mark where an idea came from.
- **Vanilla encounter data and scripts** follow VMaNGOS (GPL-2.0), as do the Classic ports
  already in `src/server/scripts/Custom/Classic`.
- **SimulationCraft (simc)** (GPL-3.0) action lists and talent loadouts were used as
  reference for the retail-era rotations and `sql/playerbot_v2/0004_simc_seed.sql`.

## Licence of each part

**Our own work in the bot module (by Karrz / Karrz1) is licensed GPL-2.0-or-later.** Code that came
from others keeps its original licence, as listed here:

- **From agatho's PlayerbotV2 (GPL-2.0, "same as TrinityCore"):** in `src/modules/PlayerbotV2/`,
  the bot API files `Api/PlayerbotAPI`, `Api/PlayerbotMovement` and `Api/BotItemScorer` (moved here
  from agatho's `src/server/game/Playerbot/`), most of `Threading/`,
  `Persistence/`, `World/`, `Group/`, `Session/`, the module's own `sql/`, and the original files of
  `Bot/`, `Combat/`, `Fleet/`, `Travel/` and `Diagnostics/`, plus the first 18 files of
  `sql/playerbot_v2/`. A file that existed in agatho's `playerbot-v2` branch stays under agatho's
  terms, even where we have changed it since.
- **Ported from ike3 / cMaNGOS playerbots, by way of the VMaNGOS-based bot tree (GPL-2.0):** the
  Classic raid brain in `Bot/Raid/`, battleground paths and objectives in `Bot/Battleground/`,
  rpg and idle states in `Bot/States/`, the Classic class rotations in `Combat/Apl/Apl_Classic_*`,
  bot speech lines (`Bot/BotTextMgr`), and parts of travel (`Travel/PortalIndex`,
  `Travel/TownNpcIndex`, `Travel/UnifiedTravelGraph`). Source comments name the routine each one
  follows.
- **Forever Combat Nameplates:** the add-on `Addon/ForeverCombatNameplates` was contributed to WoW Forever with permission to
  use it as the project's own work, so it is licensed GPL-2.0-or-later like the rest of our own work (`COPYING` in its folder).
- **TortoiseBotsForeverManager:** the add-on `Addon/TortoiseBotsForeverManager` v1.0.4 is by Sagiroth, MIT licence, taken as
  given; its `LICENSE` and `NOTICE` are in its folder.
- **Ours from the start:** the add-ons `Addon/ForeverBots` and `Addon/ForeverDots`, `Commands/`,
  the rest of `Api/`, and every file not named above that was added for WoW Forever.

## Files marked GPL-2.0-or-later (Karrz's own work)

Karrz (Karrz1), the author of WoW Forever Bots, has confirmed that his own files are licensed
**GPL-2.0-or-later**. The files below are Copyright Karrz and licensed GPL-2.0-or-later. The source
files among them carry the line `SPDX-License-Identifier: GPL-2.0-or-later` at the top; the others
(`.toc`, `.xml`, `.md`, `.txt`, `.tga`) are covered by this list. Paths are inside `src/modules/PlayerbotV2/`.

**All other files in this repository keep their existing licence and authors.** That includes
everything that came from agatho's PlayerbotV2, from ike3 / cMaNGOS playerbots and VMaNGOS, from
TrinityCore and advocaite's tree, and from other contributors, and every file this list does not
name. A file is added here only when its author confirms it is his own and not derived from
another project.

- `Addon/ForeverBots/Bindings.xml`
- `Addon/ForeverBots/ForeverBots.lua`
- `Addon/ForeverBots/ForeverBots.toc`
- `Addon/ForeverBots/ForeverBots_Finder.lua`
- `Addon/ForeverBots/ForeverBots_Gear.lua`
- `Addon/ForeverBots/ForeverBots_MicroMenu.lua`
- `Addon/ForeverBots/ForeverBots_Net.lua`
- `Addon/ForeverBots/ForeverBots_Place.lua`
- `Addon/ForeverBots/ForeverBots_Quests.lua`
- `Addon/ForeverBots/ForeverBots_Spec.lua`
- `Addon/ForeverBots/ForeverBots_Trade.lua`
- `Addon/ForeverBots/ForeverBots_Windows.lua`
- `Addon/ForeverBots/Locale_ruRU.lua`
- `Addon/ForeverBots/README.md`
- `Addon/ForeverBots/Textures/mono_fb64.tga`
- `Addon/ForeverDots/ForeverDots.lua`
- `Addon/ForeverDots/ForeverDots.toc`
- `Addon/ForeverDots/README.txt`
- `Api/BotLanguage.cpp`
- `Api/BotLanguage.h`
- `Api/BotSwim.h`
- `Api/BotTrade.h`
- `Api/BotTradeShop.cpp`
- `Api/BotTradeShop.h`
- `Api/ClassicSpec.h`
- `Api/ClassicSupplies.cpp`
- `Api/ClassicTalentBuilds.cpp`
- `Api/ClassicTalentBuilds.h`
- `Api/FollowDrop.h`
- `Api/ForeignClassSpell.h`
- `Api/JunkDrop.h`
- `Api/NoMotionGuard.h`
- `Api/OutclassedGear.h`
- `Api/PartialRouteStall.h`
- `Api/PathLiquid.h`
- `Api/TalentCode.h`
- `Api/TradeFlow.h`
- `Api/VirtualSupply.h`
- `Commands/TypedName.h`

`Api/BotLanguage.cpp` and `Api/BotLanguage.h` are by Karrz and Tempritscher (OxideGer). Tempritscher agreed on
2026-12-03 that his contributions are licensed GPL-2.0-or-later, on the condition that they stay credited to him under the
username Tempritscher. Credit: Tempritscher (OxideGer) - BotLanguage.

`Addon/ForeverBots/ForeverBots_Spec.lua` and `Api/ClassicTalentBuilds.cpp` are by Karrz and Scoon (Chicken Nugget Scoon). Scoon
(Chicken Nugget Scoon) agreed 2026-12-03 that his contributions are licensed GPL-2.0-or-later. Credit: Scoon - Spec page and
classic talent builds.

`Addon/ForeverBots/ForeverBots.lua` is by Karrz, Scoon (Chicken Nugget Scoon) and Jabartik. Scoon (Chicken Nugget Scoon) and Jabartik
agreed 2026-12-03 that their contributions are licensed GPL-2.0-or-later. Credit: Scoon and Jabartik - ForeverBots add-on.

Keep these notices, and the copyright and licence headers that individual files carry, when
redistributing. Source files of the module carry no per-file header unless they are listed in the section above
(SPDX line) or have their own header; for those without one, this notice and `COPYING` apply.

## This repository

- This branch is advocaite's TrinityCore `forever` tree (https://github.com/advocaite/TrinityCore, GPL-2.0, copyright the TrinityCore
  project and contributors) plus WoW Forever Bots. The files that were changed are derived from TrinityCore and stay under its GPL-2.0.
- The 1.12 numbers (spell values, creature stats, ...) are read from the VMaNGOS database dump by `tools/classic_spell_values/`. The dump is
  not part of this repository; it belongs to its authors.
- Libraries under `dep/` keep their own licenses (see each folder).
- mod-playerbots (AzerothCore) is AGPL-3.0: used only as a reference for ideas, no code copied. SimulationCraft is GPL-3.0: data used as reference.
- World of Warcraft data, names and client files belong to Blizzard Entertainment and are not included.
- Some live WoW Forever world data (quest texts and objective counts, object templates, vendor items, trainer levels and prices) in
  `sql/custom/world/2026_11_11_10_world_forever_eg_link_live_data.sql` and `2026_11_11_11_world_forever_eg_link_trainer_prices.sql`:
  Data from [Efficient Games](https://efficient.games) (https://github.com/JIVESCORP/eg-link-output-wowf), licensed under
  [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Changed: only the records we lacked or had different were picked and
  converted to our database tables.
- Live WoW Forever quest data (quest order, givers and turn-ins) in `sql/custom/world/2026_11_12_15_*.sql`, `2026_11_13_86_*.sql`,
  `2026_11_13_87_*.sql`, `2026_11_14_97_*.sql`, `2026_11_16_96_*.sql`, `2026_11_18_97_*.sql`, `2026_11_19_97_*.sql`, `2026_11_20_95_*.sql`, `2026_11_22_39_*.sql`, `2026_11_22_40_*.sql`, `2026_11_22_41_*.sql`, `2026_11_23_12_*.sql`, `2026_11_24_13_*.sql`, `2026_11_26_13_*.sql`, `2026_11_27_13_*.sql`, `2026_11_28_13_*.sql` and `2026_11_28_14_*.sql`: from [Questie](https://github.com/Questie/QuestieDB) (Questie team, GPL-3.0), its Forever corrections and
  play traces. Changed: converted to our database tables, only where ours lacked it.
- Live WoW Forever world data (quest records, object templates, vendor items, trainer levels) in
  `sql/custom/world/2026_11_12_14_*.sql`, `2026_11_13_88_*.sql`, `2026_11_13_90_*.sql`, `2026_11_14_96_*.sql`, `2026_11_15_96_*.sql`, `2026_11_17_81_*.sql`,
  `2026_11_17_96_*.sql`, `2026_11_18_96_*.sql`, `2026_11_19_96_*.sql`, `2026_11_21_95_*.sql` and `2026_11_21_51_*.sql` (vendors and trainers) (and the prerequisite check in
  `2026_11_19_97_*.sql`; the giver in `2026_11_21_95_*.sql` from NorgannonDB by zmarotrix, GPL-3.0): Data from
  [Efficient Games](https://efficient.games) (https://github.com/JIVESCORP/eg-link-output-wowf), licensed under
  [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Changed: only the records we lacked or had different were picked and
  converted to our database tables.
- Creature drops in `sql/custom/world/2026_11_20_99_world_forever_wowhead_drops_1120.sql` and
  `2026_11_21_50_world_forever_wowhead_dungeon_drops_1121.sql` (dungeon bosses, rares and elites): Wowhead's WoW Forever database
  (www.wowhead.com/forever), drop counts over kills from its NPC pages. Changed: written as our own loot rows with the measured chance.
- Trainer lists in `sql/custom/world/2026_11_21_54_world_forever_wowhead_trainers_1121.sql`: Wowhead's WoW Forever database
  (www.wowhead.com/forever), the spells, prices and skill levels on its trainer pages. Changed: written as our own trainer rows.
- Trying Times and Bring Back a Bang in `sql/custom/world/2026_11_22_34_world_forever_wetlands_quests_and_markers.sql`: quest records
  from [Efficient Games](https://efficient.games) (EG Link, CC BY 4.0), givers from QuestieDB's Forever traces (GPL-3.0), and the egg and
  explosives spawns and loot from Everlake's world data (buildthehomelab/wow-everlake-world-data, GPL-3.0, from Wowhead Forever map
  points). Changed: compared with our world and only what we lacked was written as ours; the map areas are drawn from our own spawns.
- Spark of Freedom in `sql/custom/world/2026_11_22_35_world_forever_spark_of_freedom_escort.sql`: quest record from Efficient Games
  (EG Link, CC BY 4.0) as Everlake's world data has it (GPL-3.0), giver and turn-in from QuestieDB's Forever traces (GPL-3.0). Changed:
  written as our rows; the escort script and path are ours.
- My Little Friends in `sql/custom/world/2026_11_30_91_world_forever_my_little_friends.sql`: quest record, objectives, texts,
  vendor item and NPC names from [Efficient Games](https://efficient.games) (EG Link, CC BY 4.0); kit contents and critter spawn spots
  from QuestieDB's Forever and Season of Discovery data (GPL-3.0). Changed: written as our rows; spawn heights read on our own maps,
  and the specimen catch is our own SmartAI.
- Missing Forever quests in `sql/custom/world/2026_12_01_30_world_forever_missing_quests_kalimdor_1.sql`: quest records, objectives,
  rewards, texts and the givers and turn-ins players met from [Efficient Games](https://efficient.games) (EG Link, CC BY 4.0); previous
  quests, exclusive pairs and object givers from QuestieDB's Forever data (GPL-3.0). Changed: written as our rows.
- French quest text in `sql/custom/world/2026_11_15_98_world_forever_quest_locale_frFR_wowhead.sql`: from Wowhead's WoW Forever
  database (www.wowhead.com/forever), French pages, collected and shared by Ashendris (Mizuka). Changed: compared with our world and
  only the fields we lacked or that differ from live were written.
- Quest givers, drops and vendor items in `sql/custom/world/2026_11_13_91_world_forever_everlake_data.sql` and
  `2026_11_15_97_world_forever_everlake_data_1115.sql`, `2026_11_16_97_world_forever_everlake_data_1116.sql`,
  `2026_11_17_97_world_forever_everlake_data_1117.sql`, `2026_11_19_98_world_forever_everlake_data_1119.sql` (with Everlake's fixes for
  Kobold Tracks, spawn heights and the Azuregos ledger) `2026_11_19_99_world_forever_everlake_writs_1119.sql` (Craftsman's Writs,
  rare drops, quest fixes) and `2026_11_20_96_world_forever_everlake_npcs_1120.sql` (creatures and objects quests need, EG Link
  templates only; fixed by `2026_11_20_98_world_forever_everlake_npcs_fix_1120.sql`) and
  `2026_11_20_97_world_forever_everlake_quests_1120.sql` (seven Forever quests),
  `2026_11_21_90_world_forever_everlake_npcs_objects_1121.sql` (creatures, objects, quest-item drops, swim fixes) and
  `2026_11_21_91_world_forever_everlake_quests_1121.sql` (Forever quests and Icy Veins turn-in texts),
  `2026_11_21_52_world_forever_everlake_quests_2_1121.sql` (six more of those quests) and
  `2026_11_21_92_world_forever_everlake_bosses_1121.sql` (Kresh, Old Serra'kis and Mana Wraith abilities) and
  `2026_11_21_93_world_forever_everlake_gossip_1121.sql` (132 gossip choices that had no option; VMaNGOS menus and conditions) and
  `2026_11_21_94_world_forever_everlake_gossip_2_1121.sql` (the last gossip choices and conversations; VMaNGOS and AzerothCore): from Everlake's world data
  ([buildthehomelab/wow-everlake-world-data](https://github.com/buildthehomelab/wow-everlake-world-data), GPL-3.0), which in turn
  credits EG Link (CC BY 4.0), Polestar forever-db, QuestieDB, ForeverDB.net (GPL-3.0), NorgannonDB by zmarotrix (GPL-3.0), Icy Veins'
  WoW Forever database (db.icy-veins.com/wow-forever) and Wowhead's WoW Forever database (www.wowhead.com/forever). Changed: compared with our world and only rows we lacked were written as ours.
- Ideas from the Everlake core (https://github.com/buildthehomelab/wow-trinitycore-everlake, GPL-2.0, a fork of this core), written
  as our own code: the hunter pet's food type taken from the client's Item table (`ObjectMgr::LoadItemTemplates`), and the hunter
  pet's wild attack speed through the client's Faster / Slower Attack passives (`ClassicPetAttackSpeed.h`), and Classic mob tagging,
  where the first player or bot to hit a mob owns it with their group (`Classic.FirstTagOwnsMob`, `Creature::SetTappedBy`, off by default).
- From the Everlake core (https://github.com/buildthehomelab/wow-trinitycore-everlake, GPL, a fork of this core), written as our
  own code: ranged weapons and wands take the ranged stat budget column (`GetRandomPropertyPoints`, ItemEnchantmentMgr.cpp).
- From the Everlake core (https://github.com/buildthehomelab/wow-trinitycore-everlake, GPL-2.0, a fork of this core), taken as
  given: a TACT key we don't hold is answered "not public" (`HotfixHandler.cpp`, Everlake 973f193b), and worldserver.conf.d files
  keep their keys with no `[section]` header or with several (`ConfigMgr::LoadAdditionalFile` and its test, Everlake db11c6d9 and
  03481268).
- Weapon chance-on-hit rates in `sql/custom/world/2026_11_06_41_world_classic_weapon_proc_every_hit.sql` and
  `2026_11_16_80_world_forever_item_proc_ppm_measured.sql`: from [wowsims/forever](https://github.com/wowsims/forever)
  (`tools/database/overrides/weapon_procs.go`), MIT licence, copyright the wowsims contributors. Only the rates were taken.
- Forever Combat Nameplates (`src/modules/PlayerbotV2/Addon/ForeverCombatNameplates` and the combat nameplate filter in `Player.cpp`,
  `ChatHandler.cpp`, `WorldSession.cpp` and `ViewerDependentValues.h`): contributed with permission to use it as this project's own
  work, so it is part of our own code and licensed GPL-2.0-or-later.
- The Hallow's End link for the Southshore Stink Bomb Counter in `sql/custom/world/2026_11_16_97_*.sql` and the Pledge of Adoration
  cards in `2026_11_19_98_*.sql` were checked against
  [cmangos classic-db](https://github.com/cmangos/classic-db) (GPL-2.0).
- `sql/custom/world/2026_11_20_70_*`, `_71_*` and `_72_*` (live NPC templates, new quests, live drops): data from
  [Efficient Games](https://efficient.games) (https://github.com/JIVESCORP/eg-link-output-wowf), licensed under
  [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/), picked and converted to our tables. Quest givers, turn-ins, classes
  and previous quests in `_71_` also from [NorgannonDB](https://github.com/zmarotrix/NorgannonDB) by zmarotrix (GPL-3.0).

## Licence of Karrz's own work

As stated under "Licence of each part" above, Karrz's own work in the bot module is licensed GPL-2.0-or-later, while files derived from agatho's PlayerbotV2, ike3/cmangos playerbots or VMaNGOS keep those projects' GPL-2.0 terms.

### Files that are Karrz's own work

```
src/modules/PlayerbotV2/Bot/Dungeon/TankStill.h
src/modules/PlayerbotV2/Bot/Gear/RaidEnchants.cpp
src/modules/PlayerbotV2/Bot/Gear/RaidEnchants.h
src/modules/PlayerbotV2/Bot/Gear/RaidLoadout.cpp
src/modules/PlayerbotV2/Bot/Gear/RaidLoadout.h
src/modules/PlayerbotV2/Bot/PlayerCraftOrder.h
src/modules/PlayerbotV2/Bot/Raid/BossWarnings.cpp
src/modules/PlayerbotV2/Bot/Raid/BossWarnings.h
src/modules/PlayerbotV2/Bot/Raid/DispelWorth.h
src/modules/PlayerbotV2/Bot/Raid/RaidEncounterData_AQ20.cpp
src/modules/PlayerbotV2/Bot/Raid/RaidEncounterData_AQ40.cpp
src/modules/PlayerbotV2/Bot/Raid/RaidEncounterData_NAXX.cpp
src/modules/PlayerbotV2/Bot/Raid/RaidEncounterData_ZG.cpp
src/modules/PlayerbotV2/Bot/Raid/RaidFightScript.cpp
src/modules/PlayerbotV2/Bot/Raid/RaidFightScript.h
src/modules/PlayerbotV2/Bot/Raid/RaidHealGroups.h
src/modules/PlayerbotV2/Bot/Raid/RaidHealSlots.h
src/modules/PlayerbotV2/Bot/Raid/RaidManaLedger.h
src/modules/PlayerbotV2/Bot/Raid/RaidMechanics_AQ40.cpp
src/modules/PlayerbotV2/Bot/Raid/RaidMechanics_Naxx.cpp
src/modules/PlayerbotV2/Bot/Raid/RaidMechanics_ZG.cpp
src/modules/PlayerbotV2/Bot/Raid/RaidReadiness.h
src/modules/PlayerbotV2/Bot/Raid/RaidRoster.h
src/modules/PlayerbotV2/Bot/Raid/ZgHakkar.h
src/modules/PlayerbotV2/Bot/World/SpreadSpot.h
src/modules/PlayerbotV2/Combat/Apl/AplPetThrottle.h
src/modules/PlayerbotV2/Combat/LazyLock.h
src/modules/PlayerbotV2/Fleet/AreaCap.h
src/modules/PlayerbotV2/Fleet/BotSize.h
src/modules/PlayerbotV2/Fleet/DayRhythm.h
src/modules/PlayerbotV2/Fleet/OwnerCatchUp.h
src/modules/PlayerbotV2/Fleet/OwnerTrail.h
src/modules/PlayerbotV2/Fleet/PetSnap.h
src/modules/PlayerbotV2/Fleet/PickupGroups.h
src/modules/PlayerbotV2/Fleet/PlayerCraftOrders.cpp
src/modules/PlayerbotV2/Fleet/PlayerCraftOrders.h
src/modules/PlayerbotV2/Fleet/PlayerWorkAreas.h
src/modules/PlayerbotV2/Fleet/QuestSiteShare.h
src/modules/PlayerbotV2/Fleet/RaidSubgroupPlan.h
src/modules/PlayerbotV2/Fleet/SoakAnchors.h
src/modules/PlayerbotV2/Fleet/StrandedWatch.h
src/modules/PlayerbotV2/Fleet/StrangerBoard.h
src/modules/PlayerbotV2/Fleet/TownGather.h
src/modules/PlayerbotV2/Fleet/TownGatherSource.h
src/modules/PlayerbotV2/Fleet/WorldLeash.h
src/modules/PlayerbotV2/Fleet/WorldPvp.h
src/modules/PlayerbotV2/Session/LazyLock.cpp
src/modules/PlayerbotV2/Session/LazyLock.h
src/server/game/Groups/BotGroupRules.h
tests/game/ClassicAreaCap.cpp
tests/game/ClassicBossWarnings.cpp
tests/game/ClassicBotGroupRules.cpp
tests/game/ClassicBotSize.cpp
tests/game/ClassicDayRhythm.cpp
tests/game/ClassicLazyLock.cpp
tests/game/ClassicOwnerCatchUp.cpp
tests/game/ClassicOwnerTrail.cpp
tests/game/ClassicPetAttackSpeed.cpp
tests/game/ClassicPetFollowSpeed.cpp
tests/game/ClassicPetSnap.cpp
tests/game/ClassicPlayerCraftOrder.cpp
tests/game/ClassicPlayerWorkAreas.cpp
tests/game/ClassicQuestSiteShare.cpp
tests/game/ClassicRaidConsumables.cpp
tests/game/ClassicRaidDispel.cpp
tests/game/ClassicRaidFightScript.cpp
tests/game/ClassicRaidHealGroups.cpp
tests/game/ClassicRaidHealSlots.cpp
tests/game/ClassicRaidLoadout.cpp
tests/game/ClassicRaidResistPotions.cpp
tests/game/ClassicRaidRoster.cpp
tests/game/ClassicRaidSubgroupPlan.cpp
tests/game/ClassicSoakAnchors.cpp
tests/game/ClassicSpreadSpot.cpp
tests/game/ClassicStrandedWatch.cpp
tests/game/ClassicStrangerBoard.cpp
tests/game/ClassicTankStill.cpp
tests/game/ClassicTownGather.cpp
tests/game/ClassicWorldPvp.cpp
tests/game/PetStayCommand.cpp
```

### Files with other contributors who agreed to GPL-2.0-or-later

```
src/modules/PlayerbotV2/Fleet/InstanceGroupCap.h: Karrz and Tempritscher (OxideGer), agreed 2026-12-03
```

Tempritscher's contributions stay credited to him under the username Tempritscher.
