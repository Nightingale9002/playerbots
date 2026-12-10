#pragma once

// [2026-12-11 站长口径] 摩摩尔（Shadow Labyrinth 555 / 18708）音爆躲避方向。
//   只在"躲避方向/安全半径"这一层做决策，状态机与移动执行仍复用
//   EncounterPositioning.h 的两状态逻辑（不搬动共享代码，避免大改）。
//
//   判定口径（与核心一致）：
//     · 音爆命中：中心距 < 半径 + 双方 bounding radius（IsWithinDistInMap 默认含双方体积）
//     · 雷暴    ：脚本 ThunderingStorm::OnCheckTarget 用中心距，< 25 码安全
//   方向：以 Boss 为极点的极坐标方位角扫描，取"路程最短且能走出音爆半径"的方向。

#include "playerbot/playerbot.h"

namespace ai::murmur
{
    constexpr uint32 MapId = 555;
    constexpr uint32 Boss = 18708;

    // 需要走到的中心距（含 Boss/角色体积与余量）
    float BoomEscapeRadius(Player* bot, Creature* boss);

    // 全团共用方位角：Boss → 大团重心的极角（弧度）
    float GroupBearing(Player* bot, Creature* boss);

    // 站桩点：Boss 沿共用方位角、给定半径处（被挡时在同方位角内微调 ±10°/±20°）
    bool StationPoint(Player* bot, Creature* boss, float radius, float& x, float& y, float& z);

    // 音爆躲避点：共用方位角 + 180°，半径 = BoomEscapeRadius（含双方体积）
    bool BoomDodgePoint(Player* bot, Creature* boss, float& x, float& y, float& z);
}
