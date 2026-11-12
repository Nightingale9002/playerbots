#pragma once
#include <algorithm>

namespace ai { namespace pathsafety {
// An outside segment must not enter an idle hostile's safety circle. If the
// start is already inside, permit only monotonic escape, never deeper intrusion.
inline bool NonIntrudingSegment2D(float ax, float ay, float bx, float by,
    float mx, float my, float radius)
{
    float const sx = ax - mx, sy = ay - my;
    float const vx = bx - ax, vy = by - ay;
    float const start2 = sx * sx + sy * sy;
    float const dot = sx * vx + sy * vy;
    if (start2 < radius * radius) return dot >= 0.0f;
    float const length2 = vx * vx + vy * vy;
    float const t = length2 > 0.0f ? std::max(0.0f, std::min(1.0f, -dot / length2)) : 0.0f;
    float const px = sx + vx * t, py = sy + vy * t;
    return px * px + py * py >= radius * radius;
}
}}
