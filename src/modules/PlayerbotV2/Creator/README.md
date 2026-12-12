# ForeverBot Creator

**ForeverBot Creator - Created by Tempritscher (OxideGer).**
Part of the WoW Forever Bots module (PlayerbotV2, GPL-2.0).

The Creator lets a player make a permanent companion bot of their own (name, optional surname, race, class, gender, role,
spec, appearance) and later rename it, change its surname or restyle it. Game masters can inspect, transfer and audit.
Every entry point goes through one service, `BotCreatorService`, so the chat commands and the ForeverBots add-on share
the same checks, limits, cooldowns, costs and audit.

The feature is **off by default** (`Playerbot.Creator.Enable = 0`) and stays off when migration 0075 is missing.

## Player commands

| Command | What it does |
|---|---|
| `.bot create <name> <race> <class> <tank\|healer\|dps> <male\|female> [--surname "Text"] [--spec word] [--look n,n,...]` | Creates a companion (role and gender may also be given the other way round). Without arguments it prints the races and classes your faction may use. |
| `.bot namecheck <name>` | Checks whether a name is free and valid, without reserving it. |
| `.bot rename <companion> <newname>` | Renames one of your own companions (offline only). |
| `.bot surname <companion> "Text"` / `.bot surname <companion> clear` | Sets or clears the surname (needs `Classic.CharacterSurnames`). |
| `.bot appearance <companion>` | Lists the appearance options with the current choice numbers. |
| `.bot appearance <companion> set n,n,...` | Sets choices by number, `0` keeps a value. |
| `.bot randomize <companion>` | Rolls a new valid appearance. |

## GM commands (`.playerbot creator ...`, RBAC_PERM_COMMAND_GM)

`help`, `inspect <companion>`, `audit [filter]`, `stats`, `reload`, `transfer <companion> <new owner character>`.

## Files

| File | Role |
|---|---|
| `CreatorRules.h` | Pure rules (parsing, UTF-8, surname text, error codes, rate limiter, replay guard, cost math). Unit tested. |
| `BotCreatorBackend.h` | Backend interface + capability flags (extension point for other bot systems). |
| `PlayerbotV2CreatorBackend.*` | The PlayerbotV2 backend (BotCharacterFactory, OwnerRegistry, async transactions). |
| `BotCreatorService.*` | The service: gates, validation, cooldowns, costs, audit, pending-write guard. |
| `../Commands/cs_playerbot_v2.cpp` | Chat command handlers. |
| `../Session/AddonControl.cpp` | `CREATOR_*` add-on messages. |
| `../../../../sql/playerbot_v2/0075_forever_bot_creator.sql` | Cooldown and audit tables. |
| `../conf/playerbot.conf.dist` | `Playerbot.Creator.*` keys (documented there). |

More: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md), [docs/SECURITY.md](docs/SECURITY.md),
[docs/ADDON_PROTOCOL.md](docs/ADDON_PROTOCOL.md), [docs/DATABASE.md](docs/DATABASE.md),
[docs/FEATURE_MATRIX.md](docs/FEATURE_MATRIX.md), [docs/TESTING.md](docs/TESTING.md),
[docs/SOURCE_AUDIT.md](docs/SOURCE_AUDIT.md), [docs/IMPLEMENTATION_PLAN.md](docs/IMPLEMENTATION_PLAN.md),
[docs/CHANGELOG.md](docs/CHANGELOG.md).
