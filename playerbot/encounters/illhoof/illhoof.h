#pragma once

// 邪蹄（特雷斯坦·邪蹄，卡拉赞 532 / 15688）—— PlayerBots 侧机制参数与判定。
// 迁移来源（2026-12-11 清点）：原先这些 entry 字面量散落在
// `strategy/DpsFsm.cpp`（ActiveEncounterFocusTarget / TryEncounterAddFocus /
// TryThreatAllowedAoe / TryDamageLayers）里，属于"裸 entry 特例"，按
// `dev/docs/PlayerBots_遭遇模块编写规范.md` 收进专属目录。
//
// 站长口径（2026-12-11）：
//   - AoE 不许再用改写 pack 计数/全局开关来表达（撤掉 `singleTargetOnly` 与
//     15688/17248 的 pack 压制，见 `dev/docs/PlayerBots_遭遇模块编写规范.md` §六）。
//   - 术士正常输出照旧，同时对场上所有目标撒种（小鬼、恶魔之链、Kil'rek、本体都可以）。
//     **这里不另写撒种目标选择器**：普通 AoE 层每个 tick 按候选中心轮转，种子在
//     "目标身上没有我的种子"时才放（`WarlockSeedThreatSafe()` 第一道门），所以中心被拒
//     或已带种子时自然顺延到下一个目标 —— 再加一套选择器就是重复造轮子，也会打断
//     已有的排序/拒绝回落 oracle（`tests/IllhoofAoeTest.py`）。
//   - 手动骷髅优先级沿用通用口径（邪蹄不再被单独屏蔽）。

#include "playerbot/PlayerbotAI.h"

namespace ai
{
namespace illhoof
{
    constexpr uint32 kMapId = 532;
    constexpr uint32 kBossEntry = 15688;        // Terestian Illhoof
    constexpr uint32 kChainEntry = 17248;       // Demon Chains
    constexpr uint32 kKilrekEntry = 17229;      // Kil'rek（小鬼，被召唤）
    constexpr uint32 kImpEntry = 17267;         // Fiendish Imp（传送门刷出）
    constexpr uint32 kSacrificeSpell = 30115;   // 献祭（被链条绑住的人身上的 debuff）

    inline bool OnMap(Unit* u)
    {
        return u && u->GetMapId() == kMapId;
    }

    inline bool IsBoss(Unit* u)
    {
        return OnMap(u) && u->GetEntry() == kBossEntry;
    }

    inline bool IsChain(Unit* u)
    {
        return OnMap(u) && u->GetEntry() == kChainEntry;
    }
}
}
