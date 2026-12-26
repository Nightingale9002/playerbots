-- Target: characters. Requires 20261212_nazan_liquid_fire_ground_hazard.sql (source_type).
-- Spell 43444 summons this trap. Derive its 10 yd blast from 43446.
-- The periodic component follows the victim after the GO despawns.
START TRANSACTION;
INSERT IGNORE INTO `ai_playerbot_ground_hazard`
  (`map`,`source_type`,`entry`,`spell`,`radius`,`required_aura`,`scan_range`,
   `warning`,`avoid`,`dodge_roles`,`enabled`,`note`)
VALUES
  (568,1,186668,43446,0,0,40,0,1,0,1,'Malacrass Explosive Trap');
COMMIT;
