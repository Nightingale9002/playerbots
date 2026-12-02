-- Target: tbccharacters. Requires ai_playerbot_priority_target.ignore_mode.
-- Olm, Blindeye and Olm's summoned Wild Fel Stalker do not drive automatic flee.
-- Merge only the flee bit; preserve priority, other flags and existing notes.
INSERT INTO ai_playerbot_priority_target (entry,priority,source,reason,ignore_mode)
VALUES
    (18834,0,'manual','Olm the Summoner: ignore automatic flee',16),
    (18836,0,'manual','Blindeye the Seer: ignore automatic flee',16),
    (18847,0,'manual','Wild Fel Stalker: ignore automatic flee',16)
ON DUPLICATE KEY UPDATE ignore_mode=ignore_mode | 16;
