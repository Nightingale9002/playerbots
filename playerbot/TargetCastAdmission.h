#pragma once
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "playerbot/strategy/actions/AttackAction.h"
#include "Spells/SpellMgr.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/EncounterTactics.h"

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
        return !bot || (PossibleAttackTargetsValue::AllowsTarget(target, bot)
            && !wizardofoz::ReservedLion(bot, target) && operalovers::AllowsDamage(bot, target));
    }
    inline bool Allows(Unit* caster, SpellEntry const* spell, Unit* target, uint8 mask, bool direct)
    {
        Player* bot = Controller(caster);
        if (!bot || !spell || !target || bot->IsFriend(target)) return true;
        bool hostile = false, taunt = false, interrupt = false, damage = false, disruption = false;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            if (mask & (1 << i))
            {
                hostile |= !IsPositiveEffect(spell, SpellEffectIndex(i), caster, target);
                damage |= IsSpellEffectDamage(*spell, SpellEffectIndex(i));
                interrupt |= spell->Effect[i] == SPELL_EFFECT_INTERRUPT_CAST;
                disruption |= spell->Effect[i] == SPELL_EFFECT_INTERRUPT_CAST
                    || (spell->Effect[i] == SPELL_EFFECT_APPLY_AURA
                        && (spell->EffectApplyAuraName[i] == SPELL_AURA_MOD_SILENCE
                            || spell->EffectApplyAuraName[i] == SPELL_AURA_MOD_STUN));
                taunt |= spell->Effect[i] == SPELL_EFFECT_ATTACK_ME
                    || spell->EffectApplyAuraName[i] == SPELL_AURA_MOD_TAUNT;
            }
        if (!hostile) return true;
        if (disruption && !encountertactics::InterruptAllowed(target)) return false;
        if (!targetpolicy::Allows(PossibleAttackTargetsValue::IgnoreModeOf(target),
            PlayerbotAI::IsTank(bot), direct || taunt)) return false;
        if (wizardofoz::ReservedLion(bot, target))
            return wizardofoz::AssignedFear(bot, caster, spell, target);
        if (damage && !operalovers::AllowsDamage(bot, target)) return false;
        if (direct && dpsfsm::WaitingForPreparation(bot->GetPlayerbotAI(), target)) return false;
        if (interrupt) return true; // mechanism interrupts retain their existing admission
        return !AttackAction::WaitingForTankThreat(bot->GetPlayerbotAI(), bot, target);
    }
} }
