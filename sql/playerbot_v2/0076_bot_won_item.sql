-- Migration: 0076_bot_won_item
-- Date:    2026-12-11
-- Purpose: `.bot regear` re-rolls a companion's generated pieces to the live gear pool and never the pieces it looted itself. A looted
--          piece can't be told from a generated one on the item, so a companion's loot (a roll it won included) is recorded here when
--          it loots it. Equippable pieces of green quality and up, owned companions only.
--
--          Columns:
--            item_guid    item_instance.guid of the looted piece
--            bot_guid     the companion's character guid
--            item_entry   the item's entry (for reading the table by hand)
-- Reverts: yes (DROP TABLE playerbot_v2_bot_won_item).

CREATE TABLE IF NOT EXISTS playerbot_v2_bot_won_item (
    item_guid  BIGINT UNSIGNED NOT NULL,
    bot_guid   BIGINT UNSIGNED NOT NULL,
    item_entry INT UNSIGNED    NOT NULL,
    won_at     TIMESTAMP       NOT NULL DEFAULT CURRENT_TIMESTAMP,
    PRIMARY KEY (item_guid),
    KEY idx_bot (bot_guid)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

INSERT INTO playerbot_v2_schema_version (version, sha256) VALUES
    (76, REPEAT('0', 64))
ON DUPLICATE KEY UPDATE applied_at = CURRENT_TIMESTAMP;
