-- tbccharacters. Requires ai_playerbot_fixed_gear and ai_playerbot_fixed_gems.
-- Phase 1 warlock equipment tab 3. Snapshot of manual/20261213_special_tank_loadouts.sql, fire.
INSERT IGNORE INTO ai_playerbot_fixed_gear (phase,`class`,tab,slot,item_entry,item_name) VALUES
(1,9,3,0,29986,'Cowl of the Grand Engineer'),
(1,9,3,1,24092,'Pendant of Frozen Flame'),
(1,9,3,2,30024,'Mantle of the Elven Kings'),
(1,9,3,3,0,''),
(1,9,3,4,30762,'Infernoweave Robe'),
(1,9,3,5,30038,'Belt of Blasting'),
(1,9,3,6,30761,'Infernoweave Leggings'),
(1,9,3,7,30050,'Boots of the Shifting Nightmare'),
(1,9,3,8,33588,'Runed Spell-cuffs'),
(1,9,3,9,30764,'Infernoweave Gloves'),
(1,9,3,10,29172,'Ashyen''s Gift'),
(1,9,3,11,31746,'Phoenix-fire Band'),
(1,9,3,12,28789,'Eye of Magtheridon'),
(1,9,3,13,29132,'Scryer''s Bloodgem'),
(1,9,3,14,28766,'Ruby Drape of the Mysticant'),
(1,9,3,15,30723,'Talon of the Tempest'),
(1,9,3,16,28734,'Jewel of Infinite Possibilities'),
(1,9,3,17,28673,'Tirisfal Wand of Ascendancy'),
(1,9,3,18,0,'');

INSERT IGNORE INTO ai_playerbot_fixed_gems (phase,`class`,tab,slot,item_entry,enchant_1,enchant_2,enchant_3) VALUES
(1,9,3,0,29986,2948,2948,2948),
(1,9,3,5,30038,2948,2948,0),
(1,9,3,15,30723,2948,2948,0);

-- Replace only the complete original 128 set. 311 fire with permanent enchants,
-- 150 spell hit, 508 stamina plus 8 x 12 stamina before enchants.
SET @leo_original = (
 SELECT COUNT(*)=19 AND GROUP_CONCAT(item_entry ORDER BY slot)='29986,24092,30024,0,30762,30038,30761,30050,33588,30764,29172,31746,28789,29132,28766,30723,28734,28673,0'
 AND MIN(slot)=0 AND MAX(slot)=18 FROM ai_playerbot_fixed_gear WHERE phase=1 AND class=9 AND tab=3
) AND (
 SELECT COUNT(*)=3 AND SUM((slot,item_entry,enchant_1,enchant_2,enchant_3) IN
 ((0,29986,2948,2948,2948),(5,30038,2948,2948,0),(15,30723,2948,2948,0)))=3
 FROM ai_playerbot_fixed_gems WHERE phase=1 AND class=9 AND tab=3
);
UPDATE ai_playerbot_fixed_gear SET item_entry=30837, item_name='Flameheart Bracers'
 WHERE @leo_original AND phase=1 AND class=9 AND tab=3 AND slot=8 AND item_entry=33588;
UPDATE ai_playerbot_fixed_gear SET item_entry=31858, item_name='Darkmoon Card: Vengeance'
 WHERE @leo_original AND phase=1 AND class=9 AND tab=3 AND slot=12 AND item_entry=28789;
UPDATE ai_playerbot_fixed_gear SET item_entry=34473, item_name='Commendation of Kael''thas'
 WHERE @leo_original AND phase=1 AND class=9 AND tab=3 AND slot=13 AND item_entry=29132;
UPDATE ai_playerbot_fixed_gear SET item_entry=34792, item_name='Cloak of the Betrayed'
 WHERE @leo_original AND phase=1 AND class=9 AND tab=3 AND slot=14 AND item_entry=28766;
UPDATE ai_playerbot_fixed_gems SET enchant_1=2731, enchant_2=2731, enchant_3=IF(slot=0,2731,0)
 WHERE @leo_original AND phase=1 AND class=9 AND tab=3 AND slot IN (0,5,15);
INSERT IGNORE INTO ai_playerbot_fixed_gems (phase,class,tab,slot,item_entry,enchant_1,enchant_2,enchant_3)
 SELECT 1,9,3,14,34792,2731,0,0 WHERE @leo_original;
