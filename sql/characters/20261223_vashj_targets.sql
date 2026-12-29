-- Characters. Vashj uses assigned sectors instead of raid-wide priority.
-- Keep existing server overrides. Requires the Add bit of ignore_mode.
INSERT IGNORE INTO ai_playerbot_priority_target
    (entry, priority, ignore_mode, source, reason)
VALUES
    (21958, 0, 524, 'vashj', 'Enchanted Elemental: passive runner'),
    (22009, 0, 524, 'vashj', 'Tainted Elemental: immediate assigned damage'),
    (22056, 0, 516, 'vashj', 'Coilfang Strider: ranged kite'),
    (22140, 0, 669, 'vashj', 'Toxic Spore Bat: P3 hunter window'),
    (22207, 0, 662, 'vashj', 'Toxic Spores: ground hazard');
