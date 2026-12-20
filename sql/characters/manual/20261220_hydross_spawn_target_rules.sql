-- Local characters database. Supersedes the former priority-5 rule.
-- Keep existing ignore flags, provenance and unrelated targets unchanged.
UPDATE ai_playerbot_priority_target
SET priority = 0
WHERE entry IN (22035, 22036) AND priority <> 0;
