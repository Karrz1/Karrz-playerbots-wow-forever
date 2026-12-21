# Changelog

All notable changes to TortoiseBotsForeverManager are documented here.

## v1.2.0 (2026-12-21)

- Party tab: Dungeon teleport picker (TBF #34) (!38)

---

## v1.1.3 (2026-12-20)

- Bot panel: bags full and an upgrade for you, with a Give button (!37)

---

## v1.1.2 (2026-12-18)

- Party switches: AoE and Auto CC read ON before the server answers (TBF #1296) (!35)
- Show why a bot order failed (TBF #1300) (!36)

---

## v1.1.1 (2026-12-18)

- Hire tab: offer exactly the Forever race/class pairs (Skyborne included) (!34)

---

## v1.1.0 (2026-12-17)

- Bots respond again: solo connection, order feedback, new navigation, no dead buttons (!33)

---

## Unreleased

- Handshake: always asks the server for `TBM:VERBS`/`TBM:CAPS` with a whisper-to-self addon `roster` request (solo included), retries after 2 s, 5 s, 15 s then every 60 s, and resyncs on login/loading screens, group roster changes, server version/protocol changes and unanswered periodic checks.
- Status line shows **Connecting to server…** and then **Server not answering**; added the **Sync** button, `/tbfm sync`, and `/tbfm debug handshake`.
- VERBS count mismatches are logged in the debug output and retried instead of being silently kept.
- Removed the WIP grey-out, WIP banner and WIP tooltips. Controls now wait with **Waiting for server…** before the handshake, then follow the server's advertised verbs with **Not supported by this server** for unsupported ones.
- Non-GM players never fall back to `.tb` GM bridge commands; the bridge is used only when the server advertises `tb-gm` to this player.
- Removed the **Positions** tab: **Formation** (Camp) is the one place to shape the group.
- UI redesign (`docs/redesign-2026-12.md`): expanded the main panel to a fixed `700 × 520` frame (scaled via **Settings → Window size**) and replaced the cramped horizontal tab strip with a `148 px` left vertical navigation rail grouped into **COMMAND** (`Fight`, `Camp`, `Raid`), **GROUP** (`Party`, `Armory`, `Hire`), **BOTS & GUILD** (`Roster`, `Guild`), and **ACTIVITIES** (`Dungeon`, `Loot`, `Log`).
- Unified button feedback across **Fight**, **Camp**, **Raid**, **Hire**, **MiniBar**, and **BotPanel**: every order now sets `Waiting` (amber border + corner pip + `Sending <Order>…`), `OK` (green flash), or `Error` (red flash + timeout notice) across both native addon verbs and `.tb` GM bridge replies; all reply variants clear the matching button, and disabled buttons keep their feedback and wait-state border. Pre-handshake controls use a slate wait border; a dead server shows **Server not answering — click Sync**.
- Cleaned up duplicate/unclear labels and layouts: renamed `My pull` → `Self pull`, `Use` → `Interact`, `Bots` → `Bot switches`, Guild `Rank` → `Bot rank`, and Guild `Sync` → `Refresh`; disabled `Summon Raid` with a reason outside a raid; shared the target/party scope card with **Raid**; turned **Dungeon** into structured `LEADERSHIP MODES` and `CURRENT RUN` cards; widened **BotPanel** (`364 × 486`) and aligned Roster, Guild, Armory, Hire, and Loot to the `516 px` content area.
- Added Lua tests for the handshake state machine (solo/party requests, retry schedule, commit, version/protocol/check restarts, VERBS mismatch, GM gating, UI state, sync and debug).
- Transport: the addon accepts `TBM:TRANSPORT|whisper` and sends `TBM` addon messages as self-whispers to the player's own name, so `order`, `inv`/`inventory`/`item`, `professions`, `lootlog` and every other addon-only verb work solo or in battlegrounds.
- Roster polling: a failed or timed-out queued poll clears its flag and retries through the handshake machine instead of deadlocking the first roster request.
- Raid tab: encounter helpers and raid tactics gate on the advertised `action raid …` verbs; the unsupported Turtle custom raids controls were removed.
- Dungeon tab: removed the refused **Enter** (`cmd enter near`) and **Bind raid** (`commander bind … raid`) controls. **Raid hire** stays hidden unless the server advertises `hire-raid`.
- Capability gating: **Downtime**, **AutoGear** and **Upkeep** only show when the server advertises `downtime`, `autogear` and `upkeep`; the bag upgrade sweep and AutoGear now share one visible gear control. Focus mark works with the advertised `focus-mark` cap and `behavior <bot> status` state. Flag-gated features and tabs are hidden and listed in the new **Server features** panel (Info tab and Settings button), with an on/off lamp, a one-line description and the server config key (or "Ask the server admin"); context-gated controls (**attack**/pull without an enemy target, Release with no dead bot, offline Upkeep/AutoGear, healer focus mark, no-paladin Blessings, Raid tab outside a raid) stay visible, disabled, with a reason tooltip.
- Loot history: the catch-up `lootlog` request runs when `TBM:CAPS` advertises `loot-log` and again when the Loot view opens with no rows; rows expand to the full content width when they fit, and source/bot/reason columns show full names.
- Scope and feedback: the scope banner reads **whole party**, **this bot** or **no bots in scope**; CC Mark **Next** disables without an enemy target or a placed mark; every refused order shows the server's code and human message in the status line.
- Duplicates consolidated: the separate Bots overview window and Party **Bot switches** button were removed (Fight owns party-wide switches, BotPanel owns per-bot switches); the Guild tab's role picker cycles the bot's combat role for guild bots outside the party; the item menu's **Send by mail** now names the player recipient (`sendmail <Player> <link>`), while the Vault remains the place to list/withdraw/take bank and mail.

---

## v1.0.5 (2026-12-15)

- Raid ready button: invite, raid, summon, formation, ready check (#45) (!31)
- fix(run): Bind names every bot of the party (hires too) (!32)

---

## v1.0.4 (2026-12-10)

- Move to GitLab: links, release CI (!30)

---

## v1.0.3 (2026-12-09)

## What's Changed
* Positions tab: match replies by token, keep late cursor results, fix tooltip by @waterys419 in https://github.com/TortoiseBots/TortoiseBotsForeverManager/pull/23
* fix: Summon Party hears TortoiseBotsForever's summon replies (#28) by @jabartik in https://github.com/TortoiseBots/TortoiseBotsForeverManager/pull/29
* feat: guild orders on ForeverCore by @Sagiroth in https://github.com/TortoiseBots/TortoiseBotsForeverManager/pull/27

## New Contributors
* @jabartik made their first contribution in https://github.com/TortoiseBots/TortoiseBotsForeverManager/pull/29

**Full Changelog**: https://github.com/TortoiseBots/TortoiseBotsForeverManager/compare/v1.0.2...v1.0.3

---

## v1.0.2 (2026-12-01)

## What's Changed
* Fix Lua errors when targeting units during combat (secret strings) by @Sagiroth in https://github.com/TortoiseBots/TortoiseBotsForeverManager/pull/26


**Full Changelog**: https://github.com/TortoiseBots/TortoiseBotsForeverManager/compare/v1.0.1...v1.0.2

---

## v1.0.1 (2026-11-30)

## What's Changed
* fix: a typed-in release version always wins by @Sagiroth in https://github.com/TortoiseBots/TortoiseBotsForeverManager/pull/15
* Hire tab for servers that allow hiring anywhere by @Sagiroth in https://github.com/TortoiseBots/TortoiseBotsForeverManager/pull/17
* Repair tooltip names field repair bots by @Sagiroth in https://github.com/TortoiseBots/TortoiseBotsForeverManager/pull/20
* Armory tab and Bot Panel gear readiness by @Sagiroth in https://github.com/TortoiseBots/TortoiseBotsForeverManager/pull/21
* Positions tab: place, rally and fall back (TortoiseBotsForever#15) by @waterys419 in https://github.com/TortoiseBots/TortoiseBotsForeverManager/pull/22
* feat: releases via the shared workflow, with a Discord post by @Sagiroth in https://github.com/TortoiseBots/TortoiseBotsForeverManager/pull/24
* ci: Discord post number from a repository variable by @Sagiroth in https://github.com/TortoiseBots/TortoiseBotsForeverManager/pull/25


**Full Changelog**: https://github.com/TortoiseBots/TortoiseBotsForeverManager/compare/v1.0.0...v1.0.1

---

## v1.0.0 (2026-11-24)

### Release & Changelog Automation
- Manual Release action runs tests, bumps the `.toc` version, tags, packs an installable zip, and publishes a GitHub release with merged PR notes. [#10](https://github.com/TortoiseBots/TortoiseBotsForeverManager/pull/10)
- Releases now support patch, minor, major, and custom version bumps; TBFM keeps its own `X.Y.Z` version and drops the old `-forever.N` numbering. [#13](https://github.com/TortoiseBots/TortoiseBotsForeverManager/pull/13)
- Release notes and `CHANGELOG.md` can be AI-generated from merged PRs, with a plain GitHub PR-list fallback when no API key is configured. [#11](https://github.com/TortoiseBots/TortoiseBotsForeverManager/pull/11)
- AI changelog endpoint and model are configurable via repo variables with secret fallback; optional reasoning effort controls model depth. [#12](https://github.com/TortoiseBots/TortoiseBotsForeverManager/pull/12)
- AI changelog wait now extends to five minutes, preventing high-reasoning releases from timing out before commit and tag. [#14](https://github.com/TortoiseBots/TortoiseBotsForeverManager/pull/14)

### Client Compatibility & Stability
- Fixed WoW Forever startup and styling issues from legacy group events, missing backdrops, default button colors, secret health, and header layout so the window and minimap button appear correctly. [#6](https://github.com/TortoiseBots/TortoiseBotsForeverManager/pull/6)
- Queued chat sends now respect combat lockdown, avoiding `ADDON_ACTION_BLOCKED ... UNKNOWN()` from chat fallback and Forever bridge paths during combat. [#9](https://github.com/TortoiseBots/TortoiseBotsForeverManager/pull/9)

### Forever Bridge & Protocol
- Native TBM channel routing sends each command the way the server supports it: native messages for known commands, GM bridge fallback when needed, and greyed “not available yet” buttons otherwise. [#8](https://github.com/TortoiseBots/TortoiseBotsForeverManager/pull/8)

### Orders & Bot Actions
- Equip upgrades, play-as-role, target-aware Rest/Use/Attack/Pull/Pull back/Focus, town errands, and quest accept are wired to newer `.tb` commands. [#4](https://github.com/TortoiseBots/TortoiseBotsForeverManager/pull/4)
- Bridge-mode craft and guild orders now send craft/farm/buy plus cancel/status/list commands, so the order window is no longer greyed out. [#5](https://github.com/TortoiseBots/TortoiseBotsForeverManager/pull/5)

### Commands & Documentation
- Consolidated commands under `/tbfm` for panel, trace, fake, and status; removed `/tbm` and `/tbmf` while keeping `/tb`, `/tbot`, and `/tortoise` aliases. [#1](https://github.com/TortoiseBots/TortoiseBotsForeverManager/pull/1)
- README and docs now target WoW Forever on ForeverCore and drop stale client version/build numbers. [#3](https://github.com/TortoiseBots/TortoiseBotsForeverManager/pull/3)
- README now states the project is an unofficial community project made for educational purposes. [#2](https://github.com/TortoiseBots/TortoiseBotsForeverManager/pull/2)
