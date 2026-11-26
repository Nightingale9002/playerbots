-- Target: characters. Requires ai_playerbot_priority_target.ignore_mode.
-- Fiendish Imps are cleared by DPS AoE while tanks stay on Illhoof.
-- Ignore 5 = tank exclusion (1) + threat exemption (4). Keep the boss threat gate.
INSERT INTO ai_playerbot_priority_target (entry,priority,ignore_mode,source,reason)
VALUES (17267,0,5,'manual','Illhoof imps: DPS AoE, tank ignore, no threat wait')
ON DUPLICATE KEY UPDATE ignore_mode=5;
