-- Target: characters. Apply after 20261120_signed_target_rules.sql.
SET @add_ignore = (SELECT COUNT(*)=0 FROM information_schema.columns
  WHERE table_schema=DATABASE() AND table_name='ai_playerbot_priority_target' AND column_name='ignore_mode');
SET @ddl = IF(@add_ignore,
  'ALTER TABLE ai_playerbot_priority_target ADD ignore_mode TINYINT UNSIGNED NOT NULL DEFAULT 0 AFTER priority',
  'SELECT 1');
PREPARE target_ignore_ddl FROM @ddl;
EXECUTE target_ignore_ddl;
DEALLOCATE PREPARE target_ignore_ddl;

START TRANSACTION;
-- Flare DPS priority and tank exclusion are independent. Preserve later tuning on replay.
INSERT INTO ai_playerbot_priority_target (entry,priority,source,reason,no_threat_wait,ignore_mode)
VALUES (17096,5,'manual','Curator flare: DPS priority, tank ignore',1,1),
       (19781,5,'manual','Curator flare: DPS priority, tank ignore',1,1),
       (19782,5,'manual','Curator flare: DPS priority, tank ignore',1,1),
       (19783,5,'manual','Curator flare: DPS priority, tank ignore',1,1)
ON DUPLICATE KEY UPDATE
  ignore_mode=IF(@add_ignore OR priority=-1,1,ignore_mode),
  priority=IF(@add_ignore OR priority=-1,5,priority);

UPDATE ai_playerbot_priority_target
SET ignore_mode=GREATEST(ignore_mode,-priority), priority=0
WHERE priority IN (-2,-1);
COMMIT;
