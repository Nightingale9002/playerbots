#pragma once

#include "SpreadGeometry.h"

namespace ai { namespace spread {
    // One yard is the shared placement margin: hazard, melee exclusion and
    // boss carry all use it.
    inline constexpr float BossCarryTolerance = 1.0f;
    inline constexpr float BossDamageTolerance = 5.0f;
    static_assert(BossDamageTolerance > BossCarryTolerance,
        "Damage must resume before the tank finishes positioning the boss");

    inline bool BossDamagePending(Point boss, Point center)
    {
        return Distance(boss, center) > BossDamageTolerance;
    }

    enum class BossPullPhase { Wait, Guide, Settle, Seat };
    struct BossPullGoal
    {
        BossPullPhase phase = BossPullPhase::Wait;
        Point point;
        float error = 0;
    };

    // Probe the next secured carry step. A distant final point must not make
    // hazards or missing navigation farther ahead reject this safe short step.
    inline Point BossCarryProbe(Point tank,Point goal,float maximum=5.0f)
    {
        float const distance=Distance(tank,goal);
        if (distance<=maximum) return goal;
        float const t=maximum/distance;
        tank.x+=(goal.x-tank.x)*t;tank.y+=(goal.y-tank.y)*t;tank.z+=(goal.z-tank.z)*t;
        return tank;
    }

    // Pure geometry. The caller supplies the live chase generator's stopping
    // and re-chase distances, and performs terrain/path/admission checks.
    inline BossPullGoal BossPullDestination(Point boss, Point tank, Point center, Point seat,
        float bossTolerance, float arrivalTolerance, float stopDistance, float chaseDistance,
        bool hasAggro, bool bossMoving, bool bossCasting)
    {
        BossPullGoal result;
        result.point = tank;
        result.error = Distance(boss, center);
        if (!hasAggro || !std::isfinite(result.error) || !std::isfinite(stopDistance)
            || !std::isfinite(chaseDistance) || stopDistance <= 0 || chaseDistance <= 0
            || !std::isfinite(bossTolerance) || bossTolerance <= 0
            || !std::isfinite(arrivalTolerance) || arrivalTolerance <= 0)
            return result;
        if (bossMoving)
        {
            // A chase that has started must finish at center. Use its current
            // boss-to-tank direction to compensate the real stopping distance;
            // don't keep the farther endpoint that was needed to START chase.
            float const dx = tank.x - boss.x, dy = tank.y - boss.y;
            float const length = std::hypot(dx, dy);
            if (length < 0.01f) return result;
            result.point = center;
            result.point.x += dx / length * stopDistance;
            result.point.y += dy / length * stopDistance;
            result.phase = result.error <= bossTolerance ? BossPullPhase::Settle : BossPullPhase::Guide;
            return result;
        }
        if (result.error > bossTolerance)
        {
            // The entire arrival disk must pass the native strict '>' restart
            // boundary; merely putting its center outside leaves a dead zone.
            float const restart = chaseDistance + 2.0f * arrivalTolerance;
            float const dx = center.x - boss.x, dy = center.y - boss.y;
            float const length = std::hypot(dx, dy);
            if (length < 0.01f || bossCasting) return result;
            // Inside a wide chase hysteresis, an inward restart catches the
            // retreating tank before it reaches the stopping-distance goal.
            // Open space first; moving chase still uses the native stop offset.
            if (length + bossTolerance < chaseDistance - stopDistance)
            {
                result.point = boss;
                result.point.x -= dx / length * restart;
                result.point.y -= dy / length * restart;
                result.phase = BossPullPhase::Guide;
                return result;
            }
            // Stand beyond center. If the stopped boss is still inside its
            // chase hysteresis, first step far enough to trigger a new chase.
            float const offset = std::max(stopDistance, restart - length);
            result.point = center;
            result.point.x += dx / length * offset;
            result.point.y += dy / length * offset;
            result.phase = BossPullPhase::Guide;
            return result;
        }
        // Boss has stopped at its point; only now may the tank take its seat.
        // Preserve the seat bearing while keeping its full arrival disk inside
        // the boss's re-chase sphere, including residual boss-center error.
        float const radius = chaseDistance - result.error - arrivalTolerance;
        if (radius <= arrivalTolerance) return result;
        float const dx = seat.x - center.x, dy = seat.y - center.y;
        float const length = std::hypot(dx, dy);
        result.point = center;
        if (length > 0.01f)
        {
            float const scale = std::min(1.0f, radius / length);
            result.point.x += dx * scale;
            result.point.y += dy * scale;
        }
        result.phase = BossPullPhase::Seat;
        return result;
    }
} }
