-- Characters only. Requires ai_playerbot_priority_target.ignore_mode.
-- Demon Chains: add threat (4) only. Preserve engage (8), priority and manual settings.
UPDATE ai_playerbot_priority_target
SET ignore_mode = ignore_mode | 4
WHERE entry = 17248 AND (ignore_mode & 4) = 0;
