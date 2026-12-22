-- tbccharacters. Requires the encounter tactics and priority heal aura tables.
-- Maintain ranged spacing before Whirlwind. Its bleed lasts another 15 seconds.
INSERT IGNORE INTO ai_playerbot_encounter_tactics
 (map,boss_entry,ranged_boss_distance,separation,prefer_wall,heal_floor,opening_cooldowns,enabled)
 VALUES (548,21215,22,5,0,0,0,1);

INSERT IGNORE INTO ai_playerbot_priority_heal_aura (spell_id,enabled,comment)
 VALUES (37641,1,'Leotheras: Whirlwind bleed'),
        (37676,1,'Leotheras: Insidious Whisper');
