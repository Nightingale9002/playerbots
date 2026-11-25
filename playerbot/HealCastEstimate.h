#pragma once

#include <algorithm>
#include <cmath>
#include <list>
#include <map>
#include <utility>
#include <vector>

#ifndef PLAYERBOT_HEAL_CAST_ESTIMATE_TEST
#include "Entities/Player.h"
#include "Entities/Pet.h"
#include "Groups/Group.h"
#include "Spells/Spell.h"
#include "Spells/SpellAuras.h"
#include "Spells/SpellMgr.h"
#include "Spells/SpellTargets.h"
#include "Grids/GridNotifiers.h"
#include "Grids/GridNotifiersImpl.h"
#include "Grids/CellImpl.h"
#endif

namespace ai::healcast
{
    struct EstimateResult
    {
        float raw = 0.0f;
        float effective = 0.0f;
        bool supported = false;
    };

    // SpellHealingBonusDone/Taken do not have a preview flag. Their only finite
    // spellmod operations are these two; do not let an observation spend a buff.
    inline bool HasFiniteHealingMod(Player* bot)
    {
        for (auto type : { SPELL_AURA_ADD_FLAT_MODIFIER, SPELL_AURA_ADD_PCT_MODIFIER })
            for (Aura* aura : bot->GetAurasByType(type))
                if (auto* mod = aura->GetSpellModifier())
                    if (mod->isFinite && (mod->op == SPELLMOD_DAMAGE
                        || mod->op == SPELLMOD_SPELL_BONUS_DAMAGE))
                        return true;
        return false;
    }

    // WorldObject::CalculateSpellEffectValue(), with the dice mean in place of
    // irand(). Preserve its level clamp and the condition for level-scaled dice.
    // Use the cast's custom base points; every ApplySpellMod is a preview.
    inline int32 MeanBase(Player* bot, Spell* cast, SpellEffectIndex effect)
    {
        SpellEntry const* info = cast->m_spellInfo;
        int32 const baseDice = int32(info->EffectBaseDice[effect]);
        float value = float(cast->m_currentBasePoints[effect] - baseDice);
        int32 sides = info->EffectDieSides[effect];
        if (info->EffectRealPointsPerLevel[effect] != 0.0f)
        {
            int32 level = int32(bot->GetSpellRank(info) / 5);
            if (info->maxLevel > 0 && level > int32(info->maxLevel))
                level = int32(info->maxLevel);
            else if (level < int32(info->baseLevel))
                level = int32(info->baseLevel);
            level -= int32(info->spellLevel);
            value += level * info->EffectRealPointsPerLevel[effect];
            sides += int32(level * info->EffectDicePerLevel[effect]);
        }
        if (sides == 0 || sides == 1)
            value += baseDice;
        else
            value += (float(baseDice) + float(sides)) * 0.5f;
        bot->ApplySpellMod(info->Id, SPELLMOD_ALL_EFFECTS, value, false);
        SpellModOp const operation[] = { SPELLMOD_EFFECT1, SPELLMOD_EFFECT2, SPELLMOD_EFFECT3 };
        bot->ApplySpellMod(info->Id, operation[effect], value, false);
        return int32(value);
    }

    inline float PartyRadius(Player* bot, SpellEntry const* info, SpellEffectIndex effect)
    {
        float radius = info->EffectRadiusIndex[effect]
            ? GetSpellRadius(sSpellRadiusStore.LookupEntry(info->EffectRadiusIndex[effect]))
            : GetSpellMaxRange(sSpellRangeStore.LookupEntry(info->rangeIndex));
        bot->ApplySpellMod(info->Id, SPELLMOD_RADIUS, radius, false);
        if (bot->IsMoving() && !bot->IsWalking()) radius += AOE_LEEWAY;
        return radius;
    }

    // Same membership, caster-centred distance and pet rules as
    // Spell::FillRaidOrPartyTargets(..., caster, radius, false, true, true).
    inline void PartyTargets(Player* bot, SpellEntry const* info, float radius, UnitList& units)
    {
        auto add = [&](Player* member)
        {
            if (!member || !member->IsInWorld() || !member->IsInMap(bot)
                || !bot->CanAssistSpell(member, info)) return;
            if (member == bot || bot->IsWithinDistInMap(member, radius)) units.push_back(member);
            if (Pet* pet = member->GetPet())
                if (pet->IsInWorld() && pet->IsInMap(bot) && bot->IsWithinDistInMap(pet, radius))
                    units.push_back(pet);
        };
        if (Group* group = bot->GetGroup())
        {
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                if (Player* member = ref->getSource())
                    if (member->GetSubGroup() == bot->GetSubGroup()) add(member);
        }
        else add(bot);
    }

    // TARGET_UNIT_FRIEND_CHAIN_HEAL + SCHEME_LOWEST_HP_CHAIN. Collect using the
    // core's checker/visitor, then copy its hop ordering, distance and LOS tests.
    // VisitAllObjects uses dont_load=true, so observing a cast never loads grids.
    inline void ChainTargets(Player* bot, SpellEntry const* info, SpellEffectIndex effect,
        Unit* target, UnitList& units)
    {
        if (!target || !bot->CanAssistSpell(target, info)) return;
        units.push_back(target);
        uint32 count = info->EffectChainTarget[effect];
        bot->ApplySpellMod(info->Id, SPELLMOD_JUMP_TARGETS, count, false);
        if (count <= 1) return;
        float const jump = SpellTargetMgr::GetJumpRadius(info->Id);
        float const range = count * jump;
        Group* group = nullptr;
        if (Group* casterGroup = bot->GetGroup())
        {
            if (target->GetTypeId() == TYPEID_PLAYER)
            {
                if (casterGroup == static_cast<Player*>(target)->GetGroup()) group = casterGroup;
            }
            else if (target->GetTypeId() == TYPEID_UNIT)
                if (Unit* owner = static_cast<Creature*>(target)->GetOwner(nullptr, true))
                    if (owner->GetTypeId() == TYPEID_PLAYER
                        && casterGroup == static_cast<Player*>(owner)->GetGroup()) group = casterGroup;
        }
        UnitList candidates;
        MaNGOS::AnyFriendlyOrGroupMemberUnitInUnitRangeCheck check(bot, target, group, info, range);
        MaNGOS::UnitListSearcher<MaNGOS::AnyFriendlyOrGroupMemberUnitInUnitRangeCheck> searcher(candidates, check);
        Cell::VisitAllObjects(bot, searcher, range, true);
        candidates.remove(target);
        candidates.sort(LowestHPNearestOrder(target));
        bool const grouped = bot->IsInGroup(target);
        Unit* previous = target;
        --count;
        while (count && !candidates.empty())
        {
            auto next = candidates.begin();
            for (; next != candidates.end(); ++next)
                if (previous->GetDistance(*next, true, DIST_CALC_NONE) <= jump * jump
                    && ((*next)->IgnoreLosWhenCastingOnMe() || previous->IsWithinLOSInMap(*next, true))
                    && (!grouped || bot->IsInGroup(*next))) break;
            if (next == candidates.end()) break;
            previous = *next;
            units.push_back(previous);
            candidates.erase(next);
            candidates.sort(LowestHPNearestOrder(previous));
            --count;
        }
    }

    inline EstimateResult Estimate(Player* bot, Spell* cast, uint32 remainingMs,
        std::vector<std::pair<Unit*, float>> const& rates)
    {
        EstimateResult result;
        if (!bot || !cast || !cast->m_spellInfo || !bot->IsInWorld()
            || cast->GetCaster() != bot || cast->GetAffectiveCaster() != bot
            || cast->GetSpellScript() || IsChanneledSpell(cast->m_spellInfo)
            || HasFiniteHealingMod(bot)) return result;
        SpellEntry const* info = cast->m_spellInfo;
        // Custom/scripted heals and heal-and-damage effects need a separate model.
        if ((info->SpellFamilyName != SPELLFAMILY_PRIEST && info->SpellFamilyName != SPELLFAMILY_PALADIN
                && info->SpellFamilyName != SPELLFAMILY_SHAMAN && info->SpellFamilyName != SPELLFAMILY_DRUID)
            || info->TargetAuraState || info->MaxAffectedTargets) return result;
        bool direct = false;
        for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
        {
            if (!info->Effect[i]) continue;
            if (info->Effect[i] != SPELL_EFFECT_HEAL)
            {
                // Regrowth's future ticks do not inflate a direct heal's value.
                if (IsAuraApplyEffect(info, SpellEffectIndex(i))
                    && info->EffectApplyAuraName[i] == SPELL_AURA_PERIODIC_HEAL) continue;
                return result;
            }
            uint32 const mode = info->EffectImplicitTargetA[i];
            if (info->EffectImplicitTargetB[i] || info->EffectPointsPerComboPoint[i] != 0.0f
                || (mode != TARGET_UNIT_CASTER && mode != TARGET_UNIT_FRIEND
                    && mode != TARGET_ENUM_UNITS_PARTY_WITHIN_CASTER_RANGE
                    && mode != TARGET_UNIT_FRIEND_CHAIN_HEAL)) return result;
            direct = true;
        }
        if (!direct) return result;
        std::map<Unit*, float> rawByTarget;
        for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
        {
            if (info->Effect[i] != SPELL_EFFECT_HEAL) continue;
            auto const effect = SpellEffectIndex(i);
            UnitList targets;
            uint32 const mode = info->EffectImplicitTargetA[i];
            if (mode == TARGET_UNIT_CASTER) targets.push_back(bot);
            else if (mode == TARGET_UNIT_FRIEND)
            {
                Unit* target = cast->m_targets.getUnitTarget();
                if (target && bot->CanAssistSpell(target, info)) targets.push_back(target);
            }
            else if (mode == TARGET_ENUM_UNITS_PARTY_WITHIN_CASTER_RANGE)
                PartyTargets(bot, info, PartyRadius(bot, info, effect), targets);
            else ChainTargets(bot, info, effect, cast->m_targets.getUnitTarget(), targets);
            float multiplier = 1.0f;
            float jumpMultiplier = info->DmgMultiplier[i];
            bot->ApplySpellMod(info->Id, SPELLMOD_EFFECT_PAST_FIRST, jumpMultiplier, false);
            for (Unit* target : targets)
            {
                // Core chooses the chain before CheckTarget and immunity checks;
                // a rejected hop still advances attenuation and does not retarget.
                if (target->IsInWorld() && target->IsInMap(bot) && target->IsAlive()
                    && cast->CheckTarget(target, effect, false, false)
                    && !target->IsImmuneToSpellEffect(info, effect, target == bot)
                    && !target->IsImmuneToSpell(info, target == bot, uint8(1u << i), bot))
                {
                    int32 const base = MeanBase(bot, cast, effect);
                    uint32 const done = bot->SpellHealingBonusDone(target, info, effect, base, HEAL);
                    uint32 const taken = target->SpellHealingBonusTaken(bot, info, effect, done, HEAL);
                    rawByTarget[target] += float(uint32(taken * multiplier));
                }
                if (mode == TARGET_UNIT_FRIEND_CHAIN_HEAL) multiplier *= jumpMultiplier;
            }
        }
        for (auto const& value : rawByTarget)
        {
            Unit* target = value.first;
            float rate = 0.0f;
            for (auto const& sample : rates)
                if (sample.first == target && std::isfinite(sample.second)) rate = std::max(rate, sample.second);
            float const deficit = std::max(0.0f, float(target->GetMaxHealth()) - float(target->GetHealth()))
                + rate * float(remainingMs) / 1000.0f;
            result.raw += value.second;
            result.effective += std::min(value.second, deficit);
        }
        result.supported = true;
        return result;
    }
}
