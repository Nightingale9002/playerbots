#pragma once

#include "Entities/Player.h"
#include <array>
#include <cmath>

namespace ai::arena_model
{
    // The client's object set and a direct spell's line of sight answer different questions.
    inline bool ClientKnows(Player* observer, Player* target)
    {
        return target->IsAlive() && observer->HasAtClient(target) &&
            target->IsVisibleForOrDetect(observer, observer->GetCamera().GetBody(), true);
    }

    struct LastSeen
    {
        static constexpr uint32 Lifetime = 60000;
        uint32 guid = 0, lostAt = 0;
        float x = 0.f, y = 0.f;
        bool searching = false;

        // Only classify the transition. Never track the location of an undetected unit.
        static bool Concealed(Player* observer, Player* target)
        {
            if (!(target->HasAuraType(SPELL_AURA_MOD_STEALTH) ||
                  target->GetVisibilityData().GetInvisibilityMask() != 0))
                return false;
            auto view = observer->GetCamera().GetBody();
            float range = observer->GetVisibilityData().GetVisibilityDistanceFor(target);
            return target->IsWithinDistInMap(view, range) && !target->IsVisibleForOrDetect(observer, view, true);
        }

        void Update(Player* observer, Player* target, bool known, bool direct,
                    uint32 now, unsigned slot, std::array<float,32>& features)
        {
            if (known)
            {
                features[6+slot] = direct ? 1.f : .5f;
                *this = {target->GetGUIDLow(), 0, target->GetPositionX(), target->GetPositionY(), false};
                return;
            }
            if (!guid || guid != target->GetGUIDLow() || !target->IsAlive())
            {
                *this = {};
                return;
            }
            if (!searching)
            {
                if (!Concealed(observer, target))
                {
                    *this = {};
                    return;
                }
                // Detection can update before the client's object removal. Do not advance the point.
                if (observer->HasAtClient(target))
                    return;
                searching = true;
                lostAt = now;
            }
            uint32 age = now - lostAt;
            if (age >= Lifetime)
            {
                *this = {};
                return;
            }
            // The health slot is unused for hidden enemies. Negative values encode memory freshness.
            features[8+slot] = -float(Lifetime - age)/Lifetime;
            features[10+slot] = std::hypot(x-observer->GetPositionX(), y-observer->GetPositionY())/100.f;
            float angle = observer->GetAngle(x, y) - observer->GetOrientation();
            features[19+2*slot] = std::cos(angle);
            features[20+2*slot] = std::sin(angle);
        }
    };
}
