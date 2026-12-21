<p align="center"><img src="docs/banner.jpg" alt="TortoiseBots Forever Manager"></p>

# TortoiseBotsForeverManager

The in-game control panel (`/tbfm`) for [TortoiseBotsForever](https://gitlab.com/tortoisebots/TortoiseBotsForever) on
**WoW Forever** (**ForeverCore**). It ports [TortoiseBotsManager](https://gitlab.com/tortoisebots/TortoiseBotsManager)
to the WoW Forever client, driving supported panels natively over the `TBM` addon channel (`TBM:VERBS` / `TBM:CAPS`)
with `.tb` bridge fallbacks for GM accounts.

> [!NOTE]
> The addon asks the server for its handshake automatically and retries until the server advertises its verbs and
> capabilities. Until then order controls wait with **Waiting for server…**; afterwards a verb the server does not
> advertise shows **Not supported by this server**, while sent orders flash amber while pending and green or red once
> answered. The status-bar **Sync** button or `/tbfm sync` re-runs the handshake, `/tbfm debug handshake` prints its state,
> and the main window (`700 × 520`, resizable) uses a left navigation rail grouped into **COMMAND**, **GROUP**, **ROSTER & GUILD**, and **ACTIVITIES**.
>
> When the server advertises `dungeon-teleport`, the Party tab's **Dungeon** button opens `.bot dungeon list` and
> teleports you and your bots with `.bot dungeon <key>`. It needs a full party of 5 (1 tank, 1 healer, 3 damage)
> and shows the server's refusal text in the status line.

## Install

1. Download the repository ZIP (**Code → Download ZIP**) or clone it.
2. Extract into `World of Warcraft/_forever_/Interface/AddOns/TortoiseBotsForeverManager` so
   `TortoiseBotsForeverManager.toc` sits at the folder root.
3. Restart the game client fully (not `/reload`) and run `/tbfm`.

## Screenshots

| Fight | Camp |
| :---: | :---: |
| <img src="docs/screenshots/fight.png" width="400" alt="Fight tab"> | <img src="docs/screenshots/camp.png" width="400" alt="Camp tab"> |
| **Party** | **Guild** |
| <img src="docs/screenshots/party.png" width="400" alt="Party tab"> | <img src="docs/screenshots/guild.png" width="400" alt="Guild tab"> |

<sub>Rendered offline via `tools/preview`.</sub>

## Documentation

| Area | Topics |
|---|---|
| [Usage](knowledge/usage/index.md) | [Supported Tabs & Capabilities](knowledge/usage/capabilities.md), [Slash Commands (`/tbfm`)](knowledge/usage/commands.md) |
| [Developers](knowledge/developers/index.md) | [Port Notes, Protocol & Tests](knowledge/developers/port-and-tests.md) |

Additional references: [`PROTOCOL.md`](PROTOCOL.md), [`PORT-NOTES.md`](PORT-NOTES.md). Bug reports and feature requests
go to [TortoiseBotsForever](https://gitlab.com/tortoisebots/TortoiseBotsForever).

## Credits & Licence

- TortoiseBotsManager by **Sagiroth** ([`TortoiseBots/TortoiseBotsManager`](https://gitlab.com/tortoisebots/TortoiseBotsManager)).
- Port to the WoW Forever client by [waterys419](https://github.com/waterys419).

Licensed under the **MIT License** ([`LICENSE`](LICENSE), [`NOTICE`](NOTICE)). Unofficial community project made for
educational purposes; not affiliated with Blizzard Entertainment or the WoW Forever project.
