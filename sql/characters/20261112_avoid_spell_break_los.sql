-- CHARACTER database only. Upgrade an existing ai_playerbot_avoid_spell table.
-- Fresh installs obtain this column from the independent playerbot-data baseline.
-- Add only when missing; repeated execution preserves operator-set break_los values.
-- A missing base table is still an error: import the baseline first.
SET @playerbot_break_los_sql = IF(
  (SELECT COUNT(*) FROM information_schema.COLUMNS
   WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'ai_playerbot_avoid_spell'
     AND COLUMN_NAME = 'break_los') = 0,
  'ALTER TABLE ai_playerbot_avoid_spell ADD COLUMN break_los TINYINT UNSIGNED NOT NULL DEFAULT 0 AFTER note',
  'SELECT 1');
PREPARE playerbot_break_los_stmt FROM @playerbot_break_los_sql;
EXECUTE playerbot_break_los_stmt;
DEALLOCATE PREPARE playerbot_break_los_stmt;
