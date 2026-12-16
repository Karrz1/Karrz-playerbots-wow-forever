# Playerbot V2 — SQL migrations

Per `v2/SCHEMA.md`. Migration files in this directory are numbered, append-only, and idempotent. Run by `Persistence/PlayerbotMigrationMgr` at module init.

For full setup instructions (schema creation, config, world fixes) see
`v2/INSTALL.md`.

## Order
Applied in ascending numeric order; each file records itself in
`playerbot_v2_schema_version`. Current set:

- `0001_init.sql` — schema_version + core tables (account, character, personality, preferences, population_target)
- `0002`–`0014` — owner/squad control, talent builds, population columns, guild metadata, world metadata, leveling zone, fleet vitals, archetype, craft orders, stuck-objective ledger
- `0015_name_pool.sql` — the curated ~107k-row random bot **name pool** (`playerbots_names`), shipped with use-state reset so a fresh install starts with the whole pool available
- `0016`–`0017` — talent builds for 12.1, shared-database split
- `0018_companion_roster.sql` — `companion_saved` on `playerbot_v2_character`: the owner's saved companion roster
- `0019_bot_texts.sql` — (shared DB) the bots' speech lines and per-key speak chances, carried over from the ike3 build's `ai_playerbot_texts`
- `0020_starter_pet_granted.sql` — `playerbot_v2_character.starter_pet_granted`: a hunter companion's starter pet is granted once, never again after its owner abandons it
- `0022_bot_text_weight.sql` — (shared DB) `playerbot_v2_bot_text.weight`: a line's relative odds within its key, restoring the ike3 lines that 0019's unique key had collapsed
- `0023_companion_gear_varied.sql` — `playerbot_v2_character.gear_varied`: a companion geared before per-bot gear variety gets one full gear re-roll, then never again
- `0024_companion_role.sql` — `playerbot_v2_character.companion_role`: a companion's declared role (tank/healer/dps), kept across relog, `.bot call` and restart
- `0025_owner_gear_mode.sql` — `playerbot_v2_owner_gear`: the gear mode (match / best / t1 / t2 / t3) an owner chose for their companions, per owner account
- `0038_owner_language.sql` — `playerbot_v2_owner_language`: the language (en / ru) a player chose for the bots' replies with `.bot language`, per account
- `0040_companion_talent_code.sql` — `playerbot_v2_character.companion_talents`: a companion's own talent build, given as a Wowhead Forever talent calculator code (`change talents <link>`), kept across relog and restart
- `0041_bot_text_fixes.sql` — (shared DB) removes stock lines that read as nonsense or as a bot: the `suggest_something` line that was only `%zone_name`, and "dont ask me %s, im just a bot"
- `0042_bot_text_meta_lines.sql` — (shared DB) removes four "not understood" replies that talk about the chat like a program ("getting confused from chat again", "i will attempt to understand that comment", ...)
- `0060_companion_owner_orders.sql` — `playerbot_v2_character.owner_orders`: a companion's standing "loot all" and "gather on" orders, kept across relog, `.bot call` and restart
- `0076_bot_won_item.sql` — `playerbot_v2_bot_won_item`: the equipment pieces a companion looted itself, which the live gear re-roll (`.bot regear`) leaves on
- `0082_barrens_chat.sql` — (shared DB) `suggest_barrens`: Barrens General chatter (Chuck Norris facts, Mankrik's wife) that world bots in The Barrens post alongside ike3's generic lines
- `0083_companion_formation_spacing.sql` — `playerbot_v2_character.formation_spacing` / `spacing_yd`: a companion's spacing order (preset and "distance <n>" yards), kept across relog, `.bot call` and restart
- `0084_barrens_chat_more.sql` — (shared DB) more `suggest_barrens` lines (Chuck Norris facts, Mankrik's wife), so a busy Barrens General does not repeat 0082's 22 within minutes

## Discipline
- Never edit a numbered migration after it ships. Add a new one to amend.
- Each migration is self-contained: no cross-file dependencies on application order beyond numbering.
- Reversibility documented in the file header.
