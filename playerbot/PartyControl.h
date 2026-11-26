#pragma once
#include "playerbot/playerbot.h"
#include "Entities/Pet.h"
#include "Groups/Group.h"
#include "Spells/Spell.h"

namespace ai { namespace partycontrol {
    enum Kind : uint32 { None = 0, StopsCast = 1, Root = 2 };

    inline uint32 Effects(SpellEntry const* spell, uint8 mask = EFFECT_MASK_ALL)
    {
        if (!spell) return None;
        uint32 kind = spell->Mechanic == MECHANIC_BANISH ? StopsCast : None;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
        {
            if (!(mask & (1 << i))) continue;
            if (spell->Effect[i] == SPELL_EFFECT_INTERRUPT_CAST || spell->EffectMechanic[i] == MECHANIC_BANISH)
                kind |= StopsCast;
            if (!IsAuraApplyEffect(spell, SpellEffectIndex(i))) continue;
            switch (spell->EffectApplyAuraName[i])
            {
                case SPELL_AURA_MOD_CONFUSE: case SPELL_AURA_MOD_FEAR: case SPELL_AURA_MOD_STUN:
                case SPELL_AURA_MOD_CHARM: case SPELL_AURA_MOD_POSSESS:
                case SPELL_AURA_MOD_SILENCE: case SPELL_AURA_MOD_PACIFY_SILENCE:
                    kind |= StopsCast; break;
                case SPELL_AURA_MOD_ROOT: kind |= Root; break;
                default: break;
            }
        }
        return kind;
    }

    inline Spell* ActiveCast(Unit* unit)
    {
        if (!unit) return nullptr;
        for (CurrentSpellTypes type : {CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL})
            if (Spell* cast = unit->GetCurrentSpell(type))
                if (cast->m_spellInfo && (cast->getState() == SPELL_STATE_CASTING
                    || cast->getState() == SPELL_STATE_CHANNELING)) return cast;
        return nullptr;
    }

    // Long control removes an enemy from the kill queue. Instant stuns and
    // silences used as interrupts keep their separate, single-target rules.
    inline bool IsLongControl(SpellEntry const* spell)
    {
        if (!spell) return false;
        uint32 const mechanics = GetSpellMechanicMask(spell, EFFECT_MASK_ALL);
        for (uint32 mechanic : {MECHANIC_POLYMORPH, MECHANIC_SAPPED, MECHANIC_SLEEP,
            MECHANIC_FREEZE, MECHANIC_BANISH, MECHANIC_SHACKLE})
            if (mechanics & (1u << (mechanic - 1))) return true;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            if (IsAuraApplyEffect(spell, SpellEffectIndex(i)))
                switch (spell->EffectApplyAuraName[i])
                {
                    case SPELL_AURA_MOD_CONFUSE: case SPELL_AURA_MOD_FEAR:
                    case SPELL_AURA_MOD_CHARM: case SPELL_AURA_MOD_POSSESS: return true;
                    default: break;
                }
        return false;
    }

    inline bool HasLongControl(Unit* target)
    {
        if (!target) return false;
        for (auto const& application : target->GetSpellAuraHolderMap())
            if (auto const* holder = application.second)
                if (!holder->IsDeleted() && IsLongControl(holder->GetSpellProto())) return true;
        return false;
    }

    inline bool PendingLongControl(Player* bot, Unit* actor, Unit* target)
    {
        auto pending = [&](Unit* member)
        {
            if (!member || member == actor || !member->IsAlive() || !member->IsInWorld()
                || !member->IsInMap(target)) return false;
            Spell* cast = ActiveCast(member);
            return cast && IsLongControl(cast->m_spellInfo)
                && cast->m_targets.getUnitTargetGuid() == target->GetObjectGuid();
        };
        if (!bot || !target) return false;
        if (Group* group = bot->GetGroup())
        {
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                if (Player* member = ref->getSource())
                    if (pending(member) || pending(member->GetPet())) return true;
        }
        else if (pending(bot) || pending(bot->GetPet())) return true;
        return false;
    }

    // Read native spell/aura state rather than reserving failed attempts or a
    // fixed timeout. A control which cannot land before the enemy cast ends
    // must not prevent another party member's immediate interrupt.
    inline bool Pending(Player* bot, Unit* actor, Unit* target, uint32 kind)
    {
        if (!bot || !target || !kind) return false;
        if ((kind & StopsCast) && target->IsCrowdControlled()) return true;
        if ((kind & Root) && target->HasAuraType(SPELL_AURA_MOD_ROOT)) return true;
        auto pending = [&](Unit* member)
        {
            if (!member || member == actor || !member->IsAlive() || !member->IsInWorld()
                || !member->IsInMap(target)) return false;
            Spell* cast = ActiveCast(member);
            if (!cast || cast->m_targets.getUnitTargetGuid() != target->GetObjectGuid()
                || !(Effects(cast->m_spellInfo) & kind)) return false;
            if (kind & StopsCast)
                if (Spell* enemyCast = ActiveCast(target))
                    if (cast->GetCastedTime() >= enemyCast->GetCastedTime()) return false;
            return true;
        };
        auto memberPending = [&](Player* member)
        {
            return member && (pending(member) || pending(member->GetPet()));
        };
        if (Group* group = bot->GetGroup())
        {
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                if (memberPending(ref->getSource())) return true;
        }
        else if (memberPending(bot)) return true;
        return false;
    }
} }
