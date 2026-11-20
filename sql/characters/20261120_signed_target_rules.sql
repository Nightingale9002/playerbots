-- Target: characters. Requires ai_playerbot_priority_target baseline.
-- Signed priority and independent output-only threat exemption. No world writes.
ALTER TABLE ai_playerbot_priority_target MODIFY priority TINYINT NOT NULL;
SET @add_threat = (SELECT COUNT(*)=0 FROM information_schema.columns
  WHERE table_schema=DATABASE() AND table_name='ai_playerbot_priority_target' AND column_name='no_threat_wait');
SET @ddl = IF(@add_threat,
  'ALTER TABLE ai_playerbot_priority_target ADD no_threat_wait TINYINT UNSIGNED NOT NULL DEFAULT 0', 'SELECT 1');
PREPARE target_rule_ddl FROM @ddl;
EXECUTE target_rule_ddl;
DEALLOCATE PREPARE target_rule_ddl;
-- Retired rank 6 remains rank 5 for selection; retain its explicit old exemption.
UPDATE ai_playerbot_priority_target SET priority=5,no_threat_wait=1 WHERE priority=6;
-- First structural migration only: preserve later hand-tuned switches on replay.
-- Local 2026-11-20 audit: these six configured prio5 normal entries were exempt.
UPDATE ai_playerbot_priority_target SET no_threat_wait=1
WHERE @add_threat AND entry IN (19226,20343,20478,20664,21395,21609);
-- Curator flare hardcode included the base entry 17096 and its three variants.
INSERT INTO ai_playerbot_priority_target (entry,priority,source,reason,no_threat_wait)
SELECT 17096,0,'manual','Curator flare: migrated threat exemption',1 WHERE @add_threat
ON DUPLICATE KEY UPDATE no_threat_wait=1;
INSERT INTO ai_playerbot_priority_target (entry,priority,source,reason,no_threat_wait)
SELECT 19781,0,'manual','Curator flare: migrated threat exemption',1 WHERE @add_threat
ON DUPLICATE KEY UPDATE no_threat_wait=1;
INSERT INTO ai_playerbot_priority_target (entry,priority,source,reason,no_threat_wait)
SELECT 19782,0,'manual','Curator flare: migrated threat exemption',1 WHERE @add_threat
ON DUPLICATE KEY UPDATE no_threat_wait=1;
INSERT INTO ai_playerbot_priority_target (entry,priority,source,reason,no_threat_wait)
SELECT 19783,0,'manual','Curator flare: migrated threat exemption',1 WHERE @add_threat
ON DUPLICATE KEY UPDATE no_threat_wait=1;
-- Preserve Aran's existing rank/source/reason; default rank 2 only if absent.
INSERT INTO ai_playerbot_priority_target (entry,priority,source,reason,no_threat_wait)
VALUES (16524,2,'manual','Shade of Aran: output ignores threat waiting',1)
ON DUPLICATE KEY UPDATE no_threat_wait=1;
-- Imp is excluded only from active tank duties; other Terestian entries untouched.
INSERT INTO ai_playerbot_priority_target (entry,priority,source,reason,no_threat_wait)
VALUES (17267,-1,'manual','Fiendish Imp: tanks do not actively engage',0)
ON DUPLICATE KEY UPDATE priority=-1;
