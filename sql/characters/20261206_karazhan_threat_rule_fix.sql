-- Target: characters. 2026-12-06 站长确认（卡拉赞莫罗斯 DPS 停手排查）：
--   `ai_playerbot_threat_rule` 的“第 2 个合格存活坦克”基准是给仇恨打击类机制用的；
--   Moroes(532/15687) 没有这种机制，配成 tank_rank=2 会让 DPS 仇恨被压在副坦（几乎不涨）
--   的威胁线下，整场反复 hold（[THREAT-GATE] ranked_ceiling=1 hold=1）；Skeletal Usher(532/16471)
--   是小怪，同样不该用第 2 坦克基准。
--   代码按 `WHERE tank_rank>0` 读取规则，因此把 tank_rank 置 0 即停用；保留行与 note 便于追溯。
--   幂等：只改这两行，重跑零变更。
UPDATE ai_playerbot_threat_rule
   SET tank_rank = 0
 WHERE map = 532 AND entry IN (15687, 16471);
