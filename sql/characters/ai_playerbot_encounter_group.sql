-- Encounter groups: one row per fighting group of a multi-target encounter.
--
-- A group is only a gather point plus its members, its healers, the boss entries
-- it owns (in kill order) and the class composition it was built for. A group is
-- NOT a formation: no spread, seat, ring or packing is ever derived from the
-- point, the point only says where that group walks.
--
-- Composition is `class_id:count` pairs, comma separated, and follows the client
-- class enum: 1 warrior, 2 paladin, 3 hunter, 4 rogue, 5 priest, 7 shaman,
-- 8 mage, 9 warlock, 11 druid. `healers` is how many of the composed members must
-- be healers; class and healer quotas are solved together, with no DPS fallback.
--
-- Maulgar council: 25 bots, 3 physical tanks / 7 healers / 15 DPS.
-- One mage and two warlocks have additional ranged tank duties. This table
-- supplies composition/points; native opening timing remains code-owned.
-- Fresh install only. Existing installations use the guarded migration below
-- (ai_playerbot_encounter_group_maulgar25.sql, then _maulgar_dual_ranged.sql)
-- to preserve operator edits.
CREATE TABLE IF NOT EXISTS `ai_playerbot_encounter_group` (
  `map` smallint unsigned NOT NULL,
  `encounter_entry` int unsigned NOT NULL COMMENT 'leader/primary boss of the encounter, e.g. Maulgar 18831',
  `group_index` tinyint unsigned NOT NULL,
  `name` varchar(32) NOT NULL COMMENT 'group name, e.g. maintank',
  `point_x` float NOT NULL COMMENT 'gather point, no formation is derived from it',
  `point_y` float NOT NULL,
  `point_z` float NOT NULL,
  `targets` varchar(64) NOT NULL COMMENT 'boss entries this group owns, in kill order, comma separated',
  `composition` varchar(128) NOT NULL COMMENT 'required classes as class_id:count, comma separated',
  `healers` tinyint unsigned NOT NULL COMMENT 'how many of those members must be healers',
  PRIMARY KEY (`map`,`encounter_entry`,`group_index`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8;

-- Re-running never overwrites operator rows.
INSERT IGNORE INTO `ai_playerbot_encounter_group`
  (`map`,`encounter_entry`,`group_index`,`name`,`point_x`,`point_y`,`point_z`,`targets`,`composition`,`healers`)
VALUES
  (565, 18831, 0, 'maintank',  71.331444, 144.816345,  -7.409648, '18831',         '1:1,2:1,11:1', 2),
  (565, 18831, 1, 'magetank', 123.105133, 156.056229, -14.558911, '18832',         '8:1,5:1,7:1', 2),
  (565, 18831, 2, 'kiggler',  115.574135, 223.623779,  -5.390577, '18835',         '9:2,7:1', 1),
  (565, 18831, 3, 'raid',     100.404694, 191.284119, -10.986024, '18836,18834',   '1:2,2:1,3:3,4:1,5:2,7:3,8:1,9:2,11:1', 2);
