#pragma once
#include "Entities/Unit.h"

namespace ai::paladinaura
{
    bool AllowsProtection(Player* target);
    bool AllowsCollectorRecoverySpell(Player* bot, Unit const* boss, SpellEntry const* spell);

    inline bool HasBlessingOfProtection(Unit const* unit)
    {
        return unit && (unit->HasAura(1022) || unit->HasAura(5599) || unit->HasAura(10278));
    }
    inline bool HasForbearance(Unit const* unit) { return unit && unit->HasAura(25771); }
    inline bool JudgementUp(Unit const* target, bool wisdom)
    {
        if (!target || !target->IsAlive()) return false;
        if (wisdom)
            return target->HasAura(20186) || target->HasAura(20354)
                || target->HasAura(20355) || target->HasAura(27164);
        return target->HasAura(21183) || target->HasAura(20188)
            || target->HasAura(20300) || target->HasAura(20301)
            || target->HasAura(20302) || target->HasAura(20303) || target->HasAura(27159);
    }
}
