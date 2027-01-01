-- Characters. Only add the missing Skeleton Mage. Never replace existing target rules.
INSERT IGNORE INTO ai_playerbot_priority_target
    (entry, priority, ignore_mode, source, reason)
VALUES (17903, 0, 4, 'hyjal', 'Skeleton Mage: ignore threat for direct and area damage');
