#include "playerbot/BossBurstControl.h"
#include "playerbot/playerbot.h"
#include "playerbot/encounters/hydross/hydross.h"
#include "playerbot/ChainCrowdControl.h"
#include "playerbot/PartyControl.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "playerbot/strategy/actions/AttackAction.h"
#include "Spells/BotCastTrace.h"
#include "playerbot/CombatCooldowns.h"
#include "playerbot/DispelPolicy.h"
#include "playerbot/TargetCastAdmission.h"
#include "playerbot/SpellTargetAdmission.h"
#include "playerbot/encounters/zuljin/zuljin.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "Spells/Spell.h"
#include "Spells/SpellMgr.h"
#include "Entities/Item.h"
#include <cctype>

#include "playerbot/encounters/curator/curator.h"
#include "playerbot/encounters/kaelthas/kaelthas.h"
#include "playerbot/encounters/malacrass/malacrass.h"
#include "playerbot/encounters/delrissa/delrissa.h"
#include "playerbot/encounters/maulgar/maulgar.h"
#include "playerbot/encounters/prince/prince.h"
#include "playerbot/encounters/vexallus/vexallus.h"

namespace ai::bossburst
{
    bool ManualPartyHasteCast::Applies(Player* bot, SpellEntry const* spell, Unit* target, bool itemCast)
    {
        return !itemCast && bot == activeBot && target == bot && spell
            && spell->Id == activeSpell && (activeSpell == 32182u || activeSpell == 2825u);
    }

    bool OffensiveSpell(SpellEntry const* spell, bool item, unsigned depth)
    {
        if (!spell || depth > 2) return false;
        std::string name = spell->SpellName[0];
        for (char& c : name) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (OffensiveCooldown(name)) return true;
        // Power Circle's script applies Limitless Power (45044) outside EffectTriggerSpell.
        if (item && spell->Id == 45043) return true;
        for (int i = 0; i < MAX_EFFECT_INDEX; ++i)
        {
            if (item)
            {
                // On-use damage/attack/haste/crit effects include DPS trinkets
                // and haste/destruction potions. Restorative effects stay usable.
                switch (spell->EffectApplyAuraName[i])
                {
                    case SPELL_AURA_MOD_TARGET_RESISTANCE:
                        // Armor penetration (e.g. Icon of Unyielding Courage) lowers target armor.
                        if ((spell->EffectMiscValue[i] & SPELL_SCHOOL_MASK_NORMAL)
                            && spell->CalculateSimpleValue(SpellEffectIndex(i)) < 0) return true;
                        break;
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
    // [2026-12-31] 五人本首领与团本不限爆发冷却时长，五人本小怪 3 分钟，野外 2 分钟。
    //   取 `max(RecoveryTime, CategoryRecoveryTime)`（两者择一适用，不能相加；
    //   GCD `StartRecoveryTime` 更不能算进来），且只拦 `OffensiveSpell()` 认定的爆发类 ——
    //   保命/治疗/复活/资源类（盾墙、圣疗、复生、激活、暗影恶魔、药水）照常可用。
    //   物品（饰品/药水 on-use）与宠物技能不走这里：物品由调用方按 `itemCast` 排除。
    bool LongBurstAllowed(Player* bot, SpellEntry const* spell, bool item, Unit* target)
    {
        if (item || !spell || !bot || !bot->IsAlive() || !bot->IsInWorld() || !bot->GetMap())
            return true;
        if (!bot->IsInCombat())
            return true;                        // 脱战补 buff / 召唤不受影响
        if (bot->GetMap()->IsRaid())
            return true;                        // 团本不限
        if (GetSpellRecoveryTime(spell) <= (bot->GetMap()->IsDungeon() ? 180000 : 120000))
            return true;
        return !OffensiveSpell(spell, false)
            || (bot->GetMap()->IsDungeon() && combatcooldowns::HasBossBurstTarget(bot, spell, target));
    }
    bool CheckCast(Unit* caster, SpellEntry const* spell, Item* item, Unit* target,
        uint32 itemId, bool& threatRejected)
    {
        threatRejected = false;
        if (!caster) return true;
        if (caster->GetTypeId() != TYPEID_PLAYER)
        {
            // Native PetAI also enters this gate. Leave the owner's action bar untouched.
            if (caster->IsCreature() && static_cast<Creature*>(caster)->IsPet()
                && caster->IsInWorld() && caster->GetMapId() == 568 && spell)
                if (Player* owner = targetadmission::Controller(caster))
                    return zuljin::AllowsPetSpell(owner, spell->Id);
            return true;
        }
        Player* bot = static_cast<Player*>(caster);
        if (!bot->GetPlayerbotAI()) return true;
        auto reject = [&](char const* stage)
        {
            if (std::getenv("BOT_KARA_AUDIT") && bot->GetMapId()==delrissa::MapId && spell
                && target && (partycontrol::IsLongControl(spell) || delrissa::AssignedControl(bot, caster, spell, target)))
                sLog.outError("[DELRISSA-REJECT] inst=%u owner=%u target=%u spell=%u stage=%s",
                    bot->GetInstanceId(), bot->GetGUIDLow(), target->GetEntry(), spell->Id, stage);
            botcasttrace::Record(bot, spell ? spell->Id : 0, target ? target->GetGUIDLow() : 0, stage);
            return false;
        };
        bool const itemCast = item || itemId != 0;
        if (!targetadmission::AllowsDispelTarget(bot, spell, target,
            uint8((1u << MAX_EFFECT_INDEX) - 1))) return reject("policy-dispel-target");
        if (!itemCast && !zuljin::AllowsEagleSpell(bot, spell)) return reject("policy-zuljin");
        if (!targetadmission::AllowsAoePrimary(bot, spell, target)) return reject("policy-aoe-primary");
        if (!dispelpolicy::AllowsCast(bot, spell, target)) return reject("policy-dispel");
        // Native cooldown, power, range, LOS and target validity still run after
        // this gate. Explicit pull commands do not inherit rotation restrictions.
        if (!itemCast && (targetadmission::IsManualOpening(bot, caster, spell, target)
            || maulgaropening::Reserved(bot, caster, spell, target))) return true;
        bool const manualHaste = ManualPartyHasteCast::Applies(bot, spell, target, itemCast);
        if (!manualHaste && !LongBurstAllowed(bot, spell, itemCast, target)) return reject("policy-long-burst");
        if (!chaincc::Allows(caster, spell, target)) return reject("policy-chain-control");
        if (target && bot->IsFriend(target) && !vexallus::AllowsHealing(bot, target)) return reject("policy-vexallus-healing");
        // This gate also runs before cast-time startup, unlike resolved-target admission.
        if (!targetadmission::AllowsDirectSpell(bot, caster, spell, target,
            uint8((1u << MAX_EFFECT_INDEX) - 1))) return reject("policy-vexallus-spell");
        bool assignedHelperControl = false;
        if (target && !IsPositiveSpell(spell, bot, target))
        {
            bool const assigned = targetadmission::AssignedControl(bot, caster, spell, target);
            // Only Wisdom may use the collector's white-swing window on Hydross.
            // The parent checks the seal. After consuming it, spell_judgement
            // casts rank 4 Wisdom separately through this same startup gate.
            bool const wisdom = caster == bot && (spell->Id == 20271 || spell->Id == 27164)
                && hydross::HasFormation(target)
                && hydross::CollectorRecoveryBoss(bot) == target
                && !PossibleAttackTargetsValue::ProtectStar(target, bot)
                && !PossibleAttackTargetsValue::ProtectBreakableCC(target, bot);
            bool const utility = wisdom || targetadmission::CharmDispelTarget(bot, caster, spell, target)
                || (!targetpolicy::Allows(PossibleAttackTargetsValue::IgnoreModeOf(target), PlayerbotAI::IsTank(bot))
                    && targetadmission::UtilityOverridesDamageIgnore(bot, caster, spell, target, EFFECT_MASK_ALL));
            // Check the long-control slot at startup. The damage target gate
            // also protects casts in progress, including this spell's target.
            if (partycontrol::IsLongControl(spell))
            {
                if (!targetadmission::AllowsUtility(bot, spell, target, EFFECT_MASK_ALL))
                    return reject("policy-control-utility");
                if (!targetadmission::AllowsPriorityControl(bot, caster, spell, target, EFFECT_MASK_ALL))
                    return reject("policy-control-priority");
                if (!assigned && !PossibleAttackTargetsValue::AllowsTargetWithoutControl(target, bot, false, utility))
                    return reject("policy-control-target");
                if (!targetadmission::AllowsLongControl(bot, caster, spell, target, true, assigned))
                    return reject("policy-control-reservation");
                // Assigned helpers are protected from tank damage. Their controller
                // must be able to start pure CC before the tank builds a damage lead.
                assignedHelperControl = assigned && (malacrass::IsActor(target) || delrissa::Leader(target));
                if (assignedHelperControl)
                    for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
                        if (IsSpellEffectDamage(*spell, SpellEffectIndex(i)) || spell->EffectTriggerSpell[i])
                            assignedHelperControl = false;
            }
            else if (utility)
            {
                if (!targetadmission::AllowsUtility(bot, spell, target, EFFECT_MASK_ALL))
                    return reject("policy-control-utility");
                if (!PossibleAttackTargetsValue::AllowsTargetWithoutControl(target, bot, false, utility))
                    return reject("policy-attack-target");
            }
            else if (!assigned && !PossibleAttackTargetsValue::AllowsTarget(target, bot)) return reject("policy-attack-target");
        }
        if (!spelladmission::CanAffect(bot, spell, target)
            && !targetadmission::CanPrecastBanish(bot, caster, spell, target)) return reject("policy-cannot-affect-target");
        if (assignedHelperControl && std::getenv("BOT_KARA_AUDIT") && delrissa::Leader(target)
            && AttackAction::WaitingForCastThreat(bot, target, spell))
            sLog.outError("[DELRISSA-CC-THREAT] inst=%u owner=%u target=%u spell=%u bypassed=1",
                bot->GetInstanceId(), bot->GetGUIDLow(), target->GetEntry(), spell->Id);
        if (!assignedHelperControl && AttackAction::WaitingForCastThreat(bot, target, spell))
        {
            threatRejected = true;
            return reject("policy-crit-threat");
        }
        if (manualHaste) return true;
        if (!combatcooldowns::AllowCast(bot, spell, itemCast, target)) return reject("policy-combat-cooldown");
        if (!OffensiveSpell(spell, itemCast)) return true;
        if (!Allows(ForEncounter(bot), true)) return reject("policy-encounter-offense");
        return true;
    }

    // Preserve the core cast-gate callback signature.
    bool AllowCast(Unit* caster, SpellEntry const* spell, Item* item, Unit* target, uint32 itemId)
    {
        bool threatRejected;
        return CheckCast(caster, spell, item, target, itemId, threatRejected);
    }

    bool Held(Player* bot, char const* action)
    {
        if (!OffensiveCooldown(action) || ForEncounter(bot) != Decision::Hold) return false;
        curator::NoteBurstHeld(bot, action);
        return true;
    }

    Decision ForEncounter(Player* bot)
    {
        if (!bot || !bot->IsAlive() || !bot->IsInWorld() || !bot->IsInCombat()) return Decision::Inherit;
        using Provider = Decision (*)(Player*);
        static Provider const providers[] = {
            vexallus::BurstDecision, kaelthas::BurstDecision, prince::BurstDecision, curator::BurstDecision
        };
        for (auto provider : providers)
        {
            Decision const decision = provider(bot);
            if (decision != Decision::Inherit) return decision;
        }
        return Decision::Inherit;
    }

    bool Tick(PlayerbotAI* ai, Stage stage, Actions const& actions)
    {
        if (!ai || !ai->GetBot()) return false;
        if (stage == Stage::Shield) return maulgarmovement::TryShieldBurst(ai, actions);
        if (stage == Stage::GroupHaste) return prince::TryBurst(ai, actions, true);
        using Provider = bool (*)(PlayerbotAI*, Actions const&);
        static Provider const providers[] = {kaelthas::TryBurst, vexallus::TryBurst, curator::TryBurst};
        for (auto provider : providers) if (provider(ai, actions)) return true;
        return prince::TryBurst(ai, actions, false);
    }
}
