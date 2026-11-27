-- Target: characters. Requires ai_playerbot_priority_target.ignore_mode.
-- Bit 8 replaces attack_unengaged; low bits retain historical DB encoding.
-- Migrate every opt-in, preserving priority, role/threat bits and annotations.
SET @has_attack_unengaged = (SELECT COUNT(*) FROM information_schema.columns
  WHERE table_schema=DATABASE() AND table_name='ai_playerbot_priority_target' AND column_name='attack_unengaged');
SET @migrate_combat = IF(@has_attack_unengaged,
  'UPDATE ai_playerbot_priority_target SET ignore_mode=ignore_mode | 8 WHERE attack_unengaged=1',
  'SELECT 1');
PREPARE migrate_combat FROM @migrate_combat;
EXECUTE migrate_combat;
DEALLOCATE PREPARE migrate_combat;
SET @retire_combat_column = IF(@has_attack_unengaged,
  'ALTER TABLE ai_playerbot_priority_target DROP COLUMN attack_unengaged',
  'SELECT 1');
PREPARE retire_combat_column FROM @retire_combat_column;
EXECUTE retire_combat_column;
DEALLOCATE PREPARE retire_combat_column;

-- Existing encounter opt-ins have moved above. New rows need only bit 8.
-- For the new Fel Crystal rule, preserve all existing bits and priority.
INSERT INTO ai_playerbot_priority_target (entry,priority,source,reason,ignore_mode)
VALUES (24722,5,'manual','Fel Crystal: attack idle encounter mechanic',8)
ON DUPLICATE KEY UPDATE ignore_mode=ignore_mode | 8;
