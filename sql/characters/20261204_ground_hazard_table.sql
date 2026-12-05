-- Target: characters. Bot hazard registry, independent of any other bot table.
--
-- One table expresses both halves of "summoned thing is dangerous":
--   avoid=1 : the summon / its aura is a damage zone the bot must leave. The
--             radius may be explicit or derived from the spell's SchoolDamage
--             effect (radius=0). dodge_roles limits who has to leave
--             (0=everyone; bits 1=tank 2=melee 4=ranged 8=healer).
--   avoid=0 : the summon is known but must NOT be avoided - it is a kill target
--             (Mennu's three destructible totems) or a soak. Such rows never
--             register a dodge, and they suppress the generic "self aura damage
--             circle" inference for that entry/spell.
--
-- Read by playerbot/GroundHazardRules.h every 5 s; missing table keeps the
-- previous (empty) snapshot, so an un-migrated database only loses these rows.
CREATE TABLE IF NOT EXISTS `ai_playerbot_ground_hazard` (
  `map` SMALLINT UNSIGNED NOT NULL DEFAULT 0 COMMENT '0 = every map',
  `entry` INT UNSIGNED NOT NULL COMMENT 'summoned creature entry',
  `spell` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'damage spell; 0 = any radius source',
  `radius` FLOAT NOT NULL DEFAULT 0 COMMENT '0 = derive from spell SchoolDamage radius',
  `required_aura` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'hazard only while the summon has this aura',
  `scan_range` FLOAT NOT NULL DEFAULT 40 COMMENT 'detection radius around the bot',
  `warning` TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT '0=none 1=aura-expiry',
  `avoid` TINYINT UNSIGNED NOT NULL DEFAULT 1 COMMENT '1=dodge it, 0=known but stay',
  `dodge_roles` TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT '0=all; 1 tank 2 melee 4 ranged 8 healer',
  `enabled` TINYINT UNSIGNED NOT NULL DEFAULT 1,
  `note` VARCHAR(255) NOT NULL DEFAULT '',
  PRIMARY KEY (`map`,`entry`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

START TRANSACTION;
INSERT INTO `ai_playerbot_ground_hazard`
  (`map`,`entry`,`spell`,`radius`,`required_aura`,`scan_range`,`warning`,`avoid`,`dodge_roles`,`enabled`,`note`)
VALUES
  -- 27810 Shadow Fissure summons 16129; the fissure itself deals the damage.
  (0,16129,0,8,0,40,0,1,0,1,'Shadow Fissure: 8 yd ground dot'),
  -- Prince Malchezaar's infernals arm on landing; 30860 Hellfire is the zone.
  (532,17646,30860,0,0,80,0,1,0,1,'Netherspite/Prince infernal Hellfire'),
  -- Mennu's Corrupted Nova Totem: 33132 Fire Nova, 15 yd, detonates 8 s after
  -- spawn and is removed 1.4 s later. Native death prevention = unkillable, so
  -- it is avoided, never attacked (see 20261204_mennu_totem_priority.sql).
  (547,18179,33132,0,0,40,0,1,0,1,'Mennu Corrupted Nova Totem: dodge the blast'),
  -- The three destructible Mennu totems are kill targets, not dodge zones:
  -- avoid=0 keeps the generic self-aura inference from pushing DPS away.
  (547,18176,0,0,0,40,0,0,0,1,'Mennu Earthgrab: kill, do not dodge'),
  (547,18177,0,0,0,40,0,0,0,1,'Mennu Stoneskin: kill, do not dodge'),
  (547,20208,34978,0,0,40,0,0,0,1,'Mennu Healing Ward: kill, do not dodge')
ON DUPLICATE KEY UPDATE
  `spell`=VALUES(`spell`),`radius`=VALUES(`radius`),`required_aura`=VALUES(`required_aura`),
  `scan_range`=VALUES(`scan_range`),`warning`=VALUES(`warning`),`avoid`=VALUES(`avoid`),
  `dodge_roles`=VALUES(`dodge_roles`),`enabled`=VALUES(`enabled`),`note`=VALUES(`note`);
COMMIT;

-- Acceptance: 6 rows; only 18179/16129/17646 have avoid=1.
SELECT `map`,`entry`,`spell`,`radius`,`avoid`,`dodge_roles`,`enabled` FROM `ai_playerbot_ground_hazard`
 ORDER BY `map`,`entry`;
