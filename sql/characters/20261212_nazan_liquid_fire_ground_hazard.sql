-- Target: characters. Requires 20261204_ground_hazard_table.sql.
-- Apply this schema upgrade before using the GameObject-aware runtime reader.
-- Preserve creature rules as source_type=0 and distinguish identical creature /
-- GameObject entries in the primary key. Repeating this upgrade is a no-op.
SET @playerbot_ground_source_sql = IF(
  (SELECT COUNT(*) FROM information_schema.COLUMNS
   WHERE TABLE_SCHEMA=DATABASE() AND TABLE_NAME='ai_playerbot_ground_hazard'
     AND COLUMN_NAME='source_type')=0,
  'ALTER TABLE ai_playerbot_ground_hazard ADD COLUMN source_type TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT ''0=creature, 1=gameobject'' AFTER entry, DROP PRIMARY KEY, ADD PRIMARY KEY (map,source_type,entry)',
  'SELECT 1');
PREPARE playerbot_ground_source_stmt FROM @playerbot_ground_source_sql;
EXECUTE playerbot_ground_source_stmt;
DEALLOCATE PREPARE playerbot_ground_source_stmt;

-- Nazan fireballs cause their victim to summon Liquid Fire trap GameObjects.
-- The actual damage is Blaze (23972 normal / 32492 heroic), not the fireball.
-- Derive the 5 yd / 3 yd damage radii from SpellRadius indices 8 / 15.
-- All roles, including tanks, leave these fields through shared hazard movement.
-- Only add missing rows; preserve existing operator values and ignore/prio.
START TRANSACTION;
INSERT IGNORE INTO `ai_playerbot_ground_hazard`
  (`map`,`source_type`,`entry`,`spell`,`radius`,`required_aura`,`scan_range`,
   `warning`,`avoid`,`dodge_roles`,`enabled`,`note`)
VALUES
  (543,1,180125,23972,0,0,40,0,1,0,1,'Nazan normal Liquid Fire trap: Blaze'),
  (543,1,182533,32492,0,0,40,0,1,0,1,'Nazan heroic Liquid Fire trap: Blaze');
COMMIT;
