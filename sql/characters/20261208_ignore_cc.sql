-- Target: characters. Requires ai_playerbot_priority_target.ignore_mode.
-- Control (256) extends the existing mask beyond TINYINT. Preserve all rows,
-- priorities and mask values; this migration adds no creature-specific rule.
SET @widen_ignore = (SELECT COUNT(*) FROM information_schema.columns
  WHERE table_schema=DATABASE() AND table_name='ai_playerbot_priority_target'
    AND column_name='ignore_mode' AND data_type='tinyint');
SET @ignore_cc_ddl = IF(@widen_ignore,
  'ALTER TABLE ai_playerbot_priority_target MODIFY COLUMN ignore_mode SMALLINT UNSIGNED NOT NULL DEFAULT 0',
  'SELECT 1');
PREPARE ignore_cc_ddl FROM @ignore_cc_ddl;
EXECUTE ignore_cc_ddl;
DEALLOCATE PREPARE ignore_cc_ddl;
