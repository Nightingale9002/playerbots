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
-- be healers; the first `healers` slots of the composition are the healer slots.
--
-- Draft seed for the Maulgar council (map 565, leader 18831). The class
-- composition, healer counts and gather points are a starting point only and must
-- be confirmed by the operator before they are relied on. Nothing reads this
-- table at runtime yet: the loader caches it and no fight consults it.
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

-- Idempotent seed: re-applying the file refreshes these four draft rows instead of
-- failing on the primary key. Operator edits to other encounters are left alone.
INSERT INTO `ai_playerbot_encounter_group`
  (`map`,`encounter_entry`,`group_index`,`name`,`point_x`,`point_y`,`point_z`,`targets`,`composition`,`healers`)
VALUES
  (565, 18831, 0, 'maintank',  71.331444, 144.816345,  -7.409648, '18831',         '1:1,5:2',   2),
  (565, 18831, 1, 'magetank', 123.105133, 156.056229, -14.558911, '18832',         '8:1,5:2',   2),
  (565, 18831, 2, 'kiggler',  115.574135, 223.623779,  -5.390577, '18835',         '3:1,9:1,5:1', 1),
  (565, 18831, 3, 'raid',     100.404694, 191.284119, -10.986024, '18836,18834',   '1:1,9:1,5:3', 3)
ON DUPLICATE KEY UPDATE
  `name`=VALUES(`name`),
  `point_x`=VALUES(`point_x`),
  `point_y`=VALUES(`point_y`),
  `point_z`=VALUES(`point_z`),
  `targets`=VALUES(`targets`),
  `composition`=VALUES(`composition`),
  `healers`=VALUES(`healers`);
