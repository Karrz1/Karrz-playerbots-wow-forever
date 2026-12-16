-- Migration: 0082_barrens_chat
-- Date:    2026-12-13
-- Purpose: Barrens chat. World bots in The Barrens post these in the zone's General channel (Bot/BotTextMgr.cpp,
--          SuggestBarrens) instead of only ike3's generic "what to do" lines, so Barrens General sounds like it did
--          on a live realm: Chuck Norris facts, Mankrik's wife, and the questions every Barrens player asked.
--          Light on purpose: nothing of the toxic / link-spam keys 0019 left out. No text contains a ';' (the
--          migration runner splits statements on it).
-- Reverts: yes (DELETE FROM {SHARED}.playerbot_v2_bot_text WHERE name = 'suggest_barrens').

-- @target: shared

INSERT IGNORE INTO {SHARED}.playerbot_v2_bot_text (name, text, say_type, reply_type, weight) VALUES
    ('suggest_barrens', 'Chuck Norris doesn''t need Mankrik''s wife. She found him.', 0, 0, 2),
    ('suggest_barrens', 'Chuck Norris can solo Onyxia. With a fishing pole.', 0, 0, 1),
    ('suggest_barrens', 'Chuck Norris doesn''t use a hearthstone. Azeroth moves under him.', 0, 0, 1),
    ('suggest_barrens', 'Chuck Norris counted to infinity. Twice. Still faster than the Crossroads flight path.', 0, 0, 1),
    ('suggest_barrens', 'Chuck Norris once rolled need on a mount. The mount said thank you.', 0, 0, 1),
    ('suggest_barrens', 'Chuck Norris doesn''t do Wailing Caverns. The caverns wail when he walks in.', 0, 0, 1),
    ('suggest_barrens', 'Chuck Norris never wipes. The raid just takes a nap out of respect.', 0, 0, 1),
    ('suggest_barrens', 'When Chuck Norris goes AFK, the mobs stop spawning to wait for him.', 0, 0, 1),
    ('suggest_barrens', 'Chuck Norris found the Lost Ones. They were hiding from him.', 0, 0, 1),
    ('suggest_barrens', 'Chuck Norris doesn''t need to be revived. Death resurrects him out of fear.', 0, 0, 1),
    ('suggest_barrens', 'Kodos don''t go extinct. They just heard Chuck Norris was in the Barrens.', 0, 0, 1),
    ('suggest_barrens', 'Where is Mankrik''s wife?', 0, 0, 3),
    ('suggest_barrens', 'anyone know where mankriks wife is? been looking for an hour', 0, 0, 2),
    ('suggest_barrens', 'LF Mankrik''s wife. Not for me, for Mankrik.', 0, 0, 1),
    ('suggest_barrens', 'where are the lost ones? quest says northwest but northwest of what', 0, 0, 1),
    ('suggest_barrens', 'is barrens chat always like this?', 0, 0, 1),
    ('suggest_barrens', 'how do you get to the Crossroads', 0, 0, 1),
    ('suggest_barrens', 'whats the best way to get out of the Barrens', 0, 0, 1),
    ('suggest_barrens', 'anyone else running from Crossroads to Ratchet for the 5th time', 0, 0, 1),
    ('suggest_barrens', 'who keeps killing all the plainstriders', 0, 0, 1),
    ('suggest_barrens', 'LFG Wailing Caverns, have snacks', 0, 0, 1),
    ('suggest_barrens', 'Did you know: Chuck Norris facts are the only thing slower than this zone.', 0, 0, 1);
