-- Migration: 0075_forever_bot_creator
-- Date:    2026-12-07
-- Purpose: ForeverBot Creator (by Tempritscher / OxideGer; src/modules/PlayerbotV2/Creator/): players make, rename and restyle
--          their own permanent companions. The companions themselves need nothing new: the character is a normal row in
--          `characters` on a bot pool account, ownership stays in playerbot_v2_character.owner_account_id / owner_player_guid.
--          Two new tables, nothing existing is changed:
--
--          playerbot_v2_creator_cooldown  the cooldowns that must survive a restart (a rename cooldown is a day long), one row
--                                         per (account, operation); a row whose until_unix has passed is deleted at start-up.
--            account_id   the player's account (auth account.id)
--            operation    Creator::Operation: 0 create, 1 namecheck, 2 rename, 3 surname, 4 customize, 5 randomize, 6 transfer
--            until_unix   the unix second the cooldown ends
--
--          playerbot_v2_creator_audit     what was created or changed and the refused attempts that matter for security
--                                         (someone else's bot, a hired or lent bot, flooding). Rows older than
--                                         Playerbot.Creator.AuditRetentionDays are deleted at start-up.
--            created_unix   when
--            operation      create, rename, surname, customize, randomize, transfer, ...
--            request_id     the add-on's request id ('' from a command)
--            via            command, addon, gm, check (a refused request)
--            actor_account  the account that asked
--            actor_guid     the character that asked (guid low)
--            target_guid    the companion (guid low, 0 = none)
--            old_value      the value before (name, surname, appearance), cut to 64 bytes
--            new_value      the value after / what was asked
--            result         OK or the Creator error code (NOT_OWNER, PERSISTENCE_FAILED, ...)
--            gm_override    1 = a GM's limit override was in force
--            backend        the Creator backend (PlayerbotV2)
-- Reverts: yes (DROP TABLE playerbot_v2_creator_cooldown, playerbot_v2_creator_audit, no other data refers to them).

CREATE TABLE IF NOT EXISTS `playerbot_v2_creator_cooldown` (
    `account_id` INT UNSIGNED NOT NULL,
    `operation`  TINYINT UNSIGNED NOT NULL,
    `until_unix` BIGINT UNSIGNED NOT NULL,
    PRIMARY KEY (`account_id`, `operation`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS `playerbot_v2_creator_audit` (
    `id`            BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
    `created_unix`  BIGINT UNSIGNED NOT NULL,
    `operation`     VARCHAR(16) NOT NULL,
    `request_id`    VARCHAR(16) NOT NULL DEFAULT '',
    `via`           VARCHAR(8) NOT NULL DEFAULT '',
    `actor_account` INT UNSIGNED NOT NULL DEFAULT 0,
    `actor_guid`    BIGINT UNSIGNED NOT NULL DEFAULT 0,
    `target_guid`   BIGINT UNSIGNED NOT NULL DEFAULT 0,
    `old_value`     VARCHAR(64) NOT NULL DEFAULT '',
    `new_value`     VARCHAR(64) NOT NULL DEFAULT '',
    `result`        VARCHAR(32) NOT NULL,
    `gm_override`   TINYINT UNSIGNED NOT NULL DEFAULT 0,
    `backend`       VARCHAR(16) NOT NULL DEFAULT '',
    PRIMARY KEY (`id`),
    KEY `idx_created` (`created_unix`),
    KEY `idx_actor` (`actor_account`),
    KEY `idx_target` (`target_guid`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

INSERT INTO playerbot_v2_schema_version (version, sha256) VALUES
    (75, REPEAT('0', 64))
ON DUPLICATE KEY UPDATE applied_at = CURRENT_TIMESTAMP;
