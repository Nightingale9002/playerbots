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
