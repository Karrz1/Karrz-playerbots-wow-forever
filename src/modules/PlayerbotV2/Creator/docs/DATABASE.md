# ForeverBot Creator - Database

Migration `sql/playerbot_v2/0075_forever_bot_creator.sql` (characters DB, applied by the module's migration manager):

* `playerbot_v2_creator_cooldown` - PK (`account_id`, `operation`), `until_unix`. Expired rows are deleted at start-up.
* `playerbot_v2_creator_audit` - id, created_unix, operation, request_id, via, actor_account, actor_guid, target_guid,
  old_value, new_value, result, gm_override, backend; indexes on created_unix, actor_account, target_guid. Rows older
  than `AuditRetentionDays` are pruned at start-up.
* Ledger row 75 in `playerbot_v2_schema_version`.

No core table is altered. Character data is written with existing core prepared statements (`CHAR_UPD_NAME_BY_GUID`,
`CHAR_DEL_CHAR_DECLINED_NAME`, `CHAR_UPD_CHAR_SURNAME`, `CHAR_DEL_CHARACTER_CUSTOMIZATIONS`,
`CHAR_INS_CHARACTER_CUSTOMIZATION`).

## Upgrade
Start the worldserver; the migration manager applies 0075. Without it the Creator logs a warning and stays off.

## Rollback
Set `Playerbot.Creator.Enable = 0`, then (optional):
```sql
DROP TABLE IF EXISTS playerbot_v2_creator_cooldown;
DROP TABLE IF EXISTS playerbot_v2_creator_audit;
DELETE FROM playerbot_v2_schema_version WHERE version = 75;
```
Companions already created remain normal bot characters.
