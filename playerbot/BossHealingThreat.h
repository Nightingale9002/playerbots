#pragma once

#include "Spells/SpellMgr.h"
#include "playerbot/encounters/delrissa/delrissa.h"
#include "playerbot/encounters/leotheras/leotheras.h"
#include "playerbot/BossHealPriority.h"
#include "playerbot/EncounterGroupRuntime.h"
#include "playerbot/CombatControl.h"
#include <cstdlib>

namespace ai::bosshealing
{
    inline bool IsBoss(Creature const* enemy)
    {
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

    inline bool Allows(Player* bot, Unit* caster, Unit* target, SpellEntry const* spell, uint8 mask)
    {
        if (!target || !spell || !target->IsInWorld() || !target->IsInCombat()
            || target->GetHealth() >= target->GetMaxHealth()
            || (target->IsPlayer() && target->GetHealthPercent() <= 35.0f)
            || bosshealpriority::NeedsHealing(target)
            || encountergroup::FullHealthPatient(bot) == target
            || !bot->GetGroup() || PlayerbotAI::IsTank(bot)
            || spell->HasAttribute(SPELL_ATTR_EX2_NO_INITIAL_THREAT)
            || spell->HasAttribute(SPELL_ATTR_EX_NO_THREAT)
            || spell->HasAttribute(SPELL_ATTR_EX4_NO_HELPFUL_THREAT))
            return true;

        auto* first = target->getHostileRefManager().getFirst();
        if (!first) return true;
        // Match HostileRefManager::threatAssist: healing threat is shared by
        // every eligible hostile reference, including non-boss enemies.
        uint32 recipients = 0;
        for (HostileReference* ref = first; ref; ref = ref->next())
        {
            Unit* enemy = ref->getSource()->getOwner();
            if (!enemy->IsCrowdControlled() && enemy != caster && enemy->CanAttack(caster))
                ++recipients;
        }
        if (!recipients) return true;
        float const projected = HealingThreat(caster, target, spell, mask) / recipients;
        if (projected <= 0.0f) return true;

        for (HostileReference* ref = first; ref; ref = ref->next())
        {
            auto* boss = dynamic_cast<Creature*>(ref->getSource()->getOwner());
            if (!boss || !boss->IsAlive() || !boss->IsInCombat() || !boss->IsInMap(target)
                || boss->IsCrowdControlled() || boss == caster || !boss->CanAttack(caster) || !IsBoss(boss)
                || leotheras::Whirling(boss) || delrissa::RandomThreat(boss))
                continue;

            float tankThreat = 0.0f;
            bool hasTank = false;
            for (GroupReference* member = bot->GetGroup()->GetFirstMember(); member; member = member->next())
            {
                Player* tank = member->getSource();
                // Encounter holders include mage/warlock tanks and shared duties
                // whose ordinary class role is damage, not tank.
                if (!tank || !tank->IsInWorld() || !tank->IsAlive() || !tank->IsInMap(boss)
                    || (!PlayerbotAI::IsTank(tank) && !encountergroup::IsOwner(tank, boss)))
                    continue;
                hasTank = true;
                tankThreat = std::max(tankThreat, boss->getThreatManager().getThreat(tank));
            }
            float const current = boss->getThreatManager().getThreat(caster);
            // [2026-12-11 站长口径] 治疗的基础仇恨要求就是 100%：不再给免嘲讽 Boss
            //   额外压到 70%，统一用坦克仇恨作为上限
            float const limit = tankThreat;
            float const chain = AdditionalChainThreat(caster, target, boss, spell);
            if (hasTank && current + projected + chain > limit)
            {
                if (chain > 0.0f && current + projected <= limit && std::getenv("PB_TACTIC_TRACE"))
                    sLog.outString("[CHAIN-HEAL-THREAT] bot=%s boss=%u current=%.1f first=%.1f jumps=%.1f tank=%.1f",
                        bot->GetName(), boss->GetEntry(), current, projected, chain, limit);
                if (bot->GetMapId() == 565 && std::getenv("BOT_KARA_AUDIT"))
                {
                    Player* assigned = encountergroup::Owner(bot, boss);
                    sLog.outString("[MAULGAR-HEAL-GATE] tick=%u bot=%u patient=%u spell=%u gate=healing-threat boss=%u current=%.2f projected=%.2f recipients=%u tank_threat=%.2f assigned=%u assigned_threat=%.2f hp=%.2f",
                        WorldTimer::getMSTime(), bot->GetGUIDLow(), target->GetGUIDLow(), spell->Id,
                        boss->GetEntry(), current, projected, recipients, tankThreat,
                        assigned ? assigned->GetGUIDLow() : 0,
                        assigned ? boss->getThreatManager().getThreat(assigned) : 0.0f, target->GetHealthPercent());
                }
                return false;
            }
        }
        return true;
    }
}
