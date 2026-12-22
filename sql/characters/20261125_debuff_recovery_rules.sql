-- Target: local/production character database, not the world database.
-- Standalone static schema + explicit whitelist; no existing tables required.
-- Re-running preserves every configured threshold, action mask and enabled flag.
-- Runtime refresh: DebuffRecovery.h -> Rules(), 5 seconds; no .reload required.
CREATE TABLE IF NOT EXISTS `ai_playerbot_debuff_recovery_rule` (
  `map` SMALLINT UNSIGNED NOT NULL,
  `boss_entry` MEDIUMINT UNSIGNED NOT NULL,
  `debuff_spell` MEDIUMINT UNSIGNED NOT NULL,
  `min_stacks` TINYINT UNSIGNED NOT NULL DEFAULT 1,
  `action_mask` TINYINT UNSIGNED NOT NULL,
  `enabled` TINYINT UNSIGNED NOT NULL DEFAULT 1,
  PRIMARY KEY (`map`,`boss_entry`,`debuff_spell`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- Fixed action priority: self Stoneform (1), self Divine Shield (2),
-- self Ice Block (4), another party member's Blessing of Protection (8).
-- The mask permits an attempt, not a forced removal: native school, mechanic,
-- dispel, learned-spell, cooldown, Forbearance and CheckCast rules still apply.
-- BoP cannot clear magic-school auras and is excluded for tanks/current victim.
-- Garrote 37066: physical bleed. Stoneform's native boost 20612 grants bleed
-- immunity; the 20594 parent spell alone does not describe its full capability.
-- Illhoof player debuff is Sacrifice 30115 (Shadow), not chain visual 30206.
-- Energy Feedback 44335: Arcane, stack cap 99. Threshold 3 is an initial tuning
-- value pending encounter testing; only self Divine Shield / Ice Block qualify.
INSERT IGNORE INTO `ai_playerbot_debuff_recovery_rule`
  (`map`,`boss_entry`,`debuff_spell`,`min_stacks`,`action_mask`,`enabled`) VALUES
  (532,15687,37066,1,15,1),
  (532,15688,30115,1,6,1),
-- Morogrim Watery Grave (all four destinations), self Divine Shield / Ice Block only.
  (548,21213,37850,1,6,1),
  (548,21213,38023,1,6,1),
  (548,21213,38024,1,6,1),
  (548,21213,38025,1,6,1),
  (585,24744,44335,3,6,1);
