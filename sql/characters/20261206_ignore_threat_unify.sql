-- Target: characters. 2026-12-06 站长口径：`no_threat_wait` 已改由 `ignore_mode` 的 Threat 位(4) 表达，
--   `attack_unengaged` 已改由 Combat 位(8) 表达；代码从本日起不再读取这两列。
--   本补丁把旧列上的值合并进 `ignore_mode`（幂等，重复执行零变更），旧列保留作历史存档、不参与判断。
--   前置：ai_playerbot_priority_target 已有 ignore_mode（缺列时本补丁跳过，不做隐式建列）。
SET @has_ignore = (SELECT COUNT(*) > 0 FROM information_schema.columns
  WHERE table_schema = DATABASE() AND table_name = 'ai_playerbot_priority_target' AND column_name = 'ignore_mode');
SET @has_ntw = (SELECT COUNT(*) > 0 FROM information_schema.columns
  WHERE table_schema = DATABASE() AND table_name = 'ai_playerbot_priority_target' AND column_name = 'no_threat_wait');
SET @has_au = (SELECT COUNT(*) > 0 FROM information_schema.columns
  WHERE table_schema = DATABASE() AND table_name = 'ai_playerbot_priority_target' AND column_name = 'attack_unengaged');

SET @sql_ntw = IF(@has_ignore AND @has_ntw,
  'UPDATE ai_playerbot_priority_target SET ignore_mode = ignore_mode | 4 WHERE no_threat_wait = 1',
  'SELECT 1');
PREPARE ntw FROM @sql_ntw; EXECUTE ntw; DEALLOCATE PREPARE ntw;

SET @sql_au = IF(@has_ignore AND @has_au,
  'UPDATE ai_playerbot_priority_target SET ignore_mode = ignore_mode | 8 WHERE attack_unengaged = 1',
  'SELECT 1');
PREPARE au FROM @sql_au; EXECUTE au; DEALLOCATE PREPARE au;
