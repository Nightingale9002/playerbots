-- Target: characters. Requires ai_playerbot_priority_target.ignore_mode.
-- Ignore automatic flee from Zul'jin, including healer melee clearance.
-- Keep kill priority, role/threat flags and existing annotations on replay.
INSERT INTO ai_playerbot_priority_target (entry,priority,source,reason,ignore_mode)
VALUES (23863,0,'manual','Zuljin: ignore automatic flee during charges',16)
ON DUPLICATE KEY UPDATE ignore_mode=ignore_mode | 16;
