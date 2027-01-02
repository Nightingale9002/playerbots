#pragma once

#include "Entities/Unit.h"
#include "Database/DatabaseEnv.h"
#include "Util/Timer.h"
#include <set>
#include <mutex>

namespace ai { namespace bosshealpriority {
    // An explicit aura list owns identification. Ordinary boss aggro and
    // unrelated harmful auras must not become priority-healing requests.
    inline std::set<uint32> Rules()
    {
        static std::mutex mutex;
        static std::set<uint32> rules;
        static uint32 checked = 0;
        static bool loaded = false;
        std::lock_guard<std::mutex> lock(mutex);
        uint32 const now = WorldTimer::getMSTime();
        if (!loaded || WorldTimer::getMSTimeDiff(checked, now) >= 5000)
        {
            loaded = true;
            checked = now;
            auto result = WorldDatabase.Query(
                "SELECT params->>'$.spell_id' FROM ai_playerbot_boss_rule WHERE kind='heal_aura' AND enabled=1 UNION ALL SELECT 0");
            if (result)
            {
                std::set<uint32> next;
                do
                {
                    Field* f = result->Fetch();
                    uint32 const id = f[0].GetUInt32();
                    if (id) next.insert(id);
                } while (result->NextRow());
                rules.swap(next);
            }
        }
        return rules;
    }

    inline float Goal(Unit const* target, std::set<uint32> const& rules)
    {
        if (!target || !target->IsAlive()) return 0.0f;
        for (uint32 aura : rules)
            if (target->HasAura(aura)) return 100.0f;
        return 0.0f;
    }

    inline bool NeedsHealing(Unit const* target)
    {
        return target && target->GetHealthPercent() < Goal(target, Rules());
    }
} }
