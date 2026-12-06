-- Target: world (`tbcmangos`). 2026-12-06 站长口径：**只改沙塔斯门**，其他法师传送门保持原样。
--   1) 两个阵营都可以用 —— `gameobject_template.faction` 改为 35：
--      DBC FactionTemplate 35 = factionGroupMask 0 / friendGroupMask 0x1(任意玩家) / enemyGroupMask 0，
--      原值 1（Alliance）/1610（Horde）都只对单阵营友好；
--   2) 开门法师离开地图后仍然可用 —— `spellcaster.partyOnly`（列 data2）改为 0：
--      `GameObject::Use()` 的 partyOnly 分支要求 `user->IsInGroup(GetOwner())`，
--      而 `GameObject::GetOwner()` 是 `ObjectAccessor::GetUnit()`，法师不在本图就解析为空并直接 return。
-- 只覆盖沙塔斯传送门 GO：
--   184594 = `Portal: Shattrath`(35717，2.4.3 法师学的那个)
--   183384 = `Portal: Shattrath`(33691，同级旧编号，保守一起改)
-- 幂等：重跑零变更。
UPDATE `gameobject_template`
   SET `data2` = 0, `faction` = 35
 WHERE `entry` IN (183384,184594);
