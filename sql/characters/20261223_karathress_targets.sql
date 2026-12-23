-- Characters. Requires ignore_mode with the Add flag (512).
-- Storage uses 2 for both roles. Passive summons skip threat, flee, area and add checks.
INSERT IGNORE INTO ai_playerbot_priority_target
    (entry, priority, ignore_mode, source, reason)
VALUES
    (22091, 5, 12, 'karathress', 'Spitfire Totem: no pickup, allow unengaged'),
    (22104, 0, 662, 'karathress', 'Cyclone: avoid movement hazard'),
    (22486, 0, 662, 'karathress', 'Greater Earthbind Totem'),
    (22487, 0, 662, 'karathress', 'Greater Poison Cleansing Totem');
