#pragma once
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "playerbot/strategy/actions/AttackAction.h"
#include "Spells/SpellMgr.h"
#include "playerbot/strategy/DpsFsm.h"

namespace ai { namespace targetadmission {
    inline Player* Controller(Unit* caster)
    {
        Player const* owner = caster ? caster->GetControllingPlayer() : nullptr;
        Player* player = const_cast<Player*>(owner);
        return player && player->GetPlayerbotAI() ? player : nullptr;
    }
    inline bool AllowsAttack(Unit* caster, Unit* target)
    {
        Player* bot = Controller(caster);
        return !bot || PossibleAttackTargetsValue::AllowsTarget(target, bot);
    }
    inline bool Allows(Unit* caster, SpellEntry const* spell, Unit* target, uint8 mask, bool direct)
    {
        Player* bot = Controller(caster);
        if (!bot || !spell || !target || bot->IsFriend(target)) return true;
        bool hostile = false, taunt = false, interrupt = false;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            if (mask & (1 << i))
            {
                hostile |= !IsPositiveEffect(spell, SpellEffectIndex(i), caster, target);
                interrupt |= spell->Effect[i] == SPELL_EFFECT_INTERRUPT_CAST;
                taunt |= spell->Effect[i] == SPELL_EFFECT_ATTACK_ME
                    || spell->EffectApplyAuraName[i] == SPELL_AURA_MOD_TAUNT;
            }
        if (!hostile) return true;
        int32 const priority = PossibleAttackTargetsValue::PriorityRankOf(target);
        if (priority == -2 || (priority == -1 && PlayerbotAI::IsTank(bot) && (direct || taunt))) return false;
        if (direct && dpsfsm::WaitingForPreparation(bot->GetPlayerbotAI(), target)) return false;
        if (interrupt) return true; // mechanism interrupts retain their existing admission
        return !AttackAction::WaitingForTankThreat(bot->GetPlayerbotAI(), bot, target);
    }
} }
