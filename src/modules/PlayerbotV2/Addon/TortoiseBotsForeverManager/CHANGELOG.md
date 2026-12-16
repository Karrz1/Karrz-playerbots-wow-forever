# Changelog

All notable changes to TortoiseBotsForeverManager are documented here.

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
