-- Target: characters. Requires ai_playerbot_priority_target with ignore_mode.
-- Opt in mechanic targets while the bot is already in combat. This does not
-- change priority, ignore/role bits, threat exemptions or native attackability.
SET @add_attack_unengaged = (SELECT COUNT(*)=0 FROM information_schema.columns
  WHERE table_schema=DATABASE() AND table_name='ai_playerbot_priority_target' AND column_name='attack_unengaged');
SET @ddl = IF(@add_attack_unengaged,
  'ALTER TABLE ai_playerbot_priority_target ADD attack_unengaged TINYINT UNSIGNED NOT NULL DEFAULT 0 AFTER ignore_mode',
  'SELECT 1');
PREPARE attack_unengaged_ddl FROM @ddl;
EXECUTE attack_unengaged_ddl;
DEALLOCATE PREPARE attack_unengaged_ddl;

START TRANSACTION;
-- Seed the new permission once. Replays preserve subsequent manual changes.
-- Existing prio/ignore/no_threat_wait/source/reason values remain unchanged.
INSERT INTO ai_playerbot_priority_target (entry,priority,source,reason,attack_unengaged)
VALUES (17954,5,'manual','Naga Distiller: attack only after native activation',1),
       (17248,5,'manual','Demon Chains: attack idle sacrifice mechanic',1),
       (24675,5,'manual','Phoenix Egg: attack idle encounter mechanic',1)
ON DUPLICATE KEY UPDATE
  attack_unengaged=IF(@add_attack_unengaged,VALUES(attack_unengaged),attack_unengaged);
COMMIT;
