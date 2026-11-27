-- Target: characters. Requires ai_playerbot_priority_target.ignore_mode.
-- Supersedes the 20261127 hatchling ignore-threat experiment.
-- Use ordinary primary-target threat and remaining-health damage budgets.
-- Preserve all other ignore bits, priority, source and reason.
UPDATE ai_playerbot_priority_target
SET ignore_mode = ignore_mode & ~4
WHERE entry = 23598;
