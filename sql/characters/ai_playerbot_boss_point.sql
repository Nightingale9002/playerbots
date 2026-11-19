-- Boss fight point: where the tank drags the boss after the pull.
-- Rows are written by the `pullhere <guid> [x y z]` console command, so a new
-- boss needs no code change. A boss without a row fights normally; its standing
-- formation is not forced and in-place spread uses the hexagonal ground packing.
CREATE TABLE IF NOT EXISTS `ai_playerbot_boss_point` (
  `map` smallint unsigned NOT NULL,
  `boss_entry` int unsigned NOT NULL,
  `x` float NOT NULL COMMENT 'boss stand point, the formation is measured from here',
  `y` float NOT NULL,
  `z` float NOT NULL,
  PRIMARY KEY (`map`,`boss_entry`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8;

-- Seed: Maiden of Virtue (Karazhan 532/16457) is pulled in place at her spawn; the
-- ring and melee seats are measured from this point. The row was written by
-- `pullhere` during the 2026-11-19 seat validation. INSERT IGNORE keeps a later
-- operator `pullhere` edit intact when this file is re-applied.
INSERT IGNORE INTO `ai_playerbot_boss_point` (`map`,`boss_entry`,`x`,`y`,`z`)
VALUES (532, 16457, -10945.9, -2103.79, 92.7942);
