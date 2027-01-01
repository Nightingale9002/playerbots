#pragma once
#include <cmath>

namespace pvp_lab_native
{
    // Advance, retreat, strafe left or right. Movement and collision stay with the caller.
    inline bool DuelDestination(float px, float py, float tx, float ty, unsigned move,
                                float cx, float cy, float& x, float& y)
    {
        if (move < 2 || move > 5) return false;
        constexpr float offsets[] = {0.f,3.1415927f,1.5707963f,-1.5707963f};
        float heading=std::atan2(ty-py,tx-px)+offsets[move-2];
        x=px+4.f*std::cos(heading);
        y=py+4.f*std::sin(heading);
        return std::hypot(x-cx,y-cy)<=25.f;
    }
}
