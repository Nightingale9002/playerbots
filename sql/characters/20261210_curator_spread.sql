-- [2026-12-10 站长口径] min_separation = **实际连锁距离**（代码会 +1 阈值、再按两名玩家的体积半径加宽）。
--   馆长 Astral Flare 30235 的实际跳距 = 10 码（SpellTargetMgr::GetJumpRadius）。
-- 目标库：tbccharacters；幂等（只把该行改到目标值，重跑不变）。
UPDATE `ai_playerbot_spread_rule`
   SET `min_separation` = 10
 WHERE `map` = 532 AND `boss_entry` = 15691 AND `layout` = 'local';

SELECT `map`,`boss_entry`,`layout`,`min_separation`,`bounce_distance`,`preferred_radius`
  FROM `ai_playerbot_spread_rule`
 WHERE `map` = 532 AND `boss_entry` = 15691;
