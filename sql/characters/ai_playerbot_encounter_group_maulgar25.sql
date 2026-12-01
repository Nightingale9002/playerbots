-- Target: characters. Requires ai_playerbot_encounter_group.sql table.
-- Replace ONLY the old draft class/healer quotas. Keep operator points/names.
-- Idempotent, four bounded updates; no cloud execution implied.
UPDATE ai_playerbot_encounter_group SET composition='1:1,2:1,11:1',healers=2
WHERE map=565 AND encounter_entry=18831 AND group_index=0
  AND targets='18831' AND composition='1:1,5:2' AND healers=2;
UPDATE ai_playerbot_encounter_group SET composition='8:1,5:1,7:1',healers=2
WHERE map=565 AND encounter_entry=18831 AND group_index=1
  AND targets='18832' AND composition='8:1,5:2' AND healers=2;
UPDATE ai_playerbot_encounter_group SET composition='3:1,9:1,7:1',healers=1
WHERE map=565 AND encounter_entry=18831 AND group_index=2
  AND targets='18835' AND composition='3:1,9:1,5:1' AND healers=1;
UPDATE ai_playerbot_encounter_group SET composition='1:2,2:1,3:2,4:1,5:2,7:3,8:1,9:3,11:1',healers=2
WHERE map=565 AND encounter_entry=18831 AND group_index=3
  AND targets='18836,18834' AND composition='1:1,9:1,5:3' AND healers=3;
