-- Level-70 fixed bot gear in the character database.
-- The server reads this table every 60 seconds on demand.
-- Existing rows are preserved except for the documented item replacements below.
--
-- Key: (phase, class, tab, slot)
--   phase  0 = pre-raid (5-man + Karazhan/Gruul/Magtheridon), 1 = SSC/TK/ZA,
--          2 = Hyjal/BT, 3 = Sunwell. Same phases as
--          AiPlayerbot.GearProgressionSystem.InstancePhases.
--   class  chr_classes id (1 warrior, 2 paladin, 3 hunter, 4 rogue, 5 priest, 7 shaman,
--          8 mage, 9 warlock, 11 druid).
--   tab    talent tab; tab 3 is a gear role override: druid feral TANK or mage TANK.
--          Mage tank phase0 rows live in ai_playerbot_fixed_gear_mage_tank.sql.
--   slot   EQUIPMENT_SLOT_* order: 0 head, 1 neck, 2 shoulder, 3 shirt, 4 chest, 5 waist,
--          6 legs, 7 feet, 8 wrists, 9 hands, 10 finger1, 11 finger2, 12 trinket1,
--          13 trinket2, 14 back, 15 mainhand, 16 offhand, 17 ranged, 18 tabard.
--   item_entry  0 = intentionally empty slot (offhand of a two-hander, shirt, tabard).
--
-- Invalid or incomplete loadouts are rejected. Equip transactions retain the
-- bot's current gear when no valid loadout is available.
--
CREATE TABLE IF NOT EXISTS `ai_playerbot_fixed_gear` (
  `phase` tinyint unsigned NOT NULL COMMENT '0=pre-raid 1=SSC/TK/ZA 2=Hyjal/BT 3=Sunwell',
  `class` tinyint unsigned NOT NULL COMMENT 'chr_classes id',
  `tab` tinyint unsigned NOT NULL COMMENT 'talent tab, 3 = druid/mage TANK gear role',
  `slot` tinyint unsigned NOT NULL COMMENT 'EQUIPMENT_SLOT_* (0..18)',
  `item_entry` int unsigned NOT NULL DEFAULT 0 COMMENT '0 = leave the slot empty',
  `item_name` varchar(255) NOT NULL DEFAULT '' COMMENT 'informational only, the code ignores it',
  PRIMARY KEY (`phase`,`class`,`tab`,`slot`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8;

-- phase 0 (pre-raid 5man/Kara) / class 1 (warrior) / tab 0 -- arms baseGS=2369
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(0,1,0,0,23521,'Ragesteel Helm'),
(0,1,0,1,29381,'Choker of Vile Intent'),
(0,1,0,2,30705,'Spaulders of Slaughter'),
(0,1,0,3,0,''),
(0,1,0,4,31320,'Chestguard of Exile'),
(0,1,0,5,28375,'Rubium War-Girdle'),
(0,1,0,6,31298,'Legguards of the Shattered Hand'),
(0,1,0,7,28608,'Ironstriders of Urgency'),
(0,1,0,8,23537,'Black Felsteel Bracers'),
(0,1,0,9,23520,'Ragesteel Gloves'),
(0,1,0,10,31920,'Shaffar''s Band of Brutality'),
(0,1,0,11,28730,'Mithril Band of the Unscarred'),
(0,1,0,12,29383,'Bloodlust Brooch'),
(0,1,0,13,38287,'Empty Mug of Direbrew'),
(0,1,0,14,28672,'Drape of the Dark Reavers'),
(0,1,0,15,30009,'The Burning Crusader'),
(0,1,0,16,0,''),
(0,1,0,17,28397,'Emberhawk Crossbow'),
(0,1,0,18,0,'');

-- phase 0 (pre-raid 5man/Kara) / class 1 (warrior) / tab 1 -- fury baseGS=2408
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(0,1,1,0,23521,'Ragesteel Helm'),
(0,1,1,1,29381,'Choker of Vile Intent'),
(0,1,1,2,30705,'Spaulders of Slaughter'),
(0,1,1,3,0,''),
(0,1,1,4,31320,'Chestguard of Exile'),
(0,1,1,5,28375,'Rubium War-Girdle'),
(0,1,1,6,31298,'Legguards of the Shattered Hand'),
(0,1,1,7,28608,'Ironstriders of Urgency'),
(0,1,1,8,23537,'Black Felsteel Bracers'),
(0,1,1,9,23520,'Ragesteel Gloves'),
(0,1,1,10,31920,'Shaffar''s Band of Brutality'),
(0,1,1,11,28730,'Mithril Band of the Unscarred'),
(0,1,1,12,29383,'Bloodlust Brooch'),
(0,1,1,13,38287,'Empty Mug of Direbrew'),
(0,1,1,14,28672,'Drape of the Dark Reavers'),
(0,1,1,15,31492,'Claw of the Netherwing Flight'),
(0,1,1,16,28657,'Fool''s Bane'),
(0,1,1,17,28397,'Emberhawk Crossbow'),
(0,1,1,18,0,'');

-- phase 0 (pre-raid 5man/Kara) / class 1 (warrior) / tab 2 -- prot baseGS=2520
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(0,1,2,0,32083,'Faceguard of Determination'),
(0,1,2,1,28516,'Barbed Choker of Discipline'),
(0,1,2,2,32073,'Spaulders of Dementia'),
(0,1,2,3,0,''),
(0,1,2,4,28597,'Panzar''Thar Breastplate'),
(0,1,2,5,31460,'Sha''tari Vindicator''s Waistguard'),
(0,1,2,6,28175,'Mag''hari Warlord''s Legplates'),
(0,1,2,7,30641,'Boots of Elusion'),
(0,1,2,8,28502,'Vambraces of Courage'),
(0,1,2,9,28518,'Iron Gauntlets of the Maiden'),
(0,1,2,10,31319,'Band of Impenetrable Defenses'),
(0,1,2,11,27822,'Crystal Band of Valor'),
(0,1,2,12,34473,'Commendation of Kael''thas'),
(0,1,2,13,29387,'Gnomeregan Auto-Blocker 600'),
(0,1,2,14,27804,'Devilshark Cape'),
(0,1,2,15,28749,'King''s Defender'),
(0,1,2,16,28606,'Shield of Impenetrable Darkness'),
(0,1,2,17,23748,'Ornate Khorium Rifle'),
(0,1,2,18,0,'');

-- phase 0 (pre-raid 5man/Kara) / class 2 (paladin) / tab 0 -- hpal baseGS=2566
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(0,2,0,0,27790,'Mask of Penance'),
(0,2,0,1,28609,'Emberspur Talisman'),
(0,2,0,2,28666,'Pauldrons of the Justice-Seeker'),
(0,2,0,3,0,''),
(0,2,0,4,28662,'Breastplate of the Lightbinder'),
(0,2,0,5,28733,'Girdle of Truth'),
(0,2,0,6,28748,'Legplates of the Innocent'),
(0,2,0,7,28569,'Boots of Valiance'),
(0,2,0,8,23539,'Blessed Bracers'),
(0,2,0,9,28505,'Gauntlets of Renewed Hope'),
(0,2,0,10,31923,'Band of the Crystalline Void'),
(0,2,0,11,29373,'Band of Halos'),
(0,2,0,12,29376,'Essence of the Martyr'),
(0,2,0,13,38288,'Direbrew Hops'),
(0,2,0,14,28582,'Red Riding Hood''s Cloak'),
(0,2,0,15,28522,'Shard of the Virtuous'),
(0,2,0,16,28754,'Triptych Shield of the Ancients'),
(0,2,0,17,23201,'Libram of Divinity'),
(0,2,0,18,0,'');

-- phase 0 (pre-raid 5man/Kara) / class 2 (paladin) / tab 1 -- protpal baseGS=2457
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(0,2,1,0,32083,'Faceguard of Determination'),
(0,2,1,1,28516,'Barbed Choker of Discipline'),
(0,2,1,2,27739,'Spaulders of the Righteous'),
(0,2,1,3,0,''),
(0,2,1,4,28597,'Panzar''Thar Breastplate'),
(0,2,1,5,31460,'Sha''tari Vindicator''s Waistguard'),
(0,2,1,6,23518,'Felsteel Leggings'),
(0,2,1,7,30641,'Boots of Elusion'),
(0,2,1,8,23538,'Bracers of the Green Fortress'),
(0,2,1,9,28518,'Iron Gauntlets of the Maiden'),
(0,2,1,10,29323,'Andormu''s Tear'),
(0,2,1,11,31319,'Band of Impenetrable Defenses'),
(0,2,1,12,27529,'Figurine of the Colossus'),
(0,2,1,13,24125,'Figurine - Dawnstone Crab'),
(0,2,1,14,27550,'Ironscale War Cloak'),
(0,2,1,15,32660,'Crystalforged Sword'),
(0,2,1,16,28606,'Shield of Impenetrable Darkness'),
(0,2,1,17,29388,'Libram of Repentance'),
(0,2,1,18,0,'');

-- phase 0 (pre-raid 5man/Kara) / class 2 (paladin) / tab 2 -- ret baseGS=2362
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(0,2,2,0,23521,'Ragesteel Helm'),
(0,2,2,1,29381,'Choker of Vile Intent'),
(0,2,2,2,33173,'Ragesteel Shoulders'),
(0,2,2,3,0,''),
(0,2,2,4,31548,'Blackened Chestplate'),
(0,2,2,5,30962,'Borak''s Belt of Bravery'),
(0,2,2,6,31298,'Legguards of the Shattered Hand'),
(0,2,2,7,31276,'Boots of Zealotry'),
(0,2,2,8,23537,'Black Felsteel Bracers'),
(0,2,2,9,23520,'Ragesteel Gloves'),
(0,2,2,10,31920,'Shaffar''s Band of Brutality'),
(0,2,2,11,28649,'Garona''s Signet Ring'),
(0,2,2,12,34472,'Shard of Contempt'),
(0,2,2,13,29383,'Bloodlust Brooch'),
(0,2,2,14,28672,'Drape of the Dark Reavers'),
(0,2,2,15,23541,'Khorium Champion'),
(0,2,2,16,0,''),
(0,2,2,17,27484,'Libram of Avengement'),
(0,2,2,18,0,'');

-- phase 0 (pre-raid 5man/Kara) / class 3 (hunter) / tab 0 -- bm baseGS=2463
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(0,3,0,0,28275,'Beast Lord Helm'),
(0,3,0,1,29381,'Choker of Vile Intent'),
(0,3,0,2,28344,'Wyrmfury Pauldrons'),
(0,3,0,3,0,''),
(0,3,0,4,28228,'Beast Lord Cuirass'),
(0,3,0,5,25789,'Rune-Engraved Belt'),
(0,3,0,6,27874,'Beast Lord Leggings'),
(0,3,0,7,28746,'Fiend Slayer Boots'),
(0,3,0,8,28454,'Stalker''s War Bands'),
(0,3,0,9,27474,'Beast Lord Handguards'),
(0,3,0,10,28649,'Garona''s Signet Ring'),
(0,3,0,11,32942,'Ring of the Overseer'),
(0,3,0,12,29383,'Bloodlust Brooch'),
(0,3,0,13,38287,'Empty Mug of Direbrew'),
(0,3,0,14,28672,'Drape of the Dark Reavers'),
(0,3,0,15,27903,'Sonic Spear'),
(0,3,0,16,0,''),
(0,3,0,17,28504,'Steelhawk Crossbow'),
(0,3,0,18,0,'');

-- phase 0 (pre-raid 5man/Kara) / class 3 (hunter) / tab 1 -- marks baseGS=2479
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(0,3,1,0,28671,'Steelspine Faceguard'),
(0,3,1,1,29381,'Choker of Vile Intent'),
(0,3,1,2,28344,'Wyrmfury Pauldrons'),
(0,3,1,3,0,''),
(0,3,1,4,31286,'Breastplate of Rapid Striking'),
(0,3,1,5,25789,'Rune-Engraved Belt'),
(0,3,1,6,28173,'Mag''hari Huntsman''s Leggings'),
(0,3,1,7,28746,'Fiend Slayer Boots'),
(0,3,1,8,28454,'Stalker''s War Bands'),
(0,3,1,9,32076,'Handguards of the Steady'),
(0,3,1,10,28649,'Garona''s Signet Ring'),
(0,3,1,11,32942,'Ring of the Overseer'),
(0,3,1,12,29383,'Bloodlust Brooch'),
(0,3,1,13,38287,'Empty Mug of Direbrew'),
(0,3,1,14,28672,'Drape of the Dark Reavers'),
(0,3,1,15,27903,'Sonic Spear'),
(0,3,1,16,0,''),
(0,3,1,17,28504,'Steelhawk Crossbow'),
(0,3,1,18,0,'');

-- phase 0 (pre-raid 5man/Kara) / class 3 (hunter) / tab 2 -- surv baseGS=2479
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(0,3,2,0,28671,'Steelspine Faceguard'),
(0,3,2,1,29381,'Choker of Vile Intent'),
(0,3,2,2,28344,'Wyrmfury Pauldrons'),
(0,3,2,3,0,''),
(0,3,2,4,31286,'Breastplate of Rapid Striking'),
(0,3,2,5,25789,'Rune-Engraved Belt'),
(0,3,2,6,28173,'Mag''hari Huntsman''s Leggings'),
(0,3,2,7,28746,'Fiend Slayer Boots'),
(0,3,2,8,28454,'Stalker''s War Bands'),
(0,3,2,9,32076,'Handguards of the Steady'),
(0,3,2,10,28649,'Garona''s Signet Ring'),
(0,3,2,11,32942,'Ring of the Overseer'),
(0,3,2,12,29383,'Bloodlust Brooch'),
(0,3,2,13,38287,'Empty Mug of Direbrew'),
(0,3,2,14,28672,'Drape of the Dark Reavers'),
(0,3,2,15,27903,'Sonic Spear'),
(0,3,2,16,0,''),
(0,3,2,17,28504,'Steelhawk Crossbow'),
(0,3,2,18,0,'');

-- phase 0 (pre-raid 5man/Kara) / class 4 (rogue) / tab 0 -- assassination baseGS=2495
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(0,4,0,0,28732,'Cowl of Defiance'),
(0,4,0,1,29381,'Choker of Vile Intent'),
(0,4,0,2,25790,'Expedition Scout''s Epaulets'),
(0,4,0,3,0,''),
(0,4,0,4,28601,'Chestguard of the Conniver'),
(0,4,0,5,29247,'Girdle of the Deathdealer'),
(0,4,0,6,28741,'Skulker''s Greaves'),
(0,4,0,7,31288,'The Master''s Treads'),
(0,4,0,8,29246,'Nightfall Wristguards'),
(0,4,0,9,30644,'Grips of Deftness'),
(0,4,0,10,28649,'Garona''s Signet Ring'),
(0,4,0,11,32942,'Ring of the Overseer'),
(0,4,0,12,29383,'Bloodlust Brooch'),
(0,4,0,13,38287,'Empty Mug of Direbrew'),
(0,4,0,14,28672,'Drape of the Dark Reavers'),
(0,4,0,15,31492,'Claw of the Netherwing Flight'),
(0,4,0,16,30013,'Twin-Bladed Ripper'),
(0,4,0,17,34603,'Distracting Blades'),
(0,4,0,18,0,'');

-- phase 0 (pre-raid 5man/Kara) / class 4 (rogue) / tab 1 -- combat baseGS=2517
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(0,4,1,0,28732,'Cowl of Defiance'),
(0,4,1,1,29381,'Choker of Vile Intent'),
(0,4,1,2,25790,'Expedition Scout''s Epaulets'),
(0,4,1,3,0,''),
(0,4,1,4,28601,'Chestguard of the Conniver'),
(0,4,1,5,29247,'Girdle of the Deathdealer'),
(0,4,1,6,28741,'Skulker''s Greaves'),
(0,4,1,7,31288,'The Master''s Treads'),
(0,4,1,8,29246,'Nightfall Wristguards'),
(0,4,1,9,30644,'Grips of Deftness'),
(0,4,1,10,28649,'Garona''s Signet Ring'),
(0,4,1,11,32942,'Ring of the Overseer'),
(0,4,1,12,29383,'Bloodlust Brooch'),
(0,4,1,13,38287,'Empty Mug of Direbrew'),
(0,4,1,14,28672,'Drape of the Dark Reavers'),
(0,4,1,15,28189,'Latro''s Shifting Sword'),
(0,4,1,16,28189,'Latro''s Shifting Sword'),
(0,4,1,17,34603,'Distracting Blades'),
(0,4,1,18,0,'');

-- phase 0 (pre-raid 5man/Kara) / class 4 (rogue) / tab 2 -- subtlety baseGS=2495
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(0,4,2,0,28732,'Cowl of Defiance'),
(0,4,2,1,29381,'Choker of Vile Intent'),
(0,4,2,2,25790,'Expedition Scout''s Epaulets'),
(0,4,2,3,0,''),
(0,4,2,4,28601,'Chestguard of the Conniver'),
(0,4,2,5,29247,'Girdle of the Deathdealer'),
(0,4,2,6,28741,'Skulker''s Greaves'),
(0,4,2,7,31288,'The Master''s Treads'),
(0,4,2,8,29246,'Nightfall Wristguards'),
(0,4,2,9,30644,'Grips of Deftness'),
(0,4,2,10,28649,'Garona''s Signet Ring'),
(0,4,2,11,32942,'Ring of the Overseer'),
(0,4,2,12,29383,'Bloodlust Brooch'),
(0,4,2,13,38287,'Empty Mug of Direbrew'),
(0,4,2,14,28672,'Drape of the Dark Reavers'),
(0,4,2,15,31492,'Claw of the Netherwing Flight'),
(0,4,2,16,30013,'Twin-Bladed Ripper'),
(0,4,2,17,34603,'Distracting Blades'),
(0,4,2,18,0,'');

-- phase 0 (pre-raid 5man/Kara) / class 5 (priest) / tab 0 -- discipline baseGS=2559
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(0,5,0,0,28756,'Headdress of the High Potentate'),
(0,5,0,1,28731,'Shining Chain of the Afterworld'),
(0,5,0,2,28612,'Pauldrons of the Solace-Giver'),
(0,5,0,3,0,''),
(0,5,0,4,27506,'Robe of Effervescent Light'),
(0,5,0,5,28652,'Cincture of Will'),
(0,5,0,6,31343,'Kamaei''s Cerulean Skirt'),
(0,5,0,7,28663,'Boots of the Incorrupt'),
(0,5,0,8,28511,'Bands of Indwelling'),
(0,5,0,9,27536,'Hallowed Handwraps'),
(0,5,0,10,28661,'Mender''s Heart-Ring'),
(0,5,0,11,29289,'Violet Signet'),
(0,5,0,12,29376,'Essence of the Martyr'),
(0,5,0,13,38288,'Direbrew Hops'),
(0,5,0,14,34702,'Cloak of Swift Mending'),
(0,5,0,15,28604,'Nightstaff of the Everliving'),
(0,5,0,16,0,''),
(0,5,0,17,28588,'Blue Diamond Witchwand'),
(0,5,0,18,0,'');

-- phase 0 (pre-raid 5man/Kara) / class 5 (priest) / tab 1 -- holy baseGS=2559
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(0,5,1,0,28756,'Headdress of the High Potentate'),
(0,5,1,1,28731,'Shining Chain of the Afterworld'),
(0,5,1,2,28612,'Pauldrons of the Solace-Giver'),
(0,5,1,3,0,''),
(0,5,1,4,27506,'Robe of Effervescent Light'),
(0,5,1,5,28652,'Cincture of Will'),
(0,5,1,6,31343,'Kamaei''s Cerulean Skirt'),
(0,5,1,7,28663,'Boots of the Incorrupt'),
(0,5,1,8,28511,'Bands of Indwelling'),
(0,5,1,9,27536,'Hallowed Handwraps'),
(0,5,1,10,28661,'Mender''s Heart-Ring'),
(0,5,1,11,29289,'Violet Signet'),
(0,5,1,12,29376,'Essence of the Martyr'),
(0,5,1,13,38288,'Direbrew Hops'),
(0,5,1,14,34702,'Cloak of Swift Mending'),
(0,5,1,15,28604,'Nightstaff of the Everliving'),
(0,5,1,16,0,''),
(0,5,1,17,28588,'Blue Diamond Witchwand'),
(0,5,1,18,0,'');

-- phase 0 (pre-raid 5man/Kara) / class 5 (priest) / tab 2 -- shadow baseGS=2497
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(0,5,2,0,28744,'Uni-Mind Headdress'),
(0,5,2,1,30666,'Ritssyn''s Lost Pendant'),
(0,5,2,2,30925,'Spaulders of the Torn-heart'),
(0,5,2,3,0,''),
(0,5,2,4,31340,'Will of Edward the Odd'),
(0,5,2,5,28654,'Malefic Girdle'),
(0,5,2,6,28594,'Trial-Fire Trousers'),
(0,5,2,7,27848,'Embroidered Spellpyre Boots'),
(0,5,2,8,34697,'Bindings of Raging Fire'),
(0,5,2,9,27889,'Jaedenfire Gloves of Annihilation'),
(0,5,2,10,34704,'Band of Arcane Alacrity'),
(0,5,2,11,29352,'Cobalt Band of Tyrigosa'),
(0,5,2,12,29370,'Icon of the Silver Crescent'),
(0,5,2,13,38290,'Dark Iron Smoking Pipe'),
(0,5,2,14,28570,'Shadow-Cloak of Dalaran'),
(0,5,2,15,34604,'Jaded Crystal Dagger'),
(0,5,2,16,29272,'Orb of the Soul-Eater'),
(0,5,2,17,29350,'The Black Stalk'),
(0,5,2,18,0,'');

-- phase 0 (pre-raid 5man/Kara) / class 7 (shaman) / tab 0 -- elemental baseGS=2454
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(0,7,0,0,28583,'Big Bad Wolf''s Head'),
(0,7,0,1,28530,'Brooch of Unquenchable Fury'),
(0,7,0,2,32078,'Pauldrons of Wild Magic'),
(0,7,0,3,0,''),
(0,7,0,4,28391,'Worldfire Chestguard'),
(0,7,0,5,27743,'Girdle of Living Flame'),
(0,7,0,6,30541,'Stormsong Kilt'),
(0,7,0,7,27845,'Magma Plume Boots'),
(0,7,0,8,27522,'World''s End Bracers'),
(0,7,0,9,31280,'Thundercaller''s Gauntlets'),
(0,7,0,10,28227,'Sparking Arcanite Ring'),
(0,7,0,11,28753,'Ring of Recurrence'),
(0,7,0,12,28223,'Arcanist''s Stone'),
(0,7,0,13,29370,'Icon of the Silver Crescent'),
(0,7,0,14,34792,'Cloak of the Betrayed'),
(0,7,0,15,34604,'Jaded Crystal Dagger'),
(0,7,0,16,29268,'Mazthoril Honor Shield'),
(0,7,0,17,28248,'Totem of the Void'),
(0,7,0,18,0,'');

-- phase 0 (pre-raid 5man/Kara) / class 7 (shaman) / tab 1 -- enhance baseGS=2398
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(0,7,1,0,27888,'Dream-Wing Helm'),
(0,7,1,1,29381,'Choker of Vile Intent'),
(0,7,1,2,28344,'Wyrmfury Pauldrons'),
(0,7,1,3,0,''),
(0,7,1,4,34799,'Hauberk of the War Bringer'),
(0,7,1,5,25789,'Rune-Engraved Belt'),
(0,7,1,6,28173,'Mag''hari Huntsman''s Leggings'),
(0,7,1,7,28746,'Fiend Slayer Boots'),
(0,7,1,8,28454,'Stalker''s War Bands'),
(0,7,1,9,29509,'Windstrike Gloves'),
(0,7,1,10,31920,'Shaffar''s Band of Brutality'),
(0,7,1,11,32942,'Ring of the Overseer'),
(0,7,1,12,34472,'Shard of Contempt'),
(0,7,1,13,29383,'Bloodlust Brooch'),
(0,7,1,14,28672,'Drape of the Dark Reavers'),
(0,7,1,15,27490,'Firebrand Battleaxe'),
(0,7,1,16,27490,'Firebrand Battleaxe'),
(0,7,1,17,27815,'Totem of the Astral Winds'),
(0,7,1,18,0,'');

-- phase 0 (pre-raid 5man/Kara) / class 7 (shaman) / tab 2 -- rsham baseGS=2562
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(0,7,2,0,29508,'Living Dragonscale Helm'),
(0,7,2,1,28609,'Emberspur Talisman'),
(0,7,2,2,28631,'Dragon-Quake Shoulderguards'),
(0,7,2,3,0,''),
(0,7,2,4,28735,'Earthblood Chestguard'),
(0,7,2,5,28567,'Belt of Gale Force'),
(0,7,2,6,28751,'Heart-Flame Leggings'),
(0,7,2,7,27549,'Wavefury Boots'),
(0,7,2,8,28503,'Whirlwind Bracers'),
(0,7,2,9,34791,'Gauntlets of the Tranquil Waves'),
(0,7,2,10,34625,'Kharmaa''s Ring of Fate'),
(0,7,2,11,32535,'Gift of the Talonpriests'),
(0,7,2,12,29376,'Essence of the Martyr'),
(0,7,2,13,38288,'Direbrew Hops'),
(0,7,2,14,34702,'Cloak of Swift Mending'),
(0,7,2,15,28522,'Shard of the Virtuous'),
(0,7,2,16,28754,'Triptych Shield of the Ancients'),
(0,7,2,17,28523,'Totem of Healing Rains'),
(0,7,2,18,0,'');

-- phase 0 (pre-raid 5man/Kara) / class 8 (mage) / tab 0 -- arcane baseGS=2484
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(0,8,0,0,28744,'Uni-Mind Headdress'),
(0,8,0,1,27758,'Hydra-fang Necklace'),
(0,8,0,2,27994,'Mantle of Three Terrors'),
(0,8,0,3,0,''),
(0,8,0,4,31297,'Robe of the Crimson Order'),
(0,8,0,5,28654,'Malefic Girdle'),
(0,8,0,6,24262,'Spellstrike Pants'),
(0,8,0,7,28585,'Ruby Slippers'),
(0,8,0,8,27462,'Crimson Bracers of Gloom'),
(0,8,0,9,27537,'Gloves of Oblivion'),
(0,8,0,10,28227,'Sparking Arcanite Ring'),
(0,8,0,11,28753,'Ring of Recurrence'),
(0,8,0,12,28223,'Arcanist''s Stone'),
(0,8,0,13,29370,'Icon of the Silver Crescent'),
(0,8,0,14,34792,'Cloak of the Betrayed'),
(0,8,0,15,28633,'Staff of Infinite Mysteries'),
(0,8,0,16,0,''),
(0,8,0,17,28673,'Tirisfal Wand of Ascendancy'),
(0,8,0,18,0,'');

-- phase 0 (pre-raid 5man/Kara) / class 8 (mage) / tab 1 -- fire baseGS=2515
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(0,8,1,0,28744,'Uni-Mind Headdress'),
(0,8,1,1,28530,'Brooch of Unquenchable Fury'),
(0,8,1,2,27994,'Mantle of Three Terrors'),
(0,8,1,3,0,''),
(0,8,1,4,31297,'Robe of the Crimson Order'),
(0,8,1,5,30673,'Inferno Waist Cord'),
(0,8,1,6,24262,'Spellstrike Pants'),
(0,8,1,7,28585,'Ruby Slippers'),
(0,8,1,8,27462,'Crimson Bracers of Gloom'),
(0,8,1,9,34808,'Gloves of Arcane Acuity'),
(0,8,1,10,28227,'Sparking Arcanite Ring'),
(0,8,1,11,28753,'Ring of Recurrence'),
(0,8,1,12,28223,'Arcanist''s Stone'),
(0,8,1,13,29370,'Icon of the Silver Crescent'),
(0,8,1,14,34792,'Cloak of the Betrayed'),
(0,8,1,15,28633,'Staff of Infinite Mysteries'),
(0,8,1,16,0,''),
(0,8,1,17,28673,'Tirisfal Wand of Ascendancy'),
(0,8,1,18,0,'');

-- phase 0 (pre-raid 5man/Kara) / class 8 (mage) / tab 2 -- frost baseGS=2563
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(0,8,2,0,28744,'Uni-Mind Headdress'),
(0,8,2,1,28530,'Brooch of Unquenchable Fury'),
(0,8,2,2,34607,'Fel-tinged Mantle'),
(0,8,2,3,0,''),
(0,8,2,4,31297,'Robe of the Crimson Order'),
(0,8,2,5,29241,'Belt of Depravity'),
(0,8,2,6,24262,'Spellstrike Pants'),
(0,8,2,7,28585,'Ruby Slippers'),
(0,8,2,8,27462,'Crimson Bracers of Gloom'),
(0,8,2,9,30668,'Grasp of the Dead'),
(0,8,2,10,28753,'Ring of Recurrence'),
(0,8,2,11,32779,'Band of Frigid Elements'),
(0,8,2,12,29370,'Icon of the Silver Crescent'),
(0,8,2,13,38290,'Dark Iron Smoking Pipe'),
(0,8,2,14,29369,'Shawl of Shifting Probabilities'),
(0,8,2,15,28633,'Staff of Infinite Mysteries'),
(0,8,2,16,0,''),
(0,8,2,17,28673,'Tirisfal Wand of Ascendancy'),
(0,8,2,18,0,'');

-- phase 0 (pre-raid 5man/Kara) / class 9 (warlock) / tab 0 -- affliction baseGS=2491
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(0,9,0,0,28744,'Uni-Mind Headdress'),
(0,9,0,1,28530,'Brooch of Unquenchable Fury'),
(0,9,0,2,30925,'Spaulders of the Torn-heart'),
(0,9,0,3,0,''),
(0,9,0,4,31297,'Robe of the Crimson Order'),
(0,9,0,5,28654,'Malefic Girdle'),
(0,9,0,6,24262,'Spellstrike Pants'),
(0,9,0,7,28585,'Ruby Slippers'),
(0,9,0,8,27462,'Crimson Bracers of Gloom'),
(0,9,0,9,34808,'Gloves of Arcane Acuity'),
(0,9,0,10,28227,'Sparking Arcanite Ring'),
(0,9,0,11,28753,'Ring of Recurrence'),
(0,9,0,12,29370,'Icon of the Silver Crescent'),
(0,9,0,13,38290,'Dark Iron Smoking Pipe'),
(0,9,0,14,34792,'Cloak of the Betrayed'),
(0,9,0,15,28633,'Staff of Infinite Mysteries'),
(0,9,0,16,0,''),
(0,9,0,17,28673,'Tirisfal Wand of Ascendancy'),
(0,9,0,18,0,'');

-- phase 0 (pre-raid 5man/Kara) / class 9 (warlock) / tab 1 -- demonology baseGS=2485
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(0,9,1,0,28744,'Uni-Mind Headdress'),
(0,9,1,1,28530,'Brooch of Unquenchable Fury'),
(0,9,1,2,27994,'Mantle of Three Terrors'),
(0,9,1,3,0,''),
(0,9,1,4,31297,'Robe of the Crimson Order'),
(0,9,1,5,28654,'Malefic Girdle'),
(0,9,1,6,24262,'Spellstrike Pants'),
(0,9,1,7,28585,'Ruby Slippers'),
(0,9,1,8,27462,'Crimson Bracers of Gloom'),
(0,9,1,9,34808,'Gloves of Arcane Acuity'),
(0,9,1,10,28227,'Sparking Arcanite Ring'),
(0,9,1,11,28753,'Ring of Recurrence'),
(0,9,1,12,28223,'Arcanist''s Stone'),
(0,9,1,13,29370,'Icon of the Silver Crescent'),
(0,9,1,14,34792,'Cloak of the Betrayed'),
(0,9,1,15,28633,'Staff of Infinite Mysteries'),
(0,9,1,16,0,''),
(0,9,1,17,28673,'Tirisfal Wand of Ascendancy'),
(0,9,1,18,0,'');

-- phase 0 (pre-raid 5man/Kara) / class 9 (warlock) / tab 2 -- destro baseGS=2468
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(0,9,2,0,28744,'Uni-Mind Headdress'),
(0,9,2,1,28530,'Brooch of Unquenchable Fury'),
(0,9,2,2,27994,'Mantle of Three Terrors'),
(0,9,2,3,0,''),
(0,9,2,4,31297,'Robe of the Crimson Order'),
(0,9,2,5,28654,'Malefic Girdle'),
(0,9,2,6,24262,'Spellstrike Pants'),
(0,9,2,7,28585,'Ruby Slippers'),
(0,9,2,8,27462,'Crimson Bracers of Gloom'),
(0,9,2,9,34808,'Gloves of Arcane Acuity'),
(0,9,2,10,28227,'Sparking Arcanite Ring'),
(0,9,2,11,34704,'Band of Arcane Alacrity'),
(0,9,2,12,28223,'Arcanist''s Stone'),
(0,9,2,13,29370,'Icon of the Silver Crescent'),
(0,9,2,14,34792,'Cloak of the Betrayed'),
(0,9,2,15,28633,'Staff of Infinite Mysteries'),
(0,9,2,16,0,''),
(0,9,2,17,28673,'Tirisfal Wand of Ascendancy'),
(0,9,2,18,0,'');

-- phase 0 (pre-raid 5man/Kara) / class 11 (druid) / tab 0 -- balance
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(0,11,0,0,29504,'Windscale Hood'),
(0,11,0,1,28530,'Brooch of Unquenchable Fury'),
(0,11,0,2,28255,'Lunar-Claw Pauldrons'),
(0,11,0,3,0,''),
(0,11,0,4,27818,'Starry Robes of the Crescent'),
(0,11,0,5,27783,'Moonrage Girdle'),
(0,11,0,6,28721,'Grand Marshal''s Wyrmhide Legguards'),
(0,11,0,7,27914,'Moonstrider Boots'),
(0,11,0,8,28453,'Bracers of the White Stag'),
(0,11,0,9,28214,'Grips of the Lunar Eclipse'),
(0,11,0,10,28753,'Ring of Recurrence'),
(0,11,0,11,32941,'Corruptor''s Signet'),
(0,11,0,12,29370,'Icon of the Silver Crescent'),
(0,11,0,13,38290,'Dark Iron Smoking Pipe'),
(0,11,0,14,28570,'Shadow-Cloak of Dalaran'),
(0,11,0,15,35514,'Frostscythe of Lord Ahune'),
(0,11,0,16,0,''),
(0,11,0,17,27518,'Ivory Idol of the Moongoddess'),
(0,11,0,18,0,'');

-- phase 0 (pre-raid 5man/Kara) / class 11 (druid) / tab 1 -- feral cat dps
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(0,11,1,0,8345,'Wolfshead Helm'),
(0,11,1,1,29381,'Choker of Vile Intent'),
(0,11,1,2,25790,'Expedition Scout''s Epaulets'),
(0,11,1,3,0,''),
(0,11,1,4,28601,'Chestguard of the Conniver'),
(0,11,1,5,29247,'Girdle of the Deathdealer'),
(0,11,1,6,31544,'Clefthoof Hide Leggings'),
(0,11,1,7,28545,'Edgewalker Longboots'),
(0,11,1,8,29246,'Nightfall Wristguards'),
(0,11,1,9,30644,'Grips of Deftness'),
(0,11,1,10,28649,'Garona''s Signet Ring'),
(0,11,1,11,32942,'Ring of the Overseer'),
(0,11,1,12,34472,'Shard of Contempt'),
(0,11,1,13,29383,'Bloodlust Brooch'),
(0,11,1,14,28672,'Drape of the Dark Reavers'),
(0,11,1,15,28658,'Terestian''s Stranglestaff'),
(0,11,1,16,0,''),
(0,11,1,17,29390,'Everbloom Idol'),
(0,11,1,18,0,'');

-- phase 0 (pre-raid 5man/Kara) / class 11 (druid) / tab 3 -- FERAL TANK
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(0,11,3,0,28732,'Cowl of Defiance'),
(0,11,3,1,35511,'Hailstone Pendant'),
(0,11,3,2,32080,'Mantle of Shadowy Embrace'),
(0,11,3,3,0,''),
(0,11,3,4,28601,'Chestguard of the Conniver'),
(0,11,3,5,29247,'Girdle of the Deathdealer'),
(0,11,3,6,30257,'Shattrath Leggings'),
(0,11,3,7,30674,'Zierhut''s Lost Treads'),
(0,11,3,8,28171,'Spymistress''s Wristguards'),
(0,11,3,9,30644,'Grips of Deftness'),
(0,11,3,10,28649,'Garona''s Signet Ring'),
(0,11,3,11,31919,'Nexus-Prince''s Ring of Balance'),
(0,11,3,12,32658,'Badge of Tenacity'),
(0,11,3,13,28579,'Romulo''s Poison Vial'),
(0,11,3,14,34810,'Cloak of Blade Turning'),
(0,11,3,15,28658,'Terestian''s Stranglestaff'),
(0,11,3,16,0,''),
(0,11,3,17,23198,'Idol of Brutality'),
(0,11,3,18,0,'');

-- phase 0 (pre-raid 5man/Kara) / class 11 (druid) / tab 2 -- resto
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(0,11,2,0,29505,'Hood of Primal Life'),
(0,11,2,1,28609,'Emberspur Talisman'),
(0,11,2,2,28647,'Forest Wind Shoulderpads'),
(0,11,2,3,0,''),
(0,11,2,4,28600,'Stonebough Jerkin'),
(0,11,2,5,28655,'Cord of Nature''s Sustenance'),
(0,11,2,6,31335,'Pants of Living Growth'),
(0,11,2,7,28251,'Boots of the Glade-Keeper'),
(0,11,2,8,34602,'Eversong Cuffs'),
(0,11,2,9,29506,'Gloves of the Living Touch'),
(0,11,2,10,29322,'Keeper''s Ring of Piety'),
(0,11,2,11,28661,'Mender''s Heart-Ring'),
(0,11,2,12,29376,'Essence of the Martyr'),
(0,11,2,13,38288,'Direbrew Hops'),
(0,11,2,14,27946,'Avian Cloak of Feathers'),
(0,11,2,15,28604,'Nightstaff of the Everliving'),
(0,11,2,16,0,''),
(0,11,2,17,27886,'Idol of the Emerald Queen'),
(0,11,2,18,0,'');

-- phase 1 (SSC/TK/ZA) / class 1 (warrior) / tab 0 -- arms baseGS=2890
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(1,1,0,0,28775,'Thundering Greathelm'),
(1,1,0,1,28509,'Worgen Claw Necklace'),
(1,1,0,2,30740,'Ripfiend Shoulderplates'),
(1,1,0,3,0,''),
(1,1,0,4,34615,'Netherforce Chestplate'),
(1,1,0,5,28779,'Girdle of the Endless Pit'),
(1,1,0,6,29022,'Warbringer Greaves'),
(1,1,0,7,28383,'General''s Plate Greaves'),
(1,1,0,8,28795,'Bladespire Warbands'),
(1,1,0,9,29020,'Warbringer Gauntlets'),
(1,1,0,10,28757,'Ring of a Thousand Marks'),
(1,1,0,11,30738,'Ring of Reciprocity'),
(1,1,0,12,35702,'Figurine - Shadowsong Panther'),
(1,1,0,13,28288,'Abacus of Violent Odds'),
(1,1,0,14,30729,'Black-Iron Battlecloak'),
(1,1,0,15,24550,'Gladiator''s Greatsword'),
(1,1,0,16,0,''),
(1,1,0,17,28772,'Sunfury Bow of the Phoenix'),
(1,1,0,18,0,'');

-- phase 1 (SSC/TK/ZA) / class 1 (warrior) / tab 1 -- fury baseGS=2850
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(1,1,1,0,28775,'Thundering Greathelm'),
(1,1,1,1,28509,'Worgen Claw Necklace'),
(1,1,1,2,30740,'Ripfiend Shoulderplates'),
(1,1,1,3,0,''),
(1,1,1,4,34615,'Netherforce Chestplate'),
(1,1,1,5,28779,'Girdle of the Endless Pit'),
(1,1,1,6,29022,'Warbringer Greaves'),
(1,1,1,7,28383,'General''s Plate Greaves'),
(1,1,1,8,28795,'Bladespire Warbands'),
(1,1,1,9,29020,'Warbringer Gauntlets'),
(1,1,1,10,28757,'Ring of a Thousand Marks'),
(1,1,1,11,30738,'Ring of Reciprocity'),
(1,1,1,12,35702,'Figurine - Shadowsong Panther'),
(1,1,1,13,28288,'Abacus of Violent Odds'),
(1,1,1,14,30729,'Black-Iron Battlecloak'),
(1,1,1,15,28657,'Fool''s Bane'),
(1,1,1,16,28657,'Fool''s Bane'),
(1,1,1,17,28772,'Sunfury Bow of the Phoenix'),
(1,1,1,18,0,'');

-- phase 1 (SSC/TK/ZA) / class 1 (warrior) / tab 2 -- prot baseGS=2758
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(1,1,2,0,29011,'Warbringer Greathelm'),
(1,1,2,1,28516,'Barbed Choker of Discipline'),
(1,1,2,2,29016,'Warbringer Shoulderguards'),
(1,1,2,3,0,''),
(1,1,2,4,29012,'Warbringer Chestguard'),
(1,1,2,5,31460,'Sha''tari Vindicator''s Waistguard'),
(1,1,2,6,29015,'Warbringer Legguards'),
(1,1,2,7,30641,'Boots of Elusion'),
(1,1,2,8,28502,'Vambraces of Courage'),
(1,1,2,9,29017,'Warbringer Handguards'),
(1,1,2,10,27822,'Crystal Band of Valor'),
(1,1,2,11,28675,'Shermanar Great-Ring'),
(1,1,2,12,34473,'Commendation of Kael''thas'),
(1,1,2,13,35693,'Figurine - Empyrean Tortoise'),
(1,1,2,14,27804,'Devilshark Cape'),
(1,1,2,15,34609,'Quickening Blade of the Prince'),
(1,1,2,16,28825,'Aldori Legacy Defender'),
(1,1,2,17,28772,'Sunfury Bow of the Phoenix'),
(1,1,2,18,0,'');

-- phase 1 (SSC/TK/ZA) / class 2 (paladin) / tab 0 -- hpal baseGS=2766
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(1,2,0,0,29061,'Justicar Diadem'),
(1,2,0,1,30726,'Archaic Charm of Presence'),
(1,2,0,2,28666,'Pauldrons of the Justice-Seeker'),
(1,2,0,3,0,''),
(1,2,0,4,28662,'Breastplate of the Lightbinder'),
(1,2,0,5,28733,'Girdle of Truth'),
(1,2,0,6,29063,'Justicar Leggings'),
(1,2,0,7,28569,'Boots of Valiance'),
(1,2,0,8,28512,'Bracers of Justice'),
(1,2,0,9,29065,'Justicar Gloves'),
(1,2,0,10,28790,'Naaru Lightwarden''s Band'),
(1,2,0,11,30736,'Ring of Flowing Light'),
(1,2,0,12,27828,'Warp-Scarab Brooch'),
(1,2,0,13,28590,'Ribbon of Sacrifice'),
(1,2,0,14,28765,'Stainless Cloak of the Pure Hearted'),
(1,2,0,15,28771,'Light''s Justice'),
(1,2,0,16,29458,'Aegis of the Vindicator'),
(1,2,0,17,23201,'Libram of Divinity'),
(1,2,0,18,0,'');

-- phase 1 (SSC/TK/ZA) / class 2 (paladin) / tab 1 -- protpal baseGS=2661
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(1,2,1,0,30731,'Faceguard of the Endless Watch'),
(1,2,1,1,28516,'Barbed Choker of Discipline'),
(1,2,1,2,29070,'Justicar Shoulderguards'),
(1,2,1,3,0,''),
(1,2,1,4,28597,'Panzar''Thar Breastplate'),
(1,2,1,5,31460,'Sha''tari Vindicator''s Waistguard'),
(1,2,1,6,29069,'Justicar Legguards'),
(1,2,1,7,30641,'Boots of Elusion'),
(1,2,1,8,28502,'Vambraces of Courage'),
(1,2,1,9,28518,'Iron Gauntlets of the Maiden'),
(1,2,1,10,29323,'Andormu''s Tear'),
(1,2,1,11,28407,'Elementium Band of the Sentry'),
(1,2,1,12,35693,'Figurine - Empyrean Tortoise'),
(1,2,1,13,27529,'Figurine of the Colossus'),
(1,2,1,14,27550,'Ironscale War Cloak'),
(1,2,1,15,32450,'Gladiator''s Gavel'),
(1,2,1,16,28606,'Shield of Impenetrable Darkness'),
(1,2,1,17,29388,'Libram of Repentance'),
(1,2,1,18,0,'');

-- phase 1 (SSC/TK/ZA) / class 2 (paladin) / tab 2 -- ret baseGS=2899
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(1,2,2,0,28775,'Thundering Greathelm'),
(1,2,2,1,28509,'Worgen Claw Necklace'),
(1,2,2,2,30740,'Ripfiend Shoulderplates'),
(1,2,2,3,0,''),
(1,2,2,4,34615,'Netherforce Chestplate'),
(1,2,2,5,28779,'Girdle of the Endless Pit'),
(1,2,2,6,29074,'Justicar Greaves'),
(1,2,2,7,28645,'General''s Scaled Greaves'),
(1,2,2,8,28795,'Bladespire Warbands'),
(1,2,2,9,29072,'Justicar Gauntlets'),
(1,2,2,10,30738,'Ring of Reciprocity'),
(1,2,2,11,28757,'Ring of a Thousand Marks'),
(1,2,2,12,34472,'Shard of Contempt'),
(1,2,2,13,35702,'Figurine - Shadowsong Panther'),
(1,2,2,14,30729,'Black-Iron Battlecloak'),
(1,2,2,15,28773,'Gorehowl'),
(1,2,2,16,0,''),
(1,2,2,17,27484,'Libram of Avengement'),
(1,2,2,18,0,'');

-- phase 1 (SSC/TK/ZA) / class 3 (hunter) / tab 0 -- bm baseGS=2584
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(1,3,0,0,28275,'Beast Lord Helm'),
(1,3,0,1,28509,'Worgen Claw Necklace'),
(1,3,0,2,28344,'Wyrmfury Pauldrons'),
(1,3,0,3,0,''),
(1,3,0,4,28228,'Beast Lord Cuirass'),
(1,3,0,5,28656,'Girdle of the Prowler'),
(1,3,0,6,27874,'Beast Lord Leggings'),
(1,3,0,7,28746,'Fiend Slayer Boots'),
(1,3,0,8,28454,'Stalker''s War Bands'),
(1,3,0,9,27474,'Beast Lord Handguards'),
(1,3,0,10,30738,'Ring of Reciprocity'),
(1,3,0,11,28757,'Ring of a Thousand Marks'),
(1,3,0,12,35702,'Figurine - Shadowsong Panther'),
(1,3,0,13,28288,'Abacus of Violent Odds'),
(1,3,0,14,28672,'Drape of the Dark Reavers'),
(1,3,0,15,27903,'Sonic Spear'),
(1,3,0,16,0,''),
(1,3,0,17,28772,'Sunfury Bow of the Phoenix'),
(1,3,0,18,0,'');

-- phase 1 (SSC/TK/ZA) / class 3 (hunter) / tab 1 -- marks baseGS=2775
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(1,3,1,0,28801,'Maulgar''s Warhelm'),
(1,3,1,1,28509,'Worgen Claw Necklace'),
(1,3,1,2,28344,'Wyrmfury Pauldrons'),
(1,3,1,3,0,''),
(1,3,1,4,34614,'Tunic of the Ranger Lord'),
(1,3,1,5,28656,'Girdle of the Prowler'),
(1,3,1,6,29083,'Demon Stalker Greaves'),
(1,3,1,7,28746,'Fiend Slayer Boots'),
(1,3,1,8,28454,'Stalker''s War Bands'),
(1,3,1,9,29085,'Demon Stalker Gauntlets'),
(1,3,1,10,30738,'Ring of Reciprocity'),
(1,3,1,11,28757,'Ring of a Thousand Marks'),
(1,3,1,12,35702,'Figurine - Shadowsong Panther'),
(1,3,1,13,28288,'Abacus of Violent Odds'),
(1,3,1,14,28672,'Drape of the Dark Reavers'),
(1,3,1,15,27903,'Sonic Spear'),
(1,3,1,16,0,''),
(1,3,1,17,28772,'Sunfury Bow of the Phoenix'),
(1,3,1,18,0,'');

-- phase 1 (SSC/TK/ZA) / class 3 (hunter) / tab 2 -- surv baseGS=2775
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(1,3,2,0,28801,'Maulgar''s Warhelm'),
(1,3,2,1,28509,'Worgen Claw Necklace'),
(1,3,2,2,28344,'Wyrmfury Pauldrons'),
(1,3,2,3,0,''),
(1,3,2,4,34614,'Tunic of the Ranger Lord'),
(1,3,2,5,28656,'Girdle of the Prowler'),
(1,3,2,6,29083,'Demon Stalker Greaves'),
(1,3,2,7,28746,'Fiend Slayer Boots'),
(1,3,2,8,28454,'Stalker''s War Bands'),
(1,3,2,9,29085,'Demon Stalker Gauntlets'),
(1,3,2,10,30738,'Ring of Reciprocity'),
(1,3,2,11,28757,'Ring of a Thousand Marks'),
(1,3,2,12,35702,'Figurine - Shadowsong Panther'),
(1,3,2,13,28288,'Abacus of Violent Odds'),
(1,3,2,14,28672,'Drape of the Dark Reavers'),
(1,3,2,15,27903,'Sonic Spear'),
(1,3,2,16,0,''),
(1,3,2,17,28772,'Sunfury Bow of the Phoenix'),
(1,3,2,18,0,'');

-- phase 1 (SSC/TK/ZA) / class 4 (rogue) / tab 0 -- assassination baseGS=2768
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(1,4,0,0,29044,'Netherblade Facemask'),
(1,4,0,1,28509,'Worgen Claw Necklace'),
(1,4,0,2,34613,'Shoulderpads of the Silvermoon Retainer'),
(1,4,0,3,0,''),
(1,4,0,4,28601,'Chestguard of the Conniver'),
(1,4,0,5,27911,'Epoch''s Whispering Cinch'),
(1,4,0,6,29046,'Netherblade Breeches'),
(1,4,0,7,28545,'Edgewalker Longboots'),
(1,4,0,8,28514,'Bracers of Maliciousness'),
(1,4,0,9,30644,'Grips of Deftness'),
(1,4,0,10,30738,'Ring of Reciprocity'),
(1,4,0,11,28757,'Ring of a Thousand Marks'),
(1,4,0,12,35702,'Figurine - Shadowsong Panther'),
(1,4,0,13,34472,'Shard of Contempt'),
(1,4,0,14,28672,'Drape of the Dark Reavers'),
(1,4,0,15,28768,'Malchazeen'),
(1,4,0,16,28524,'Emerald Ripper'),
(1,4,0,17,34603,'Distracting Blades'),
(1,4,0,18,0,'');

-- phase 1 (SSC/TK/ZA) / class 4 (rogue) / tab 1 -- combat baseGS=2679
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(1,4,1,0,29044,'Netherblade Facemask'),
(1,4,1,1,28509,'Worgen Claw Necklace'),
(1,4,1,2,34613,'Shoulderpads of the Silvermoon Retainer'),
(1,4,1,3,0,''),
(1,4,1,4,28601,'Chestguard of the Conniver'),
(1,4,1,5,27911,'Epoch''s Whispering Cinch'),
(1,4,1,6,29046,'Netherblade Breeches'),
(1,4,1,7,28545,'Edgewalker Longboots'),
(1,4,1,8,28514,'Bracers of Maliciousness'),
(1,4,1,9,30644,'Grips of Deftness'),
(1,4,1,10,30738,'Ring of Reciprocity'),
(1,4,1,11,28757,'Ring of a Thousand Marks'),
(1,4,1,12,35702,'Figurine - Shadowsong Panther'),
(1,4,1,13,34472,'Shard of Contempt'),
(1,4,1,14,28672,'Drape of the Dark Reavers'),
(1,4,1,15,28189,'Latro''s Shifting Sword'),
(1,4,1,16,28189,'Latro''s Shifting Sword'),
(1,4,1,17,34603,'Distracting Blades'),
(1,4,1,18,0,'');

-- phase 1 (SSC/TK/ZA) / class 4 (rogue) / tab 2 -- subtlety baseGS=2667
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(1,4,2,0,28732,'Cowl of Defiance'),
(1,4,2,1,28509,'Worgen Claw Necklace'),
(1,4,2,2,34613,'Shoulderpads of the Silvermoon Retainer'),
(1,4,2,3,0,''),
(1,4,2,4,28601,'Chestguard of the Conniver'),
(1,4,2,5,27911,'Epoch''s Whispering Cinch'),
(1,4,2,6,29046,'Netherblade Breeches'),
(1,4,2,7,28545,'Edgewalker Longboots'),
(1,4,2,8,28514,'Bracers of Maliciousness'),
(1,4,2,9,30644,'Grips of Deftness'),
(1,4,2,10,30738,'Ring of Reciprocity'),
(1,4,2,11,28757,'Ring of a Thousand Marks'),
(1,4,2,12,35702,'Figurine - Shadowsong Panther'),
(1,4,2,13,34472,'Shard of Contempt'),
(1,4,2,14,28672,'Drape of the Dark Reavers'),
(1,4,2,15,28189,'Latro''s Shifting Sword'),
(1,4,2,16,28189,'Latro''s Shifting Sword'),
(1,4,2,17,34603,'Distracting Blades'),
(1,4,2,18,0,'');

-- phase 1 (SSC/TK/ZA) / class 5 (priest) / tab 0 -- discipline baseGS=2798
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(1,5,0,0,28756,'Headdress of the High Potentate'),
(1,5,0,1,30726,'Archaic Charm of Presence'),
(1,5,0,2,28612,'Pauldrons of the Solace-Giver'),
(1,5,0,3,0,''),
(1,5,0,4,29050,'Robes of the Incarnate'),
(1,5,0,5,28652,'Cincture of Will'),
(1,5,0,6,29053,'Trousers of the Incarnate'),
(1,5,0,7,28663,'Boots of the Incorrupt'),
(1,5,0,8,28511,'Bands of Indwelling'),
(1,5,0,9,29055,'Handwraps of the Incarnate'),
(1,5,0,10,30736,'Ring of Flowing Light'),
(1,5,0,11,28790,'Naaru Lightwarden''s Band'),
(1,5,0,12,28590,'Ribbon of Sacrifice'),
(1,5,0,13,28190,'Scarab of the Infinite Cycle'),
(1,5,0,14,28765,'Stainless Cloak of the Pure Hearted'),
(1,5,0,15,28782,'Crystalheart Pulse-Staff'),
(1,5,0,16,0,''),
(1,5,0,17,28588,'Blue Diamond Witchwand'),
(1,5,0,18,0,'');

-- phase 1 (SSC/TK/ZA) / class 5 (priest) / tab 1 -- holy baseGS=2798
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(1,5,1,0,28756,'Headdress of the High Potentate'),
(1,5,1,1,30726,'Archaic Charm of Presence'),
(1,5,1,2,28612,'Pauldrons of the Solace-Giver'),
(1,5,1,3,0,''),
(1,5,1,4,29050,'Robes of the Incarnate'),
(1,5,1,5,28652,'Cincture of Will'),
(1,5,1,6,29053,'Trousers of the Incarnate'),
(1,5,1,7,28663,'Boots of the Incorrupt'),
(1,5,1,8,28511,'Bands of Indwelling'),
(1,5,1,9,29055,'Handwraps of the Incarnate'),
(1,5,1,10,30736,'Ring of Flowing Light'),
(1,5,1,11,28790,'Naaru Lightwarden''s Band'),
(1,5,1,12,28590,'Ribbon of Sacrifice'),
(1,5,1,13,28190,'Scarab of the Infinite Cycle'),
(1,5,1,14,28765,'Stainless Cloak of the Pure Hearted'),
(1,5,1,15,28782,'Crystalheart Pulse-Staff'),
(1,5,1,16,0,''),
(1,5,1,17,28588,'Blue Diamond Witchwand'),
(1,5,1,18,0,'');

-- phase 1 (SSC/TK/ZA) / class 5 (priest) / tab 2 -- shadow baseGS=2799
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(1,5,2,0,28804,'Collar of Cho''gall'),
(1,5,2,1,30666,'Ritssyn''s Lost Pendant'),
(1,5,2,2,34607,'Fel-tinged Mantle'),
(1,5,2,3,0,''),
(1,5,2,4,34610,'Scarlet Sin''dorei Robes'),
(1,5,2,5,28799,'Belt of Divine Inspiration'),
(1,5,2,6,30734,'Leggings of the Seventh Circle'),
(1,5,2,7,27848,'Embroidered Spellpyre Boots'),
(1,5,2,8,34697,'Bindings of Raging Fire'),
(1,5,2,9,28780,'Soul-Eater''s Handwraps'),
(1,5,2,10,34704,'Band of Arcane Alacrity'),
(1,5,2,11,28753,'Ring of Recurrence'),
(1,5,2,12,28789,'Eye of Magtheridon'),
(1,5,2,13,34470,'Timbal''s Focusing Crystal'),
(1,5,2,14,30735,'Ancient Spellcloak of the Highborne'),
(1,5,2,15,24557,'Gladiator''s War Staff'),
(1,5,2,16,0,''),
(1,5,2,17,28783,'Eredar Wand of Obliteration'),
(1,5,2,18,0,'');

-- phase 1 (SSC/TK/ZA) / class 7 (shaman) / tab 0 -- elemental baseGS=2688
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(1,7,0,0,28583,'Big Bad Wolf''s Head'),
(1,7,0,1,28530,'Brooch of Unquenchable Fury'),
(1,7,0,2,29037,'Cyclone Shoulderguards'),
(1,7,0,3,0,''),
(1,7,0,4,28391,'Worldfire Chestguard'),
(1,7,0,5,27743,'Girdle of Living Flame'),
(1,7,0,6,29036,'Cyclone Legguards'),
(1,7,0,7,28810,'Windshear Boots'),
(1,7,0,8,27522,'World''s End Bracers'),
(1,7,0,9,29034,'Cyclone Handguards'),
(1,7,0,10,28793,'Band of Crimson Fury'),
(1,7,0,11,28227,'Sparking Arcanite Ring'),
(1,7,0,12,28223,'Arcanist''s Stone'),
(1,7,0,13,28789,'Eye of Magtheridon'),
(1,7,0,14,28766,'Ruby Drape of the Mysticant'),
(1,7,0,15,34611,'Cudgel of Consecration'),
(1,7,0,16,28611,'Dragonheart Flameshield'),
(1,7,0,17,28248,'Totem of the Void'),
(1,7,0,18,0,'');

-- phase 1 (SSC/TK/ZA) / class 7 (shaman) / tab 1 -- enhance baseGS=2738
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(1,7,1,0,28801,'Maulgar''s Warhelm'),
(1,7,1,1,28509,'Worgen Claw Necklace'),
(1,7,1,2,29043,'Cyclone Shoulderplates'),
(1,7,1,3,0,''),
(1,7,1,4,34614,'Tunic of the Ranger Lord'),
(1,7,1,5,28656,'Girdle of the Prowler'),
(1,7,1,6,30739,'Scaled Greaves of the Marksman'),
(1,7,1,7,28746,'Fiend Slayer Boots'),
(1,7,1,8,28454,'Stalker''s War Bands'),
(1,7,1,9,29039,'Cyclone Gauntlets'),
(1,7,1,10,30738,'Ring of Reciprocity'),
(1,7,1,11,28757,'Ring of a Thousand Marks'),
(1,7,1,12,35702,'Figurine - Shadowsong Panther'),
(1,7,1,13,34472,'Shard of Contempt'),
(1,7,1,14,30729,'Black-Iron Battlecloak'),
(1,7,1,15,27490,'Firebrand Battleaxe'),
(1,7,1,16,27490,'Firebrand Battleaxe'),
(1,7,1,17,27815,'Totem of the Astral Winds'),
(1,7,1,18,0,'');

-- phase 1 (SSC/TK/ZA) / class 7 (shaman) / tab 2 -- rsham baseGS=2703
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(1,7,2,0,30728,'Fathom-Helm of the Deeps'),
(1,7,2,1,28609,'Emberspur Talisman'),
(1,7,2,2,28631,'Dragon-Quake Shoulderguards'),
(1,7,2,3,0,''),
(1,7,2,4,28735,'Earthblood Chestguard'),
(1,7,2,5,28567,'Belt of Gale Force'),
(1,7,2,6,29030,'Cyclone Kilt'),
(1,7,2,7,27549,'Wavefury Boots'),
(1,7,2,8,28503,'Whirlwind Bracers'),
(1,7,2,9,34791,'Gauntlets of the Tranquil Waves'),
(1,7,2,10,28763,'Jade Ring of the Everliving'),
(1,7,2,11,30736,'Ring of Flowing Light'),
(1,7,2,12,28590,'Ribbon of Sacrifice'),
(1,7,2,13,27828,'Warp-Scarab Brooch'),
(1,7,2,14,34702,'Cloak of Swift Mending'),
(1,7,2,15,28771,'Light''s Justice'),
(1,7,2,16,29458,'Aegis of the Vindicator'),
(1,7,2,17,28523,'Totem of Healing Rains'),
(1,7,2,18,0,'');

-- phase 1 (SSC/TK/ZA) / class 8 (mage) / tab 0 -- arcane baseGS=2605
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(1,8,0,0,28744,'Uni-Mind Headdress'),
(1,8,0,1,27758,'Hydra-fang Necklace'),
(1,8,0,2,29079,'Pauldrons of the Aldor'),
(1,8,0,3,0,''),
(1,8,0,4,27799,'Vermillion Robes of the Dominant'),
(1,8,0,5,27795,'Sash of Serpentra'),
(1,8,0,6,29078,'Legwraps of the Aldor'),
(1,8,0,7,28585,'Ruby Slippers'),
(1,8,0,8,27462,'Crimson Bracers of Gloom'),
(1,8,0,9,27537,'Gloves of Oblivion'),
(1,8,0,10,28793,'Band of Crimson Fury'),
(1,8,0,11,28227,'Sparking Arcanite Ring'),
(1,8,0,12,28223,'Arcanist''s Stone'),
(1,8,0,13,35700,'Figurine - Crimson Serpent'),
(1,8,0,14,28766,'Ruby Drape of the Mysticant'),
(1,8,0,15,28633,'Staff of Infinite Mysteries'),
(1,8,0,16,0,''),
(1,8,0,17,28673,'Tirisfal Wand of Ascendancy'),
(1,8,0,18,0,'');

-- phase 1 (SSC/TK/ZA) / class 8 (mage) / tab 1 -- fire baseGS=2767
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(1,8,1,0,28744,'Uni-Mind Headdress'),
(1,8,1,1,28530,'Brooch of Unquenchable Fury'),
(1,8,1,2,34607,'Fel-tinged Mantle'),
(1,8,1,3,0,''),
(1,8,1,4,34610,'Scarlet Sin''dorei Robes'),
(1,8,1,5,30673,'Inferno Waist Cord'),
(1,8,1,6,30734,'Leggings of the Seventh Circle'),
(1,8,1,7,28585,'Ruby Slippers'),
(1,8,1,8,27462,'Crimson Bracers of Gloom'),
(1,8,1,9,29080,'Gloves of the Aldor'),
(1,8,1,10,28793,'Band of Crimson Fury'),
(1,8,1,11,28227,'Sparking Arcanite Ring'),
(1,8,1,12,28223,'Arcanist''s Stone'),
(1,8,1,13,28789,'Eye of Magtheridon'),
(1,8,1,14,28766,'Ruby Drape of the Mysticant'),
(1,8,1,15,24557,'Gladiator''s War Staff'),
(1,8,1,16,0,''),
(1,8,1,17,28673,'Tirisfal Wand of Ascendancy'),
(1,8,1,18,0,'');

-- phase 1 (SSC/TK/ZA) / class 8 (mage) / tab 2 -- frost baseGS=2806
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(1,8,2,0,28744,'Uni-Mind Headdress'),
(1,8,2,1,28762,'Adornment of Stolen Souls'),
(1,8,2,2,34607,'Fel-tinged Mantle'),
(1,8,2,3,0,''),
(1,8,2,4,34610,'Scarlet Sin''dorei Robes'),
(1,8,2,5,28654,'Malefic Girdle'),
(1,8,2,6,30734,'Leggings of the Seventh Circle'),
(1,8,2,7,28585,'Ruby Slippers'),
(1,8,2,8,27462,'Crimson Bracers of Gloom'),
(1,8,2,9,29080,'Gloves of the Aldor'),
(1,8,2,10,28793,'Band of Crimson Fury'),
(1,8,2,11,28753,'Ring of Recurrence'),
(1,8,2,12,28223,'Arcanist''s Stone'),
(1,8,2,13,28789,'Eye of Magtheridon'),
(1,8,2,14,28766,'Ruby Drape of the Mysticant'),
(1,8,2,15,24557,'Gladiator''s War Staff'),
(1,8,2,16,0,''),
(1,8,2,17,28783,'Eredar Wand of Obliteration'),
(1,8,2,18,0,'');

-- phase 1 (SSC/TK/ZA) / class 9 (warlock) / tab 0 -- affliction baseGS=2776
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(1,9,0,0,28744,'Uni-Mind Headdress'),
(1,9,0,1,28530,'Brooch of Unquenchable Fury'),
(1,9,0,2,28967,'Voidheart Mantle'),
(1,9,0,3,0,''),
(1,9,0,4,34610,'Scarlet Sin''dorei Robes'),
(1,9,0,5,28654,'Malefic Girdle'),
(1,9,0,6,28966,'Voidheart Leggings'),
(1,9,0,7,28585,'Ruby Slippers'),
(1,9,0,8,27462,'Crimson Bracers of Gloom'),
(1,9,0,9,30725,'Anger-Spark Gloves'),
(1,9,0,10,28793,'Band of Crimson Fury'),
(1,9,0,11,28227,'Sparking Arcanite Ring'),
(1,9,0,12,28223,'Arcanist''s Stone'),
(1,9,0,13,28789,'Eye of Magtheridon'),
(1,9,0,14,28766,'Ruby Drape of the Mysticant'),
(1,9,0,15,24557,'Gladiator''s War Staff'),
(1,9,0,16,0,''),
(1,9,0,17,28673,'Tirisfal Wand of Ascendancy'),
(1,9,0,18,0,'');

-- phase 1 (SSC/TK/ZA) / class 9 (warlock) / tab 1 -- demonology baseGS=2776
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(1,9,1,0,28744,'Uni-Mind Headdress'),
(1,9,1,1,28530,'Brooch of Unquenchable Fury'),
(1,9,1,2,28967,'Voidheart Mantle'),
(1,9,1,3,0,''),
(1,9,1,4,34610,'Scarlet Sin''dorei Robes'),
(1,9,1,5,30673,'Inferno Waist Cord'),
(1,9,1,6,28966,'Voidheart Leggings'),
(1,9,1,7,28585,'Ruby Slippers'),
(1,9,1,8,27462,'Crimson Bracers of Gloom'),
(1,9,1,9,30725,'Anger-Spark Gloves'),
(1,9,1,10,28793,'Band of Crimson Fury'),
(1,9,1,11,28227,'Sparking Arcanite Ring'),
(1,9,1,12,28223,'Arcanist''s Stone'),
(1,9,1,13,28789,'Eye of Magtheridon'),
(1,9,1,14,28766,'Ruby Drape of the Mysticant'),
(1,9,1,15,24557,'Gladiator''s War Staff'),
(1,9,1,16,0,''),
(1,9,1,17,28673,'Tirisfal Wand of Ascendancy'),
(1,9,1,18,0,'');

-- phase 1 (SSC/TK/ZA) / class 9 (warlock) / tab 2 -- destro baseGS=2763
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(1,9,2,0,28744,'Uni-Mind Headdress'),
(1,9,2,1,28530,'Brooch of Unquenchable Fury'),
(1,9,2,2,28967,'Voidheart Mantle'),
(1,9,2,3,0,''),
(1,9,2,4,28964,'Voidheart Robe'),
(1,9,2,5,30673,'Inferno Waist Cord'),
(1,9,2,6,28966,'Voidheart Leggings'),
(1,9,2,7,28585,'Ruby Slippers'),
(1,9,2,8,27462,'Crimson Bracers of Gloom'),
(1,9,2,9,30725,'Anger-Spark Gloves'),
(1,9,2,10,28793,'Band of Crimson Fury'),
(1,9,2,11,28227,'Sparking Arcanite Ring'),
(1,9,2,12,28223,'Arcanist''s Stone'),
(1,9,2,13,28789,'Eye of Magtheridon'),
(1,9,2,14,28766,'Ruby Drape of the Mysticant'),
(1,9,2,15,24557,'Gladiator''s War Staff'),
(1,9,2,16,0,''),
(1,9,2,17,28673,'Tirisfal Wand of Ascendancy'),
(1,9,2,18,0,'');

-- phase 1 (SSC/TK/ZA) / class 11 (druid) / tab 0 -- balance
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(1,11,0,0,29093,'Antlers of Malorne'),
(1,11,0,1,28762,'Adornment of Stolen Souls'),
(1,11,0,2,29095,'Pauldrons of Malorne'),
(1,11,0,3,0,''),
(1,11,0,4,29091,'Chestpiece of Malorne'),
(1,11,0,5,28446,'General''s Wyrmhide Belt'),
(1,11,0,6,29094,'Britches of Malorne'),
(1,11,0,7,28447,'General''s Wyrmhide Boots'),
(1,11,0,8,28453,'Bracers of the White Stag'),
(1,11,0,9,29092,'Gloves of Malorne'),
(1,11,0,10,28753,'Ring of Recurrence'),
(1,11,0,11,29286,'Violet Signet'),
(1,11,0,12,28789,'Eye of Magtheridon'),
(1,11,0,13,28223,'Arcanist''s Stone'),
(1,11,0,14,30735,'Ancient Spellcloak of the Highborne'),
(1,11,0,15,24557,'Gladiator''s War Staff'),
(1,11,0,16,0,''),
(1,11,0,17,27518,'Ivory Idol of the Moongoddess'),
(1,11,0,18,0,'');

-- phase 1 (SSC/TK/ZA) / class 11 (druid) / tab 1 -- feral cat dps
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(1,11,1,0,8345,'Wolfshead Helm'),
(1,11,1,1,28509,'Worgen Claw Necklace'),
(1,11,1,2,34613,'Shoulderpads of the Silvermoon Retainer'),
(1,11,1,3,0,''),
(1,11,1,4,28601,'Chestguard of the Conniver'),
(1,11,1,5,27911,'Epoch''s Whispering Cinch'),
(1,11,1,6,28741,'Skulker''s Greaves'),
(1,11,1,7,28545,'Edgewalker Longboots'),
(1,11,1,8,27712,'Shackles of Quagmirran'),
(1,11,1,9,30644,'Grips of Deftness'),
(1,11,1,10,28649,'Garona''s Signet Ring'),
(1,11,1,11,28757,'Ring of a Thousand Marks'),
(1,11,1,12,35702,'Figurine - Shadowsong Panther'),
(1,11,1,13,34472,'Shard of Contempt'),
(1,11,1,14,28672,'Drape of the Dark Reavers'),
(1,11,1,15,28658,'Terestian''s Stranglestaff'),
(1,11,1,16,0,''),
(1,11,1,17,29390,'Everbloom Idol'),
(1,11,1,18,0,'');

-- phase 1 (SSC/TK/ZA) / class 11 (druid) / tab 3 -- FERAL TANK
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(1,11,3,0,31988,'Merciless Gladiator''s Kodohide Helm'),
(1,11,3,1,33296,'Brooch of Deftness'),
(1,11,3,2,31971,'Merciless Gladiator''s Dragonhide Spaulders'),
(1,11,3,3,0,''),
(1,11,3,4,32252,'Nether Shadow Tunic'),
(1,11,3,5,30106,'Belt of One-Hundred Deaths'),
(1,11,3,6,30229,'Nordrassil Feral-Kilt'),
(1,11,3,7,30891,'Black Featherlight Boots'),
(1,11,3,8,33887,'Vindicator''s Kodohide Bracers'),
(1,11,3,9,30223,'Nordrassil Handgrips'),
(1,11,3,10,29279,'Violet Signet of the Great Protector'),
(1,11,3,11,34888,'Ring of the Stalwart Protector'),
(1,11,3,12,34472,'Shard of Contempt'),
(1,11,3,13,28579,'Romulo''s Poison Vial'),
(1,11,3,14,34810,'Cloak of Blade Turning'),
(1,11,3,15,30021,'Wildfury Greatstaff'),
(1,11,3,16,0,''),
(1,11,3,17,23198,'Idol of Brutality'),
(1,11,3,18,0,'');

-- phase 1 (SSC/TK/ZA) / class 11 (druid) / tab 2 -- resto
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(1,11,2,0,28803,'Cowl of Nature''s Breath'),
(1,11,2,1,28822,'Teeth of Gruul'),
(1,11,2,2,29089,'Shoulderguards of Malorne'),
(1,11,2,3,0,''),
(1,11,2,4,28600,'Stonebough Jerkin'),
(1,11,2,5,28655,'Cord of Nature''s Sustenance'),
(1,11,2,6,29088,'Legguards of Malorne'),
(1,11,2,7,30737,'Gold-Leaf Wildboots'),
(1,11,2,8,34602,'Eversong Cuffs'),
(1,11,2,9,29090,'Handguards of Malorne'),
(1,11,2,10,28763,'Jade Ring of the Everliving'),
(1,11,2,11,28790,'Naaru Lightwarden''s Band'),
(1,11,2,12,27828,'Warp-Scarab Brooch'),
(1,11,2,13,28590,'Ribbon of Sacrifice'),
(1,11,2,14,28765,'Stainless Cloak of the Pure Hearted'),
(1,11,2,15,28782,'Crystalheart Pulse-Staff'),
(1,11,2,16,0,''),
(1,11,2,17,27886,'Idol of the Emerald Queen'),
(1,11,2,18,0,'');

-- phase 2 (Hyjal/BT) / class 1 (warrior) / tab 0 -- arms baseGS=3194
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(2,1,0,0,29983,'Fel-Steel Warhelm'),
(2,1,0,1,30022,'Pendant of the Perilous'),
(2,1,0,2,30122,'Destroyer Shoulderblades'),
(2,1,0,3,0,''),
(2,1,0,4,30102,'Krakken-Heart Breastplate'),
(2,1,0,5,30032,'Red Belt of Battle'),
(2,1,0,6,30489,'Merciless Gladiator''s Plate Legguards'),
(2,1,0,7,30081,'Warboots of Obliteration'),
(2,1,0,8,28795,'Bladespire Warbands'),
(2,1,0,9,30119,'Destroyer Gauntlets'),
(2,1,0,10,29997,'Band of the Ranger-General'),
(2,1,0,11,28757,'Ring of a Thousand Marks'),
(2,1,0,12,33831,'Berserker''s Call'),
(2,1,0,13,35702,'Figurine - Shadowsong Panther'),
(2,1,0,14,33590,'Cloak of Fiends'),
(2,1,0,15,31959,'Merciless Gladiator''s Bonegrinder'),
(2,1,0,16,0,''),
(2,1,0,17,28772,'Sunfury Bow of the Phoenix'),
(2,1,0,18,0,'');

-- phase 2 (Hyjal/BT) / class 1 (warrior) / tab 1 -- fury baseGS=3184
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(2,1,1,0,29983,'Fel-Steel Warhelm'),
(2,1,1,1,30022,'Pendant of the Perilous'),
(2,1,1,2,30122,'Destroyer Shoulderblades'),
(2,1,1,3,0,''),
(2,1,1,4,30102,'Krakken-Heart Breastplate'),
(2,1,1,5,30032,'Red Belt of Battle'),
(2,1,1,6,30489,'Merciless Gladiator''s Plate Legguards'),
(2,1,1,7,30081,'Warboots of Obliteration'),
(2,1,1,8,28795,'Bladespire Warbands'),
(2,1,1,9,30119,'Destroyer Gauntlets'),
(2,1,1,10,29997,'Band of the Ranger-General'),
(2,1,1,11,28757,'Ring of a Thousand Marks'),
(2,1,1,12,33831,'Berserker''s Call'),
(2,1,1,13,35702,'Figurine - Shadowsong Panther'),
(2,1,1,14,33590,'Cloak of Fiends'),
(2,1,1,15,32944,'Talon of the Phoenix'),
(2,1,1,16,30082,'Talon of Azshara'),
(2,1,1,17,28772,'Sunfury Bow of the Phoenix'),
(2,1,1,18,0,'');

-- phase 2 (Hyjal/BT) / class 1 (warrior) / tab 2 -- prot baseGS=3192
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(2,1,2,0,33421,'Battleworn Tuskguard'),
(2,1,2,1,30007,'The Darkener''s Grasp'),
(2,1,2,2,30117,'Destroyer Shoulderguards'),
(2,1,2,3,0,''),
(2,1,2,4,30113,'Destroyer Chestguard'),
(2,1,2,5,30096,'Girdle of the Invulnerable'),
(2,1,2,6,30116,'Destroyer Legguards'),
(2,1,2,7,30031,'Red Havoc Boots'),
(2,1,2,8,33516,'Bracers of the Ancient Phalanx'),
(2,1,2,9,30114,'Destroyer Handguards'),
(2,1,2,10,29295,'Band of Eternity'),
(2,1,2,11,30028,'Seventh Ring of the Tirisfalen'),
(2,1,2,12,35693,'Figurine - Empyrean Tortoise'),
(2,1,2,13,37127,'Brightbrew Charm'),
(2,1,2,14,29925,'Phoenix-Wing Cloak'),
(2,1,2,15,33476,'Cleaver of the Unforgiving'),
(2,1,2,16,33326,'Bulwark of the Amani Empire'),
(2,1,2,17,29949,'Arcanite Steam-Pistol'),
(2,1,2,18,0,'');

-- phase 2 (Hyjal/BT) / class 2 (paladin) / tab 0 -- hpal baseGS=3134
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(2,2,0,0,30136,'Crystalforge Greathelm'),
(2,2,0,1,33281,'Brooch of Nature''s Mercy'),
(2,2,0,2,30084,'Pauldrons of the Argent Sentinel'),
(2,2,0,3,0,''),
(2,2,0,4,30065,'Glowing Breastplate of Truth'),
(2,2,0,5,29965,'Girdle of the Righteous Path'),
(2,2,0,6,30137,'Crystalforge Leggings'),
(2,2,0,7,30027,'Boots of Courage Unending'),
(2,2,0,8,33520,'Vambraces of the Naaru'),
(2,2,0,9,30135,'Crystalforge Gloves'),
(2,2,0,10,29920,'Phoenix-Ring of Rebirth'),
(2,2,0,11,29306,'Band of Eternity'),
(2,2,0,12,33828,'Tome of Diabolic Remedy'),
(2,2,0,13,34050,'Battlemaster''s Perseverance'),
(2,2,0,14,29989,'Sunshower Light Cloak'),
(2,2,0,15,33468,'Dark Blessing'),
(2,2,0,16,29458,'Aegis of the Vindicator'),
(2,2,0,17,23201,'Libram of Divinity'),
(2,2,0,18,0,'');

-- phase 2 (Hyjal/BT) / class 2 (paladin) / tab 1 -- protpal baseGS=3136
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(2,2,1,0,30125,'Crystalforge Faceguard'),
(2,2,1,1,30007,'The Darkener''s Grasp'),
(2,2,1,2,33481,'Pauldrons of Stone Resolve'),
(2,2,1,3,0,''),
(2,2,1,4,33473,'Chestguard of the Warlord'),
(2,2,1,5,30096,'Girdle of the Invulnerable'),
(2,2,1,6,33515,'Unwavering Legguards'),
(2,2,1,7,30031,'Red Havoc Boots'),
(2,2,1,8,32515,'Wristguards of Determination'),
(2,2,1,9,30124,'Crystalforge Handguards'),
(2,2,1,10,30028,'Seventh Ring of the Tirisfalen'),
(2,2,1,11,30083,'Ring of Sundered Souls'),
(2,2,1,12,35693,'Figurine - Empyrean Tortoise'),
(2,2,1,13,35700,'Figurine - Crimson Serpent'),
(2,2,1,14,29925,'Phoenix-Wing Cloak'),
(2,2,1,15,33467,'Blade of Twisted Visions'),
(2,2,1,16,33326,'Bulwark of the Amani Empire'),
(2,2,1,17,29388,'Libram of Repentance'),
(2,2,1,18,0,'');

-- phase 2 (Hyjal/BT) / class 2 (paladin) / tab 2 -- ret baseGS=3169
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(2,2,2,0,29983,'Fel-Steel Warhelm'),
(2,2,2,1,33296,'Brooch of Deftness'),
(2,2,2,2,33514,'Pauldrons of Gruesome Fate'),
(2,2,2,3,0,''),
(2,2,2,4,30102,'Krakken-Heart Breastplate'),
(2,2,2,5,30032,'Red Belt of Battle'),
(2,2,2,6,30132,'Crystalforge Greaves'),
(2,2,2,7,30081,'Warboots of Obliteration'),
(2,2,2,8,30057,'Bracers of Eradication'),
(2,2,2,9,30130,'Crystalforge Gauntlets'),
(2,2,2,10,29997,'Band of the Ranger-General'),
(2,2,2,11,30052,'Ring of Lethality'),
(2,2,2,12,33831,'Berserker''s Call'),
(2,2,2,13,35702,'Figurine - Shadowsong Panther'),
(2,2,2,14,33590,'Cloak of Fiends'),
(2,2,2,15,31959,'Merciless Gladiator''s Bonegrinder'),
(2,2,2,16,0,''),
(2,2,2,17,27484,'Libram of Avengement'),
(2,2,2,18,0,'');

-- phase 2 (Hyjal/BT) / class 3 (hunter) / tab 0 -- bm baseGS=3200
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(2,3,0,0,30141,'Rift Stalker Helm'),
(2,3,0,1,30017,'Telonicus''s Pendant of Mayhem'),
(2,3,0,2,33206,'Pauldrons of Primal Fury'),
(2,3,0,3,0,''),
(2,3,0,4,30139,'Rift Stalker Hauberk'),
(2,3,0,5,30046,'Belt of the Black Eagle'),
(2,3,0,6,30142,'Rift Stalker Leggings'),
(2,3,0,7,30045,'Boots of the Crimson Hawk'),
(2,3,0,8,30026,'Bands of the Celestial Archer'),
(2,3,0,9,30140,'Rift Stalker Gauntlets'),
(2,3,0,10,30052,'Ring of Lethality'),
(2,3,0,11,29997,'Band of the Ranger-General'),
(2,3,0,12,33831,'Berserker''s Call'),
(2,3,0,13,35702,'Figurine - Shadowsong Panther'),
(2,3,0,14,33590,'Cloak of Fiends'),
(2,3,0,15,33478,'Jin''rohk, The Great Apocalypse'),
(2,3,0,16,0,''),
(2,3,0,17,29949,'Arcanite Steam-Pistol'),
(2,3,0,18,0,'');

-- phase 2 (Hyjal/BT) / class 3 (hunter) / tab 1 -- marks baseGS=3188
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(2,3,1,0,30141,'Rift Stalker Helm'),
(2,3,1,1,30017,'Telonicus''s Pendant of Mayhem'),
(2,3,1,2,33206,'Pauldrons of Primal Fury'),
(2,3,1,3,0,''),
(2,3,1,4,33328,'Arrow-fall Chestguard'),
(2,3,1,5,30046,'Belt of the Black Eagle'),
(2,3,1,6,30142,'Rift Stalker Leggings'),
(2,3,1,7,30045,'Boots of the Crimson Hawk'),
(2,3,1,8,30026,'Bands of the Celestial Archer'),
(2,3,1,9,30140,'Rift Stalker Gauntlets'),
(2,3,1,10,30052,'Ring of Lethality'),
(2,3,1,11,29997,'Band of the Ranger-General'),
(2,3,1,12,33831,'Berserker''s Call'),
(2,3,1,13,35702,'Figurine - Shadowsong Panther'),
(2,3,1,14,33590,'Cloak of Fiends'),
(2,3,1,15,33478,'Jin''rohk, The Great Apocalypse'),
(2,3,1,16,0,''),
(2,3,1,17,29949,'Arcanite Steam-Pistol'),
(2,3,1,18,0,'');

-- phase 2 (Hyjal/BT) / class 3 (hunter) / tab 2 -- surv baseGS=3188
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(2,3,2,0,30141,'Rift Stalker Helm'),
(2,3,2,1,30017,'Telonicus''s Pendant of Mayhem'),
(2,3,2,2,33206,'Pauldrons of Primal Fury'),
(2,3,2,3,0,''),
(2,3,2,4,33328,'Arrow-fall Chestguard'),
(2,3,2,5,30046,'Belt of the Black Eagle'),
(2,3,2,6,30142,'Rift Stalker Leggings'),
(2,3,2,7,30045,'Boots of the Crimson Hawk'),
(2,3,2,8,30026,'Bands of the Celestial Archer'),
(2,3,2,9,30140,'Rift Stalker Gauntlets'),
(2,3,2,10,30052,'Ring of Lethality'),
(2,3,2,11,29997,'Band of the Ranger-General'),
(2,3,2,12,33831,'Berserker''s Call'),
(2,3,2,13,35702,'Figurine - Shadowsong Panther'),
(2,3,2,14,33590,'Cloak of Fiends'),
(2,3,2,15,33478,'Jin''rohk, The Great Apocalypse'),
(2,3,2,16,0,''),
(2,3,2,17,29949,'Arcanite Steam-Pistol'),
(2,3,2,18,0,'');

-- phase 2 (Hyjal/BT) / class 4 (rogue) / tab 0 -- assassination baseGS=3191
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(2,4,0,0,30146,'Deathmantle Helm'),
(2,4,0,1,30017,'Telonicus''s Pendant of Mayhem'),
(2,4,0,2,34613,'Shoulderpads of the Silvermoon Retainer'),
(2,4,0,3,0,''),
(2,4,0,4,30144,'Deathmantle Chestguard'),
(2,4,0,5,30106,'Belt of One-Hundred Deaths'),
(2,4,0,6,30148,'Deathmantle Legguards'),
(2,4,0,7,33222,'Nyn''jah''s Tabi Boots'),
(2,4,0,8,33540,'Master Assassin Wristwraps'),
(2,4,0,9,30145,'Deathmantle Handguards'),
(2,4,0,10,30052,'Ring of Lethality'),
(2,4,0,11,29997,'Band of the Ranger-General'),
(2,4,0,12,33831,'Berserker''s Call'),
(2,4,0,13,35702,'Figurine - Shadowsong Panther'),
(2,4,0,14,33590,'Cloak of Fiends'),
(2,4,0,15,28768,'Malchazeen'),
(2,4,0,16,32044,'Merciless Gladiator''s Shanker'),
(2,4,0,17,29949,'Arcanite Steam-Pistol'),
(2,4,0,18,0,'');

-- phase 2 (Hyjal/BT) / class 4 (rogue) / tab 1 -- combat baseGS=3203
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(2,4,1,0,30146,'Deathmantle Helm'),
(2,4,1,1,30017,'Telonicus''s Pendant of Mayhem'),
(2,4,1,2,34613,'Shoulderpads of the Silvermoon Retainer'),
(2,4,1,3,0,''),
(2,4,1,4,30144,'Deathmantle Chestguard'),
(2,4,1,5,30106,'Belt of One-Hundred Deaths'),
(2,4,1,6,30148,'Deathmantle Legguards'),
(2,4,1,7,33222,'Nyn''jah''s Tabi Boots'),
(2,4,1,8,33540,'Master Assassin Wristwraps'),
(2,4,1,9,30145,'Deathmantle Handguards'),
(2,4,1,10,30052,'Ring of Lethality'),
(2,4,1,11,29997,'Band of the Ranger-General'),
(2,4,1,12,33831,'Berserker''s Call'),
(2,4,1,13,35702,'Figurine - Shadowsong Panther'),
(2,4,1,14,33590,'Cloak of Fiends'),
(2,4,1,15,30082,'Talon of Azshara'),
(2,4,1,16,33214,'Akil''zon''s Talonblade'),
(2,4,1,17,29949,'Arcanite Steam-Pistol'),
(2,4,1,18,0,'');

-- phase 2 (Hyjal/BT) / class 4 (rogue) / tab 2 -- subtlety baseGS=3160
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(2,4,2,0,28796,'Malefic Mask of the Shadows'),
(2,4,2,1,30017,'Telonicus''s Pendant of Mayhem'),
(2,4,2,2,34613,'Shoulderpads of the Silvermoon Retainer'),
(2,4,2,3,0,''),
(2,4,2,4,30101,'Bloodsea Brigand''s Vest'),
(2,4,2,5,30106,'Belt of One-Hundred Deaths'),
(2,4,2,6,33538,'Shallow-grave Trousers'),
(2,4,2,7,33222,'Nyn''jah''s Tabi Boots'),
(2,4,2,8,33540,'Master Assassin Wristwraps'),
(2,4,2,9,30145,'Deathmantle Handguards'),
(2,4,2,10,30052,'Ring of Lethality'),
(2,4,2,11,29997,'Band of the Ranger-General'),
(2,4,2,12,33831,'Berserker''s Call'),
(2,4,2,13,35702,'Figurine - Shadowsong Panther'),
(2,4,2,14,33590,'Cloak of Fiends'),
(2,4,2,15,30082,'Talon of Azshara'),
(2,4,2,16,33214,'Akil''zon''s Talonblade'),
(2,4,2,17,29949,'Arcanite Steam-Pistol'),
(2,4,2,18,0,'');

-- phase 2 (Hyjal/BT) / class 5 (priest) / tab 0 -- discipline baseGS=3207
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(2,5,0,0,29990,'Crown of the Sun'),
(2,5,0,1,33281,'Brooch of Nature''s Mercy'),
(2,5,0,2,30154,'Mantle of the Avatar'),
(2,5,0,3,0,''),
(2,5,0,4,33203,'Robes of Heavenly Purpose'),
(2,5,0,5,30036,'Belt of the Long Road'),
(2,5,0,6,33585,'Achromic Trousers of the Naaru'),
(2,5,0,7,30035,'Boots of the Long Road'),
(2,5,0,8,33589,'Wristguards of Tranquil Thought'),
(2,5,0,9,30151,'Gloves of the Avatar'),
(2,5,0,10,30110,'Coral Band of the Revived'),
(2,5,0,11,29290,'Violet Signet of the Grand Restorer'),
(2,5,0,12,33828,'Tome of Diabolic Remedy'),
(2,5,0,13,34050,'Battlemaster''s Perseverance'),
(2,5,0,14,29989,'Sunshower Light Cloak'),
(2,5,0,15,29981,'Ethereum Life-Staff'),
(2,5,0,16,0,''),
(2,5,0,17,30080,'Luminescent Rod of the Naaru'),
(2,5,0,18,0,'');

-- phase 2 (Hyjal/BT) / class 5 (priest) / tab 1 -- holy baseGS=3218
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(2,5,1,0,30152,'Cowl of the Avatar'),
(2,5,1,1,33281,'Brooch of Nature''s Mercy'),
(2,5,1,2,30154,'Mantle of the Avatar'),
(2,5,1,3,0,''),
(2,5,1,4,30150,'Vestments of the Avatar'),
(2,5,1,5,30036,'Belt of the Long Road'),
(2,5,1,6,30153,'Breeches of the Avatar'),
(2,5,1,7,30035,'Boots of the Long Road'),
(2,5,1,8,33589,'Wristguards of Tranquil Thought'),
(2,5,1,9,30151,'Gloves of the Avatar'),
(2,5,1,10,30110,'Coral Band of the Revived'),
(2,5,1,11,29290,'Violet Signet of the Grand Restorer'),
(2,5,1,12,33828,'Tome of Diabolic Remedy'),
(2,5,1,13,34050,'Battlemaster''s Perseverance'),
(2,5,1,14,29989,'Sunshower Light Cloak'),
(2,5,1,15,29981,'Ethereum Life-Staff'),
(2,5,1,16,0,''),
(2,5,1,17,30080,'Luminescent Rod of the Naaru'),
(2,5,1,18,0,'');

-- phase 2 (Hyjal/BT) / class 5 (priest) / tab 2 -- shadow baseGS=3161
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(2,5,2,0,28804,'Collar of Cho''gall'),
(2,5,2,1,33466,'Loop of Cursed Bones'),
(2,5,2,2,33489,'Mantle of Ill Intent'),
(2,5,2,3,0,''),
(2,5,2,4,33317,'Robe of Departed Spirits'),
(2,5,2,5,30038,'Belt of Blasting'),
(2,5,2,6,33584,'Pantaloons of Arcane Annihilation'),
(2,5,2,7,33357,'Footpads of Madness'),
(2,5,2,8,33588,'Runed Spell-cuffs'),
(2,5,2,9,29987,'Gauntlets of the Sun King'),
(2,5,2,10,29304,'Band of Eternity'),
(2,5,2,11,29922,'Band of Al''ar'),
(2,5,2,12,33829,'Hex Shrunken Head'),
(2,5,2,13,28789,'Eye of Magtheridon'),
(2,5,2,14,33591,'Shadowcaster''s Drape'),
(2,5,2,15,32055,'Merciless Gladiator''s War Staff'),
(2,5,2,16,0,''),
(2,5,2,17,29982,'Wand of the Forgotten Star'),
(2,5,2,18,0,'');

-- phase 2 (Hyjal/BT) / class 7 (shaman) / tab 0 -- elemental baseGS=3129
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(2,7,0,0,30171,'Cataclysm Headpiece'),
(2,7,0,1,33466,'Loop of Cursed Bones'),
(2,7,0,2,33970,'Pauldrons of the Furious Elements'),
(2,7,0,3,0,''),
(2,7,0,4,33965,'Hauberk of the Furious Elements'),
(2,7,0,5,30044,'Monsoon Belt'),
(2,7,0,6,30172,'Cataclysm Leggings'),
(2,7,0,7,28810,'Windshear Boots'),
(2,7,0,8,32817,'Veteran''s Mail Bracers'),
(2,7,0,9,30170,'Cataclysm Handgrips'),
(2,7,0,10,28793,'Band of Crimson Fury'),
(2,7,0,11,29304,'Band of Eternity'),
(2,7,0,12,33829,'Hex Shrunken Head'),
(2,7,0,13,28789,'Eye of Magtheridon'),
(2,7,0,14,28766,'Ruby Drape of the Mysticant'),
(2,7,0,15,33354,'Wub''s Cursed Hexblade'),
(2,7,0,16,33313,'Merciless Gladiator''s Barrier'),
(2,7,0,17,28248,'Totem of the Void'),
(2,7,0,18,0,'');

-- phase 2 (Hyjal/BT) / class 7 (shaman) / tab 1 -- enhance baseGS=3159
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(2,7,1,0,30190,'Cataclysm Helm'),
(2,7,1,1,30017,'Telonicus''s Pendant of Mayhem'),
(2,7,1,2,30085,'Mantle of the Tireless Tracker'),
(2,7,1,3,0,''),
(2,7,1,4,33328,'Arrow-fall Chestguard'),
(2,7,1,5,30068,'Girdle of the Tidal Call'),
(2,7,1,6,30192,'Cataclysm Legplates'),
(2,7,1,7,30045,'Boots of the Crimson Hawk'),
(2,7,1,8,30026,'Bands of the Celestial Archer'),
(2,7,1,9,30189,'Cataclysm Gauntlets'),
(2,7,1,10,29997,'Band of the Ranger-General'),
(2,7,1,11,30052,'Ring of Lethality'),
(2,7,1,12,33831,'Berserker''s Call'),
(2,7,1,13,35702,'Figurine - Shadowsong Panther'),
(2,7,1,14,33590,'Cloak of Fiends'),
(2,7,1,15,32944,'Talon of the Phoenix'),
(2,7,1,16,29924,'Netherbane'),
(2,7,1,17,27815,'Totem of the Astral Winds'),
(2,7,1,18,0,'');

-- phase 2 (Hyjal/BT) / class 7 (shaman) / tab 2 -- rsham baseGS=3170
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(2,7,2,0,33286,'Mojo-mender''s Mask'),
(2,7,2,1,33281,'Brooch of Nature''s Mercy'),
(2,7,2,2,33464,'Hex Lord''s Voodoo Pauldrons'),
(2,7,2,3,0,''),
(2,7,2,4,33469,'Hauberk of the Empire''s Champion'),
(2,7,2,5,33386,'Man''kin''do''s Belt'),
(2,7,2,6,29991,'Sunhawk Leggings'),
(2,7,2,7,33324,'Treads of the Life Path'),
(2,7,2,8,33532,'Gleaming Earthen Bracers'),
(2,7,2,9,30165,'Cataclysm Gloves'),
(2,7,2,10,28763,'Jade Ring of the Everliving'),
(2,7,2,11,29306,'Band of Eternity'),
(2,7,2,12,33828,'Tome of Diabolic Remedy'),
(2,7,2,13,34050,'Battlemaster''s Perseverance'),
(2,7,2,14,33592,'Cloak of Ancient Rituals'),
(2,7,2,15,33468,'Dark Blessing'),
(2,7,2,16,29458,'Aegis of the Vindicator'),
(2,7,2,17,28523,'Totem of Healing Rains'),
(2,7,2,18,0,'');

-- phase 2 (Hyjal/BT) / class 8 (mage) / tab 0 -- arcane baseGS=3206
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(2,8,0,0,30206,'Cowl of Tirisfal'),
(2,8,0,1,30015,'The Sun King''s Talisman'),
(2,8,0,2,30210,'Mantle of Tirisfal'),
(2,8,0,3,0,''),
(2,8,0,4,30196,'Robes of Tirisfal'),
(2,8,0,5,30064,'Cord of Screaming Terrors'),
(2,8,0,6,30207,'Leggings of Tirisfal'),
(2,8,0,7,30037,'Boots of Blasting'),
(2,8,0,8,33588,'Runed Spell-cuffs'),
(2,8,0,9,30205,'Gloves of Tirisfal'),
(2,8,0,10,28793,'Band of Crimson Fury'),
(2,8,0,11,29304,'Band of Eternity'),
(2,8,0,12,30720,'Serpent-Coil Braid'),
(2,8,0,13,33829,'Hex Shrunken Head'),
(2,8,0,14,28766,'Ruby Drape of the Mysticant'),
(2,8,0,15,32055,'Merciless Gladiator''s War Staff'),
(2,8,0,16,0,''),
(2,8,0,17,29982,'Wand of the Forgotten Star'),
(2,8,0,18,0,'');

-- phase 2 (Hyjal/BT) / class 8 (mage) / tab 1 -- fire baseGS=3207
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(2,8,1,0,33453,'Hood of Hexing'),
(2,8,1,1,33466,'Loop of Cursed Bones'),
(2,8,1,2,30024,'Mantle of the Elven Kings'),
(2,8,1,3,0,''),
(2,8,1,4,30107,'Vestments of the Sea-Witch'),
(2,8,1,5,30038,'Belt of Blasting'),
(2,8,1,6,30207,'Leggings of Tirisfal'),
(2,8,1,7,30037,'Boots of Blasting'),
(2,8,1,8,33588,'Runed Spell-cuffs'),
(2,8,1,9,29987,'Gauntlets of the Sun King'),
(2,8,1,10,28793,'Band of Crimson Fury'),
(2,8,1,11,29304,'Band of Eternity'),
(2,8,1,12,33829,'Hex Shrunken Head'),
(2,8,1,13,28789,'Eye of Magtheridon'),
(2,8,1,14,28766,'Ruby Drape of the Mysticant'),
(2,8,1,15,32055,'Merciless Gladiator''s War Staff'),
(2,8,1,16,0,''),
(2,8,1,17,29982,'Wand of the Forgotten Star'),
(2,8,1,18,0,'');

-- phase 2 (Hyjal/BT) / class 8 (mage) / tab 2 -- frost baseGS=3214
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(2,8,2,0,33453,'Hood of Hexing'),
(2,8,2,1,30015,'The Sun King''s Talisman'),
(2,8,2,2,30024,'Mantle of the Elven Kings'),
(2,8,2,3,0,''),
(2,8,2,4,30107,'Vestments of the Sea-Witch'),
(2,8,2,5,33291,'Voodoo-woven Belt'),
(2,8,2,6,30207,'Leggings of Tirisfal'),
(2,8,2,7,30037,'Boots of Blasting'),
(2,8,2,8,29918,'Mindstorm Wristbands'),
(2,8,2,9,29987,'Gauntlets of the Sun King'),
(2,8,2,10,29304,'Band of Eternity'),
(2,8,2,11,28793,'Band of Crimson Fury'),
(2,8,2,12,33829,'Hex Shrunken Head'),
(2,8,2,13,28789,'Eye of Magtheridon'),
(2,8,2,14,28766,'Ruby Drape of the Mysticant'),
(2,8,2,15,32055,'Merciless Gladiator''s War Staff'),
(2,8,2,16,0,''),
(2,8,2,17,29982,'Wand of the Forgotten Star'),
(2,8,2,18,0,'');

-- phase 2 (Hyjal/BT) / class 9 (warlock) / tab 0 -- affliction baseGS=3207
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(2,9,0,0,33453,'Hood of Hexing'),
(2,9,0,1,33466,'Loop of Cursed Bones'),
(2,9,0,2,30024,'Mantle of the Elven Kings'),
(2,9,0,3,0,''),
(2,9,0,4,30107,'Vestments of the Sea-Witch'),
(2,9,0,5,30038,'Belt of Blasting'),
(2,9,0,6,30213,'Leggings of the Corruptor'),
(2,9,0,7,30050,'Boots of the Shifting Nightmare'),
(2,9,0,8,33588,'Runed Spell-cuffs'),
(2,9,0,9,29987,'Gauntlets of the Sun King'),
(2,9,0,10,28793,'Band of Crimson Fury'),
(2,9,0,11,29304,'Band of Eternity'),
(2,9,0,12,33829,'Hex Shrunken Head'),
(2,9,0,13,28789,'Eye of Magtheridon'),
(2,9,0,14,28766,'Ruby Drape of the Mysticant'),
(2,9,0,15,32055,'Merciless Gladiator''s War Staff'),
(2,9,0,16,0,''),
(2,9,0,17,29982,'Wand of the Forgotten Star'),
(2,9,0,18,0,'');

-- phase 2 (Hyjal/BT) / class 9 (warlock) / tab 1 -- demonology baseGS=3207
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(2,9,1,0,33453,'Hood of Hexing'),
(2,9,1,1,33466,'Loop of Cursed Bones'),
(2,9,1,2,30024,'Mantle of the Elven Kings'),
(2,9,1,3,0,''),
(2,9,1,4,30107,'Vestments of the Sea-Witch'),
(2,9,1,5,30038,'Belt of Blasting'),
(2,9,1,6,30213,'Leggings of the Corruptor'),
(2,9,1,7,30050,'Boots of the Shifting Nightmare'),
(2,9,1,8,33588,'Runed Spell-cuffs'),
(2,9,1,9,29987,'Gauntlets of the Sun King'),
(2,9,1,10,28793,'Band of Crimson Fury'),
(2,9,1,11,29304,'Band of Eternity'),
(2,9,1,12,33829,'Hex Shrunken Head'),
(2,9,1,13,28789,'Eye of Magtheridon'),
(2,9,1,14,28766,'Ruby Drape of the Mysticant'),
(2,9,1,15,32055,'Merciless Gladiator''s War Staff'),
(2,9,1,16,0,''),
(2,9,1,17,29982,'Wand of the Forgotten Star'),
(2,9,1,18,0,'');

-- phase 2 (Hyjal/BT) / class 9 (warlock) / tab 2 -- destro baseGS=3207
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(2,9,2,0,33453,'Hood of Hexing'),
(2,9,2,1,33466,'Loop of Cursed Bones'),
(2,9,2,2,30024,'Mantle of the Elven Kings'),
(2,9,2,3,0,''),
(2,9,2,4,30107,'Vestments of the Sea-Witch'),
(2,9,2,5,30038,'Belt of Blasting'),
(2,9,2,6,30213,'Leggings of the Corruptor'),
(2,9,2,7,30037,'Boots of Blasting'),
(2,9,2,8,33588,'Runed Spell-cuffs'),
(2,9,2,9,29987,'Gauntlets of the Sun King'),
(2,9,2,10,28793,'Band of Crimson Fury'),
(2,9,2,11,29304,'Band of Eternity'),
(2,9,2,12,33829,'Hex Shrunken Head'),
(2,9,2,13,28789,'Eye of Magtheridon'),
(2,9,2,14,28766,'Ruby Drape of the Mysticant'),
(2,9,2,15,32055,'Merciless Gladiator''s War Staff'),
(2,9,2,16,0,''),
(2,9,2,17,29982,'Wand of the Forgotten Star'),
(2,9,2,18,0,'');

-- phase 2 (Hyjal/BT) / class 11 (druid) / tab 0 -- balance
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(2,11,0,0,30233,'Nordrassil Headpiece'),
(2,11,0,1,30015,'The Sun King''s Talisman'),
(2,11,0,2,30235,'Nordrassil Wrath-Mantle'),
(2,11,0,3,0,''),
(2,11,0,4,30231,'Nordrassil Chestpiece'),
(2,11,0,5,33559,'Starfire Waistband'),
(2,11,0,6,30234,'Nordrassil Wrath-Kilt'),
(2,11,0,7,33577,'Moon-walkers'),
(2,11,0,8,33578,'Armwraps of the Kaldorei Protector'),
(2,11,0,9,30232,'Nordrassil Gauntlets'),
(2,11,0,10,29304,'Band of Eternity'),
(2,11,0,11,30109,'Ring of Endless Coils'),
(2,11,0,12,33829,'Hex Shrunken Head'),
(2,11,0,13,28789,'Eye of Magtheridon'),
(2,11,0,14,29992,'Royal Cloak of the Sunstriders'),
(2,11,0,15,32055,'Merciless Gladiator''s War Staff'),
(2,11,0,16,0,''),
(2,11,0,17,27518,'Ivory Idol of the Moongoddess'),
(2,11,0,18,0,'');

-- phase 2 (Hyjal/BT) / class 11 (druid) / tab 1 -- feral cat dps
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(2,11,1,0,8345,'Wolfshead Helm'),
(2,11,1,1,30017,'Telonicus''s Pendant of Mayhem'),
(2,11,1,2,34613,'Shoulderpads of the Silvermoon Retainer'),
(2,11,1,3,0,''),
(2,11,1,4,30101,'Bloodsea Brigand''s Vest'),
(2,11,1,5,30106,'Belt of One-Hundred Deaths'),
(2,11,1,6,29995,'Leggings of Murderous Intent'),
(2,11,1,7,33222,'Nyn''jah''s Tabi Boots'),
(2,11,1,8,33540,'Master Assassin Wristwraps'),
(2,11,1,9,29947,'Gloves of the Searing Grip'),
(2,11,1,10,30052,'Ring of Lethality'),
(2,11,1,11,29997,'Band of the Ranger-General'),
(2,11,1,12,33831,'Berserker''s Call'),
(2,11,1,13,35702,'Figurine - Shadowsong Panther'),
(2,11,1,14,29994,'Thalassian Wildercloak'),
(2,11,1,15,32014,'Merciless Gladiator''s Maul'),
(2,11,1,16,0,''),
(2,11,1,17,29390,'Everbloom Idol'),
(2,11,1,18,0,'');

-- phase 2 (Hyjal/BT) / class 11 (druid) / tab 3 -- FERAL TANK
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(2,11,3,0,33672,'Vengeful Gladiator''s Dragonhide Helm'),
(2,11,3,1,33296,'Brooch of Deftness'),
(2,11,3,2,33674,'Vengeful Gladiator''s Dragonhide Spaulders'),
(2,11,3,3,0,''),
(2,11,3,4,33675,'Vengeful Gladiator''s Dragonhide Tunic'),
(2,11,3,5,30106,'Belt of One-Hundred Deaths'),
(2,11,3,6,31044,'Thunderheart Leggings'),
(2,11,3,7,32593,'Treads of the Den Mother'),
(2,11,3,8,33580,'Band of the Swift Paw'),
(2,11,3,9,33671,'Vengeful Gladiator''s Dragonhide Gloves'),
(2,11,3,10,34706,'Band of Determination'),
(2,11,3,11,29279,'Violet Signet of the Great Protector'),
(2,11,3,12,34472,'Shard of Contempt'),
(2,11,3,13,28579,'Romulo''s Poison Vial'),
(2,11,3,14,34010,'Pepe''s Shroud of Pacification'),
(2,11,3,15,30883,'Pillar of Ferocity'),
(2,11,3,16,0,''),
(2,11,3,17,23198,'Idol of Brutality'),
(2,11,3,18,0,'');

-- phase 2 (Hyjal/BT) / class 11 (druid) / tab 2 -- resto
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(2,11,2,0,30219,'Nordrassil Headguard'),
(2,11,2,1,33281,'Brooch of Nature''s Mercy'),
(2,11,2,2,30111,'Runetotem''s Mantle'),
(2,11,2,3,0,''),
(2,11,2,4,33322,'Shimmer-pelt Vest'),
(2,11,2,5,33483,'Life-step Belt'),
(2,11,2,6,30220,'Nordrassil Life-Kilt'),
(2,11,2,7,30092,'Orca-Hide Boots'),
(2,11,2,8,30062,'Grove-Bands of Remulos'),
(2,11,2,9,30217,'Nordrassil Gloves'),
(2,11,2,10,30110,'Coral Band of the Revived'),
(2,11,2,11,29920,'Phoenix-Ring of Rebirth'),
(2,11,2,12,33828,'Tome of Diabolic Remedy'),
(2,11,2,13,34050,'Battlemaster''s Perseverance'),
(2,11,2,14,29989,'Sunshower Light Cloak'),
(2,11,2,15,29981,'Ethereum Life-Staff'),
(2,11,2,16,0,''),
(2,11,2,17,27886,'Idol of the Emerald Queen'),
(2,11,2,18,0,'');

-- phase 3 (Sunwell) / class 1 (warrior) / tab 0 -- arms baseGS=3519
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(3,1,0,0,32373,'Helm of the Illidari Shatterer'),
(3,1,0,1,32260,'Choker of Endless Nightmares'),
(3,1,0,2,30866,'Blood-stained Pauldrons'),
(3,1,0,3,0,''),
(3,1,0,4,32365,'Heartshatter Breastplate'),
(3,1,0,5,30915,'Belt of Seething Fury'),
(3,1,0,6,30903,'Legguards of Endless Rage'),
(3,1,0,7,32345,'Dreadboots of the Legion'),
(3,1,0,8,32568,'Swiftsteel Bracers'),
(3,1,0,9,32608,'Pillager''s Gauntlets'),
(3,1,0,10,29997,'Band of the Ranger-General'),
(3,1,0,11,32335,'Unstoppable Aggressor''s Ring'),
(3,1,0,12,32505,'Madness of the Betrayer'),
(3,1,0,13,33831,'Berserker''s Call'),
(3,1,0,14,32323,'Shadowmoon Destroyer''s Drape'),
(3,1,0,15,34891,'The Blade of Harbingers'),
(3,1,0,16,0,''),
(3,1,0,17,34892,'Crossbow of Relentless Strikes'),
(3,1,0,18,0,'');

-- phase 3 (Sunwell) / class 1 (warrior) / tab 1 -- fury baseGS=3493
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(3,1,1,0,32373,'Helm of the Illidari Shatterer'),
(3,1,1,1,32260,'Choker of Endless Nightmares'),
(3,1,1,2,30866,'Blood-stained Pauldrons'),
(3,1,1,3,0,''),
(3,1,1,4,32365,'Heartshatter Breastplate'),
(3,1,1,5,30915,'Belt of Seething Fury'),
(3,1,1,6,30903,'Legguards of Endless Rage'),
(3,1,1,7,32345,'Dreadboots of the Legion'),
(3,1,1,8,32568,'Swiftsteel Bracers'),
(3,1,1,9,32608,'Pillager''s Gauntlets'),
(3,1,1,10,29997,'Band of the Ranger-General'),
(3,1,1,11,32335,'Unstoppable Aggressor''s Ring'),
(3,1,1,12,32505,'Madness of the Betrayer'),
(3,1,1,13,33831,'Berserker''s Call'),
(3,1,1,14,32323,'Shadowmoon Destroyer''s Drape'),
(3,1,1,15,30865,'Tracker''s Blade'),
(3,1,1,16,32369,'Blade of Savagery'),
(3,1,1,17,34892,'Crossbow of Relentless Strikes'),
(3,1,1,18,0,'');

-- phase 3 (Sunwell) / class 1 (warrior) / tab 2 -- prot baseGS=3556
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(3,1,2,0,32521,'Faceplate of the Impenetrable'),
(3,1,2,1,32362,'Pendant of Titans'),
(3,1,2,2,32250,'Pauldrons of Abyssal Fury'),
(3,1,2,3,0,''),
(3,1,2,4,34939,'Chestplate of Stoicism'),
(3,1,2,5,32333,'Girdle of Stability'),
(3,1,2,6,30978,'Onslaught Legguards'),
(3,1,2,7,32268,'Myrmidon''s Treads'),
(3,1,2,8,32232,'Eternium Shell Bracers'),
(3,1,2,9,32280,'Gauntlets of Enforcement'),
(3,1,2,10,29296,'Band of Eternity'),
(3,1,2,11,32261,'Band of the Abyssal Lord'),
(3,1,2,12,32501,'Shadowmoon Insignia'),
(3,1,2,13,32505,'Madness of the Betrayer'),
(3,1,2,14,34010,'Pepe''s Shroud of Pacification'),
(3,1,2,15,32254,'The Brutalizer'),
(3,1,2,16,32375,'Bulwark of Azzinoth'),
(3,1,2,17,30906,'Bristleblitz Striker'),
(3,1,2,18,0,'');

-- phase 3 (Sunwell) / class 2 (paladin) / tab 0 -- hpal baseGS=3567
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(3,2,0,0,30988,'Lightbringer Greathelm'),
(3,2,0,1,32370,'Nadina''s Pendant of Purity'),
(3,2,0,2,30996,'Lightbringer Pauldrons'),
(3,2,0,3,0,''),
(3,2,0,4,30904,'Savior''s Grasp'),
(3,2,0,5,34923,'Waistguard of Reparation'),
(3,2,0,6,30994,'Lightbringer Leggings'),
(3,2,0,7,32243,'Pearl Inlaid Boots'),
(3,2,0,8,30862,'Blessed Adamantite Bracers'),
(3,2,0,9,30983,'Lightbringer Gloves'),
(3,2,0,10,32528,'Blessed Band of Karabor'),
(3,2,0,11,32528,'Blessed Band of Karabor'),
(3,2,0,12,32496,'Memento of Tyrande'),
(3,2,0,13,33828,'Tome of Diabolic Remedy'),
(3,2,0,14,32524,'Shroud of the Highborne'),
(3,2,0,15,32500,'Crystal Spire of Karabor'),
(3,2,0,16,32255,'Felstone Bulwark'),
(3,2,0,17,23201,'Libram of Divinity'),
(3,2,0,18,0,'');

-- phase 3 (Sunwell) / class 2 (paladin) / tab 1 -- protpal baseGS=3568
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(3,2,1,0,30987,'Lightbringer Faceguard'),
(3,2,1,1,30007,'The Darkener''s Grasp'),
(3,2,1,2,32250,'Pauldrons of Abyssal Fury'),
(3,2,1,3,0,''),
(3,2,1,4,30991,'Lightbringer Chestguard'),
(3,2,1,5,32342,'Girdle of Mighty Resolve'),
(3,2,1,6,30995,'Lightbringer Legguards'),
(3,2,1,7,34947,'Blue''s Greaves of the Righteous Guardian'),
(3,2,1,8,32279,'The Seeker''s Wristguards'),
(3,2,1,9,30985,'Lightbringer Handguards'),
(3,2,1,10,33499,'Signet of the Last Defender'),
(3,2,1,11,29296,'Band of Eternity'),
(3,2,1,12,32501,'Shadowmoon Insignia'),
(3,2,1,13,32483,'The Skull of Gul''dan'),
(3,2,1,14,34010,'Pepe''s Shroud of Pacification'),
(3,2,1,15,30910,'Tempest of Chaos'),
(3,2,1,16,32375,'Bulwark of Azzinoth'),
(3,2,1,17,29388,'Libram of Repentance'),
(3,2,1,18,0,'');

-- phase 3 (Sunwell) / class 2 (paladin) / tab 2 -- ret baseGS=3485
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(3,2,2,0,32373,'Helm of the Illidari Shatterer'),
(3,2,2,1,32260,'Choker of Endless Nightmares'),
(3,2,2,2,30866,'Blood-stained Pauldrons'),
(3,2,2,3,0,''),
(3,2,2,4,32365,'Heartshatter Breastplate'),
(3,2,2,5,32606,'Girdle of the Lightbearer'),
(3,2,2,6,30903,'Legguards of Endless Rage'),
(3,2,2,7,32345,'Dreadboots of the Legion'),
(3,2,2,8,32568,'Swiftsteel Bracers'),
(3,2,2,9,32608,'Pillager''s Gauntlets'),
(3,2,2,10,29997,'Band of the Ranger-General'),
(3,2,2,11,32335,'Unstoppable Aggressor''s Ring'),
(3,2,2,12,32505,'Madness of the Betrayer'),
(3,2,2,13,33831,'Berserker''s Call'),
(3,2,2,14,32323,'Shadowmoon Destroyer''s Drape'),
(3,2,2,15,34891,'The Blade of Harbingers'),
(3,2,2,16,0,''),
(3,2,2,17,27484,'Libram of Avengement'),
(3,2,2,18,0,'');

-- phase 3 (Sunwell) / class 3 (hunter) / tab 0 -- bm baseGS=3468
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(3,3,0,0,32376,'Forest Prowler''s Helm'),
(3,3,0,1,32260,'Choker of Endless Nightmares'),
(3,3,0,2,32575,'Shoulders of Lightning Reflexes'),
(3,3,0,3,0,''),
(3,3,0,4,30139,'Rift Stalker Hauberk'),
(3,3,0,5,32346,'Boneweave Girdle'),
(3,3,0,6,30142,'Rift Stalker Leggings'),
(3,3,0,7,32510,'Softstep Boots of Tracking'),
(3,3,0,8,32574,'Bindings of Lightning Reflexes'),
(3,3,0,9,32234,'Fists of Mukoa'),
(3,3,0,10,32266,'Ring of Deceitful Intent'),
(3,3,0,11,32526,'Band of Devastation'),
(3,3,0,12,32505,'Madness of the Betrayer'),
(3,3,0,13,33831,'Berserker''s Call'),
(3,3,0,14,32323,'Shadowmoon Destroyer''s Drape'),
(3,3,0,15,34891,'The Blade of Harbingers'),
(3,3,0,16,0,''),
(3,3,0,17,34892,'Crossbow of Relentless Strikes'),
(3,3,0,18,0,'');

-- phase 3 (Sunwell) / class 3 (hunter) / tab 1 -- marks baseGS=3508
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(3,3,1,0,32376,'Forest Prowler''s Helm'),
(3,3,1,1,32260,'Choker of Endless Nightmares'),
(3,3,1,2,32575,'Shoulders of Lightning Reflexes'),
(3,3,1,3,0,''),
(3,3,1,4,34912,'Scaled Drakeskin Chestguard'),
(3,3,1,5,32346,'Boneweave Girdle'),
(3,3,1,6,34914,'Leggings of the Pursuit'),
(3,3,1,7,32510,'Softstep Boots of Tracking'),
(3,3,1,8,32574,'Bindings of Lightning Reflexes'),
(3,3,1,9,32234,'Fists of Mukoa'),
(3,3,1,10,32266,'Ring of Deceitful Intent'),
(3,3,1,11,32526,'Band of Devastation'),
(3,3,1,12,32505,'Madness of the Betrayer'),
(3,3,1,13,33831,'Berserker''s Call'),
(3,3,1,14,32323,'Shadowmoon Destroyer''s Drape'),
(3,3,1,15,34891,'The Blade of Harbingers'),
(3,3,1,16,0,''),
(3,3,1,17,34892,'Crossbow of Relentless Strikes'),
(3,3,1,18,0,'');

-- phase 3 (Sunwell) / class 3 (hunter) / tab 2 -- surv baseGS=3508
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(3,3,2,0,32376,'Forest Prowler''s Helm'),
(3,3,2,1,32260,'Choker of Endless Nightmares'),
(3,3,2,2,32575,'Shoulders of Lightning Reflexes'),
(3,3,2,3,0,''),
(3,3,2,4,34912,'Scaled Drakeskin Chestguard'),
(3,3,2,5,32346,'Boneweave Girdle'),
(3,3,2,6,34914,'Leggings of the Pursuit'),
(3,3,2,7,32510,'Softstep Boots of Tracking'),
(3,3,2,8,32574,'Bindings of Lightning Reflexes'),
(3,3,2,9,32234,'Fists of Mukoa'),
(3,3,2,10,32266,'Ring of Deceitful Intent'),
(3,3,2,11,32526,'Band of Devastation'),
(3,3,2,12,32505,'Madness of the Betrayer'),
(3,3,2,13,33831,'Berserker''s Call'),
(3,3,2,14,32323,'Shadowmoon Destroyer''s Drape'),
(3,3,2,15,34891,'The Blade of Harbingers'),
(3,3,2,16,0,''),
(3,3,2,17,34892,'Crossbow of Relentless Strikes'),
(3,3,2,18,0,'');

-- phase 3 (Sunwell) / class 4 (rogue) / tab 0 -- assassination baseGS=3393
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(3,4,0,0,30146,'Deathmantle Helm'),
(3,4,0,1,32260,'Choker of Endless Nightmares'),
(3,4,0,2,32581,'Swiftstrike Shoulders'),
(3,4,0,3,0,''),
(3,4,0,4,30144,'Deathmantle Chestguard'),
(3,4,0,5,32265,'Shadow-walker''s Cord'),
(3,4,0,6,30148,'Deathmantle Legguards'),
(3,4,0,7,30891,'Black Featherlight Boots'),
(3,4,0,8,32324,'Insidious Bands'),
(3,4,0,9,30145,'Deathmantle Handguards'),
(3,4,0,10,32266,'Ring of Deceitful Intent'),
(3,4,0,11,29997,'Band of the Ranger-General'),
(3,4,0,12,32505,'Madness of the Betrayer'),
(3,4,0,13,33831,'Berserker''s Call'),
(3,4,0,14,32323,'Shadowmoon Destroyer''s Drape'),
(3,4,0,15,30865,'Tracker''s Blade'),
(3,4,0,16,30103,'Fang of Vashj'),
(3,4,0,17,34892,'Crossbow of Relentless Strikes'),
(3,4,0,18,0,'');

-- phase 3 (Sunwell) / class 4 (rogue) / tab 1 -- combat baseGS=3393
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(3,4,1,0,30146,'Deathmantle Helm'),
(3,4,1,1,32260,'Choker of Endless Nightmares'),
(3,4,1,2,32581,'Swiftstrike Shoulders'),
(3,4,1,3,0,''),
(3,4,1,4,30144,'Deathmantle Chestguard'),
(3,4,1,5,32265,'Shadow-walker''s Cord'),
(3,4,1,6,30148,'Deathmantle Legguards'),
(3,4,1,7,30891,'Black Featherlight Boots'),
(3,4,1,8,32324,'Insidious Bands'),
(3,4,1,9,30145,'Deathmantle Handguards'),
(3,4,1,10,32266,'Ring of Deceitful Intent'),
(3,4,1,11,29997,'Band of the Ranger-General'),
(3,4,1,12,32505,'Madness of the Betrayer'),
(3,4,1,13,33831,'Berserker''s Call'),
(3,4,1,14,32323,'Shadowmoon Destroyer''s Drape'),
(3,4,1,15,32943,'Swiftsteel Bludgeon'),
(3,4,1,16,32943,'Swiftsteel Bludgeon'),
(3,4,1,17,34892,'Crossbow of Relentless Strikes'),
(3,4,1,18,0,'');

-- phase 3 (Sunwell) / class 4 (rogue) / tab 2 -- subtlety baseGS=3506
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(3,4,2,0,32235,'Cursed Vision of Sargeras'),
(3,4,2,1,32260,'Choker of Endless Nightmares'),
(3,4,2,2,32581,'Swiftstrike Shoulders'),
(3,4,2,3,0,''),
(3,4,2,4,34927,'Tunic of the Dark Hour'),
(3,4,2,5,32265,'Shadow-walker''s Cord'),
(3,4,2,6,34928,'Trousers of the Scryers'' Retainer'),
(3,4,2,7,30891,'Black Featherlight Boots'),
(3,4,2,8,32324,'Insidious Bands'),
(3,4,2,9,32347,'Grips of Damnation'),
(3,4,2,10,32266,'Ring of Deceitful Intent'),
(3,4,2,11,29997,'Band of the Ranger-General'),
(3,4,2,12,32505,'Madness of the Betrayer'),
(3,4,2,13,33831,'Berserker''s Call'),
(3,4,2,14,32323,'Shadowmoon Destroyer''s Drape'),
(3,4,2,15,32943,'Swiftsteel Bludgeon'),
(3,4,2,16,34950,'Vanir''s Left Fist of Savagery'),
(3,4,2,17,34892,'Crossbow of Relentless Strikes'),
(3,4,2,18,0,'');

-- phase 3 (Sunwell) / class 5 (priest) / tab 0 -- discipline baseGS=3578
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(3,5,0,0,29990,'Crown of the Sun'),
(3,5,0,1,32370,'Nadina''s Pendant of Purity'),
(3,5,0,2,32585,'Swiftheal Mantle'),
(3,5,0,3,0,''),
(3,5,0,4,34924,'Gown of Spiritual Wonder'),
(3,5,0,5,30895,'Angelista''s Sash'),
(3,5,0,6,34925,'Adorned Supernal Legwraps'),
(3,5,0,7,30885,'Archbishop''s Slippers'),
(3,5,0,8,32584,'Swiftheal Wraps'),
(3,5,0,9,31060,'Gloves of Absolution'),
(3,5,0,10,32528,'Blessed Band of Karabor'),
(3,5,0,11,32528,'Blessed Band of Karabor'),
(3,5,0,12,32496,'Memento of Tyrande'),
(3,5,0,13,33828,'Tome of Diabolic Remedy'),
(3,5,0,14,32524,'Shroud of the Highborne'),
(3,5,0,15,30908,'Apostle of Argus'),
(3,5,0,16,0,''),
(3,5,0,17,32363,'Naaru-Blessed Life Rod'),
(3,5,0,18,0,'');

-- phase 3 (Sunwell) / class 5 (priest) / tab 1 -- holy baseGS=3501
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(3,5,1,0,30152,'Cowl of the Avatar'),
(3,5,1,1,32370,'Nadina''s Pendant of Purity'),
(3,5,1,2,32585,'Swiftheal Mantle'),
(3,5,1,3,0,''),
(3,5,1,4,30150,'Vestments of the Avatar'),
(3,5,1,5,30895,'Angelista''s Sash'),
(3,5,1,6,30153,'Breeches of the Avatar'),
(3,5,1,7,30885,'Archbishop''s Slippers'),
(3,5,1,8,32584,'Swiftheal Wraps'),
(3,5,1,9,30151,'Gloves of the Avatar'),
(3,5,1,10,32528,'Blessed Band of Karabor'),
(3,5,1,11,32528,'Blessed Band of Karabor'),
(3,5,1,12,32496,'Memento of Tyrande'),
(3,5,1,13,33828,'Tome of Diabolic Remedy'),
(3,5,1,14,32524,'Shroud of the Highborne'),
(3,5,1,15,30908,'Apostle of Argus'),
(3,5,1,16,0,''),
(3,5,1,17,32363,'Naaru-Blessed Life Rod'),
(3,5,1,18,0,'');

-- phase 3 (Sunwell) / class 5 (priest) / tab 2 -- shadow baseGS=3625
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(3,5,2,0,32525,'Cowl of the Illidari High Lord'),
(3,5,2,1,32349,'Translucent Spellthread Necklace'),
(3,5,2,2,32587,'Mantle of Nimble Thought'),
(3,5,2,3,0,''),
(3,5,2,4,30913,'Robes of Rhonin'),
(3,5,2,5,32256,'Waistwrap of Infinity'),
(3,5,2,6,31067,'Leggings of Absolution'),
(3,5,2,7,30894,'Blue Suede Shoes'),
(3,5,2,8,32586,'Bracers of Nimble Thought'),
(3,5,2,9,34938,'Enslaved Doomguard Soulgrips'),
(3,5,2,10,32527,'Ring of Ancient Knowledge'),
(3,5,2,11,32527,'Ring of Ancient Knowledge'),
(3,5,2,12,32483,'The Skull of Gul''dan'),
(3,5,2,13,33829,'Hex Shrunken Head'),
(3,5,2,14,32590,'Nethervoid Cloak'),
(3,5,2,15,32374,'Zhar''doom, Greatstaff of the Devourer'),
(3,5,2,16,0,''),
(3,5,2,17,32343,'Wand of Prismatic Focus'),
(3,5,2,18,0,'');

-- phase 3 (Sunwell) / class 7 (shaman) / tab 0 -- elemental baseGS=3535
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(3,7,0,0,31014,'Skyshatter Headguard'),
(3,7,0,1,32349,'Translucent Spellthread Necklace'),
(3,7,0,2,31023,'Skyshatter Mantle'),
(3,7,0,3,0,''),
(3,7,0,4,31017,'Skyshatter Breastplate'),
(3,7,0,5,32276,'Flashfire Girdle'),
(3,7,0,6,31020,'Skyshatter Legguards'),
(3,7,0,7,32242,'Boots of Oceanic Fury'),
(3,7,0,8,32259,'Bands of the Coming Storm'),
(3,7,0,9,31008,'Skyshatter Gauntlets'),
(3,7,0,10,33497,'Mana Attuned Band'),
(3,7,0,11,32247,'Ring of Captured Storms'),
(3,7,0,12,32483,'The Skull of Gul''dan'),
(3,7,0,13,33829,'Hex Shrunken Head'),
(3,7,0,14,32331,'Cloak of the Illidari Council'),
(3,7,0,15,34009,'Hammer of Judgement'),
(3,7,0,16,30909,'Antonidas''s Aegis of Rapt Concentration'),
(3,7,0,17,28248,'Totem of the Void'),
(3,7,0,18,0,'');

-- phase 3 (Sunwell) / class 7 (shaman) / tab 1 -- enhance baseGS=3499
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(3,7,1,0,31015,'Skyshatter Cover'),
(3,7,1,1,32260,'Choker of Endless Nightmares'),
(3,7,1,2,32575,'Shoulders of Lightning Reflexes'),
(3,7,1,3,0,''),
(3,7,1,4,30907,'Mail of Fevered Pursuit'),
(3,7,1,5,32346,'Boneweave Girdle'),
(3,7,1,6,31021,'Skyshatter Pants'),
(3,7,1,7,32510,'Softstep Boots of Tracking'),
(3,7,1,8,32574,'Bindings of Lightning Reflexes'),
(3,7,1,9,32234,'Fists of Mukoa'),
(3,7,1,10,29997,'Band of the Ranger-General'),
(3,7,1,11,32526,'Band of Devastation'),
(3,7,1,12,32505,'Madness of the Betrayer'),
(3,7,1,13,33831,'Berserker''s Call'),
(3,7,1,14,32323,'Shadowmoon Destroyer''s Drape'),
(3,7,1,15,32943,'Swiftsteel Bludgeon'),
(3,7,1,16,32943,'Swiftsteel Bludgeon'),
(3,7,1,17,27815,'Totem of the Astral Winds'),
(3,7,1,18,0,'');

-- phase 3 (Sunwell) / class 7 (shaman) / tab 2 -- rsham baseGS=3556
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(3,7,2,0,31012,'Skyshatter Helmet'),
(3,7,2,1,32370,'Nadina''s Pendant of Purity'),
(3,7,2,2,32579,'Living Earth Shoulders'),
(3,7,2,3,0,''),
(3,7,2,4,30887,'Golden Links of Restoration'),
(3,7,2,5,32258,'Naturalist''s Preserving Cinch'),
(3,7,2,6,31019,'Skyshatter Leggings'),
(3,7,2,7,30873,'Stillwater Boots'),
(3,7,2,8,32577,'Living Earth Bindings'),
(3,7,2,9,32275,'Spiritwalker Gauntlets'),
(3,7,2,10,32528,'Blessed Band of Karabor'),
(3,7,2,11,32528,'Blessed Band of Karabor'),
(3,7,2,12,32496,'Memento of Tyrande'),
(3,7,2,13,33828,'Tome of Diabolic Remedy'),
(3,7,2,14,32524,'Shroud of the Highborne'),
(3,7,2,15,32500,'Crystal Spire of Karabor'),
(3,7,2,16,32255,'Felstone Bulwark'),
(3,7,2,17,28523,'Totem of Healing Rains'),
(3,7,2,18,0,'');

-- phase 3 (Sunwell) / class 8 (mage) / tab 0 -- arcane baseGS=3438
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(3,8,0,0,30206,'Cowl of Tirisfal'),
(3,8,0,1,32349,'Translucent Spellthread Necklace'),
(3,8,0,2,30210,'Mantle of Tirisfal'),
(3,8,0,3,0,''),
(3,8,0,4,30196,'Robes of Tirisfal'),
(3,8,0,5,32256,'Waistwrap of Infinity'),
(3,8,0,6,30207,'Leggings of Tirisfal'),
(3,8,0,7,30894,'Blue Suede Shoes'),
(3,8,0,8,32270,'Focused Mana Bindings'),
(3,8,0,9,31055,'Gloves of the Tempest'),
(3,8,0,10,34889,'Fused Nethergon Band'),
(3,8,0,11,32247,'Ring of Captured Storms'),
(3,8,0,12,32483,'The Skull of Gul''dan'),
(3,8,0,13,30720,'Serpent-Coil Braid'),
(3,8,0,14,32331,'Cloak of the Illidari Council'),
(3,8,0,15,34540,'Vengeful Gladiator''s Battle Staff'),
(3,8,0,16,0,''),
(3,8,0,17,32343,'Wand of Prismatic Focus'),
(3,8,0,18,0,'');

-- phase 3 (Sunwell) / class 8 (mage) / tab 1 -- fire baseGS=3606
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(3,8,1,0,32525,'Cowl of the Illidari High Lord'),
(3,8,1,1,32349,'Translucent Spellthread Necklace'),
(3,8,1,2,32338,'Blood-cursed Shoulderpads'),
(3,8,1,3,0,''),
(3,8,1,4,30913,'Robes of Rhonin'),
(3,8,1,5,32256,'Waistwrap of Infinity'),
(3,8,1,6,31058,'Leggings of the Tempest'),
(3,8,1,7,30894,'Blue Suede Shoes'),
(3,8,1,8,32270,'Focused Mana Bindings'),
(3,8,1,9,31055,'Gloves of the Tempest'),
(3,8,1,10,33497,'Mana Attuned Band'),
(3,8,1,11,32247,'Ring of Captured Storms'),
(3,8,1,12,32483,'The Skull of Gul''dan'),
(3,8,1,13,33829,'Hex Shrunken Head'),
(3,8,1,14,32331,'Cloak of the Illidari Council'),
(3,8,1,15,32374,'Zhar''doom, Greatstaff of the Devourer'),
(3,8,1,16,0,''),
(3,8,1,17,32343,'Wand of Prismatic Focus'),
(3,8,1,18,0,'');

-- phase 3 (Sunwell) / class 8 (mage) / tab 2 -- frost baseGS=3582
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(3,8,2,0,32525,'Cowl of the Illidari High Lord'),
(3,8,2,1,32349,'Translucent Spellthread Necklace'),
(3,8,2,2,32338,'Blood-cursed Shoulderpads'),
(3,8,2,3,0,''),
(3,8,2,4,30913,'Robes of Rhonin'),
(3,8,2,5,30888,'Anetheron''s Noose'),
(3,8,2,6,31058,'Leggings of the Tempest'),
(3,8,2,7,30894,'Blue Suede Shoes'),
(3,8,2,8,32270,'Focused Mana Bindings'),
(3,8,2,9,31055,'Gloves of the Tempest'),
(3,8,2,10,32247,'Ring of Captured Storms'),
(3,8,2,11,34889,'Fused Nethergon Band'),
(3,8,2,12,32483,'The Skull of Gul''dan'),
(3,8,2,13,33829,'Hex Shrunken Head'),
(3,8,2,14,32331,'Cloak of the Illidari Council'),
(3,8,2,15,34540,'Vengeful Gladiator''s Battle Staff'),
(3,8,2,16,0,''),
(3,8,2,17,32343,'Wand of Prismatic Focus'),
(3,8,2,18,0,'');

-- phase 3 (Sunwell) / class 9 (warlock) / tab 0 -- affliction baseGS=3593
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(3,9,0,0,32525,'Cowl of the Illidari High Lord'),
(3,9,0,1,32349,'Translucent Spellthread Necklace'),
(3,9,0,2,32338,'Blood-cursed Shoulderpads'),
(3,9,0,3,0,''),
(3,9,0,4,30913,'Robes of Rhonin'),
(3,9,0,5,32256,'Waistwrap of Infinity'),
(3,9,0,6,30916,'Leggings of Channeled Elements'),
(3,9,0,7,30894,'Blue Suede Shoes'),
(3,9,0,8,32270,'Focused Mana Bindings'),
(3,9,0,9,31050,'Gloves of the Malefic'),
(3,9,0,10,33497,'Mana Attuned Band'),
(3,9,0,11,32247,'Ring of Captured Storms'),
(3,9,0,12,32483,'The Skull of Gul''dan'),
(3,9,0,13,33829,'Hex Shrunken Head'),
(3,9,0,14,32590,'Nethervoid Cloak'),
(3,9,0,15,32374,'Zhar''doom, Greatstaff of the Devourer'),
(3,9,0,16,0,''),
(3,9,0,17,32343,'Wand of Prismatic Focus'),
(3,9,0,18,0,'');

-- phase 3 (Sunwell) / class 9 (warlock) / tab 1 -- demonology baseGS=3593
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(3,9,1,0,32525,'Cowl of the Illidari High Lord'),
(3,9,1,1,32349,'Translucent Spellthread Necklace'),
(3,9,1,2,32338,'Blood-cursed Shoulderpads'),
(3,9,1,3,0,''),
(3,9,1,4,30913,'Robes of Rhonin'),
(3,9,1,5,32256,'Waistwrap of Infinity'),
(3,9,1,6,30916,'Leggings of Channeled Elements'),
(3,9,1,7,34919,'Boots of Incantations'),
(3,9,1,8,32270,'Focused Mana Bindings'),
(3,9,1,9,31050,'Gloves of the Malefic'),
(3,9,1,10,33497,'Mana Attuned Band'),
(3,9,1,11,32247,'Ring of Captured Storms'),
(3,9,1,12,32483,'The Skull of Gul''dan'),
(3,9,1,13,33829,'Hex Shrunken Head'),
(3,9,1,14,32590,'Nethervoid Cloak'),
(3,9,1,15,32374,'Zhar''doom, Greatstaff of the Devourer'),
(3,9,1,16,0,''),
(3,9,1,17,32343,'Wand of Prismatic Focus'),
(3,9,1,18,0,'');

-- phase 3 (Sunwell) / class 9 (warlock) / tab 2 -- destro baseGS=3578
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(3,9,2,0,31051,'Hood of the Malefic'),
(3,9,2,1,32349,'Translucent Spellthread Necklace'),
(3,9,2,2,31054,'Mantle of the Malefic'),
(3,9,2,3,0,''),
(3,9,2,4,31052,'Robe of the Malefic'),
(3,9,2,5,32256,'Waistwrap of Infinity'),
(3,9,2,6,34918,'Legwraps of Sweltering Flame'),
(3,9,2,7,30894,'Blue Suede Shoes'),
(3,9,2,8,32270,'Focused Mana Bindings'),
(3,9,2,9,31050,'Gloves of the Malefic'),
(3,9,2,10,33497,'Mana Attuned Band'),
(3,9,2,11,34889,'Fused Nethergon Band'),
(3,9,2,12,32483,'The Skull of Gul''dan'),
(3,9,2,13,33829,'Hex Shrunken Head'),
(3,9,2,14,32590,'Nethervoid Cloak'),
(3,9,2,15,32374,'Zhar''doom, Greatstaff of the Devourer'),
(3,9,2,16,0,''),
(3,9,2,17,32343,'Wand of Prismatic Focus'),
(3,9,2,18,0,'');

-- phase 3 (Sunwell) / class 11 (druid) / tab 0 -- balance
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(3,11,0,0,30233,'Nordrassil Headpiece'),
(3,11,0,1,32349,'Translucent Spellthread Necklace'),
(3,11,0,2,30235,'Nordrassil Wrath-Mantle'),
(3,11,0,3,0,''),
(3,11,0,4,30231,'Nordrassil Chestpiece'),
(3,11,0,5,30914,'Belt of the Crescent Moon'),
(3,11,0,6,30234,'Nordrassil Wrath-Kilt'),
(3,11,0,7,32352,'Naturewarden''s Treads'),
(3,11,0,8,32351,'Elunite Empowered Bracers'),
(3,11,0,9,31035,'Thunderheart Handguards'),
(3,11,0,10,32247,'Ring of Captured Storms'),
(3,11,0,11,33497,'Mana Attuned Band'),
(3,11,0,12,32483,'The Skull of Gul''dan'),
(3,11,0,13,33829,'Hex Shrunken Head'),
(3,11,0,14,32331,'Cloak of the Illidari Council'),
(3,11,0,15,32374,'Zhar''doom, Greatstaff of the Devourer'),
(3,11,0,16,0,''),
(3,11,0,17,27518,'Ivory Idol of the Moongoddess'),
(3,11,0,18,0,'');

-- phase 3 (Sunwell) / class 11 (druid) / tab 1 -- feral cat dps
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(3,11,1,0,8345,'Wolfshead Helm'),
(3,11,1,1,32260,'Choker of Endless Nightmares'),
(3,11,1,2,32377,'Mantle of Darkness'),
(3,11,1,3,0,''),
(3,11,1,4,34927,'Tunic of the Dark Hour'),
(3,11,1,5,34929,'Belt of the Silent Path'),
(3,11,1,6,34928,'Trousers of the Scryers'' Retainer'),
(3,11,1,7,30891,'Black Featherlight Boots'),
(3,11,1,8,32324,'Insidious Bands'),
(3,11,1,9,32347,'Grips of Damnation'),
(3,11,1,10,32266,'Ring of Deceitful Intent'),
(3,11,1,11,29997,'Band of the Ranger-General'),
(3,11,1,12,32505,'Madness of the Betrayer'),
(3,11,1,13,33831,'Berserker''s Call'),
(3,11,1,14,32323,'Shadowmoon Destroyer''s Drape'),
(3,11,1,15,34898,'Staff of the Forest Lord'),
(3,11,1,16,0,''),
(3,11,1,17,29390,'Everbloom Idol'),
(3,11,1,18,0,'');

-- phase 3 (Sunwell) / class 11 (druid) / tab 3 -- FERAL TANK
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(3,11,3,0,34244,'Duplicitous Guise'),
(3,11,3,1,34178,'Collar of the Pit Lord'),
(3,11,3,2,34195,'Shoulderpads of Vehemence'),
(3,11,3,3,0,''),
(3,11,3,4,34211,'Harness of Carnal Instinct'),
(3,11,3,5,35156,'Guardian''s Leather Belt'),
(3,11,3,6,31044,'Thunderheart Leggings'),
(3,11,3,7,34573,'Thunderheart Treads'),
(3,11,3,8,35169,'Guardian''s Kodohide Bracers'),
(3,11,3,9,34998,'Brutal Gladiator''s Dragonhide Gloves'),
(3,11,3,10,32261,'Band of the Abyssal Lord'),
(3,11,3,11,34888,'Ring of the Stalwart Protector'),
(3,11,3,12,35700,'Figurine - Crimson Serpent'),
(3,11,3,13,34428,'Steely Naaru Sliver'),
(3,11,3,14,34010,'Pepe''s Shroud of Pacification'),
(3,11,3,15,30883,'Pillar of Ferocity'),
(3,11,3,16,0,''),
(3,11,3,17,23198,'Idol of Brutality'),
(3,11,3,18,0,'');

-- phase 3 (Sunwell) / class 11 (druid) / tab 2 -- resto
INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(3,11,2,0,31037,'Thunderheart Helmet'),
(3,11,2,1,30018,'Lord Sanguinar''s Claim'),
(3,11,2,2,32518,'Veil of Turning Leaves'),
(3,11,2,3,0,''),
(3,11,2,4,30899,'Don Rodrigo''s Poncho'),
(3,11,2,5,33885,'Vindicator''s Kodohide Belt'),
(3,11,2,6,31045,'Thunderheart Legguards'),
(3,11,2,7,30886,'Enchanted Leather Sandals'),
(3,11,2,8,30868,'Rejuvenating Bracers'),
(3,11,2,9,31032,'Thunderheart Gloves'),
(3,11,2,10,30110,'Coral Band of the Revived'),
(3,11,2,11,29308,'Band of Eternity'),
(3,11,2,12,32496,'Memento of Tyrande'),
(3,11,2,13,33828,'Tome of Diabolic Remedy'),
(3,11,2,14,29989,'Sunshower Light Cloak'),
(3,11,2,15,30908,'Apostle of Argus'),
(3,11,2,16,0,''),
(3,11,2,17,27886,'Idol of the Emerald Queen'),
(3,11,2,18,0,'');

-- 112 loadouts x 19 slots = 2128 rows

-- Netherflame Belt's creation spell depends on a recipe with no acquisition source in this realm.
UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 28654, `item_name` = 'Malefic Girdle'
WHERE `slot` = 5 AND `item_entry` = 30460;

-- Replace items above the loadout item-level cap, conflicting quest rings,
-- and under-tier items with suitable upgrades. Arena vendors and holiday
-- rewards are valid sources. Match both prior seed versions for upgrades.
START TRANSACTION;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 23748, `item_name` = 'Ornate Khorium Rifle'
WHERE `phase` = 0 AND `slot` = 17 AND `item_entry` = 13023
  AND `class` = 1 AND `tab` = 2;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 31319, `item_name` = 'Band of Impenetrable Defenses'
WHERE `phase` = 0 AND `slot` = 11 AND `item_entry` = 29323
  AND `class` = 2 AND `tab` = 1;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 28744, `item_name` = 'Uni-Mind Headdress'
WHERE `phase` = 0 AND `slot` = 0 AND `item_entry` = 30206
  AND `class` = 8 AND `tab` = 0;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 27994, `item_name` = 'Mantle of Three Terrors'
WHERE `phase` = 0 AND `slot` = 2 AND `item_entry` = 30210
  AND `class` = 8 AND `tab` = 0;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 29504, `item_name` = 'Windscale Hood'
WHERE `phase` = 0 AND `slot` = 0 AND `item_entry` = 30233
  AND `class` = 11 AND `tab` = 0;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 28255, `item_name` = 'Lunar-Claw Pauldrons'
WHERE `phase` = 0 AND `slot` = 2 AND `item_entry` = 30235
  AND `class` = 11 AND `tab` = 0;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 27818, `item_name` = 'Starry Robes of the Crescent'
WHERE `phase` = 0 AND `slot` = 4 AND `item_entry` = 30231
  AND `class` = 11 AND `tab` = 0;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 28721, `item_name` = 'Grand Marshal''s Wyrmhide Legguards'
WHERE `phase` = 0 AND `slot` = 6 AND `item_entry` = 30234
  AND `class` = 11 AND `tab` = 0;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 35514, `item_name` = 'Frostscythe of Lord Ahune'
WHERE `phase` = 0 AND `slot` = 15 AND `item_entry` = 28633
  AND `class` = 11 AND `tab` = 0;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 28661, `item_name` = 'Mender''s Heart-Ring'
WHERE `phase` = 0 AND `slot` = 11 AND `item_entry` = 29322
  AND `class` = 11 AND `tab` = 2;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 35511, `item_name` = 'Hailstone Pendant'
WHERE `phase` = 0 AND `slot` = 1 AND `item_entry` = 29386
  AND `class` = 11 AND `tab` = 3;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 24550, `item_name` = 'Gladiator''s Greatsword'
WHERE `phase` = 1 AND `slot` = 15 AND `item_entry` = 28773
  AND `class` = 1 AND `tab` = 0;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 28772, `item_name` = 'Sunfury Bow of the Phoenix'
WHERE `phase` = 1 AND `slot` = 17 AND `item_entry` = 13023
  AND `class` = 1 AND `tab` = 2;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 28407, `item_name` = 'Elementium Band of the Sentry'
WHERE `phase` = 1 AND `slot` = 11 AND `item_entry` = 29323
  AND `class` = 2 AND `tab` = 1;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 32450, `item_name` = 'Gladiator''s Gavel'
WHERE `phase` = 1 AND `slot` = 15 AND `item_entry` = 32660
  AND `class` = 2 AND `tab` = 1;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 24557, `item_name` = 'Gladiator''s War Staff'
WHERE `phase` = 1 AND `slot` = 15 AND `item_entry` = 28633
  AND (`class`, `tab`) IN ((5,2), (8,1), (8,2), (9,0), (9,1), (9,2), (11,0));

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 28744, `item_name` = 'Uni-Mind Headdress'
WHERE `phase` = 1 AND `slot` = 0 AND `item_entry` = 30206
  AND `class` = 8 AND `tab` = 0;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 29079, `item_name` = 'Pauldrons of the Aldor'
WHERE `phase` = 1 AND `slot` = 2 AND `item_entry` = 30210
  AND `class` = 8 AND `tab` = 0;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 29093, `item_name` = 'Antlers of Malorne'
WHERE `phase` = 1 AND `slot` = 0 AND `item_entry` = 30233
  AND `class` = 11 AND `tab` = 0;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 29095, `item_name` = 'Pauldrons of Malorne'
WHERE `phase` = 1 AND `slot` = 2 AND `item_entry` = 30235
  AND `class` = 11 AND `tab` = 0;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 29091, `item_name` = 'Chestpiece of Malorne'
WHERE `phase` = 1 AND `slot` = 4 AND `item_entry` = 30231
  AND `class` = 11 AND `tab` = 0;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 29094, `item_name` = 'Britches of Malorne'
WHERE `phase` = 1 AND `slot` = 6 AND `item_entry` = 30234
  AND `class` = 11 AND `tab` = 0;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 31959, `item_name` = 'Merciless Gladiator''s Bonegrinder'
WHERE `phase` = 2 AND `slot` = 15 AND `item_entry` = 33478
  AND (`class`, `tab`) IN ((1,0), (2,2));

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 30028, `item_name` = 'Seventh Ring of the Tirisfalen'
WHERE `phase` = 2 AND `slot` = 11 AND `item_entry` = 29294
  AND `class` = 1 AND `tab` = 2;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 29949, `item_name` = 'Arcanite Steam-Pistol'
WHERE `phase` = 2 AND `slot` = 17 AND `item_entry` = 13023
  AND `class` = 1 AND `tab` = 2;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 32044, `item_name` = 'Merciless Gladiator''s Shanker'
WHERE `phase` = 2 AND `slot` = 16 AND `item_entry` = 33389
  AND `class` = 4 AND `tab` = 0;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 32055, `item_name` = 'Merciless Gladiator''s War Staff'
WHERE `phase` = 2 AND `slot` = 15 AND `item_entry` = 33494
  AND (`class`, `tab`) IN ((5,2), (8,0), (8,1), (8,2), (9,0), (9,1), (9,2), (11,0));

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 33313, `item_name` = 'Merciless Gladiator''s Barrier'
WHERE `phase` = 2 AND `slot` = 16 AND `item_entry` = 28611
  AND `class` = 7 AND `tab` = 0;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 32014, `item_name` = 'Merciless Gladiator''s Maul'
WHERE `phase` = 2 AND `slot` = 15 AND `item_entry` = 30883
  AND `class` = 11 AND `tab` = 1;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 30906, `item_name` = 'Bristleblitz Striker'
WHERE `phase` = 3 AND `slot` = 17 AND `item_entry` = 13023
  AND `class` = 1 AND `tab` = 2;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 33828, `item_name` = 'Tome of Diabolic Remedy'
WHERE `phase` = 3 AND `slot` = 13 AND `item_entry` = 23047
  AND (`class`, `tab`) IN ((2,0), (5,0), (5,1), (7,2), (11,2));

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 32342, `item_name` = 'Girdle of Mighty Resolve'
WHERE `phase` = 3 AND `slot` = 5 AND `item_entry` = 34488
  AND `class` = 2 AND `tab` = 1;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 33831, `item_name` = 'Berserker''s Call'
WHERE `phase` = 3 AND `slot` = 13 AND `item_entry` = 34472
  AND `class` = 2 AND `tab` = 2;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 32276, `item_name` = 'Flashfire Girdle'
WHERE `phase` = 3 AND `slot` = 5 AND `item_entry` = 34542
  AND `class` = 7 AND `tab` = 0;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 30720, `item_name` = 'Serpent-Coil Braid'
WHERE `phase` = 3 AND `slot` = 13 AND `item_entry` = 28223
  AND `class` = 8 AND `tab` = 0;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 34540, `item_name` = 'Vengeful Gladiator''s Battle Staff'
WHERE `phase` = 3 AND `slot` = 15 AND `item_entry` = 32374
  AND (`class`, `tab`) IN ((8,0), (8,2));

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 32256, `item_name` = 'Waistwrap of Infinity'
WHERE `phase` = 3 AND `slot` = 5 AND `item_entry` = 34541
  AND `class` = 9 AND `tab` = 2;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 30914, `item_name` = 'Belt of the Crescent Moon'
WHERE `phase` = 3 AND `slot` = 5 AND `item_entry` = 34555
  AND `class` = 11 AND `tab` = 0;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 32352, `item_name` = 'Naturewarden''s Treads'
WHERE `phase` = 3 AND `slot` = 7 AND `item_entry` = 34572
  AND `class` = 11 AND `tab` = 0;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 32351, `item_name` = 'Elunite Empowered Bracers'
WHERE `phase` = 3 AND `slot` = 8 AND `item_entry` = 34446
  AND `class` = 11 AND `tab` = 0;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 35156, `item_name` = 'Guardian''s Leather Belt'
WHERE `phase` = 3 AND `slot` = 5 AND `item_entry` = 33891
  AND `class` = 11 AND `tab` = 3;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 35169, `item_name` = 'Guardian''s Kodohide Bracers'
WHERE `phase` = 3 AND `slot` = 8 AND `item_entry` = 33887
  AND `class` = 11 AND `tab` = 3;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 34998, `item_name` = 'Brutal Gladiator''s Dragonhide Gloves'
WHERE `phase` = 3 AND `slot` = 9 AND `item_entry` = 33671
  AND `class` = 11 AND `tab` = 3;

-- Karazhan feral tanks use the same 115 item-level cap as other specs.
UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 28732, `item_name` = 'Cowl of Defiance'
WHERE `phase` = 0 AND `class` = 11 AND `tab` = 3 AND `slot` = 0 AND `item_entry` = 28796;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 32080, `item_name` = 'Mantle of Shadowy Embrace'
WHERE `phase` = 0 AND `class` = 11 AND `tab` = 3 AND `slot` = 2 AND `item_entry` = 34613;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 28601, `item_name` = 'Chestguard of the Conniver'
WHERE `phase` = 0 AND `class` = 11 AND `tab` = 3 AND `slot` = 4 AND `item_entry` = 29096;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 30257, `item_name` = 'Shattrath Leggings'
WHERE `phase` = 0 AND `class` = 11 AND `tab` = 3 AND `slot` = 6 AND `item_entry` = 29099;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 30674, `item_name` = 'Zierhut''s Lost Treads'
WHERE `phase` = 0 AND `class` = 11 AND `tab` = 3 AND `slot` = 7 AND `item_entry` = 28987;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 30644, `item_name` = 'Grips of Deftness'
WHERE `phase` = 0 AND `class` = 11 AND `tab` = 3 AND `slot` = 9 AND `item_entry` = 29097;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 28649, `item_name` = 'Garona''s Signet Ring'
WHERE `phase` = 0 AND `class` = 11 AND `tab` = 3 AND `slot` = 10 AND `item_entry` = 28792;

UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 31919, `item_name` = 'Nexus-Prince''s Ring of Balance'
WHERE `phase` = 0 AND `class` = 11 AND `tab` = 3 AND `slot` = 11 AND `item_entry` = 29278;

-- 装等四档 115/128/141/154
-- 只替换已核验的旧物品，并保留装备的槽位与专精。
CREATE TEMPORARY TABLE `bot_gear_phase_20261123` (
  `phase` TINYINT UNSIGNED, `class` TINYINT UNSIGNED, `tab` TINYINT UNSIGNED,
  `slot` TINYINT UNSIGNED, `old_entry` INT UNSIGNED, `new_entry` INT UNSIGNED,
  `new_name` VARCHAR(255), PRIMARY KEY (`phase`, `class`, `tab`, `slot`, `old_entry`)
) DEFAULT CHARSET=utf8mb4;

INSERT INTO `bot_gear_phase_20261123` VALUES
(0,11,3,0,28796,28732,'Cowl of Defiance'),
(0,11,3,2,34613,32080,'Mantle of Shadowy Embrace'),
(0,11,3,4,29096,28601,'Chestguard of the Conniver'),
(0,11,3,6,29099,30257,'Shattrath Leggings'),
(0,11,3,7,28987,30674,'Zierhut''s Lost Treads'),
(0,11,3,9,29097,30644,'Grips of Deftness'),
(0,11,3,10,28792,28649,'Garona''s Signet Ring'),
(0,11,3,11,29278,31919,'Nexus-Prince''s Ring of Balance'),
(1,1,0,0,28775,29983,'Fel-Steel Warhelm'),
(1,1,0,1,28509,30022,'Pendant of the Perilous'),
(1,1,0,5,28779,30032,'Red Belt of Battle'),
(1,1,0,7,28383,30081,'Warboots of Obliteration'),
(1,1,0,8,28795,30057,'Bracers of Eradication'),
(1,1,0,13,28288,30627,'Tsunami Talisman'),
(1,1,1,0,28775,29983,'Fel-Steel Warhelm'),
(1,1,1,1,28509,30022,'Pendant of the Perilous'),
(1,1,1,5,28779,30032,'Red Belt of Battle'),
(1,1,1,7,28383,30081,'Warboots of Obliteration'),
(1,1,1,8,28795,30057,'Bracers of Eradication'),
(1,1,1,13,28288,30627,'Tsunami Talisman'),
(1,1,2,1,28516,33296,'Brooch of Deftness'),
(1,1,2,5,31460,30096,'Girdle of the Invulnerable'),
(1,1,2,7,30641,33191,'Jungle Stompers'),
(1,1,2,8,28502,33516,'Bracers of the Ancient Phalanx'),
(1,1,2,10,27822,29294,'Band of Eternity'),
(1,1,2,11,28675,30028,'Seventh Ring of the Tirisfalen'),
(1,1,2,14,27804,29925,'Phoenix-Wing Cloak'),
(1,1,2,16,28825,33326,'Bulwark of the Amani Empire'),
(1,1,2,17,28772,30023,'Totem of the Maelstrom'),
(1,2,0,1,30726,33281,'Brooch of Nature''s Mercy'),
(1,2,0,2,28666,30084,'Pauldrons of the Argent Sentinel'),
(1,2,0,4,28662,30065,'Glowing Breastplate of Truth'),
(1,2,0,5,28733,29965,'Girdle of the Righteous Path'),
(1,2,0,7,28569,30027,'Boots of Courage Unending'),
(1,2,0,8,28512,33520,'Vambraces of the Naaru'),
(1,2,0,10,28790,29920,'Phoenix-Ring of Rebirth'),
(1,2,0,11,30736,29307,'Band of Eternity'),
(1,2,0,17,23201,30063,'Libram of Absolute Truth'),
(1,2,1,7,30641,33191,'Jungle Stompers'),
(1,2,1,8,28502,32515,'Wristguards of Determination'),
(1,2,1,10,29323,30028,'Seventh Ring of the Tirisfalen'),
(1,2,1,11,28407,30083,'Ring of Sundered Souls'),
(1,2,1,14,27550,29925,'Phoenix-Wing Cloak'),
(1,2,1,16,28606,33326,'Bulwark of the Amani Empire'),
(1,2,1,17,29388,30063,'Libram of Absolute Truth'),
(1,2,2,0,28775,29983,'Fel-Steel Warhelm'),
(1,2,2,1,28509,33296,'Brooch of Deftness'),
(1,2,2,5,28779,30032,'Red Belt of Battle'),
(1,2,2,7,28645,30081,'Warboots of Obliteration'),
(1,2,2,8,28795,30057,'Bracers of Eradication'),
(1,2,2,10,30738,30052,'Ring of Lethality'),
(1,2,2,14,30729,33590,'Cloak of Fiends'),
(1,2,2,17,27484,30063,'Libram of Absolute Truth'),
(1,3,0,2,28344,33206,'Pauldrons of Primal Fury'),
(1,3,0,7,28746,29951,'Star-Strider Boots'),
(1,3,0,8,28454,30026,'Bands of the Celestial Archer'),
(1,3,0,10,30738,30052,'Ring of Lethality'),
(1,3,0,14,28672,33590,'Cloak of Fiends'),
(1,3,1,2,28344,33206,'Pauldrons of Primal Fury'),
(1,3,1,4,34614,33328,'Arrow-fall Chestguard'),
(1,3,1,7,28746,29951,'Star-Strider Boots'),
(1,3,1,8,28454,30026,'Bands of the Celestial Archer'),
(1,3,1,10,30738,30052,'Ring of Lethality'),
(1,3,1,14,28672,33590,'Cloak of Fiends'),
(1,3,2,2,28344,33206,'Pauldrons of Primal Fury'),
(1,3,2,4,34614,33328,'Arrow-fall Chestguard'),
(1,3,2,7,28746,29951,'Star-Strider Boots'),
(1,3,2,8,28454,30026,'Bands of the Celestial Archer'),
(1,3,2,10,30738,30052,'Ring of Lethality'),
(1,3,2,14,28672,33590,'Cloak of Fiends'),
(1,4,0,5,27911,30040,'Belt of Deep Shadow'),
(1,4,0,7,28545,33222,'Nyn''jah''s Tabi Boots'),
(1,4,0,8,28514,33540,'Master Assassin Wristwraps'),
(1,4,0,9,30644,33539,'Trickster''s Stickyfingers'),
(1,4,0,10,30738,30052,'Ring of Lethality'),
(1,4,0,14,28672,33590,'Cloak of Fiends'),
(1,4,1,5,27911,30040,'Belt of Deep Shadow'),
(1,4,1,7,28545,33222,'Nyn''jah''s Tabi Boots'),
(1,4,1,8,28514,33540,'Master Assassin Wristwraps'),
(1,4,1,9,30644,33539,'Trickster''s Stickyfingers'),
(1,4,1,10,30738,30052,'Ring of Lethality'),
(1,4,1,14,28672,33590,'Cloak of Fiends'),
(1,4,2,5,27911,30040,'Belt of Deep Shadow'),
(1,4,2,6,29046,33538,'Shallow-grave Trousers'),
(1,4,2,7,28545,33222,'Nyn''jah''s Tabi Boots'),
(1,4,2,8,28514,33540,'Master Assassin Wristwraps'),
(1,4,2,9,30644,33539,'Trickster''s Stickyfingers'),
(1,4,2,10,30738,30052,'Ring of Lethality'),
(1,4,2,14,28672,33590,'Cloak of Fiends'),
(1,5,0,1,30726,33281,'Brooch of Nature''s Mercy'),
(1,5,0,5,28652,30036,'Belt of the Long Road'),
(1,5,0,7,28663,30100,'Soul-Strider Boots'),
(1,5,0,8,28511,33589,'Wristguards of Tranquil Thought'),
(1,5,0,11,28790,29920,'Phoenix-Ring of Rebirth'),
(1,5,0,14,28765,33592,'Cloak of Ancient Rituals'),
(1,5,1,1,30726,33281,'Brooch of Nature''s Mercy'),
(1,5,1,5,28652,30036,'Belt of the Long Road'),
(1,5,1,7,28663,30100,'Soul-Strider Boots'),
(1,5,1,8,28511,33589,'Wristguards of Tranquil Thought'),
(1,5,1,11,28790,29920,'Phoenix-Ring of Rebirth'),
(1,5,1,14,28765,33592,'Cloak of Ancient Rituals'),
(1,5,2,2,34607,33489,'Mantle of Ill Intent'),
(1,5,2,4,34610,33317,'Robe of Departed Spirits'),
(1,5,2,5,28799,30038,'Belt of Blasting'),
(1,5,2,6,30734,33584,'Pantaloons of Arcane Annihilation'),
(1,5,2,7,27848,33357,'Footpads of Madness'),
(1,5,2,8,34697,33588,'Runed Spell-cuffs'),
(1,5,2,9,28780,33586,'Studious Wraps'),
(1,5,2,11,28753,29922,'Band of Al''ar'),
(1,5,2,14,30735,33591,'Shadowcaster''s Drape'),
(1,7,0,4,28391,33965,'Hauberk of the Furious Elements'),
(1,7,0,5,27743,30044,'Monsoon Belt'),
(1,7,0,17,28248,30023,'Totem of the Maelstrom'),
(1,7,1,1,28509,30022,'Pendant of the Perilous'),
(1,7,1,4,34614,33328,'Arrow-fall Chestguard'),
(1,7,1,5,28656,30068,'Girdle of the Tidal Call'),
(1,7,1,7,28746,29951,'Star-Strider Boots'),
(1,7,1,8,28454,30026,'Bands of the Celestial Archer'),
(1,7,1,10,30738,30052,'Ring of Lethality'),
(1,7,1,14,30729,33590,'Cloak of Fiends'),
(1,7,1,17,27815,30023,'Totem of the Maelstrom'),
(1,7,2,1,28609,33281,'Brooch of Nature''s Mercy'),
(1,7,2,2,28631,30097,'Coral-Barbed Shoulderpads'),
(1,7,2,4,28735,29921,'Fire Crest Breastplate'),
(1,7,2,5,28567,33386,'Man''kin''do''s Belt'),
(1,7,2,7,27549,33324,'Treads of the Life Path'),
(1,7,2,8,28503,33532,'Gleaming Earthen Bracers'),
(1,7,2,9,34791,33531,'Polished Waterscale Gloves'),
(1,7,2,11,30736,29920,'Phoenix-Ring of Rebirth'),
(1,7,2,14,34702,33592,'Cloak of Ancient Rituals'),
(1,7,2,17,28523,30023,'Totem of the Maelstrom'),
(1,8,0,5,27795,30064,'Cord of Screaming Terrors'),
(1,8,0,13,35700,30720,'Serpent-Coil Braid'),
(1,8,1,0,28744,29986,'Cowl of the Grand Engineer'),
(1,8,1,2,34607,30024,'Mantle of the Elven Kings'),
(1,8,1,4,34610,33317,'Robe of Departed Spirits'),
(1,8,1,5,30673,30038,'Belt of Blasting'),
(1,8,1,6,30734,33584,'Pantaloons of Arcane Annihilation'),
(1,8,1,7,28585,33357,'Footpads of Madness'),
(1,8,1,8,27462,33588,'Runed Spell-cuffs'),
(1,8,2,0,28744,29986,'Cowl of the Grand Engineer'),
(1,8,2,2,34607,30024,'Mantle of the Elven Kings'),
(1,8,2,5,28654,33291,'Voodoo-woven Belt'),
(1,8,2,7,28585,30067,'Velvet Boots of the Guardian'),
(1,8,2,8,27462,29918,'Mindstorm Wristbands'),
(1,8,2,11,28753,29302,'Band of Eternity'),
(1,9,0,0,28744,29986,'Cowl of the Grand Engineer'),
(1,9,0,4,34610,33317,'Robe of Departed Spirits'),
(1,9,0,5,28654,30038,'Belt of Blasting'),
(1,9,0,7,28585,30050,'Boots of the Shifting Nightmare'),
(1,9,0,8,27462,33588,'Runed Spell-cuffs'),
(1,9,1,0,28744,29986,'Cowl of the Grand Engineer'),
(1,9,1,4,34610,33317,'Robe of Departed Spirits'),
(1,9,1,5,30673,30038,'Belt of Blasting'),
(1,9,1,7,28585,30050,'Boots of the Shifting Nightmare'),
(1,9,1,8,27462,33588,'Runed Spell-cuffs'),
(1,9,2,0,28744,29986,'Cowl of the Grand Engineer'),
(1,9,2,5,30673,30038,'Belt of Blasting'),
(1,9,2,7,28585,33357,'Footpads of Madness'),
(1,9,2,8,27462,33588,'Runed Spell-cuffs'),
(1,11,0,5,28446,33559,'Starfire Waistband'),
(1,11,0,7,28447,33577,'Moon-walkers'),
(1,11,0,8,28453,33578,'Armwraps of the Kaldorei Protector'),
(1,11,0,10,28753,29302,'Band of Eternity'),
(1,11,0,17,27518,30051,'Idol of the Crescent Goddess'),
(1,11,1,1,28509,33296,'Brooch of Deftness'),
(1,11,1,2,34613,33300,'Shoulderpads of Dancing Blades'),
(1,11,1,4,28601,33329,'Shadowtooth Trollskin Cuirass'),
(1,11,1,5,27911,33583,'Waistguard of the Great Beast'),
(1,11,1,6,28741,33538,'Shallow-grave Trousers'),
(1,11,1,7,28545,30060,'Boots of Effortless Striking'),
(1,11,1,8,27712,29966,'Vambraces of Ending'),
(1,11,1,9,30644,29947,'Gloves of the Searing Grip'),
(1,11,1,10,28649,29298,'Band of Eternity'),
(1,11,1,11,28757,30052,'Ring of Lethality'),
(1,11,1,12,35702,37127,'Brightbrew Charm'),
(1,11,1,14,28672,33590,'Cloak of Fiends'),
(1,11,1,17,29390,30051,'Idol of the Crescent Goddess'),
(1,11,2,1,28822,33281,'Brooch of Nature''s Mercy'),
(1,11,2,4,28600,33322,'Shimmer-pelt Vest'),
(1,11,2,5,28655,33483,'Life-step Belt'),
(1,11,2,8,34602,30062,'Grove-Bands of Remulos'),
(1,11,2,10,28763,29920,'Phoenix-Ring of Rebirth'),
(1,11,2,17,27886,30051,'Idol of the Crescent Goddess'),
(1,11,3,0,31988,28732,'Cowl of Defiance'),
(1,11,3,2,31971,33300,'Shoulderpads of Dancing Blades'),
(1,11,3,4,32252,33329,'Shadowtooth Trollskin Cuirass'),
(1,11,3,5,30106,33583,'Waistguard of the Great Beast'),
(1,11,3,6,30229,33538,'Shallow-grave Trousers'),
(1,11,3,7,30891,30060,'Boots of Effortless Striking'),
(1,11,3,8,33887,29966,'Vambraces of Ending'),
(1,11,3,9,30223,29947,'Gloves of the Searing Grip'),
(1,11,3,10,29279,29298,'Band of Eternity'),
(1,11,3,11,34888,30052,'Ring of Lethality'),
(1,11,3,13,28579,37127,'Brightbrew Charm'),
(1,11,3,14,34810,33590,'Cloak of Fiends'),
(1,11,3,15,30021,22632,'Atiesh, Greatstaff of the Guardian'),
(1,11,3,17,23198,30051,'Idol of the Crescent Goddess'),
(2,1,0,0,29983,32373,'Helm of the Illidari Shatterer'),
(2,1,0,1,30022,32260,'Choker of Endless Nightmares'),
(2,1,0,4,30102,32365,'Heartshatter Breastplate'),
(2,1,0,5,30032,30915,'Belt of Seething Fury'),
(2,1,0,6,30489,34943,'Legplates of Unending Fury'),
(2,1,0,7,30081,32345,'Dreadboots of the Legion'),
(2,1,0,8,28795,32568,'Swiftsteel Bracers'),
(2,1,0,11,28757,32335,'Unstoppable Aggressor''s Ring'),
(2,1,0,14,33590,32323,'Shadowmoon Destroyer''s Drape'),
(2,1,0,15,31959,32332,'Torch of the Damned'),
(2,1,0,17,28772,30105,'Serpent Spine Longbow'),
(2,1,1,0,29983,32373,'Helm of the Illidari Shatterer'),
(2,1,1,1,30022,32260,'Choker of Endless Nightmares'),
(2,1,1,4,30102,32365,'Heartshatter Breastplate'),
(2,1,1,5,30032,30915,'Belt of Seething Fury'),
(2,1,1,6,30489,34943,'Legplates of Unending Fury'),
(2,1,1,7,30081,32345,'Dreadboots of the Legion'),
(2,1,1,8,28795,32568,'Swiftsteel Bracers'),
(2,1,1,11,28757,32335,'Unstoppable Aggressor''s Ring'),
(2,1,1,14,33590,32323,'Shadowmoon Destroyer''s Drape'),
(2,1,1,16,30082,30865,'Tracker''s Blade'),
(2,1,1,17,28772,30105,'Serpent Spine Longbow'),
(2,1,2,1,30007,32362,'Pendant of Titans'),
(2,1,2,5,30096,32333,'Girdle of Stability'),
(2,1,2,7,30031,32268,'Myrmidon''s Treads'),
(2,1,2,8,33516,32232,'Eternium Shell Bracers'),
(2,1,2,10,29295,32261,'Band of the Abyssal Lord'),
(2,1,2,11,30028,33499,'Signet of the Last Defender'),
(2,1,2,13,37127,32501,'Shadowmoon Insignia'),
(2,1,2,14,29925,34010,'Pepe''s Shroud of Pacification'),
(2,1,2,15,33476,32254,'The Brutalizer'),
(2,1,2,16,33326,30889,'Kaz''rogal''s Hardened Heart'),
(2,1,2,17,29949,30105,'Serpent Spine Longbow'),
(2,2,0,1,33281,32370,'Nadina''s Pendant of Purity'),
(2,2,0,4,30065,34921,'Ecclesiastical Cuirass'),
(2,2,0,7,30027,32243,'Pearl Inlaid Boots'),
(2,2,0,8,33520,30862,'Blessed Adamantite Bracers'),
(2,2,0,10,29920,33498,'Signet of the Quiet Forest'),
(2,2,0,11,29306,32238,'Ring of Calming Waves'),
(2,2,0,14,29989,34012,'Shroud of the Final Stand'),
(2,2,0,15,33468,30918,'Hammer of Atonement'),
(2,2,0,16,29458,32255,'Felstone Bulwark'),
(2,2,0,17,23201,32368,'Tome of the Lightbringer'),
(2,2,1,2,33481,32250,'Pauldrons of Abyssal Fury'),
(2,2,1,4,33473,34939,'Chestplate of Stoicism'),
(2,2,1,5,30096,32342,'Girdle of Mighty Resolve'),
(2,2,1,8,32515,32279,'The Seeker''s Wristguards'),
(2,2,1,10,30028,33499,'Signet of the Last Defender'),
(2,2,1,13,35700,32501,'Shadowmoon Insignia'),
(2,2,1,17,29388,32368,'Tome of the Lightbringer'),
(2,2,2,0,29983,32373,'Helm of the Illidari Shatterer'),
(2,2,2,1,33296,32260,'Choker of Endless Nightmares'),
(2,2,2,2,33514,30866,'Blood-stained Pauldrons'),
(2,2,2,4,30102,32365,'Heartshatter Breastplate'),
(2,2,2,5,30032,32606,'Girdle of the Lightbearer'),
(2,2,2,7,30081,32345,'Dreadboots of the Legion'),
(2,2,2,11,30052,32335,'Unstoppable Aggressor''s Ring'),
(2,2,2,14,33590,32323,'Shadowmoon Destroyer''s Drape'),
(2,2,2,15,31959,32332,'Torch of the Damned'),
(2,2,2,17,27484,32368,'Tome of the Lightbringer'),
(2,3,0,1,30017,32260,'Choker of Endless Nightmares'),
(2,3,0,2,33206,32264,'Shoulders of the Hidden Predator'),
(2,3,0,5,30046,32346,'Boneweave Girdle'),
(2,3,0,7,30045,32510,'Softstep Boots of Tracking'),
(2,3,0,8,30026,32574,'Bindings of Lightning Reflexes'),
(2,3,0,10,30052,32266,'Ring of Deceitful Intent'),
(2,3,0,13,35702,32505,'Madness of the Betrayer'),
(2,3,0,14,33590,32323,'Shadowmoon Destroyer''s Drape'),
(2,3,1,1,30017,32260,'Choker of Endless Nightmares'),
(2,3,1,2,33206,32264,'Shoulders of the Hidden Predator'),
(2,3,1,4,33328,34912,'Scaled Drakeskin Chestguard'),
(2,3,1,5,30046,32346,'Boneweave Girdle'),
(2,3,1,7,30045,32510,'Softstep Boots of Tracking'),
(2,3,1,8,30026,32574,'Bindings of Lightning Reflexes'),
(2,3,1,10,30052,32266,'Ring of Deceitful Intent'),
(2,3,1,13,35702,32505,'Madness of the Betrayer'),
(2,3,1,14,33590,32323,'Shadowmoon Destroyer''s Drape'),
(2,3,2,1,30017,32260,'Choker of Endless Nightmares'),
(2,3,2,2,33206,32264,'Shoulders of the Hidden Predator'),
(2,3,2,4,33328,34912,'Scaled Drakeskin Chestguard'),
(2,3,2,5,30046,32346,'Boneweave Girdle'),
(2,3,2,7,30045,32510,'Softstep Boots of Tracking'),
(2,3,2,8,30026,32574,'Bindings of Lightning Reflexes'),
(2,3,2,10,30052,32266,'Ring of Deceitful Intent'),
(2,3,2,13,35702,32505,'Madness of the Betrayer'),
(2,3,2,14,33590,32323,'Shadowmoon Destroyer''s Drape'),
(2,4,0,1,30017,32260,'Choker of Endless Nightmares'),
(2,4,0,2,34613,32377,'Mantle of Darkness'),
(2,4,0,5,30106,32265,'Shadow-walker''s Cord'),
(2,4,0,7,33222,30891,'Black Featherlight Boots'),
(2,4,0,8,33540,32324,'Insidious Bands'),
(2,4,0,10,30052,32266,'Ring of Deceitful Intent'),
(2,4,0,13,35702,32505,'Madness of the Betrayer'),
(2,4,0,14,33590,32323,'Shadowmoon Destroyer''s Drape'),
(2,4,0,15,28768,30865,'Tracker''s Blade'),
(2,4,0,16,32044,30103,'Fang of Vashj'),
(2,4,1,1,30017,32260,'Choker of Endless Nightmares'),
(2,4,1,2,34613,32377,'Mantle of Darkness'),
(2,4,1,5,30106,32265,'Shadow-walker''s Cord'),
(2,4,1,7,33222,30891,'Black Featherlight Boots'),
(2,4,1,8,33540,32324,'Insidious Bands'),
(2,4,1,10,30052,32266,'Ring of Deceitful Intent'),
(2,4,1,13,35702,32505,'Madness of the Betrayer'),
(2,4,1,14,33590,32323,'Shadowmoon Destroyer''s Drape'),
(2,4,1,16,33214,32943,'Swiftsteel Bludgeon'),
(2,4,2,1,30017,32260,'Choker of Endless Nightmares'),
(2,4,2,2,34613,32377,'Mantle of Darkness'),
(2,4,2,4,30101,34927,'Tunic of the Dark Hour'),
(2,4,2,5,30106,32265,'Shadow-walker''s Cord'),
(2,4,2,6,33538,34928,'Trousers of the Scryers'' Retainer'),
(2,4,2,7,33222,30891,'Black Featherlight Boots'),
(2,4,2,8,33540,32324,'Insidious Bands'),
(2,4,2,9,30145,32347,'Grips of Damnation'),
(2,4,2,10,30052,32266,'Ring of Deceitful Intent'),
(2,4,2,13,35702,32505,'Madness of the Betrayer'),
(2,4,2,14,33590,32323,'Shadowmoon Destroyer''s Drape'),
(2,4,2,16,33214,32943,'Swiftsteel Bludgeon'),
(2,5,0,4,33203,34924,'Gown of Spiritual Wonder'),
(2,5,0,5,30036,30895,'Angelista''s Sash'),
(2,5,0,6,33585,34925,'Adorned Supernal Legwraps'),
(2,5,0,7,30035,30885,'Archbishop''s Slippers'),
(2,5,0,8,33589,32584,'Swiftheal Wraps'),
(2,5,0,10,30110,33498,'Signet of the Quiet Forest'),
(2,5,0,11,29290,32238,'Ring of Calming Waves'),
(2,5,0,15,29981,32344,'Staff of Immaculate Recovery'),
(2,5,0,17,30080,32363,'Naaru-Blessed Life Rod'),
(2,5,1,5,30036,30895,'Angelista''s Sash'),
(2,5,1,7,30035,30885,'Archbishop''s Slippers'),
(2,5,1,8,33589,32584,'Swiftheal Wraps'),
(2,5,1,10,30110,33498,'Signet of the Quiet Forest'),
(2,5,1,11,29290,32238,'Ring of Calming Waves'),
(2,5,1,15,29981,32344,'Staff of Immaculate Recovery'),
(2,5,1,17,30080,32363,'Naaru-Blessed Life Rod'),
(2,5,2,5,30038,32256,'Waistwrap of Infinity'),
(2,5,2,8,33588,32586,'Bracers of Nimble Thought'),
(2,5,2,9,29987,34938,'Enslaved Doomguard Soulgrips'),
(2,5,2,10,29304,33497,'Mana Attuned Band'),
(2,5,2,11,29922,32247,'Ring of Captured Storms'),
(2,5,2,14,33591,32590,'Nethervoid Cloak'),
(2,5,2,15,32055,29988,'The Nexus Key'),
(2,5,2,17,29982,32343,'Wand of Prismatic Focus'),
(2,7,0,1,33466,32349,'Translucent Spellthread Necklace'),
(2,7,0,4,33965,34933,'Hauberk of Whirling Fury'),
(2,7,0,5,30044,32276,'Flashfire Girdle'),
(2,7,0,8,32817,32259,'Bands of the Coming Storm'),
(2,7,0,10,28793,33497,'Mana Attuned Band'),
(2,7,0,11,29304,32247,'Ring of Captured Storms'),
(2,7,0,16,33313,34011,'Illidari Runeshield'),
(2,7,0,17,28248,32330,'Totem of Ancestral Guidance'),
(2,7,1,1,30017,32260,'Choker of Endless Nightmares'),
(2,7,1,2,30085,32264,'Shoulders of the Hidden Predator'),
(2,7,1,4,33328,34912,'Scaled Drakeskin Chestguard'),
(2,7,1,5,30068,32346,'Boneweave Girdle'),
(2,7,1,7,30045,32510,'Softstep Boots of Tracking'),
(2,7,1,8,30026,32574,'Bindings of Lightning Reflexes'),
(2,7,1,11,30052,32335,'Unstoppable Aggressor''s Ring'),
(2,7,1,14,33590,32323,'Shadowmoon Destroyer''s Drape'),
(2,7,1,16,29924,32943,'Swiftsteel Bludgeon'),
(2,7,1,17,27815,32330,'Totem of Ancestral Guidance'),
(2,7,2,0,33286,32241,'Helm of Soothing Currents'),
(2,7,2,5,33386,32258,'Naturalist''s Preserving Cinch'),
(2,7,2,6,29991,34931,'Runed Scales of Antiquity'),
(2,7,2,7,33324,30873,'Stillwater Boots'),
(2,7,2,8,33532,32577,'Living Earth Bindings'),
(2,7,2,9,30165,32275,'Spiritwalker Gauntlets'),
(2,7,2,10,28763,33498,'Signet of the Quiet Forest'),
(2,7,2,11,29306,34890,'Anveena''s Touch'),
(2,7,2,16,29458,32255,'Felstone Bulwark'),
(2,7,2,17,28523,32330,'Totem of Ancestral Guidance'),
(2,8,0,1,30015,32349,'Translucent Spellthread Necklace'),
(2,8,0,7,30037,30894,'Blue Suede Shoes'),
(2,8,0,8,33588,32270,'Focused Mana Bindings'),
(2,8,0,10,28793,34889,'Fused Nethergon Band'),
(2,8,0,11,29304,32247,'Ring of Captured Storms'),
(2,8,0,17,29982,32343,'Wand of Prismatic Focus'),
(2,8,1,1,33466,32349,'Translucent Spellthread Necklace'),
(2,8,1,2,30024,32338,'Blood-cursed Shoulderpads'),
(2,8,1,6,30207,30916,'Leggings of Channeled Elements'),
(2,8,1,7,30037,30894,'Blue Suede Shoes'),
(2,8,1,8,33588,32270,'Focused Mana Bindings'),
(2,8,1,9,29987,34938,'Enslaved Doomguard Soulgrips'),
(2,8,1,10,28793,33497,'Mana Attuned Band'),
(2,8,1,11,29304,32247,'Ring of Captured Storms'),
(2,8,2,1,30015,32349,'Translucent Spellthread Necklace'),
(2,8,2,2,30024,32338,'Blood-cursed Shoulderpads'),
(2,8,2,6,30207,30916,'Leggings of Channeled Elements'),
(2,8,2,8,29918,32270,'Focused Mana Bindings'),
(2,8,2,9,29987,34938,'Enslaved Doomguard Soulgrips'),
(2,8,2,10,29304,32247,'Ring of Captured Storms'),
(2,8,2,11,28793,34889,'Fused Nethergon Band'),
(2,8,2,14,28766,32331,'Cloak of the Illidari Council'),
(2,9,0,1,33466,32349,'Translucent Spellthread Necklace'),
(2,9,0,2,30024,32338,'Blood-cursed Shoulderpads'),
(2,9,0,4,30107,34917,'Shroud of the Lore`nial'),
(2,9,0,6,30213,30916,'Leggings of Channeled Elements'),
(2,9,0,8,33588,32270,'Focused Mana Bindings'),
(2,9,0,10,28793,33497,'Mana Attuned Band'),
(2,9,0,11,29304,32247,'Ring of Captured Storms'),
(2,9,0,14,28766,32590,'Nethervoid Cloak'),
(2,9,1,1,33466,32349,'Translucent Spellthread Necklace'),
(2,9,1,2,30024,32338,'Blood-cursed Shoulderpads'),
(2,9,1,4,30107,34917,'Shroud of the Lore`nial'),
(2,9,1,6,30213,30916,'Leggings of Channeled Elements'),
(2,9,1,7,30050,34919,'Boots of Incantations'),
(2,9,1,8,33588,32270,'Focused Mana Bindings'),
(2,9,1,10,28793,33497,'Mana Attuned Band'),
(2,9,1,11,29304,32247,'Ring of Captured Storms'),
(2,9,1,14,28766,32590,'Nethervoid Cloak'),
(2,9,2,1,33466,32349,'Translucent Spellthread Necklace'),
(2,9,2,2,30024,32338,'Blood-cursed Shoulderpads'),
(2,9,2,4,30107,34917,'Shroud of the Lore`nial'),
(2,9,2,6,30213,34918,'Legwraps of Sweltering Flame'),
(2,9,2,7,30037,30894,'Blue Suede Shoes'),
(2,9,2,8,33588,32270,'Focused Mana Bindings'),
(2,9,2,10,28793,33497,'Mana Attuned Band'),
(2,9,2,11,29304,34889,'Fused Nethergon Band'),
(2,9,2,17,29982,32343,'Wand of Prismatic Focus'),
(2,11,0,1,30015,32349,'Translucent Spellthread Necklace'),
(2,11,0,5,33559,30914,'Belt of the Crescent Moon'),
(2,11,0,7,33577,32352,'Naturewarden''s Treads'),
(2,11,0,8,33578,32351,'Elunite Empowered Bracers'),
(2,11,0,10,29304,32247,'Ring of Captured Storms'),
(2,11,0,11,30109,33497,'Mana Attuned Band'),
(2,11,0,14,29992,32331,'Cloak of the Illidari Council'),
(2,11,0,15,32055,29988,'The Nexus Key'),
(2,11,0,17,27518,32257,'Idol of the White Stag'),
(2,11,1,4,30101,34927,'Tunic of the Dark Hour'),
(2,11,1,6,29995,34928,'Trousers of the Scryers'' Retainer'),
(2,11,1,7,33222,30891,'Black Featherlight Boots'),
(2,11,1,8,33540,32580,'Swiftstrike Bracers'),
(2,11,1,10,30052,32266,'Ring of Deceitful Intent'),
(2,11,1,11,29997,33496,'Signet of Primal Wrath'),
(2,11,1,13,35702,32505,'Madness of the Betrayer'),
(2,11,1,17,29390,32257,'Idol of the White Stag'),
(2,11,2,2,30111,32518,'Veil of Turning Leaves'),
(2,11,2,4,33322,30899,'Don Rodrigo''s Poncho'),
(2,11,2,7,30092,30886,'Enchanted Leather Sandals'),
(2,11,2,8,30062,30868,'Rejuvenating Bracers'),
(2,11,2,11,29920,34890,'Anveena''s Touch'),
(2,11,2,15,29981,32344,'Staff of Immaculate Recovery'),
(2,11,2,17,27886,32257,'Idol of the White Stag'),
(2,11,3,0,33672,33479,'Grimgrin Faceguard'),
(2,11,3,2,33674,33300,'Shoulderpads of Dancing Blades'),
(2,11,3,4,33675,34927,'Tunic of the Dark Hour'),
(2,11,3,6,31044,34928,'Trousers of the Scryers'' Retainer'),
(2,11,3,8,33580,32580,'Swiftstrike Bracers'),
(2,11,3,9,33671,29947,'Gloves of the Searing Grip'),
(2,11,3,10,34706,32266,'Ring of Deceitful Intent'),
(2,11,3,11,29279,33496,'Signet of Primal Wrath'),
(2,11,3,13,28579,32505,'Madness of the Betrayer'),
(2,11,3,17,23198,32257,'Idol of the White Stag'),
(3,1,0,5,30915,34546,'Onslaught Belt'),
(3,1,0,7,32345,34569,'Onslaught Treads'),
(3,1,0,8,32568,34441,'Onslaught Bracers'),
(3,1,1,5,30915,34546,'Onslaught Belt'),
(3,1,1,7,32345,34569,'Onslaught Treads'),
(3,1,1,8,32568,34441,'Onslaught Bracers'),
(3,1,1,15,30865,34165,'Fang of Kalecgos'),
(3,1,1,16,32369,34165,'Fang of Kalecgos'),
(3,1,2,1,32362,34178,'Collar of the Pit Lord'),
(3,1,2,5,32333,34547,'Onslaught Waistguard'),
(3,1,2,7,32268,34568,'Onslaught Boots'),
(3,1,2,8,32232,34442,'Onslaught Wristguards'),
(3,1,2,10,29296,34213,'Ring of Hardened Resolve'),
(3,1,2,11,32261,29297,'Band of the Eternal Defender'),
(3,1,2,13,32505,34428,'Steely Naaru Sliver'),
(3,1,2,14,34010,34190,'Crimson Paragon''s Cover'),
(3,1,2,17,30906,34196,'Golden Bow of Quel''Thalas'),
(3,2,0,5,34923,34487,'Lightbringer Belt'),
(3,2,0,7,32243,34559,'Lightbringer Treads'),
(3,2,0,8,30862,34432,'Lightbringer Bracers'),
(3,2,0,10,32528,34166,'Band of Lucent Beams'),
(3,2,0,12,32496,34430,'Glimmering Naaru Sliver'),
(3,2,0,14,32524,34205,'Shroud of Redeemed Souls'),
(3,2,0,15,32500,34199,'Archon''s Gavel'),
(3,2,0,16,32255,34231,'Aegis of Angelic Fortune'),
(3,2,1,5,32342,34488,'Lightbringer Waistguard'),
(3,2,1,11,29296,34213,'Ring of Hardened Resolve'),
(3,2,1,14,34010,34190,'Crimson Paragon''s Cover'),
(3,2,2,5,32606,34485,'Lightbringer Girdle'),
(3,2,2,7,32345,34561,'Lightbringer Boots'),
(3,2,2,8,32568,34431,'Lightbringer Bands'),
(3,2,2,12,32505,34428,'Steely Naaru Sliver'),
(3,3,0,1,32260,34177,'Clutch of Demise'),
(3,3,0,5,32346,34549,'Gronnstalker''s Belt'),
(3,3,0,7,32510,34570,'Gronnstalker''s Boots'),
(3,3,0,12,32505,34427,'Blackened Naaru Sliver'),
(3,3,1,1,32260,34177,'Clutch of Demise'),
(3,3,1,5,32346,34549,'Gronnstalker''s Belt'),
(3,3,1,7,32510,34570,'Gronnstalker''s Boots'),
(3,3,1,12,32505,34427,'Blackened Naaru Sliver'),
(3,3,2,1,32260,34177,'Clutch of Demise'),
(3,3,2,5,32346,34549,'Gronnstalker''s Belt'),
(3,3,2,7,32510,34570,'Gronnstalker''s Boots'),
(3,3,2,12,32505,34427,'Blackened Naaru Sliver'),
(3,4,0,1,32260,34177,'Clutch of Demise'),
(3,4,0,5,32265,34558,'Slayer''s Belt'),
(3,4,0,7,30891,34575,'Slayer''s Boots'),
(3,4,0,8,32324,34448,'Slayer''s Bracers'),
(3,4,0,12,32505,34428,'Steely Naaru Sliver'),
(3,4,0,15,30865,34165,'Fang of Kalecgos'),
(3,4,0,16,30103,34165,'Fang of Kalecgos'),
(3,4,1,1,32260,34177,'Clutch of Demise'),
(3,4,1,5,32265,34558,'Slayer''s Belt'),
(3,4,1,7,30891,34575,'Slayer''s Boots'),
(3,4,1,8,32324,34448,'Slayer''s Bracers'),
(3,4,1,12,32505,34428,'Steely Naaru Sliver'),
(3,4,2,1,32260,34177,'Clutch of Demise'),
(3,4,2,5,32265,34558,'Slayer''s Belt'),
(3,4,2,7,30891,34575,'Slayer''s Boots'),
(3,4,2,8,32324,34448,'Slayer''s Bracers'),
(3,4,2,12,32505,34428,'Steely Naaru Sliver'),
(3,4,2,16,34950,34203,'Grip of Mannoroth'),
(3,5,0,4,34924,34233,'Robes of Faltered Light'),
(3,5,0,5,30895,34527,'Belt of Absolution'),
(3,5,0,7,30885,34562,'Boots of Absolution'),
(3,5,0,8,32584,34435,'Cuffs of Absolution'),
(3,5,0,12,32496,34430,'Glimmering Naaru Sliver'),
(3,5,0,17,32363,34348,'Wand of Cleansing Light'),
(3,5,1,5,30895,34527,'Belt of Absolution'),
(3,5,1,7,30885,34562,'Boots of Absolution'),
(3,5,1,8,32584,34435,'Cuffs of Absolution'),
(3,5,1,12,32496,34430,'Glimmering Naaru Sliver'),
(3,5,1,17,32363,34348,'Wand of Cleansing Light'),
(3,5,2,1,32349,34204,'Amulet of Unfettered Magics'),
(3,5,2,7,30894,34563,'Treads of Absolution'),
(3,5,2,8,32586,34434,'Bracers of Absolution'),
(3,5,2,10,32527,34230,'Ring of Omnipotence'),
(3,5,2,17,32343,34347,'Wand of the Demonsoul'),
(3,7,0,1,32349,34204,'Amulet of Unfettered Magics'),
(3,7,0,5,32276,34542,'Skyshatter Cord'),
(3,7,0,7,32242,34566,'Skyshatter Treads'),
(3,7,0,8,32259,34437,'Skyshatter Bands'),
(3,7,0,15,34009,35014,'Brutal Gladiator''s Gavel'),
(3,7,1,1,32260,34177,'Clutch of Demise'),
(3,7,1,5,32346,34545,'Skyshatter Girdle'),
(3,7,1,7,32510,34567,'Skyshatter Greaves'),
(3,7,1,8,32574,34439,'Skyshatter Wristguards'),
(3,7,1,12,32505,34428,'Steely Naaru Sliver'),
(3,7,2,1,32370,37929,'Guardian''s Pendant of Reprieve'),
(3,7,2,5,32258,34543,'Skyshatter Belt'),
(3,7,2,7,30873,34565,'Skyshatter Boots'),
(3,7,2,12,32496,34430,'Glimmering Naaru Sliver'),
(3,7,2,13,33828,34429,'Shifting Naaru Sliver'),
(3,7,2,15,32500,34199,'Archon''s Gavel'),
(3,7,2,16,32255,34231,'Aegis of Angelic Fortune'),
(3,8,0,1,32349,34204,'Amulet of Unfettered Magics'),
(3,8,0,5,32256,34557,'Belt of the Tempest'),
(3,8,0,15,34540,34987,'Brutal Gladiator''s Battle Staff'),
(3,8,1,1,32349,34204,'Amulet of Unfettered Magics'),
(3,8,1,5,32256,34557,'Belt of the Tempest'),
(3,8,1,7,30894,34574,'Boots of the Tempest'),
(3,8,1,8,32270,34447,'Bracers of the Tempest'),
(3,8,1,11,32247,34230,'Ring of Omnipotence'),
(3,8,1,15,32374,34987,'Brutal Gladiator''s Battle Staff'),
(3,8,2,5,30888,34557,'Belt of the Tempest'),
(3,8,2,7,30894,34574,'Boots of the Tempest'),
(3,8,2,15,34540,34987,'Brutal Gladiator''s Battle Staff'),
(3,9,0,1,32349,34204,'Amulet of Unfettered Magics'),
(3,9,0,5,32256,34541,'Belt of the Malefic'),
(3,9,0,7,30894,34564,'Boots of the Malefic'),
(3,9,0,15,32374,34987,'Brutal Gladiator''s Battle Staff'),
(3,9,1,1,32349,34204,'Amulet of Unfettered Magics'),
(3,9,1,5,32256,34541,'Belt of the Malefic'),
(3,9,1,7,34919,34564,'Boots of the Malefic'),
(3,9,1,15,32374,34987,'Brutal Gladiator''s Battle Staff'),
(3,9,2,1,32349,34204,'Amulet of Unfettered Magics'),
(3,9,2,5,32256,34541,'Belt of the Malefic'),
(3,9,2,7,30894,34564,'Boots of the Malefic'),
(3,9,2,15,32374,34987,'Brutal Gladiator''s Battle Staff'),
(3,11,0,1,32349,34204,'Amulet of Unfettered Magics'),
(3,11,0,5,30914,34555,'Thunderheart Cord'),
(3,11,0,7,32352,34572,'Thunderheart Footwraps'),
(3,11,0,8,32351,34446,'Thunderheart Bands'),
(3,11,0,10,32247,34230,'Ring of Omnipotence'),
(3,11,0,15,32374,34987,'Brutal Gladiator''s Battle Staff'),
(3,11,1,1,32260,34178,'Collar of the Pit Lord'),
(3,11,1,11,29997,29301,'Band of the Eternal Champion'),
(3,11,1,12,32505,34428,'Steely Naaru Sliver'),
(3,11,1,14,32323,34190,'Crimson Paragon''s Cover'),
(3,11,1,15,34898,34198,'Stanchion of Primal Instinct'),
(3,11,2,5,33885,34554,'Thunderheart Belt'),
(3,11,2,7,30886,34571,'Thunderheart Boots'),
(3,11,2,8,30868,34445,'Thunderheart Bracers'),
(3,11,2,10,30110,35733,'Ring of Harmonic Beauty'),
(3,11,2,11,29308,35733,'Ring of Harmonic Beauty'),
(3,11,2,12,32496,34430,'Glimmering Naaru Sliver'),
(3,11,2,14,29989,34205,'Shroud of Redeemed Souls'),
(3,11,3,0,34244,33479,'Grimgrin Faceguard'),
(3,11,3,2,34195,33300,'Shoulderpads of Dancing Blades'),
(3,11,3,4,34211,34927,'Tunic of the Dark Hour'),
(3,11,3,5,35156,30106,'Belt of One-Hundred Deaths'),
(3,11,3,9,34998,29947,'Gloves of the Searing Grip'),
(3,11,3,10,32261,29301,'Band of the Eternal Champion'),
(3,11,3,11,34888,34213,'Ring of Hardened Resolve'),
(3,11,3,12,35700,34427,'Blackened Naaru Sliver'),
(3,11,3,14,34010,34190,'Crimson Paragon''s Cover'),
(3,11,3,15,30883,34198,'Stanchion of Primal Instinct');

UPDATE `ai_playerbot_fixed_gear` AS gear
JOIN `bot_gear_phase_20261123` AS replacement
  ON replacement.phase = gear.phase AND replacement.class = gear.class
 AND replacement.tab = gear.tab AND replacement.slot = gear.slot AND replacement.old_entry = gear.item_entry
SET gear.item_entry = replacement.new_entry, gear.item_name = replacement.new_name;
DROP TEMPORARY TABLE `bot_gear_phase_20261123`;

-- Fixed Bot gear uses only 2- or 4-piece sets. Bear loadouts prioritize armor and survival.

UPDATE ai_playerbot_fixed_gear SET item_entry = 27839, item_name = 'Legplates of the Righteous'
WHERE phase = 0 AND class = 2 AND tab = 1 AND slot = 6 AND item_entry = 23518;
UPDATE ai_playerbot_fixed_gear SET item_entry = 19372, item_name = 'Helm of Endless Rage'
WHERE phase = 0 AND class = 2 AND tab = 2 AND slot = 0 AND item_entry = 23521;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27875, item_name = 'Hallowed Trousers'
WHERE phase = 0 AND class = 5 AND tab = 0 AND slot = 6 AND item_entry = 31343;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27875, item_name = 'Hallowed Trousers'
WHERE phase = 0 AND class = 5 AND tab = 1 AND slot = 6 AND item_entry = 31343;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27948, item_name = 'Trousers of Oblivion'
WHERE phase = 0 AND class = 8 AND tab = 0 AND slot = 6 AND item_entry = 24262;
UPDATE ai_playerbot_fixed_gear SET item_entry = 24266, item_name = 'Spellstrike Hood'
WHERE phase = 0 AND class = 8 AND tab = 1 AND slot = 0 AND item_entry = 28744;
UPDATE ai_playerbot_fixed_gear SET item_entry = 24266, item_name = 'Spellstrike Hood'
WHERE phase = 0 AND class = 8 AND tab = 2 AND slot = 0 AND item_entry = 28744;
UPDATE ai_playerbot_fixed_gear SET item_entry = 24266, item_name = 'Spellstrike Hood'
WHERE phase = 0 AND class = 9 AND tab = 0 AND slot = 0 AND item_entry = 28744;
UPDATE ai_playerbot_fixed_gear SET item_entry = 24266, item_name = 'Spellstrike Hood'
WHERE phase = 0 AND class = 9 AND tab = 1 AND slot = 0 AND item_entry = 28744;
UPDATE ai_playerbot_fixed_gear SET item_entry = 24266, item_name = 'Spellstrike Hood'
WHERE phase = 0 AND class = 9 AND tab = 2 AND slot = 0 AND item_entry = 28744;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29314, item_name = 'Leggings of the Third Coin'
WHERE phase = 0 AND class = 11 AND tab = 0 AND slot = 6 AND item_entry = 28721;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29502, item_name = 'Cobrascale Hood'
WHERE phase = 0 AND class = 11 AND tab = 3 AND slot = 0 AND item_entry = 28732;
UPDATE ai_playerbot_fixed_gear SET item_entry = 24106, item_name = 'Thick Felsteel Necklace'
WHERE phase = 0 AND class = 11 AND tab = 3 AND slot = 1 AND item_entry = 35511;
UPDATE ai_playerbot_fixed_gear SET item_entry = 25689, item_name = 'Heavy Clefthoof Vest'
WHERE phase = 0 AND class = 11 AND tab = 3 AND slot = 4 AND item_entry = 28601;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29264, item_name = 'Tree-Mender''s Belt'
WHERE phase = 0 AND class = 11 AND tab = 3 AND slot = 5 AND item_entry = 29247;
UPDATE ai_playerbot_fixed_gear SET item_entry = 25690, item_name = 'Heavy Clefthoof Leggings'
WHERE phase = 0 AND class = 11 AND tab = 3 AND slot = 6 AND item_entry = 30257;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30944, item_name = 'Umberhowl''s Collar'
WHERE phase = 0 AND class = 11 AND tab = 3 AND slot = 8 AND item_entry = 28171;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30943, item_name = 'Verdant Gloves'
WHERE phase = 0 AND class = 11 AND tab = 3 AND slot = 9 AND item_entry = 30644;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29277, item_name = 'Violet Signet'
WHERE phase = 0 AND class = 11 AND tab = 3 AND slot = 10 AND item_entry = 28649;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29384, item_name = 'Ring of Unyielding Force'
WHERE phase = 0 AND class = 11 AND tab = 3 AND slot = 11 AND item_entry = 31919;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34473, item_name = 'Commendation of Kael''thas'
WHERE phase = 0 AND class = 11 AND tab = 3 AND slot = 13 AND item_entry = 28579;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31186, item_name = 'Braxxis'' Staff of Slumber'
WHERE phase = 0 AND class = 11 AND tab = 3 AND slot = 15 AND item_entry = 28658;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31371, item_name = 'Iceguard Helm'
WHERE phase = 1 AND class = 1 AND tab = 2 AND slot = 0 AND item_entry = 29011;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29062, item_name = 'Justicar Chestpiece'
WHERE phase = 1 AND class = 2 AND tab = 0 AND slot = 4 AND item_entry = 30065;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29049, item_name = 'Light-Collar of the Incarnate'
WHERE phase = 1 AND class = 5 AND tab = 0 AND slot = 0 AND item_entry = 28756;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29049, item_name = 'Light-Collar of the Incarnate'
WHERE phase = 1 AND class = 5 AND tab = 1 AND slot = 0 AND item_entry = 28756;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29033, item_name = 'Cyclone Chestguard'
WHERE phase = 1 AND class = 7 AND tab = 0 AND slot = 4 AND item_entry = 33965;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33530, item_name = 'Natural Life Leggings'
WHERE phase = 1 AND class = 7 AND tab = 2 AND slot = 6 AND item_entry = 29030;
UPDATE ai_playerbot_fixed_gear SET item_entry = 21585, item_name = 'Dark Storm Gauntlets'
WHERE phase = 1 AND class = 8 AND tab = 0 AND slot = 9 AND item_entry = 27537;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28780, item_name = 'Soul-Eater''s Handwraps'
WHERE phase = 1 AND class = 8 AND tab = 1 AND slot = 9 AND item_entry = 29080;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31149, item_name = 'Gloves of Pandemonium'
WHERE phase = 1 AND class = 8 AND tab = 2 AND slot = 9 AND item_entry = 29080;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28968, item_name = 'Voidheart Gloves'
WHERE phase = 1 AND class = 9 AND tab = 2 AND slot = 9 AND item_entry = 30725;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29504, item_name = 'Windscale Hood'
WHERE phase = 1 AND class = 11 AND tab = 0 AND slot = 0 AND item_entry = 29093;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29086, item_name = 'Crown of Malorne'
WHERE phase = 1 AND class = 11 AND tab = 2 AND slot = 0 AND item_entry = 28803;
UPDATE ai_playerbot_fixed_gear SET item_entry = 24106, item_name = 'Thick Felsteel Necklace'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 1 AND item_entry = 33296;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33579, item_name = 'Vestments of Hibernation'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 4 AND item_entry = 33329;
UPDATE ai_playerbot_fixed_gear SET item_entry = 25690, item_name = 'Heavy Clefthoof Leggings'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 6 AND item_entry = 33538;
UPDATE ai_playerbot_fixed_gear SET item_entry = 25691, item_name = 'Heavy Clefthoof Boots'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 7 AND item_entry = 30060;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30944, item_name = 'Umberhowl''s Collar'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 8 AND item_entry = 29966;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30943, item_name = 'Verdant Gloves'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 9 AND item_entry = 29947;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29384, item_name = 'Ring of Unyielding Force'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 10 AND item_entry = 29298;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29278, item_name = 'Violet Signet'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 11 AND item_entry = 30052;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34473, item_name = 'Commendation of Kael''thas'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 12 AND item_entry = 34472;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32658, item_name = 'Badge of Tenacity'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 13 AND item_entry = 37127;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34810, item_name = 'Cloak of Blade Turning'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 14 AND item_entry = 33590;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29359, item_name = 'Feral Staff of Lashing'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 15 AND item_entry = 22632;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30134, item_name = 'Crystalforge Chestpiece'
WHERE phase = 2 AND class = 2 AND tab = 0 AND slot = 4 AND item_entry = 34921;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30139, item_name = 'Rift Stalker Hauberk'
WHERE phase = 2 AND class = 3 AND tab = 1 AND slot = 4 AND item_entry = 34912;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30139, item_name = 'Rift Stalker Hauberk'
WHERE phase = 2 AND class = 3 AND tab = 2 AND slot = 4 AND item_entry = 34912;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27410, item_name = 'Collar of Command'
WHERE phase = 2 AND class = 5 AND tab = 1 AND slot = 0 AND item_entry = 30152;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30169, item_name = 'Cataclysm Chestpiece'
WHERE phase = 2 AND class = 7 AND tab = 0 AND slot = 4 AND item_entry = 34933;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30185, item_name = 'Cataclysm Chestplate'
WHERE phase = 2 AND class = 7 AND tab = 1 AND slot = 4 AND item_entry = 34912;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27488, item_name = 'Mage-Collar of the Firestorm'
WHERE phase = 2 AND class = 8 AND tab = 0 AND slot = 0 AND item_entry = 30206;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34903, item_name = 'Embrace of Starlight'
WHERE phase = 2 AND class = 11 AND tab = 0 AND slot = 4 AND item_entry = 30231;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30221, item_name = 'Nordrassil Life-Mantle'
WHERE phase = 2 AND class = 11 AND tab = 2 AND slot = 2 AND item_entry = 32518;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30099, item_name = 'Frayed Tether of the Drowned'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 1 AND item_entry = 33296;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33583, item_name = 'Waistguard of the Great Beast'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 5 AND item_entry = 30106;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30898, item_name = 'Shady Dealer''s Pantaloons'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 6 AND item_entry = 34928;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30674, item_name = 'Zierhut''s Lost Treads'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 7 AND item_entry = 32593;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33887, item_name = 'Vindicator''s Kodohide Bracers'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 8 AND item_entry = 32580;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30943, item_name = 'Verdant Gloves'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 9 AND item_entry = 29947;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34888, item_name = 'Ring of the Stalwart Protector'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 10 AND item_entry = 32266;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29279, item_name = 'Violet Signet of the Great Protector'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 11 AND item_entry = 33496;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32658, item_name = 'Badge of Tenacity'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 12 AND item_entry = 34472;
UPDATE ai_playerbot_fixed_gear SET item_entry = 25829, item_name = 'Talisman of the Alliance'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 13 AND item_entry = 32505;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34810, item_name = 'Cloak of Blade Turning'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 14 AND item_entry = 34010;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30969, item_name = 'Onslaught Gauntlets'
WHERE phase = 3 AND class = 1 AND tab = 0 AND slot = 9 AND item_entry = 32608;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30969, item_name = 'Onslaught Gauntlets'
WHERE phase = 3 AND class = 1 AND tab = 1 AND slot = 9 AND item_entry = 32608;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33327, item_name = 'Mask of Introspection'
WHERE phase = 3 AND class = 2 AND tab = 0 AND slot = 0 AND item_entry = 30988;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34922, item_name = 'Greaves of Pacification'
WHERE phase = 3 AND class = 2 AND tab = 0 AND slot = 6 AND item_entry = 30994;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32243, item_name = 'Pearl Inlaid Boots'
WHERE phase = 3 AND class = 2 AND tab = 0 AND slot = 7 AND item_entry = 34559;
UPDATE ai_playerbot_fixed_gear SET item_entry = 23535, item_name = 'Helm of the Stalwart Defender'
WHERE phase = 3 AND class = 2 AND tab = 1 AND slot = 0 AND item_entry = 30987;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30982, item_name = 'Lightbringer Gauntlets'
WHERE phase = 3 AND class = 2 AND tab = 2 AND slot = 9 AND item_entry = 32608;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31030, item_name = 'Slayer''s Shoulderpads'
WHERE phase = 3 AND class = 4 AND tab = 0 AND slot = 2 AND item_entry = 32581;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31030, item_name = 'Slayer''s Shoulderpads'
WHERE phase = 3 AND class = 4 AND tab = 1 AND slot = 2 AND item_entry = 32581;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31026, item_name = 'Slayer''s Handguards'
WHERE phase = 3 AND class = 4 AND tab = 2 AND slot = 9 AND item_entry = 32347;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31069, item_name = 'Mantle of Absolution'
WHERE phase = 3 AND class = 5 AND tab = 1 AND slot = 2 AND item_entry = 32585;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33498, item_name = 'Signet of the Quiet Forest'
WHERE phase = 3 AND class = 5 AND tab = 1 AND slot = 11 AND item_entry = 32528;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34528, item_name = 'Cord of Absolution'
WHERE phase = 3 AND class = 5 AND tab = 2 AND slot = 5 AND item_entry = 32256;
UPDATE ai_playerbot_fixed_gear SET item_entry = 12549, item_name = 'Braincage'
WHERE phase = 3 AND class = 7 AND tab = 0 AND slot = 0 AND item_entry = 31014;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31294, item_name = 'Pauldrons of Surging Mana'
WHERE phase = 3 AND class = 7 AND tab = 0 AND slot = 2 AND item_entry = 31023;
UPDATE ai_playerbot_fixed_gear SET item_entry = 24357, item_name = 'Vest of Living Lightning'
WHERE phase = 3 AND class = 7 AND tab = 0 AND slot = 4 AND item_entry = 31017;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29244, item_name = 'Wave-Song Girdle'
WHERE phase = 3 AND class = 7 AND tab = 0 AND slot = 5 AND item_entry = 34542;
UPDATE ai_playerbot_fixed_gear SET item_entry = 25683, item_name = 'Stylin'' Crimson Hat'
WHERE phase = 3 AND class = 7 AND tab = 1 AND slot = 0 AND item_entry = 31015;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29241, item_name = 'Belt of Depravity'
WHERE phase = 3 AND class = 8 AND tab = 1 AND slot = 5 AND item_entry = 34557;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34436, item_name = 'Bracers of the Malefic'
WHERE phase = 3 AND class = 9 AND tab = 0 AND slot = 8 AND item_entry = 32270;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34436, item_name = 'Bracers of the Malefic'
WHERE phase = 3 AND class = 9 AND tab = 1 AND slot = 8 AND item_entry = 32270;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27466, item_name = 'Headdress of Alacrity'
WHERE phase = 3 AND class = 9 AND tab = 2 AND slot = 0 AND item_entry = 31051;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34607, item_name = 'Fel-tinged Mantle'
WHERE phase = 3 AND class = 9 AND tab = 2 AND slot = 2 AND item_entry = 31054;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30868, item_name = 'Rejuvenating Bracers'
WHERE phase = 3 AND class = 11 AND tab = 2 AND slot = 8 AND item_entry = 34445;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34351, item_name = 'Tranquil Majesty Wraps'
WHERE phase = 3 AND class = 11 AND tab = 2 AND slot = 9 AND item_entry = 31032;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30110, item_name = 'Coral Band of the Revived'
WHERE phase = 3 AND class = 11 AND tab = 2 AND slot = 11 AND item_entry = 35733;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33583, item_name = 'Waistguard of the Great Beast'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 5 AND item_entry = 30106;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30898, item_name = 'Shady Dealer''s Pantaloons'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 6 AND item_entry = 31044;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30674, item_name = 'Zierhut''s Lost Treads'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 7 AND item_entry = 34573;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30944, item_name = 'Umberhowl''s Collar'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 8 AND item_entry = 35169;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30943, item_name = 'Verdant Gloves'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 9 AND item_entry = 29947;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29279, item_name = 'Violet Signet of the Great Protector'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 10 AND item_entry = 29301;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32658, item_name = 'Badge of Tenacity'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 12 AND item_entry = 34427;
UPDATE ai_playerbot_fixed_gear SET item_entry = 25829, item_name = 'Talisman of the Alliance'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 13 AND item_entry = 34428;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34810, item_name = 'Cloak of Blade Turning'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 14 AND item_entry = 34190;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30883, item_name = 'Pillar of Ferocity'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 15 AND item_entry = 34198;

-- Whole-loadout mixed-integer optimization using stat weights and marginal rating caps.
UPDATE ai_playerbot_fixed_gear SET item_entry = 33173, item_name = 'Ragesteel Shoulders'
WHERE phase = 0 AND class = 1 AND tab = 0 AND slot = 2 AND item_entry = 30705;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30258, item_name = 'Chestplate of A''dal'
WHERE phase = 0 AND class = 1 AND tab = 0 AND slot = 4 AND item_entry = 31320;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30962, item_name = 'Borak''s Belt of Bravery'
WHERE phase = 0 AND class = 1 AND tab = 0 AND slot = 5 AND item_entry = 28375;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31180, item_name = 'Gauntlets of the Skullsplitter'
WHERE phase = 0 AND class = 1 AND tab = 0 AND slot = 9 AND item_entry = 23520;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29281, item_name = 'Violet Signet'
WHERE phase = 0 AND class = 1 AND tab = 0 AND slot = 10 AND item_entry = 31920;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32942, item_name = 'Ring of the Overseer'
WHERE phase = 0 AND class = 1 AND tab = 0 AND slot = 11 AND item_entry = 28730;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32540, item_name = 'Terokk''s Might'
WHERE phase = 0 AND class = 1 AND tab = 0 AND slot = 14 AND item_entry = 28672;
UPDATE ai_playerbot_fixed_gear SET item_entry = 23543, item_name = 'Felsteel Reaper'
WHERE phase = 0 AND class = 1 AND tab = 0 AND slot = 15 AND item_entry = 30009;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28504, item_name = 'Steelhawk Crossbow'
WHERE phase = 0 AND class = 1 AND tab = 0 AND slot = 17 AND item_entry = 28397;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33173, item_name = 'Ragesteel Shoulders'
WHERE phase = 0 AND class = 1 AND tab = 1 AND slot = 2 AND item_entry = 30705;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30258, item_name = 'Chestplate of A''dal'
WHERE phase = 0 AND class = 1 AND tab = 1 AND slot = 4 AND item_entry = 31320;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30962, item_name = 'Borak''s Belt of Bravery'
WHERE phase = 0 AND class = 1 AND tab = 1 AND slot = 5 AND item_entry = 28375;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31180, item_name = 'Gauntlets of the Skullsplitter'
WHERE phase = 0 AND class = 1 AND tab = 1 AND slot = 9 AND item_entry = 23520;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29281, item_name = 'Violet Signet'
WHERE phase = 0 AND class = 1 AND tab = 1 AND slot = 10 AND item_entry = 31920;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32942, item_name = 'Ring of the Overseer'
WHERE phase = 0 AND class = 1 AND tab = 1 AND slot = 11 AND item_entry = 28730;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32540, item_name = 'Terokk''s Might'
WHERE phase = 0 AND class = 1 AND tab = 1 AND slot = 14 AND item_entry = 28672;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29360, item_name = 'Vileblade of the Betrayer'
WHERE phase = 0 AND class = 1 AND tab = 1 AND slot = 15 AND item_entry = 31492;
UPDATE ai_playerbot_fixed_gear SET item_entry = 23544, item_name = 'Runic Hammer'
WHERE phase = 0 AND class = 1 AND tab = 1 AND slot = 16 AND item_entry = 28657;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28504, item_name = 'Steelhawk Crossbow'
WHERE phase = 0 AND class = 1 AND tab = 1 AND slot = 17 AND item_entry = 28397;
UPDATE ai_playerbot_fixed_gear SET item_entry = 23535, item_name = 'Helm of the Stalwart Defender'
WHERE phase = 0 AND class = 1 AND tab = 2 AND slot = 0 AND item_entry = 32083;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28674, item_name = 'Saberclaw Talisman'
WHERE phase = 0 AND class = 1 AND tab = 2 AND slot = 1 AND item_entry = 28516;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28743, item_name = 'Mantle of Abrahmis'
WHERE phase = 0 AND class = 1 AND tab = 2 AND slot = 2 AND item_entry = 32073;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28566, item_name = 'Crimson Girdle of the Indomitable'
WHERE phase = 0 AND class = 1 AND tab = 2 AND slot = 5 AND item_entry = 31460;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28621, item_name = 'Wrynn Dynasty Greaves'
WHERE phase = 0 AND class = 1 AND tab = 2 AND slot = 6 AND item_entry = 28175;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29384, item_name = 'Ring of Unyielding Force'
WHERE phase = 0 AND class = 1 AND tab = 2 AND slot = 10 AND item_entry = 31319;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29277, item_name = 'Violet Signet'
WHERE phase = 0 AND class = 1 AND tab = 2 AND slot = 11 AND item_entry = 27822;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31858, item_name = 'Darkmoon Card: Vengeance'
WHERE phase = 0 AND class = 1 AND tab = 2 AND slot = 13 AND item_entry = 29387;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28660, item_name = 'Gilded Thorium Cloak'
WHERE phase = 0 AND class = 1 AND tab = 2 AND slot = 14 AND item_entry = 27804;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28731, item_name = 'Shining Chain of the Afterworld'
WHERE phase = 0 AND class = 2 AND tab = 0 AND slot = 1 AND item_entry = 28609;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27748, item_name = 'Cassock of the Loyal'
WHERE phase = 0 AND class = 2 AND tab = 0 AND slot = 6 AND item_entry = 28748;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28512, item_name = 'Bracers of Justice'
WHERE phase = 0 AND class = 2 AND tab = 0 AND slot = 8 AND item_entry = 23539;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29289, item_name = 'Violet Signet'
WHERE phase = 0 AND class = 2 AND tab = 0 AND slot = 10 AND item_entry = 31923;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28661, item_name = 'Mender''s Heart-Ring'
WHERE phase = 0 AND class = 2 AND tab = 0 AND slot = 11 AND item_entry = 29373;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28727, item_name = 'Pendant of the Violet Eye'
WHERE phase = 0 AND class = 2 AND tab = 0 AND slot = 13 AND item_entry = 38288;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31465, item_name = 'Sha''tari Anchorite''s Cloak'
WHERE phase = 0 AND class = 2 AND tab = 0 AND slot = 14 AND item_entry = 28582;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29267, item_name = 'Light-Bearer''s Faith Shield'
WHERE phase = 0 AND class = 2 AND tab = 0 AND slot = 16 AND item_entry = 28754;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28592, item_name = 'Libram of Souls Redeemed'
WHERE phase = 0 AND class = 2 AND tab = 0 AND slot = 17 AND item_entry = 23201;
UPDATE ai_playerbot_fixed_gear SET item_entry = 23535, item_name = 'Helm of the Stalwart Defender'
WHERE phase = 0 AND class = 2 AND tab = 1 AND slot = 0 AND item_entry = 32083;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29253, item_name = 'Girdle of Valorous Deeds'
WHERE phase = 0 AND class = 2 AND tab = 1 AND slot = 5 AND item_entry = 31460;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30766, item_name = 'Inferno Tempered Leggings'
WHERE phase = 0 AND class = 2 AND tab = 1 AND slot = 6 AND item_entry = 27839;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29252, item_name = 'Bracers of Dignity'
WHERE phase = 0 AND class = 2 AND tab = 1 AND slot = 8 AND item_entry = 23538;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27535, item_name = 'Gauntlets of the Righteous'
WHERE phase = 0 AND class = 2 AND tab = 1 AND slot = 9 AND item_entry = 28518;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29277, item_name = 'Violet Signet'
WHERE phase = 0 AND class = 2 AND tab = 1 AND slot = 10 AND item_entry = 29323;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29384, item_name = 'Ring of Unyielding Force'
WHERE phase = 0 AND class = 2 AND tab = 1 AND slot = 11 AND item_entry = 31319;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31858, item_name = 'Darkmoon Card: Vengeance'
WHERE phase = 0 AND class = 2 AND tab = 1 AND slot = 12 AND item_entry = 27529;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34473, item_name = 'Commendation of Kael''thas'
WHERE phase = 0 AND class = 2 AND tab = 1 AND slot = 13 AND item_entry = 24125;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28660, item_name = 'Gilded Thorium Cloak'
WHERE phase = 0 AND class = 2 AND tab = 1 AND slot = 14 AND item_entry = 27550;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28749, item_name = 'King''s Defender'
WHERE phase = 0 AND class = 2 AND tab = 1 AND slot = 15 AND item_entry = 32660;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28592, item_name = 'Libram of Souls Redeemed'
WHERE phase = 0 AND class = 2 AND tab = 1 AND slot = 17 AND item_entry = 29388;
UPDATE ai_playerbot_fixed_gear SET item_entry = 23521, item_name = 'Ragesteel Helm'
WHERE phase = 0 AND class = 2 AND tab = 2 AND slot = 0 AND item_entry = 19372;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31180, item_name = 'Gauntlets of the Skullsplitter'
WHERE phase = 0 AND class = 2 AND tab = 2 AND slot = 9 AND item_entry = 23520;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32942, item_name = 'Ring of the Overseer'
WHERE phase = 0 AND class = 2 AND tab = 2 AND slot = 11 AND item_entry = 28649;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29356, item_name = 'Quantum Blade'
WHERE phase = 0 AND class = 2 AND tab = 2 AND slot = 15 AND item_entry = 23541;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28592, item_name = 'Libram of Souls Redeemed'
WHERE phase = 0 AND class = 2 AND tab = 2 AND slot = 17 AND item_entry = 27484;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27801, item_name = 'Beast Lord Mantle'
WHERE phase = 0 AND class = 3 AND tab = 0 AND slot = 2 AND item_entry = 28344;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34799, item_name = 'Hauberk of the War Bringer'
WHERE phase = 0 AND class = 3 AND tab = 0 AND slot = 4 AND item_entry = 28228;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27450, item_name = 'Wild Stalker Boots'
WHERE phase = 0 AND class = 3 AND tab = 0 AND slot = 7 AND item_entry = 28746;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34799, item_name = 'Hauberk of the War Bringer'
WHERE phase = 0 AND class = 3 AND tab = 1 AND slot = 4 AND item_entry = 31286;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30948, item_name = 'Sunfury Legguards'
WHERE phase = 0 AND class = 3 AND tab = 1 AND slot = 6 AND item_entry = 28173;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27450, item_name = 'Wild Stalker Boots'
WHERE phase = 0 AND class = 3 AND tab = 1 AND slot = 7 AND item_entry = 28746;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30951, item_name = 'Ar''tor''s Mainstay'
WHERE phase = 0 AND class = 3 AND tab = 1 AND slot = 9 AND item_entry = 32076;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34799, item_name = 'Hauberk of the War Bringer'
WHERE phase = 0 AND class = 3 AND tab = 2 AND slot = 4 AND item_entry = 31286;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30948, item_name = 'Sunfury Legguards'
WHERE phase = 0 AND class = 3 AND tab = 2 AND slot = 6 AND item_entry = 28173;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27450, item_name = 'Wild Stalker Boots'
WHERE phase = 0 AND class = 3 AND tab = 2 AND slot = 7 AND item_entry = 28746;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30951, item_name = 'Ar''tor''s Mainstay'
WHERE phase = 0 AND class = 3 AND tab = 2 AND slot = 9 AND item_entry = 32076;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34701, item_name = 'Leggings of the Betrayed'
WHERE phase = 0 AND class = 4 AND tab = 0 AND slot = 6 AND item_entry = 28741;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28669, item_name = 'Rapscallion Boots'
WHERE phase = 0 AND class = 4 AND tab = 0 AND slot = 7 AND item_entry = 31288;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30860, item_name = 'Kaylaan''s Signet'
WHERE phase = 0 AND class = 4 AND tab = 0 AND slot = 10 AND item_entry = 28649;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32540, item_name = 'Terokk''s Might'
WHERE phase = 0 AND class = 4 AND tab = 0 AND slot = 14 AND item_entry = 28672;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29360, item_name = 'Vileblade of the Betrayer'
WHERE phase = 0 AND class = 4 AND tab = 0 AND slot = 16 AND item_entry = 30013;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28669, item_name = 'Rapscallion Boots'
WHERE phase = 0 AND class = 4 AND tab = 1 AND slot = 7 AND item_entry = 31288;
UPDATE ai_playerbot_fixed_gear SET item_entry = 22961, item_name = 'Band of Reanimation'
WHERE phase = 0 AND class = 4 AND tab = 1 AND slot = 10 AND item_entry = 28649;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32540, item_name = 'Terokk''s Might'
WHERE phase = 0 AND class = 4 AND tab = 1 AND slot = 14 AND item_entry = 28672;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34701, item_name = 'Leggings of the Betrayed'
WHERE phase = 0 AND class = 4 AND tab = 2 AND slot = 6 AND item_entry = 28741;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28669, item_name = 'Rapscallion Boots'
WHERE phase = 0 AND class = 4 AND tab = 2 AND slot = 7 AND item_entry = 31288;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30860, item_name = 'Kaylaan''s Signet'
WHERE phase = 0 AND class = 4 AND tab = 2 AND slot = 10 AND item_entry = 28649;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32540, item_name = 'Terokk''s Might'
WHERE phase = 0 AND class = 4 AND tab = 2 AND slot = 14 AND item_entry = 28672;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29360, item_name = 'Vileblade of the Betrayer'
WHERE phase = 0 AND class = 4 AND tab = 2 AND slot = 16 AND item_entry = 30013;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28230, item_name = 'Hallowed Garments'
WHERE phase = 0 AND class = 5 AND tab = 0 AND slot = 4 AND item_entry = 27506;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31343, item_name = 'Kamaei''s Cerulean Skirt'
WHERE phase = 0 AND class = 5 AND tab = 0 AND slot = 6 AND item_entry = 27875;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29251, item_name = 'Boots of the Pious'
WHERE phase = 0 AND class = 5 AND tab = 0 AND slot = 7 AND item_entry = 28663;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32535, item_name = 'Gift of the Talonpriests'
WHERE phase = 0 AND class = 5 AND tab = 0 AND slot = 10 AND item_entry = 28661;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34625, item_name = 'Kharmaa''s Ring of Fate'
WHERE phase = 0 AND class = 5 AND tab = 0 AND slot = 11 AND item_entry = 29289;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28230, item_name = 'Hallowed Garments'
WHERE phase = 0 AND class = 5 AND tab = 1 AND slot = 4 AND item_entry = 27506;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31343, item_name = 'Kamaei''s Cerulean Skirt'
WHERE phase = 0 AND class = 5 AND tab = 1 AND slot = 6 AND item_entry = 27875;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29251, item_name = 'Boots of the Pious'
WHERE phase = 0 AND class = 5 AND tab = 1 AND slot = 7 AND item_entry = 28663;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32535, item_name = 'Gift of the Talonpriests'
WHERE phase = 0 AND class = 5 AND tab = 1 AND slot = 10 AND item_entry = 28661;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34625, item_name = 'Kharmaa''s Ring of Fate'
WHERE phase = 0 AND class = 5 AND tab = 1 AND slot = 11 AND item_entry = 29289;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31297, item_name = 'Robe of the Crimson Order'
WHERE phase = 0 AND class = 5 AND tab = 2 AND slot = 4 AND item_entry = 31340;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29241, item_name = 'Belt of Depravity'
WHERE phase = 0 AND class = 5 AND tab = 2 AND slot = 5 AND item_entry = 28654;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30709, item_name = 'Pantaloons of Flaming Wrath'
WHERE phase = 0 AND class = 5 AND tab = 2 AND slot = 6 AND item_entry = 28594;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28585, item_name = 'Ruby Slippers'
WHERE phase = 0 AND class = 5 AND tab = 2 AND slot = 7 AND item_entry = 27848;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27462, item_name = 'Crimson Bracers of Gloom'
WHERE phase = 0 AND class = 5 AND tab = 2 AND slot = 8 AND item_entry = 34697;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34808, item_name = 'Gloves of Arcane Acuity'
WHERE phase = 0 AND class = 5 AND tab = 2 AND slot = 9 AND item_entry = 27889;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28227, item_name = 'Sparking Arcanite Ring'
WHERE phase = 0 AND class = 5 AND tab = 2 AND slot = 10 AND item_entry = 34704;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28753, item_name = 'Ring of Recurrence'
WHERE phase = 0 AND class = 5 AND tab = 2 AND slot = 11 AND item_entry = 29352;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34470, item_name = 'Timbal''s Focusing Crystal'
WHERE phase = 0 AND class = 5 AND tab = 2 AND slot = 13 AND item_entry = 38290;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29369, item_name = 'Shawl of Shifting Probabilities'
WHERE phase = 0 AND class = 5 AND tab = 2 AND slot = 14 AND item_entry = 28570;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28734, item_name = 'Jewel of Infinite Possibilities'
WHERE phase = 0 AND class = 5 AND tab = 2 AND slot = 16 AND item_entry = 29272;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28673, item_name = 'Tirisfal Wand of Ascendancy'
WHERE phase = 0 AND class = 5 AND tab = 2 AND slot = 17 AND item_entry = 29350;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28134, item_name = 'Brooch of Heightened Potential'
WHERE phase = 0 AND class = 7 AND tab = 0 AND slot = 1 AND item_entry = 28530;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29244, item_name = 'Wave-Song Girdle'
WHERE phase = 0 AND class = 7 AND tab = 0 AND slot = 5 AND item_entry = 27743;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32941, item_name = 'Corruptor''s Signet'
WHERE phase = 0 AND class = 7 AND tab = 0 AND slot = 10 AND item_entry = 28227;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34470, item_name = 'Timbal''s Focusing Crystal'
WHERE phase = 0 AND class = 7 AND tab = 0 AND slot = 12 AND item_entry = 28223;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29369, item_name = 'Shawl of Shifting Probabilities'
WHERE phase = 0 AND class = 7 AND tab = 0 AND slot = 14 AND item_entry = 34792;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28523, item_name = 'Totem of Healing Rains'
WHERE phase = 0 AND class = 7 AND tab = 0 AND slot = 17 AND item_entry = 28248;
UPDATE ai_playerbot_fixed_gear SET item_entry = 25683, item_name = 'Stylin'' Crimson Hat'
WHERE phase = 0 AND class = 7 AND tab = 1 AND slot = 0 AND item_entry = 27888;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27450, item_name = 'Wild Stalker Boots'
WHERE phase = 0 AND class = 7 AND tab = 1 AND slot = 7 AND item_entry = 28746;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30951, item_name = 'Ar''tor''s Mainstay'
WHERE phase = 0 AND class = 7 AND tab = 1 AND slot = 9 AND item_entry = 29509;
UPDATE ai_playerbot_fixed_gear SET item_entry = 38287, item_name = 'Empty Mug of Direbrew'
WHERE phase = 0 AND class = 7 AND tab = 1 AND slot = 12 AND item_entry = 34472;
UPDATE ai_playerbot_fixed_gear SET item_entry = 24259, item_name = 'Vengeance Wrap'
WHERE phase = 0 AND class = 7 AND tab = 1 AND slot = 14 AND item_entry = 28672;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34699, item_name = 'Sun-forged Cleaver'
WHERE phase = 0 AND class = 7 AND tab = 1 AND slot = 15 AND item_entry = 27490;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34699, item_name = 'Sun-forged Cleaver'
WHERE phase = 0 AND class = 7 AND tab = 1 AND slot = 16 AND item_entry = 27490;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28523, item_name = 'Totem of Healing Rains'
WHERE phase = 0 AND class = 7 AND tab = 1 AND slot = 17 AND item_entry = 27815;
UPDATE ai_playerbot_fixed_gear SET item_entry = 22819, item_name = 'Shield of Condemnation'
WHERE phase = 0 AND class = 7 AND tab = 2 AND slot = 16 AND item_entry = 28754;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28530, item_name = 'Brooch of Unquenchable Fury'
WHERE phase = 0 AND class = 8 AND tab = 0 AND slot = 1 AND item_entry = 27758;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27778, item_name = 'Spaulders of Oblivion'
WHERE phase = 0 AND class = 8 AND tab = 0 AND slot = 2 AND item_entry = 27994;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31340, item_name = 'Will of Edward the Odd'
WHERE phase = 0 AND class = 8 AND tab = 0 AND slot = 4 AND item_entry = 31297;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30673, item_name = 'Inferno Waist Cord'
WHERE phase = 0 AND class = 8 AND tab = 0 AND slot = 5 AND item_entry = 28654;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28670, item_name = 'Boots of the Infernal Coven'
WHERE phase = 0 AND class = 8 AND tab = 0 AND slot = 7 AND item_entry = 28585;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28515, item_name = 'Bands of Nefarious Deeds'
WHERE phase = 0 AND class = 8 AND tab = 0 AND slot = 8 AND item_entry = 27462;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30668, item_name = 'Grasp of the Dead'
WHERE phase = 0 AND class = 8 AND tab = 0 AND slot = 9 AND item_entry = 27537;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32779, item_name = 'Band of Frigid Elements'
WHERE phase = 0 AND class = 8 AND tab = 0 AND slot = 10 AND item_entry = 28227;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34470, item_name = 'Timbal''s Focusing Crystal'
WHERE phase = 0 AND class = 8 AND tab = 0 AND slot = 12 AND item_entry = 28223;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28570, item_name = 'Shadow-Cloak of Dalaran'
WHERE phase = 0 AND class = 8 AND tab = 0 AND slot = 14 AND item_entry = 34792;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30859, item_name = 'Wand of the Seer'
WHERE phase = 0 AND class = 8 AND tab = 0 AND slot = 17 AND item_entry = 28673;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30925, item_name = 'Spaulders of the Torn-heart'
WHERE phase = 0 AND class = 8 AND tab = 1 AND slot = 2 AND item_entry = 27994;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30668, item_name = 'Grasp of the Dead'
WHERE phase = 0 AND class = 8 AND tab = 1 AND slot = 9 AND item_entry = 34808;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32779, item_name = 'Band of Frigid Elements'
WHERE phase = 0 AND class = 8 AND tab = 1 AND slot = 10 AND item_entry = 28227;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34470, item_name = 'Timbal''s Focusing Crystal'
WHERE phase = 0 AND class = 8 AND tab = 1 AND slot = 12 AND item_entry = 28223;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29369, item_name = 'Shawl of Shifting Probabilities'
WHERE phase = 0 AND class = 8 AND tab = 1 AND slot = 14 AND item_entry = 34792;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30925, item_name = 'Spaulders of the Torn-heart'
WHERE phase = 0 AND class = 8 AND tab = 2 AND slot = 2 AND item_entry = 34607;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30673, item_name = 'Inferno Waist Cord'
WHERE phase = 0 AND class = 8 AND tab = 2 AND slot = 5 AND item_entry = 29241;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34470, item_name = 'Timbal''s Focusing Crystal'
WHERE phase = 0 AND class = 8 AND tab = 2 AND slot = 13 AND item_entry = 38290;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30666, item_name = 'Ritssyn''s Lost Pendant'
WHERE phase = 0 AND class = 9 AND tab = 0 AND slot = 1 AND item_entry = 28530;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30673, item_name = 'Inferno Waist Cord'
WHERE phase = 0 AND class = 9 AND tab = 0 AND slot = 5 AND item_entry = 28654;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34697, item_name = 'Bindings of Raging Fire'
WHERE phase = 0 AND class = 9 AND tab = 0 AND slot = 8 AND item_entry = 27462;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32941, item_name = 'Corruptor''s Signet'
WHERE phase = 0 AND class = 9 AND tab = 0 AND slot = 10 AND item_entry = 28227;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34470, item_name = 'Timbal''s Focusing Crystal'
WHERE phase = 0 AND class = 9 AND tab = 0 AND slot = 13 AND item_entry = 38290;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29369, item_name = 'Shawl of Shifting Probabilities'
WHERE phase = 0 AND class = 9 AND tab = 0 AND slot = 14 AND item_entry = 34792;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30666, item_name = 'Ritssyn''s Lost Pendant'
WHERE phase = 0 AND class = 9 AND tab = 1 AND slot = 1 AND item_entry = 28530;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30925, item_name = 'Spaulders of the Torn-heart'
WHERE phase = 0 AND class = 9 AND tab = 1 AND slot = 2 AND item_entry = 27994;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30673, item_name = 'Inferno Waist Cord'
WHERE phase = 0 AND class = 9 AND tab = 1 AND slot = 5 AND item_entry = 28654;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34697, item_name = 'Bindings of Raging Fire'
WHERE phase = 0 AND class = 9 AND tab = 1 AND slot = 8 AND item_entry = 27462;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32941, item_name = 'Corruptor''s Signet'
WHERE phase = 0 AND class = 9 AND tab = 1 AND slot = 10 AND item_entry = 28227;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34470, item_name = 'Timbal''s Focusing Crystal'
WHERE phase = 0 AND class = 9 AND tab = 1 AND slot = 12 AND item_entry = 28223;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29369, item_name = 'Shawl of Shifting Probabilities'
WHERE phase = 0 AND class = 9 AND tab = 1 AND slot = 14 AND item_entry = 34792;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30666, item_name = 'Ritssyn''s Lost Pendant'
WHERE phase = 0 AND class = 9 AND tab = 2 AND slot = 1 AND item_entry = 28530;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30925, item_name = 'Spaulders of the Torn-heart'
WHERE phase = 0 AND class = 9 AND tab = 2 AND slot = 2 AND item_entry = 27994;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30673, item_name = 'Inferno Waist Cord'
WHERE phase = 0 AND class = 9 AND tab = 2 AND slot = 5 AND item_entry = 28654;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34697, item_name = 'Bindings of Raging Fire'
WHERE phase = 0 AND class = 9 AND tab = 2 AND slot = 8 AND item_entry = 27462;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32941, item_name = 'Corruptor''s Signet'
WHERE phase = 0 AND class = 9 AND tab = 2 AND slot = 10 AND item_entry = 28227;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28753, item_name = 'Ring of Recurrence'
WHERE phase = 0 AND class = 9 AND tab = 2 AND slot = 11 AND item_entry = 34704;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34470, item_name = 'Timbal''s Focusing Crystal'
WHERE phase = 0 AND class = 9 AND tab = 2 AND slot = 12 AND item_entry = 28223;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29369, item_name = 'Shawl of Shifting Probabilities'
WHERE phase = 0 AND class = 9 AND tab = 2 AND slot = 14 AND item_entry = 34792;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28134, item_name = 'Brooch of Heightened Potential'
WHERE phase = 0 AND class = 11 AND tab = 0 AND slot = 1 AND item_entry = 28530;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27492, item_name = 'Moonchild Leggings'
WHERE phase = 0 AND class = 11 AND tab = 0 AND slot = 6 AND item_entry = 29314;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28227, item_name = 'Sparking Arcanite Ring'
WHERE phase = 0 AND class = 11 AND tab = 0 AND slot = 11 AND item_entry = 32941;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34470, item_name = 'Timbal''s Focusing Crystal'
WHERE phase = 0 AND class = 11 AND tab = 0 AND slot = 12 AND item_entry = 29370;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29369, item_name = 'Shawl of Shifting Probabilities'
WHERE phase = 0 AND class = 11 AND tab = 0 AND slot = 14 AND item_entry = 28570;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28633, item_name = 'Staff of Infinite Mysteries'
WHERE phase = 0 AND class = 11 AND tab = 0 AND slot = 15 AND item_entry = 35514;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28568, item_name = 'Idol of the Avian Heart'
WHERE phase = 0 AND class = 11 AND tab = 0 AND slot = 17 AND item_entry = 27518;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28732, item_name = 'Cowl of Defiance'
WHERE phase = 0 AND class = 11 AND tab = 1 AND slot = 0 AND item_entry = 8345;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28674, item_name = 'Saberclaw Talisman'
WHERE phase = 0 AND class = 11 AND tab = 1 AND slot = 1 AND item_entry = 29381;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32080, item_name = 'Mantle of Shadowy Embrace'
WHERE phase = 0 AND class = 11 AND tab = 1 AND slot = 2 AND item_entry = 25790;
UPDATE ai_playerbot_fixed_gear SET item_entry = 23226, item_name = 'Ghoul Skin Tunic'
WHERE phase = 0 AND class = 11 AND tab = 1 AND slot = 4 AND item_entry = 28601;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32769, item_name = 'Belt of the Raven Lord'
WHERE phase = 0 AND class = 11 AND tab = 1 AND slot = 5 AND item_entry = 29247;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28741, item_name = 'Skulker''s Greaves'
WHERE phase = 0 AND class = 11 AND tab = 1 AND slot = 6 AND item_entry = 31544;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30674, item_name = 'Zierhut''s Lost Treads'
WHERE phase = 0 AND class = 11 AND tab = 1 AND slot = 7 AND item_entry = 28545;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30944, item_name = 'Umberhowl''s Collar'
WHERE phase = 0 AND class = 11 AND tab = 1 AND slot = 8 AND item_entry = 29246;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30943, item_name = 'Verdant Gloves'
WHERE phase = 0 AND class = 11 AND tab = 1 AND slot = 9 AND item_entry = 30644;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29277, item_name = 'Violet Signet'
WHERE phase = 0 AND class = 11 AND tab = 1 AND slot = 10 AND item_entry = 28649;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29384, item_name = 'Ring of Unyielding Force'
WHERE phase = 0 AND class = 11 AND tab = 1 AND slot = 11 AND item_entry = 32942;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31859, item_name = 'Darkmoon Card: Madness'
WHERE phase = 0 AND class = 11 AND tab = 1 AND slot = 12 AND item_entry = 34472;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34473, item_name = 'Commendation of Kael''thas'
WHERE phase = 0 AND class = 11 AND tab = 1 AND slot = 13 AND item_entry = 29383;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34810, item_name = 'Cloak of Blade Turning'
WHERE phase = 0 AND class = 11 AND tab = 1 AND slot = 14 AND item_entry = 28672;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31186, item_name = 'Braxxis'' Staff of Slumber'
WHERE phase = 0 AND class = 11 AND tab = 1 AND slot = 15 AND item_entry = 28658;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28568, item_name = 'Idol of the Avian Heart'
WHERE phase = 0 AND class = 11 AND tab = 1 AND slot = 17 AND item_entry = 29390;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31383, item_name = 'Spiritualist''s Mark of the Sha''tar'
WHERE phase = 0 AND class = 11 AND tab = 2 AND slot = 10 AND item_entry = 29322;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27780, item_name = 'Ring of Fabled Hope'
WHERE phase = 0 AND class = 11 AND tab = 2 AND slot = 11 AND item_entry = 28661;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31329, item_name = 'Lifegiving Cloak'
WHERE phase = 0 AND class = 11 AND tab = 2 AND slot = 14 AND item_entry = 27946;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28568, item_name = 'Idol of the Avian Heart'
WHERE phase = 0 AND class = 11 AND tab = 2 AND slot = 17 AND item_entry = 27886;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28732, item_name = 'Cowl of Defiance'
WHERE phase = 0 AND class = 11 AND tab = 3 AND slot = 0 AND item_entry = 29502;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29384, item_name = 'Ring of Unyielding Force'
WHERE phase = 0 AND class = 11 AND tab = 3 AND slot = 10 AND item_entry = 29277;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29277, item_name = 'Violet Signet'
WHERE phase = 0 AND class = 11 AND tab = 3 AND slot = 11 AND item_entry = 29384;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30059, item_name = 'Choker of Animalistic Fury'
WHERE phase = 1 AND class = 1 AND tab = 0 AND slot = 1 AND item_entry = 30022;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30052, item_name = 'Ring of Lethality'
WHERE phase = 1 AND class = 1 AND tab = 0 AND slot = 10 AND item_entry = 28757;
UPDATE ai_playerbot_fixed_gear SET item_entry = 38287, item_name = 'Empty Mug of Direbrew'
WHERE phase = 1 AND class = 1 AND tab = 0 AND slot = 13 AND item_entry = 30627;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29356, item_name = 'Quantum Blade'
WHERE phase = 1 AND class = 1 AND tab = 0 AND slot = 15 AND item_entry = 24550;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30059, item_name = 'Choker of Animalistic Fury'
WHERE phase = 1 AND class = 1 AND tab = 1 AND slot = 1 AND item_entry = 30022;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30052, item_name = 'Ring of Lethality'
WHERE phase = 1 AND class = 1 AND tab = 1 AND slot = 10 AND item_entry = 28757;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29383, item_name = 'Bloodlust Brooch'
WHERE phase = 1 AND class = 1 AND tab = 1 AND slot = 13 AND item_entry = 30627;
UPDATE ai_playerbot_fixed_gear SET item_entry = 23544, item_name = 'Runic Hammer'
WHERE phase = 1 AND class = 1 AND tab = 1 AND slot = 15 AND item_entry = 28657;
UPDATE ai_playerbot_fixed_gear SET item_entry = 23544, item_name = 'Runic Hammer'
WHERE phase = 1 AND class = 1 AND tab = 1 AND slot = 16 AND item_entry = 28657;
UPDATE ai_playerbot_fixed_gear SET item_entry = 23535, item_name = 'Helm of the Stalwart Defender'
WHERE phase = 1 AND class = 1 AND tab = 2 AND slot = 0 AND item_entry = 31371;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28674, item_name = 'Saberclaw Talisman'
WHERE phase = 1 AND class = 1 AND tab = 2 AND slot = 1 AND item_entry = 33296;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33279, item_name = 'Iron-tusk Girdle'
WHERE phase = 1 AND class = 1 AND tab = 2 AND slot = 5 AND item_entry = 30096;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32267, item_name = 'Boots of the Resilient'
WHERE phase = 1 AND class = 1 AND tab = 2 AND slot = 7 AND item_entry = 33191;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32515, item_name = 'Wristguards of Determination'
WHERE phase = 1 AND class = 1 AND tab = 2 AND slot = 8 AND item_entry = 33516;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29384, item_name = 'Ring of Unyielding Force'
WHERE phase = 1 AND class = 1 AND tab = 2 AND slot = 10 AND item_entry = 29294;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29278, item_name = 'Violet Signet'
WHERE phase = 1 AND class = 1 AND tab = 2 AND slot = 11 AND item_entry = 30028;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31858, item_name = 'Darkmoon Card: Vengeance'
WHERE phase = 1 AND class = 1 AND tab = 2 AND slot = 13 AND item_entry = 35693;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28660, item_name = 'Gilded Thorium Cloak'
WHERE phase = 1 AND class = 1 AND tab = 2 AND slot = 14 AND item_entry = 29925;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28749, item_name = 'King''s Defender'
WHERE phase = 1 AND class = 1 AND tab = 2 AND slot = 15 AND item_entry = 34609;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30048, item_name = 'Brighthelm of Justice'
WHERE phase = 1 AND class = 2 AND tab = 0 AND slot = 0 AND item_entry = 29061;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29064, item_name = 'Justicar Pauldrons'
WHERE phase = 1 AND class = 2 AND tab = 0 AND slot = 2 AND item_entry = 30084;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28727, item_name = 'Pendant of the Violet Eye'
WHERE phase = 1 AND class = 2 AND tab = 0 AND slot = 12 AND item_entry = 27828;
UPDATE ai_playerbot_fixed_gear SET item_entry = 38288, item_name = 'Direbrew Hops'
WHERE phase = 1 AND class = 2 AND tab = 0 AND slot = 13 AND item_entry = 28590;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29267, item_name = 'Light-Bearer''s Faith Shield'
WHERE phase = 1 AND class = 2 AND tab = 0 AND slot = 16 AND item_entry = 29458;
UPDATE ai_playerbot_fixed_gear SET item_entry = 23535, item_name = 'Helm of the Stalwart Defender'
WHERE phase = 1 AND class = 2 AND tab = 1 AND slot = 0 AND item_entry = 30731;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33296, item_name = 'Brooch of Deftness'
WHERE phase = 1 AND class = 2 AND tab = 1 AND slot = 1 AND item_entry = 28516;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33522, item_name = 'Chestguard of the Stoic Guardian'
WHERE phase = 1 AND class = 2 AND tab = 1 AND slot = 4 AND item_entry = 28597;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33524, item_name = 'Girdle of the Protector'
WHERE phase = 1 AND class = 2 AND tab = 1 AND slot = 5 AND item_entry = 31460;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33515, item_name = 'Unwavering Legguards'
WHERE phase = 1 AND class = 2 AND tab = 1 AND slot = 6 AND item_entry = 29069;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33523, item_name = 'Sabatons of the Righteous Defender'
WHERE phase = 1 AND class = 2 AND tab = 1 AND slot = 7 AND item_entry = 33191;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29067, item_name = 'Justicar Handguards'
WHERE phase = 1 AND class = 2 AND tab = 1 AND slot = 9 AND item_entry = 28518;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33054, item_name = 'The Seal of Danzalar'
WHERE phase = 1 AND class = 2 AND tab = 1 AND slot = 10 AND item_entry = 30028;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29278, item_name = 'Violet Signet'
WHERE phase = 1 AND class = 2 AND tab = 1 AND slot = 11 AND item_entry = 30083;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31859, item_name = 'Darkmoon Card: Madness'
WHERE phase = 1 AND class = 2 AND tab = 1 AND slot = 12 AND item_entry = 35693;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34473, item_name = 'Commendation of Kael''thas'
WHERE phase = 1 AND class = 2 AND tab = 1 AND slot = 13 AND item_entry = 27529;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28660, item_name = 'Gilded Thorium Cloak'
WHERE phase = 1 AND class = 2 AND tab = 1 AND slot = 14 AND item_entry = 29925;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30059, item_name = 'Choker of Animalistic Fury'
WHERE phase = 1 AND class = 2 AND tab = 2 AND slot = 1 AND item_entry = 33296;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30738, item_name = 'Ring of Reciprocity'
WHERE phase = 1 AND class = 2 AND tab = 2 AND slot = 11 AND item_entry = 28757;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30729, item_name = 'Black-Iron Battlecloak'
WHERE phase = 1 AND class = 2 AND tab = 2 AND slot = 14 AND item_entry = 33590;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28794, item_name = 'Axe of the Gronn Lords'
WHERE phase = 1 AND class = 2 AND tab = 2 AND slot = 15 AND item_entry = 28773;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29381, item_name = 'Choker of Vile Intent'
WHERE phase = 1 AND class = 3 AND tab = 0 AND slot = 1 AND item_entry = 28509;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27801, item_name = 'Beast Lord Mantle'
WHERE phase = 1 AND class = 3 AND tab = 0 AND slot = 2 AND item_entry = 33206;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34614, item_name = 'Tunic of the Ranger Lord'
WHERE phase = 1 AND class = 3 AND tab = 0 AND slot = 4 AND item_entry = 28228;
UPDATE ai_playerbot_fixed_gear SET item_entry = 25789, item_name = 'Rune-Engraved Belt'
WHERE phase = 1 AND class = 3 AND tab = 0 AND slot = 5 AND item_entry = 28656;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30738, item_name = 'Ring of Reciprocity'
WHERE phase = 1 AND class = 3 AND tab = 0 AND slot = 11 AND item_entry = 28757;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29383, item_name = 'Bloodlust Brooch'
WHERE phase = 1 AND class = 3 AND tab = 0 AND slot = 13 AND item_entry = 28288;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29381, item_name = 'Choker of Vile Intent'
WHERE phase = 1 AND class = 3 AND tab = 1 AND slot = 1 AND item_entry = 28509;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30085, item_name = 'Mantle of the Tireless Tracker'
WHERE phase = 1 AND class = 3 AND tab = 1 AND slot = 2 AND item_entry = 33206;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34614, item_name = 'Tunic of the Ranger Lord'
WHERE phase = 1 AND class = 3 AND tab = 1 AND slot = 4 AND item_entry = 33328;
UPDATE ai_playerbot_fixed_gear SET item_entry = 25789, item_name = 'Rune-Engraved Belt'
WHERE phase = 1 AND class = 3 AND tab = 1 AND slot = 5 AND item_entry = 28656;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30738, item_name = 'Ring of Reciprocity'
WHERE phase = 1 AND class = 3 AND tab = 1 AND slot = 11 AND item_entry = 28757;
UPDATE ai_playerbot_fixed_gear SET item_entry = 38287, item_name = 'Empty Mug of Direbrew'
WHERE phase = 1 AND class = 3 AND tab = 1 AND slot = 13 AND item_entry = 28288;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29381, item_name = 'Choker of Vile Intent'
WHERE phase = 1 AND class = 3 AND tab = 2 AND slot = 1 AND item_entry = 28509;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30085, item_name = 'Mantle of the Tireless Tracker'
WHERE phase = 1 AND class = 3 AND tab = 2 AND slot = 2 AND item_entry = 33206;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34614, item_name = 'Tunic of the Ranger Lord'
WHERE phase = 1 AND class = 3 AND tab = 2 AND slot = 4 AND item_entry = 33328;
UPDATE ai_playerbot_fixed_gear SET item_entry = 25789, item_name = 'Rune-Engraved Belt'
WHERE phase = 1 AND class = 3 AND tab = 2 AND slot = 5 AND item_entry = 28656;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30738, item_name = 'Ring of Reciprocity'
WHERE phase = 1 AND class = 3 AND tab = 2 AND slot = 11 AND item_entry = 28757;
UPDATE ai_playerbot_fixed_gear SET item_entry = 38287, item_name = 'Empty Mug of Direbrew'
WHERE phase = 1 AND class = 3 AND tab = 2 AND slot = 13 AND item_entry = 28288;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28732, item_name = 'Cowl of Defiance'
WHERE phase = 1 AND class = 4 AND tab = 0 AND slot = 0 AND item_entry = 29044;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30059, item_name = 'Choker of Animalistic Fury'
WHERE phase = 1 AND class = 4 AND tab = 0 AND slot = 1 AND item_entry = 28509;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30055, item_name = 'Shoulderpads of the Stranger'
WHERE phase = 1 AND class = 4 AND tab = 0 AND slot = 2 AND item_entry = 34613;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29045, item_name = 'Netherblade Chestpiece'
WHERE phase = 1 AND class = 4 AND tab = 0 AND slot = 4 AND item_entry = 28601;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33538, item_name = 'Shallow-grave Trousers'
WHERE phase = 1 AND class = 4 AND tab = 0 AND slot = 6 AND item_entry = 29046;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29048, item_name = 'Netherblade Gloves'
WHERE phase = 1 AND class = 4 AND tab = 0 AND slot = 9 AND item_entry = 33539;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30738, item_name = 'Ring of Reciprocity'
WHERE phase = 1 AND class = 4 AND tab = 0 AND slot = 11 AND item_entry = 28757;
UPDATE ai_playerbot_fixed_gear SET item_entry = 38287, item_name = 'Empty Mug of Direbrew'
WHERE phase = 1 AND class = 4 AND tab = 0 AND slot = 13 AND item_entry = 34472;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29360, item_name = 'Vileblade of the Betrayer'
WHERE phase = 1 AND class = 4 AND tab = 0 AND slot = 15 AND item_entry = 28768;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31492, item_name = 'Claw of the Netherwing Flight'
WHERE phase = 1 AND class = 4 AND tab = 0 AND slot = 16 AND item_entry = 28524;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28732, item_name = 'Cowl of Defiance'
WHERE phase = 1 AND class = 4 AND tab = 1 AND slot = 0 AND item_entry = 29044;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30059, item_name = 'Choker of Animalistic Fury'
WHERE phase = 1 AND class = 4 AND tab = 1 AND slot = 1 AND item_entry = 28509;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30055, item_name = 'Shoulderpads of the Stranger'
WHERE phase = 1 AND class = 4 AND tab = 1 AND slot = 2 AND item_entry = 34613;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30060, item_name = 'Boots of Effortless Striking'
WHERE phase = 1 AND class = 4 AND tab = 1 AND slot = 7 AND item_entry = 33222;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29048, item_name = 'Netherblade Gloves'
WHERE phase = 1 AND class = 4 AND tab = 1 AND slot = 9 AND item_entry = 33539;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30738, item_name = 'Ring of Reciprocity'
WHERE phase = 1 AND class = 4 AND tab = 1 AND slot = 11 AND item_entry = 28757;
UPDATE ai_playerbot_fixed_gear SET item_entry = 38287, item_name = 'Empty Mug of Direbrew'
WHERE phase = 1 AND class = 4 AND tab = 1 AND slot = 13 AND item_entry = 34472;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30059, item_name = 'Choker of Animalistic Fury'
WHERE phase = 1 AND class = 4 AND tab = 2 AND slot = 1 AND item_entry = 28509;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30738, item_name = 'Ring of Reciprocity'
WHERE phase = 1 AND class = 4 AND tab = 2 AND slot = 11 AND item_entry = 28757;
UPDATE ai_playerbot_fixed_gear SET item_entry = 38287, item_name = 'Empty Mug of Direbrew'
WHERE phase = 1 AND class = 4 AND tab = 2 AND slot = 13 AND item_entry = 34472;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29054, item_name = 'Light-Mantle of the Incarnate'
WHERE phase = 1 AND class = 5 AND tab = 0 AND slot = 2 AND item_entry = 28612;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33585, item_name = 'Achromic Trousers of the Naaru'
WHERE phase = 1 AND class = 5 AND tab = 0 AND slot = 6 AND item_entry = 29053;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34625, item_name = 'Kharmaa''s Ring of Fate'
WHERE phase = 1 AND class = 5 AND tab = 0 AND slot = 11 AND item_entry = 29920;
UPDATE ai_playerbot_fixed_gear SET item_entry = 38288, item_name = 'Direbrew Hops'
WHERE phase = 1 AND class = 5 AND tab = 0 AND slot = 12 AND item_entry = 28590;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29376, item_name = 'Essence of the Martyr'
WHERE phase = 1 AND class = 5 AND tab = 0 AND slot = 13 AND item_entry = 28190;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29054, item_name = 'Light-Mantle of the Incarnate'
WHERE phase = 1 AND class = 5 AND tab = 1 AND slot = 2 AND item_entry = 28612;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33585, item_name = 'Achromic Trousers of the Naaru'
WHERE phase = 1 AND class = 5 AND tab = 1 AND slot = 6 AND item_entry = 29053;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34625, item_name = 'Kharmaa''s Ring of Fate'
WHERE phase = 1 AND class = 5 AND tab = 1 AND slot = 11 AND item_entry = 29920;
UPDATE ai_playerbot_fixed_gear SET item_entry = 38288, item_name = 'Direbrew Hops'
WHERE phase = 1 AND class = 5 AND tab = 1 AND slot = 12 AND item_entry = 28590;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29376, item_name = 'Essence of the Martyr'
WHERE phase = 1 AND class = 5 AND tab = 1 AND slot = 13 AND item_entry = 28190;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29986, item_name = 'Cowl of the Grand Engineer'
WHERE phase = 1 AND class = 5 AND tab = 2 AND slot = 0 AND item_entry = 28804;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28762, item_name = 'Adornment of Stolen Souls'
WHERE phase = 1 AND class = 5 AND tab = 2 AND slot = 1 AND item_entry = 30666;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30024, item_name = 'Mantle of the Elven Kings'
WHERE phase = 1 AND class = 5 AND tab = 2 AND slot = 2 AND item_entry = 33489;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30734, item_name = 'Leggings of the Seventh Circle'
WHERE phase = 1 AND class = 5 AND tab = 2 AND slot = 6 AND item_entry = 33584;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30050, item_name = 'Boots of the Shifting Nightmare'
WHERE phase = 1 AND class = 5 AND tab = 2 AND slot = 7 AND item_entry = 33357;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29918, item_name = 'Mindstorm Wristbands'
WHERE phase = 1 AND class = 5 AND tab = 2 AND slot = 8 AND item_entry = 33588;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30725, item_name = 'Anger-Spark Gloves'
WHERE phase = 1 AND class = 5 AND tab = 2 AND slot = 9 AND item_entry = 33586;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28753, item_name = 'Ring of Recurrence'
WHERE phase = 1 AND class = 5 AND tab = 2 AND slot = 10 AND item_entry = 34704;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29302, item_name = 'Band of Eternity'
WHERE phase = 1 AND class = 5 AND tab = 2 AND slot = 11 AND item_entry = 29922;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28766, item_name = 'Ruby Drape of the Mysticant'
WHERE phase = 1 AND class = 5 AND tab = 2 AND slot = 14 AND item_entry = 33591;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28673, item_name = 'Tirisfal Wand of Ascendancy'
WHERE phase = 1 AND class = 5 AND tab = 2 AND slot = 17 AND item_entry = 28783;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29035, item_name = 'Cyclone Faceguard'
WHERE phase = 1 AND class = 7 AND tab = 0 AND slot = 0 AND item_entry = 28583;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28762, item_name = 'Adornment of Stolen Souls'
WHERE phase = 1 AND class = 7 AND tab = 0 AND slot = 1 AND item_entry = 28530;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33965, item_name = 'Hauberk of the Furious Elements'
WHERE phase = 1 AND class = 7 AND tab = 0 AND slot = 4 AND item_entry = 29033;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33536, item_name = 'Stormwrap'
WHERE phase = 1 AND class = 7 AND tab = 0 AND slot = 5 AND item_entry = 30044;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33537, item_name = 'Treads of Booming Thunder'
WHERE phase = 1 AND class = 7 AND tab = 0 AND slot = 7 AND item_entry = 28810;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28753, item_name = 'Ring of Recurrence'
WHERE phase = 1 AND class = 7 AND tab = 0 AND slot = 10 AND item_entry = 28793;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29302, item_name = 'Band of Eternity'
WHERE phase = 1 AND class = 7 AND tab = 0 AND slot = 11 AND item_entry = 28227;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34470, item_name = 'Timbal''s Focusing Crystal'
WHERE phase = 1 AND class = 7 AND tab = 0 AND slot = 12 AND item_entry = 28223;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30735, item_name = 'Ancient Spellcloak of the Highborne'
WHERE phase = 1 AND class = 7 AND tab = 0 AND slot = 14 AND item_entry = 28766;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29268, item_name = 'Mazthoril Honor Shield'
WHERE phase = 1 AND class = 7 AND tab = 0 AND slot = 16 AND item_entry = 28611;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30059, item_name = 'Choker of Animalistic Fury'
WHERE phase = 1 AND class = 7 AND tab = 1 AND slot = 1 AND item_entry = 30022;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34614, item_name = 'Tunic of the Ranger Lord'
WHERE phase = 1 AND class = 7 AND tab = 1 AND slot = 4 AND item_entry = 33328;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30046, item_name = 'Belt of the Black Eagle'
WHERE phase = 1 AND class = 7 AND tab = 1 AND slot = 5 AND item_entry = 30068;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30738, item_name = 'Ring of Reciprocity'
WHERE phase = 1 AND class = 7 AND tab = 1 AND slot = 11 AND item_entry = 28757;
UPDATE ai_playerbot_fixed_gear SET item_entry = 38287, item_name = 'Empty Mug of Direbrew'
WHERE phase = 1 AND class = 7 AND tab = 1 AND slot = 13 AND item_entry = 34472;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34616, item_name = 'Breeching Comet'
WHERE phase = 1 AND class = 7 AND tab = 1 AND slot = 15 AND item_entry = 27490;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34616, item_name = 'Breeching Comet'
WHERE phase = 1 AND class = 7 AND tab = 1 AND slot = 16 AND item_entry = 27490;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28735, item_name = 'Earthblood Chestguard'
WHERE phase = 1 AND class = 7 AND tab = 2 AND slot = 4 AND item_entry = 29921;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29030, item_name = 'Cyclone Kilt'
WHERE phase = 1 AND class = 7 AND tab = 2 AND slot = 6 AND item_entry = 33530;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29032, item_name = 'Cyclone Gloves'
WHERE phase = 1 AND class = 7 AND tab = 2 AND slot = 9 AND item_entry = 33531;
UPDATE ai_playerbot_fixed_gear SET item_entry = 38288, item_name = 'Direbrew Hops'
WHERE phase = 1 AND class = 7 AND tab = 2 AND slot = 12 AND item_entry = 28590;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29376, item_name = 'Essence of the Martyr'
WHERE phase = 1 AND class = 7 AND tab = 2 AND slot = 13 AND item_entry = 27828;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28762, item_name = 'Adornment of Stolen Souls'
WHERE phase = 1 AND class = 8 AND tab = 0 AND slot = 1 AND item_entry = 27758;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33489, item_name = 'Mantle of Ill Intent'
WHERE phase = 1 AND class = 8 AND tab = 0 AND slot = 2 AND item_entry = 29079;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33317, item_name = 'Robe of Departed Spirits'
WHERE phase = 1 AND class = 8 AND tab = 0 AND slot = 4 AND item_entry = 27799;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30020, item_name = 'Fire-Cord of the Magus'
WHERE phase = 1 AND class = 8 AND tab = 0 AND slot = 5 AND item_entry = 30064;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30067, item_name = 'Velvet Boots of the Guardian'
WHERE phase = 1 AND class = 8 AND tab = 0 AND slot = 7 AND item_entry = 28585;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29918, item_name = 'Mindstorm Wristbands'
WHERE phase = 1 AND class = 8 AND tab = 0 AND slot = 8 AND item_entry = 27462;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29080, item_name = 'Gloves of the Aldor'
WHERE phase = 1 AND class = 8 AND tab = 0 AND slot = 9 AND item_entry = 21585;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29302, item_name = 'Band of Eternity'
WHERE phase = 1 AND class = 8 AND tab = 0 AND slot = 10 AND item_entry = 28793;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32779, item_name = 'Band of Frigid Elements'
WHERE phase = 1 AND class = 8 AND tab = 0 AND slot = 11 AND item_entry = 28227;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28789, item_name = 'Eye of Magtheridon'
WHERE phase = 1 AND class = 8 AND tab = 0 AND slot = 12 AND item_entry = 28223;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34470, item_name = 'Timbal''s Focusing Crystal'
WHERE phase = 1 AND class = 8 AND tab = 0 AND slot = 13 AND item_entry = 30720;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30735, item_name = 'Ancient Spellcloak of the Highborne'
WHERE phase = 1 AND class = 8 AND tab = 0 AND slot = 14 AND item_entry = 28766;
UPDATE ai_playerbot_fixed_gear SET item_entry = 24557, item_name = 'Gladiator''s War Staff'
WHERE phase = 1 AND class = 8 AND tab = 0 AND slot = 15 AND item_entry = 28633;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28783, item_name = 'Eredar Wand of Obliteration'
WHERE phase = 1 AND class = 8 AND tab = 0 AND slot = 17 AND item_entry = 28673;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28762, item_name = 'Adornment of Stolen Souls'
WHERE phase = 1 AND class = 8 AND tab = 1 AND slot = 1 AND item_entry = 28530;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30734, item_name = 'Leggings of the Seventh Circle'
WHERE phase = 1 AND class = 8 AND tab = 1 AND slot = 6 AND item_entry = 33584;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30067, item_name = 'Velvet Boots of the Guardian'
WHERE phase = 1 AND class = 8 AND tab = 1 AND slot = 7 AND item_entry = 33357;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29918, item_name = 'Mindstorm Wristbands'
WHERE phase = 1 AND class = 8 AND tab = 1 AND slot = 8 AND item_entry = 33588;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30668, item_name = 'Grasp of the Dead'
WHERE phase = 1 AND class = 8 AND tab = 1 AND slot = 9 AND item_entry = 28780;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32779, item_name = 'Band of Frigid Elements'
WHERE phase = 1 AND class = 8 AND tab = 1 AND slot = 11 AND item_entry = 28227;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34470, item_name = 'Timbal''s Focusing Crystal'
WHERE phase = 1 AND class = 8 AND tab = 1 AND slot = 12 AND item_entry = 28223;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33317, item_name = 'Robe of Departed Spirits'
WHERE phase = 1 AND class = 8 AND tab = 2 AND slot = 4 AND item_entry = 34610;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30038, item_name = 'Belt of Blasting'
WHERE phase = 1 AND class = 8 AND tab = 2 AND slot = 5 AND item_entry = 33291;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30668, item_name = 'Grasp of the Dead'
WHERE phase = 1 AND class = 8 AND tab = 2 AND slot = 9 AND item_entry = 31149;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32779, item_name = 'Band of Frigid Elements'
WHERE phase = 1 AND class = 8 AND tab = 2 AND slot = 11 AND item_entry = 29302;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34470, item_name = 'Timbal''s Focusing Crystal'
WHERE phase = 1 AND class = 8 AND tab = 2 AND slot = 12 AND item_entry = 28223;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28673, item_name = 'Tirisfal Wand of Ascendancy'
WHERE phase = 1 AND class = 8 AND tab = 2 AND slot = 17 AND item_entry = 28783;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30666, item_name = 'Ritssyn''s Lost Pendant'
WHERE phase = 1 AND class = 9 AND tab = 0 AND slot = 1 AND item_entry = 28530;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30024, item_name = 'Mantle of the Elven Kings'
WHERE phase = 1 AND class = 9 AND tab = 0 AND slot = 2 AND item_entry = 28967;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28968, item_name = 'Voidheart Gloves'
WHERE phase = 1 AND class = 9 AND tab = 0 AND slot = 9 AND item_entry = 30725;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29302, item_name = 'Band of Eternity'
WHERE phase = 1 AND class = 9 AND tab = 0 AND slot = 11 AND item_entry = 28227;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30449, item_name = 'Void Star Talisman'
WHERE phase = 1 AND class = 9 AND tab = 0 AND slot = 12 AND item_entry = 28223;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33591, item_name = 'Shadowcaster''s Drape'
WHERE phase = 1 AND class = 9 AND tab = 0 AND slot = 14 AND item_entry = 28766;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28783, item_name = 'Eredar Wand of Obliteration'
WHERE phase = 1 AND class = 9 AND tab = 0 AND slot = 17 AND item_entry = 28673;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30666, item_name = 'Ritssyn''s Lost Pendant'
WHERE phase = 1 AND class = 9 AND tab = 1 AND slot = 1 AND item_entry = 28530;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30024, item_name = 'Mantle of the Elven Kings'
WHERE phase = 1 AND class = 9 AND tab = 1 AND slot = 2 AND item_entry = 28967;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28968, item_name = 'Voidheart Gloves'
WHERE phase = 1 AND class = 9 AND tab = 1 AND slot = 9 AND item_entry = 30725;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29302, item_name = 'Band of Eternity'
WHERE phase = 1 AND class = 9 AND tab = 1 AND slot = 11 AND item_entry = 28227;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30449, item_name = 'Void Star Talisman'
WHERE phase = 1 AND class = 9 AND tab = 1 AND slot = 12 AND item_entry = 28223;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33591, item_name = 'Shadowcaster''s Drape'
WHERE phase = 1 AND class = 9 AND tab = 1 AND slot = 14 AND item_entry = 28766;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28783, item_name = 'Eredar Wand of Obliteration'
WHERE phase = 1 AND class = 9 AND tab = 1 AND slot = 17 AND item_entry = 28673;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30666, item_name = 'Ritssyn''s Lost Pendant'
WHERE phase = 1 AND class = 9 AND tab = 2 AND slot = 1 AND item_entry = 28530;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29302, item_name = 'Band of Eternity'
WHERE phase = 1 AND class = 9 AND tab = 2 AND slot = 11 AND item_entry = 28227;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30449, item_name = 'Void Star Talisman'
WHERE phase = 1 AND class = 9 AND tab = 2 AND slot = 12 AND item_entry = 28223;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33591, item_name = 'Shadowcaster''s Drape'
WHERE phase = 1 AND class = 9 AND tab = 2 AND slot = 14 AND item_entry = 28766;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28783, item_name = 'Eredar Wand of Obliteration'
WHERE phase = 1 AND class = 9 AND tab = 2 AND slot = 17 AND item_entry = 28673;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29093, item_name = 'Antlers of Malorne'
WHERE phase = 1 AND class = 11 AND tab = 0 AND slot = 0 AND item_entry = 29504;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33973, item_name = 'Pauldrons of Tribal Fury'
WHERE phase = 1 AND class = 11 AND tab = 0 AND slot = 2 AND item_entry = 29095;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28753, item_name = 'Ring of Recurrence'
WHERE phase = 1 AND class = 11 AND tab = 0 AND slot = 11 AND item_entry = 29286;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30626, item_name = 'Sextant of Unstable Currents'
WHERE phase = 1 AND class = 11 AND tab = 0 AND slot = 13 AND item_entry = 28223;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28766, item_name = 'Ruby Drape of the Mysticant'
WHERE phase = 1 AND class = 11 AND tab = 0 AND slot = 14 AND item_entry = 30735;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28732, item_name = 'Cowl of Defiance'
WHERE phase = 1 AND class = 11 AND tab = 1 AND slot = 0 AND item_entry = 8345;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30674, item_name = 'Zierhut''s Lost Treads'
WHERE phase = 1 AND class = 11 AND tab = 1 AND slot = 7 AND item_entry = 30060;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30944, item_name = 'Umberhowl''s Collar'
WHERE phase = 1 AND class = 11 AND tab = 1 AND slot = 8 AND item_entry = 29966;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30943, item_name = 'Verdant Gloves'
WHERE phase = 1 AND class = 11 AND tab = 1 AND slot = 9 AND item_entry = 29947;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29384, item_name = 'Ring of Unyielding Force'
WHERE phase = 1 AND class = 11 AND tab = 1 AND slot = 10 AND item_entry = 29298;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29278, item_name = 'Violet Signet'
WHERE phase = 1 AND class = 11 AND tab = 1 AND slot = 11 AND item_entry = 30052;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34473, item_name = 'Commendation of Kael''thas'
WHERE phase = 1 AND class = 11 AND tab = 1 AND slot = 12 AND item_entry = 37127;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31858, item_name = 'Darkmoon Card: Vengeance'
WHERE phase = 1 AND class = 11 AND tab = 1 AND slot = 13 AND item_entry = 34472;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34810, item_name = 'Cloak of Blade Turning'
WHERE phase = 1 AND class = 11 AND tab = 1 AND slot = 14 AND item_entry = 33590;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31186, item_name = 'Braxxis'' Staff of Slumber'
WHERE phase = 1 AND class = 11 AND tab = 1 AND slot = 15 AND item_entry = 28658;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30075, item_name = 'Gnarled Chestpiece of the Ancients'
WHERE phase = 1 AND class = 11 AND tab = 2 AND slot = 4 AND item_entry = 33322;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28763, item_name = 'Jade Ring of the Everliving'
WHERE phase = 1 AND class = 11 AND tab = 2 AND slot = 10 AND item_entry = 29920;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30736, item_name = 'Ring of Flowing Light'
WHERE phase = 1 AND class = 11 AND tab = 2 AND slot = 11 AND item_entry = 28790;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29376, item_name = 'Essence of the Martyr'
WHERE phase = 1 AND class = 11 AND tab = 2 AND slot = 12 AND item_entry = 27828;
UPDATE ai_playerbot_fixed_gear SET item_entry = 38288, item_name = 'Direbrew Hops'
WHERE phase = 1 AND class = 11 AND tab = 2 AND slot = 13 AND item_entry = 28590;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33592, item_name = 'Cloak of Ancient Rituals'
WHERE phase = 1 AND class = 11 AND tab = 2 AND slot = 14 AND item_entry = 28765;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28796, item_name = 'Malefic Mask of the Shadows'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 0 AND item_entry = 28732;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33296, item_name = 'Brooch of Deftness'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 1 AND item_entry = 24106;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28986, item_name = 'Marshal''s Leather Belt'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 5 AND item_entry = 33583;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29099, item_name = 'Greaves of Malorne'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 6 AND item_entry = 25690;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28987, item_name = 'Marshal''s Leather Boots'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 7 AND item_entry = 25691;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33580, item_name = 'Band of the Swift Paw'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 8 AND item_entry = 30944;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29097, item_name = 'Gauntlets of Malorne'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 9 AND item_entry = 30943;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29278, item_name = 'Violet Signet'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 10 AND item_entry = 29384;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33054, item_name = 'The Seal of Danzalar'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 11 AND item_entry = 29278;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32658, item_name = 'Badge of Tenacity'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 12 AND item_entry = 34473;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34473, item_name = 'Commendation of Kael''thas'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 13 AND item_entry = 32658;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30120, item_name = 'Destroyer Battle-Helm'
WHERE phase = 2 AND class = 1 AND tab = 0 AND slot = 0 AND item_entry = 32373;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30866, item_name = 'Blood-stained Pauldrons'
WHERE phase = 2 AND class = 1 AND tab = 0 AND slot = 2 AND item_entry = 30122;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30081, item_name = 'Warboots of Obliteration'
WHERE phase = 2 AND class = 1 AND tab = 0 AND slot = 7 AND item_entry = 32345;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29300, item_name = 'Band of Eternity'
WHERE phase = 2 AND class = 1 AND tab = 0 AND slot = 10 AND item_entry = 29997;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34887, item_name = 'Angelista''s Revenge'
WHERE phase = 2 AND class = 1 AND tab = 0 AND slot = 11 AND item_entry = 32335;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32505, item_name = 'Madness of the Betrayer'
WHERE phase = 2 AND class = 1 AND tab = 0 AND slot = 13 AND item_entry = 35702;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30120, item_name = 'Destroyer Battle-Helm'
WHERE phase = 2 AND class = 1 AND tab = 1 AND slot = 0 AND item_entry = 32373;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30866, item_name = 'Blood-stained Pauldrons'
WHERE phase = 2 AND class = 1 AND tab = 1 AND slot = 2 AND item_entry = 30122;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30081, item_name = 'Warboots of Obliteration'
WHERE phase = 2 AND class = 1 AND tab = 1 AND slot = 7 AND item_entry = 32345;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29300, item_name = 'Band of Eternity'
WHERE phase = 2 AND class = 1 AND tab = 1 AND slot = 10 AND item_entry = 29997;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34887, item_name = 'Angelista''s Revenge'
WHERE phase = 2 AND class = 1 AND tab = 1 AND slot = 11 AND item_entry = 32335;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32505, item_name = 'Madness of the Betrayer'
WHERE phase = 2 AND class = 1 AND tab = 1 AND slot = 13 AND item_entry = 35702;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30103, item_name = 'Fang of Vashj'
WHERE phase = 2 AND class = 1 AND tab = 1 AND slot = 16 AND item_entry = 30865;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30115, item_name = 'Destroyer Greathelm'
WHERE phase = 2 AND class = 1 AND tab = 2 AND slot = 0 AND item_entry = 33421;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30017, item_name = 'Telonicus''s Pendant of Mayhem'
WHERE phase = 2 AND class = 1 AND tab = 2 AND slot = 1 AND item_entry = 32362;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30896, item_name = 'Glory of the Defender'
WHERE phase = 2 AND class = 1 AND tab = 2 AND slot = 4 AND item_entry = 30113;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34941, item_name = 'Girdle of the Fearless'
WHERE phase = 2 AND class = 1 AND tab = 2 AND slot = 5 AND item_entry = 32333;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29279, item_name = 'Violet Signet of the Great Protector'
WHERE phase = 2 AND class = 1 AND tab = 2 AND slot = 10 AND item_entry = 32261;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34888, item_name = 'Ring of the Stalwart Protector'
WHERE phase = 2 AND class = 1 AND tab = 2 AND slot = 11 AND item_entry = 33499;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32505, item_name = 'Madness of the Betrayer'
WHERE phase = 2 AND class = 1 AND tab = 2 AND slot = 12 AND item_entry = 35693;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34473, item_name = 'Commendation of Kael''thas'
WHERE phase = 2 AND class = 1 AND tab = 2 AND slot = 13 AND item_entry = 32501;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28660, item_name = 'Gilded Thorium Cloak'
WHERE phase = 2 AND class = 1 AND tab = 2 AND slot = 14 AND item_entry = 34010;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30048, item_name = 'Brighthelm of Justice'
WHERE phase = 2 AND class = 2 AND tab = 0 AND slot = 0 AND item_entry = 30136;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33281, item_name = 'Brooch of Nature''s Mercy'
WHERE phase = 2 AND class = 2 AND tab = 0 AND slot = 1 AND item_entry = 32370;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30138, item_name = 'Crystalforge Pauldrons'
WHERE phase = 2 AND class = 2 AND tab = 0 AND slot = 2 AND item_entry = 30084;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32571, item_name = 'Dawnsteel Bracers'
WHERE phase = 2 AND class = 2 AND tab = 0 AND slot = 8 AND item_entry = 30862;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29920, item_name = 'Phoenix-Ring of Rebirth'
WHERE phase = 2 AND class = 2 AND tab = 0 AND slot = 10 AND item_entry = 33498;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28727, item_name = 'Pendant of the Violet Eye'
WHERE phase = 2 AND class = 2 AND tab = 0 AND slot = 12 AND item_entry = 33828;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29989, item_name = 'Sunshower Light Cloak'
WHERE phase = 2 AND class = 2 AND tab = 0 AND slot = 14 AND item_entry = 34012;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30882, item_name = 'Bastion of Light'
WHERE phase = 2 AND class = 2 AND tab = 0 AND slot = 16 AND item_entry = 32255;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34945, item_name = 'Shattrath Protectorate''s Breastplate'
WHERE phase = 2 AND class = 2 AND tab = 1 AND slot = 4 AND item_entry = 34939;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34946, item_name = 'Inscribed Legplates of the Aldor'
WHERE phase = 2 AND class = 2 AND tab = 1 AND slot = 6 AND item_entry = 33515;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34947, item_name = 'Blue''s Greaves of the Righteous Guardian'
WHERE phase = 2 AND class = 2 AND tab = 1 AND slot = 7 AND item_entry = 30031;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34888, item_name = 'Ring of the Stalwart Protector'
WHERE phase = 2 AND class = 2 AND tab = 1 AND slot = 10 AND item_entry = 33499;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29279, item_name = 'Violet Signet of the Great Protector'
WHERE phase = 2 AND class = 2 AND tab = 1 AND slot = 11 AND item_entry = 30083;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34473, item_name = 'Commendation of Kael''thas'
WHERE phase = 2 AND class = 2 AND tab = 1 AND slot = 12 AND item_entry = 35693;
UPDATE ai_playerbot_fixed_gear SET item_entry = 37128, item_name = 'Balebrew Charm'
WHERE phase = 2 AND class = 2 AND tab = 1 AND slot = 13 AND item_entry = 32501;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28660, item_name = 'Gilded Thorium Cloak'
WHERE phase = 2 AND class = 2 AND tab = 1 AND slot = 14 AND item_entry = 29925;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30874, item_name = 'The Unbreakable Will'
WHERE phase = 2 AND class = 2 AND tab = 1 AND slot = 15 AND item_entry = 33467;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34011, item_name = 'Illidari Runeshield'
WHERE phase = 2 AND class = 2 AND tab = 1 AND slot = 16 AND item_entry = 33326;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32266, item_name = 'Ring of Deceitful Intent'
WHERE phase = 2 AND class = 2 AND tab = 2 AND slot = 11 AND item_entry = 32335;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32505, item_name = 'Madness of the Betrayer'
WHERE phase = 2 AND class = 2 AND tab = 2 AND slot = 13 AND item_entry = 35702;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29300, item_name = 'Band of Eternity'
WHERE phase = 2 AND class = 3 AND tab = 0 AND slot = 10 AND item_entry = 32266;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34887, item_name = 'Angelista''s Revenge'
WHERE phase = 2 AND class = 3 AND tab = 0 AND slot = 11 AND item_entry = 29997;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33491, item_name = 'Tuskbreaker'
WHERE phase = 2 AND class = 3 AND tab = 0 AND slot = 17 AND item_entry = 29949;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29300, item_name = 'Band of Eternity'
WHERE phase = 2 AND class = 3 AND tab = 1 AND slot = 10 AND item_entry = 32266;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34887, item_name = 'Angelista''s Revenge'
WHERE phase = 2 AND class = 3 AND tab = 1 AND slot = 11 AND item_entry = 29997;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33491, item_name = 'Tuskbreaker'
WHERE phase = 2 AND class = 3 AND tab = 1 AND slot = 17 AND item_entry = 29949;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29300, item_name = 'Band of Eternity'
WHERE phase = 2 AND class = 3 AND tab = 2 AND slot = 10 AND item_entry = 32266;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34887, item_name = 'Angelista''s Revenge'
WHERE phase = 2 AND class = 3 AND tab = 2 AND slot = 11 AND item_entry = 29997;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33491, item_name = 'Tuskbreaker'
WHERE phase = 2 AND class = 3 AND tab = 2 AND slot = 17 AND item_entry = 29949;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32366, item_name = 'Shadowmaster''s Boots'
WHERE phase = 2 AND class = 4 AND tab = 0 AND slot = 7 AND item_entry = 30891;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32580, item_name = 'Swiftstrike Bracers'
WHERE phase = 2 AND class = 4 AND tab = 0 AND slot = 8 AND item_entry = 32324;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29300, item_name = 'Band of Eternity'
WHERE phase = 2 AND class = 4 AND tab = 0 AND slot = 11 AND item_entry = 29997;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33491, item_name = 'Tuskbreaker'
WHERE phase = 2 AND class = 4 AND tab = 0 AND slot = 17 AND item_entry = 29949;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32366, item_name = 'Shadowmaster''s Boots'
WHERE phase = 2 AND class = 4 AND tab = 1 AND slot = 7 AND item_entry = 30891;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32580, item_name = 'Swiftstrike Bracers'
WHERE phase = 2 AND class = 4 AND tab = 1 AND slot = 8 AND item_entry = 32324;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29300, item_name = 'Band of Eternity'
WHERE phase = 2 AND class = 4 AND tab = 1 AND slot = 11 AND item_entry = 29997;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30881, item_name = 'Blade of Infamy'
WHERE phase = 2 AND class = 4 AND tab = 1 AND slot = 15 AND item_entry = 30082;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33491, item_name = 'Tuskbreaker'
WHERE phase = 2 AND class = 4 AND tab = 1 AND slot = 17 AND item_entry = 29949;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28732, item_name = 'Cowl of Defiance'
WHERE phase = 2 AND class = 4 AND tab = 2 AND slot = 0 AND item_entry = 28796;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29995, item_name = 'Leggings of Murderous Intent'
WHERE phase = 2 AND class = 4 AND tab = 2 AND slot = 6 AND item_entry = 34928;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32366, item_name = 'Shadowmaster''s Boots'
WHERE phase = 2 AND class = 4 AND tab = 2 AND slot = 7 AND item_entry = 30891;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32580, item_name = 'Swiftstrike Bracers'
WHERE phase = 2 AND class = 4 AND tab = 2 AND slot = 8 AND item_entry = 32324;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29300, item_name = 'Band of Eternity'
WHERE phase = 2 AND class = 4 AND tab = 2 AND slot = 10 AND item_entry = 32266;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34887, item_name = 'Angelista''s Revenge'
WHERE phase = 2 AND class = 4 AND tab = 2 AND slot = 11 AND item_entry = 29997;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29994, item_name = 'Thalassian Wildercloak'
WHERE phase = 2 AND class = 4 AND tab = 2 AND slot = 14 AND item_entry = 32323;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30881, item_name = 'Blade of Infamy'
WHERE phase = 2 AND class = 4 AND tab = 2 AND slot = 15 AND item_entry = 30082;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33491, item_name = 'Tuskbreaker'
WHERE phase = 2 AND class = 4 AND tab = 2 AND slot = 17 AND item_entry = 29949;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33585, item_name = 'Achromic Trousers of the Naaru'
WHERE phase = 2 AND class = 5 AND tab = 0 AND slot = 6 AND item_entry = 34925;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30110, item_name = 'Coral Band of the Revived'
WHERE phase = 2 AND class = 5 AND tab = 0 AND slot = 11 AND item_entry = 32238;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34580, item_name = 'Battlemaster''s Perseverance'
WHERE phase = 2 AND class = 5 AND tab = 0 AND slot = 12 AND item_entry = 33828;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30152, item_name = 'Cowl of the Avatar'
WHERE phase = 2 AND class = 5 AND tab = 1 AND slot = 0 AND item_entry = 27410;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33585, item_name = 'Achromic Trousers of the Naaru'
WHERE phase = 2 AND class = 5 AND tab = 1 AND slot = 6 AND item_entry = 30153;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30110, item_name = 'Coral Band of the Revived'
WHERE phase = 2 AND class = 5 AND tab = 1 AND slot = 11 AND item_entry = 32238;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34580, item_name = 'Battlemaster''s Perseverance'
WHERE phase = 2 AND class = 5 AND tab = 1 AND slot = 12 AND item_entry = 33828;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33453, item_name = 'Hood of Hexing'
WHERE phase = 2 AND class = 5 AND tab = 2 AND slot = 0 AND item_entry = 28804;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32349, item_name = 'Translucent Spellthread Necklace'
WHERE phase = 2 AND class = 5 AND tab = 2 AND slot = 1 AND item_entry = 33466;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32338, item_name = 'Blood-cursed Shoulderpads'
WHERE phase = 2 AND class = 5 AND tab = 2 AND slot = 2 AND item_entry = 33489;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34936, item_name = 'Tormented Demonsoul Robes'
WHERE phase = 2 AND class = 5 AND tab = 2 AND slot = 4 AND item_entry = 33317;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30916, item_name = 'Leggings of Channeled Elements'
WHERE phase = 2 AND class = 5 AND tab = 2 AND slot = 6 AND item_entry = 33584;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30050, item_name = 'Boots of the Shifting Nightmare'
WHERE phase = 2 AND class = 5 AND tab = 2 AND slot = 7 AND item_entry = 33357;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29982, item_name = 'Wand of the Forgotten Star'
WHERE phase = 2 AND class = 5 AND tab = 2 AND slot = 17 AND item_entry = 32343;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30173, item_name = 'Cataclysm Shoulderpads'
WHERE phase = 2 AND class = 7 AND tab = 0 AND slot = 2 AND item_entry = 33970;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32592, item_name = 'Chestguard of Relentless Storms'
WHERE phase = 2 AND class = 7 AND tab = 0 AND slot = 4 AND item_entry = 30169;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32242, item_name = 'Boots of Oceanic Fury'
WHERE phase = 2 AND class = 7 AND tab = 0 AND slot = 7 AND item_entry = 28810;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35282, item_name = 'Sin''dorei Band of Dominance'
WHERE phase = 2 AND class = 7 AND tab = 0 AND slot = 10 AND item_entry = 33497;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32331, item_name = 'Cloak of the Illidari Council'
WHERE phase = 2 AND class = 7 AND tab = 0 AND slot = 14 AND item_entry = 28766;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32237, item_name = 'The Maelstrom''s Fury'
WHERE phase = 2 AND class = 7 AND tab = 0 AND slot = 15 AND item_entry = 33354;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29268, item_name = 'Mazthoril Honor Shield'
WHERE phase = 2 AND class = 7 AND tab = 0 AND slot = 16 AND item_entry = 34011;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30194, item_name = 'Cataclysm Shoulderplates'
WHERE phase = 2 AND class = 7 AND tab = 1 AND slot = 2 AND item_entry = 32264;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34912, item_name = 'Scaled Drakeskin Chestguard'
WHERE phase = 2 AND class = 7 AND tab = 1 AND slot = 4 AND item_entry = 30185;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30919, item_name = 'Valestalker Girdle'
WHERE phase = 2 AND class = 7 AND tab = 1 AND slot = 5 AND item_entry = 32346;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34887, item_name = 'Angelista''s Revenge'
WHERE phase = 2 AND class = 7 AND tab = 1 AND slot = 10 AND item_entry = 29997;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29300, item_name = 'Band of Eternity'
WHERE phase = 2 AND class = 7 AND tab = 1 AND slot = 11 AND item_entry = 32335;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32505, item_name = 'Madness of the Betrayer'
WHERE phase = 2 AND class = 7 AND tab = 1 AND slot = 13 AND item_entry = 35702;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34580, item_name = 'Battlemaster''s Perseverance'
WHERE phase = 2 AND class = 7 AND tab = 2 AND slot = 12 AND item_entry = 33828;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29458, item_name = 'Aegis of the Vindicator'
WHERE phase = 2 AND class = 7 AND tab = 2 AND slot = 16 AND item_entry = 32255;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30206, item_name = 'Cowl of Tirisfal'
WHERE phase = 2 AND class = 8 AND tab = 0 AND slot = 0 AND item_entry = 27488;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32589, item_name = 'Hellfire-Encased Pendant'
WHERE phase = 2 AND class = 8 AND tab = 0 AND slot = 1 AND item_entry = 32349;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32327, item_name = 'Robe of the Shadow Council'
WHERE phase = 2 AND class = 8 AND tab = 0 AND slot = 4 AND item_entry = 30196;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30020, item_name = 'Fire-Cord of the Magus'
WHERE phase = 2 AND class = 8 AND tab = 0 AND slot = 5 AND item_entry = 30064;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33497, item_name = 'Mana Attuned Band'
WHERE phase = 2 AND class = 8 AND tab = 0 AND slot = 10 AND item_entry = 34889;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32779, item_name = 'Band of Frigid Elements'
WHERE phase = 2 AND class = 8 AND tab = 0 AND slot = 11 AND item_entry = 32247;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28789, item_name = 'Eye of Magtheridon'
WHERE phase = 2 AND class = 8 AND tab = 0 AND slot = 12 AND item_entry = 30720;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32331, item_name = 'Cloak of the Illidari Council'
WHERE phase = 2 AND class = 8 AND tab = 0 AND slot = 14 AND item_entry = 28766;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29988, item_name = 'The Nexus Key'
WHERE phase = 2 AND class = 8 AND tab = 0 AND slot = 15 AND item_entry = 32055;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28783, item_name = 'Eredar Wand of Obliteration'
WHERE phase = 2 AND class = 8 AND tab = 0 AND slot = 17 AND item_entry = 32343;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32589, item_name = 'Hellfire-Encased Pendant'
WHERE phase = 2 AND class = 8 AND tab = 1 AND slot = 1 AND item_entry = 32349;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34936, item_name = 'Tormented Demonsoul Robes'
WHERE phase = 2 AND class = 8 AND tab = 1 AND slot = 4 AND item_entry = 30107;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32779, item_name = 'Band of Frigid Elements'
WHERE phase = 2 AND class = 8 AND tab = 1 AND slot = 10 AND item_entry = 33497;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32331, item_name = 'Cloak of the Illidari Council'
WHERE phase = 2 AND class = 8 AND tab = 1 AND slot = 14 AND item_entry = 28766;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29988, item_name = 'The Nexus Key'
WHERE phase = 2 AND class = 8 AND tab = 1 AND slot = 15 AND item_entry = 32055;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32589, item_name = 'Hellfire-Encased Pendant'
WHERE phase = 2 AND class = 8 AND tab = 2 AND slot = 1 AND item_entry = 32349;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34936, item_name = 'Tormented Demonsoul Robes'
WHERE phase = 2 AND class = 8 AND tab = 2 AND slot = 4 AND item_entry = 30107;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30038, item_name = 'Belt of Blasting'
WHERE phase = 2 AND class = 8 AND tab = 2 AND slot = 5 AND item_entry = 33291;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30894, item_name = 'Blue Suede Shoes'
WHERE phase = 2 AND class = 8 AND tab = 2 AND slot = 7 AND item_entry = 30037;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32779, item_name = 'Band of Frigid Elements'
WHERE phase = 2 AND class = 8 AND tab = 2 AND slot = 11 AND item_entry = 34889;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29988, item_name = 'The Nexus Key'
WHERE phase = 2 AND class = 8 AND tab = 2 AND slot = 15 AND item_entry = 32055;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30107, item_name = 'Vestments of the Sea-Witch'
WHERE phase = 2 AND class = 9 AND tab = 0 AND slot = 4 AND item_entry = 34917;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32256, item_name = 'Waistwrap of Infinity'
WHERE phase = 2 AND class = 9 AND tab = 0 AND slot = 5 AND item_entry = 30038;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33584, item_name = 'Pantaloons of Arcane Annihilation'
WHERE phase = 2 AND class = 9 AND tab = 0 AND slot = 6 AND item_entry = 30916;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33357, item_name = 'Footpads of Madness'
WHERE phase = 2 AND class = 9 AND tab = 0 AND slot = 7 AND item_entry = 30050;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32586, item_name = 'Bracers of Nimble Thought'
WHERE phase = 2 AND class = 9 AND tab = 0 AND slot = 8 AND item_entry = 32270;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34938, item_name = 'Enslaved Doomguard Soulgrips'
WHERE phase = 2 AND class = 9 AND tab = 0 AND slot = 9 AND item_entry = 29987;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29988, item_name = 'The Nexus Key'
WHERE phase = 2 AND class = 9 AND tab = 0 AND slot = 15 AND item_entry = 32055;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30107, item_name = 'Vestments of the Sea-Witch'
WHERE phase = 2 AND class = 9 AND tab = 1 AND slot = 4 AND item_entry = 34917;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32256, item_name = 'Waistwrap of Infinity'
WHERE phase = 2 AND class = 9 AND tab = 1 AND slot = 5 AND item_entry = 30038;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33584, item_name = 'Pantaloons of Arcane Annihilation'
WHERE phase = 2 AND class = 9 AND tab = 1 AND slot = 6 AND item_entry = 30916;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33357, item_name = 'Footpads of Madness'
WHERE phase = 2 AND class = 9 AND tab = 1 AND slot = 7 AND item_entry = 34919;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32586, item_name = 'Bracers of Nimble Thought'
WHERE phase = 2 AND class = 9 AND tab = 1 AND slot = 8 AND item_entry = 32270;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34938, item_name = 'Enslaved Doomguard Soulgrips'
WHERE phase = 2 AND class = 9 AND tab = 1 AND slot = 9 AND item_entry = 29987;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29988, item_name = 'The Nexus Key'
WHERE phase = 2 AND class = 9 AND tab = 1 AND slot = 15 AND item_entry = 32055;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30107, item_name = 'Vestments of the Sea-Witch'
WHERE phase = 2 AND class = 9 AND tab = 2 AND slot = 4 AND item_entry = 34917;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32256, item_name = 'Waistwrap of Infinity'
WHERE phase = 2 AND class = 9 AND tab = 2 AND slot = 5 AND item_entry = 30038;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33584, item_name = 'Pantaloons of Arcane Annihilation'
WHERE phase = 2 AND class = 9 AND tab = 2 AND slot = 6 AND item_entry = 34918;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33357, item_name = 'Footpads of Madness'
WHERE phase = 2 AND class = 9 AND tab = 2 AND slot = 7 AND item_entry = 30894;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32586, item_name = 'Bracers of Nimble Thought'
WHERE phase = 2 AND class = 9 AND tab = 2 AND slot = 8 AND item_entry = 32270;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34938, item_name = 'Enslaved Doomguard Soulgrips'
WHERE phase = 2 AND class = 9 AND tab = 2 AND slot = 9 AND item_entry = 29987;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32247, item_name = 'Ring of Captured Storms'
WHERE phase = 2 AND class = 9 AND tab = 2 AND slot = 11 AND item_entry = 34889;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32590, item_name = 'Nethervoid Cloak'
WHERE phase = 2 AND class = 9 AND tab = 2 AND slot = 14 AND item_entry = 28766;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29988, item_name = 'The Nexus Key'
WHERE phase = 2 AND class = 9 AND tab = 2 AND slot = 15 AND item_entry = 32055;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29982, item_name = 'Wand of the Forgotten Star'
WHERE phase = 2 AND class = 9 AND tab = 2 AND slot = 17 AND item_entry = 32343;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33973, item_name = 'Pauldrons of Tribal Fury'
WHERE phase = 2 AND class = 11 AND tab = 0 AND slot = 2 AND item_entry = 30235;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30231, item_name = 'Nordrassil Chestpiece'
WHERE phase = 2 AND class = 11 AND tab = 0 AND slot = 4 AND item_entry = 34903;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32055, item_name = 'Merciless Gladiator''s War Staff'
WHERE phase = 2 AND class = 11 AND tab = 0 AND slot = 15 AND item_entry = 29988;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33479, item_name = 'Grimgrin Faceguard'
WHERE phase = 2 AND class = 11 AND tab = 1 AND slot = 0 AND item_entry = 8345;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32362, item_name = 'Pendant of Titans'
WHERE phase = 2 AND class = 11 AND tab = 1 AND slot = 1 AND item_entry = 30017;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33300, item_name = 'Shoulderpads of Dancing Blades'
WHERE phase = 2 AND class = 11 AND tab = 1 AND slot = 2 AND item_entry = 34613;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33583, item_name = 'Waistguard of the Great Beast'
WHERE phase = 2 AND class = 11 AND tab = 1 AND slot = 5 AND item_entry = 30106;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30898, item_name = 'Shady Dealer''s Pantaloons'
WHERE phase = 2 AND class = 11 AND tab = 1 AND slot = 6 AND item_entry = 34928;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30674, item_name = 'Zierhut''s Lost Treads'
WHERE phase = 2 AND class = 11 AND tab = 1 AND slot = 7 AND item_entry = 30891;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30944, item_name = 'Umberhowl''s Collar'
WHERE phase = 2 AND class = 11 AND tab = 1 AND slot = 8 AND item_entry = 32580;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30943, item_name = 'Verdant Gloves'
WHERE phase = 2 AND class = 11 AND tab = 1 AND slot = 9 AND item_entry = 29947;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29279, item_name = 'Violet Signet of the Great Protector'
WHERE phase = 2 AND class = 11 AND tab = 1 AND slot = 10 AND item_entry = 32266;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34888, item_name = 'Ring of the Stalwart Protector'
WHERE phase = 2 AND class = 11 AND tab = 1 AND slot = 11 AND item_entry = 33496;
UPDATE ai_playerbot_fixed_gear SET item_entry = 37128, item_name = 'Balebrew Charm'
WHERE phase = 2 AND class = 11 AND tab = 1 AND slot = 12 AND item_entry = 33831;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34473, item_name = 'Commendation of Kael''thas'
WHERE phase = 2 AND class = 11 AND tab = 1 AND slot = 13 AND item_entry = 32505;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34810, item_name = 'Cloak of Blade Turning'
WHERE phase = 2 AND class = 11 AND tab = 1 AND slot = 14 AND item_entry = 29994;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30111, item_name = 'Runetotem''s Mantle'
WHERE phase = 2 AND class = 11 AND tab = 2 AND slot = 2 AND item_entry = 30221;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30216, item_name = 'Nordrassil Chestguard'
WHERE phase = 2 AND class = 11 AND tab = 2 AND slot = 4 AND item_entry = 30899;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32339, item_name = 'Belt of Primal Majesty'
WHERE phase = 2 AND class = 11 AND tab = 2 AND slot = 5 AND item_entry = 33483;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33498, item_name = 'Signet of the Quiet Forest'
WHERE phase = 2 AND class = 11 AND tab = 2 AND slot = 11 AND item_entry = 34890;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34580, item_name = 'Battlemaster''s Perseverance'
WHERE phase = 2 AND class = 11 AND tab = 2 AND slot = 12 AND item_entry = 33828;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32337, item_name = 'Shroud of Forgiveness'
WHERE phase = 2 AND class = 11 AND tab = 2 AND slot = 14 AND item_entry = 29989;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32362, item_name = 'Pendant of Titans'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 1 AND item_entry = 30099;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30917, item_name = 'Razorfury Mantle'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 2 AND item_entry = 33300;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34906, item_name = 'Embrace of Everlasting Prowess'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 4 AND item_entry = 34927;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32802, item_name = 'Veteran''s Leather Belt'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 5 AND item_entry = 33583;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30229, item_name = 'Nordrassil Feral-Kilt'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 6 AND item_entry = 30898;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32790, item_name = 'Veteran''s Leather Boots'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 7 AND item_entry = 30674;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33893, item_name = 'Vindicator''s Leather Bracers'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 8 AND item_entry = 33887;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30223, item_name = 'Nordrassil Handgrips'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 9 AND item_entry = 30943;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29279, item_name = 'Violet Signet of the Great Protector'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 10 AND item_entry = 34888;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34888, item_name = 'Ring of the Stalwart Protector'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 11 AND item_entry = 29279;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34473, item_name = 'Commendation of Kael''thas'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 12 AND item_entry = 32658;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32505, item_name = 'Madness of the Betrayer'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 13 AND item_entry = 25829;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33593, item_name = 'Slikk''s Cloak of Placation'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 14 AND item_entry = 34810;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30972, item_name = 'Onslaught Battle-Helm'
WHERE phase = 3 AND class = 1 AND tab = 0 AND slot = 0 AND item_entry = 32373;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34177, item_name = 'Clutch of Demise'
WHERE phase = 3 AND class = 1 AND tab = 0 AND slot = 1 AND item_entry = 32260;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32608, item_name = 'Pillager''s Gauntlets'
WHERE phase = 3 AND class = 1 AND tab = 0 AND slot = 9 AND item_entry = 30969;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32526, item_name = 'Band of Devastation'
WHERE phase = 3 AND class = 1 AND tab = 0 AND slot = 10 AND item_entry = 29997;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34189, item_name = 'Band of Ruinous Delight'
WHERE phase = 3 AND class = 1 AND tab = 0 AND slot = 11 AND item_entry = 32335;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30972, item_name = 'Onslaught Battle-Helm'
WHERE phase = 3 AND class = 1 AND tab = 1 AND slot = 0 AND item_entry = 32373;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34177, item_name = 'Clutch of Demise'
WHERE phase = 3 AND class = 1 AND tab = 1 AND slot = 1 AND item_entry = 32260;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30979, item_name = 'Onslaught Shoulderblades'
WHERE phase = 3 AND class = 1 AND tab = 1 AND slot = 2 AND item_entry = 30866;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32568, item_name = 'Swiftsteel Bracers'
WHERE phase = 3 AND class = 1 AND tab = 1 AND slot = 8 AND item_entry = 34441;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32608, item_name = 'Pillager''s Gauntlets'
WHERE phase = 3 AND class = 1 AND tab = 1 AND slot = 9 AND item_entry = 30969;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32526, item_name = 'Band of Devastation'
WHERE phase = 3 AND class = 1 AND tab = 1 AND slot = 10 AND item_entry = 29997;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34189, item_name = 'Band of Ruinous Delight'
WHERE phase = 3 AND class = 1 AND tab = 1 AND slot = 11 AND item_entry = 32335;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30976, item_name = 'Onslaught Chestguard'
WHERE phase = 3 AND class = 1 AND tab = 2 AND slot = 4 AND item_entry = 34939;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30977, item_name = 'Onslaught Greaves'
WHERE phase = 3 AND class = 1 AND tab = 2 AND slot = 6 AND item_entry = 30978;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30969, item_name = 'Onslaught Gauntlets'
WHERE phase = 3 AND class = 1 AND tab = 2 AND slot = 9 AND item_entry = 32280;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29279, item_name = 'Violet Signet of the Great Protector'
WHERE phase = 3 AND class = 1 AND tab = 2 AND slot = 10 AND item_entry = 34213;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34888, item_name = 'Ring of the Stalwart Protector'
WHERE phase = 3 AND class = 1 AND tab = 2 AND slot = 11 AND item_entry = 29297;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32505, item_name = 'Madness of the Betrayer'
WHERE phase = 3 AND class = 1 AND tab = 2 AND slot = 12 AND item_entry = 32501;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34473, item_name = 'Commendation of Kael''thas'
WHERE phase = 3 AND class = 1 AND tab = 2 AND slot = 13 AND item_entry = 34428;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28660, item_name = 'Gilded Thorium Cloak'
WHERE phase = 3 AND class = 1 AND tab = 2 AND slot = 14 AND item_entry = 34190;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30048, item_name = 'Brighthelm of Justice'
WHERE phase = 3 AND class = 2 AND tab = 0 AND slot = 0 AND item_entry = 33327;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33281, item_name = 'Brooch of Nature''s Mercy'
WHERE phase = 3 AND class = 2 AND tab = 0 AND slot = 1 AND item_entry = 32370;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30084, item_name = 'Pauldrons of the Argent Sentinel'
WHERE phase = 3 AND class = 2 AND tab = 0 AND slot = 2 AND item_entry = 30996;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30994, item_name = 'Lightbringer Leggings'
WHERE phase = 3 AND class = 2 AND tab = 0 AND slot = 6 AND item_entry = 34922;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34559, item_name = 'Lightbringer Treads'
WHERE phase = 3 AND class = 2 AND tab = 0 AND slot = 7 AND item_entry = 32243;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32571, item_name = 'Dawnsteel Bracers'
WHERE phase = 3 AND class = 2 AND tab = 0 AND slot = 8 AND item_entry = 34432;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32238, item_name = 'Ring of Calming Waves'
WHERE phase = 3 AND class = 2 AND tab = 0 AND slot = 11 AND item_entry = 32528;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28727, item_name = 'Pendant of the Violet Eye'
WHERE phase = 3 AND class = 2 AND tab = 0 AND slot = 13 AND item_entry = 33828;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29989, item_name = 'Sunshower Light Cloak'
WHERE phase = 3 AND class = 2 AND tab = 0 AND slot = 14 AND item_entry = 34205;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30882, item_name = 'Bastion of Light'
WHERE phase = 3 AND class = 2 AND tab = 0 AND slot = 16 AND item_entry = 34231;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33950, item_name = 'Vengeful Gladiator''s Libram of Vengeance'
WHERE phase = 3 AND class = 2 AND tab = 0 AND slot = 17 AND item_entry = 23201;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32521, item_name = 'Faceplate of the Impenetrable'
WHERE phase = 3 AND class = 2 AND tab = 1 AND slot = 0 AND item_entry = 23535;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34178, item_name = 'Collar of the Pit Lord'
WHERE phase = 3 AND class = 2 AND tab = 1 AND slot = 1 AND item_entry = 30007;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33699, item_name = 'Vengeful Gladiator''s Lamellar Shoulders'
WHERE phase = 3 AND class = 2 AND tab = 1 AND slot = 2 AND item_entry = 32250;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34945, item_name = 'Shattrath Protectorate''s Breastplate'
WHERE phase = 3 AND class = 2 AND tab = 1 AND slot = 4 AND item_entry = 30991;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33698, item_name = 'Vengeful Gladiator''s Lamellar Legguards'
WHERE phase = 3 AND class = 2 AND tab = 1 AND slot = 6 AND item_entry = 30995;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34560, item_name = 'Lightbringer Stompers'
WHERE phase = 3 AND class = 2 AND tab = 1 AND slot = 7 AND item_entry = 34947;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34433, item_name = 'Lightbringer Wristguards'
WHERE phase = 3 AND class = 2 AND tab = 1 AND slot = 8 AND item_entry = 32279;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34888, item_name = 'Ring of the Stalwart Protector'
WHERE phase = 3 AND class = 2 AND tab = 1 AND slot = 10 AND item_entry = 33499;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29279, item_name = 'Violet Signet of the Great Protector'
WHERE phase = 3 AND class = 2 AND tab = 1 AND slot = 11 AND item_entry = 34213;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34473, item_name = 'Commendation of Kael''thas'
WHERE phase = 3 AND class = 2 AND tab = 1 AND slot = 12 AND item_entry = 32501;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28660, item_name = 'Gilded Thorium Cloak'
WHERE phase = 3 AND class = 2 AND tab = 1 AND slot = 14 AND item_entry = 34190;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33950, item_name = 'Vengeful Gladiator''s Libram of Vengeance'
WHERE phase = 3 AND class = 2 AND tab = 1 AND slot = 17 AND item_entry = 29388;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32497, item_name = 'Stormrage Signet Ring'
WHERE phase = 3 AND class = 2 AND tab = 2 AND slot = 11 AND item_entry = 32335;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32505, item_name = 'Madness of the Betrayer'
WHERE phase = 3 AND class = 2 AND tab = 2 AND slot = 13 AND item_entry = 33831;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33950, item_name = 'Vengeful Gladiator''s Libram of Vengeance'
WHERE phase = 3 AND class = 2 AND tab = 2 AND slot = 17 AND item_entry = 27484;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32264, item_name = 'Shoulders of the Hidden Predator'
WHERE phase = 3 AND class = 3 AND tab = 0 AND slot = 2 AND item_entry = 32575;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30907, item_name = 'Mail of Fevered Pursuit'
WHERE phase = 3 AND class = 3 AND tab = 0 AND slot = 4 AND item_entry = 30139;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32346, item_name = 'Boneweave Girdle'
WHERE phase = 3 AND class = 3 AND tab = 0 AND slot = 5 AND item_entry = 34549;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34443, item_name = 'Gronnstalker''s Bracers'
WHERE phase = 3 AND class = 3 AND tab = 0 AND slot = 8 AND item_entry = 32574;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30140, item_name = 'Rift Stalker Gauntlets'
WHERE phase = 3 AND class = 3 AND tab = 0 AND slot = 9 AND item_entry = 32234;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34189, item_name = 'Band of Ruinous Delight'
WHERE phase = 3 AND class = 3 AND tab = 0 AND slot = 11 AND item_entry = 32526;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32505, item_name = 'Madness of the Betrayer'
WHERE phase = 3 AND class = 3 AND tab = 0 AND slot = 12 AND item_entry = 34427;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32260, item_name = 'Choker of Endless Nightmares'
WHERE phase = 3 AND class = 3 AND tab = 1 AND slot = 1 AND item_entry = 34177;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32264, item_name = 'Shoulders of the Hidden Predator'
WHERE phase = 3 AND class = 3 AND tab = 1 AND slot = 2 AND item_entry = 32575;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30907, item_name = 'Mail of Fevered Pursuit'
WHERE phase = 3 AND class = 3 AND tab = 1 AND slot = 4 AND item_entry = 34912;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32346, item_name = 'Boneweave Girdle'
WHERE phase = 3 AND class = 3 AND tab = 1 AND slot = 5 AND item_entry = 34549;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30900, item_name = 'Bow-stitched Leggings'
WHERE phase = 3 AND class = 3 AND tab = 1 AND slot = 6 AND item_entry = 34914;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34443, item_name = 'Gronnstalker''s Bracers'
WHERE phase = 3 AND class = 3 AND tab = 1 AND slot = 8 AND item_entry = 32574;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29997, item_name = 'Band of the Ranger-General'
WHERE phase = 3 AND class = 3 AND tab = 1 AND slot = 11 AND item_entry = 32526;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32505, item_name = 'Madness of the Betrayer'
WHERE phase = 3 AND class = 3 AND tab = 1 AND slot = 12 AND item_entry = 34427;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32260, item_name = 'Choker of Endless Nightmares'
WHERE phase = 3 AND class = 3 AND tab = 2 AND slot = 1 AND item_entry = 34177;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32264, item_name = 'Shoulders of the Hidden Predator'
WHERE phase = 3 AND class = 3 AND tab = 2 AND slot = 2 AND item_entry = 32575;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30907, item_name = 'Mail of Fevered Pursuit'
WHERE phase = 3 AND class = 3 AND tab = 2 AND slot = 4 AND item_entry = 34912;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32346, item_name = 'Boneweave Girdle'
WHERE phase = 3 AND class = 3 AND tab = 2 AND slot = 5 AND item_entry = 34549;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30900, item_name = 'Bow-stitched Leggings'
WHERE phase = 3 AND class = 3 AND tab = 2 AND slot = 6 AND item_entry = 34914;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34443, item_name = 'Gronnstalker''s Bracers'
WHERE phase = 3 AND class = 3 AND tab = 2 AND slot = 8 AND item_entry = 32574;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29997, item_name = 'Band of the Ranger-General'
WHERE phase = 3 AND class = 3 AND tab = 2 AND slot = 11 AND item_entry = 32526;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32505, item_name = 'Madness of the Betrayer'
WHERE phase = 3 AND class = 3 AND tab = 2 AND slot = 12 AND item_entry = 34427;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31027, item_name = 'Slayer''s Helm'
WHERE phase = 3 AND class = 4 AND tab = 0 AND slot = 0 AND item_entry = 30146;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30149, item_name = 'Deathmantle Shoulderpads'
WHERE phase = 3 AND class = 4 AND tab = 0 AND slot = 2 AND item_entry = 31030;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34189, item_name = 'Band of Ruinous Delight'
WHERE phase = 3 AND class = 4 AND tab = 0 AND slot = 10 AND item_entry = 32266;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32526, item_name = 'Band of Devastation'
WHERE phase = 3 AND class = 4 AND tab = 0 AND slot = 11 AND item_entry = 29997;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32505, item_name = 'Madness of the Betrayer'
WHERE phase = 3 AND class = 4 AND tab = 0 AND slot = 12 AND item_entry = 34428;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29994, item_name = 'Thalassian Wildercloak'
WHERE phase = 3 AND class = 4 AND tab = 0 AND slot = 14 AND item_entry = 32323;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31027, item_name = 'Slayer''s Helm'
WHERE phase = 3 AND class = 4 AND tab = 1 AND slot = 0 AND item_entry = 30146;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30149, item_name = 'Deathmantle Shoulderpads'
WHERE phase = 3 AND class = 4 AND tab = 1 AND slot = 2 AND item_entry = 31030;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34189, item_name = 'Band of Ruinous Delight'
WHERE phase = 3 AND class = 4 AND tab = 1 AND slot = 10 AND item_entry = 32266;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32526, item_name = 'Band of Devastation'
WHERE phase = 3 AND class = 4 AND tab = 1 AND slot = 11 AND item_entry = 29997;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32505, item_name = 'Madness of the Betrayer'
WHERE phase = 3 AND class = 4 AND tab = 1 AND slot = 12 AND item_entry = 34428;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29994, item_name = 'Thalassian Wildercloak'
WHERE phase = 3 AND class = 4 AND tab = 1 AND slot = 14 AND item_entry = 32323;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31028, item_name = 'Slayer''s Chestguard'
WHERE phase = 3 AND class = 4 AND tab = 2 AND slot = 4 AND item_entry = 34927;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29995, item_name = 'Leggings of Murderous Intent'
WHERE phase = 3 AND class = 4 AND tab = 2 AND slot = 6 AND item_entry = 34928;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32347, item_name = 'Grips of Damnation'
WHERE phase = 3 AND class = 4 AND tab = 2 AND slot = 9 AND item_entry = 31026;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34189, item_name = 'Band of Ruinous Delight'
WHERE phase = 3 AND class = 4 AND tab = 2 AND slot = 10 AND item_entry = 32266;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32526, item_name = 'Band of Devastation'
WHERE phase = 3 AND class = 4 AND tab = 2 AND slot = 11 AND item_entry = 29997;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32505, item_name = 'Madness of the Betrayer'
WHERE phase = 3 AND class = 4 AND tab = 2 AND slot = 12 AND item_entry = 34428;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29994, item_name = 'Thalassian Wildercloak'
WHERE phase = 3 AND class = 4 AND tab = 2 AND slot = 14 AND item_entry = 32323;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31063, item_name = 'Cowl of Absolution'
WHERE phase = 3 AND class = 5 AND tab = 0 AND slot = 0 AND item_entry = 29990;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33281, item_name = 'Brooch of Nature''s Mercy'
WHERE phase = 3 AND class = 5 AND tab = 0 AND slot = 1 AND item_entry = 32370;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30895, item_name = 'Angelista''s Sash'
WHERE phase = 3 AND class = 5 AND tab = 0 AND slot = 5 AND item_entry = 34527;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33585, item_name = 'Achromic Trousers of the Naaru'
WHERE phase = 3 AND class = 5 AND tab = 0 AND slot = 6 AND item_entry = 34925;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34166, item_name = 'Band of Lucent Beams'
WHERE phase = 3 AND class = 5 AND tab = 0 AND slot = 10 AND item_entry = 32528;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32496, item_name = 'Memento of Tyrande'
WHERE phase = 3 AND class = 5 AND tab = 0 AND slot = 13 AND item_entry = 33828;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33281, item_name = 'Brooch of Nature''s Mercy'
WHERE phase = 3 AND class = 5 AND tab = 1 AND slot = 1 AND item_entry = 32370;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30154, item_name = 'Mantle of the Avatar'
WHERE phase = 3 AND class = 5 AND tab = 1 AND slot = 2 AND item_entry = 31069;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31068, item_name = 'Breeches of Absolution'
WHERE phase = 3 AND class = 5 AND tab = 1 AND slot = 6 AND item_entry = 30153;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34166, item_name = 'Band of Lucent Beams'
WHERE phase = 3 AND class = 5 AND tab = 1 AND slot = 11 AND item_entry = 33498;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32496, item_name = 'Memento of Tyrande'
WHERE phase = 3 AND class = 5 AND tab = 1 AND slot = 13 AND item_entry = 33828;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32338, item_name = 'Blood-cursed Shoulderpads'
WHERE phase = 3 AND class = 5 AND tab = 2 AND slot = 2 AND item_entry = 32587;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32247, item_name = 'Ring of Captured Storms'
WHERE phase = 3 AND class = 5 AND tab = 2 AND slot = 11 AND item_entry = 32527;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28789, item_name = 'Eye of Magtheridon'
WHERE phase = 3 AND class = 5 AND tab = 2 AND slot = 13 AND item_entry = 33829;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29982, item_name = 'Wand of the Forgotten Star'
WHERE phase = 3 AND class = 5 AND tab = 2 AND slot = 17 AND item_entry = 34347;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31014, item_name = 'Skyshatter Headguard'
WHERE phase = 3 AND class = 7 AND tab = 0 AND slot = 0 AND item_entry = 12549;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32349, item_name = 'Translucent Spellthread Necklace'
WHERE phase = 3 AND class = 7 AND tab = 0 AND slot = 1 AND item_entry = 34204;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33970, item_name = 'Pauldrons of the Furious Elements'
WHERE phase = 3 AND class = 7 AND tab = 0 AND slot = 2 AND item_entry = 31294;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32592, item_name = 'Chestguard of Relentless Storms'
WHERE phase = 3 AND class = 7 AND tab = 0 AND slot = 4 AND item_entry = 24357;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34542, item_name = 'Skyshatter Cord'
WHERE phase = 3 AND class = 7 AND tab = 0 AND slot = 5 AND item_entry = 29244;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34934, item_name = 'Rushing Storm Kilt'
WHERE phase = 3 AND class = 7 AND tab = 0 AND slot = 6 AND item_entry = 31020;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34350, item_name = 'Gauntlets of the Ancient Shadowmoon'
WHERE phase = 3 AND class = 7 AND tab = 0 AND slot = 9 AND item_entry = 31008;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34230, item_name = 'Ring of Omnipotence'
WHERE phase = 3 AND class = 7 AND tab = 0 AND slot = 10 AND item_entry = 33497;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28789, item_name = 'Eye of Magtheridon'
WHERE phase = 3 AND class = 7 AND tab = 0 AND slot = 13 AND item_entry = 33829;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34176, item_name = 'Reign of Misery'
WHERE phase = 3 AND class = 7 AND tab = 0 AND slot = 15 AND item_entry = 35014;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33953, item_name = 'Vengeful Gladiator''s Totem of Survival'
WHERE phase = 3 AND class = 7 AND tab = 0 AND slot = 17 AND item_entry = 28248;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31015, item_name = 'Skyshatter Cover'
WHERE phase = 3 AND class = 7 AND tab = 1 AND slot = 0 AND item_entry = 25683;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34914, item_name = 'Leggings of the Pursuit'
WHERE phase = 3 AND class = 7 AND tab = 1 AND slot = 6 AND item_entry = 31021;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34189, item_name = 'Band of Ruinous Delight'
WHERE phase = 3 AND class = 7 AND tab = 1 AND slot = 10 AND item_entry = 29997;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32505, item_name = 'Madness of the Betrayer'
WHERE phase = 3 AND class = 7 AND tab = 1 AND slot = 12 AND item_entry = 34428;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33953, item_name = 'Vengeful Gladiator''s Totem of Survival'
WHERE phase = 3 AND class = 7 AND tab = 1 AND slot = 17 AND item_entry = 27815;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32241, item_name = 'Helm of Soothing Currents'
WHERE phase = 3 AND class = 7 AND tab = 2 AND slot = 0 AND item_entry = 31012;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33281, item_name = 'Brooch of Nature''s Mercy'
WHERE phase = 3 AND class = 7 AND tab = 2 AND slot = 1 AND item_entry = 37929;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33469, item_name = 'Hauberk of the Empire''s Champion'
WHERE phase = 3 AND class = 7 AND tab = 2 AND slot = 4 AND item_entry = 30887;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34438, item_name = 'Skyshatter Bracers'
WHERE phase = 3 AND class = 7 AND tab = 2 AND slot = 8 AND item_entry = 32577;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34166, item_name = 'Band of Lucent Beams'
WHERE phase = 3 AND class = 7 AND tab = 2 AND slot = 11 AND item_entry = 32528;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32496, item_name = 'Memento of Tyrande'
WHERE phase = 3 AND class = 7 AND tab = 2 AND slot = 13 AND item_entry = 34429;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33953, item_name = 'Vengeful Gladiator''s Totem of Survival'
WHERE phase = 3 AND class = 7 AND tab = 2 AND slot = 17 AND item_entry = 28523;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32589, item_name = 'Hellfire-Encased Pendant'
WHERE phase = 3 AND class = 8 AND tab = 0 AND slot = 1 AND item_entry = 34204;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31058, item_name = 'Leggings of the Tempest'
WHERE phase = 3 AND class = 8 AND tab = 0 AND slot = 6 AND item_entry = 30207;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34574, item_name = 'Boots of the Tempest'
WHERE phase = 3 AND class = 8 AND tab = 0 AND slot = 7 AND item_entry = 30894;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34447, item_name = 'Bracers of the Tempest'
WHERE phase = 3 AND class = 8 AND tab = 0 AND slot = 8 AND item_entry = 32270;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30205, item_name = 'Gloves of Tirisfal'
WHERE phase = 3 AND class = 8 AND tab = 0 AND slot = 9 AND item_entry = 31055;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32779, item_name = 'Band of Frigid Elements'
WHERE phase = 3 AND class = 8 AND tab = 0 AND slot = 10 AND item_entry = 34889;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34230, item_name = 'Ring of Omnipotence'
WHERE phase = 3 AND class = 8 AND tab = 0 AND slot = 11 AND item_entry = 32247;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28789, item_name = 'Eye of Magtheridon'
WHERE phase = 3 AND class = 8 AND tab = 0 AND slot = 13 AND item_entry = 30720;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32374, item_name = 'Zhar''doom, Greatstaff of the Devourer'
WHERE phase = 3 AND class = 8 AND tab = 0 AND slot = 15 AND item_entry = 34987;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34347, item_name = 'Wand of the Demonsoul'
WHERE phase = 3 AND class = 8 AND tab = 0 AND slot = 17 AND item_entry = 32343;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32589, item_name = 'Hellfire-Encased Pendant'
WHERE phase = 3 AND class = 8 AND tab = 1 AND slot = 1 AND item_entry = 34204;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34557, item_name = 'Belt of the Tempest'
WHERE phase = 3 AND class = 8 AND tab = 1 AND slot = 5 AND item_entry = 29241;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30916, item_name = 'Leggings of Channeled Elements'
WHERE phase = 3 AND class = 8 AND tab = 1 AND slot = 6 AND item_entry = 31058;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32779, item_name = 'Band of Frigid Elements'
WHERE phase = 3 AND class = 8 AND tab = 1 AND slot = 10 AND item_entry = 33497;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28789, item_name = 'Eye of Magtheridon'
WHERE phase = 3 AND class = 8 AND tab = 1 AND slot = 13 AND item_entry = 33829;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32374, item_name = 'Zhar''doom, Greatstaff of the Devourer'
WHERE phase = 3 AND class = 8 AND tab = 1 AND slot = 15 AND item_entry = 34987;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29982, item_name = 'Wand of the Forgotten Star'
WHERE phase = 3 AND class = 8 AND tab = 1 AND slot = 17 AND item_entry = 32343;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32589, item_name = 'Hellfire-Encased Pendant'
WHERE phase = 3 AND class = 8 AND tab = 2 AND slot = 1 AND item_entry = 32349;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30916, item_name = 'Leggings of Channeled Elements'
WHERE phase = 3 AND class = 8 AND tab = 2 AND slot = 6 AND item_entry = 31058;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34447, item_name = 'Bracers of the Tempest'
WHERE phase = 3 AND class = 8 AND tab = 2 AND slot = 8 AND item_entry = 32270;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34230, item_name = 'Ring of Omnipotence'
WHERE phase = 3 AND class = 8 AND tab = 2 AND slot = 10 AND item_entry = 32247;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32779, item_name = 'Band of Frigid Elements'
WHERE phase = 3 AND class = 8 AND tab = 2 AND slot = 11 AND item_entry = 34889;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28789, item_name = 'Eye of Magtheridon'
WHERE phase = 3 AND class = 8 AND tab = 2 AND slot = 13 AND item_entry = 33829;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32374, item_name = 'Zhar''doom, Greatstaff of the Devourer'
WHERE phase = 3 AND class = 8 AND tab = 2 AND slot = 15 AND item_entry = 34987;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29982, item_name = 'Wand of the Forgotten Star'
WHERE phase = 3 AND class = 8 AND tab = 2 AND slot = 17 AND item_entry = 32343;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33584, item_name = 'Pantaloons of Arcane Annihilation'
WHERE phase = 3 AND class = 9 AND tab = 0 AND slot = 6 AND item_entry = 30916;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32527, item_name = 'Ring of Ancient Knowledge'
WHERE phase = 3 AND class = 9 AND tab = 0 AND slot = 10 AND item_entry = 33497;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34230, item_name = 'Ring of Omnipotence'
WHERE phase = 3 AND class = 9 AND tab = 0 AND slot = 11 AND item_entry = 32247;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34429, item_name = 'Shifting Naaru Sliver'
WHERE phase = 3 AND class = 9 AND tab = 0 AND slot = 13 AND item_entry = 33829;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32331, item_name = 'Cloak of the Illidari Council'
WHERE phase = 3 AND class = 9 AND tab = 0 AND slot = 14 AND item_entry = 32590;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32374, item_name = 'Zhar''doom, Greatstaff of the Devourer'
WHERE phase = 3 AND class = 9 AND tab = 0 AND slot = 15 AND item_entry = 34987;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34347, item_name = 'Wand of the Demonsoul'
WHERE phase = 3 AND class = 9 AND tab = 0 AND slot = 17 AND item_entry = 32343;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33584, item_name = 'Pantaloons of Arcane Annihilation'
WHERE phase = 3 AND class = 9 AND tab = 1 AND slot = 6 AND item_entry = 30916;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32527, item_name = 'Ring of Ancient Knowledge'
WHERE phase = 3 AND class = 9 AND tab = 1 AND slot = 10 AND item_entry = 33497;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34230, item_name = 'Ring of Omnipotence'
WHERE phase = 3 AND class = 9 AND tab = 1 AND slot = 11 AND item_entry = 32247;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34429, item_name = 'Shifting Naaru Sliver'
WHERE phase = 3 AND class = 9 AND tab = 1 AND slot = 13 AND item_entry = 33829;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32331, item_name = 'Cloak of the Illidari Council'
WHERE phase = 3 AND class = 9 AND tab = 1 AND slot = 14 AND item_entry = 32590;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32374, item_name = 'Zhar''doom, Greatstaff of the Devourer'
WHERE phase = 3 AND class = 9 AND tab = 1 AND slot = 15 AND item_entry = 34987;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34347, item_name = 'Wand of the Demonsoul'
WHERE phase = 3 AND class = 9 AND tab = 1 AND slot = 17 AND item_entry = 32343;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32525, item_name = 'Cowl of the Illidari High Lord'
WHERE phase = 3 AND class = 9 AND tab = 2 AND slot = 0 AND item_entry = 27466;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32338, item_name = 'Blood-cursed Shoulderpads'
WHERE phase = 3 AND class = 9 AND tab = 2 AND slot = 2 AND item_entry = 34607;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30913, item_name = 'Robes of Rhonin'
WHERE phase = 3 AND class = 9 AND tab = 2 AND slot = 4 AND item_entry = 31052;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33584, item_name = 'Pantaloons of Arcane Annihilation'
WHERE phase = 3 AND class = 9 AND tab = 2 AND slot = 6 AND item_entry = 34918;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34436, item_name = 'Bracers of the Malefic'
WHERE phase = 3 AND class = 9 AND tab = 2 AND slot = 8 AND item_entry = 32270;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32527, item_name = 'Ring of Ancient Knowledge'
WHERE phase = 3 AND class = 9 AND tab = 2 AND slot = 10 AND item_entry = 33497;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34230, item_name = 'Ring of Omnipotence'
WHERE phase = 3 AND class = 9 AND tab = 2 AND slot = 11 AND item_entry = 34889;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34429, item_name = 'Shifting Naaru Sliver'
WHERE phase = 3 AND class = 9 AND tab = 2 AND slot = 13 AND item_entry = 33829;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32331, item_name = 'Cloak of the Illidari Council'
WHERE phase = 3 AND class = 9 AND tab = 2 AND slot = 14 AND item_entry = 32590;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32374, item_name = 'Zhar''doom, Greatstaff of the Devourer'
WHERE phase = 3 AND class = 9 AND tab = 2 AND slot = 15 AND item_entry = 34987;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34347, item_name = 'Wand of the Demonsoul'
WHERE phase = 3 AND class = 9 AND tab = 2 AND slot = 17 AND item_entry = 32343;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32349, item_name = 'Translucent Spellthread Necklace'
WHERE phase = 3 AND class = 11 AND tab = 0 AND slot = 1 AND item_entry = 34204;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31049, item_name = 'Thunderheart Shoulderpads'
WHERE phase = 3 AND class = 11 AND tab = 0 AND slot = 2 AND item_entry = 30235;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30232, item_name = 'Nordrassil Gauntlets'
WHERE phase = 3 AND class = 11 AND tab = 0 AND slot = 9 AND item_entry = 31035;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32247, item_name = 'Ring of Captured Storms'
WHERE phase = 3 AND class = 11 AND tab = 0 AND slot = 11 AND item_entry = 33497;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28789, item_name = 'Eye of Magtheridon'
WHERE phase = 3 AND class = 11 AND tab = 0 AND slot = 13 AND item_entry = 33829;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33947, item_name = 'Vengeful Gladiator''s Idol of Resolve'
WHERE phase = 3 AND class = 11 AND tab = 0 AND slot = 17 AND item_entry = 27518;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33479, item_name = 'Grimgrin Faceguard'
WHERE phase = 3 AND class = 11 AND tab = 1 AND slot = 0 AND item_entry = 8345;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33583, item_name = 'Waistguard of the Great Beast'
WHERE phase = 3 AND class = 11 AND tab = 1 AND slot = 5 AND item_entry = 34929;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30898, item_name = 'Shady Dealer''s Pantaloons'
WHERE phase = 3 AND class = 11 AND tab = 1 AND slot = 6 AND item_entry = 34928;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30674, item_name = 'Zierhut''s Lost Treads'
WHERE phase = 3 AND class = 11 AND tab = 1 AND slot = 7 AND item_entry = 30891;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29279, item_name = 'Violet Signet of the Great Protector'
WHERE phase = 3 AND class = 11 AND tab = 1 AND slot = 10 AND item_entry = 32266;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34888, item_name = 'Ring of the Stalwart Protector'
WHERE phase = 3 AND class = 11 AND tab = 1 AND slot = 11 AND item_entry = 29301;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32505, item_name = 'Madness of the Betrayer'
WHERE phase = 3 AND class = 11 AND tab = 1 AND slot = 12 AND item_entry = 34428;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34473, item_name = 'Commendation of Kael''thas'
WHERE phase = 3 AND class = 11 AND tab = 1 AND slot = 13 AND item_entry = 33831;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28660, item_name = 'Gilded Thorium Cloak'
WHERE phase = 3 AND class = 11 AND tab = 1 AND slot = 14 AND item_entry = 34190;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30883, item_name = 'Pillar of Ferocity'
WHERE phase = 3 AND class = 11 AND tab = 1 AND slot = 15 AND item_entry = 34198;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33947, item_name = 'Vengeful Gladiator''s Idol of Resolve'
WHERE phase = 3 AND class = 11 AND tab = 1 AND slot = 17 AND item_entry = 29390;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33281, item_name = 'Brooch of Nature''s Mercy'
WHERE phase = 3 AND class = 11 AND tab = 2 AND slot = 1 AND item_entry = 30018;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30111, item_name = 'Runetotem''s Mantle'
WHERE phase = 3 AND class = 11 AND tab = 2 AND slot = 2 AND item_entry = 32518;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34901, item_name = 'Grovewalker''s Leggings'
WHERE phase = 3 AND class = 11 AND tab = 2 AND slot = 6 AND item_entry = 31045;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34445, item_name = 'Thunderheart Bracers'
WHERE phase = 3 AND class = 11 AND tab = 2 AND slot = 8 AND item_entry = 30868;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32528, item_name = 'Blessed Band of Karabor'
WHERE phase = 3 AND class = 11 AND tab = 2 AND slot = 11 AND item_entry = 30110;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32496, item_name = 'Memento of Tyrande'
WHERE phase = 3 AND class = 11 AND tab = 2 AND slot = 13 AND item_entry = 33828;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32337, item_name = 'Shroud of Forgiveness'
WHERE phase = 3 AND class = 11 AND tab = 2 AND slot = 14 AND item_entry = 34205;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33947, item_name = 'Vengeful Gladiator''s Idol of Resolve'
WHERE phase = 3 AND class = 11 AND tab = 2 AND slot = 17 AND item_entry = 27886;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32235, item_name = 'Cursed Vision of Sargeras'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 0 AND item_entry = 33479;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33674, item_name = 'Vengeful Gladiator''s Dragonhide Spaulders'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 2 AND item_entry = 33300;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33891, item_name = 'Vindicator''s Leather Belt'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 5 AND item_entry = 33583;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31044, item_name = 'Thunderheart Leggings'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 6 AND item_entry = 30898;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34573, item_name = 'Thunderheart Treads'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 7 AND item_entry = 30674;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35167, item_name = 'Guardian''s Dragonhide Bracers'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 8 AND item_entry = 30944;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33671, item_name = 'Vengeful Gladiator''s Dragonhide Gloves'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 9 AND item_entry = 30943;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34213, item_name = 'Ring of Hardened Resolve'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 10 AND item_entry = 29279;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34888, item_name = 'Ring of the Stalwart Protector'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 11 AND item_entry = 34213;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32505, item_name = 'Madness of the Betrayer'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 12 AND item_entry = 32658;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34473, item_name = 'Commendation of Kael''thas'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 13 AND item_entry = 25829;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33593, item_name = 'Slikk''s Cloak of Placation'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 14 AND item_entry = 34810;
-- Protection paladin threat weapons must grant spell damage.
UPDATE ai_playerbot_fixed_gear SET item_entry = 32660, item_name = 'Crystalforged Sword'
WHERE phase = 0 AND class = 2 AND tab = 1 AND slot = 15 AND item_entry = 28749;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34009, item_name = 'Hammer of Judgement'
WHERE phase = 2 AND class = 2 AND tab = 1 AND slot = 15 AND item_entry = 30874;
-- Phase-one bear tanks use Earthwarden, a Cenarion Expedition reputation reward.
UPDATE ai_playerbot_fixed_gear SET item_entry = 29171, item_name = 'Earthwarden'
WHERE phase = 0 AND class = 11 AND tab = 3 AND slot = 15 AND item_entry IN (28658, 31186);
COMMIT;

-- Recompute fixed BOT gear using the highest attainable base GearScore.
-- Attribute gains break GS ties after source, role, and equipment constraints.
START TRANSACTION;

UPDATE ai_playerbot_fixed_gear SET item_entry = 28593, item_name = 'Eternium Greathelm'
WHERE phase = 0 AND class = 1 AND tab = 0 AND slot = 0 AND item_entry = 23521;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34679, item_name = 'Shattered Sun Pendant of Might'
WHERE phase = 0 AND class = 1 AND tab = 0 AND slot = 1 AND item_entry = 29381;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34601, item_name = 'Shoulderplates of Everlasting Pain'
WHERE phase = 0 AND class = 1 AND tab = 0 AND slot = 2 AND item_entry = 33173;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34605, item_name = 'Breastplate of Fierce Survival'
WHERE phase = 0 AND class = 1 AND tab = 0 AND slot = 4 AND item_entry = 30258;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28566, item_name = 'Crimson Girdle of the Indomitable'
WHERE phase = 0 AND class = 1 AND tab = 0 AND slot = 5 AND item_entry = 30962;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28621, item_name = 'Wrynn Dynasty Greaves'
WHERE phase = 0 AND class = 1 AND tab = 0 AND slot = 6 AND item_entry = 31298;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28512, item_name = 'Bracers of Justice'
WHERE phase = 0 AND class = 1 AND tab = 0 AND slot = 8 AND item_entry = 23537;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30767, item_name = 'Inferno Tempered Gauntlets'
WHERE phase = 0 AND class = 1 AND tab = 0 AND slot = 9 AND item_entry = 31180;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28649, item_name = 'Garona''s Signet Ring'
WHERE phase = 0 AND class = 1 AND tab = 0 AND slot = 10 AND item_entry = 29281;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28730, item_name = 'Mithril Band of the Unscarred'
WHERE phase = 0 AND class = 1 AND tab = 0 AND slot = 11 AND item_entry = 32942;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28579, item_name = 'Romulo''s Poison Vial'
WHERE phase = 0 AND class = 1 AND tab = 0 AND slot = 12 AND item_entry = 29383;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34472, item_name = 'Shard of Contempt'
WHERE phase = 0 AND class = 1 AND tab = 0 AND slot = 13 AND item_entry = 38287;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28672, item_name = 'Drape of the Dark Reavers'
WHERE phase = 0 AND class = 1 AND tab = 0 AND slot = 14 AND item_entry = 32540;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28587, item_name = 'Legacy'
WHERE phase = 0 AND class = 1 AND tab = 0 AND slot = 15 AND item_entry = 23543;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28593, item_name = 'Eternium Greathelm'
WHERE phase = 0 AND class = 1 AND tab = 1 AND slot = 0 AND item_entry = 23521;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34679, item_name = 'Shattered Sun Pendant of Might'
WHERE phase = 0 AND class = 1 AND tab = 1 AND slot = 1 AND item_entry = 29381;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34601, item_name = 'Shoulderplates of Everlasting Pain'
WHERE phase = 0 AND class = 1 AND tab = 1 AND slot = 2 AND item_entry = 33173;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34605, item_name = 'Breastplate of Fierce Survival'
WHERE phase = 0 AND class = 1 AND tab = 1 AND slot = 4 AND item_entry = 30258;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28566, item_name = 'Crimson Girdle of the Indomitable'
WHERE phase = 0 AND class = 1 AND tab = 1 AND slot = 5 AND item_entry = 30962;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28621, item_name = 'Wrynn Dynasty Greaves'
WHERE phase = 0 AND class = 1 AND tab = 1 AND slot = 6 AND item_entry = 31298;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28512, item_name = 'Bracers of Justice'
WHERE phase = 0 AND class = 1 AND tab = 1 AND slot = 8 AND item_entry = 23537;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30767, item_name = 'Inferno Tempered Gauntlets'
WHERE phase = 0 AND class = 1 AND tab = 1 AND slot = 9 AND item_entry = 31180;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28730, item_name = 'Mithril Band of the Unscarred'
WHERE phase = 0 AND class = 1 AND tab = 1 AND slot = 10 AND item_entry = 29281;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28649, item_name = 'Garona''s Signet Ring'
WHERE phase = 0 AND class = 1 AND tab = 1 AND slot = 11 AND item_entry = 32942;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28579, item_name = 'Romulo''s Poison Vial'
WHERE phase = 0 AND class = 1 AND tab = 1 AND slot = 12 AND item_entry = 29383;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34472, item_name = 'Shard of Contempt'
WHERE phase = 0 AND class = 1 AND tab = 1 AND slot = 13 AND item_entry = 38287;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28672, item_name = 'Drape of the Dark Reavers'
WHERE phase = 0 AND class = 1 AND tab = 1 AND slot = 14 AND item_entry = 32540;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28729, item_name = 'Spiteblade'
WHERE phase = 0 AND class = 1 AND tab = 1 AND slot = 15 AND item_entry = 29360;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28729, item_name = 'Spiteblade'
WHERE phase = 0 AND class = 1 AND tab = 1 AND slot = 16 AND item_entry = 23544;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28593, item_name = 'Eternium Greathelm'
WHERE phase = 0 AND class = 1 AND tab = 2 AND slot = 0 AND item_entry = 23535;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28675, item_name = 'Shermanar Great-Ring'
WHERE phase = 0 AND class = 1 AND tab = 2 AND slot = 10 AND item_entry = 29384;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28649, item_name = 'Garona''s Signet Ring'
WHERE phase = 0 AND class = 1 AND tab = 2 AND slot = 11 AND item_entry = 29277;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31113, item_name = 'Violet Badge'
WHERE phase = 0 AND class = 1 AND tab = 2 AND slot = 13 AND item_entry = 31858;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28581, item_name = 'Wolfslayer Sniper Rifle'
WHERE phase = 0 AND class = 1 AND tab = 2 AND slot = 17 AND item_entry = 23748;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31368, item_name = 'Wildguard Helm'
WHERE phase = 0 AND class = 2 AND tab = 0 AND slot = 0 AND item_entry = 27790;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28748, item_name = 'Legplates of the Innocent'
WHERE phase = 0 AND class = 2 AND tab = 0 AND slot = 6 AND item_entry = 27748;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28510, item_name = 'Spectral Band of Innervation'
WHERE phase = 0 AND class = 2 AND tab = 0 AND slot = 10 AND item_entry = 29289;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28590, item_name = 'Ribbon of Sacrifice'
WHERE phase = 0 AND class = 2 AND tab = 0 AND slot = 12 AND item_entry = 29376;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28582, item_name = 'Red Riding Hood''s Cloak'
WHERE phase = 0 AND class = 2 AND tab = 0 AND slot = 14 AND item_entry = 31465;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28754, item_name = 'Triptych Shield of the Ancients'
WHERE phase = 0 AND class = 2 AND tab = 0 AND slot = 16 AND item_entry = 29267;
UPDATE ai_playerbot_fixed_gear SET item_entry = 23201, item_name = 'Libram of Divinity'
WHERE phase = 0 AND class = 2 AND tab = 0 AND slot = 17 AND item_entry = 28592;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28593, item_name = 'Eternium Greathelm'
WHERE phase = 0 AND class = 2 AND tab = 1 AND slot = 0 AND item_entry = 23535;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30666, item_name = 'Ritssyn''s Lost Pendant'
WHERE phase = 0 AND class = 2 AND tab = 1 AND slot = 1 AND item_entry = 28516;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28743, item_name = 'Mantle of Abrahmis'
WHERE phase = 0 AND class = 2 AND tab = 1 AND slot = 2 AND item_entry = 27739;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28566, item_name = 'Crimson Girdle of the Indomitable'
WHERE phase = 0 AND class = 2 AND tab = 1 AND slot = 5 AND item_entry = 29253;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28621, item_name = 'Wrynn Dynasty Greaves'
WHERE phase = 0 AND class = 2 AND tab = 1 AND slot = 6 AND item_entry = 30766;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28512, item_name = 'Bracers of Justice'
WHERE phase = 0 AND class = 2 AND tab = 1 AND slot = 8 AND item_entry = 29252;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28518, item_name = 'Iron Gauntlets of the Maiden'
WHERE phase = 0 AND class = 2 AND tab = 1 AND slot = 9 AND item_entry = 27535;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28510, item_name = 'Spectral Band of Innervation'
WHERE phase = 0 AND class = 2 AND tab = 1 AND slot = 10 AND item_entry = 29277;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28675, item_name = 'Shermanar Great-Ring'
WHERE phase = 0 AND class = 2 AND tab = 1 AND slot = 11 AND item_entry = 29384;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34470, item_name = 'Timbal''s Focusing Crystal'
WHERE phase = 0 AND class = 2 AND tab = 1 AND slot = 12 AND item_entry = 31858;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28522, item_name = 'Shard of the Virtuous'
WHERE phase = 0 AND class = 2 AND tab = 1 AND slot = 15 AND item_entry IN (28749, 32660);
UPDATE ai_playerbot_fixed_gear SET item_entry = 34675, item_name = 'Sunward Crest'
WHERE phase = 0 AND class = 2 AND tab = 1 AND slot = 16 AND item_entry = 28606;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29388, item_name = 'Libram of Repentance'
WHERE phase = 0 AND class = 2 AND tab = 1 AND slot = 17 AND item_entry = 28592;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28593, item_name = 'Eternium Greathelm'
WHERE phase = 0 AND class = 2 AND tab = 2 AND slot = 0 AND item_entry = 23521;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34679, item_name = 'Shattered Sun Pendant of Might'
WHERE phase = 0 AND class = 2 AND tab = 2 AND slot = 1 AND item_entry = 29381;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34601, item_name = 'Shoulderplates of Everlasting Pain'
WHERE phase = 0 AND class = 2 AND tab = 2 AND slot = 2 AND item_entry = 33173;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28662, item_name = 'Breastplate of the Lightbinder'
WHERE phase = 0 AND class = 2 AND tab = 2 AND slot = 4 AND item_entry = 31548;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28733, item_name = 'Girdle of Truth'
WHERE phase = 0 AND class = 2 AND tab = 2 AND slot = 5 AND item_entry = 30962;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28748, item_name = 'Legplates of the Innocent'
WHERE phase = 0 AND class = 2 AND tab = 2 AND slot = 6 AND item_entry = 31298;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28608, item_name = 'Ironstriders of Urgency'
WHERE phase = 0 AND class = 2 AND tab = 2 AND slot = 7 AND item_entry = 31276;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28512, item_name = 'Bracers of Justice'
WHERE phase = 0 AND class = 2 AND tab = 2 AND slot = 8 AND item_entry = 23537;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28505, item_name = 'Gauntlets of Renewed Hope'
WHERE phase = 0 AND class = 2 AND tab = 2 AND slot = 9 AND item_entry = 31180;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28649, item_name = 'Garona''s Signet Ring'
WHERE phase = 0 AND class = 2 AND tab = 2 AND slot = 10 AND item_entry = 31920;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28730, item_name = 'Mithril Band of the Unscarred'
WHERE phase = 0 AND class = 2 AND tab = 2 AND slot = 11 AND item_entry = 32942;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28579, item_name = 'Romulo''s Poison Vial'
WHERE phase = 0 AND class = 2 AND tab = 2 AND slot = 13 AND item_entry = 29383;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28587, item_name = 'Legacy'
WHERE phase = 0 AND class = 2 AND tab = 2 AND slot = 15 AND item_entry = 29356;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27484, item_name = 'Libram of Avengement'
WHERE phase = 0 AND class = 2 AND tab = 2 AND slot = 17 AND item_entry = 28592;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28509, item_name = 'Worgen Claw Necklace'
WHERE phase = 0 AND class = 3 AND tab = 0 AND slot = 1 AND item_entry = 29381;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28599, item_name = 'Scaled Breastplate of Carnage'
WHERE phase = 0 AND class = 3 AND tab = 0 AND slot = 4 AND item_entry = 34799;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28656, item_name = 'Girdle of the Prowler'
WHERE phase = 0 AND class = 3 AND tab = 0 AND slot = 5 AND item_entry = 25789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28746, item_name = 'Fiend Slayer Boots'
WHERE phase = 0 AND class = 3 AND tab = 0 AND slot = 7 AND item_entry = 27450;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28730, item_name = 'Mithril Band of the Unscarred'
WHERE phase = 0 AND class = 3 AND tab = 0 AND slot = 11 AND item_entry = 32942;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28727, item_name = 'Pendant of the Violet Eye'
WHERE phase = 0 AND class = 3 AND tab = 0 AND slot = 12 AND item_entry = 29383;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28579, item_name = 'Romulo''s Poison Vial'
WHERE phase = 0 AND class = 3 AND tab = 0 AND slot = 13 AND item_entry = 38287;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28587, item_name = 'Legacy'
WHERE phase = 0 AND class = 3 AND tab = 0 AND slot = 15 AND item_entry = 27903;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28509, item_name = 'Worgen Claw Necklace'
WHERE phase = 0 AND class = 3 AND tab = 1 AND slot = 1 AND item_entry = 29381;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28589, item_name = 'Beastmaw Pauldrons'
WHERE phase = 0 AND class = 3 AND tab = 1 AND slot = 2 AND item_entry = 28344;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28599, item_name = 'Scaled Breastplate of Carnage'
WHERE phase = 0 AND class = 3 AND tab = 1 AND slot = 4 AND item_entry = 34799;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28656, item_name = 'Girdle of the Prowler'
WHERE phase = 0 AND class = 3 AND tab = 1 AND slot = 5 AND item_entry = 25789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28740, item_name = 'Rip-Flayer Leggings'
WHERE phase = 0 AND class = 3 AND tab = 1 AND slot = 6 AND item_entry = 30948;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28746, item_name = 'Fiend Slayer Boots'
WHERE phase = 0 AND class = 3 AND tab = 1 AND slot = 7 AND item_entry = 27450;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28519, item_name = 'Gloves of Quickening'
WHERE phase = 0 AND class = 3 AND tab = 1 AND slot = 9 AND item_entry = 30951;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28730, item_name = 'Mithril Band of the Unscarred'
WHERE phase = 0 AND class = 3 AND tab = 1 AND slot = 11 AND item_entry = 32942;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28579, item_name = 'Romulo''s Poison Vial'
WHERE phase = 0 AND class = 3 AND tab = 1 AND slot = 12 AND item_entry = 29383;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28727, item_name = 'Pendant of the Violet Eye'
WHERE phase = 0 AND class = 3 AND tab = 1 AND slot = 13 AND item_entry = 38287;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28587, item_name = 'Legacy'
WHERE phase = 0 AND class = 3 AND tab = 1 AND slot = 15 AND item_entry = 27903;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28509, item_name = 'Worgen Claw Necklace'
WHERE phase = 0 AND class = 3 AND tab = 2 AND slot = 1 AND item_entry = 29381;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28589, item_name = 'Beastmaw Pauldrons'
WHERE phase = 0 AND class = 3 AND tab = 2 AND slot = 2 AND item_entry = 28344;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28599, item_name = 'Scaled Breastplate of Carnage'
WHERE phase = 0 AND class = 3 AND tab = 2 AND slot = 4 AND item_entry = 34799;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28656, item_name = 'Girdle of the Prowler'
WHERE phase = 0 AND class = 3 AND tab = 2 AND slot = 5 AND item_entry = 25789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28740, item_name = 'Rip-Flayer Leggings'
WHERE phase = 0 AND class = 3 AND tab = 2 AND slot = 6 AND item_entry = 30948;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28746, item_name = 'Fiend Slayer Boots'
WHERE phase = 0 AND class = 3 AND tab = 2 AND slot = 7 AND item_entry = 27450;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28519, item_name = 'Gloves of Quickening'
WHERE phase = 0 AND class = 3 AND tab = 2 AND slot = 9 AND item_entry = 30951;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28730, item_name = 'Mithril Band of the Unscarred'
WHERE phase = 0 AND class = 3 AND tab = 2 AND slot = 11 AND item_entry = 32942;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28579, item_name = 'Romulo''s Poison Vial'
WHERE phase = 0 AND class = 3 AND tab = 2 AND slot = 12 AND item_entry = 29383;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28727, item_name = 'Pendant of the Violet Eye'
WHERE phase = 0 AND class = 3 AND tab = 2 AND slot = 13 AND item_entry = 38287;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28587, item_name = 'Legacy'
WHERE phase = 0 AND class = 3 AND tab = 2 AND slot = 15 AND item_entry = 27903;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34679, item_name = 'Shattered Sun Pendant of Might'
WHERE phase = 0 AND class = 4 AND tab = 0 AND slot = 1 AND item_entry = 29381;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28755, item_name = 'Bladed Shoulderpads of the Merciless'
WHERE phase = 0 AND class = 4 AND tab = 0 AND slot = 2 AND item_entry = 25790;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28750, item_name = 'Girdle of Treachery'
WHERE phase = 0 AND class = 4 AND tab = 0 AND slot = 5 AND item_entry = 29247;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28741, item_name = 'Skulker''s Greaves'
WHERE phase = 0 AND class = 4 AND tab = 0 AND slot = 6 AND item_entry = 34701;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28514, item_name = 'Bracers of Maliciousness'
WHERE phase = 0 AND class = 4 AND tab = 0 AND slot = 8 AND item_entry = 29246;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28730, item_name = 'Mithril Band of the Unscarred'
WHERE phase = 0 AND class = 4 AND tab = 0 AND slot = 10 AND item_entry = 30860;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28649, item_name = 'Garona''s Signet Ring'
WHERE phase = 0 AND class = 4 AND tab = 0 AND slot = 11 AND item_entry = 32942;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34472, item_name = 'Shard of Contempt'
WHERE phase = 0 AND class = 4 AND tab = 0 AND slot = 12 AND item_entry = 29383;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28579, item_name = 'Romulo''s Poison Vial'
WHERE phase = 0 AND class = 4 AND tab = 0 AND slot = 13 AND item_entry = 38287;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28672, item_name = 'Drape of the Dark Reavers'
WHERE phase = 0 AND class = 4 AND tab = 0 AND slot = 14 AND item_entry = 32540;
UPDATE ai_playerbot_fixed_gear SET item_entry = 37597, item_name = 'Direbrew''s Shanker'
WHERE phase = 0 AND class = 4 AND tab = 0 AND slot = 15 AND item_entry = 31492;
UPDATE ai_playerbot_fixed_gear SET item_entry = 37597, item_name = 'Direbrew''s Shanker'
WHERE phase = 0 AND class = 4 AND tab = 0 AND slot = 16 AND item_entry = 29360;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34679, item_name = 'Shattered Sun Pendant of Might'
WHERE phase = 0 AND class = 4 AND tab = 1 AND slot = 1 AND item_entry = 29381;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28755, item_name = 'Bladed Shoulderpads of the Merciless'
WHERE phase = 0 AND class = 4 AND tab = 1 AND slot = 2 AND item_entry = 25790;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28750, item_name = 'Girdle of Treachery'
WHERE phase = 0 AND class = 4 AND tab = 1 AND slot = 5 AND item_entry = 29247;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28514, item_name = 'Bracers of Maliciousness'
WHERE phase = 0 AND class = 4 AND tab = 1 AND slot = 8 AND item_entry = 29246;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28649, item_name = 'Garona''s Signet Ring'
WHERE phase = 0 AND class = 4 AND tab = 1 AND slot = 10 AND item_entry = 22961;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28730, item_name = 'Mithril Band of the Unscarred'
WHERE phase = 0 AND class = 4 AND tab = 1 AND slot = 11 AND item_entry = 32942;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34472, item_name = 'Shard of Contempt'
WHERE phase = 0 AND class = 4 AND tab = 1 AND slot = 12 AND item_entry = 29383;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28579, item_name = 'Romulo''s Poison Vial'
WHERE phase = 0 AND class = 4 AND tab = 1 AND slot = 13 AND item_entry = 38287;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28672, item_name = 'Drape of the Dark Reavers'
WHERE phase = 0 AND class = 4 AND tab = 1 AND slot = 14 AND item_entry = 32540;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28729, item_name = 'Spiteblade'
WHERE phase = 0 AND class = 4 AND tab = 1 AND slot = 15 AND item_entry = 28189;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28729, item_name = 'Spiteblade'
WHERE phase = 0 AND class = 4 AND tab = 1 AND slot = 16 AND item_entry = 28189;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34679, item_name = 'Shattered Sun Pendant of Might'
WHERE phase = 0 AND class = 4 AND tab = 2 AND slot = 1 AND item_entry = 29381;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28755, item_name = 'Bladed Shoulderpads of the Merciless'
WHERE phase = 0 AND class = 4 AND tab = 2 AND slot = 2 AND item_entry = 25790;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28750, item_name = 'Girdle of Treachery'
WHERE phase = 0 AND class = 4 AND tab = 2 AND slot = 5 AND item_entry = 29247;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28741, item_name = 'Skulker''s Greaves'
WHERE phase = 0 AND class = 4 AND tab = 2 AND slot = 6 AND item_entry = 34701;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28514, item_name = 'Bracers of Maliciousness'
WHERE phase = 0 AND class = 4 AND tab = 2 AND slot = 8 AND item_entry = 29246;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28649, item_name = 'Garona''s Signet Ring'
WHERE phase = 0 AND class = 4 AND tab = 2 AND slot = 10 AND item_entry = 30860;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28730, item_name = 'Mithril Band of the Unscarred'
WHERE phase = 0 AND class = 4 AND tab = 2 AND slot = 11 AND item_entry = 32942;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34472, item_name = 'Shard of Contempt'
WHERE phase = 0 AND class = 4 AND tab = 2 AND slot = 12 AND item_entry = 29383;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28579, item_name = 'Romulo''s Poison Vial'
WHERE phase = 0 AND class = 4 AND tab = 2 AND slot = 13 AND item_entry = 38287;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28672, item_name = 'Drape of the Dark Reavers'
WHERE phase = 0 AND class = 4 AND tab = 2 AND slot = 14 AND item_entry = 32540;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28729, item_name = 'Spiteblade'
WHERE phase = 0 AND class = 4 AND tab = 2 AND slot = 15 AND item_entry = 31492;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28729, item_name = 'Spiteblade'
WHERE phase = 0 AND class = 4 AND tab = 2 AND slot = 16 AND item_entry = 29360;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34677, item_name = 'Shattered Sun Pendant of Restoration'
WHERE phase = 0 AND class = 5 AND tab = 0 AND slot = 1 AND item_entry = 28731;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28578, item_name = 'Masquerade Gown'
WHERE phase = 0 AND class = 5 AND tab = 0 AND slot = 4 AND item_entry = 28230;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28742, item_name = 'Pantaloons of Repentance'
WHERE phase = 0 AND class = 5 AND tab = 0 AND slot = 6 AND item_entry = 31343;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28663, item_name = 'Boots of the Incorrupt'
WHERE phase = 0 AND class = 5 AND tab = 0 AND slot = 7 AND item_entry = 29251;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28508, item_name = 'Gloves of Saintly Blessings'
WHERE phase = 0 AND class = 5 AND tab = 0 AND slot = 9 AND item_entry = 27536;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28661, item_name = 'Mender''s Heart-Ring'
WHERE phase = 0 AND class = 5 AND tab = 0 AND slot = 10 AND item_entry = 32535;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28753, item_name = 'Ring of Recurrence'
WHERE phase = 0 AND class = 5 AND tab = 0 AND slot = 11 AND item_entry = 34625;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28590, item_name = 'Ribbon of Sacrifice'
WHERE phase = 0 AND class = 5 AND tab = 0 AND slot = 12 AND item_entry = 29376;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34470, item_name = 'Timbal''s Focusing Crystal'
WHERE phase = 0 AND class = 5 AND tab = 0 AND slot = 13 AND item_entry = 38288;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28582, item_name = 'Red Riding Hood''s Cloak'
WHERE phase = 0 AND class = 5 AND tab = 0 AND slot = 14 AND item_entry = 34702;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28522, item_name = 'Shard of the Virtuous'
WHERE phase = 0 AND class = 5 AND tab = 0 AND slot = 15 AND item_entry = 28604;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28728, item_name = 'Aran''s Soothing Sapphire'
WHERE phase = 0 AND class = 5 AND tab = 0 AND slot = 16 AND item_entry = 0;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34677, item_name = 'Shattered Sun Pendant of Restoration'
WHERE phase = 0 AND class = 5 AND tab = 1 AND slot = 1 AND item_entry = 28731;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28578, item_name = 'Masquerade Gown'
WHERE phase = 0 AND class = 5 AND tab = 1 AND slot = 4 AND item_entry = 28230;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28742, item_name = 'Pantaloons of Repentance'
WHERE phase = 0 AND class = 5 AND tab = 1 AND slot = 6 AND item_entry = 31343;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28663, item_name = 'Boots of the Incorrupt'
WHERE phase = 0 AND class = 5 AND tab = 1 AND slot = 7 AND item_entry = 29251;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28508, item_name = 'Gloves of Saintly Blessings'
WHERE phase = 0 AND class = 5 AND tab = 1 AND slot = 9 AND item_entry = 27536;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28661, item_name = 'Mender''s Heart-Ring'
WHERE phase = 0 AND class = 5 AND tab = 1 AND slot = 10 AND item_entry = 32535;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28753, item_name = 'Ring of Recurrence'
WHERE phase = 0 AND class = 5 AND tab = 1 AND slot = 11 AND item_entry = 34625;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28590, item_name = 'Ribbon of Sacrifice'
WHERE phase = 0 AND class = 5 AND tab = 1 AND slot = 12 AND item_entry = 29376;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34470, item_name = 'Timbal''s Focusing Crystal'
WHERE phase = 0 AND class = 5 AND tab = 1 AND slot = 13 AND item_entry = 38288;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28582, item_name = 'Red Riding Hood''s Cloak'
WHERE phase = 0 AND class = 5 AND tab = 1 AND slot = 14 AND item_entry = 34702;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28522, item_name = 'Shard of the Virtuous'
WHERE phase = 0 AND class = 5 AND tab = 1 AND slot = 15 AND item_entry = 28604;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28728, item_name = 'Aran''s Soothing Sapphire'
WHERE phase = 0 AND class = 5 AND tab = 1 AND slot = 16 AND item_entry = 0;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28530, item_name = 'Brooch of Unquenchable Fury'
WHERE phase = 0 AND class = 5 AND tab = 2 AND slot = 1 AND item_entry = 30666;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34607, item_name = 'Fel-tinged Mantle'
WHERE phase = 0 AND class = 5 AND tab = 2 AND slot = 2 AND item_entry = 30925;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28602, item_name = 'Robe of the Elder Scribes'
WHERE phase = 0 AND class = 5 AND tab = 2 AND slot = 4 AND item_entry = 31297;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30673, item_name = 'Inferno Waist Cord'
WHERE phase = 0 AND class = 5 AND tab = 2 AND slot = 5 AND item_entry = 29241;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28594, item_name = 'Trial-Fire Trousers'
WHERE phase = 0 AND class = 5 AND tab = 2 AND slot = 6 AND item_entry = 30709;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28515, item_name = 'Bands of Nefarious Deeds'
WHERE phase = 0 AND class = 5 AND tab = 2 AND slot = 8 AND item_entry = 27462;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30668, item_name = 'Grasp of the Dead'
WHERE phase = 0 AND class = 5 AND tab = 2 AND slot = 9 AND item_entry = 34808;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30667, item_name = 'Ring of Unrelenting Storms'
WHERE phase = 0 AND class = 5 AND tab = 2 AND slot = 10 AND item_entry = 28227;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28590, item_name = 'Ribbon of Sacrifice'
WHERE phase = 0 AND class = 5 AND tab = 2 AND slot = 12 AND item_entry = 29370;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30642, item_name = 'Drape of the Righteous'
WHERE phase = 0 AND class = 5 AND tab = 2 AND slot = 14 AND item_entry = 29369;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30666, item_name = 'Ritssyn''s Lost Pendant'
WHERE phase = 0 AND class = 7 AND tab = 0 AND slot = 1 AND item_entry = 28134;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28631, item_name = 'Dragon-Quake Shoulderguards'
WHERE phase = 0 AND class = 7 AND tab = 0 AND slot = 2 AND item_entry = 32078;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28735, item_name = 'Earthblood Chestguard'
WHERE phase = 0 AND class = 7 AND tab = 0 AND slot = 4 AND item_entry = 28391;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28567, item_name = 'Belt of Gale Force'
WHERE phase = 0 AND class = 7 AND tab = 0 AND slot = 5 AND item_entry = 29244;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28751, item_name = 'Heart-Flame Leggings'
WHERE phase = 0 AND class = 7 AND tab = 0 AND slot = 6 AND item_entry = 30541;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28610, item_name = 'Ferocious Swift-Kickers'
WHERE phase = 0 AND class = 7 AND tab = 0 AND slot = 7 AND item_entry = 27845;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28503, item_name = 'Whirlwind Bracers'
WHERE phase = 0 AND class = 7 AND tab = 0 AND slot = 8 AND item_entry = 27522;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28520, item_name = 'Gloves of Centering'
WHERE phase = 0 AND class = 7 AND tab = 0 AND slot = 9 AND item_entry = 31280;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30667, item_name = 'Ring of Unrelenting Storms'
WHERE phase = 0 AND class = 7 AND tab = 0 AND slot = 10 AND item_entry = 32941;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28590, item_name = 'Ribbon of Sacrifice'
WHERE phase = 0 AND class = 7 AND tab = 0 AND slot = 13 AND item_entry = 29370;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30642, item_name = 'Drape of the Righteous'
WHERE phase = 0 AND class = 7 AND tab = 0 AND slot = 14 AND item_entry = 29369;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34675, item_name = 'Sunward Crest'
WHERE phase = 0 AND class = 7 AND tab = 0 AND slot = 16 AND item_entry = 29268;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28248, item_name = 'Totem of the Void'
WHERE phase = 0 AND class = 7 AND tab = 0 AND slot = 17 AND item_entry = 28523;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28671, item_name = 'Steelspine Faceguard'
WHERE phase = 0 AND class = 7 AND tab = 1 AND slot = 0 AND item_entry = 25683;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34679, item_name = 'Shattered Sun Pendant of Might'
WHERE phase = 0 AND class = 7 AND tab = 1 AND slot = 1 AND item_entry = 29381;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28589, item_name = 'Beastmaw Pauldrons'
WHERE phase = 0 AND class = 7 AND tab = 1 AND slot = 2 AND item_entry = 28344;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28599, item_name = 'Scaled Breastplate of Carnage'
WHERE phase = 0 AND class = 7 AND tab = 1 AND slot = 4 AND item_entry = 34799;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28656, item_name = 'Girdle of the Prowler'
WHERE phase = 0 AND class = 7 AND tab = 1 AND slot = 5 AND item_entry = 25789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28740, item_name = 'Rip-Flayer Leggings'
WHERE phase = 0 AND class = 7 AND tab = 1 AND slot = 6 AND item_entry = 28173;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28610, item_name = 'Ferocious Swift-Kickers'
WHERE phase = 0 AND class = 7 AND tab = 1 AND slot = 7 AND item_entry = 27450;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28519, item_name = 'Gloves of Quickening'
WHERE phase = 0 AND class = 7 AND tab = 1 AND slot = 9 AND item_entry = 30951;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28649, item_name = 'Garona''s Signet Ring'
WHERE phase = 0 AND class = 7 AND tab = 1 AND slot = 10 AND item_entry = 31920;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28730, item_name = 'Mithril Band of the Unscarred'
WHERE phase = 0 AND class = 7 AND tab = 1 AND slot = 11 AND item_entry = 32942;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34472, item_name = 'Shard of Contempt'
WHERE phase = 0 AND class = 7 AND tab = 1 AND slot = 12 AND item_entry = 38287;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28579, item_name = 'Romulo''s Poison Vial'
WHERE phase = 0 AND class = 7 AND tab = 1 AND slot = 13 AND item_entry = 29383;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28672, item_name = 'Drape of the Dark Reavers'
WHERE phase = 0 AND class = 7 AND tab = 1 AND slot = 14 AND item_entry = 24259;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34606, item_name = 'Edge of Oppression'
WHERE phase = 0 AND class = 7 AND tab = 1 AND slot = 15 AND item_entry = 34699;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34606, item_name = 'Edge of Oppression'
WHERE phase = 0 AND class = 7 AND tab = 1 AND slot = 16 AND item_entry = 34699;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27815, item_name = 'Totem of the Astral Winds'
WHERE phase = 0 AND class = 7 AND tab = 1 AND slot = 17 AND item_entry = 28523;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28583, item_name = 'Big Bad Wolf''s Head'
WHERE phase = 0 AND class = 7 AND tab = 2 AND slot = 0 AND item_entry = 29508;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28610, item_name = 'Ferocious Swift-Kickers'
WHERE phase = 0 AND class = 7 AND tab = 2 AND slot = 7 AND item_entry = 27549;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28520, item_name = 'Gloves of Centering'
WHERE phase = 0 AND class = 7 AND tab = 2 AND slot = 9 AND item_entry = 34791;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28753, item_name = 'Ring of Recurrence'
WHERE phase = 0 AND class = 7 AND tab = 2 AND slot = 10 AND item_entry = 34625;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28661, item_name = 'Mender''s Heart-Ring'
WHERE phase = 0 AND class = 7 AND tab = 2 AND slot = 11 AND item_entry = 32535;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34470, item_name = 'Timbal''s Focusing Crystal'
WHERE phase = 0 AND class = 7 AND tab = 2 AND slot = 12 AND item_entry = 29376;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28590, item_name = 'Ribbon of Sacrifice'
WHERE phase = 0 AND class = 7 AND tab = 2 AND slot = 13 AND item_entry = 38288;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28582, item_name = 'Red Riding Hood''s Cloak'
WHERE phase = 0 AND class = 7 AND tab = 2 AND slot = 14 AND item_entry = 34702;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28754, item_name = 'Triptych Shield of the Ancients'
WHERE phase = 0 AND class = 7 AND tab = 2 AND slot = 16 AND item_entry = 22819;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34607, item_name = 'Fel-tinged Mantle'
WHERE phase = 0 AND class = 8 AND tab = 0 AND slot = 2 AND item_entry = 27778;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28602, item_name = 'Robe of the Elder Scribes'
WHERE phase = 0 AND class = 8 AND tab = 0 AND slot = 4 AND item_entry = 31340;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28594, item_name = 'Trial-Fire Trousers'
WHERE phase = 0 AND class = 8 AND tab = 0 AND slot = 6 AND item_entry = 27948;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28585, item_name = 'Ruby Slippers'
WHERE phase = 0 AND class = 8 AND tab = 0 AND slot = 7 AND item_entry = 28670;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30667, item_name = 'Ring of Unrelenting Storms'
WHERE phase = 0 AND class = 8 AND tab = 0 AND slot = 10 AND item_entry = 32779;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28727, item_name = 'Pendant of the Violet Eye'
WHERE phase = 0 AND class = 8 AND tab = 0 AND slot = 13 AND item_entry = 29370;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30642, item_name = 'Drape of the Righteous'
WHERE phase = 0 AND class = 8 AND tab = 0 AND slot = 14 AND item_entry = 28570;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34604, item_name = 'Jaded Crystal Dagger'
WHERE phase = 0 AND class = 8 AND tab = 0 AND slot = 15 AND item_entry = 28633;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28603, item_name = 'Talisman of Nightbane'
WHERE phase = 0 AND class = 8 AND tab = 0 AND slot = 16 AND item_entry = 0;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28673, item_name = 'Tirisfal Wand of Ascendancy'
WHERE phase = 0 AND class = 8 AND tab = 0 AND slot = 17 AND item_entry = 30859;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28744, item_name = 'Uni-Mind Headdress'
WHERE phase = 0 AND class = 8 AND tab = 1 AND slot = 0 AND item_entry = 24266;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30666, item_name = 'Ritssyn''s Lost Pendant'
WHERE phase = 0 AND class = 8 AND tab = 1 AND slot = 1 AND item_entry = 28530;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34607, item_name = 'Fel-tinged Mantle'
WHERE phase = 0 AND class = 8 AND tab = 1 AND slot = 2 AND item_entry = 30925;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28602, item_name = 'Robe of the Elder Scribes'
WHERE phase = 0 AND class = 8 AND tab = 1 AND slot = 4 AND item_entry = 31297;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28594, item_name = 'Trial-Fire Trousers'
WHERE phase = 0 AND class = 8 AND tab = 1 AND slot = 6 AND item_entry = 24262;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28515, item_name = 'Bands of Nefarious Deeds'
WHERE phase = 0 AND class = 8 AND tab = 1 AND slot = 8 AND item_entry = 27462;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30667, item_name = 'Ring of Unrelenting Storms'
WHERE phase = 0 AND class = 8 AND tab = 1 AND slot = 10 AND item_entry = 32779;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28590, item_name = 'Ribbon of Sacrifice'
WHERE phase = 0 AND class = 8 AND tab = 1 AND slot = 13 AND item_entry = 29370;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30642, item_name = 'Drape of the Righteous'
WHERE phase = 0 AND class = 8 AND tab = 1 AND slot = 14 AND item_entry = 29369;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34604, item_name = 'Jaded Crystal Dagger'
WHERE phase = 0 AND class = 8 AND tab = 1 AND slot = 15 AND item_entry = 28633;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28734, item_name = 'Jewel of Infinite Possibilities'
WHERE phase = 0 AND class = 8 AND tab = 1 AND slot = 16 AND item_entry = 0;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28744, item_name = 'Uni-Mind Headdress'
WHERE phase = 0 AND class = 8 AND tab = 2 AND slot = 0 AND item_entry = 24266;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30666, item_name = 'Ritssyn''s Lost Pendant'
WHERE phase = 0 AND class = 8 AND tab = 2 AND slot = 1 AND item_entry = 28530;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34607, item_name = 'Fel-tinged Mantle'
WHERE phase = 0 AND class = 8 AND tab = 2 AND slot = 2 AND item_entry = 30925;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28602, item_name = 'Robe of the Elder Scribes'
WHERE phase = 0 AND class = 8 AND tab = 2 AND slot = 4 AND item_entry = 31297;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28594, item_name = 'Trial-Fire Trousers'
WHERE phase = 0 AND class = 8 AND tab = 2 AND slot = 6 AND item_entry = 24262;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28515, item_name = 'Bands of Nefarious Deeds'
WHERE phase = 0 AND class = 8 AND tab = 2 AND slot = 8 AND item_entry = 27462;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30667, item_name = 'Ring of Unrelenting Storms'
WHERE phase = 0 AND class = 8 AND tab = 2 AND slot = 11 AND item_entry = 32779;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28590, item_name = 'Ribbon of Sacrifice'
WHERE phase = 0 AND class = 8 AND tab = 2 AND slot = 12 AND item_entry = 29370;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30642, item_name = 'Drape of the Righteous'
WHERE phase = 0 AND class = 8 AND tab = 2 AND slot = 14 AND item_entry = 29369;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34604, item_name = 'Jaded Crystal Dagger'
WHERE phase = 0 AND class = 8 AND tab = 2 AND slot = 15 AND item_entry = 28633;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28734, item_name = 'Jewel of Infinite Possibilities'
WHERE phase = 0 AND class = 8 AND tab = 2 AND slot = 16 AND item_entry = 0;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28744, item_name = 'Uni-Mind Headdress'
WHERE phase = 0 AND class = 9 AND tab = 0 AND slot = 0 AND item_entry = 24266;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34607, item_name = 'Fel-tinged Mantle'
WHERE phase = 0 AND class = 9 AND tab = 0 AND slot = 2 AND item_entry = 30925;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28602, item_name = 'Robe of the Elder Scribes'
WHERE phase = 0 AND class = 9 AND tab = 0 AND slot = 4 AND item_entry = 31297;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28594, item_name = 'Trial-Fire Trousers'
WHERE phase = 0 AND class = 9 AND tab = 0 AND slot = 6 AND item_entry = 24262;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28515, item_name = 'Bands of Nefarious Deeds'
WHERE phase = 0 AND class = 9 AND tab = 0 AND slot = 8 AND item_entry = 34697;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30668, item_name = 'Grasp of the Dead'
WHERE phase = 0 AND class = 9 AND tab = 0 AND slot = 9 AND item_entry = 34808;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30667, item_name = 'Ring of Unrelenting Storms'
WHERE phase = 0 AND class = 9 AND tab = 0 AND slot = 10 AND item_entry = 32941;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28590, item_name = 'Ribbon of Sacrifice'
WHERE phase = 0 AND class = 9 AND tab = 0 AND slot = 12 AND item_entry = 29370;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30642, item_name = 'Drape of the Righteous'
WHERE phase = 0 AND class = 9 AND tab = 0 AND slot = 14 AND item_entry = 29369;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34604, item_name = 'Jaded Crystal Dagger'
WHERE phase = 0 AND class = 9 AND tab = 0 AND slot = 15 AND item_entry = 28633;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28734, item_name = 'Jewel of Infinite Possibilities'
WHERE phase = 0 AND class = 9 AND tab = 0 AND slot = 16 AND item_entry = 0;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28744, item_name = 'Uni-Mind Headdress'
WHERE phase = 0 AND class = 9 AND tab = 1 AND slot = 0 AND item_entry = 24266;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34607, item_name = 'Fel-tinged Mantle'
WHERE phase = 0 AND class = 9 AND tab = 1 AND slot = 2 AND item_entry = 30925;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28602, item_name = 'Robe of the Elder Scribes'
WHERE phase = 0 AND class = 9 AND tab = 1 AND slot = 4 AND item_entry = 31297;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28594, item_name = 'Trial-Fire Trousers'
WHERE phase = 0 AND class = 9 AND tab = 1 AND slot = 6 AND item_entry = 24262;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28515, item_name = 'Bands of Nefarious Deeds'
WHERE phase = 0 AND class = 9 AND tab = 1 AND slot = 8 AND item_entry = 34697;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30668, item_name = 'Grasp of the Dead'
WHERE phase = 0 AND class = 9 AND tab = 1 AND slot = 9 AND item_entry = 34808;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30667, item_name = 'Ring of Unrelenting Storms'
WHERE phase = 0 AND class = 9 AND tab = 1 AND slot = 10 AND item_entry = 32941;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28590, item_name = 'Ribbon of Sacrifice'
WHERE phase = 0 AND class = 9 AND tab = 1 AND slot = 13 AND item_entry = 29370;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30642, item_name = 'Drape of the Righteous'
WHERE phase = 0 AND class = 9 AND tab = 1 AND slot = 14 AND item_entry = 29369;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34604, item_name = 'Jaded Crystal Dagger'
WHERE phase = 0 AND class = 9 AND tab = 1 AND slot = 15 AND item_entry = 28633;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28734, item_name = 'Jewel of Infinite Possibilities'
WHERE phase = 0 AND class = 9 AND tab = 1 AND slot = 16 AND item_entry = 0;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28744, item_name = 'Uni-Mind Headdress'
WHERE phase = 0 AND class = 9 AND tab = 2 AND slot = 0 AND item_entry = 24266;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34607, item_name = 'Fel-tinged Mantle'
WHERE phase = 0 AND class = 9 AND tab = 2 AND slot = 2 AND item_entry = 30925;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28602, item_name = 'Robe of the Elder Scribes'
WHERE phase = 0 AND class = 9 AND tab = 2 AND slot = 4 AND item_entry = 31297;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28594, item_name = 'Trial-Fire Trousers'
WHERE phase = 0 AND class = 9 AND tab = 2 AND slot = 6 AND item_entry = 24262;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28515, item_name = 'Bands of Nefarious Deeds'
WHERE phase = 0 AND class = 9 AND tab = 2 AND slot = 8 AND item_entry = 34697;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30668, item_name = 'Grasp of the Dead'
WHERE phase = 0 AND class = 9 AND tab = 2 AND slot = 9 AND item_entry = 34808;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30667, item_name = 'Ring of Unrelenting Storms'
WHERE phase = 0 AND class = 9 AND tab = 2 AND slot = 10 AND item_entry = 32941;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28590, item_name = 'Ribbon of Sacrifice'
WHERE phase = 0 AND class = 9 AND tab = 2 AND slot = 13 AND item_entry = 29370;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30642, item_name = 'Drape of the Righteous'
WHERE phase = 0 AND class = 9 AND tab = 2 AND slot = 14 AND item_entry = 29369;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34604, item_name = 'Jaded Crystal Dagger'
WHERE phase = 0 AND class = 9 AND tab = 2 AND slot = 15 AND item_entry = 28633;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28734, item_name = 'Jewel of Infinite Possibilities'
WHERE phase = 0 AND class = 9 AND tab = 2 AND slot = 16 AND item_entry = 0;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28732, item_name = 'Cowl of Defiance'
WHERE phase = 0 AND class = 11 AND tab = 0 AND slot = 0 AND item_entry = 29504;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28530, item_name = 'Brooch of Unquenchable Fury'
WHERE phase = 0 AND class = 11 AND tab = 0 AND slot = 1 AND item_entry = 28134;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28647, item_name = 'Forest Wind Shoulderpads'
WHERE phase = 0 AND class = 11 AND tab = 0 AND slot = 2 AND item_entry = 28255;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28600, item_name = 'Stonebough Jerkin'
WHERE phase = 0 AND class = 11 AND tab = 0 AND slot = 4 AND item_entry = 27818;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28655, item_name = 'Cord of Nature''s Sustenance'
WHERE phase = 0 AND class = 11 AND tab = 0 AND slot = 5 AND item_entry = 27783;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28591, item_name = 'Earthsoul Leggings'
WHERE phase = 0 AND class = 11 AND tab = 0 AND slot = 6 AND item_entry = 27492;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28752, item_name = 'Forestlord Striders'
WHERE phase = 0 AND class = 11 AND tab = 0 AND slot = 7 AND item_entry = 27914;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28521, item_name = 'Mitts of the Treemender'
WHERE phase = 0 AND class = 11 AND tab = 0 AND slot = 9 AND item_entry = 28214;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30667, item_name = 'Ring of Unrelenting Storms'
WHERE phase = 0 AND class = 11 AND tab = 0 AND slot = 11 AND item_entry = 28227;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28590, item_name = 'Ribbon of Sacrifice'
WHERE phase = 0 AND class = 11 AND tab = 0 AND slot = 13 AND item_entry = 38290;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30642, item_name = 'Drape of the Righteous'
WHERE phase = 0 AND class = 11 AND tab = 0 AND slot = 14 AND item_entry = 29369;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34604, item_name = 'Jaded Crystal Dagger'
WHERE phase = 0 AND class = 11 AND tab = 0 AND slot = 15 AND item_entry = 28633;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28734, item_name = 'Jewel of Infinite Possibilities'
WHERE phase = 0 AND class = 11 AND tab = 0 AND slot = 16 AND item_entry = 0;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27518, item_name = 'Ivory Idol of the Moongoddess'
WHERE phase = 0 AND class = 11 AND tab = 0 AND slot = 17 AND item_entry = 28568;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28755, item_name = 'Bladed Shoulderpads of the Merciless'
WHERE phase = 0 AND class = 11 AND tab = 1 AND slot = 2 AND item_entry = 32080;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28601, item_name = 'Chestguard of the Conniver'
WHERE phase = 0 AND class = 11 AND tab = 1 AND slot = 4 AND item_entry = 23226;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28750, item_name = 'Girdle of Treachery'
WHERE phase = 0 AND class = 11 AND tab = 1 AND slot = 5 AND item_entry = 32769;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28514, item_name = 'Bracers of Maliciousness'
WHERE phase = 0 AND class = 11 AND tab = 1 AND slot = 8 AND item_entry = 30944;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30644, item_name = 'Grips of Deftness'
WHERE phase = 0 AND class = 11 AND tab = 1 AND slot = 9 AND item_entry = 30943;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28675, item_name = 'Shermanar Great-Ring'
WHERE phase = 0 AND class = 11 AND tab = 1 AND slot = 10 AND item_entry = 29277;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28649, item_name = 'Garona''s Signet Ring'
WHERE phase = 0 AND class = 11 AND tab = 1 AND slot = 11 AND item_entry = 29384;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31113, item_name = 'Violet Badge'
WHERE phase = 0 AND class = 11 AND tab = 1 AND slot = 12 AND item_entry = 31859;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28660, item_name = 'Gilded Thorium Cloak'
WHERE phase = 0 AND class = 11 AND tab = 1 AND slot = 14 AND item_entry = 34810;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28658, item_name = 'Terestian''s Stranglestaff'
WHERE phase = 0 AND class = 11 AND tab = 1 AND slot = 15 AND item_entry = 31186;
UPDATE ai_playerbot_fixed_gear SET item_entry = 23198, item_name = 'Idol of Brutality'
WHERE phase = 0 AND class = 11 AND tab = 1 AND slot = 17 AND item_entry = 28568;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28732, item_name = 'Cowl of Defiance'
WHERE phase = 0 AND class = 11 AND tab = 2 AND slot = 0 AND item_entry = 29505;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34677, item_name = 'Shattered Sun Pendant of Restoration'
WHERE phase = 0 AND class = 11 AND tab = 2 AND slot = 1 AND item_entry = 28609;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28591, item_name = 'Earthsoul Leggings'
WHERE phase = 0 AND class = 11 AND tab = 2 AND slot = 6 AND item_entry = 31335;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28752, item_name = 'Forestlord Striders'
WHERE phase = 0 AND class = 11 AND tab = 2 AND slot = 7 AND item_entry = 28251;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28521, item_name = 'Mitts of the Treemender'
WHERE phase = 0 AND class = 11 AND tab = 2 AND slot = 9 AND item_entry = 29506;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28661, item_name = 'Mender''s Heart-Ring'
WHERE phase = 0 AND class = 11 AND tab = 2 AND slot = 10 AND item_entry = 31383;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28753, item_name = 'Ring of Recurrence'
WHERE phase = 0 AND class = 11 AND tab = 2 AND slot = 11 AND item_entry = 27780;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28590, item_name = 'Ribbon of Sacrifice'
WHERE phase = 0 AND class = 11 AND tab = 2 AND slot = 12 AND item_entry = 29376;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34470, item_name = 'Timbal''s Focusing Crystal'
WHERE phase = 0 AND class = 11 AND tab = 2 AND slot = 13 AND item_entry = 38288;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28582, item_name = 'Red Riding Hood''s Cloak'
WHERE phase = 0 AND class = 11 AND tab = 2 AND slot = 14 AND item_entry = 31329;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28522, item_name = 'Shard of the Virtuous'
WHERE phase = 0 AND class = 11 AND tab = 2 AND slot = 15 AND item_entry = 28604;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28728, item_name = 'Aran''s Soothing Sapphire'
WHERE phase = 0 AND class = 11 AND tab = 2 AND slot = 16 AND item_entry = 0;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27886, item_name = 'Idol of the Emerald Queen'
WHERE phase = 0 AND class = 11 AND tab = 2 AND slot = 17 AND item_entry = 28568;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32088, item_name = 'Cowl of Beastly Rage'
WHERE phase = 0 AND class = 11 AND tab = 3 AND slot = 0 AND item_entry = 28732;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29386, item_name = 'Necklace of the Juggernaut'
WHERE phase = 0 AND class = 11 AND tab = 3 AND slot = 1 AND item_entry = 24106;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28601, item_name = 'Chestguard of the Conniver'
WHERE phase = 0 AND class = 11 AND tab = 3 AND slot = 4 AND item_entry = 25689;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30535, item_name = 'Forestwalker Kilt'
WHERE phase = 0 AND class = 11 AND tab = 3 AND slot = 6 AND item_entry = 25690;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29181, item_name = 'Timelapse Shard'
WHERE phase = 0 AND class = 11 AND tab = 3 AND slot = 13 AND item_entry = 34473;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29171, item_name = 'Earthwarden'
WHERE phase = 0 AND class = 11 AND tab = 3 AND slot = 15 AND item_entry = 31186;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33514, item_name = 'Pauldrons of Gruesome Fate'
WHERE phase = 1 AND class = 1 AND tab = 0 AND slot = 2 AND item_entry = 30740;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33215, item_name = 'Bloodstained Elven Battlevest'
WHERE phase = 1 AND class = 1 AND tab = 0 AND slot = 4 AND item_entry = 34615;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29950, item_name = 'Greaves of the Bloodwarder'
WHERE phase = 1 AND class = 1 AND tab = 0 AND slot = 6 AND item_entry = 29022;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33512, item_name = 'Furious Deathgrips'
WHERE phase = 1 AND class = 1 AND tab = 0 AND slot = 9 AND item_entry = 29020;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29298, item_name = 'Band of Eternity'
WHERE phase = 1 AND class = 1 AND tab = 0 AND slot = 11 AND item_entry = 30738;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30627, item_name = 'Tsunami Talisman'
WHERE phase = 1 AND class = 1 AND tab = 0 AND slot = 12 AND item_entry = 35702;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30446, item_name = 'Solarian''s Sapphire'
WHERE phase = 1 AND class = 1 AND tab = 0 AND slot = 13 AND item_entry = 38287;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33590, item_name = 'Cloak of Fiends'
WHERE phase = 1 AND class = 1 AND tab = 0 AND slot = 14 AND item_entry = 30729;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28794, item_name = 'Axe of the Gronn Lords'
WHERE phase = 1 AND class = 1 AND tab = 0 AND slot = 15 AND item_entry = 29356;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30053, item_name = 'Pauldrons of the Wardancer'
WHERE phase = 1 AND class = 1 AND tab = 1 AND slot = 2 AND item_entry = 30740;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33215, item_name = 'Bloodstained Elven Battlevest'
WHERE phase = 1 AND class = 1 AND tab = 1 AND slot = 4 AND item_entry = 34615;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29950, item_name = 'Greaves of the Bloodwarder'
WHERE phase = 1 AND class = 1 AND tab = 1 AND slot = 6 AND item_entry = 29022;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33512, item_name = 'Furious Deathgrips'
WHERE phase = 1 AND class = 1 AND tab = 1 AND slot = 9 AND item_entry = 29020;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29298, item_name = 'Band of Eternity'
WHERE phase = 1 AND class = 1 AND tab = 1 AND slot = 11 AND item_entry = 30738;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30446, item_name = 'Solarian''s Sapphire'
WHERE phase = 1 AND class = 1 AND tab = 1 AND slot = 12 AND item_entry = 35702;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30627, item_name = 'Tsunami Talisman'
WHERE phase = 1 AND class = 1 AND tab = 1 AND slot = 13 AND item_entry = 29383;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33590, item_name = 'Cloak of Fiends'
WHERE phase = 1 AND class = 1 AND tab = 1 AND slot = 14 AND item_entry = 30729;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28768, item_name = 'Malchazeen'
WHERE phase = 1 AND class = 1 AND tab = 1 AND slot = 15 AND item_entry = 23544;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34616, item_name = 'Breeching Comet'
WHERE phase = 1 AND class = 1 AND tab = 1 AND slot = 16 AND item_entry = 23544;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29983, item_name = 'Fel-Steel Warhelm'
WHERE phase = 1 AND class = 1 AND tab = 2 AND slot = 0 AND item_entry = 23535;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30099, item_name = 'Frayed Tether of the Drowned'
WHERE phase = 1 AND class = 1 AND tab = 2 AND slot = 1 AND item_entry = 28674;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33481, item_name = 'Pauldrons of Stone Resolve'
WHERE phase = 1 AND class = 1 AND tab = 2 AND slot = 2 AND item_entry = 29016;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33215, item_name = 'Bloodstained Elven Battlevest'
WHERE phase = 1 AND class = 1 AND tab = 2 AND slot = 4 AND item_entry = 29012;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33515, item_name = 'Unwavering Legguards'
WHERE phase = 1 AND class = 1 AND tab = 2 AND slot = 6 AND item_entry = 29015;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33517, item_name = 'Bonefist Gauntlets'
WHERE phase = 1 AND class = 1 AND tab = 2 AND slot = 9 AND item_entry = 29017;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29298, item_name = 'Band of Eternity'
WHERE phase = 1 AND class = 1 AND tab = 2 AND slot = 10 AND item_entry = 29384;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33054, item_name = 'The Seal of Danzalar'
WHERE phase = 1 AND class = 1 AND tab = 2 AND slot = 11 AND item_entry = 29278;
UPDATE ai_playerbot_fixed_gear SET item_entry = 37128, item_name = 'Balebrew Charm'
WHERE phase = 1 AND class = 1 AND tab = 2 AND slot = 12 AND item_entry = 34473;
UPDATE ai_playerbot_fixed_gear SET item_entry = 37127, item_name = 'Brightbrew Charm'
WHERE phase = 1 AND class = 1 AND tab = 2 AND slot = 13 AND item_entry = 31858;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33593, item_name = 'Slikk''s Cloak of Placation'
WHERE phase = 1 AND class = 1 AND tab = 2 AND slot = 14 AND item_entry = 28660;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28768, item_name = 'Malchazeen'
WHERE phase = 1 AND class = 1 AND tab = 2 AND slot = 15 AND item_entry = 28749;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30084, item_name = 'Pauldrons of the Argent Sentinel'
WHERE phase = 1 AND class = 2 AND tab = 0 AND slot = 2 AND item_entry = 29064;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30065, item_name = 'Glowing Breastplate of Truth'
WHERE phase = 1 AND class = 2 AND tab = 0 AND slot = 4 AND item_entry = 29062;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33518, item_name = 'High Justicar''s Legplates'
WHERE phase = 1 AND class = 2 AND tab = 0 AND slot = 6 AND item_entry = 29063;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33519, item_name = 'Handguards of the Templar'
WHERE phase = 1 AND class = 2 AND tab = 0 AND slot = 9 AND item_entry = 29065;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30619, item_name = 'Fel Reaver''s Piston'
WHERE phase = 1 AND class = 2 AND tab = 0 AND slot = 12 AND item_entry = 28727;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30626, item_name = 'Sextant of Unstable Currents'
WHERE phase = 1 AND class = 2 AND tab = 0 AND slot = 13 AND item_entry = 38288;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33592, item_name = 'Cloak of Ancient Rituals'
WHERE phase = 1 AND class = 2 AND tab = 0 AND slot = 14 AND item_entry = 28765;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33332, item_name = 'Enamelled Disc of Mojo'
WHERE phase = 1 AND class = 2 AND tab = 0 AND slot = 16 AND item_entry = 29267;
UPDATE ai_playerbot_fixed_gear SET item_entry = 23201, item_name = 'Libram of Divinity'
WHERE phase = 1 AND class = 2 AND tab = 0 AND slot = 17 AND item_entry = 30063;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33810, item_name = 'Amani Mask of Death'
WHERE phase = 1 AND class = 2 AND tab = 1 AND slot = 0 AND item_entry = 23535;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33481, item_name = 'Pauldrons of Stone Resolve'
WHERE phase = 1 AND class = 2 AND tab = 1 AND slot = 2 AND item_entry = 29070;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33517, item_name = 'Bonefist Gauntlets'
WHERE phase = 1 AND class = 2 AND tab = 1 AND slot = 9 AND item_entry = 29067;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30083, item_name = 'Ring of Sundered Souls'
WHERE phase = 1 AND class = 2 AND tab = 1 AND slot = 11 AND item_entry = 29278;
UPDATE ai_playerbot_fixed_gear SET item_entry = 37127, item_name = 'Brightbrew Charm'
WHERE phase = 1 AND class = 2 AND tab = 1 AND slot = 12 AND item_entry = 31859;
UPDATE ai_playerbot_fixed_gear SET item_entry = 37128, item_name = 'Balebrew Charm'
WHERE phase = 1 AND class = 2 AND tab = 1 AND slot = 13 AND item_entry = 34473;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33593, item_name = 'Slikk''s Cloak of Placation'
WHERE phase = 1 AND class = 2 AND tab = 1 AND slot = 14 AND item_entry = 28660;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34611, item_name = 'Cudgel of Consecration'
WHERE phase = 1 AND class = 2 AND tab = 1 AND slot = 15 AND item_entry = 32450;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29388, item_name = 'Libram of Repentance'
WHERE phase = 1 AND class = 2 AND tab = 1 AND slot = 17 AND item_entry = 30063;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33514, item_name = 'Pauldrons of Gruesome Fate'
WHERE phase = 1 AND class = 2 AND tab = 2 AND slot = 2 AND item_entry = 30740;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33215, item_name = 'Bloodstained Elven Battlevest'
WHERE phase = 1 AND class = 2 AND tab = 2 AND slot = 4 AND item_entry = 34615;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33501, item_name = 'Bloodthirster''s Wargreaves'
WHERE phase = 1 AND class = 2 AND tab = 2 AND slot = 6 AND item_entry = 29074;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33512, item_name = 'Furious Deathgrips'
WHERE phase = 1 AND class = 2 AND tab = 2 AND slot = 9 AND item_entry = 29072;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29298, item_name = 'Band of Eternity'
WHERE phase = 1 AND class = 2 AND tab = 2 AND slot = 11 AND item_entry = 30738;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30627, item_name = 'Tsunami Talisman'
WHERE phase = 1 AND class = 2 AND tab = 2 AND slot = 12 AND item_entry = 34472;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30619, item_name = 'Fel Reaver''s Piston'
WHERE phase = 1 AND class = 2 AND tab = 2 AND slot = 13 AND item_entry = 35702;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33590, item_name = 'Cloak of Fiends'
WHERE phase = 1 AND class = 2 AND tab = 2 AND slot = 14 AND item_entry = 30729;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27484, item_name = 'Libram of Avengement'
WHERE phase = 1 AND class = 2 AND tab = 2 AND slot = 17 AND item_entry = 30063;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30059, item_name = 'Choker of Animalistic Fury'
WHERE phase = 1 AND class = 3 AND tab = 0 AND slot = 1 AND item_entry = 29381;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33328, item_name = 'Arrow-fall Chestguard'
WHERE phase = 1 AND class = 3 AND tab = 0 AND slot = 4 AND item_entry = 34614;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30046, item_name = 'Belt of the Black Eagle'
WHERE phase = 1 AND class = 3 AND tab = 0 AND slot = 5 AND item_entry = 25789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29298, item_name = 'Band of Eternity'
WHERE phase = 1 AND class = 3 AND tab = 0 AND slot = 11 AND item_entry = 30738;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30627, item_name = 'Tsunami Talisman'
WHERE phase = 1 AND class = 3 AND tab = 0 AND slot = 12 AND item_entry = 35702;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28830, item_name = 'Dragonspine Trophy'
WHERE phase = 1 AND class = 3 AND tab = 0 AND slot = 13 AND item_entry = 29383;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34616, item_name = 'Breeching Comet'
WHERE phase = 1 AND class = 3 AND tab = 0 AND slot = 15 AND item_entry = 27903;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28768, item_name = 'Malchazeen'
WHERE phase = 1 AND class = 3 AND tab = 0 AND slot = 16 AND item_entry = 0;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33286, item_name = 'Mojo-mender''s Mask'
WHERE phase = 1 AND class = 3 AND tab = 1 AND slot = 0 AND item_entry = 28801;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30059, item_name = 'Choker of Animalistic Fury'
WHERE phase = 1 AND class = 3 AND tab = 1 AND slot = 1 AND item_entry = 29381;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33328, item_name = 'Arrow-fall Chestguard'
WHERE phase = 1 AND class = 3 AND tab = 1 AND slot = 4 AND item_entry = 34614;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30046, item_name = 'Belt of the Black Eagle'
WHERE phase = 1 AND class = 3 AND tab = 1 AND slot = 5 AND item_entry = 25789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29985, item_name = 'Void Reaver Greaves'
WHERE phase = 1 AND class = 3 AND tab = 1 AND slot = 6 AND item_entry = 29083;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33528, item_name = 'Gauntlets of Sniping'
WHERE phase = 1 AND class = 3 AND tab = 1 AND slot = 9 AND item_entry = 29085;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29298, item_name = 'Band of Eternity'
WHERE phase = 1 AND class = 3 AND tab = 1 AND slot = 11 AND item_entry = 30738;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30627, item_name = 'Tsunami Talisman'
WHERE phase = 1 AND class = 3 AND tab = 1 AND slot = 12 AND item_entry = 35702;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28830, item_name = 'Dragonspine Trophy'
WHERE phase = 1 AND class = 3 AND tab = 1 AND slot = 13 AND item_entry = 38287;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28768, item_name = 'Malchazeen'
WHERE phase = 1 AND class = 3 AND tab = 1 AND slot = 15 AND item_entry = 27903;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34616, item_name = 'Breeching Comet'
WHERE phase = 1 AND class = 3 AND tab = 1 AND slot = 16 AND item_entry = 0;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33286, item_name = 'Mojo-mender''s Mask'
WHERE phase = 1 AND class = 3 AND tab = 2 AND slot = 0 AND item_entry = 28801;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30059, item_name = 'Choker of Animalistic Fury'
WHERE phase = 1 AND class = 3 AND tab = 2 AND slot = 1 AND item_entry = 29381;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33328, item_name = 'Arrow-fall Chestguard'
WHERE phase = 1 AND class = 3 AND tab = 2 AND slot = 4 AND item_entry = 34614;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30046, item_name = 'Belt of the Black Eagle'
WHERE phase = 1 AND class = 3 AND tab = 2 AND slot = 5 AND item_entry = 25789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29985, item_name = 'Void Reaver Greaves'
WHERE phase = 1 AND class = 3 AND tab = 2 AND slot = 6 AND item_entry = 29083;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33528, item_name = 'Gauntlets of Sniping'
WHERE phase = 1 AND class = 3 AND tab = 2 AND slot = 9 AND item_entry = 29085;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29298, item_name = 'Band of Eternity'
WHERE phase = 1 AND class = 3 AND tab = 2 AND slot = 11 AND item_entry = 30738;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30627, item_name = 'Tsunami Talisman'
WHERE phase = 1 AND class = 3 AND tab = 2 AND slot = 12 AND item_entry = 35702;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28830, item_name = 'Dragonspine Trophy'
WHERE phase = 1 AND class = 3 AND tab = 2 AND slot = 13 AND item_entry = 38287;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28768, item_name = 'Malchazeen'
WHERE phase = 1 AND class = 3 AND tab = 2 AND slot = 15 AND item_entry = 27903;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34616, item_name = 'Breeching Comet'
WHERE phase = 1 AND class = 3 AND tab = 2 AND slot = 16 AND item_entry = 0;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33972, item_name = 'Mask of Primal Power'
WHERE phase = 1 AND class = 4 AND tab = 0 AND slot = 0 AND item_entry = 28732;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29047, item_name = 'Netherblade Shoulderpads'
WHERE phase = 1 AND class = 4 AND tab = 0 AND slot = 2 AND item_entry = 30055;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33329, item_name = 'Shadowtooth Trollskin Cuirass'
WHERE phase = 1 AND class = 4 AND tab = 0 AND slot = 4 AND item_entry = 29045;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29298, item_name = 'Band of Eternity'
WHERE phase = 1 AND class = 4 AND tab = 0 AND slot = 11 AND item_entry = 30738;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30450, item_name = 'Warp-Spring Coil'
WHERE phase = 1 AND class = 4 AND tab = 0 AND slot = 12 AND item_entry = 35702;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30627, item_name = 'Tsunami Talisman'
WHERE phase = 1 AND class = 4 AND tab = 0 AND slot = 13 AND item_entry = 38287;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28770, item_name = 'Nathrezim Mindblade'
WHERE phase = 1 AND class = 4 AND tab = 0 AND slot = 15 AND item_entry = 29360;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28768, item_name = 'Malchazeen'
WHERE phase = 1 AND class = 4 AND tab = 0 AND slot = 16 AND item_entry = 31492;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28772, item_name = 'Sunfury Bow of the Phoenix'
WHERE phase = 1 AND class = 4 AND tab = 0 AND slot = 17 AND item_entry = 34603;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33972, item_name = 'Mask of Primal Power'
WHERE phase = 1 AND class = 4 AND tab = 1 AND slot = 0 AND item_entry = 28732;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29047, item_name = 'Netherblade Shoulderpads'
WHERE phase = 1 AND class = 4 AND tab = 1 AND slot = 2 AND item_entry = 30055;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33329, item_name = 'Shadowtooth Trollskin Cuirass'
WHERE phase = 1 AND class = 4 AND tab = 1 AND slot = 4 AND item_entry = 28601;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33538, item_name = 'Shallow-grave Trousers'
WHERE phase = 1 AND class = 4 AND tab = 1 AND slot = 6 AND item_entry = 29046;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33222, item_name = 'Nyn''jah''s Tabi Boots'
WHERE phase = 1 AND class = 4 AND tab = 1 AND slot = 7 AND item_entry = 30060;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29298, item_name = 'Band of Eternity'
WHERE phase = 1 AND class = 4 AND tab = 1 AND slot = 11 AND item_entry = 30738;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30450, item_name = 'Warp-Spring Coil'
WHERE phase = 1 AND class = 4 AND tab = 1 AND slot = 12 AND item_entry = 35702;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30627, item_name = 'Tsunami Talisman'
WHERE phase = 1 AND class = 4 AND tab = 1 AND slot = 13 AND item_entry = 38287;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28768, item_name = 'Malchazeen'
WHERE phase = 1 AND class = 4 AND tab = 1 AND slot = 15 AND item_entry = 28189;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34609, item_name = 'Quickening Blade of the Prince'
WHERE phase = 1 AND class = 4 AND tab = 1 AND slot = 16 AND item_entry = 28189;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28772, item_name = 'Sunfury Bow of the Phoenix'
WHERE phase = 1 AND class = 4 AND tab = 1 AND slot = 17 AND item_entry = 34603;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33972, item_name = 'Mask of Primal Power'
WHERE phase = 1 AND class = 4 AND tab = 2 AND slot = 0 AND item_entry = 28732;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29047, item_name = 'Netherblade Shoulderpads'
WHERE phase = 1 AND class = 4 AND tab = 2 AND slot = 2 AND item_entry = 34613;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33329, item_name = 'Shadowtooth Trollskin Cuirass'
WHERE phase = 1 AND class = 4 AND tab = 2 AND slot = 4 AND item_entry = 28601;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29048, item_name = 'Netherblade Gloves'
WHERE phase = 1 AND class = 4 AND tab = 2 AND slot = 9 AND item_entry = 33539;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29298, item_name = 'Band of Eternity'
WHERE phase = 1 AND class = 4 AND tab = 2 AND slot = 11 AND item_entry = 30738;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30450, item_name = 'Warp-Spring Coil'
WHERE phase = 1 AND class = 4 AND tab = 2 AND slot = 12 AND item_entry = 35702;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30627, item_name = 'Tsunami Talisman'
WHERE phase = 1 AND class = 4 AND tab = 2 AND slot = 13 AND item_entry = 38287;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28768, item_name = 'Malchazeen'
WHERE phase = 1 AND class = 4 AND tab = 2 AND slot = 15 AND item_entry = 28189;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34609, item_name = 'Quickening Blade of the Prince'
WHERE phase = 1 AND class = 4 AND tab = 2 AND slot = 16 AND item_entry = 28189;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28772, item_name = 'Sunfury Bow of the Phoenix'
WHERE phase = 1 AND class = 4 AND tab = 2 AND slot = 17 AND item_entry = 34603;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29986, item_name = 'Cowl of the Grand Engineer'
WHERE phase = 1 AND class = 5 AND tab = 0 AND slot = 0 AND item_entry = 29049;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33489, item_name = 'Mantle of Ill Intent'
WHERE phase = 1 AND class = 5 AND tab = 0 AND slot = 2 AND item_entry = 29054;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33317, item_name = 'Robe of Departed Spirits'
WHERE phase = 1 AND class = 5 AND tab = 0 AND slot = 4 AND item_entry = 29050;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33357, item_name = 'Footpads of Madness'
WHERE phase = 1 AND class = 5 AND tab = 0 AND slot = 7 AND item_entry = 30100;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33587, item_name = 'Light-Blessed Bonds'
WHERE phase = 1 AND class = 5 AND tab = 0 AND slot = 9 AND item_entry = 29055;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29920, item_name = 'Phoenix-Ring of Rebirth'
WHERE phase = 1 AND class = 5 AND tab = 0 AND slot = 10 AND item_entry = 30736;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29307, item_name = 'Band of Eternity'
WHERE phase = 1 AND class = 5 AND tab = 0 AND slot = 11 AND item_entry = 34625;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30665, item_name = 'Earring of Soulful Meditation'
WHERE phase = 1 AND class = 5 AND tab = 0 AND slot = 12 AND item_entry = 38288;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30626, item_name = 'Sextant of Unstable Currents'
WHERE phase = 1 AND class = 5 AND tab = 0 AND slot = 13 AND item_entry = 29376;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28771, item_name = 'Light''s Justice'
WHERE phase = 1 AND class = 5 AND tab = 0 AND slot = 15 AND item_entry = 28782;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33325, item_name = 'Voodoo Shaker'
WHERE phase = 1 AND class = 5 AND tab = 0 AND slot = 16 AND item_entry = 0;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28783, item_name = 'Eredar Wand of Obliteration'
WHERE phase = 1 AND class = 5 AND tab = 0 AND slot = 17 AND item_entry = 28588;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29986, item_name = 'Cowl of the Grand Engineer'
WHERE phase = 1 AND class = 5 AND tab = 1 AND slot = 0 AND item_entry = 29049;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33489, item_name = 'Mantle of Ill Intent'
WHERE phase = 1 AND class = 5 AND tab = 1 AND slot = 2 AND item_entry = 29054;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33317, item_name = 'Robe of Departed Spirits'
WHERE phase = 1 AND class = 5 AND tab = 1 AND slot = 4 AND item_entry = 29050;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33357, item_name = 'Footpads of Madness'
WHERE phase = 1 AND class = 5 AND tab = 1 AND slot = 7 AND item_entry = 30100;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33587, item_name = 'Light-Blessed Bonds'
WHERE phase = 1 AND class = 5 AND tab = 1 AND slot = 9 AND item_entry = 29055;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29920, item_name = 'Phoenix-Ring of Rebirth'
WHERE phase = 1 AND class = 5 AND tab = 1 AND slot = 10 AND item_entry = 30736;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29307, item_name = 'Band of Eternity'
WHERE phase = 1 AND class = 5 AND tab = 1 AND slot = 11 AND item_entry = 34625;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30665, item_name = 'Earring of Soulful Meditation'
WHERE phase = 1 AND class = 5 AND tab = 1 AND slot = 12 AND item_entry = 38288;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30626, item_name = 'Sextant of Unstable Currents'
WHERE phase = 1 AND class = 5 AND tab = 1 AND slot = 13 AND item_entry = 29376;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28771, item_name = 'Light''s Justice'
WHERE phase = 1 AND class = 5 AND tab = 1 AND slot = 15 AND item_entry = 28782;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33325, item_name = 'Voodoo Shaker'
WHERE phase = 1 AND class = 5 AND tab = 1 AND slot = 16 AND item_entry = 0;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28783, item_name = 'Eredar Wand of Obliteration'
WHERE phase = 1 AND class = 5 AND tab = 1 AND slot = 17 AND item_entry = 28588;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33281, item_name = 'Brooch of Nature''s Mercy'
WHERE phase = 1 AND class = 5 AND tab = 2 AND slot = 1 AND item_entry = 28762;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33584, item_name = 'Pantaloons of Arcane Annihilation'
WHERE phase = 1 AND class = 5 AND tab = 2 AND slot = 6 AND item_entry = 30734;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33586, item_name = 'Studious Wraps'
WHERE phase = 1 AND class = 5 AND tab = 2 AND slot = 9 AND item_entry = 30725;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29922, item_name = 'Band of Al''ar'
WHERE phase = 1 AND class = 5 AND tab = 2 AND slot = 10 AND item_entry = 28753;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30626, item_name = 'Sextant of Unstable Currents'
WHERE phase = 1 AND class = 5 AND tab = 2 AND slot = 12 AND item_entry = 28789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30665, item_name = 'Earring of Soulful Meditation'
WHERE phase = 1 AND class = 5 AND tab = 2 AND slot = 13 AND item_entry = 34470;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33591, item_name = 'Shadowcaster''s Drape'
WHERE phase = 1 AND class = 5 AND tab = 2 AND slot = 14 AND item_entry = 28766;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34611, item_name = 'Cudgel of Consecration'
WHERE phase = 1 AND class = 5 AND tab = 2 AND slot = 15 AND item_entry = 24557;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30049, item_name = 'Fathomstone'
WHERE phase = 1 AND class = 5 AND tab = 2 AND slot = 16 AND item_entry = 0;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28783, item_name = 'Eredar Wand of Obliteration'
WHERE phase = 1 AND class = 5 AND tab = 2 AND slot = 17 AND item_entry = 28673;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33286, item_name = 'Mojo-mender''s Mask'
WHERE phase = 1 AND class = 7 AND tab = 0 AND slot = 0 AND item_entry = 29035;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33281, item_name = 'Brooch of Nature''s Mercy'
WHERE phase = 1 AND class = 7 AND tab = 0 AND slot = 1 AND item_entry = 28762;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33970, item_name = 'Pauldrons of the Furious Elements'
WHERE phase = 1 AND class = 7 AND tab = 0 AND slot = 2 AND item_entry = 29037;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33533, item_name = 'Avalanche Leggings'
WHERE phase = 1 AND class = 7 AND tab = 0 AND slot = 6 AND item_entry = 29036;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33535, item_name = 'Earthquake Bracers'
WHERE phase = 1 AND class = 7 AND tab = 0 AND slot = 8 AND item_entry = 27522;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33534, item_name = 'Grips of Nature''s Wrath'
WHERE phase = 1 AND class = 7 AND tab = 0 AND slot = 9 AND item_entry = 29034;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29922, item_name = 'Band of Al''ar'
WHERE phase = 1 AND class = 7 AND tab = 0 AND slot = 10 AND item_entry = 28753;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30626, item_name = 'Sextant of Unstable Currents'
WHERE phase = 1 AND class = 7 AND tab = 0 AND slot = 12 AND item_entry = 34470;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30619, item_name = 'Fel Reaver''s Piston'
WHERE phase = 1 AND class = 7 AND tab = 0 AND slot = 13 AND item_entry = 28789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33591, item_name = 'Shadowcaster''s Drape'
WHERE phase = 1 AND class = 7 AND tab = 0 AND slot = 14 AND item_entry = 30735;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28770, item_name = 'Nathrezim Mindblade'
WHERE phase = 1 AND class = 7 AND tab = 0 AND slot = 15 AND item_entry = 34611;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33332, item_name = 'Enamelled Disc of Mojo'
WHERE phase = 1 AND class = 7 AND tab = 0 AND slot = 16 AND item_entry = 29268;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28248, item_name = 'Totem of the Void'
WHERE phase = 1 AND class = 7 AND tab = 0 AND slot = 17 AND item_entry = 30023;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33286, item_name = 'Mojo-mender''s Mask'
WHERE phase = 1 AND class = 7 AND tab = 1 AND slot = 0 AND item_entry = 28801;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30085, item_name = 'Mantle of the Tireless Tracker'
WHERE phase = 1 AND class = 7 AND tab = 1 AND slot = 2 AND item_entry = 29043;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33328, item_name = 'Arrow-fall Chestguard'
WHERE phase = 1 AND class = 7 AND tab = 1 AND slot = 4 AND item_entry = 34614;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33527, item_name = 'Shifting Camouflage Pants'
WHERE phase = 1 AND class = 7 AND tab = 1 AND slot = 6 AND item_entry = 30739;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33528, item_name = 'Gauntlets of Sniping'
WHERE phase = 1 AND class = 7 AND tab = 1 AND slot = 9 AND item_entry = 29039;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29298, item_name = 'Band of Eternity'
WHERE phase = 1 AND class = 7 AND tab = 1 AND slot = 11 AND item_entry = 30738;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30626, item_name = 'Sextant of Unstable Currents'
WHERE phase = 1 AND class = 7 AND tab = 1 AND slot = 12 AND item_entry = 35702;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30627, item_name = 'Tsunami Talisman'
WHERE phase = 1 AND class = 7 AND tab = 1 AND slot = 13 AND item_entry = 38287;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34611, item_name = 'Cudgel of Consecration'
WHERE phase = 1 AND class = 7 AND tab = 1 AND slot = 15 AND item_entry = 34616;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28768, item_name = 'Malchazeen'
WHERE phase = 1 AND class = 7 AND tab = 1 AND slot = 16 AND item_entry = 34616;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27815, item_name = 'Totem of the Astral Winds'
WHERE phase = 1 AND class = 7 AND tab = 1 AND slot = 17 AND item_entry = 30023;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33286, item_name = 'Mojo-mender''s Mask'
WHERE phase = 1 AND class = 7 AND tab = 2 AND slot = 0 AND item_entry = 30728;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33965, item_name = 'Hauberk of the Furious Elements'
WHERE phase = 1 AND class = 7 AND tab = 2 AND slot = 4 AND item_entry = 28735;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33530, item_name = 'Natural Life Leggings'
WHERE phase = 1 AND class = 7 AND tab = 2 AND slot = 6 AND item_entry = 29030;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33531, item_name = 'Polished Waterscale Gloves'
WHERE phase = 1 AND class = 7 AND tab = 2 AND slot = 9 AND item_entry = 29032;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29307, item_name = 'Band of Eternity'
WHERE phase = 1 AND class = 7 AND tab = 2 AND slot = 10 AND item_entry = 28763;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30619, item_name = 'Fel Reaver''s Piston'
WHERE phase = 1 AND class = 7 AND tab = 2 AND slot = 12 AND item_entry = 38288;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30626, item_name = 'Sextant of Unstable Currents'
WHERE phase = 1 AND class = 7 AND tab = 2 AND slot = 13 AND item_entry = 29376;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33332, item_name = 'Enamelled Disc of Mojo'
WHERE phase = 1 AND class = 7 AND tab = 2 AND slot = 16 AND item_entry = 29458;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28523, item_name = 'Totem of Healing Rains'
WHERE phase = 1 AND class = 7 AND tab = 2 AND slot = 17 AND item_entry = 30023;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29986, item_name = 'Cowl of the Grand Engineer'
WHERE phase = 1 AND class = 8 AND tab = 0 AND slot = 0 AND item_entry = 28744;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33281, item_name = 'Brooch of Nature''s Mercy'
WHERE phase = 1 AND class = 8 AND tab = 0 AND slot = 1 AND item_entry = 28762;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30024, item_name = 'Mantle of the Elven Kings'
WHERE phase = 1 AND class = 8 AND tab = 0 AND slot = 2 AND item_entry = 33489;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33584, item_name = 'Pantaloons of Arcane Annihilation'
WHERE phase = 1 AND class = 8 AND tab = 0 AND slot = 6 AND item_entry = 29078;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30050, item_name = 'Boots of the Shifting Nightmare'
WHERE phase = 1 AND class = 8 AND tab = 0 AND slot = 7 AND item_entry = 30067;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33586, item_name = 'Studious Wraps'
WHERE phase = 1 AND class = 8 AND tab = 0 AND slot = 9 AND item_entry = 29080;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29922, item_name = 'Band of Al''ar'
WHERE phase = 1 AND class = 8 AND tab = 0 AND slot = 11 AND item_entry = 32779;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30720, item_name = 'Serpent-Coil Braid'
WHERE phase = 1 AND class = 8 AND tab = 0 AND slot = 12 AND item_entry = 28789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30626, item_name = 'Sextant of Unstable Currents'
WHERE phase = 1 AND class = 8 AND tab = 0 AND slot = 13 AND item_entry = 34470;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33591, item_name = 'Shadowcaster''s Drape'
WHERE phase = 1 AND class = 8 AND tab = 0 AND slot = 14 AND item_entry = 30735;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28770, item_name = 'Nathrezim Mindblade'
WHERE phase = 1 AND class = 8 AND tab = 0 AND slot = 15 AND item_entry = 24557;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33334, item_name = 'Fetish of the Primal Gods'
WHERE phase = 1 AND class = 8 AND tab = 0 AND slot = 16 AND item_entry = 0;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33281, item_name = 'Brooch of Nature''s Mercy'
WHERE phase = 1 AND class = 8 AND tab = 1 AND slot = 1 AND item_entry = 28762;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33584, item_name = 'Pantaloons of Arcane Annihilation'
WHERE phase = 1 AND class = 8 AND tab = 1 AND slot = 6 AND item_entry = 30734;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30050, item_name = 'Boots of the Shifting Nightmare'
WHERE phase = 1 AND class = 8 AND tab = 1 AND slot = 7 AND item_entry = 30067;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33586, item_name = 'Studious Wraps'
WHERE phase = 1 AND class = 8 AND tab = 1 AND slot = 9 AND item_entry = 30668;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29302, item_name = 'Band of Eternity'
WHERE phase = 1 AND class = 8 AND tab = 1 AND slot = 10 AND item_entry = 28793;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29922, item_name = 'Band of Al''ar'
WHERE phase = 1 AND class = 8 AND tab = 1 AND slot = 11 AND item_entry = 32779;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30626, item_name = 'Sextant of Unstable Currents'
WHERE phase = 1 AND class = 8 AND tab = 1 AND slot = 12 AND item_entry = 34470;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30720, item_name = 'Serpent-Coil Braid'
WHERE phase = 1 AND class = 8 AND tab = 1 AND slot = 13 AND item_entry = 28789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33591, item_name = 'Shadowcaster''s Drape'
WHERE phase = 1 AND class = 8 AND tab = 1 AND slot = 14 AND item_entry = 28766;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28802, item_name = 'Bloodmaw Magus-Blade'
WHERE phase = 1 AND class = 8 AND tab = 1 AND slot = 15 AND item_entry = 24557;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30049, item_name = 'Fathomstone'
WHERE phase = 1 AND class = 8 AND tab = 1 AND slot = 16 AND item_entry = 0;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28783, item_name = 'Eredar Wand of Obliteration'
WHERE phase = 1 AND class = 8 AND tab = 1 AND slot = 17 AND item_entry = 28673;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33281, item_name = 'Brooch of Nature''s Mercy'
WHERE phase = 1 AND class = 8 AND tab = 2 AND slot = 1 AND item_entry = 28762;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33584, item_name = 'Pantaloons of Arcane Annihilation'
WHERE phase = 1 AND class = 8 AND tab = 2 AND slot = 6 AND item_entry = 30734;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30050, item_name = 'Boots of the Shifting Nightmare'
WHERE phase = 1 AND class = 8 AND tab = 2 AND slot = 7 AND item_entry = 30067;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33586, item_name = 'Studious Wraps'
WHERE phase = 1 AND class = 8 AND tab = 2 AND slot = 9 AND item_entry = 30668;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29922, item_name = 'Band of Al''ar'
WHERE phase = 1 AND class = 8 AND tab = 2 AND slot = 10 AND item_entry = 28793;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29302, item_name = 'Band of Eternity'
WHERE phase = 1 AND class = 8 AND tab = 2 AND slot = 11 AND item_entry = 32779;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30720, item_name = 'Serpent-Coil Braid'
WHERE phase = 1 AND class = 8 AND tab = 2 AND slot = 12 AND item_entry = 34470;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30626, item_name = 'Sextant of Unstable Currents'
WHERE phase = 1 AND class = 8 AND tab = 2 AND slot = 13 AND item_entry = 28789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33591, item_name = 'Shadowcaster''s Drape'
WHERE phase = 1 AND class = 8 AND tab = 2 AND slot = 14 AND item_entry = 28766;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28802, item_name = 'Bloodmaw Magus-Blade'
WHERE phase = 1 AND class = 8 AND tab = 2 AND slot = 15 AND item_entry = 24557;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30049, item_name = 'Fathomstone'
WHERE phase = 1 AND class = 8 AND tab = 2 AND slot = 16 AND item_entry = 0;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28783, item_name = 'Eredar Wand of Obliteration'
WHERE phase = 1 AND class = 8 AND tab = 2 AND slot = 17 AND item_entry = 28673;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33281, item_name = 'Brooch of Nature''s Mercy'
WHERE phase = 1 AND class = 9 AND tab = 0 AND slot = 1 AND item_entry = 30666;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33584, item_name = 'Pantaloons of Arcane Annihilation'
WHERE phase = 1 AND class = 9 AND tab = 0 AND slot = 6 AND item_entry = 28966;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33586, item_name = 'Studious Wraps'
WHERE phase = 1 AND class = 9 AND tab = 0 AND slot = 9 AND item_entry = 28968;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29922, item_name = 'Band of Al''ar'
WHERE phase = 1 AND class = 9 AND tab = 0 AND slot = 10 AND item_entry = 28793;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30626, item_name = 'Sextant of Unstable Currents'
WHERE phase = 1 AND class = 9 AND tab = 0 AND slot = 13 AND item_entry = 28789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28802, item_name = 'Bloodmaw Magus-Blade'
WHERE phase = 1 AND class = 9 AND tab = 0 AND slot = 15 AND item_entry = 24557;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33334, item_name = 'Fetish of the Primal Gods'
WHERE phase = 1 AND class = 9 AND tab = 0 AND slot = 16 AND item_entry = 0;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33281, item_name = 'Brooch of Nature''s Mercy'
WHERE phase = 1 AND class = 9 AND tab = 1 AND slot = 1 AND item_entry = 30666;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33584, item_name = 'Pantaloons of Arcane Annihilation'
WHERE phase = 1 AND class = 9 AND tab = 1 AND slot = 6 AND item_entry = 28966;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33586, item_name = 'Studious Wraps'
WHERE phase = 1 AND class = 9 AND tab = 1 AND slot = 9 AND item_entry = 28968;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29922, item_name = 'Band of Al''ar'
WHERE phase = 1 AND class = 9 AND tab = 1 AND slot = 10 AND item_entry = 28793;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30626, item_name = 'Sextant of Unstable Currents'
WHERE phase = 1 AND class = 9 AND tab = 1 AND slot = 13 AND item_entry = 28789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28802, item_name = 'Bloodmaw Magus-Blade'
WHERE phase = 1 AND class = 9 AND tab = 1 AND slot = 15 AND item_entry = 24557;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33334, item_name = 'Fetish of the Primal Gods'
WHERE phase = 1 AND class = 9 AND tab = 1 AND slot = 16 AND item_entry = 0;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33281, item_name = 'Brooch of Nature''s Mercy'
WHERE phase = 1 AND class = 9 AND tab = 2 AND slot = 1 AND item_entry = 30666;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33317, item_name = 'Robe of Departed Spirits'
WHERE phase = 1 AND class = 9 AND tab = 2 AND slot = 4 AND item_entry = 28964;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33584, item_name = 'Pantaloons of Arcane Annihilation'
WHERE phase = 1 AND class = 9 AND tab = 2 AND slot = 6 AND item_entry = 28966;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29922, item_name = 'Band of Al''ar'
WHERE phase = 1 AND class = 9 AND tab = 2 AND slot = 10 AND item_entry = 28793;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30626, item_name = 'Sextant of Unstable Currents'
WHERE phase = 1 AND class = 9 AND tab = 2 AND slot = 13 AND item_entry = 28789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28802, item_name = 'Bloodmaw Magus-Blade'
WHERE phase = 1 AND class = 9 AND tab = 2 AND slot = 15 AND item_entry = 24557;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33334, item_name = 'Fetish of the Primal Gods'
WHERE phase = 1 AND class = 9 AND tab = 2 AND slot = 16 AND item_entry = 0;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33972, item_name = 'Mask of Primal Power'
WHERE phase = 1 AND class = 11 AND tab = 0 AND slot = 0 AND item_entry = 29093;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33281, item_name = 'Brooch of Nature''s Mercy'
WHERE phase = 1 AND class = 11 AND tab = 0 AND slot = 1 AND item_entry = 28762;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33566, item_name = 'Blessed Elunite Coverings'
WHERE phase = 1 AND class = 11 AND tab = 0 AND slot = 4 AND item_entry = 29091;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33971, item_name = 'Elunite Imbued Leggings'
WHERE phase = 1 AND class = 11 AND tab = 0 AND slot = 6 AND item_entry = 29094;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33974, item_name = 'Grasp of the Moonkin'
WHERE phase = 1 AND class = 11 AND tab = 0 AND slot = 9 AND item_entry = 29092;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29922, item_name = 'Band of Al''ar'
WHERE phase = 1 AND class = 11 AND tab = 0 AND slot = 11 AND item_entry = 28753;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30619, item_name = 'Fel Reaver''s Piston'
WHERE phase = 1 AND class = 11 AND tab = 0 AND slot = 12 AND item_entry = 28789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33591, item_name = 'Shadowcaster''s Drape'
WHERE phase = 1 AND class = 11 AND tab = 0 AND slot = 14 AND item_entry = 28766;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34611, item_name = 'Cudgel of Consecration'
WHERE phase = 1 AND class = 11 AND tab = 0 AND slot = 15 AND item_entry = 24557;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30049, item_name = 'Fathomstone'
WHERE phase = 1 AND class = 11 AND tab = 0 AND slot = 16 AND item_entry = 0;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27518, item_name = 'Ivory Idol of the Moongoddess'
WHERE phase = 1 AND class = 11 AND tab = 0 AND slot = 17 AND item_entry = 30051;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33972, item_name = 'Mask of Primal Power'
WHERE phase = 1 AND class = 11 AND tab = 1 AND slot = 0 AND item_entry = 28732;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33579, item_name = 'Vestments of Hibernation'
WHERE phase = 1 AND class = 11 AND tab = 1 AND slot = 4 AND item_entry = 33329;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30042, item_name = 'Belt of Natural Power'
WHERE phase = 1 AND class = 11 AND tab = 1 AND slot = 5 AND item_entry = 33583;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33582, item_name = 'Footwraps of Wild Encroachment'
WHERE phase = 1 AND class = 11 AND tab = 1 AND slot = 7 AND item_entry = 30674;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33580, item_name = 'Band of the Swift Paw'
WHERE phase = 1 AND class = 11 AND tab = 1 AND slot = 8 AND item_entry = 30944;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29947, item_name = 'Gloves of the Searing Grip'
WHERE phase = 1 AND class = 11 AND tab = 1 AND slot = 9 AND item_entry = 30943;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33055, item_name = 'Band of Vile Aggression'
WHERE phase = 1 AND class = 11 AND tab = 1 AND slot = 10 AND item_entry = 29384;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33054, item_name = 'The Seal of Danzalar'
WHERE phase = 1 AND class = 11 AND tab = 1 AND slot = 11 AND item_entry = 29278;
UPDATE ai_playerbot_fixed_gear SET item_entry = 37128, item_name = 'Balebrew Charm'
WHERE phase = 1 AND class = 11 AND tab = 1 AND slot = 12 AND item_entry = 34473;
UPDATE ai_playerbot_fixed_gear SET item_entry = 37127, item_name = 'Brightbrew Charm'
WHERE phase = 1 AND class = 11 AND tab = 1 AND slot = 13 AND item_entry = 31858;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33593, item_name = 'Slikk''s Cloak of Placation'
WHERE phase = 1 AND class = 11 AND tab = 1 AND slot = 14 AND item_entry = 34810;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28800, item_name = 'Hammer of the Naaru'
WHERE phase = 1 AND class = 11 AND tab = 1 AND slot = 15 AND item_entry = 31186;
UPDATE ai_playerbot_fixed_gear SET item_entry = 23198, item_name = 'Idol of Brutality'
WHERE phase = 1 AND class = 11 AND tab = 1 AND slot = 17 AND item_entry = 30051;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33356, item_name = 'Helm of Natural Regeneration'
WHERE phase = 1 AND class = 11 AND tab = 2 AND slot = 0 AND item_entry = 29086;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33287, item_name = 'Gnarled Ironwood Pauldrons'
WHERE phase = 1 AND class = 11 AND tab = 2 AND slot = 2 AND item_entry = 29089;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33552, item_name = 'Pants of Splendid Recovery'
WHERE phase = 1 AND class = 11 AND tab = 2 AND slot = 6 AND item_entry = 29088;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30092, item_name = 'Orca-Hide Boots'
WHERE phase = 1 AND class = 11 AND tab = 2 AND slot = 7 AND item_entry = 30737;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30029, item_name = 'Bark-Gloves of Ancient Wisdom'
WHERE phase = 1 AND class = 11 AND tab = 2 AND slot = 9 AND item_entry = 29090;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29920, item_name = 'Phoenix-Ring of Rebirth'
WHERE phase = 1 AND class = 11 AND tab = 2 AND slot = 10 AND item_entry = 28763;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29307, item_name = 'Band of Eternity'
WHERE phase = 1 AND class = 11 AND tab = 2 AND slot = 11 AND item_entry = 30736;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30626, item_name = 'Sextant of Unstable Currents'
WHERE phase = 1 AND class = 11 AND tab = 2 AND slot = 12 AND item_entry = 29376;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30619, item_name = 'Fel Reaver''s Piston'
WHERE phase = 1 AND class = 11 AND tab = 2 AND slot = 13 AND item_entry = 38288;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28771, item_name = 'Light''s Justice'
WHERE phase = 1 AND class = 11 AND tab = 2 AND slot = 15 AND item_entry = 28782;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33325, item_name = 'Voodoo Shaker'
WHERE phase = 1 AND class = 11 AND tab = 2 AND slot = 16 AND item_entry = 0;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27886, item_name = 'Idol of the Emerald Queen'
WHERE phase = 1 AND class = 11 AND tab = 2 AND slot = 17 AND item_entry = 30051;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33972, item_name = 'Mask of Primal Power'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 0 AND item_entry = 28796;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30099, item_name = 'Frayed Tether of the Drowned'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 1 AND item_entry = 33296;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30042, item_name = 'Belt of Natural Power'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 5 AND item_entry = 28986;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33582, item_name = 'Footwraps of Wild Encroachment'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 7 AND item_entry = 28987;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32810, item_name = 'Veteran''s Dragonhide Bracers'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 8 AND item_entry = 33580;
UPDATE ai_playerbot_fixed_gear SET item_entry = 37128, item_name = 'Balebrew Charm'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 12 AND item_entry = 32658;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30629, item_name = 'Scarab of Displacement'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 13 AND item_entry = 34473;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33593, item_name = 'Slikk''s Cloak of Placation'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 14 AND item_entry = 34810;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27757, item_name = 'Greatstaff of the Leviathan'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 15 AND item_entry = 29359;
UPDATE ai_playerbot_fixed_gear SET item_entry = 23198, item_name = 'Idol of Brutality'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 17 AND item_entry = 30051;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32373, item_name = 'Helm of the Illidari Shatterer'
WHERE phase = 2 AND class = 1 AND tab = 0 AND slot = 0 AND item_entry = 30120;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32345, item_name = 'Dreadboots of the Legion'
WHERE phase = 2 AND class = 1 AND tab = 0 AND slot = 7 AND item_entry = 30081;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32608, item_name = 'Pillager''s Gauntlets'
WHERE phase = 2 AND class = 1 AND tab = 0 AND slot = 9 AND item_entry = 30119;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33496, item_name = 'Signet of Primal Wrath'
WHERE phase = 2 AND class = 1 AND tab = 0 AND slot = 10 AND item_entry = 29300;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32485, item_name = 'Ashtongue Talisman of Valor'
WHERE phase = 2 AND class = 1 AND tab = 0 AND slot = 12 AND item_entry = 33831;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32248, item_name = 'Halberd of Desolation'
WHERE phase = 2 AND class = 1 AND tab = 0 AND slot = 15 AND item_entry = 32332;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32373, item_name = 'Helm of the Illidari Shatterer'
WHERE phase = 2 AND class = 1 AND tab = 1 AND slot = 0 AND item_entry = 30120;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32345, item_name = 'Dreadboots of the Legion'
WHERE phase = 2 AND class = 1 AND tab = 1 AND slot = 7 AND item_entry = 30081;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32608, item_name = 'Pillager''s Gauntlets'
WHERE phase = 2 AND class = 1 AND tab = 1 AND slot = 9 AND item_entry = 30119;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33496, item_name = 'Signet of Primal Wrath'
WHERE phase = 2 AND class = 1 AND tab = 1 AND slot = 10 AND item_entry = 29300;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32485, item_name = 'Ashtongue Talisman of Valor'
WHERE phase = 2 AND class = 1 AND tab = 1 AND slot = 12 AND item_entry = 33831;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32248, item_name = 'Halberd of Desolation'
WHERE phase = 2 AND class = 1 AND tab = 1 AND slot = 15 AND item_entry = 32944;
UPDATE ai_playerbot_fixed_gear SET item_entry = 0, item_name = ''
WHERE phase = 2 AND class = 1 AND tab = 1 AND slot = 16 AND item_entry = 30103;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32373, item_name = 'Helm of the Illidari Shatterer'
WHERE phase = 2 AND class = 1 AND tab = 2 AND slot = 0 AND item_entry = 30115;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32591, item_name = 'Choker of Serrated Blades'
WHERE phase = 2 AND class = 1 AND tab = 2 AND slot = 1 AND item_entry = 30017;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32250, item_name = 'Pauldrons of Abyssal Fury'
WHERE phase = 2 AND class = 1 AND tab = 2 AND slot = 2 AND item_entry = 30117;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34939, item_name = 'Chestplate of Stoicism'
WHERE phase = 2 AND class = 1 AND tab = 2 AND slot = 4 AND item_entry = 30896;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34940, item_name = 'Sunguard Legplates'
WHERE phase = 2 AND class = 1 AND tab = 2 AND slot = 6 AND item_entry = 30116;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32280, item_name = 'Gauntlets of Enforcement'
WHERE phase = 2 AND class = 1 AND tab = 2 AND slot = 9 AND item_entry = 30114;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32266, item_name = 'Ring of Deceitful Intent'
WHERE phase = 2 AND class = 1 AND tab = 2 AND slot = 10 AND item_entry = 29279;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32501, item_name = 'Shadowmoon Insignia'
WHERE phase = 2 AND class = 1 AND tab = 2 AND slot = 13 AND item_entry = 34473;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32323, item_name = 'Shadowmoon Destroyer''s Drape'
WHERE phase = 2 AND class = 1 AND tab = 2 AND slot = 14 AND item_entry = 28660;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30874, item_name = 'The Unbreakable Will'
WHERE phase = 2 AND class = 1 AND tab = 2 AND slot = 15 AND item_entry = 32254;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32354, item_name = 'Crown of Empowered Fate'
WHERE phase = 2 AND class = 2 AND tab = 0 AND slot = 0 AND item_entry = 30048;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32370, item_name = 'Nadina''s Pendant of Purity'
WHERE phase = 2 AND class = 2 AND tab = 0 AND slot = 1 AND item_entry = 33281;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30878, item_name = 'Glimmering Steel Mantle'
WHERE phase = 2 AND class = 2 AND tab = 0 AND slot = 2 AND item_entry = 30138;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34921, item_name = 'Ecclesiastical Cuirass'
WHERE phase = 2 AND class = 2 AND tab = 0 AND slot = 4 AND item_entry = 30134;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34923, item_name = 'Waistguard of Reparation'
WHERE phase = 2 AND class = 2 AND tab = 0 AND slot = 5 AND item_entry = 29965;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34922, item_name = 'Greaves of Pacification'
WHERE phase = 2 AND class = 2 AND tab = 0 AND slot = 6 AND item_entry = 30137;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32608, item_name = 'Pillager''s Gauntlets'
WHERE phase = 2 AND class = 2 AND tab = 0 AND slot = 9 AND item_entry = 30135;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34890, item_name = 'Anveena''s Touch'
WHERE phase = 2 AND class = 2 AND tab = 0 AND slot = 10 AND item_entry = 29920;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32489, item_name = 'Ashtongue Talisman of Zeal'
WHERE phase = 2 AND class = 2 AND tab = 0 AND slot = 12 AND item_entry = 28727;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32337, item_name = 'Shroud of Forgiveness'
WHERE phase = 2 AND class = 2 AND tab = 0 AND slot = 14 AND item_entry = 29989;
UPDATE ai_playerbot_fixed_gear SET item_entry = 23201, item_name = 'Libram of Divinity'
WHERE phase = 2 AND class = 2 AND tab = 0 AND slot = 17 AND item_entry = 32368;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32354, item_name = 'Crown of Empowered Fate'
WHERE phase = 2 AND class = 2 AND tab = 1 AND slot = 0 AND item_entry = 30125;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32362, item_name = 'Pendant of Titans'
WHERE phase = 2 AND class = 2 AND tab = 1 AND slot = 1 AND item_entry = 30007;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32245, item_name = 'Tide-stomper''s Greaves'
WHERE phase = 2 AND class = 2 AND tab = 1 AND slot = 7 AND item_entry = 34947;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32280, item_name = 'Gauntlets of Enforcement'
WHERE phase = 2 AND class = 2 AND tab = 1 AND slot = 9 AND item_entry = 30124;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32261, item_name = 'Band of the Abyssal Lord'
WHERE phase = 2 AND class = 2 AND tab = 1 AND slot = 11 AND item_entry = 29279;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32501, item_name = 'Shadowmoon Insignia'
WHERE phase = 2 AND class = 2 AND tab = 1 AND slot = 12 AND item_entry = 34473;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32505, item_name = 'Madness of the Betrayer'
WHERE phase = 2 AND class = 2 AND tab = 1 AND slot = 13 AND item_entry = 37128;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32590, item_name = 'Nethervoid Cloak'
WHERE phase = 2 AND class = 2 AND tab = 1 AND slot = 14 AND item_entry = 28660;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34009, item_name = 'Hammer of Judgement'
WHERE phase = 2 AND class = 2 AND tab = 1 AND slot = 15 AND item_entry = 30874;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29388, item_name = 'Libram of Repentance'
WHERE phase = 2 AND class = 2 AND tab = 1 AND slot = 17 AND item_entry = 32368;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34943, item_name = 'Legplates of Unending Fury'
WHERE phase = 2 AND class = 2 AND tab = 2 AND slot = 6 AND item_entry = 30132;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32568, item_name = 'Swiftsteel Bracers'
WHERE phase = 2 AND class = 2 AND tab = 2 AND slot = 8 AND item_entry = 30057;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32608, item_name = 'Pillager''s Gauntlets'
WHERE phase = 2 AND class = 2 AND tab = 2 AND slot = 9 AND item_entry = 30130;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34887, item_name = 'Angelista''s Revenge'
WHERE phase = 2 AND class = 2 AND tab = 2 AND slot = 10 AND item_entry = 29997;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32489, item_name = 'Ashtongue Talisman of Zeal'
WHERE phase = 2 AND class = 2 AND tab = 2 AND slot = 12 AND item_entry = 33831;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32248, item_name = 'Halberd of Desolation'
WHERE phase = 2 AND class = 2 AND tab = 2 AND slot = 15 AND item_entry = 32332;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27484, item_name = 'Libram of Avengement'
WHERE phase = 2 AND class = 2 AND tab = 2 AND slot = 17 AND item_entry = 32368;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32376, item_name = 'Forest Prowler''s Helm'
WHERE phase = 2 AND class = 3 AND tab = 0 AND slot = 0 AND item_entry = 30141;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30143, item_name = 'Rift Stalker Mantle'
WHERE phase = 2 AND class = 3 AND tab = 0 AND slot = 2 AND item_entry = 32264;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32334, item_name = 'Vest of Mounting Assault'
WHERE phase = 2 AND class = 3 AND tab = 0 AND slot = 4 AND item_entry = 30139;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30900, item_name = 'Bow-stitched Leggings'
WHERE phase = 2 AND class = 3 AND tab = 0 AND slot = 6 AND item_entry = 30142;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33496, item_name = 'Signet of Primal Wrath'
WHERE phase = 2 AND class = 3 AND tab = 0 AND slot = 10 AND item_entry = 29300;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32248, item_name = 'Halberd of Desolation'
WHERE phase = 2 AND class = 3 AND tab = 0 AND slot = 15 AND item_entry = 33478;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30105, item_name = 'Serpent Spine Longbow'
WHERE phase = 2 AND class = 3 AND tab = 0 AND slot = 17 AND item_entry = 33491;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32376, item_name = 'Forest Prowler''s Helm'
WHERE phase = 2 AND class = 3 AND tab = 1 AND slot = 0 AND item_entry = 30141;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32334, item_name = 'Vest of Mounting Assault'
WHERE phase = 2 AND class = 3 AND tab = 1 AND slot = 4 AND item_entry = 30139;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30900, item_name = 'Bow-stitched Leggings'
WHERE phase = 2 AND class = 3 AND tab = 1 AND slot = 6 AND item_entry = 30142;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32234, item_name = 'Fists of Mukoa'
WHERE phase = 2 AND class = 3 AND tab = 1 AND slot = 9 AND item_entry = 30140;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32266, item_name = 'Ring of Deceitful Intent'
WHERE phase = 2 AND class = 3 AND tab = 1 AND slot = 10 AND item_entry = 29300;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32248, item_name = 'Halberd of Desolation'
WHERE phase = 2 AND class = 3 AND tab = 1 AND slot = 15 AND item_entry = 33478;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30105, item_name = 'Serpent Spine Longbow'
WHERE phase = 2 AND class = 3 AND tab = 1 AND slot = 17 AND item_entry = 33491;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32376, item_name = 'Forest Prowler''s Helm'
WHERE phase = 2 AND class = 3 AND tab = 2 AND slot = 0 AND item_entry = 30141;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32334, item_name = 'Vest of Mounting Assault'
WHERE phase = 2 AND class = 3 AND tab = 2 AND slot = 4 AND item_entry = 30139;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30900, item_name = 'Bow-stitched Leggings'
WHERE phase = 2 AND class = 3 AND tab = 2 AND slot = 6 AND item_entry = 30142;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32234, item_name = 'Fists of Mukoa'
WHERE phase = 2 AND class = 3 AND tab = 2 AND slot = 9 AND item_entry = 30140;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32266, item_name = 'Ring of Deceitful Intent'
WHERE phase = 2 AND class = 3 AND tab = 2 AND slot = 10 AND item_entry = 29300;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32248, item_name = 'Halberd of Desolation'
WHERE phase = 2 AND class = 3 AND tab = 2 AND slot = 15 AND item_entry = 33478;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30105, item_name = 'Serpent Spine Longbow'
WHERE phase = 2 AND class = 3 AND tab = 2 AND slot = 17 AND item_entry = 33491;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30149, item_name = 'Deathmantle Shoulderpads'
WHERE phase = 2 AND class = 4 AND tab = 0 AND slot = 2 AND item_entry = 32377;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34927, item_name = 'Tunic of the Dark Hour'
WHERE phase = 2 AND class = 4 AND tab = 0 AND slot = 4 AND item_entry = 30144;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34887, item_name = 'Angelista''s Revenge'
WHERE phase = 2 AND class = 4 AND tab = 0 AND slot = 11 AND item_entry = 29300;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30105, item_name = 'Serpent Spine Longbow'
WHERE phase = 2 AND class = 4 AND tab = 0 AND slot = 17 AND item_entry = 33491;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30149, item_name = 'Deathmantle Shoulderpads'
WHERE phase = 2 AND class = 4 AND tab = 1 AND slot = 2 AND item_entry = 32377;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34927, item_name = 'Tunic of the Dark Hour'
WHERE phase = 2 AND class = 4 AND tab = 1 AND slot = 4 AND item_entry = 30144;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34887, item_name = 'Angelista''s Revenge'
WHERE phase = 2 AND class = 4 AND tab = 1 AND slot = 11 AND item_entry = 29300;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30881, item_name = 'Blade of Infamy'
WHERE phase = 2 AND class = 4 AND tab = 1 AND slot = 16 AND item_entry = 32943;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30105, item_name = 'Serpent Spine Longbow'
WHERE phase = 2 AND class = 4 AND tab = 1 AND slot = 17 AND item_entry = 33491;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30146, item_name = 'Deathmantle Helm'
WHERE phase = 2 AND class = 4 AND tab = 2 AND slot = 0 AND item_entry = 28732;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30149, item_name = 'Deathmantle Shoulderpads'
WHERE phase = 2 AND class = 4 AND tab = 2 AND slot = 2 AND item_entry = 32377;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30148, item_name = 'Deathmantle Legguards'
WHERE phase = 2 AND class = 4 AND tab = 2 AND slot = 6 AND item_entry = 29995;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30145, item_name = 'Deathmantle Handguards'
WHERE phase = 2 AND class = 4 AND tab = 2 AND slot = 9 AND item_entry = 32347;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32266, item_name = 'Ring of Deceitful Intent'
WHERE phase = 2 AND class = 4 AND tab = 2 AND slot = 10 AND item_entry = 29300;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32323, item_name = 'Shadowmoon Destroyer''s Drape'
WHERE phase = 2 AND class = 4 AND tab = 2 AND slot = 14 AND item_entry = 29994;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30881, item_name = 'Blade of Infamy'
WHERE phase = 2 AND class = 4 AND tab = 2 AND slot = 16 AND item_entry = 32943;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30105, item_name = 'Serpent Spine Longbow'
WHERE phase = 2 AND class = 4 AND tab = 2 AND slot = 17 AND item_entry = 33491;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32329, item_name = 'Cowl of Benevolence'
WHERE phase = 2 AND class = 5 AND tab = 0 AND slot = 0 AND item_entry = 29990;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32370, item_name = 'Nadina''s Pendant of Purity'
WHERE phase = 2 AND class = 5 AND tab = 0 AND slot = 1 AND item_entry = 33281;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32273, item_name = 'Amice of Brilliant Light'
WHERE phase = 2 AND class = 5 AND tab = 0 AND slot = 2 AND item_entry = 30154;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34925, item_name = 'Adorned Supernal Legwraps'
WHERE phase = 2 AND class = 5 AND tab = 0 AND slot = 6 AND item_entry = 33585;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32353, item_name = 'Gloves of Unfailing Faith'
WHERE phase = 2 AND class = 5 AND tab = 0 AND slot = 9 AND item_entry = 30151;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32238, item_name = 'Ring of Calming Waves'
WHERE phase = 2 AND class = 5 AND tab = 0 AND slot = 11 AND item_entry = 30110;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32337, item_name = 'Shroud of Forgiveness'
WHERE phase = 2 AND class = 5 AND tab = 0 AND slot = 14 AND item_entry = 29989;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32370, item_name = 'Nadina''s Pendant of Purity'
WHERE phase = 2 AND class = 5 AND tab = 1 AND slot = 1 AND item_entry = 33281;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34924, item_name = 'Gown of Spiritual Wonder'
WHERE phase = 2 AND class = 5 AND tab = 1 AND slot = 4 AND item_entry = 30150;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30153, item_name = 'Breeches of the Avatar'
WHERE phase = 2 AND class = 5 AND tab = 1 AND slot = 6 AND item_entry = 33585;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32238, item_name = 'Ring of Calming Waves'
WHERE phase = 2 AND class = 5 AND tab = 1 AND slot = 11 AND item_entry = 30110;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32337, item_name = 'Shroud of Forgiveness'
WHERE phase = 2 AND class = 5 AND tab = 1 AND slot = 14 AND item_entry = 29989;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32329, item_name = 'Cowl of Benevolence'
WHERE phase = 2 AND class = 5 AND tab = 2 AND slot = 0 AND item_entry = 33453;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30894, item_name = 'Blue Suede Shoes'
WHERE phase = 2 AND class = 5 AND tab = 2 AND slot = 7 AND item_entry = 30050;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32270, item_name = 'Focused Mana Bindings'
WHERE phase = 2 AND class = 5 AND tab = 2 AND slot = 8 AND item_entry = 32586;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34049, item_name = 'Battlemaster''s Audacity'
WHERE phase = 2 AND class = 5 AND tab = 2 AND slot = 13 AND item_entry = 28789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32343, item_name = 'Wand of Prismatic Focus'
WHERE phase = 2 AND class = 5 AND tab = 2 AND slot = 17 AND item_entry = 29982;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32241, item_name = 'Helm of Soothing Currents'
WHERE phase = 2 AND class = 7 AND tab = 0 AND slot = 0 AND item_entry = 30171;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32589, item_name = 'Hellfire-Encased Pendant'
WHERE phase = 2 AND class = 7 AND tab = 0 AND slot = 1 AND item_entry = 32349;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32517, item_name = 'The Wavemender''s Mantle'
WHERE phase = 2 AND class = 7 AND tab = 0 AND slot = 2 AND item_entry = 30173;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34934, item_name = 'Rushing Storm Kilt'
WHERE phase = 2 AND class = 7 AND tab = 0 AND slot = 6 AND item_entry = 30172;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32275, item_name = 'Spiritwalker Gauntlets'
WHERE phase = 2 AND class = 7 AND tab = 0 AND slot = 9 AND item_entry = 30170;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33497, item_name = 'Mana Attuned Band'
WHERE phase = 2 AND class = 7 AND tab = 0 AND slot = 10 AND item_entry = 35282;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34049, item_name = 'Battlemaster''s Audacity'
WHERE phase = 2 AND class = 7 AND tab = 0 AND slot = 13 AND item_entry = 28789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32590, item_name = 'Nethervoid Cloak'
WHERE phase = 2 AND class = 7 AND tab = 0 AND slot = 14 AND item_entry = 32331;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32255, item_name = 'Felstone Bulwark'
WHERE phase = 2 AND class = 7 AND tab = 0 AND slot = 16 AND item_entry = 29268;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28248, item_name = 'Totem of the Void'
WHERE phase = 2 AND class = 7 AND tab = 0 AND slot = 17 AND item_entry = 32330;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32376, item_name = 'Forest Prowler''s Helm'
WHERE phase = 2 AND class = 7 AND tab = 1 AND slot = 0 AND item_entry = 30190;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32264, item_name = 'Shoulders of the Hidden Predator'
WHERE phase = 2 AND class = 7 AND tab = 1 AND slot = 2 AND item_entry = 30194;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32346, item_name = 'Boneweave Girdle'
WHERE phase = 2 AND class = 7 AND tab = 1 AND slot = 5 AND item_entry = 30919;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34914, item_name = 'Leggings of the Pursuit'
WHERE phase = 2 AND class = 7 AND tab = 1 AND slot = 6 AND item_entry = 30192;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32234, item_name = 'Fists of Mukoa'
WHERE phase = 2 AND class = 7 AND tab = 1 AND slot = 9 AND item_entry = 30189;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32266, item_name = 'Ring of Deceitful Intent'
WHERE phase = 2 AND class = 7 AND tab = 1 AND slot = 11 AND item_entry = 29300;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30103, item_name = 'Fang of Vashj'
WHERE phase = 2 AND class = 7 AND tab = 1 AND slot = 15 AND item_entry = 32944;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27815, item_name = 'Totem of the Astral Winds'
WHERE phase = 2 AND class = 7 AND tab = 1 AND slot = 17 AND item_entry = 32330;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32370, item_name = 'Nadina''s Pendant of Purity'
WHERE phase = 2 AND class = 7 AND tab = 2 AND slot = 1 AND item_entry = 33281;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32517, item_name = 'The Wavemender''s Mantle'
WHERE phase = 2 AND class = 7 AND tab = 2 AND slot = 2 AND item_entry = 33464;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30887, item_name = 'Golden Links of Restoration'
WHERE phase = 2 AND class = 7 AND tab = 2 AND slot = 4 AND item_entry = 33469;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34012, item_name = 'Shroud of the Final Stand'
WHERE phase = 2 AND class = 7 AND tab = 2 AND slot = 14 AND item_entry = 33592;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30108, item_name = 'Lightfathom Scepter'
WHERE phase = 2 AND class = 7 AND tab = 2 AND slot = 15 AND item_entry = 33468;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32255, item_name = 'Felstone Bulwark'
WHERE phase = 2 AND class = 7 AND tab = 2 AND slot = 16 AND item_entry = 29458;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28523, item_name = 'Totem of Healing Rains'
WHERE phase = 2 AND class = 7 AND tab = 2 AND slot = 17 AND item_entry = 32330;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32256, item_name = 'Waistwrap of Infinity'
WHERE phase = 2 AND class = 8 AND tab = 0 AND slot = 5 AND item_entry = 30020;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30916, item_name = 'Leggings of Channeled Elements'
WHERE phase = 2 AND class = 8 AND tab = 0 AND slot = 6 AND item_entry = 30207;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30870, item_name = 'Cuffs of Devastation'
WHERE phase = 2 AND class = 8 AND tab = 0 AND slot = 8 AND item_entry = 32270;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34938, item_name = 'Enslaved Doomguard Soulgrips'
WHERE phase = 2 AND class = 8 AND tab = 0 AND slot = 9 AND item_entry = 30205;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35282, item_name = 'Sin''dorei Band of Dominance'
WHERE phase = 2 AND class = 8 AND tab = 0 AND slot = 11 AND item_entry = 32779;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34579, item_name = 'Battlemaster''s Audacity'
WHERE phase = 2 AND class = 8 AND tab = 0 AND slot = 12 AND item_entry = 28789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32590, item_name = 'Nethervoid Cloak'
WHERE phase = 2 AND class = 8 AND tab = 0 AND slot = 14 AND item_entry = 32331;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32363, item_name = 'Naaru-Blessed Life Rod'
WHERE phase = 2 AND class = 8 AND tab = 0 AND slot = 17 AND item_entry = 28783;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32329, item_name = 'Cowl of Benevolence'
WHERE phase = 2 AND class = 8 AND tab = 1 AND slot = 0 AND item_entry = 33453;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32349, item_name = 'Translucent Spellthread Necklace'
WHERE phase = 2 AND class = 8 AND tab = 1 AND slot = 1 AND item_entry = 32589;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32256, item_name = 'Waistwrap of Infinity'
WHERE phase = 2 AND class = 8 AND tab = 1 AND slot = 5 AND item_entry = 30038;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33497, item_name = 'Mana Attuned Band'
WHERE phase = 2 AND class = 8 AND tab = 1 AND slot = 10 AND item_entry = 32779;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34049, item_name = 'Battlemaster''s Audacity'
WHERE phase = 2 AND class = 8 AND tab = 1 AND slot = 13 AND item_entry = 28789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32590, item_name = 'Nethervoid Cloak'
WHERE phase = 2 AND class = 8 AND tab = 1 AND slot = 14 AND item_entry = 32331;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32343, item_name = 'Wand of Prismatic Focus'
WHERE phase = 2 AND class = 8 AND tab = 1 AND slot = 17 AND item_entry = 29982;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32329, item_name = 'Cowl of Benevolence'
WHERE phase = 2 AND class = 8 AND tab = 2 AND slot = 0 AND item_entry = 33453;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32349, item_name = 'Translucent Spellthread Necklace'
WHERE phase = 2 AND class = 8 AND tab = 2 AND slot = 1 AND item_entry = 32589;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32256, item_name = 'Waistwrap of Infinity'
WHERE phase = 2 AND class = 8 AND tab = 2 AND slot = 5 AND item_entry = 30038;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33497, item_name = 'Mana Attuned Band'
WHERE phase = 2 AND class = 8 AND tab = 2 AND slot = 11 AND item_entry = 32779;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34579, item_name = 'Battlemaster''s Audacity'
WHERE phase = 2 AND class = 8 AND tab = 2 AND slot = 13 AND item_entry = 28789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32590, item_name = 'Nethervoid Cloak'
WHERE phase = 2 AND class = 8 AND tab = 2 AND slot = 14 AND item_entry = 32331;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32343, item_name = 'Wand of Prismatic Focus'
WHERE phase = 2 AND class = 8 AND tab = 2 AND slot = 17 AND item_entry = 29982;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32329, item_name = 'Cowl of Benevolence'
WHERE phase = 2 AND class = 9 AND tab = 0 AND slot = 0 AND item_entry = 33453;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34936, item_name = 'Tormented Demonsoul Robes'
WHERE phase = 2 AND class = 9 AND tab = 0 AND slot = 4 AND item_entry = 30107;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30916, item_name = 'Leggings of Channeled Elements'
WHERE phase = 2 AND class = 9 AND tab = 0 AND slot = 6 AND item_entry = 33584;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30894, item_name = 'Blue Suede Shoes'
WHERE phase = 2 AND class = 9 AND tab = 0 AND slot = 7 AND item_entry = 33357;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34049, item_name = 'Battlemaster''s Audacity'
WHERE phase = 2 AND class = 9 AND tab = 0 AND slot = 13 AND item_entry = 28789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32343, item_name = 'Wand of Prismatic Focus'
WHERE phase = 2 AND class = 9 AND tab = 0 AND slot = 17 AND item_entry = 29982;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32329, item_name = 'Cowl of Benevolence'
WHERE phase = 2 AND class = 9 AND tab = 1 AND slot = 0 AND item_entry = 33453;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34936, item_name = 'Tormented Demonsoul Robes'
WHERE phase = 2 AND class = 9 AND tab = 1 AND slot = 4 AND item_entry = 30107;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30916, item_name = 'Leggings of Channeled Elements'
WHERE phase = 2 AND class = 9 AND tab = 1 AND slot = 6 AND item_entry = 33584;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30894, item_name = 'Blue Suede Shoes'
WHERE phase = 2 AND class = 9 AND tab = 1 AND slot = 7 AND item_entry = 33357;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34049, item_name = 'Battlemaster''s Audacity'
WHERE phase = 2 AND class = 9 AND tab = 1 AND slot = 13 AND item_entry = 28789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32343, item_name = 'Wand of Prismatic Focus'
WHERE phase = 2 AND class = 9 AND tab = 1 AND slot = 17 AND item_entry = 29982;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32329, item_name = 'Cowl of Benevolence'
WHERE phase = 2 AND class = 9 AND tab = 2 AND slot = 0 AND item_entry = 33453;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34936, item_name = 'Tormented Demonsoul Robes'
WHERE phase = 2 AND class = 9 AND tab = 2 AND slot = 4 AND item_entry = 30107;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30916, item_name = 'Leggings of Channeled Elements'
WHERE phase = 2 AND class = 9 AND tab = 2 AND slot = 6 AND item_entry = 33584;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30894, item_name = 'Blue Suede Shoes'
WHERE phase = 2 AND class = 9 AND tab = 2 AND slot = 7 AND item_entry = 33357;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34049, item_name = 'Battlemaster''s Audacity'
WHERE phase = 2 AND class = 9 AND tab = 2 AND slot = 13 AND item_entry = 28789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32343, item_name = 'Wand of Prismatic Focus'
WHERE phase = 2 AND class = 9 AND tab = 2 AND slot = 17 AND item_entry = 29982;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30235, item_name = 'Nordrassil Wrath-Mantle'
WHERE phase = 2 AND class = 11 AND tab = 0 AND slot = 2 AND item_entry = 33973;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34905, item_name = 'Crystalwind Leggings'
WHERE phase = 2 AND class = 11 AND tab = 0 AND slot = 6 AND item_entry = 30234;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34579, item_name = 'Battlemaster''s Audacity'
WHERE phase = 2 AND class = 11 AND tab = 0 AND slot = 13 AND item_entry = 28789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32590, item_name = 'Nethervoid Cloak'
WHERE phase = 2 AND class = 11 AND tab = 0 AND slot = 14 AND item_entry = 32331;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29988, item_name = 'The Nexus Key'
WHERE phase = 2 AND class = 11 AND tab = 0 AND slot = 15 AND item_entry = 32055;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27518, item_name = 'Ivory Idol of the Moongoddess'
WHERE phase = 2 AND class = 11 AND tab = 0 AND slot = 17 AND item_entry = 32257;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32240, item_name = 'Guise of the Tidal Lurker'
WHERE phase = 2 AND class = 11 AND tab = 1 AND slot = 0 AND item_entry = 33479;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30917, item_name = 'Razorfury Mantle'
WHERE phase = 2 AND class = 11 AND tab = 1 AND slot = 2 AND item_entry = 33300;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34906, item_name = 'Embrace of Everlasting Prowess'
WHERE phase = 2 AND class = 11 AND tab = 1 AND slot = 4 AND item_entry = 34927;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34929, item_name = 'Belt of the Silent Path'
WHERE phase = 2 AND class = 11 AND tab = 1 AND slot = 5 AND item_entry = 33583;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34910, item_name = 'Tameless Breeches'
WHERE phase = 2 AND class = 11 AND tab = 1 AND slot = 6 AND item_entry = 30898;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32593, item_name = 'Treads of the Den Mother'
WHERE phase = 2 AND class = 11 AND tab = 1 AND slot = 7 AND item_entry = 30674;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33881, item_name = 'Vindicator''s Dragonhide Bracers'
WHERE phase = 2 AND class = 11 AND tab = 1 AND slot = 8 AND item_entry = 30944;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34911, item_name = 'Handwraps of the Aggressor'
WHERE phase = 2 AND class = 11 AND tab = 1 AND slot = 9 AND item_entry = 30943;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32266, item_name = 'Ring of Deceitful Intent'
WHERE phase = 2 AND class = 11 AND tab = 1 AND slot = 10 AND item_entry = 29279;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32501, item_name = 'Shadowmoon Insignia'
WHERE phase = 2 AND class = 11 AND tab = 1 AND slot = 12 AND item_entry = 37128;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32505, item_name = 'Madness of the Betrayer'
WHERE phase = 2 AND class = 11 AND tab = 1 AND slot = 13 AND item_entry = 34473;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34010, item_name = 'Pepe''s Shroud of Pacification'
WHERE phase = 2 AND class = 11 AND tab = 1 AND slot = 14 AND item_entry = 34810;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30883, item_name = 'Pillar of Ferocity'
WHERE phase = 2 AND class = 11 AND tab = 1 AND slot = 15 AND item_entry = 32014;
UPDATE ai_playerbot_fixed_gear SET item_entry = 23198, item_name = 'Idol of Brutality'
WHERE phase = 2 AND class = 11 AND tab = 1 AND slot = 17 AND item_entry = 32257;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32240, item_name = 'Guise of the Tidal Lurker'
WHERE phase = 2 AND class = 11 AND tab = 2 AND slot = 0 AND item_entry = 30219;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32370, item_name = 'Nadina''s Pendant of Purity'
WHERE phase = 2 AND class = 11 AND tab = 2 AND slot = 1 AND item_entry = 33281;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32518, item_name = 'Veil of Turning Leaves'
WHERE phase = 2 AND class = 11 AND tab = 2 AND slot = 2 AND item_entry = 30111;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30899, item_name = 'Don Rodrigo''s Poncho'
WHERE phase = 2 AND class = 11 AND tab = 2 AND slot = 4 AND item_entry = 30216;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34901, item_name = 'Grovewalker''s Leggings'
WHERE phase = 2 AND class = 11 AND tab = 2 AND slot = 6 AND item_entry = 30220;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34902, item_name = 'Oakleaf-Spun Handguards'
WHERE phase = 2 AND class = 11 AND tab = 2 AND slot = 9 AND item_entry = 30217;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34890, item_name = 'Anveena''s Touch'
WHERE phase = 2 AND class = 11 AND tab = 2 AND slot = 10 AND item_entry = 30110;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27886, item_name = 'Idol of the Emerald Queen'
WHERE phase = 2 AND class = 11 AND tab = 2 AND slot = 17 AND item_entry = 32257;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32240, item_name = 'Guise of the Tidal Lurker'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 0 AND item_entry = 33479;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35292, item_name = 'Sin''dorei Pendant of Triumph'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 1 AND item_entry = 32362;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34910, item_name = 'Tameless Breeches'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 6 AND item_entry = 30229;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32593, item_name = 'Treads of the Den Mother'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 7 AND item_entry = 32790;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33881, item_name = 'Vindicator''s Dragonhide Bracers'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 8 AND item_entry = 33893;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34911, item_name = 'Handwraps of the Aggressor'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 9 AND item_entry = 30223;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32501, item_name = 'Shadowmoon Insignia'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 12 AND item_entry = 34473;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34010, item_name = 'Pepe''s Shroud of Pacification'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 14 AND item_entry = 33593;
UPDATE ai_playerbot_fixed_gear SET item_entry = 23198, item_name = 'Idol of Brutality'
WHERE phase = 2 AND class = 11 AND tab = 3 AND slot = 17 AND item_entry = 32257;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32521, item_name = 'Faceplate of the Impenetrable'
WHERE phase = 3 AND class = 1 AND tab = 0 AND slot = 0 AND item_entry = 30972;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33732, item_name = 'Vengeful Gladiator''s Plate Shoulders'
WHERE phase = 3 AND class = 1 AND tab = 0 AND slot = 2 AND item_entry = 30866;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30904, item_name = 'Savior''s Grasp'
WHERE phase = 3 AND class = 1 AND tab = 0 AND slot = 4 AND item_entry = 32365;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35178, item_name = 'Guardian''s Scaled Bracers'
WHERE phase = 3 AND class = 1 AND tab = 0 AND slot = 8 AND item_entry = 34441;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33729, item_name = 'Vengeful Gladiator''s Plate Gauntlets'
WHERE phase = 3 AND class = 1 AND tab = 0 AND slot = 9 AND item_entry = 32608;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35131, item_name = 'Guardian''s Band of Triumph'
WHERE phase = 3 AND class = 1 AND tab = 0 AND slot = 10 AND item_entry = 32526;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34428, item_name = 'Steely Naaru Sliver'
WHERE phase = 3 AND class = 1 AND tab = 0 AND slot = 12 AND item_entry = 32505;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34427, item_name = 'Blackened Naaru Sliver'
WHERE phase = 3 AND class = 1 AND tab = 0 AND slot = 13 AND item_entry = 33831;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34190, item_name = 'Crimson Paragon''s Cover'
WHERE phase = 3 AND class = 1 AND tab = 0 AND slot = 14 AND item_entry = 32323;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34183, item_name = 'Shivering Felspine'
WHERE phase = 3 AND class = 1 AND tab = 0 AND slot = 15 AND item_entry = 34891;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34349, item_name = 'Blade of Life''s Inevitability'
WHERE phase = 3 AND class = 1 AND tab = 0 AND slot = 17 AND item_entry = 34892;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32521, item_name = 'Faceplate of the Impenetrable'
WHERE phase = 3 AND class = 1 AND tab = 1 AND slot = 0 AND item_entry = 30972;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33732, item_name = 'Vengeful Gladiator''s Plate Shoulders'
WHERE phase = 3 AND class = 1 AND tab = 1 AND slot = 2 AND item_entry = 30979;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30904, item_name = 'Savior''s Grasp'
WHERE phase = 3 AND class = 1 AND tab = 1 AND slot = 4 AND item_entry = 32365;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35178, item_name = 'Guardian''s Scaled Bracers'
WHERE phase = 3 AND class = 1 AND tab = 1 AND slot = 8 AND item_entry = 32568;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33729, item_name = 'Vengeful Gladiator''s Plate Gauntlets'
WHERE phase = 3 AND class = 1 AND tab = 1 AND slot = 9 AND item_entry = 32608;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35131, item_name = 'Guardian''s Band of Triumph'
WHERE phase = 3 AND class = 1 AND tab = 1 AND slot = 10 AND item_entry = 32526;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34428, item_name = 'Steely Naaru Sliver'
WHERE phase = 3 AND class = 1 AND tab = 1 AND slot = 12 AND item_entry = 32505;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34427, item_name = 'Blackened Naaru Sliver'
WHERE phase = 3 AND class = 1 AND tab = 1 AND slot = 13 AND item_entry = 33831;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34190, item_name = 'Crimson Paragon''s Cover'
WHERE phase = 3 AND class = 1 AND tab = 1 AND slot = 14 AND item_entry = 32323;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34183, item_name = 'Shivering Felspine'
WHERE phase = 3 AND class = 1 AND tab = 1 AND slot = 15 AND item_entry = 34165;
UPDATE ai_playerbot_fixed_gear SET item_entry = 0, item_name = ''
WHERE phase = 3 AND class = 1 AND tab = 1 AND slot = 16 AND item_entry = 34165;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34349, item_name = 'Blade of Life''s Inevitability'
WHERE phase = 3 AND class = 1 AND tab = 1 AND slot = 17 AND item_entry = 34892;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34177, item_name = 'Clutch of Demise'
WHERE phase = 3 AND class = 1 AND tab = 2 AND slot = 1 AND item_entry = 34178;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30980, item_name = 'Onslaught Shoulderguards'
WHERE phase = 3 AND class = 1 AND tab = 2 AND slot = 2 AND item_entry = 32250;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30904, item_name = 'Savior''s Grasp'
WHERE phase = 3 AND class = 1 AND tab = 2 AND slot = 4 AND item_entry = 30976;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30903, item_name = 'Legguards of Endless Rage'
WHERE phase = 3 AND class = 1 AND tab = 2 AND slot = 6 AND item_entry = 30977;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35176, item_name = 'Guardian''s Plate Bracers'
WHERE phase = 3 AND class = 1 AND tab = 2 AND slot = 8 AND item_entry = 34442;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30970, item_name = 'Onslaught Handguards'
WHERE phase = 3 AND class = 1 AND tab = 2 AND slot = 9 AND item_entry = 30969;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34189, item_name = 'Band of Ruinous Delight'
WHERE phase = 3 AND class = 1 AND tab = 2 AND slot = 10 AND item_entry = 29279;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34213, item_name = 'Ring of Hardened Resolve'
WHERE phase = 3 AND class = 1 AND tab = 2 AND slot = 11 AND item_entry = 34888;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34428, item_name = 'Steely Naaru Sliver'
WHERE phase = 3 AND class = 1 AND tab = 2 AND slot = 13 AND item_entry = 34473;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34190, item_name = 'Crimson Paragon''s Cover'
WHERE phase = 3 AND class = 1 AND tab = 2 AND slot = 14 AND item_entry = 28660;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35101, item_name = 'Brutal Gladiator''s Slicer'
WHERE phase = 3 AND class = 1 AND tab = 2 AND slot = 15 AND item_entry = 32254;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34231, item_name = 'Aegis of Angelic Fortune'
WHERE phase = 3 AND class = 1 AND tab = 2 AND slot = 16 AND item_entry = 32375;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35108, item_name = 'Brutal Gladiator''s War Edge'
WHERE phase = 3 AND class = 1 AND tab = 2 AND slot = 17 AND item_entry = 34196;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32521, item_name = 'Faceplate of the Impenetrable'
WHERE phase = 3 AND class = 2 AND tab = 0 AND slot = 0 AND item_entry = 30048;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35133, item_name = 'Guardian''s Pendant of Dominance'
WHERE phase = 3 AND class = 2 AND tab = 0 AND slot = 1 AND item_entry = 33281;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30996, item_name = 'Lightbringer Pauldrons'
WHERE phase = 3 AND class = 2 AND tab = 0 AND slot = 2 AND item_entry = 30084;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30903, item_name = 'Legguards of Endless Rage'
WHERE phase = 3 AND class = 2 AND tab = 0 AND slot = 6 AND item_entry = 30994;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35175, item_name = 'Guardian''s Ornamented Bracers'
WHERE phase = 3 AND class = 2 AND tab = 0 AND slot = 8 AND item_entry = 32571;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35733, item_name = 'Ring of Harmonic Beauty'
WHERE phase = 3 AND class = 2 AND tab = 0 AND slot = 11 AND item_entry = 32238;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34429, item_name = 'Shifting Naaru Sliver'
WHERE phase = 3 AND class = 2 AND tab = 0 AND slot = 13 AND item_entry = 28727;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34205, item_name = 'Shroud of Redeemed Souls'
WHERE phase = 3 AND class = 2 AND tab = 0 AND slot = 14 AND item_entry = 29989;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34231, item_name = 'Aegis of Angelic Fortune'
WHERE phase = 3 AND class = 2 AND tab = 0 AND slot = 16 AND item_entry = 30882;
UPDATE ai_playerbot_fixed_gear SET item_entry = 23201, item_name = 'Libram of Divinity'
WHERE phase = 3 AND class = 2 AND tab = 0 AND slot = 17 AND item_entry = 33950;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30998, item_name = 'Lightbringer Shoulderguards'
WHERE phase = 3 AND class = 2 AND tab = 1 AND slot = 2 AND item_entry = 33699;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30904, item_name = 'Savior''s Grasp'
WHERE phase = 3 AND class = 2 AND tab = 1 AND slot = 4 AND item_entry = 34945;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30903, item_name = 'Legguards of Endless Rage'
WHERE phase = 3 AND class = 2 AND tab = 1 AND slot = 6 AND item_entry = 33698;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35170, item_name = 'Guardian''s Lamellar Bracers'
WHERE phase = 3 AND class = 2 AND tab = 1 AND slot = 8 AND item_entry = 34433;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34213, item_name = 'Ring of Hardened Resolve'
WHERE phase = 3 AND class = 2 AND tab = 1 AND slot = 10 AND item_entry = 34888;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35129, item_name = 'Guardian''s Band of Dominance'
WHERE phase = 3 AND class = 2 AND tab = 1 AND slot = 11 AND item_entry = 29279;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34428, item_name = 'Steely Naaru Sliver'
WHERE phase = 3 AND class = 2 AND tab = 1 AND slot = 12 AND item_entry = 34473;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34430, item_name = 'Glimmering Naaru Sliver'
WHERE phase = 3 AND class = 2 AND tab = 1 AND slot = 13 AND item_entry = 32483;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34190, item_name = 'Crimson Paragon''s Cover'
WHERE phase = 3 AND class = 2 AND tab = 1 AND slot = 14 AND item_entry = 28660;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35014, item_name = 'Brutal Gladiator''s Gavel'
WHERE phase = 3 AND class = 2 AND tab = 1 AND slot = 15 AND item_entry = 30910;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34231, item_name = 'Aegis of Angelic Fortune'
WHERE phase = 3 AND class = 2 AND tab = 1 AND slot = 16 AND item_entry = 32375;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29388, item_name = 'Libram of Repentance'
WHERE phase = 3 AND class = 2 AND tab = 1 AND slot = 17 AND item_entry = 33950;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32521, item_name = 'Faceplate of the Impenetrable'
WHERE phase = 3 AND class = 2 AND tab = 2 AND slot = 0 AND item_entry = 32373;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34177, item_name = 'Clutch of Demise'
WHERE phase = 3 AND class = 2 AND tab = 2 AND slot = 1 AND item_entry = 32260;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33753, item_name = 'Vengeful Gladiator''s Scaled Shoulders'
WHERE phase = 3 AND class = 2 AND tab = 2 AND slot = 2 AND item_entry = 30866;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30904, item_name = 'Savior''s Grasp'
WHERE phase = 3 AND class = 2 AND tab = 2 AND slot = 4 AND item_entry = 32365;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34487, item_name = 'Lightbringer Belt'
WHERE phase = 3 AND class = 2 AND tab = 2 AND slot = 5 AND item_entry = 34485;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34559, item_name = 'Lightbringer Treads'
WHERE phase = 3 AND class = 2 AND tab = 2 AND slot = 7 AND item_entry = 34561;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35178, item_name = 'Guardian''s Scaled Bracers'
WHERE phase = 3 AND class = 2 AND tab = 2 AND slot = 8 AND item_entry = 34431;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33750, item_name = 'Vengeful Gladiator''s Scaled Gauntlets'
WHERE phase = 3 AND class = 2 AND tab = 2 AND slot = 9 AND item_entry = 30982;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34189, item_name = 'Band of Ruinous Delight'
WHERE phase = 3 AND class = 2 AND tab = 2 AND slot = 10 AND item_entry = 29997;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35131, item_name = 'Guardian''s Band of Triumph'
WHERE phase = 3 AND class = 2 AND tab = 2 AND slot = 11 AND item_entry = 32497;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34427, item_name = 'Blackened Naaru Sliver'
WHERE phase = 3 AND class = 2 AND tab = 2 AND slot = 13 AND item_entry = 32505;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34190, item_name = 'Crimson Paragon''s Cover'
WHERE phase = 3 AND class = 2 AND tab = 2 AND slot = 14 AND item_entry = 32323;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34183, item_name = 'Shivering Felspine'
WHERE phase = 3 AND class = 2 AND tab = 2 AND slot = 15 AND item_entry = 34891;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27484, item_name = 'Libram of Avengement'
WHERE phase = 3 AND class = 2 AND tab = 2 AND slot = 17 AND item_entry = 33950;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31003, item_name = 'Gronnstalker''s Helmet'
WHERE phase = 3 AND class = 3 AND tab = 0 AND slot = 0 AND item_entry = 32376;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30143, item_name = 'Rift Stalker Mantle'
WHERE phase = 3 AND class = 3 AND tab = 0 AND slot = 2 AND item_entry = 32264;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34549, item_name = 'Gronnstalker''s Belt'
WHERE phase = 3 AND class = 3 AND tab = 0 AND slot = 5 AND item_entry = 32346;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34350, item_name = 'Gauntlets of the Ancient Shadowmoon'
WHERE phase = 3 AND class = 3 AND tab = 0 AND slot = 9 AND item_entry = 30140;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35131, item_name = 'Guardian''s Band of Triumph'
WHERE phase = 3 AND class = 3 AND tab = 0 AND slot = 10 AND item_entry = 32266;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34427, item_name = 'Blackened Naaru Sliver'
WHERE phase = 3 AND class = 3 AND tab = 0 AND slot = 13 AND item_entry = 33831;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34205, item_name = 'Shroud of Redeemed Souls'
WHERE phase = 3 AND class = 3 AND tab = 0 AND slot = 14 AND item_entry = 32323;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34183, item_name = 'Shivering Felspine'
WHERE phase = 3 AND class = 3 AND tab = 0 AND slot = 15 AND item_entry = 34891;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34196, item_name = 'Golden Bow of Quel''Thalas'
WHERE phase = 3 AND class = 3 AND tab = 0 AND slot = 17 AND item_entry = 34892;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33666, item_name = 'Vengeful Gladiator''s Chain Helm'
WHERE phase = 3 AND class = 3 AND tab = 1 AND slot = 0 AND item_entry = 32376;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34177, item_name = 'Clutch of Demise'
WHERE phase = 3 AND class = 3 AND tab = 1 AND slot = 1 AND item_entry = 32260;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33668, item_name = 'Vengeful Gladiator''s Chain Spaulders'
WHERE phase = 3 AND class = 3 AND tab = 1 AND slot = 2 AND item_entry = 32264;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34549, item_name = 'Gronnstalker''s Belt'
WHERE phase = 3 AND class = 3 AND tab = 1 AND slot = 5 AND item_entry = 32346;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31005, item_name = 'Gronnstalker''s Leggings'
WHERE phase = 3 AND class = 3 AND tab = 1 AND slot = 6 AND item_entry = 30900;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34350, item_name = 'Gauntlets of the Ancient Shadowmoon'
WHERE phase = 3 AND class = 3 AND tab = 1 AND slot = 9 AND item_entry = 32234;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35131, item_name = 'Guardian''s Band of Triumph'
WHERE phase = 3 AND class = 3 AND tab = 1 AND slot = 10 AND item_entry = 32266;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34189, item_name = 'Band of Ruinous Delight'
WHERE phase = 3 AND class = 3 AND tab = 1 AND slot = 11 AND item_entry = 29997;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34427, item_name = 'Blackened Naaru Sliver'
WHERE phase = 3 AND class = 3 AND tab = 1 AND slot = 13 AND item_entry = 33831;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34205, item_name = 'Shroud of Redeemed Souls'
WHERE phase = 3 AND class = 3 AND tab = 1 AND slot = 14 AND item_entry = 32323;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34183, item_name = 'Shivering Felspine'
WHERE phase = 3 AND class = 3 AND tab = 1 AND slot = 15 AND item_entry = 34891;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34196, item_name = 'Golden Bow of Quel''Thalas'
WHERE phase = 3 AND class = 3 AND tab = 1 AND slot = 17 AND item_entry = 34892;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33666, item_name = 'Vengeful Gladiator''s Chain Helm'
WHERE phase = 3 AND class = 3 AND tab = 2 AND slot = 0 AND item_entry = 32376;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34177, item_name = 'Clutch of Demise'
WHERE phase = 3 AND class = 3 AND tab = 2 AND slot = 1 AND item_entry = 32260;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33668, item_name = 'Vengeful Gladiator''s Chain Spaulders'
WHERE phase = 3 AND class = 3 AND tab = 2 AND slot = 2 AND item_entry = 32264;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34549, item_name = 'Gronnstalker''s Belt'
WHERE phase = 3 AND class = 3 AND tab = 2 AND slot = 5 AND item_entry = 32346;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31005, item_name = 'Gronnstalker''s Leggings'
WHERE phase = 3 AND class = 3 AND tab = 2 AND slot = 6 AND item_entry = 30900;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34350, item_name = 'Gauntlets of the Ancient Shadowmoon'
WHERE phase = 3 AND class = 3 AND tab = 2 AND slot = 9 AND item_entry = 32234;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35131, item_name = 'Guardian''s Band of Triumph'
WHERE phase = 3 AND class = 3 AND tab = 2 AND slot = 10 AND item_entry = 32266;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34189, item_name = 'Band of Ruinous Delight'
WHERE phase = 3 AND class = 3 AND tab = 2 AND slot = 11 AND item_entry = 29997;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34427, item_name = 'Blackened Naaru Sliver'
WHERE phase = 3 AND class = 3 AND tab = 2 AND slot = 13 AND item_entry = 33831;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34205, item_name = 'Shroud of Redeemed Souls'
WHERE phase = 3 AND class = 3 AND tab = 2 AND slot = 14 AND item_entry = 32323;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34183, item_name = 'Shivering Felspine'
WHERE phase = 3 AND class = 3 AND tab = 2 AND slot = 15 AND item_entry = 34891;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34196, item_name = 'Golden Bow of Quel''Thalas'
WHERE phase = 3 AND class = 3 AND tab = 2 AND slot = 17 AND item_entry = 34892;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32235, item_name = 'Cursed Vision of Sargeras'
WHERE phase = 3 AND class = 4 AND tab = 0 AND slot = 0 AND item_entry = 31027;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35171, item_name = 'Guardian''s Leather Bracers'
WHERE phase = 3 AND class = 4 AND tab = 0 AND slot = 8 AND item_entry = 34448;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35131, item_name = 'Guardian''s Band of Triumph'
WHERE phase = 3 AND class = 4 AND tab = 0 AND slot = 11 AND item_entry = 32526;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34427, item_name = 'Blackened Naaru Sliver'
WHERE phase = 3 AND class = 4 AND tab = 0 AND slot = 12 AND item_entry = 32505;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34428, item_name = 'Steely Naaru Sliver'
WHERE phase = 3 AND class = 4 AND tab = 0 AND slot = 13 AND item_entry = 33831;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34190, item_name = 'Crimson Paragon''s Cover'
WHERE phase = 3 AND class = 4 AND tab = 0 AND slot = 14 AND item_entry = 29994;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34196, item_name = 'Golden Bow of Quel''Thalas'
WHERE phase = 3 AND class = 4 AND tab = 0 AND slot = 17 AND item_entry = 34892;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32235, item_name = 'Cursed Vision of Sargeras'
WHERE phase = 3 AND class = 4 AND tab = 1 AND slot = 0 AND item_entry = 31027;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35171, item_name = 'Guardian''s Leather Bracers'
WHERE phase = 3 AND class = 4 AND tab = 1 AND slot = 8 AND item_entry = 34448;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35131, item_name = 'Guardian''s Band of Triumph'
WHERE phase = 3 AND class = 4 AND tab = 1 AND slot = 11 AND item_entry = 32526;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34427, item_name = 'Blackened Naaru Sliver'
WHERE phase = 3 AND class = 4 AND tab = 1 AND slot = 12 AND item_entry = 32505;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34428, item_name = 'Steely Naaru Sliver'
WHERE phase = 3 AND class = 4 AND tab = 1 AND slot = 13 AND item_entry = 33831;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34190, item_name = 'Crimson Paragon''s Cover'
WHERE phase = 3 AND class = 4 AND tab = 1 AND slot = 14 AND item_entry = 29994;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34165, item_name = 'Fang of Kalecgos'
WHERE phase = 3 AND class = 4 AND tab = 1 AND slot = 15 AND item_entry = 32943;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34203, item_name = 'Grip of Mannoroth'
WHERE phase = 3 AND class = 4 AND tab = 1 AND slot = 16 AND item_entry = 32943;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34196, item_name = 'Golden Bow of Quel''Thalas'
WHERE phase = 3 AND class = 4 AND tab = 1 AND slot = 17 AND item_entry = 34892;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30149, item_name = 'Deathmantle Shoulderpads'
WHERE phase = 3 AND class = 4 AND tab = 2 AND slot = 2 AND item_entry = 32581;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30144, item_name = 'Deathmantle Chestguard'
WHERE phase = 3 AND class = 4 AND tab = 2 AND slot = 4 AND item_entry = 31028;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30148, item_name = 'Deathmantle Legguards'
WHERE phase = 3 AND class = 4 AND tab = 2 AND slot = 6 AND item_entry = 29995;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35171, item_name = 'Guardian''s Leather Bracers'
WHERE phase = 3 AND class = 4 AND tab = 2 AND slot = 8 AND item_entry = 34448;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30145, item_name = 'Deathmantle Handguards'
WHERE phase = 3 AND class = 4 AND tab = 2 AND slot = 9 AND item_entry = 32347;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35131, item_name = 'Guardian''s Band of Triumph'
WHERE phase = 3 AND class = 4 AND tab = 2 AND slot = 11 AND item_entry = 32526;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34427, item_name = 'Blackened Naaru Sliver'
WHERE phase = 3 AND class = 4 AND tab = 2 AND slot = 12 AND item_entry = 32505;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34428, item_name = 'Steely Naaru Sliver'
WHERE phase = 3 AND class = 4 AND tab = 2 AND slot = 13 AND item_entry = 33831;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34190, item_name = 'Crimson Paragon''s Cover'
WHERE phase = 3 AND class = 4 AND tab = 2 AND slot = 14 AND item_entry = 29994;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34165, item_name = 'Fang of Kalecgos'
WHERE phase = 3 AND class = 4 AND tab = 2 AND slot = 15 AND item_entry = 32943;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34196, item_name = 'Golden Bow of Quel''Thalas'
WHERE phase = 3 AND class = 4 AND tab = 2 AND slot = 17 AND item_entry = 34892;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32525, item_name = 'Cowl of the Illidari High Lord'
WHERE phase = 3 AND class = 5 AND tab = 0 AND slot = 0 AND item_entry = 31063;
UPDATE ai_playerbot_fixed_gear SET item_entry = 37929, item_name = 'Guardian''s Pendant of Reprieve'
WHERE phase = 3 AND class = 5 AND tab = 0 AND slot = 1 AND item_entry = 33281;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31069, item_name = 'Mantle of Absolution'
WHERE phase = 3 AND class = 5 AND tab = 0 AND slot = 2 AND item_entry = 32585;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34527, item_name = 'Belt of Absolution'
WHERE phase = 3 AND class = 5 AND tab = 0 AND slot = 5 AND item_entry = 30895;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30912, item_name = 'Leggings of Eternity'
WHERE phase = 3 AND class = 5 AND tab = 0 AND slot = 6 AND item_entry = 33585;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35174, item_name = 'Guardian''s Mooncloth Cuffs'
WHERE phase = 3 AND class = 5 AND tab = 0 AND slot = 8 AND item_entry = 34435;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35733, item_name = 'Ring of Harmonic Beauty'
WHERE phase = 3 AND class = 5 AND tab = 0 AND slot = 11 AND item_entry = 32528;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34429, item_name = 'Shifting Naaru Sliver'
WHERE phase = 3 AND class = 5 AND tab = 0 AND slot = 13 AND item_entry = 32496;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34205, item_name = 'Shroud of Redeemed Souls'
WHERE phase = 3 AND class = 5 AND tab = 0 AND slot = 14 AND item_entry = 32524;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35109, item_name = 'Brutal Gladiator''s War Staff'
WHERE phase = 3 AND class = 5 AND tab = 0 AND slot = 15 AND item_entry = 30908;
UPDATE ai_playerbot_fixed_gear SET item_entry = 37929, item_name = 'Guardian''s Pendant of Reprieve'
WHERE phase = 3 AND class = 5 AND tab = 1 AND slot = 1 AND item_entry = 33281;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34233, item_name = 'Robes of Faltered Light'
WHERE phase = 3 AND class = 5 AND tab = 1 AND slot = 4 AND item_entry = 30150;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30153, item_name = 'Breeches of the Avatar'
WHERE phase = 3 AND class = 5 AND tab = 1 AND slot = 6 AND item_entry = 31068;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35174, item_name = 'Guardian''s Mooncloth Cuffs'
WHERE phase = 3 AND class = 5 AND tab = 1 AND slot = 8 AND item_entry = 34435;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35733, item_name = 'Ring of Harmonic Beauty'
WHERE phase = 3 AND class = 5 AND tab = 1 AND slot = 10 AND item_entry = 32528;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34429, item_name = 'Shifting Naaru Sliver'
WHERE phase = 3 AND class = 5 AND tab = 1 AND slot = 13 AND item_entry = 32496;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34205, item_name = 'Shroud of Redeemed Souls'
WHERE phase = 3 AND class = 5 AND tab = 1 AND slot = 14 AND item_entry = 32524;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35109, item_name = 'Brutal Gladiator''s War Staff'
WHERE phase = 3 AND class = 5 AND tab = 1 AND slot = 15 AND item_entry = 30908;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31069, item_name = 'Mantle of Absolution'
WHERE phase = 3 AND class = 5 AND tab = 2 AND slot = 2 AND item_entry = 32338;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34233, item_name = 'Robes of Faltered Light'
WHERE phase = 3 AND class = 5 AND tab = 2 AND slot = 4 AND item_entry = 30913;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34527, item_name = 'Belt of Absolution'
WHERE phase = 3 AND class = 5 AND tab = 2 AND slot = 5 AND item_entry = 34528;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30912, item_name = 'Leggings of Eternity'
WHERE phase = 3 AND class = 5 AND tab = 2 AND slot = 6 AND item_entry = 31067;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34562, item_name = 'Boots of Absolution'
WHERE phase = 3 AND class = 5 AND tab = 2 AND slot = 7 AND item_entry = 34563;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35179, item_name = 'Guardian''s Silk Cuffs'
WHERE phase = 3 AND class = 5 AND tab = 2 AND slot = 8 AND item_entry = 34434;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31060, item_name = 'Gloves of Absolution'
WHERE phase = 3 AND class = 5 AND tab = 2 AND slot = 9 AND item_entry = 34938;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34166, item_name = 'Band of Lucent Beams'
WHERE phase = 3 AND class = 5 AND tab = 2 AND slot = 11 AND item_entry = 32247;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34430, item_name = 'Glimmering Naaru Sliver'
WHERE phase = 3 AND class = 5 AND tab = 2 AND slot = 12 AND item_entry = 32483;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34429, item_name = 'Shifting Naaru Sliver'
WHERE phase = 3 AND class = 5 AND tab = 2 AND slot = 13 AND item_entry = 28789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34205, item_name = 'Shroud of Redeemed Souls'
WHERE phase = 3 AND class = 5 AND tab = 2 AND slot = 14 AND item_entry = 32590;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34987, item_name = 'Brutal Gladiator''s Battle Staff'
WHERE phase = 3 AND class = 5 AND tab = 2 AND slot = 15 AND item_entry = 32374;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34347, item_name = 'Wand of the Demonsoul'
WHERE phase = 3 AND class = 5 AND tab = 2 AND slot = 17 AND item_entry = 29982;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33713, item_name = 'Vengeful Gladiator''s Mail Helm'
WHERE phase = 3 AND class = 7 AND tab = 0 AND slot = 0 AND item_entry = 31014;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34204, item_name = 'Amulet of Unfettered Magics'
WHERE phase = 3 AND class = 7 AND tab = 0 AND slot = 1 AND item_entry = 32349;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31023, item_name = 'Skyshatter Mantle'
WHERE phase = 3 AND class = 7 AND tab = 0 AND slot = 2 AND item_entry = 33970;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30907, item_name = 'Mail of Fevered Pursuit'
WHERE phase = 3 AND class = 7 AND tab = 0 AND slot = 4 AND item_entry = 32592;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33714, item_name = 'Vengeful Gladiator''s Mail Leggings'
WHERE phase = 3 AND class = 7 AND tab = 0 AND slot = 6 AND item_entry = 34934;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34166, item_name = 'Band of Lucent Beams'
WHERE phase = 3 AND class = 7 AND tab = 0 AND slot = 11 AND item_entry = 32247;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34430, item_name = 'Glimmering Naaru Sliver'
WHERE phase = 3 AND class = 7 AND tab = 0 AND slot = 12 AND item_entry = 32483;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34429, item_name = 'Shifting Naaru Sliver'
WHERE phase = 3 AND class = 7 AND tab = 0 AND slot = 13 AND item_entry = 28789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34205, item_name = 'Shroud of Redeemed Souls'
WHERE phase = 3 AND class = 7 AND tab = 0 AND slot = 14 AND item_entry = 32331;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34231, item_name = 'Aegis of Angelic Fortune'
WHERE phase = 3 AND class = 7 AND tab = 0 AND slot = 16 AND item_entry = 30909;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28248, item_name = 'Totem of the Void'
WHERE phase = 3 AND class = 7 AND tab = 0 AND slot = 17 AND item_entry = 33953;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33710, item_name = 'Vengeful Gladiator''s Linked Spaulders'
WHERE phase = 3 AND class = 7 AND tab = 1 AND slot = 2 AND item_entry = 32575;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33709, item_name = 'Vengeful Gladiator''s Linked Leggings'
WHERE phase = 3 AND class = 7 AND tab = 1 AND slot = 6 AND item_entry = 34914;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34350, item_name = 'Gauntlets of the Ancient Shadowmoon'
WHERE phase = 3 AND class = 7 AND tab = 1 AND slot = 9 AND item_entry = 32234;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35131, item_name = 'Guardian''s Band of Triumph'
WHERE phase = 3 AND class = 7 AND tab = 1 AND slot = 11 AND item_entry = 32526;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34428, item_name = 'Steely Naaru Sliver'
WHERE phase = 3 AND class = 7 AND tab = 1 AND slot = 12 AND item_entry = 32505;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34427, item_name = 'Blackened Naaru Sliver'
WHERE phase = 3 AND class = 7 AND tab = 1 AND slot = 13 AND item_entry = 33831;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34205, item_name = 'Shroud of Redeemed Souls'
WHERE phase = 3 AND class = 7 AND tab = 1 AND slot = 14 AND item_entry = 32323;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34165, item_name = 'Fang of Kalecgos'
WHERE phase = 3 AND class = 7 AND tab = 1 AND slot = 15 AND item_entry = 32943;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34203, item_name = 'Grip of Mannoroth'
WHERE phase = 3 AND class = 7 AND tab = 1 AND slot = 16 AND item_entry = 32943;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27815, item_name = 'Totem of the Astral Winds'
WHERE phase = 3 AND class = 7 AND tab = 1 AND slot = 17 AND item_entry = 33953;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31012, item_name = 'Skyshatter Helmet'
WHERE phase = 3 AND class = 7 AND tab = 2 AND slot = 0 AND item_entry = 32241;
UPDATE ai_playerbot_fixed_gear SET item_entry = 37929, item_name = 'Guardian''s Pendant of Reprieve'
WHERE phase = 3 AND class = 7 AND tab = 2 AND slot = 1 AND item_entry = 33281;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33742, item_name = 'Vengeful Gladiator''s Ringmail Spaulders'
WHERE phase = 3 AND class = 7 AND tab = 2 AND slot = 2 AND item_entry = 32579;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30907, item_name = 'Mail of Fevered Pursuit'
WHERE phase = 3 AND class = 7 AND tab = 2 AND slot = 4 AND item_entry = 33469;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33741, item_name = 'Vengeful Gladiator''s Ringmail Leggings'
WHERE phase = 3 AND class = 7 AND tab = 2 AND slot = 6 AND item_entry = 31019;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34350, item_name = 'Gauntlets of the Ancient Shadowmoon'
WHERE phase = 3 AND class = 7 AND tab = 2 AND slot = 9 AND item_entry = 32275;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34230, item_name = 'Ring of Omnipotence'
WHERE phase = 3 AND class = 7 AND tab = 2 AND slot = 10 AND item_entry = 32528;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34429, item_name = 'Shifting Naaru Sliver'
WHERE phase = 3 AND class = 7 AND tab = 2 AND slot = 13 AND item_entry = 32496;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34205, item_name = 'Shroud of Redeemed Souls'
WHERE phase = 3 AND class = 7 AND tab = 2 AND slot = 14 AND item_entry = 32524;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28523, item_name = 'Totem of Healing Rains'
WHERE phase = 3 AND class = 7 AND tab = 2 AND slot = 17 AND item_entry = 33953;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34204, item_name = 'Amulet of Unfettered Magics'
WHERE phase = 3 AND class = 8 AND tab = 0 AND slot = 1 AND item_entry = 32589;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34233, item_name = 'Robes of Faltered Light'
WHERE phase = 3 AND class = 8 AND tab = 0 AND slot = 4 AND item_entry = 30196;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33912, item_name = 'Vindicator''s Silk Belt'
WHERE phase = 3 AND class = 8 AND tab = 0 AND slot = 5 AND item_entry = 34557;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30912, item_name = 'Leggings of Eternity'
WHERE phase = 3 AND class = 8 AND tab = 0 AND slot = 6 AND item_entry = 31058;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33914, item_name = 'Vindicator''s Silk Footguards'
WHERE phase = 3 AND class = 8 AND tab = 0 AND slot = 7 AND item_entry = 34574;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35179, item_name = 'Guardian''s Silk Cuffs'
WHERE phase = 3 AND class = 8 AND tab = 0 AND slot = 8 AND item_entry = 34447;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34938, item_name = 'Enslaved Doomguard Soulgrips'
WHERE phase = 3 AND class = 8 AND tab = 0 AND slot = 9 AND item_entry = 30205;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34166, item_name = 'Band of Lucent Beams'
WHERE phase = 3 AND class = 8 AND tab = 0 AND slot = 10 AND item_entry = 32779;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34430, item_name = 'Glimmering Naaru Sliver'
WHERE phase = 3 AND class = 8 AND tab = 0 AND slot = 12 AND item_entry = 32483;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34429, item_name = 'Shifting Naaru Sliver'
WHERE phase = 3 AND class = 8 AND tab = 0 AND slot = 13 AND item_entry = 28789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34205, item_name = 'Shroud of Redeemed Souls'
WHERE phase = 3 AND class = 8 AND tab = 0 AND slot = 14 AND item_entry = 32331;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34987, item_name = 'Brutal Gladiator''s Battle Staff'
WHERE phase = 3 AND class = 8 AND tab = 0 AND slot = 15 AND item_entry = 32374;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34204, item_name = 'Amulet of Unfettered Magics'
WHERE phase = 3 AND class = 8 AND tab = 1 AND slot = 1 AND item_entry = 32589;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31059, item_name = 'Mantle of the Tempest'
WHERE phase = 3 AND class = 8 AND tab = 1 AND slot = 2 AND item_entry = 32338;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34233, item_name = 'Robes of Faltered Light'
WHERE phase = 3 AND class = 8 AND tab = 1 AND slot = 4 AND item_entry = 30913;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30912, item_name = 'Leggings of Eternity'
WHERE phase = 3 AND class = 8 AND tab = 1 AND slot = 6 AND item_entry = 30916;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35179, item_name = 'Guardian''s Silk Cuffs'
WHERE phase = 3 AND class = 8 AND tab = 1 AND slot = 8 AND item_entry = 34447;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34166, item_name = 'Band of Lucent Beams'
WHERE phase = 3 AND class = 8 AND tab = 1 AND slot = 10 AND item_entry = 32779;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34430, item_name = 'Glimmering Naaru Sliver'
WHERE phase = 3 AND class = 8 AND tab = 1 AND slot = 12 AND item_entry = 32483;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34429, item_name = 'Shifting Naaru Sliver'
WHERE phase = 3 AND class = 8 AND tab = 1 AND slot = 13 AND item_entry = 28789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34205, item_name = 'Shroud of Redeemed Souls'
WHERE phase = 3 AND class = 8 AND tab = 1 AND slot = 14 AND item_entry = 32331;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34987, item_name = 'Brutal Gladiator''s Battle Staff'
WHERE phase = 3 AND class = 8 AND tab = 1 AND slot = 15 AND item_entry = 32374;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34347, item_name = 'Wand of the Demonsoul'
WHERE phase = 3 AND class = 8 AND tab = 1 AND slot = 17 AND item_entry = 29982;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34204, item_name = 'Amulet of Unfettered Magics'
WHERE phase = 3 AND class = 8 AND tab = 2 AND slot = 1 AND item_entry = 32589;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31059, item_name = 'Mantle of the Tempest'
WHERE phase = 3 AND class = 8 AND tab = 2 AND slot = 2 AND item_entry = 32338;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34233, item_name = 'Robes of Faltered Light'
WHERE phase = 3 AND class = 8 AND tab = 2 AND slot = 4 AND item_entry = 30913;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30912, item_name = 'Leggings of Eternity'
WHERE phase = 3 AND class = 8 AND tab = 2 AND slot = 6 AND item_entry = 30916;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35179, item_name = 'Guardian''s Silk Cuffs'
WHERE phase = 3 AND class = 8 AND tab = 2 AND slot = 8 AND item_entry = 34447;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34166, item_name = 'Band of Lucent Beams'
WHERE phase = 3 AND class = 8 AND tab = 2 AND slot = 11 AND item_entry = 32779;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34429, item_name = 'Shifting Naaru Sliver'
WHERE phase = 3 AND class = 8 AND tab = 2 AND slot = 12 AND item_entry = 32483;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34430, item_name = 'Glimmering Naaru Sliver'
WHERE phase = 3 AND class = 8 AND tab = 2 AND slot = 13 AND item_entry = 28789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34205, item_name = 'Shroud of Redeemed Souls'
WHERE phase = 3 AND class = 8 AND tab = 2 AND slot = 14 AND item_entry = 32331;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34987, item_name = 'Brutal Gladiator''s Battle Staff'
WHERE phase = 3 AND class = 8 AND tab = 2 AND slot = 15 AND item_entry = 32374;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34347, item_name = 'Wand of the Demonsoul'
WHERE phase = 3 AND class = 8 AND tab = 2 AND slot = 17 AND item_entry = 29982;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31054, item_name = 'Mantle of the Malefic'
WHERE phase = 3 AND class = 9 AND tab = 0 AND slot = 2 AND item_entry = 32338;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34233, item_name = 'Robes of Faltered Light'
WHERE phase = 3 AND class = 9 AND tab = 0 AND slot = 4 AND item_entry = 30913;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30912, item_name = 'Leggings of Eternity'
WHERE phase = 3 AND class = 9 AND tab = 0 AND slot = 6 AND item_entry = 33584;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35179, item_name = 'Guardian''s Silk Cuffs'
WHERE phase = 3 AND class = 9 AND tab = 0 AND slot = 8 AND item_entry = 34436;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34166, item_name = 'Band of Lucent Beams'
WHERE phase = 3 AND class = 9 AND tab = 0 AND slot = 10 AND item_entry = 32527;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34430, item_name = 'Glimmering Naaru Sliver'
WHERE phase = 3 AND class = 9 AND tab = 0 AND slot = 12 AND item_entry = 32483;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34205, item_name = 'Shroud of Redeemed Souls'
WHERE phase = 3 AND class = 9 AND tab = 0 AND slot = 14 AND item_entry = 32331;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34987, item_name = 'Brutal Gladiator''s Battle Staff'
WHERE phase = 3 AND class = 9 AND tab = 0 AND slot = 15 AND item_entry = 32374;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31054, item_name = 'Mantle of the Malefic'
WHERE phase = 3 AND class = 9 AND tab = 1 AND slot = 2 AND item_entry = 32338;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34233, item_name = 'Robes of Faltered Light'
WHERE phase = 3 AND class = 9 AND tab = 1 AND slot = 4 AND item_entry = 30913;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30912, item_name = 'Leggings of Eternity'
WHERE phase = 3 AND class = 9 AND tab = 1 AND slot = 6 AND item_entry = 33584;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35179, item_name = 'Guardian''s Silk Cuffs'
WHERE phase = 3 AND class = 9 AND tab = 1 AND slot = 8 AND item_entry = 34436;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34166, item_name = 'Band of Lucent Beams'
WHERE phase = 3 AND class = 9 AND tab = 1 AND slot = 10 AND item_entry = 32527;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34430, item_name = 'Glimmering Naaru Sliver'
WHERE phase = 3 AND class = 9 AND tab = 1 AND slot = 12 AND item_entry = 32483;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34205, item_name = 'Shroud of Redeemed Souls'
WHERE phase = 3 AND class = 9 AND tab = 1 AND slot = 14 AND item_entry = 32331;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34987, item_name = 'Brutal Gladiator''s Battle Staff'
WHERE phase = 3 AND class = 9 AND tab = 1 AND slot = 15 AND item_entry = 32374;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31054, item_name = 'Mantle of the Malefic'
WHERE phase = 3 AND class = 9 AND tab = 2 AND slot = 2 AND item_entry = 32338;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34233, item_name = 'Robes of Faltered Light'
WHERE phase = 3 AND class = 9 AND tab = 2 AND slot = 4 AND item_entry = 30913;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30912, item_name = 'Leggings of Eternity'
WHERE phase = 3 AND class = 9 AND tab = 2 AND slot = 6 AND item_entry = 33584;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35179, item_name = 'Guardian''s Silk Cuffs'
WHERE phase = 3 AND class = 9 AND tab = 2 AND slot = 8 AND item_entry = 34436;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34166, item_name = 'Band of Lucent Beams'
WHERE phase = 3 AND class = 9 AND tab = 2 AND slot = 10 AND item_entry = 32527;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34430, item_name = 'Glimmering Naaru Sliver'
WHERE phase = 3 AND class = 9 AND tab = 2 AND slot = 12 AND item_entry = 32483;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34205, item_name = 'Shroud of Redeemed Souls'
WHERE phase = 3 AND class = 9 AND tab = 2 AND slot = 14 AND item_entry = 32331;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34987, item_name = 'Brutal Gladiator''s Battle Staff'
WHERE phase = 3 AND class = 9 AND tab = 2 AND slot = 15 AND item_entry = 32374;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34204, item_name = 'Amulet of Unfettered Magics'
WHERE phase = 3 AND class = 11 AND tab = 0 AND slot = 1 AND item_entry = 32349;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30235, item_name = 'Nordrassil Wrath-Mantle'
WHERE phase = 3 AND class = 11 AND tab = 0 AND slot = 2 AND item_entry = 31049;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31046, item_name = 'Thunderheart Pants'
WHERE phase = 3 AND class = 11 AND tab = 0 AND slot = 6 AND item_entry = 30234;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34166, item_name = 'Band of Lucent Beams'
WHERE phase = 3 AND class = 11 AND tab = 0 AND slot = 11 AND item_entry = 32247;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34429, item_name = 'Shifting Naaru Sliver'
WHERE phase = 3 AND class = 11 AND tab = 0 AND slot = 12 AND item_entry = 32483;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34430, item_name = 'Glimmering Naaru Sliver'
WHERE phase = 3 AND class = 11 AND tab = 0 AND slot = 13 AND item_entry = 28789;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34205, item_name = 'Shroud of Redeemed Souls'
WHERE phase = 3 AND class = 11 AND tab = 0 AND slot = 14 AND item_entry = 32331;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27518, item_name = 'Ivory Idol of the Moongoddess'
WHERE phase = 3 AND class = 11 AND tab = 0 AND slot = 17 AND item_entry = 33947;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32235, item_name = 'Cursed Vision of Sargeras'
WHERE phase = 3 AND class = 11 AND tab = 1 AND slot = 0 AND item_entry = 33479;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35135, item_name = 'Guardian''s Pendant of Triumph'
WHERE phase = 3 AND class = 11 AND tab = 1 AND slot = 1 AND item_entry = 34178;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31048, item_name = 'Thunderheart Pauldrons'
WHERE phase = 3 AND class = 11 AND tab = 1 AND slot = 2 AND item_entry = 32377;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30905, item_name = 'Midnight Chestguard'
WHERE phase = 3 AND class = 11 AND tab = 1 AND slot = 4 AND item_entry = 34927;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34556, item_name = 'Thunderheart Waistguard'
WHERE phase = 3 AND class = 11 AND tab = 1 AND slot = 5 AND item_entry = 33583;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31044, item_name = 'Thunderheart Leggings'
WHERE phase = 3 AND class = 11 AND tab = 1 AND slot = 6 AND item_entry = 30898;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34573, item_name = 'Thunderheart Treads'
WHERE phase = 3 AND class = 11 AND tab = 1 AND slot = 7 AND item_entry = 30674;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35167, item_name = 'Guardian''s Dragonhide Bracers'
WHERE phase = 3 AND class = 11 AND tab = 1 AND slot = 8 AND item_entry = 32324;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34407, item_name = 'Tranquil Moonlight Wraps'
WHERE phase = 3 AND class = 11 AND tab = 1 AND slot = 9 AND item_entry = 32347;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34213, item_name = 'Ring of Hardened Resolve'
WHERE phase = 3 AND class = 11 AND tab = 1 AND slot = 10 AND item_entry = 29279;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35131, item_name = 'Guardian''s Band of Triumph'
WHERE phase = 3 AND class = 11 AND tab = 1 AND slot = 11 AND item_entry = 34888;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34428, item_name = 'Steely Naaru Sliver'
WHERE phase = 3 AND class = 11 AND tab = 1 AND slot = 12 AND item_entry = 32505;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34427, item_name = 'Blackened Naaru Sliver'
WHERE phase = 3 AND class = 11 AND tab = 1 AND slot = 13 AND item_entry = 34473;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34190, item_name = 'Crimson Paragon''s Cover'
WHERE phase = 3 AND class = 11 AND tab = 1 AND slot = 14 AND item_entry = 28660;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35103, item_name = 'Brutal Gladiator''s Staff'
WHERE phase = 3 AND class = 11 AND tab = 1 AND slot = 15 AND item_entry = 30883;
UPDATE ai_playerbot_fixed_gear SET item_entry = 23198, item_name = 'Idol of Brutality'
WHERE phase = 3 AND class = 11 AND tab = 1 AND slot = 17 AND item_entry = 33947;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32235, item_name = 'Cursed Vision of Sargeras'
WHERE phase = 3 AND class = 11 AND tab = 2 AND slot = 0 AND item_entry = 31037;
UPDATE ai_playerbot_fixed_gear SET item_entry = 37929, item_name = 'Guardian''s Pendant of Reprieve'
WHERE phase = 3 AND class = 11 AND tab = 2 AND slot = 1 AND item_entry = 33281;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33693, item_name = 'Vengeful Gladiator''s Kodohide Spaulders'
WHERE phase = 3 AND class = 11 AND tab = 2 AND slot = 2 AND item_entry = 30111;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30905, item_name = 'Midnight Chestguard'
WHERE phase = 3 AND class = 11 AND tab = 2 AND slot = 4 AND item_entry = 30899;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34555, item_name = 'Thunderheart Cord'
WHERE phase = 3 AND class = 11 AND tab = 2 AND slot = 5 AND item_entry = 34554;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33692, item_name = 'Vengeful Gladiator''s Kodohide Legguards'
WHERE phase = 3 AND class = 11 AND tab = 2 AND slot = 6 AND item_entry = 34901;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34572, item_name = 'Thunderheart Footwraps'
WHERE phase = 3 AND class = 11 AND tab = 2 AND slot = 7 AND item_entry = 34571;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35169, item_name = 'Guardian''s Kodohide Bracers'
WHERE phase = 3 AND class = 11 AND tab = 2 AND slot = 8 AND item_entry = 34445;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34166, item_name = 'Band of Lucent Beams'
WHERE phase = 3 AND class = 11 AND tab = 2 AND slot = 11 AND item_entry = 32528;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34429, item_name = 'Shifting Naaru Sliver'
WHERE phase = 3 AND class = 11 AND tab = 2 AND slot = 13 AND item_entry = 32496;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34205, item_name = 'Shroud of Redeemed Souls'
WHERE phase = 3 AND class = 11 AND tab = 2 AND slot = 14 AND item_entry = 32337;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35109, item_name = 'Brutal Gladiator''s War Staff'
WHERE phase = 3 AND class = 11 AND tab = 2 AND slot = 15 AND item_entry = 30908;
UPDATE ai_playerbot_fixed_gear SET item_entry = 27886, item_name = 'Idol of the Emerald Queen'
WHERE phase = 3 AND class = 11 AND tab = 2 AND slot = 17 AND item_entry = 33947;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33672, item_name = 'Vengeful Gladiator''s Dragonhide Helm'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 0 AND item_entry = 32235;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35135, item_name = 'Guardian''s Pendant of Triumph'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 1 AND item_entry = 34178;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31042, item_name = 'Thunderheart Chestguard'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 4 AND item_entry = 34927;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34554, item_name = 'Thunderheart Belt'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 5 AND item_entry = 33891;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34445, item_name = 'Thunderheart Bracers'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 8 AND item_entry = 35167;
UPDATE ai_playerbot_fixed_gear SET item_entry = 31034, item_name = 'Thunderheart Gauntlets'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 9 AND item_entry = 33671;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35131, item_name = 'Guardian''s Band of Triumph'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 11 AND item_entry = 34888;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34428, item_name = 'Steely Naaru Sliver'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 12 AND item_entry = 32505;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34427, item_name = 'Blackened Naaru Sliver'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 13 AND item_entry = 34473;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34190, item_name = 'Crimson Paragon''s Cover'
WHERE phase = 3 AND class = 11 AND tab = 3 AND slot = 14 AND item_entry = 33593;
COMMIT;

-- Correct spell-school scoring in fixed BOT loadouts (2026-11-23).
-- School masks come from spell_template; incompatible school-only items are excluded.
START TRANSACTION;

UPDATE ai_playerbot_fixed_gear SET item_entry = 34680, item_name = 'Shattered Sun Pendant of Resolve'
WHERE phase = 0 AND class = 2 AND tab = 1 AND slot = 1 AND item_entry = 30666;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28654, item_name = 'Malefic Girdle'
WHERE phase = 0 AND class = 5 AND tab = 2 AND slot = 5 AND item_entry = 30673;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28507, item_name = 'Handwraps of Flowing Thought'
WHERE phase = 0 AND class = 5 AND tab = 2 AND slot = 9 AND item_entry = 30668;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28510, item_name = 'Spectral Band of Innervation'
WHERE phase = 0 AND class = 5 AND tab = 2 AND slot = 10 AND item_entry = 30667;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28570, item_name = 'Shadow-Cloak of Dalaran'
WHERE phase = 0 AND class = 5 AND tab = 2 AND slot = 14 AND item_entry = 30642;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28530, item_name = 'Brooch of Unquenchable Fury'
WHERE phase = 0 AND class = 7 AND tab = 0 AND slot = 1 AND item_entry = 30666;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28570, item_name = 'Shadow-Cloak of Dalaran'
WHERE phase = 0 AND class = 7 AND tab = 0 AND slot = 14 AND item_entry = 30642;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28654, item_name = 'Malefic Girdle'
WHERE phase = 0 AND class = 8 AND tab = 0 AND slot = 5 AND item_entry = 30673;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28507, item_name = 'Handwraps of Flowing Thought'
WHERE phase = 0 AND class = 8 AND tab = 0 AND slot = 9 AND item_entry = 30668;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28510, item_name = 'Spectral Band of Innervation'
WHERE phase = 0 AND class = 8 AND tab = 0 AND slot = 10 AND item_entry = 30667;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28570, item_name = 'Shadow-Cloak of Dalaran'
WHERE phase = 0 AND class = 8 AND tab = 0 AND slot = 14 AND item_entry = 30642;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28530, item_name = 'Brooch of Unquenchable Fury'
WHERE phase = 0 AND class = 8 AND tab = 1 AND slot = 1 AND item_entry = 30666;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28507, item_name = 'Handwraps of Flowing Thought'
WHERE phase = 0 AND class = 8 AND tab = 1 AND slot = 9 AND item_entry = 30668;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28510, item_name = 'Spectral Band of Innervation'
WHERE phase = 0 AND class = 8 AND tab = 1 AND slot = 10 AND item_entry = 30667;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28570, item_name = 'Shadow-Cloak of Dalaran'
WHERE phase = 0 AND class = 8 AND tab = 1 AND slot = 14 AND item_entry = 30642;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28530, item_name = 'Brooch of Unquenchable Fury'
WHERE phase = 0 AND class = 8 AND tab = 2 AND slot = 1 AND item_entry = 30666;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28654, item_name = 'Malefic Girdle'
WHERE phase = 0 AND class = 8 AND tab = 2 AND slot = 5 AND item_entry = 30673;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28510, item_name = 'Spectral Band of Innervation'
WHERE phase = 0 AND class = 8 AND tab = 2 AND slot = 11 AND item_entry = 30667;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28570, item_name = 'Shadow-Cloak of Dalaran'
WHERE phase = 0 AND class = 8 AND tab = 2 AND slot = 14 AND item_entry = 30642;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28654, item_name = 'Malefic Girdle'
WHERE phase = 0 AND class = 9 AND tab = 0 AND slot = 5 AND item_entry = 30673;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28507, item_name = 'Handwraps of Flowing Thought'
WHERE phase = 0 AND class = 9 AND tab = 0 AND slot = 9 AND item_entry = 30668;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28510, item_name = 'Spectral Band of Innervation'
WHERE phase = 0 AND class = 9 AND tab = 0 AND slot = 10 AND item_entry = 30667;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28570, item_name = 'Shadow-Cloak of Dalaran'
WHERE phase = 0 AND class = 9 AND tab = 0 AND slot = 14 AND item_entry = 30642;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28654, item_name = 'Malefic Girdle'
WHERE phase = 0 AND class = 9 AND tab = 1 AND slot = 5 AND item_entry = 30673;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28507, item_name = 'Handwraps of Flowing Thought'
WHERE phase = 0 AND class = 9 AND tab = 1 AND slot = 9 AND item_entry = 30668;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28510, item_name = 'Spectral Band of Innervation'
WHERE phase = 0 AND class = 9 AND tab = 1 AND slot = 10 AND item_entry = 30667;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28570, item_name = 'Shadow-Cloak of Dalaran'
WHERE phase = 0 AND class = 9 AND tab = 1 AND slot = 14 AND item_entry = 30642;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28654, item_name = 'Malefic Girdle'
WHERE phase = 0 AND class = 9 AND tab = 2 AND slot = 5 AND item_entry = 30673;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28507, item_name = 'Handwraps of Flowing Thought'
WHERE phase = 0 AND class = 9 AND tab = 2 AND slot = 9 AND item_entry = 30668;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28510, item_name = 'Spectral Band of Innervation'
WHERE phase = 0 AND class = 9 AND tab = 2 AND slot = 10 AND item_entry = 30667;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28570, item_name = 'Shadow-Cloak of Dalaran'
WHERE phase = 0 AND class = 9 AND tab = 2 AND slot = 14 AND item_entry = 30642;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28510, item_name = 'Spectral Band of Innervation'
WHERE phase = 0 AND class = 11 AND tab = 0 AND slot = 11 AND item_entry = 30667;
UPDATE ai_playerbot_fixed_gear SET item_entry = 28570, item_name = 'Shadow-Cloak of Dalaran'
WHERE phase = 0 AND class = 11 AND tab = 0 AND slot = 14 AND item_entry = 30642;
UPDATE ai_playerbot_fixed_gear SET item_entry = 33291, item_name = 'Voodoo-woven Belt'
WHERE phase = 1 AND class = 8 AND tab = 0 AND slot = 5 AND item_entry = 30020;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30067, item_name = 'Velvet Boots of the Guardian'
WHERE phase = 1 AND class = 8 AND tab = 0 AND slot = 7 AND item_entry = 30050;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30067, item_name = 'Velvet Boots of the Guardian'
WHERE phase = 1 AND class = 8 AND tab = 1 AND slot = 7 AND item_entry = 30050;
UPDATE ai_playerbot_fixed_gear SET item_entry = 30067, item_name = 'Velvet Boots of the Guardian'
WHERE phase = 1 AND class = 8 AND tab = 2 AND slot = 7 AND item_entry = 30050;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34947, item_name = 'Blue''s Greaves of the Righteous Guardian'
WHERE phase = 2 AND class = 2 AND tab = 1 AND slot = 7 AND item_entry = 32245;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34010, item_name = 'Pepe''s Shroud of Pacification'
WHERE phase = 2 AND class = 2 AND tab = 1 AND slot = 14 AND item_entry = 32590;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32349, item_name = 'Translucent Spellthread Necklace'
WHERE phase = 2 AND class = 7 AND tab = 0 AND slot = 1 AND item_entry = 32589;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32331, item_name = 'Cloak of the Illidari Council'
WHERE phase = 2 AND class = 7 AND tab = 0 AND slot = 14 AND item_entry = 32590;
UPDATE ai_playerbot_fixed_gear SET item_entry = 35290, item_name = 'Sin''dorei Pendant of Conquest'
WHERE phase = 2 AND class = 8 AND tab = 0 AND slot = 1 AND item_entry = 32589;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32270, item_name = 'Focused Mana Bindings'
WHERE phase = 2 AND class = 8 AND tab = 0 AND slot = 8 AND item_entry = 30870;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32331, item_name = 'Cloak of the Illidari Council'
WHERE phase = 2 AND class = 8 AND tab = 0 AND slot = 14 AND item_entry = 32590;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34917, item_name = 'Shroud of the Lore`nial'
WHERE phase = 2 AND class = 8 AND tab = 1 AND slot = 4 AND item_entry = 34936;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32331, item_name = 'Cloak of the Illidari Council'
WHERE phase = 2 AND class = 8 AND tab = 1 AND slot = 14 AND item_entry = 32590;
UPDATE ai_playerbot_fixed_gear SET item_entry = 34917, item_name = 'Shroud of the Lore`nial'
WHERE phase = 2 AND class = 8 AND tab = 2 AND slot = 4 AND item_entry = 34936;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32331, item_name = 'Cloak of the Illidari Council'
WHERE phase = 2 AND class = 8 AND tab = 2 AND slot = 14 AND item_entry = 32590;
UPDATE ai_playerbot_fixed_gear SET item_entry = 32331, item_name = 'Cloak of the Illidari Council'
WHERE phase = 2 AND class = 11 AND tab = 0 AND slot = 14 AND item_entry = 32590;
-- 2026-11-28: phase-0 protection paladins use a spell-damage tank weapon.
-- Shard of the Virtuous is a healing mace; Crystalforged Sword keeps ilvl 115
-- and provides 121 spell damage, 30 stamina and 11 block rating.
UPDATE ai_playerbot_fixed_gear SET item_entry = 32660, item_name = 'Crystalforged Sword'
WHERE phase = 0 AND class = 2 AND tab = 1 AND slot = 15 AND item_entry = 28522;
-- 2026-11-29: repair the level-128 bear template's caster helm and low-armor staff.
-- These established bear items retain the existing two-piece Malorne set.
UPDATE ai_playerbot_fixed_gear SET item_entry = 32088, item_name = 'Cowl of Beastly Rage'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 0 AND item_entry = 33972;
UPDATE ai_playerbot_fixed_gear SET item_entry = 29171, item_name = 'Earthwarden'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 15 AND item_entry = 27757;
-- 2026-11-29: prescribed four-piece Malorne bear loadout (head/shoulders/hands/legs).
-- Supersedes the two-piece configuration above; retain the high-armor chest.
UPDATE ai_playerbot_fixed_gear SET item_entry = 29098, item_name = 'Stag-Helm of Malorne'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 0 AND item_entry IN (33972, 32088);
UPDATE ai_playerbot_fixed_gear SET item_entry = 29100, item_name = 'Mantle of Malorne'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 2 AND item_entry = 33300;
-- 2026-12-01: phase-2 Fury retains dual wield instead of the Arms polearm.
-- Guard the pair together so custom main/offhand choices remain untouched.
UPDATE ai_playerbot_fixed_gear AS mainhand
JOIN ai_playerbot_fixed_gear AS offhand
  ON offhand.phase = mainhand.phase AND offhand.class = mainhand.class
 AND offhand.tab = mainhand.tab AND offhand.slot = 16
SET mainhand.item_entry = 32236, mainhand.item_name = 'Rising Tide',
    offhand.item_entry = 30881, offhand.item_name = 'Blade of Infamy'
WHERE mainhand.phase = 2 AND mainhand.class = 1 AND mainhand.tab = 1
  AND mainhand.slot = 15 AND mainhand.item_entry = 32248
  AND offhand.item_entry = 0;
-- 2026-12-01: Protection warriors cannot equip the shaman relic installed above.
UPDATE ai_playerbot_fixed_gear
SET item_entry = 28772, item_name = 'Sunfury Bow of the Phoenix'
WHERE phase = 1 AND class = 1 AND tab = 2 AND slot = 17
  AND item_entry = 30023;
COMMIT;
