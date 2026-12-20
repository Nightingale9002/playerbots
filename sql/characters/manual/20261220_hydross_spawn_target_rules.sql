-- Local characters database. Focus Hydross spawns once tank threat permits.
-- Keep existing ignore flags, provenance and unrelated targets unchanged.
UPDATE ai_playerbot_priority_target
SET priority = 5
WHERE entry IN (22035, 22036) AND priority <> 5;
