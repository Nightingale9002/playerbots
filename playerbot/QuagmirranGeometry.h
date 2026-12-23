#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

// Shared by the live encounter planner and the geometry regression tests.
namespace quagmirran
{
    // 全圆周长（弧度）。头部原来只有 3.14… 字面量，这里给容量算法一个命名常量。
    float const GEO_TWO_PI = 6.28318530717958647692f;

    inline float AngleDifference(float a, float b)
    {
        return std::fabs(std::atan2(std::sin(a - b), std::cos(a - b)));
    }

    // SpellNotifierCreatureAndPlayer::Visit(PUSH_CONE), NPC -> player:
    // target combat reach, not the boss's melee reach or offensive spell range.
    inline bool InRadius(float dx, float dy, float dz, float radius, float targetReach)
    {
        float const limit = radius + targetReach;
        return dx * dx + dy * dy + dz * dz <= limit * limit
            && std::fabs(dz) - targetReach <= radius * 0.5f;
    }

    inline bool InCone(float dx, float dy, float dz, float radius, float targetReach,
        float facing, float cone)
    {
        if (!InRadius(dx, dy, dz, radius, targetReach)) return false;
        return dx * dx + dy * dy < 0.0001f
            || AngleDifference(std::atan2(dy, dx), facing) <= std::fabs(cone) * 0.5f;
    }

    inline bool RadialSegment(float ax, float ay, float bx, float by, float bearing, float tolerance = 3.14159265358979323846f / 90.0f)
    {
        if (AngleDifference(std::atan2(ay, ax), bearing) > tolerance
            || AngleDifference(std::atan2(by, bx), bearing) > tolerance) return false;
        // Squared radial distance must not decrease anywhere on the segment.
        return ax*(bx-ax) + ay*(by-ay) >= -0.01f;
    }

    // A tracked target cannot dodge by circling the boss. Moving radially out
    // keeps the beam on the same bearing instead of sweeping it across allies.
    inline bool Unsafe(float dx, float dy, float dz, float radius, float targetReach,
        float facing, float targetBearing, float cone, bool selected)
    {
        return selected ? InRadius(dx, dy, dz, radius, targetReach)
            : InCone(dx, dy, dz, radius, targetReach, facing, cone)
                || InCone(dx, dy, dz, radius, targetReach, targetBearing, cone);
    }

    struct Exit { float x, y, distance; };

    // Boss-relative XY. The selected player can only retreat along the beam.
    // Others project onto each edge, with same-radius alternatives for obstacles.
    inline std::vector<Exit> SprayExits(float x, float y, float facing, float target,
        float cone, float limit, bool selected, bool tank, float melee, float budget)
    {
        std::vector<Exit> points;
        float const r = std::hypot(x, y);
        auto add = [&](float px, float py)
        {
            float const d = std::hypot(px - x, py - y);
            if (d > budget || Unsafe(px, py, 0, limit + 0.5f, 0, facing, target,
                cone + GEO_TWO_PI / 90.0f, selected)) return;
            for (auto const& p : points)
                if (std::hypot(px - p.x, py - p.y) < 0.25f) return;
            points.push_back({px, py, d});
        };
        if (!tank && r > 0.01f && r < limit + 1.25f)
            add(x * (limit + 1.25f) / r, y * (limit + 1.25f) / r);
        if (!selected)
        {
            float const ring = tank ? std::min(melee, std::max(r, 2.0f)) : std::max(r, 2.0f);
            for (float axis : {facing, target})
                for (float side : {-1.0f, 1.0f})
                {
                    float const edge = axis + side * (cone * 0.5f + GEO_TWO_PI / 180.0f);
                    float const dx = std::cos(edge), dy = std::sin(edge);
                    if (!tank)
                    {
                        float const along = std::max(2.0f, dx*x + dy*y);
                        add(dx*along - side*dy, dy*along + side*dx);
                    }
                    float const angle = edge + side * std::atan2(1.0f, ring);
                    add(ring * std::cos(angle), ring * std::sin(angle));
                }
        }
        std::stable_sort(points.begin(), points.end(), [](Exit a, Exit b) { return a.distance < b.distance; });
        return points;
    }

    // ---- [2026-11-17] 锥容量（"任意锥角窗口内最多 N 人"）的纯函数 -----------
    //
    // 语义（DESIGN.md §4.2）：把**所有**在伤害半径内的成员角度投到圆周上，滑动一个
    // 宽度 = 实际锥角的窗口，窗口内人数最多的那个值就是容量。这比"只看点名方向"
    // 强：相邻两个槽即使各自 ≤N，只要落在同一个锥里，就会被这个判定抓到。
    //
    // 边界相等按命中计；epsilon 只为吸收浮点误差，不用于放宽语义。

    // 归一化到 [0, 2pi)。
    inline float NormalizeAngle(float a)
    {
        a = std::fmod(a, GEO_TWO_PI);
        if (a < 0.0f) a += GEO_TWO_PI;
        return a;
    }

    // 任意完整锥角窗口能覆盖的最多人数。coneRad 为**全锥角**（不是半角）。
    // anglesRad 为每名"在伤害半径内"成员的角度（各自只出现一次）。
    inline std::uint32_t ExposureWindow(std::vector<float> const& anglesRad, float coneRad)
    {
        size_t const n = anglesRad.size();
        if (!n) return 0;
        float const width = std::fabs(coneRad);
        if (width >= GEO_TWO_PI - 1e-4f) return std::uint32_t(n);   // 整圈：全员同锥

        std::vector<float> a;
        a.reserve(n * 2);
        for (float angle : anglesRad)
            a.push_back(NormalizeAngle(angle));
        std::sort(a.begin(), a.end());
        for (size_t i = 0; i < n; ++i)
            a.push_back(a[i] + GEO_TWO_PI);

        float const eps = 1e-4f;
        std::uint32_t best = 0;
        size_t j = 0;
        for (size_t i = 0; i < n; ++i)
        {
            if (j < i) j = i;
            // 闭区间：角度差 <= 锥角 + eps 都算命中。
            while (j + 1 < i + n && a[j + 1] - a[i] <= width + eps) ++j;
            best = std::max(best, std::uint32_t(j - i + 1));
        }
        return best;
    }

    // 所有两两角间距（升序）。评分①按字典序最大化这个向量，首项即最小间距。
    inline std::vector<float> PairwiseGaps(std::vector<float> const& anglesRad)
    {
        std::vector<float> gaps;
        for (size_t i = 0; i + 1 < anglesRad.size(); ++i)
            for (size_t k = i + 1; k < anglesRad.size(); ++k)
                gaps.push_back(AngleDifference(anglesRad[i], anglesRad[k]));
        std::sort(gaps.begin(), gaps.end());
        return gaps;
    }
}
