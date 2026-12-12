-- @target: characters
-- World bots that were placed on GM Island (map 1, zone 876) around a GM's test character there were logged out where they stood,
-- and a resident sleeps where it was logged out: they only woke again for someone on GM Island (PC 2026-12-10: Cypriana, Winifred).
-- Since this update GM Island is no place for world bots (WorldBotSpawner::CollectAnchors). Resident bots asleep there go back to
-- their hearthstone spot. Only bots (playerbot_v2_character); runs at startup before any bot logs in; safe to run more than once.
UPDATE `characters` c
JOIN `playerbot_v2_character` pv ON pv.`character_guid_low` = c.`guid`
JOIN `character_homebind` h ON h.`guid` = c.`guid`
SET c.`map` = h.`mapId`, c.`zone` = h.`zoneId`, c.`position_x` = h.`posX`, c.`position_y` = h.`posY`, c.`position_z` = h.`posZ`,
    c.`orientation` = h.`orientation`
WHERE c.`map` = 1 AND c.`zone` = 876;
