-- Characters database; requires ai_playerbot_priority_target.ignore_mode.
-- Restless Skeleton: native Hate to Zero (11838), Immolation (37059), and
-- damage immunity (39811) have Dispel=0. Do not spend offensive dispels here.
-- Missing entry only: preserve every existing cloud priority/ignore setting.
INSERT IGNORE INTO ai_playerbot_priority_target
    (entry, priority, ignore_mode, source, reason)
VALUES (17261, 0, 64, 'nightbane', 'Restless Skeleton: no offensive dispel');
