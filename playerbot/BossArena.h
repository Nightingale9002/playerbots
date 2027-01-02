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

    inline std::optional<Arena> Get(uint32 mapId, uint32 bossEntry)
    {
        struct Rule { uint32 map, entry; Arena arena; };
        // Tank hold point and tolerance, then the room centre and radius.
        static constexpr Rule rules[] = {
            { 532, 16457, { true, -10945.9f, -2103.79f, 92.7942f, 5.0f,
                            true, nullptr, -10945.9f, -2103.79f, 92.7942f, 25.0f } },
            { 540, 16808, { true, 243.7f, -84.09f, 6.17f, 3.0f,
                            true, nullptr, 231.48f, -84.18f, 6.22f, 20.0f } }
        };
        for (auto const& rule : rules)
            if (rule.map == mapId && rule.entry == bossEntry)
                return rule.arena;
        return std::nullopt;
    }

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
