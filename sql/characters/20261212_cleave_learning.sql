-- Target: characters. No prerequisites besides the characters database.
-- Empty initially: only actual player deaths to frontal cleave damage teach it.
-- Exact map ID, including 0 (Eastern Kingdoms); 0 is NOT a wildcard here.
-- Replaying this migration preserves every learned row. No target flags touched.
CREATE TABLE IF NOT EXISTS `ai_playerbot_cleave` (
  `map` SMALLINT UNSIGNED NOT NULL,
  `entry` INT UNSIGNED NOT NULL,
  `spell` INT UNSIGNED NOT NULL,
  PRIMARY KEY (`map`,`entry`,`spell`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
