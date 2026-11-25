-- Target: character database; requires 20261125_debuff_recovery_rules.sql.
-- Feedback collectors take two sparks, then use a learned native self-cleanse.
-- Keep existing enabled state and every pre-existing action permission.
INSERT IGNORE INTO `ai_playerbot_debuff_recovery_rule`
  (`map`,`boss_entry`,`debuff_spell`,`min_stacks`,`action_mask`,`enabled`) VALUES
  (585,24744,44335,2,22,1);

UPDATE `ai_playerbot_debuff_recovery_rule`
SET `min_stacks`=2, `action_mask`=`action_mask` | 16
WHERE `map`=585 AND `boss_entry`=24744 AND `debuff_spell`=44335
  AND (`min_stacks`<>2 OR (`action_mask` & 16)=0);
