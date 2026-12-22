-- tbccharacters. Requires the encounter tactics and priority heal aura tables.
-- Retire only the original Leotheras grid preset. Preserve custom settings.
UPDATE ai_playerbot_encounter_tactics SET ranged_boss_distance=0, separation=0
 WHERE map=548 AND boss_entry=21215 AND ranged_boss_distance=22 AND separation=5
 AND prefer_wall=0 AND heal_floor=0 AND opening_cooldowns=0 AND enabled=1;

INSERT IGNORE INTO ai_playerbot_priority_heal_aura (spell_id,enabled,comment)
 VALUES (37641,1,'Leotheras: Whirlwind bleed'),
        (37676,1,'Leotheras: Insidious Whisper');
