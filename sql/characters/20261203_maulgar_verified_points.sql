-- Target: tbccharacters. Requires ai_playerbot_encounter_group.
-- Prefer the receiving/raid anchors used by the 2026-12-02 19:26 local fight.
-- Only replace the two obsolete seed coordinates; retain operator edits,
-- composition, healers, targets, and all priority/ignore rows. Idempotent.
UPDATE ai_playerbot_encounter_group
SET point_x=95.331,point_y=144.816,point_z=-10.724
WHERE map=565 AND encounter_entry=18831 AND group_index=0
  AND ABS(point_x-71.331444)<0.001 AND ABS(point_y-144.816345)<0.001
  AND ABS(point_z+7.409648)<0.001;

UPDATE ai_playerbot_encounter_group
SET point_x=98.874,point_y=194.980,point_z=-10.811
WHERE map=565 AND encounter_entry=18831 AND group_index=3
  AND ABS(point_x-100.404694)<0.001 AND ABS(point_y-191.284119)<0.001
  AND ABS(point_z+10.986024)<0.001;
