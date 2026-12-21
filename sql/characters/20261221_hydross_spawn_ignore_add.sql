-- tbccharacters. Ignore only idle aggro circles of the two phase summons.
-- Preserve threat admission, priority, provenance and all other flags.
UPDATE ai_playerbot_priority_target
SET ignore_mode = ignore_mode | 512
WHERE entry IN (22035, 22036) AND (ignore_mode & 512) = 0;
