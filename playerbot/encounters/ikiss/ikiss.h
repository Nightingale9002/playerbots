#pragma once

// [2026-12-11 站长口径] 塞泰克大厅尾王（Talon King Ikiss，map 556 / entry 18473）柱子跑位。
//   模型：开怪后从 Boss 当前位置向四周打射线，短的命中点 = 柱子正面；每根柱子周围取 8 个槽位点；
//   每个 bot 取离自己最近的那根柱子，平时站在"当前能看见 Boss"的槽位上；
//   Boss 开始读魔爆术时，走到本柱最近一个"被挡住视线"的槽位，读完回原槽；
//   若自己当前槽被挡（Boss 闪现），临时找一次最近的可见槽。
//   判定全部用运行时 LOS 计算，不存柱子圆心/半径，不建表。

#include "playerbot/playerbot.h"
#include "playerbot/PlayerbotAI.h"
#include "Entities/Creature.h"
#include "Maps/Map.h"
#include <map>
#include <mutex>
#include <vector>

namespace ai::ikiss
{
    constexpr uint32 MapId = 556;
    constexpr uint32 Boss = 18473;
    constexpr uint32 ArcaneExplosion = 38197;
    constexpr uint32 ArcaneExplosionHeroic = 40425;

    struct Point { float x, y, z; };

    struct Pillar
    {
        Point front{};                 // 柱子圆心（射线近/远表面拟合）
        float radius = 0.f;            // 柱子半径
        std::vector<Point> slots;      // 绕圆心的 8 个槽位点（半径 r+1.5）
    };

    struct BotState
    {
        unsigned pillar = 0;
        Point stand{};
        bool hasStand = false;
        uint32 lastCheck = 0;          // 上次可见性重算（ms）
        uint32 lastMove = 0;           // 上次移动（ms）
        bool hiding = false;           // 是否正在躲魔爆
        uint32 lastLog = 0;
    };

    // 一次扫描得到的柱子集合（按副本实例 + Boss guid 缓存）
    void EnsurePillars(Player* bot, Creature* boss);
    // 每 tick 调用；返回 true 表示本模块接管了这一帧（移动，或奥爆窗口内整帧停手）。
    //   [2026-12-11 站长口径] 准入按"队伍在打这个 Boss"判定，不要求 bot 自己有敌对 victim
    //   （治疗常态没有）；躲藏期间不施法、不输出。
    bool Tick(PlayerbotAI* ai);
    void Forget(uint32 botGuid);
}
