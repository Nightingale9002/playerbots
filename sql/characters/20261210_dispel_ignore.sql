-- [2026-12-10 站长口径] 驱散"不驱散"规则表（角色库，热加载 5 秒刷新，无需重启）。
--   一条规则 = 三个可选匹配条件，0/空 = 任意：
--     aura_spell   光环法术 id（来源不定的地面/环境 DoT）
--     source_entry 施加者生物 entry（能确认来源的）
--     aura_name    法术名（忽略大小写；不值得驱散的甲/减速）
--   同类规则只在 DispelPolicy.h 一处读取，不再散落在代码常量里。
-- 目标库：tbccharacters。幂等：可重复执行；已有同 id 行只更新本表字段。
CREATE TABLE IF NOT EXISTS `ai_playerbot_dispel_ignore` (
  `id` INT UNSIGNED NOT NULL,
  `enabled` TINYINT UNSIGNED NOT NULL DEFAULT 1,
  `source_entry` INT UNSIGNED NOT NULL DEFAULT 0,
  `aura_spell` INT UNSIGNED NOT NULL DEFAULT 0,
  `aura_name` VARCHAR(64) NOT NULL DEFAULT '',
  `note` VARCHAR(255) NOT NULL DEFAULT '',
  PRIMARY KEY (`id`),
  KEY `idx_enabled` (`enabled`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

INSERT INTO `ai_playerbot_dispel_ignore`
  (`id`,`enabled`,`source_entry`,`aura_spell`,`aura_name`,`note`)
VALUES
  (1, 1, 0,     30129, '',           'Charred Earth: ground DoT - walk out, do not dispel'),
  (2, 1, 23598, 43299, '',           'Amani\'shi Hatchling: Flame Buffet (stacking fire vulnerability)'),
  (3, 1, 0,     0,     'demon skin', 'warlock armor buff - dispel is wasted'),
  (4, 1, 0,     0,     'mage armor', 'mage armor buff - dispel is wasted'),
  (5, 1, 0,     0,     'frost armor','mage armor buff - dispel is wasted'),
  (6, 1, 0,     0,     'ice armor',  'mage armor buff - dispel is wasted'),
  (7, 1, 0,     0,     'wavering will','trivial self buff - dispel is wasted'),
  (8, 1, 0,     0,     'chilled',    'frost slow - damage first, dispel is wasted'),
  (9, 1, 0,     0,     'mana tap',   'warlock sustain debuff - dispel is wasted')
ON DUPLICATE KEY UPDATE
  `enabled`=VALUES(`enabled`),
  `source_entry`=VALUES(`source_entry`),
  `aura_spell`=VALUES(`aura_spell`),
  `aura_name`=VALUES(`aura_name`),
  `note`=VALUES(`note`);
