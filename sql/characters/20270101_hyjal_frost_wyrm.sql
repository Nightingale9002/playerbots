-- Characters. Only insert the missing Frost Wyrm rule. Preserve all existing keys.
INSERT IGNORE INTO ai_playerbot_priority_target
    (entry, priority, ignore_mode, source, reason)
VALUES (17907, 0, 4, 'hyjal', 'Frost Wyrm: do not wait for ground tank threat');
