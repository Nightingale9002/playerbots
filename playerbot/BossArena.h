#pragma once
#include "playerbot/playerbot.h"
#include "playerbot/EncounterSpreadRules.h"
#include "playerbot/PullbackSafety.h"
#include "playerbot/BotMovementPrimitives.h"
#include <optional>

// ---------------------------------------------------------------------------
// [2026-10-21 站长口径] BOSS 场地固定参数
//   hold   : 只有特殊机制的 BOSS 才有的固定拉怪点（坦克把 BOSS 带到这里）
//   bounds : 场地圆（圆心 + 半径）：允许场内补拉，但绝不追出场地
//   普通 BOSS 没有数据 ⇒ 完全不改变原有行为。
// ---------------------------------------------------------------------------
namespace bossarena
{
    struct Arena
    {
        bool hasHold = false;
        float hx = 0, hy = 0, hz = 0, holdTol = 3.0f;
        bool hasBounds = false;
        bool (*footprint)(float x, float y) = nullptr;
        float bx = 0, by = 0, bz = 0, brad = 0;
    };

    std::optional<Arena> ConfiguredRoom(uint32 mapId, uint32 bossEntry);
    std::optional<Arena> Get(uint32 mapId, uint32 bossEntry);

    inline float Dist2d(float x1, float y1, float x2, float y2)
    {
        float const dx = x1 - x2, dy = y1 - y2;
        return sqrtf(dx * dx + dy * dy);
    }

    inline bool Inside(Arena const& a, float x, float y)
    {
        if (a.footprint) return a.footprint(x, y);
        return !a.hasBounds || Dist2d(x, y, a.bx, a.by) <= a.brad;
    }

    // 每个 bot 的低频钩子（挂在 PlayerbotAI 的 boss 策略更新处）：
    //   · 目标越界（跑到场地外）⇒ 放弃追击，绝不拉出场地；
    //   · 自己越界 ⇒ 回场地 hold 点；
    //   · 坦克在 hold 点附近 ⇒ 只微调/补拉场内怪。
    // Only constrain movement once the player has entered the active arena.
    std::optional<Arena> OccupiedBounds(Player const* bot);
    void Tick(PlayerbotAI* ai);
}
