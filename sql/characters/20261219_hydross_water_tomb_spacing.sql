-- Character database (tbccharacters).
-- Requires ai_playerbot_encounter_tactics and ai_playerbot_encounter_cooldown
-- from 247_20261115_blackheart_continuous_spread.sql.
-- Water Tomb (38235) has a 5-yard effect radius. Space ranged/healers
-- by 6 yards through the existing tactical spread planner.
INSERT IGNORE INTO `ai_playerbot_encounter_tactics`
 (`map`,`boss_entry`,`ranged_boss_distance`,`separation`,`prefer_wall`,`heal_floor`,`opening_cooldowns`,`enabled`)
VALUES (548,21216,0,6,0,0,0,1);
