-- Local characters database. Requires ai_playerbot_priority_target.ignore_mode.
-- Only the two elementals summoned on a phase change.
INSERT IGNORE INTO ai_playerbot_priority_target (entry, priority, ignore_mode, source, reason)
VALUES (22035, 5, 0, 'manual', 'Hydross pure spawn: priority 5'),
       (22036, 5, 0, 'manual', 'Hydross tainted spawn: priority 5');

UPDATE ai_playerbot_priority_target
SET priority = 5
WHERE entry IN (22035, 22036) AND priority <> 5;
