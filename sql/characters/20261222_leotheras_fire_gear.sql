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
