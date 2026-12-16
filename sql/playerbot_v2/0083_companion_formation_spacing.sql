-- Migration: 0083_companion_formation_spacing
-- Date:    2026-12-13
-- Purpose: The owner's spacing order on a companion ("spacing tight|close|spread" and the exact yards of "distance <n>") was kept
--          in the bot logic only and went back to the default after every relog, `.bot call` and restart unless the add-on sent it
--          again. It is stored with the companion and given back at its login, like the follow distance.
--
--          Columns:
--            formation_spacing   the spacing preset: 0 tight, 1 close (default), 2 spread.
--            spacing_yd          the exact yards of a "distance <n>" order; 0 = the preset's yards.
-- Reverts: yes (DROP COLUMN formation_spacing, DROP COLUMN spacing_yd).

ALTER TABLE playerbot_v2_character
    ADD COLUMN formation_spacing TINYINT UNSIGNED NOT NULL DEFAULT 1,
    ADD COLUMN spacing_yd FLOAT NOT NULL DEFAULT 0;

INSERT INTO playerbot_v2_schema_version (version, sha256) VALUES
    (83, REPEAT('0', 64))
ON DUPLICATE KEY UPDATE applied_at = CURRENT_TIMESTAMP;
