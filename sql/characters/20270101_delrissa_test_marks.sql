-- Characters only. One authorized deployment from the verified 2027-01-01 baseline.
-- Preserve priorities and skip edited masks. No other encounter is changed.
UPDATE ai_playerbot_priority_target SET ignore_mode = 20
WHERE entry IN (24554,24557,24559) AND ignore_mode = 148;

UPDATE ai_playerbot_priority_target SET ignore_mode = 52
WHERE entry = 24561 AND ignore_mode IN (16,48);

INSERT IGNORE INTO ai_playerbot_priority_target (entry,priority,ignore_mode,source,reason) VALUES
(24555,0,4,'manual','Delrissa: randomized threat'),
(24556,0,4,'manual','Delrissa: randomized threat'),
(24558,0,4,'manual','Delrissa: randomized threat'),
(24656,0,32,'manual','Fizzle: reserve interrupts for priority casts');
