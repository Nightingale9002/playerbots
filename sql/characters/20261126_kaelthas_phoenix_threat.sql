-- Target: characters. Requires ai_playerbot_priority_target.ignore_mode.
-- The encounter's phoenix health/phase policy chooses when DPS switches.
-- Do not also wait for a fixed tank threat lead on the native phoenix.
INSERT INTO ai_playerbot_priority_target (entry,priority,ignore_mode,source,reason)
VALUES (24674,3,4,'manual','Kaelthas phoenix: encounter controls focus timing')
ON DUPLICATE KEY UPDATE ignore_mode=4;
