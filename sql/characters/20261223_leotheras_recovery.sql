-- Requires 20261125_debuff_recovery_rules.sql. Native immunity checks still apply.
-- 37641 lacks the bleed mechanic. Divine Shield, Ice Block and Protection only.
INSERT IGNORE INTO ai_playerbot_debuff_recovery_rule
  (map,boss_entry,debuff_spell,min_stacks,action_mask,enabled)
VALUES (548,21215,37641,1,14,1);
