-- Characters DB. Requires 20261208_ignore_cc.sql (SMALLINT) and a binary
-- supporting ignore Add=512 / masks 0..1023. Local eagle-road validation.
-- Only idle avoidance is suppressed. Native aggro, damage and CC are unchanged.
-- Do not replay on cloud without explicit authorization for these two entries.
INSERT INTO ai_playerbot_priority_target (entry, priority, ignore_mode, source, reason)
VALUES (24159,0,512,'akilzon','Eagle road: do not flee from idle reinforcement'),
       (24225,0,512,'akilzon','Eagle road: do not flee from idle reinforcement')
ON DUPLICATE KEY UPDATE ignore_mode=ignore_mode | 512;
