-- Character database (tbccharacters; use the isolated character schema in trials).
-- Prerequisite: ai_playerbot_encounter_tactics and ai_playerbot_encounter_cooldown
-- from 247_20261115_blackheart_continuous_spread.sql.
--
-- Vexallus (585/24744): normal Chain Lightning 44318 has three targets and a
-- 10-yard center-to-center jump. The existing tactical spread planner places
-- ranged/healer players at least 11 yards from other planned party players,
-- preserving its healing coverage, working range, LOS and path constraints.
-- Movement arrival tolerance is 0.25 yards per moving endpoint. Pets and the
-- fixed tank/melee pair are not repositioned by this rule; it does not promise
-- zero chain jumps while moving or through a pet. Spell values are unchanged.
--
-- Seed only: an existing (585,24744) row, including a disabled or hand-tuned one,
-- is preserved. EncounterTactics.h -> For() reads enabled rows every five seconds.
INSERT IGNORE INTO `ai_playerbot_encounter_tactics`
 (`map`,`boss_entry`,`ranged_boss_distance`,`separation`,`prefer_wall`,`heal_floor`,`opening_cooldowns`,`enabled`)
VALUES (585,24744,0,11,0,0,0,1);

SELECT `map`,`boss_entry`,`ranged_boss_distance`,`separation`,`prefer_wall`,
       `heal_floor`,`opening_cooldowns`,`enabled`
  FROM `ai_playerbot_encounter_tactics`
 WHERE `map`=585 AND `boss_entry`=24744;
