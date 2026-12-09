-- Authorized incremental ignore_mode merge onto the cloud character database.
-- 2026-12-09 18:2x: owner chose the incremental (OR-only) variant; existing
-- cloud bits are never cleared and existing rows are never overwritten wholesale.
-- Target: cloud `tbccharacters` (39.96.90.39). Idempotent: every statement is
-- a no-op on re-run. Applied and read back the same day; 281 rows total, the
-- other 275 rows verified field-by-field unchanged.
-- Result: 24159 16->528, 17261 64->320, 24664/24761 0->4, 24225 and 190014 inserted.
UPDATE ai_playerbot_priority_target SET ignore_mode = ignore_mode | 512
 WHERE entry = 24159 AND (ignore_mode & 512) = 0;
UPDATE ai_playerbot_priority_target SET ignore_mode = ignore_mode | 256
 WHERE entry = 17261 AND (ignore_mode & 256) = 0;
UPDATE ai_playerbot_priority_target SET ignore_mode = ignore_mode | 4
 WHERE entry IN (24664, 24761) AND (ignore_mode & 4) = 0;
INSERT IGNORE INTO ai_playerbot_priority_target
    (entry, priority, source, reason, ignore_mode, attack_unengaged)
VALUES
    (24225, 0, 'akilzon', 'Eagle road: do not flee from idle reinforcement', 512, 0),
    (190014, 0, 'gm', 'GM .bot ignore', 4, 0);
