#pragma once

#include "Globals/ObjectMgr.h"
#include "playerbot/BotCombatRank.h"
#include "Spells/SpellMgr.h"
#include "playerbot/BossHealPriority.h"
#include "playerbot/EncounterGroupRuntime.h"
#include "playerbot/CombatControl.h"
#include <cstdlib>

namespace ai::bosshealing
{
    inline bool IsBoss(Creature const* enemy)
    {
        if (ai::combatrank::IsTrashOverride(enemy)) return false;
        if (enemy->IsWorldBoss() || sObjectMgr.IsEncounter(enemy->GetEntry(), enemy->GetMapId()))
            return true;
        uint32 const spawn = enemy->GetDbGuid();
        if (!spawn) return false;
        CreatureData const* data = sObjectMgr.GetCreatureData(spawn);
        // [2026-12-04] 副本自动推进废弃：不再用路线表判 boss。
        return data && data->id != enemy->GetEntry() && sObjectMgr.IsEncounter(data->id, enemy->GetMapId());
    }

    inline float HealingThreat(Unit* caster, Unit* target, SpellEntry const* spell, uint8 mask, float scale = 1.0f)
    {
        float healing = 0;
        for (uint8 index = 0; index < MAX_EFFECT_INDEX; ++index)
        {
            if (!(mask & (1 << index))) continue;
            auto const effect = SpellEffectIndex(index);
            switch (spell->Effect[index])
            {
                case SPELL_EFFECT_HEAL:
                case SPELL_EFFECT_HEAL_MECHANICAL:
                {
                    int32 const base = caster->CalculateSpellEffectValue(target, spell, effect, nullptr, true, false);
                    uint32 const done = caster->SpellHealingBonusDone(target, spell, effect, base, HEAL);
                    healing += target->SpellHealingBonusTaken(caster, spell, effect, done, HEAL);
                    break;
                }
                case SPELL_EFFECT_HEAL_PCT:
                    healing += target->GetMaxHealth() * std::max(0, spell->CalculateSimpleValue(effect)) * 0.01f;
                    break;
                case SPELL_EFFECT_HEAL_MAX_HEALTH:
                    healing += target->GetMaxHealth();
                    break;
                default:
                    if (IsAuraApplyEffect(spell, effect)
                        && spell->EffectApplyAuraName[index] == SPELL_AURA_PERIODIC_HEAL)
                    {
                        int32 const base = caster->CalculateSpellEffectValue(target, spell, effect, nullptr, true, false);
                        uint32 const done = caster->SpellHealingBonusDone(target, spell, effect, base, DOT);
                        healing += target->SpellHealingBonusTaken(caster, spell, effect, done, DOT);
                    }
                    break;
            }
        }
        float const effective = std::min(healing * scale, float(target->GetMaxHealth() - target->GetHealth()));
        return caster->ApplyTotalThreatModifier(
            effective * 0.5f * sSpellMgr.GetSpellThreatMultiplier(spell), GetSpellSchoolMask(spell));
    }

    // CheckBotTargets runs after FillTargetMap. Each jump can have a different
    // set of hostile references, and only effective healing generates threat.
    inline float AdditionalChainThreat(Unit* caster, Unit* primary, Creature* boss, SpellEntry const* spell)
    {
        if (spell->EffectImplicitTargetA[0] != TARGET_UNIT_FRIEND_CHAIN_HEAL) return 0.0f;
        Spell* cast = caster->GetCurrentSpell(CURRENT_GENERIC_SPELL);
        if (!cast || cast->m_spellInfo != spell || cast->m_targets.getUnitTargetGuid() != primary->GetObjectGuid()
            || cast->GetTargetList().size() < 2) return 0.0f;
        float decay = spell->DmgMultiplier[0];
        if (Player* owner = caster->GetSpellModOwner())
            owner->ApplySpellMod(spell->Id, SPELLMOD_EFFECT_PAST_FIRST, decay);
        float scale = 1.0f, extra = 0.0f;
        for (auto const& hit : cast->GetTargetList())
        {
            if (!(hit.effectMask & 1) || hit.targetGUID == primary->GetObjectGuid()) continue;
            scale *= decay;
            Unit* patient = caster->GetMap()->GetUnit(hit.targetGUID);
            if (!patient || !patient->IsAlive() || patient->GetHealth() >= patient->GetMaxHealth()) continue;
            uint32 count = 0;
            bool reachesBoss = false;
            for (HostileReference* ref = patient->getHostileRefManager().getFirst(); ref; ref = ref->next())
            {
                Unit* enemy = ref->getSource()->getOwner();
                if (enemy->IsCrowdControlled() || enemy == caster || !enemy->CanAttack(caster)) continue;
                ++count;
                if (enemy == boss) reachesBoss = true;
            }
            if (reachesBoss) extra += HealingThreat(caster, patient, spell, 1, scale) / count;
        }
        return extra;
    }

    bool Allows(Player* bot, Unit* caster, Unit* target, SpellEntry const* spell, uint8 mask);
}
