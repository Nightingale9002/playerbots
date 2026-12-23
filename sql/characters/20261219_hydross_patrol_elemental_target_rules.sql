-- Target: characters. Requires ai_playerbot_priority_target.ignore_mode with Add (512).
-- Hydross patrols change entry on purification. Preserve custom rows.
-- Threat (4) + Engage (8) + Add (512). This does not grant out-of-combat attacks.
INSERT IGNORE INTO ai_playerbot_priority_target (entry,priority,ignore_mode,source,reason)
VALUES (21253,5,524,'manual','Hydross patrol water elemental'),
       (21260,5,524,'manual','Hydross purified patrol water elemental');

-- Only migrate this script's previous defaults on the local test realm.
UPDATE ai_playerbot_priority_target SET ignore_mode=ignore_mode | 512
WHERE priority=5 AND ignore_mode=12 AND source='manual'
  AND ((entry=21253 AND reason='Hydross patrol water elemental')
    OR (entry=21260 AND reason='Hydross purified patrol water elemental'));
