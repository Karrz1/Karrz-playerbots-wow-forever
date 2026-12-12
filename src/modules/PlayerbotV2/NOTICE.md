# Notice and credits: WoW Forever Bots

"WoW Forever Bots" by Karrz is the name of this bot system. Every upstream credit and license below stays in force.

This module is part of a TrinityCore-based tree and is distributed under the GNU General
Public License version 2 (`COPYING` at the repository root), the same terms as TrinityCore.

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
- **TortoiseBots** by Sagiroth (AGPL-3.0) was read for the guild orders idea (a guild bot that gathers or makes an item for a
  player of its guild). No code was copied; Fleet/GuildOrders and Bot/GuildOrder.h are written fresh for this engine.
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
- **ForeverBot Creator:** `Creator/`, created by Tempritscher (OxideGer) for WoW Forever, GPL-2.0-or-later like the rest
  of our own work.
- **Polestar guide data (GPL-3.0):** `sql/custom/world/2026_12_08_70_world_scoon_polestar_guides.sql` at the repository root is
  generated from Polestar's own levelling guides (https://github.com/fitzforge/polestar, 0xFitz and the Polestar contributors) and
  keeps their licence, GPL-3.0 (`tools/polestar/LICENSE-GPL-3.0.txt`, source in `tools/polestar/README.md`). It is data the server
  reads at run time; the guide follower code (`Bot/Guide/`, `Bot/States/Rules/GuideRules.cpp`, `tools/polestar/*.py`,
  `Addon/ForeverBots/ForeverBots_Self.lua`) is scoon's own (Chicken Nugget Scoon), GPL-2.0-or-later like his other contributions.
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
