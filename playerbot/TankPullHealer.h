#pragma once

#include "playerbot/playerbot.h"
#include <algorithm>
#include <initializer_list>
#include <vector>

namespace ai { namespace tankpullhealer
{
    inline bool Eligible(Player* healer, Player* tank)
    {
        PlayerbotAI* ai = healer ? healer->GetPlayerbotAI() : nullptr;
        return healer && tank && ai && healer->IsAlive() && healer->IsInWorld()
            && !healer->IsBeingTeleported() && !healer->HasCharmer()
            && healer->GetGroup() && healer->GetGroup() == tank->GetGroup()
            && healer->IsInMap(tank) && PlayerbotAI::IsHeal(healer)
            && ai->CanMove() && !ai->HasStrategy("stay", ai->GetState());
    }

    // GetSpellRange includes learned ranks, range talents and both combat reaches.
    // Do not claim coverage using a generic 35/40-yard configuration fallback.
    inline float Range(Player* healer, Unit const* target)
    {
        PlayerbotAI* ai = healer ? healer->GetPlayerbotAI() : nullptr;
        if (!ai || !target) return 0.0f;
        auto maximumRange = [&](std::initializer_list<char const*> spells)
        {
            float maximum = 0.0f;
            for (char const* spell : spells)
            {
                float range = 0.0f;
                if (ai->GetSpellRange(spell, &range, nullptr, target))
                    maximum = std::max(maximum, range);
            }
            return maximum;
        };
        switch (healer->getClass())
        {
            case CLASS_PRIEST: return maximumRange({"flash heal", "greater heal", "heal", "lesser heal"});
            case CLASS_PALADIN: return maximumRange({"flash of light", "holy light"});
            case CLASS_SHAMAN: return maximumRange({"lesser healing wave", "healing wave"});
            case CLASS_DRUID: return maximumRange({"lifebloom", "regrowth", "rejuvenation"});
            default: return 0.0f;
        }
    }

    inline bool WithinRange(Unit const* target, float x, float y, float z, float range)
    {
        float const dx = x - target->GetPositionX(), dy = y - target->GetPositionY();
        float const dz = z - target->GetPositionZ();
        return range > 0.0f && dx * dx + dy * dy + dz * dz <= range * range;
    }

    inline bool Covers(Player* healer, Player* tank)
    {
        return Eligible(healer, tank)
            && WithinRange(tank, healer->GetPositionX(), healer->GetPositionY(), healer->GetPositionZ(), Range(healer, tank))
            && healer->IsWithinLOSInMap(tank, true);
    }

    inline bool HolderCovered(Player* holder, Player* escort)
    {
        if (!holder || !holder->GetGroup()) return false;
        for (GroupReference* ref = holder->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* healer = ref->getSource();
            if (healer != escort && Covers(healer, holder)) return true;
        }
        return false;
    }

    struct Selection
    {
        Player* healer = nullptr;
        bool sharedHealer = false;
    };

    inline Selection Select(Player* puller, Player* holder)
    {
        if (!puller || !holder || !puller->GetGroup() || puller->GetGroup() != holder->GetGroup()
            || !puller->IsInMap(holder)) return {};
        std::vector<Player*> candidates;
        for (GroupReference* ref = puller->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* healer = ref->getSource();
            if (Eligible(healer, puller) && Range(healer, puller) > 0.0f)
                candidates.push_back(healer);
        }
        std::sort(candidates.begin(), candidates.end(), [&](Player* a, Player* b)
        {
            float const da = a->GetDistance(puller), db = b->GetDistance(puller);
            return da != db ? da < db : a->GetGUIDLow() < b->GetGUIDLow();
        });
        for (Player* healer : candidates)
            if (HolderCovered(holder, healer)) return {healer, false};
        // One available healer must work from the intersection of both tanks'
        // real healing ranges and LOS; the movement planner checks that point.
        return candidates.empty() ? Selection{} : Selection{candidates.front(), true};
    }
}}
