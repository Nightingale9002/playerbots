-- Target: characters. Requires ai_playerbot_priority_target.ignore_mode.
-- Hatchlings are cleared as they arrive; one fresh hatchling must not stall AOE.
-- Preserve the configured priority and every other ignore bit.
INSERT INTO ai_playerbot_priority_target (entry,priority,ignore_mode,source,reason)
VALUES (23598,0,4,'manual','Janalai hatchlings: immediate AOE with tank pickup and protection')
ON DUPLICATE KEY UPDATE ignore_mode=ignore_mode | 4;
