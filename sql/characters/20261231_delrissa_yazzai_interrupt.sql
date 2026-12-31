-- Characters only. Requires ai_playerbot_priority_target.ignore_mode.
-- Yazzai only. Preserve priority, source, reason and all existing ignore bits.
INSERT INTO ai_playerbot_priority_target (entry, priority, ignore_mode, source, reason)
VALUES (24561, 0, 32, 'manual', 'Yazzai: skip automatic interrupts')
ON DUPLICATE KEY UPDATE ignore_mode = ignore_mode | 32;
