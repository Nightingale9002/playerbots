-- Target: characters. Requires ai_playerbot_priority_target.ignore_mode.
-- Hydross's patrol water elemental can change entry during purification.
-- Ignore 12 combines threat (4) and unengaged target permission (8).
INSERT INTO ai_playerbot_priority_target (entry,priority,ignore_mode,source,reason)
VALUES (21253,5,12,'manual','Hydross patrol water elemental'),
       (21260,5,12,'manual','Hydross purified patrol water elemental')
ON DUPLICATE KEY UPDATE priority=5,ignore_mode=12;
