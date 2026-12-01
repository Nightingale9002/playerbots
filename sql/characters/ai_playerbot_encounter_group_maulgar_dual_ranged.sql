-- Target: characters. Requires encounter_group and the canonical 25-player quotas.
-- Exchange one raid warlock with Kiggler's hunter; preserve 25 players, seven
-- healers, operator coordinates and target order. All three hunters provide MD.
-- Unknown/custom compositions are deliberately left for operator review.
START TRANSACTION;
UPDATE ai_playerbot_encounter_group a
JOIN ai_playerbot_encounter_group b ON b.map=a.map AND b.encounter_entry=a.encounter_entry AND b.group_index=3
SET a.composition='9:2,7:1',b.composition='1:2,2:1,3:3,4:1,5:2,7:3,8:1,9:2,11:1'
WHERE a.map=565 AND a.encounter_entry=18831 AND a.group_index=2
  AND a.targets='18835' AND a.healers=1 AND a.composition='3:1,9:1,7:1'
  AND b.targets='18836,18834' AND b.healers=2 AND b.composition='1:2,2:1,3:2,4:1,5:2,7:3,8:1,9:3,11:1';
COMMIT;
