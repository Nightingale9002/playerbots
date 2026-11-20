#pragma once
#include "Entities/Unit.h"
#include "Spells/SpellMgr.h"

namespace ai { namespace spelladmission {
    // Full spell/school immunity is different from immunity to one secondary
    // effect: a boss immune to Frostbolt's slow may still take its frost damage.
    inline bool CanAffect(Unit* caster, SpellEntry const* spell, Unit* target)
    {
        if (!caster || !spell) return false;
        if (!target || target == caster || caster->IsFriend(target) || IsPositiveSpell(spell, caster, target)) return true;
        return !target->IsImmuneToSpell(spell, false, EFFECT_MASK_ALL, caster)
            && !target->IsImmuneToDamage(GetSpellSchoolMask(spell));
    }
} }
