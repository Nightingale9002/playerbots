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
--   tab    talent tab; tab 3 is a role override used by druids only: 3 = feral TANK
--          (tabs 0/1/2 = balance / feral cat dps / restoration).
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
  `tab` tinyint unsigned NOT NULL COMMENT 'talent tab, 3 = druid feral TANK',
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

-- Earthwarden requires Cenarion Expedition reputation. Netherflame Belt's
-- creation spell depends on a recipe with no acquisition source in this realm.
UPDATE `ai_playerbot_fixed_gear`
SET `item_entry` = 28658, `item_name` = 'Terestian''s Stranglestaff'
WHERE `phase` = 0 AND `class` = 11 AND `tab` = 3 AND `slot` = 15 AND `item_entry` = 29171;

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

COMMIT;
