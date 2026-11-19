-- 2026-11-19 站长批准：清理 map 555（Shadow Labyrinth / Murmur）的重复"音爆躲避"数据行。
-- 音爆跑位已归代码规则 TwoStateBand（EncounterSpreadPolicy.h → PositionRules()），
-- castavoid 不应再在 555 先接管；本脚本幂等（重复执行无副作用），只删这两行。
DELETE FROM `ai_playerbot_avoid_spell`
WHERE `map` = 555 AND `spell_id` IN (33923, 38796);
