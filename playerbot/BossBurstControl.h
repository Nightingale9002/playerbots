#pragma once
#include "playerbot/BossBurstPolicy.h"
#include "playerbot/encounters/kaelthas/kaelthas.h"
#include "playerbot/DispelPolicy.h"
#include "playerbot/TargetCastAdmission.h"
#include "playerbot/SpellTargetAdmission.h"
#include "playerbot/encounters/zuljin/zuljin.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/strategy/DpsFsmPolicy.h"
#include "Spells/Spell.h"
#include "Spells/SpellMgr.h"
#include "Entities/Item.h"
#include <cctype>

namespace ai { namespace bossburst {
    inline bool Evocation(Unit* boss)
    {
        if (!boss) return false;
        if (boss->HasAura(30254)) return true;
        for (CurrentSpellTypes slot : {CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL})
        {
            Spell* cast = boss->GetCurrentSpell(slot);
            if (cast && cast->m_spellInfo->Id == 30254 && cast->getState() != SPELL_STATE_FINISHED)
                return true;
        }
        return false;
    }
    inline bool CanHitCuratorFlare(Player* bot, Unit* flare, bool melee)
    {
        if (!flare || !flare->IsAlive() || !flare->IsInWorld()
            || flare->GetTypeId() != TYPEID_UNIT || !dpsfsm::policy::IsCuratorFlare(flare->GetEntry())
            || !bot->CanAttack(flare) || !PossibleAttackTargetsValue::AllowsTarget(flare, bot)
            || !bot->IsWithinLOSInMap(flare, true)) return false;
        if (melee) return bot->CanReachWithMeleeAttack(flare);
        float const minRange = bot->getClass() == CLASS_HUNTER
            ? partypos::HunterMinimumShotCenterRange(bot, flare) : 0.0f;
        return bot->GetDistance(flare, true, DIST_CALC_NONE) >= minRange * minRange
            && bot->GetDistance(flare, true, DIST_CALC_COMBAT_REACH)
                <= partypos::UsableCombatRange(bot, flare, partypos::ROLE_RANGED);
    }
    inline bool CuratorBurnPhase(Player* bot, Unit* boss)
    {
        if (!boss || boss->GetTypeId() != TYPEID_UNIT || boss->GetEntry() != 15691) return false;
        if (Evocation(boss)) return true;
        if (!boss->HasAura(30403) || !bot || !bot->GetPlayerbotAI()) return false; // Arcane Infusion
        bool const melee = PlayerbotAI::IsTank(bot) || bot->GetPlayerbotAI()->IsMelee(bot);
        auto& store = boss->GetMap()->GetObjectsStore();
        for (auto it = store.begin<Creature>(); it != store.end<Creature>(); ++it)
            if (CanHitCuratorFlare(bot, it->second, melee)) return false;
        return true;
    }
    inline Creature* KaelthasEncounter(Player* bot)
    {
        if (!bot || !bot->GetPlayerbotAI() || !bot->IsAlive() || !bot->IsInWorld() || !bot->IsInCombat()
            || bot->GetMapId() != 585 || PlayerbotAI::IsHeal(bot) || PlayerbotAI::IsTank(bot))
            return nullptr;
        auto& store = bot->GetMap()->GetObjectsStore();
        for (auto it = store.begin<Creature>(); it != store.end<Creature>(); ++it)
        {
            Creature* boss = it->second;
            if (boss && boss->GetEntry() == 24664 && boss->IsAlive() && boss->IsInWorld()
                && boss->IsInCombat() && partypos::EngagedByParty(bot, boss)) return boss;
        }
        return nullptr;
    }
    inline bool KaelthasBurstTarget(Player* bot, Creature* boss, Unit* target)
    {
        if (!target || !target->IsAlive() || !target->IsInWorld() || kaelthas::GravityFlight(bot)) return false;
        bool const phoenix = target->GetTypeId() == TYPEID_UNIT && target->GetEntry() == 24674
            && kaelthas::PhoenixOf(static_cast<Creature*>(target), boss)
            && kaelthas::MayFocusPhoenix(bot, target);
        bool const feedback = target == boss && (boss->HasAura(44233) || boss->HasAura(47109));
        if ((!phoenix && !feedback) || !bot->CanAttack(target)
            || !PossibleAttackTargetsValue::AllowsTarget(target, bot) || !bot->IsWithinLOSInMap(target, true)) return false;
        if (bot->GetPlayerbotAI()->IsMelee(bot)) return bot->CanReachWithMeleeAttack(target);
        float const minimum = bot->getClass() == CLASS_HUNTER
            ? partypos::HunterMinimumShotCenterRange(bot, target) : 0.f;
        return bot->GetDistance(target, true, DIST_CALC_NONE) >= minimum * minimum
            && bot->GetDistance(target, true, DIST_CALC_COMBAT_REACH)
                <= partypos::UsableCombatRange(bot, target, partypos::ROLE_RANGED);
    }
    inline Decision ForEncounter(Player* bot)
    {
        if (bot && bot->IsAlive() && bot->IsInWorld() && bot->IsInCombat()
            && bot->GetMapId() == vexallus::MapId && !PlayerbotAI::IsHeal(bot))
        {
            auto const plan = vexallus::Current(bot);
            if (plan.active) return plan.overload ? Decision::Release : Decision::Hold;
        }
        if (Creature* boss = KaelthasEncounter(bot))
            return KaelthasBurstTarget(bot, boss, bot->GetVictim()) ? Decision::Release : Decision::Hold;
        if (!bot || !bot->IsAlive() || !bot->IsInWorld() || !bot->IsInCombat()
            || bot->GetMapId() != 532) return Decision::Inherit;
        auto& store = bot->GetMap()->GetObjectsStore();
        for (auto it = store.begin<Creature>(); it != store.end<Creature>(); ++it)
        {
            Creature* boss = it->second;
            if (!boss || !boss->IsAlive() || !boss->IsInWorld() || !boss->IsInCombat()) continue;
            if (boss->GetEntry() == 15690 && partypos::EngagedByParty(bot, boss))
                return Decide(true, true, true, PrinceBurstReady(boss->GetHealthPercent()) && !bot->HasAura(30843));
            if (boss->GetEntry() == 15691 && !PlayerbotAI::IsHeal(bot) && partypos::EngagedByParty(bot, boss))
                return Decide(true, true, true, CuratorBurnPhase(bot, boss));
        }
        return Decision::Inherit;
    }
    inline bool OffensiveSpell(SpellEntry const* spell, bool item, unsigned depth = 0)
    {
        if (!spell || depth > 2) return false;
        std::string name = spell->SpellName[0];
        for (char& c : name) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (OffensiveCooldown(name)) return true;
        for (int i = 0; i < MAX_EFFECT_INDEX; ++i)
        {
            if (item)
            {
                // On-use damage/attack/haste/crit effects include DPS trinkets
                // and haste/destruction potions. Restorative effects stay usable.
                switch (spell->EffectApplyAuraName[i])
                {
                    case SPELL_AURA_MOD_RATING:
                    {
                        uint32 const offensive = (1u << CR_HIT_MELEE) | (1u << CR_HIT_RANGED) | (1u << CR_HIT_SPELL)
                            | (1u << CR_CRIT_MELEE) | (1u << CR_CRIT_RANGED) | (1u << CR_CRIT_SPELL)
                            | (1u << CR_HASTE_MELEE) | (1u << CR_HASTE_RANGED) | (1u << CR_HASTE_SPELL);
                        if ((spell->EffectMiscValue[i] & offensive)
                            && spell->CalculateSimpleValue(SpellEffectIndex(i)) > 0) return true;
                        break;
                    }
                    case SPELL_AURA_MOD_DAMAGE_DONE:
                    case SPELL_AURA_MOD_DAMAGE_PERCENT_DONE:
                    case SPELL_AURA_MOD_ATTACK_POWER:
                    case SPELL_AURA_MOD_RANGED_ATTACK_POWER:
                    case SPELL_AURA_MOD_MELEE_HASTE:
                    case SPELL_AURA_MOD_RANGED_HASTE:
                    case SPELL_AURA_MOD_CASTING_SPEED_NOT_STACK:
                    case SPELL_AURA_MOD_CRIT_PERCENT:
                    case SPELL_AURA_MOD_SPELL_CRIT_CHANCE:
                        if (spell->CalculateSimpleValue(SpellEffectIndex(i)) > 0) return true;
                        break;
                    default: break;
                }
                if (spell->Effect[i] == SPELL_EFFECT_SCHOOL_DAMAGE) return true;
            }
            if (spell->EffectTriggerSpell[i]
                && OffensiveSpell(sSpellTemplate.LookupEntry<SpellEntry>(spell->EffectTriggerSpell[i]), item, depth + 1))
                return true;
        }
        return false;
    }
    // [2026-12-10 站长口径] 非团本（5 人本 / 野外）战斗不使用冷却超过 2 分钟的爆发技能：长 CD
    //   留给团本 boss。取 `max(RecoveryTime, CategoryRecoveryTime)`（两者择一适用，不能相加；
    //   GCD `StartRecoveryTime` 更不能算进来），且只拦 `OffensiveSpell()` 认定的爆发类 ——
    //   保命/治疗/复活/资源类（盾墙、圣疗、复生、激活、暗影恶魔、药水）照常可用。
    //   物品（饰品/药水 on-use）与宠物技能不走这里：物品由调用方按 `itemCast` 排除。
    inline bool LongBurstAllowed(Player* bot, SpellEntry const* spell, bool item)
    {
        if (item || !spell || !bot || !bot->IsAlive() || !bot->IsInWorld() || !bot->GetMap())
            return true;
        if (!bot->IsInCombat())
            return true;                        // 脱战补 buff / 召唤不受影响
        if (bot->GetMap()->IsRaid())
            return true;                        // 团本不限
        if (GetSpellRecoveryTime(spell) <= 120000)
            return true;
        return !OffensiveSpell(spell, false);
    }
    inline bool AllowCast(Unit* caster, SpellEntry const* spell, Item* item, Unit* target, uint32 itemId = 0)
    {
        if (!caster || caster->GetTypeId() != TYPEID_PLAYER) return true;
        Player* bot = static_cast<Player*>(caster);
        if (!bot->GetPlayerbotAI()) return true;
        bool const itemCast = item || itemId != 0;
        if (!targetadmission::AllowsDispelTarget(bot, spell, target,
            uint8((1u << MAX_EFFECT_INDEX) - 1))) return false;
        if (!itemCast && !zuljin::AllowsEagleSpell(bot, spell)) return false;
        if (!targetadmission::AllowsAoePrimary(bot, spell, target)) return false;
        if (!dispelpolicy::AllowsCast(bot, spell, target)) return false;
        // Native cooldown, power, range, LOS and target validity still run after
        // this gate. Explicit pull commands do not inherit rotation restrictions.
        if (!itemCast && (targetadmission::IsManualOpening(bot, caster, spell, target)
            || maulgaropening::Reserved(bot, caster, spell, target))) return true;
        if (!LongBurstAllowed(bot, spell, itemCast)) return false;
        if (!chaincc::Allows(caster, spell, target)) return false;
        if (target && bot->IsFriend(target) && !vexallus::AllowsHealing(bot, target)) return false;
        // This gate also runs before cast-time startup, unlike resolved-target admission.
        if (!targetadmission::AllowsVexallusSpell(bot, caster, spell, target,
            uint8((1u << MAX_EFFECT_INDEX) - 1))) return false;
        if (target && !IsPositiveSpell(spell, bot, target)
            && !PossibleAttackTargetsValue::AllowsTarget(target, bot)
            && !targetadmission::AssignedControl(bot, caster, spell, target)) return false;
        if (!spelladmission::CanAffect(bot, spell, target)
            && !targetadmission::CanPrecastBanish(bot, caster, spell, target)) return false;
        if (!OffensiveSpell(spell, itemCast)) return true;
        return Allows(ForEncounter(bot), true);
    }
} }
