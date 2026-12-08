-- Target: characters. Apply 20261208_ignore_cc.sql first.
-- 2026-12-08: the owner explicitly requested priority 5 and ignore cc for 17261.
-- Only this entry is authorized. Existing ignore bits and metadata stay intact.
-- Missing entry: also retain the established no-offensive-dispel default (64).
INSERT INTO ai_playerbot_priority_target
    (entry, priority, ignore_mode, source, reason)
VALUES (17261, 5, 320, 'nightbane', 'Restless Skeleton: burn, no offensive dispel or CC')
ON DUPLICATE KEY UPDATE priority=5, ignore_mode=ignore_mode | 256;
