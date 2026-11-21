-- Characters DB. Requires the priority ignore column and creature threat rule table.
SET SESSION innodb_lock_wait_timeout = 3;
START TRANSACTION;

UPDATE ai_playerbot_priority_target
SET ignore_mode = 1
WHERE entry IN (17096, 19781, 19782, 19783) AND ignore_mode = 0;

UPDATE ai_playerbot_threat_rule
SET tank_rank = 0
WHERE map = 532 AND entry = 15691 AND tank_rank = 2;

COMMIT;
