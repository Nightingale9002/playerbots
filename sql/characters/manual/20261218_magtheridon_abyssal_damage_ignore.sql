-- Target: local characters database. Low bits 2 encode ignore all.
-- Remove only ignore all from the existing Burning Abyssal rule.
UPDATE ai_playerbot_priority_target
SET ignore_mode = ignore_mode - 2
WHERE entry = 17454 AND (ignore_mode & 3) = 2;
