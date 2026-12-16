-- Migration: 0084_barrens_chat_more
-- Date:    2026-12-13
-- Purpose: More Barrens chat. With Barrens General turned up (posts every few seconds, about three in four of them from
--          suggest_barrens) 0082's 22 lines repeated within minutes. These add Chuck Norris facts and the rest of what
--          Barrens General was known for. Same rules as 0082: light, nothing toxic or link-spam, no ';' in any text (the
--          migration runner splits statements on it).
-- Reverts: yes (DELETE FROM {SHARED}.playerbot_v2_bot_text WHERE name = 'suggest_barrens' AND text IN (...these...)).

-- @target: shared

INSERT IGNORE INTO {SHARED}.playerbot_v2_bot_text (name, text, say_type, reply_type, weight) VALUES
    ('suggest_barrens', 'Chuck Norris doesn''t wait for the Zeppelin. The Zeppelin waits for Chuck Norris.', 0, 0, 1),
    ('suggest_barrens', 'Chuck Norris tamed a Kolkar Centaur. As a hunter pet. As a warrior.', 0, 0, 1),
    ('suggest_barrens', 'Chuck Norris doesn''t loot corpses. Corpses hand him their gold.', 0, 0, 1),
    ('suggest_barrens', 'Chuck Norris can drink from the Oasis without getting a quest.', 0, 0, 1),
    ('suggest_barrens', 'Chuck Norris was level 60 before the level cap was invented.', 0, 0, 1),
    ('suggest_barrens', 'Chuck Norris doesn''t need a mount. The Barrens shrinks when he walks across it.', 0, 0, 1),
    ('suggest_barrens', 'Chuck Norris once pulled aggro from a raid boss by looking at it.', 0, 0, 1),
    ('suggest_barrens', 'Chuck Norris doesn''t have a hearthstone cooldown. Time just skips ahead.', 0, 0, 1),
    ('suggest_barrens', 'Chuck Norris finished Mankrik''s quest without ever finding the wife. She came to him to apologize.', 0, 0, 1),
    ('suggest_barrens', 'Chuck Norris doesn''t get dazed. The raptors do.', 0, 0, 1),
    ('suggest_barrens', 'Chuck Norris never repairs. His armor fixes itself out of fear.', 0, 0, 1),
    ('suggest_barrens', 'Chuck Norris can /sit in combat and still take no damage.', 0, 0, 1),
    ('suggest_barrens', 'The Barrens isn''t a desert. Chuck Norris drank all the water.', 0, 0, 1),
    ('suggest_barrens', 'Chuck Norris doesn''t use the Auction House. The Auction House uses Chuck Norris.', 0, 0, 1),
    ('suggest_barrens', 'Chuck Norris got exalted with the Kolkar. They are a hostile faction.', 0, 0, 1),
    ('suggest_barrens', 'Chuck Norris can tank Ragnaros in his starting gear.', 0, 0, 1),
    ('suggest_barrens', 'Chuck Norris doesn''t do dailies. Every day is Chuck Norris''s.', 0, 0, 1),
    ('suggest_barrens', 'Chuck Norris facts are like Barrens quests. There are too many and you keep doing them.', 0, 0, 1),
    ('suggest_barrens', 'Chuck Norris doesn''t need a guild. He is the guild.', 0, 0, 1),
    ('suggest_barrens', 'Chuck Norris once whispered a GM. The GM opened a ticket.', 0, 0, 1),
    ('suggest_barrens', 'What does Chuck Norris have in his bags? Your loot.', 0, 0, 1),
    ('suggest_barrens', 'Chuck Norris doesn''t fall off the Thousand Needles lift. The ground moves out of the way.', 0, 0, 1),
    ('suggest_barrens', 'Chuck Norris is the reason Hogger hides in Elwynn.', 0, 0, 1),
    ('suggest_barrens', 'Chuck Norris doesn''t ding. The server dings for him.', 0, 0, 1),
    ('suggest_barrens', 'Mankrik''s wife is in the same place as Chuck Norris''s weakness. Nobody has found either.', 0, 0, 2),
    ('suggest_barrens', 'found mankriks wife. she was with chuck norris the whole time', 0, 0, 1),
    ('suggest_barrens', 'mankrik is still looking for her btw. someone help that man', 0, 0, 1),
    ('suggest_barrens', 'hint for mankriks wife: south of the Crossroads, by the burnt huts', 0, 0, 1),
    ('suggest_barrens', 'how much longer is the barrens. asking for my feet', 0, 0, 1),
    ('suggest_barrens', 'WTB Chuck Norris carry through Wailing Caverns', 0, 0, 1),
    ('suggest_barrens', 'can we go back to chuck norris facts pls', 0, 0, 1),
    ('suggest_barrens', 'theres a raptor near the Crossroads that has killed me 4 times now', 0, 0, 1),
    ('suggest_barrens', 'is it just me or are there way too many zhevras out here', 0, 0, 1),
    ('suggest_barrens', 'Barrens chat is the best chat and I will not be taking questions', 0, 0, 1);
