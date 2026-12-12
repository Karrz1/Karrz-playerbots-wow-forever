-- @target: characters
-- Same as 0080, run once more: before gmisland r2 a bot that was already logging in for a player who then went to GM Island was still
-- placed around them there (dev 2026-12-10: Sabina, Federo, Hayworth, Darsy). Bots asleep on GM Island go back to their hearthstone
-- spot. Only bots (playerbot_v2_character); runs at startup before any bot logs in; safe to run more than once.
UPDATE `characters` c
JOIN `playerbot_v2_character` pv ON pv.`character_guid_low` = c.`guid`
JOIN `character_homebind` h ON h.`guid` = c.`guid`
SET c.`map` = h.`mapId`, c.`zone` = h.`zoneId`, c.`position_x` = h.`posX`, c.`position_y` = h.`posY`, c.`position_z` = h.`posZ`,
    c.`orientation` = h.`orientation`
WHERE c.`map` = 1 AND c.`zone` = 876;
