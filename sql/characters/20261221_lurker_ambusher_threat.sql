-- Characters database. Only missing rows. Keep guardian threat checks.
INSERT IGNORE INTO ai_playerbot_priority_target
    (entry, priority, ignore_mode, source, reason)
VALUES (21865, 0, 4, 'lurker', 'Coilfang Ambusher: ignore threat');
