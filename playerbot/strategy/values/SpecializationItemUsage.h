#pragma once

// [2026-11-06] 专精退休装备判定（**只有声明**，实现见 strategy/values/ItemUsageValue.cpp）。
//
// 为什么单开一个只含前向声明的小头：
//   ItemVisitors.h（FindItemUsageVisitor）和 EquipAction.cpp 都要调用这两个判别，而
//   ItemVisitors.h 已经 include 了 values/ItemUsageValue.h；把声明放在这里可以避免
//   ItemUsageValue.cpp ↔ ItemVisitors.h 的循环包含（实现仍留在现有 ItemUsageValue.cpp，
//   不新增 cpp）。
//
// 语义（与 BotSpecialization 的写入端一致）：
//   · 退休标记是 **每件实物 GUID**（事件名 "specRetired:<itemGuid>"），不是 item entry：
//     同 entry 的新掉落/新购买物件不算退休，不能被整批封掉或删除。
//   · 只有装备（weapon/armor）会退休；材料/消耗品/任务物品直接返回 false。
//   · 只读 RandomPlayerbotMgr 的事件缓存；世界线程调用。

class Player;
class Item;

namespace ai
{
    class ItemQualifier;

    // 该实物是否已被某次专精切换标记为"旧专精装备、退休"。
    bool IsRetiredSpecializationItem(Player* bot, Item* item);

    // 玩家所有与 qualifier 完全相同的实物里，是否**至少匹配一件且全部退休**。
    //   零匹配（普通物品/不是装备）返回 false；
    //   退休 + 未退休混在同一 qualifier 下返回 false（不能整组封，退休只按实物 GUID）。
    bool HasOnlyRetiredSpecializationItems(Player* bot, ItemQualifier const& qualifier);
}
