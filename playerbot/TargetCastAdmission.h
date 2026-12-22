#pragma once
#include "playerbot/GruulStrategy.h"
#include "playerbot/encounters/leotheras/leotheras.h"
#include "playerbot/encounters/hydross/hydross.h"
#include "playerbot/EncounterGroupRuntime.h"
#include "playerbot/encounters/maulgar/maulgar.h"
#include "playerbot/encounters/maulgar/maulgar.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "playerbot/strategy/actions/AttackAction.h"
#include "playerbot/CreatureThreatRules.h"
#include "playerbot/CombatControl.h"
#include "Spells/SpellMgr.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/strategy/generic/PullStrategy.h"
#include "playerbot/EncounterTactics.h"
#include "playerbot/KargathArena.h"
#include "playerbot/encounters/janalai/janalai.h"
#include "playerbot/encounters/nightbane/nightbane.h"
#include "playerbot/encounters/akilzon/akilzon.h"
#include "playerbot/NalorakkTactics.h"
#include "playerbot/encounters/kaelthas/kaelthas.h"
#include "playerbot/BossHealingThreat.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/PartyControl.h"
#include "playerbot/InterruptControl.h"
#include "playerbot/encounters/malacrass/malacrass.h"
#include "playerbot/encounters/magtheridon/magtheridon.h"
#include "playerbot/ChainCrowdControl.h"

namespace ai { namespace targetadmission {
    inline bool SpellHasPeriodicDamage(SpellEntry const* e)
    {
        if (!e)
            return false;
        for (int i = 0; i < MAX_EFFECT_INDEX; ++i)
        {
            if (e->Effect[i] != SPELL_EFFECT_APPLY_AURA)
                continue;
            uint32 const aura = e->EffectApplyAuraName[i];
            if (aura == SPELL_AURA_PERIODIC_DAMAGE || aura == SPELL_AURA_PERIODIC_DAMAGE_PERCENT
                || aura == SPELL_AURA_PERIODIC_LEECH)
                return true;
        }
        return false;
    }

    inline bool AllowsMaulgarTarget(Player* bot, Unit* caster, Unit* target)
    {
        return !bot || !target || maulgartarget::Allows(target->GetMapId(), target->GetEntry(),
            bot->GetPlayerbotAI()->IsMelee(bot), caster == bot->GetPet() && bot->getClass() == CLASS_HUNTER);
    }
    inline bool AssignedControl(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target)
    {
        return delrissa::AssignedControl(bot, caster, spell, target)
            || malacrass::AssignedControl(bot, caster, spell, target)
            || maulgarcontrol::AssignedControl(bot, caster, spell, target)
            || magtheridon::AssignedBanish(bot, caster, target, spell)
            || magtheridon::AssignedAbyssalFear(bot, caster, target, spell);
    }
    inline bool MaintainingControlCast(Player* bot)
    {
        Spell* cast = partycontrol::ActiveCast(bot);
        if (!cast || !bot->IsInWorld() || !partycontrol::IsLongControl(cast->m_spellInfo)) return false;
        Unit* target = bot->GetMap()->GetUnit(cast->m_targets.getUnitTargetGuid());
        return target && target->IsAlive() && target->IsInWorld() && target->IsInMap(bot)
            && !target->GetCombatManager().IsInEvadeMode();
    }
    inline bool RefreshesAssignedControl(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target)
    {
        if (!partycontrol::IsLongControl(spell) || !AssignedControl(bot, caster, spell, target)) return false;
        uint32 const first = sSpellMgr.GetFirstSpellInChain(spell->Id);
        for (auto const& application : target->GetSpellAuraHolderMap())
            if (SpellAuraHolder const* holder = application.second)
                if (!holder->IsDeleted() && holder->GetAuraDuration() != 0
                    && (holder->GetId() == spell->Id || (first
                        && sSpellMgr.GetFirstSpellInChain(holder->GetId()) == first))) return true;
        return false;
    }
    inline bool CanPrecastBanish(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target)
    {
        if (!bot || caster != bot || !spell || !target || !target->IsAlive()
            || !target->IsInWorld() || !target->IsInMap(bot)
            || target->GetCombatManager().IsInEvadeMode()
            || sSpellMgr.GetFirstSpellInChain(spell->Id) != 710
            || !AssignedControl(bot, caster, spell, target)) return false;
        uint32 const castMs = GetSpellCastTime(spell, bot);
        for (auto const& application : target->GetSpellAuraHolderMap())
            if (SpellAuraHolder const* holder = application.second)
                if (!holder->IsDeleted() && holder->GetAuraDuration() > 0
                    && uint32(holder->GetAuraDuration()) <= castMs
                    && sSpellMgr.GetFirstSpellInChain(holder->GetId()) == 710) return true;
        return false;
    }
    inline Player* Controller(Unit* caster)
    {
        Player const* owner = caster ? caster->GetControllingPlayer() : nullptr;
        Player* player = const_cast<Player*>(owner);
        return player && player->GetPlayerbotAI() ? player : nullptr;
    }
    inline bool AllowsAttack(Unit* caster, Unit* target, bool* preserveTarget = nullptr)
    {
        if (preserveTarget) *preserveTarget = false;
        Player* bot = Controller(caster);
        if (bot && pullback::HoldDps(bot, caster)) return false;
        if (!leotheras::AllowsTarget(bot, caster, target)) return false;
        if (!hydross::AllowsAttack(bot, target)) return false;
        if (!AllowsMaulgarTarget(bot, caster, target)) return false;
        if(bot && !maulgaropening::AllowsAttack(bot,caster,target))return false;
        // The native swing gate also runs after the tank FSM restarts Attack().
        // A held off-tank must not rebuild threat through automatic melee.
        bool gruulHold=false;
        if(bot && gruul::ThreatHold(bot,target,gruulHold) && gruulHold)return false;
        if (bot && caster == bot)
            if (PullStrategy* pull = PullStrategy::Get(bot->GetPlayerbotAI());
                pull && pull->GetTarget() == target && pull->HasAcceptedPlayerPull()
                && (pull->GetOpeningMode() == PullStrategy::OpeningMode::Push
                    || (pull->GetOpeningMode() == PullStrategy::OpeningMode::Ranged
                        && (!pull->IsPullPendingToStart() || pull->UsesMeleeFallback(target)))))
                return PossibleAttackTargetsValue::AllowsDamageTarget(target, bot, true);

        // Engaged pickups bypass idle-target selection. Native swings still
        // have to yield to a live control or an admitted control cast.
        if (target && target->IsInCombat())
        {
            bool const protectedTarget = bot && (PossibleAttackTargetsValue::ProtectStar(target, bot)
                || PossibleAttackTargetsValue::ProtectBreakableCC(target, bot));
            if (preserveTarget) *preserveTarget = protectedTarget;
            return !protectedTarget;
        }
        return !bot || (PossibleAttackTargetsValue::AllowsDamageTarget(target, bot)
            && kaelthas::MayFocusPhoenix(bot, target)
            && !wizardofoz::ReservedLion(bot, target) && operalovers::AllowsDamage(bot, target)
            && delrissa::AllowsDamage(bot, target) && malacrass::AllowsDamage(bot, target));
    }
    inline bool AllowsPetAutonomousAttack(Unit* caster, Unit* target)
    {
        Player* bot = Controller(caster);
        if (!bot || bot->getClass() != CLASS_HUNTER || caster != bot->GetPet()) return true;
        // Automatic assist/retaliation/LOS may follow the owner's admitted fight,
        // never choose another pack. Explicit pet commands still use AllowsAttack.
        PlayerbotAI* ai = bot->GetPlayerbotAI();
        return target && target == bot->GetVictim() && partypos::EngagedByParty(bot, target)
            && AllowsAttack(caster, target) && !dpsfsm::WaitingForPreparation(ai, target)
            && !AttackAction::WaitingForTankThreat(ai, bot, target);
    }
    inline bool IsReservedOpening(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target)
    {
        // The preparation reservation holds generic attacks, not the opener it
        // reserved. Pets, other spells and other targets still use the normal gate.
        if (caster != bot || !PlayerbotAI::IsTank(bot)) return false;
        PlayerbotAI* ai = bot->GetPlayerbotAI();
        PullStrategy* pull = PullStrategy::Get(ai);
        if (!pull || pull->GetTarget() != target || pull->GetManualPullFailure()
            || ai->GetAiObjectContext()->GetValue<uint32>("spell id", pull->GetSpellName())->Get() != spell->Id)
            return false;
        if (pull->IsPullPendingToStart())
            return dpsfsm::CanExecutePreparedPull(ai, target);
        // Cast-time openers reach emission after OnPullStarted cleared pending.
        // Cancellation clears the target and cannot use this branch.
        return pull->HasPullStarted();
    }
    inline bool IsManualOpening(Player* bot, Unit* caster, SpellEntry const* spell, Unit* primary)
    {
        if (!bot || caster != bot || !spell || !primary || !bot->GetPlayerbotAI()) return false;
        PlayerbotAI* ai = bot->GetPlayerbotAI();
        PullStrategy* pull = PullStrategy::Get(ai);
        return pull && pull->GetTarget() == primary && pull->IsManualPullTarget(primary)
            && !pull->GetManualPullFailure()
            && (pull->IsPullPendingToStart() || pull->HasPullStarted())
            && ai->GetAiObjectContext()->GetValue<uint32>("spell id", pull->GetSpellName())->Get() == spell->Id;
    }
    inline bool AllowsVexallusSpell(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target, uint8 mask)
    {
        // Overload is a damage race. Apply before both CheckCast and emission,
        // including recovery probes waiting for the next ordinary GCD.
        if (bot && spell && caster == bot && spell->Id == 45438 && vexallus::OverloadBoss(bot)) return false;
        if (!bot || !spell || caster != bot || PlayerbotAI::IsTank(bot)
            || !vexallus::EnergyThreatIrrelevant(target) || IsAutoRepeatRangedSpell(spell)) return true;
        if (GetSpellCastTime(spell, bot) != 0 || IsChanneledSpell(spell)) return false;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            if ((mask & (1 << i)) && !spell->EffectApplyAuraName[i]
                && IsSpellEffectDamage(*spell, SpellEffectIndex(i))) return true;
        return false;
    }
    inline bool AllowsUtility(Player* bot, SpellEntry const* spell, Unit* target, uint8 mask)
    {
        if (bot->IsFriend(target)) return true;
        auto const ignore = PossibleAttackTargetsValue::IgnoreModeOf(target);
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            if (mask & (1 << i))
            {
                if (targetpolicy::IgnoresControl(ignore)
                    && partycontrol::IsLongControlEffect(spell, SpellEffectIndex(i))) return false;
                if (targetpolicy::IgnoresDecur(ignore)
                    && (spell->Effect[i] == SPELL_EFFECT_DISPEL
                        || spell->Effect[i] == SPELL_EFFECT_STEAL_BENEFICIAL_BUFF)) return false;
                if (!targetpolicy::IgnoresInterrupt(ignore)) continue;
                if (spell->Effect[i] == SPELL_EFFECT_INTERRUPT_CAST) return false;
                if (spell->Effect[i] != SPELL_EFFECT_APPLY_AURA) continue;
                switch (spell->EffectApplyAuraName[i])
                {
                    case SPELL_AURA_MOD_SILENCE:
                    case SPELL_AURA_MOD_PACIFY_SILENCE: return false;
                    case SPELL_AURA_MOD_STUN:
                    case SPELL_AURA_MOD_FEAR:
                    case SPELL_AURA_MOD_CONFUSE:
                        if (target->IsNonMeleeSpellCasted(false, false, true)) return false;
                        break;
                    default: break;
                }
            }
        return true;
    }
    inline bool AllowsPriorityControl(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target, uint8 mask)
    {
        if (bot->IsFriend(target) || target->GetTypeId() != TYPEID_UNIT
            || !(spell->AuraInterruptFlags & AURA_INTERRUPT_FLAG_DAMAGE)
            || !partycontrol::IsLongControl(spell)) return true;
        bool control = false;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            if (mask & (1 << i))
                control |= partycontrol::IsLongControlEffect(spell, SpellEffectIndex(i));
        if (!control) return true;
        // Only breakable long control separates a target from the damage pack.
        // A star or an explicit encounter assignment may authorize prio 0;
        // ignore cc is still enforced independently by AllowsUtility().
        return PossibleAttackTargetsValue::IsCcMarked(target, bot)
            || AssignedControl(bot, caster, spell, target)
            || wizardofoz::AssignedFear(bot, caster, spell, target)
            || PossibleAttackTargetsValue::PriorityRankOf(target) != 0;
    }
    // Reuse the final utility policy before preparing an explicit dispel target.
    // Ordinary damage probes do not need an ignore-rule lookup here.
    inline bool AllowsDispelTarget(Player* bot, SpellEntry const* spell, Unit* target, uint8 mask)
    {
        if (!bot || !spell || !target) return true;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            if ((mask & (1 << i))
                && (spell->Effect[i] == SPELL_EFFECT_DISPEL
                    || spell->Effect[i] == SPELL_EFFECT_STEAL_BENEFICIAL_BUFF))
                return AllowsUtility(bot, spell, target, mask);
        return true;
    }
    inline bool AllowsAoePrimary(Player*, SpellEntry const*, Unit*)
    {
        // Ignore AOE only excludes a creature from strategy counts. It does
        // not prohibit hitting it or choosing it as the area spell's center.
        return true;
    }
    // These fears disrupt an engaged enemy to interrupt or rescue a party member.
    // Keep IsLongControl's aura protection, but do not require a spare kill target.
    inline bool IsEmergencyFear(SpellEntry const* spell)
    {
        if (!spell) return false;
        switch (sSpellMgr.GetFirstSpellInChain(spell->Id))
        {
            case 6789: // Death Coil
            case 5484: // Howl of Terror
            case 8122: // Psychic Scream
            case 5246: // Intimidating Shout
                return true;
            default: return false;
        }
    }
    inline bool IsEmergencyStun(SpellEntry const* spell)
    {
        if (!spell) return false;
        uint32 const first = sSpellMgr.GetFirstSpellInChain(spell->Id);
        return first == 853 || first == 5211; // Hammer of Justice, Bash
    }

    inline bool AllowsEmergencyControl(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target)
    {
        return caster == bot && (IsEmergencyFear(spell) || IsEmergencyStun(spell))
            && partycontrol::PartyAttackVictim(bot, target)
            && !target->HasBreakableByDamageCrowdControlAura();
    }

    inline bool UtilityOverridesDamageIgnore(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target,
        uint8 mask)
    {
        if (partycontrol::Effects(spell, mask) == partycontrol::None) return false;
        bool damage = false;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            if (mask & (1u << i))
            {
                if (spell->Effect[i] == SPELL_EFFECT_ATTACK_ME
                    || spell->EffectApplyAuraName[i] == SPELL_AURA_MOD_TAUNT) return false;
                damage |= IsSpellEffectDamage(*spell, SpellEffectIndex(i));
            }
        return !damage || AllowsEmergencyControl(bot, caster, spell, target)
            || interrupts::IsPlanningProbe(caster, spell, target)
            || (interrupts::IsInterruptSpell(bot, spell->Id)
                && bot->GetPlayerbotAI()->IsInterruptableSpellCasting(target, spell->Id, mask));
    }

    inline bool AllowsElementalRescue(Player* bot, Unit* caster, Unit* target)
    {
        return partycontrol::IsEarthElemental(bot, caster) && partycontrol::PartyAttackVictim(bot, target)
            && !PossibleAttackTargetsValue::ProtectStar(target, bot)
            && !PossibleAttackTargetsValue::ProtectBreakableCC(target, bot);
    }
    inline bool AllowsLongControl(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target,
        bool direct, bool assigned)
    {
        if (assigned || IsEmergencyFear(spell) || wizardofoz::AssignedFear(bot, caster, spell, target))
            return true;

        // A cast that passed startup keeps its control slot when the damage
        // queue changes during the cast. Only its own resolved target qualifies.
        if (direct)
            if (Spell* cast = partycontrol::ActiveCast(caster))
                if (cast->IsExecutedCurrently() && cast->GetCastTime() > 0 && cast->m_spellInfo == spell
                    && cast->m_targets.getUnitTargetGuid() == target->GetObjectGuid())
                    return true;
        return PossibleAttackTargetsValue::CanStartCrowdControl(target, bot, caster);
    }

    inline bool Allows(Unit* caster, SpellEntry const* spell, Unit* target, uint8 mask, bool direct, Unit* primary = nullptr)
    {
        Player* bot = Controller(caster);
        if (!bot || !spell || !target) return true;
        bool const preload=caster==bot && bot->getClass()==CLASS_WARLOCK && leotheras::IsBoss(target)
            && leotheras::PreloadDot(bot,target,sSpellMgr.GetFirstSpellInChain(spell->Id));
        if (!preload && !leotheras::AllowsTarget(bot, caster, target)) return false;
        if (!hydross::AllowsSpell(bot, caster, target, spell, mask)) return false;
        if (!preload && leotheras::IsBoss(target) && !PlayerbotAI::IsTank(bot)
            && SpellHasPeriodicDamage(spell) && leotheras::ReserveDirectDamage(target,
                uint32(std::max<int32>(0,GetSpellDuration(spell)))+GetSpellCastTime(spell,nullptr))) return false;
        if (caster == bot && !nightbane::AllowsSpell(bot, spell)) return false;
        // Before opener shortcuts and for native secondary targets as well.
        if (!AllowsMaulgarTarget(bot, caster, target)) return false;
        if (!AllowsUtility(bot, spell, target, mask)) return false;
        if (!AllowsPriorityControl(bot, caster, spell, target, mask)) return false;
        if(target->IsPlayer() && maulgaropening::Salvation(spell)
            && encountergroup::PlannedTank(bot,static_cast<Player*>(target)))return false;
        if(!maulgaropening::AllowsSpell(bot,caster,spell,target))return false;
        if(maulgaropening::Reserved(bot,caster,spell,target))return true;
        // Apply to native secondary targets as well as the planning probe, before
        // manual opener/control shortcuts. Buffs and resurrection keep their rules.
        if (encountergroup::Active(bot))
        {
            // Krosh's shield must reach his designated mage; removing it with
            // Purge, Dispel Magic or another mage's Spellsteal leaves the tank bare.
            if (target->GetMapId() == 565 && target->GetEntry() == 18832
                && target->HasAura(33054) && encountergroup::HasAssignedOwner(bot, target))
                for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
                    if (mask & (1 << i))
                    {
                        if (spell->Effect[i] == SPELL_EFFECT_DISPEL) return false;
                        if (spell->Effect[i] == SPELL_EFFECT_STEAL_BENEFICIAL_BUFF
                            && (caster != bot || bot->getClass() != CLASS_MAGE
                                || encountergroup::Owner(bot, target) != bot)) return false;
                    }
            bool healing = false, offense = false, groupTaunt = false;
            for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
                if (mask & (1 << i))
                {
                    healing |= spell->Effect[i] == SPELL_EFFECT_HEAL
                        || spell->Effect[i] == SPELL_EFFECT_HEAL_MECHANICAL
                        || spell->Effect[i] == SPELL_EFFECT_HEAL_PCT
                        || spell->Effect[i] == SPELL_EFFECT_HEAL_MAX_HEALTH
                        || spell->EffectApplyAuraName[i] == SPELL_AURA_PERIODIC_HEAL
                        || spell->EffectApplyAuraName[i] == SPELL_AURA_SCHOOL_ABSORB;
                    offense |= IsSpellEffectDamage(*spell, SpellEffectIndex(i))
                        || spell->Effect[i] == SPELL_EFFECT_ATTACK_ME
                        || spell->EffectApplyAuraName[i] == SPELL_AURA_MOD_TAUNT;
                    groupTaunt |= spell->Effect[i] == SPELL_EFFECT_ATTACK_ME
                        || spell->EffectApplyAuraName[i] == SPELL_AURA_MOD_TAUNT;
                }
            if (bot->IsFriend(target))
            {
                // [2026-12-10 站长口径] 坦克的 HoT/护盾/治疗不受战斗小组边界限制，
                //   否则别的组的奶德/恢复萨无法维持主坦 HoT。
                bool const tankPatient = encountergroup::IsAssignedTank(bot, target)
                    || (target->GetTypeId() == TYPEID_PLAYER
                        && PlayerbotAI::IsTank(static_cast<Player*>(target)));
                if (healing && !tankPatient && !encountergroup::AllowsHealing(bot, target)) return false;
            }
            else if (offense && !encountergroup::AllowsTarget(bot, target)) return false;
            if (groupTaunt && encountergroup::HasAssignedOwner(bot, target)
                && encountergroup::Owner(bot, target) != bot) return false;
        }
        if (direct && !AllowsAoePrimary(bot, spell, target)) return false;
        // A manual command authorizes its original opener and native chain
        // targets. Keep automatic rotations behind their ordinary safety gates.
        bool chain = false;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            chain |= spell->EffectChainTarget[i] > 1 && spell->EffectImplicitTargetA[i] == TARGET_UNIT_ENEMY;
        Unit* const openingTarget = direct ? target : primary;
        if ((direct || chain) && IsManualOpening(bot, caster, spell, openingTarget)
            && IsReservedOpening(bot, caster, spell, openingTarget))
            return !direct || PossibleAttackTargetsValue::AllowsDamageTarget(target, bot, true);
        if (!chaincc::Allows(caster, spell, openingTarget)) return false;
        if (direct && !AllowsVexallusSpell(bot, caster, spell, target, mask)) return false;
        if (spell->Id == 31789 && bot->IsFriend(target))
            if (Creature* boss = nalorakk::ActiveBoss(bot); boss && boss->GetVictim() == target
                && nalorakk::DeferPickup(bot, boss)) return false;
        if (direct && bot->IsFriend(target) && !vexallus::AllowsHealing(bot, target)) return false;
        if (bot->IsFriend(target))
        {
            bool const allowed = bosshealing::Allows(bot, caster, target, spell, mask);
            if (!allowed && bot->GetMapId() == 565 && std::getenv("BOT_KARA_AUDIT"))
                sLog.outString("[MAULGAR-HEAL-GATE] tick=%u bot=%u patient=%u spell=%u gate=healing-threat phase=resolved-target direct=%u",
                    WorldTimer::getMSTime(), bot->GetGUIDLow(), target->GetGUIDLow(), spell->Id, uint32(direct));
            return allowed;
        }
        bool hostile = false, taunt = false, interrupt = false, damage = false, disruption = false;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            if (mask & (1 << i))
            {
                hostile |= !IsPositiveEffect(spell, SpellEffectIndex(i), caster, target);
                damage |= IsSpellEffectDamage(*spell, SpellEffectIndex(i));
                interrupt |= spell->Effect[i] == SPELL_EFFECT_INTERRUPT_CAST
                    || (spell->Effect[i] == SPELL_EFFECT_APPLY_AURA
                        && (spell->EffectApplyAuraName[i] == SPELL_AURA_MOD_SILENCE
                            || spell->EffectApplyAuraName[i] == SPELL_AURA_MOD_PACIFY_SILENCE));
                disruption |= spell->Effect[i] == SPELL_EFFECT_INTERRUPT_CAST
                    || (spell->Effect[i] == SPELL_EFFECT_APPLY_AURA
                        && (spell->EffectApplyAuraName[i] == SPELL_AURA_MOD_SILENCE
                            || spell->EffectApplyAuraName[i] == SPELL_AURA_MOD_STUN));
                taunt |= spell->Effect[i] == SPELL_EFFECT_ATTACK_ME
                    || spell->EffectApplyAuraName[i] == SPELL_AURA_MOD_TAUNT;
            }
        if (!hostile) return true;
        if ((damage || taunt) && !hydross::AllowsTarget(bot, target)
            && (direct || taunt || caster != bot || !hydross::AllowsCollectorSplash(bot, target, spell)))
            return false;
        if ((damage || taunt) && pullback::HoldDps(bot, caster)) return false;
        bool const predictsImmune = caster == bot && damage && target->GetTypeId() == TYPEID_UNIT
            && ai::combatcontrol::IsImmuneToTaunt(target);
        if (predictsImmune && AttackAction::WaitingForCastThreat(bot, target, spell)) return false;
        if(taunt && !gruul::AllowsTaunt(bot,target))return false;
        // Interrupt-bearing attacks (including Earth Shock) are not fillers.
        if (interrupt && (!target->IsInterruptible() || !encountertactics::InterruptWindowOpen(target)
            || !target->IsNonMeleeSpellCasted(false, false, true))) return false;
        // Instant class stuns used to stop a live cast share its deadline.
        // Ordinary cast-time crowd control and stuns on idle targets keep their
        // own control rules.
        if (disruption && target->IsNonMeleeSpellCasted(false, false, true)
            && interrupts::IsInterruptSpell(bot, spell->Id)
            && !encountertactics::InterruptWindowOpen(target)) return false;
        if (direct)
        {
            // A real aura may be renewed by its assigned controller. Another
            // member already casting control still owns the next application.
            bool const pending = RefreshesAssignedControl(bot, caster, spell, target)
                ? partycontrol::PendingLongControl(bot, caster, target)
                : partycontrol::Pending(bot, caster, target, partycontrol::Effects(spell, mask));
            if (pending) return false;
        }
        // Clear native phoenixes and eggs before pushing the gravity phase.
        // This also applies to tank/pet damage and collateral on the boss.
        if (damage && (!kaelthas::AllowsTarget(bot, target) || !nightbane::AllowsTarget(bot, target))) return false;
        // Early phoenixes may take collateral while DPS keeps its boss target.
        if (direct && damage && !kaelthas::MayFocusPhoenix(bot, target)) return false;
        if (nalorakk::DeferPickup(bot, target))
            for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
                if ((mask & (1 << i)) && (taunt || spell->Effect[i] == SPELL_EFFECT_CHARGE)) return false;
        // A native Pure Energy has only a few hit points. Keep its collector on
        // instant direct hits or ranged weapon fire even when the quick action
        // is on cooldown; ordinary rotations must not spend this GCD on a curse
        // or start another cast-time spell. Ordinary-mode tank collateral remains admitted.
        // Native spell resolution already misses an evading creature. Ignore it
        // as collateral instead of letting it veto an otherwise legal area cast.
        if (target->GetTypeId() == TYPEID_UNIT && target->GetCombatManager().IsInEvadeMode()) return !direct;
        if (damage && PossibleAttackTargetsValue::ProtectBreakableCC(target, bot)) return false;
        // The engine chooses Multi-Shot/Volley secondary targets independently
        // of the FSM's primary target. Do not pull another pack with collateral.
        if (damage && !direct && bot->getClass() == CLASS_HUNTER
            && !partypos::EngagedByParty(bot, target)) return false;
        bool const assignedControl = AssignedControl(bot, caster, spell, target);
        bool const longControl = partycontrol::IsLongControl(spell);
        bool const emergencyFear = IsEmergencyFear(spell);
        if (emergencyFear && (target->HasBreakableByDamageCrowdControlAura()
            || !partypos::EngagedByParty(bot, target))) return false;
        if (longControl && !AllowsLongControl(bot, caster, spell, target, direct, assignedControl)) return false;
        if ((delrissa::Reserved(bot, target) || malacrass::Reserved(bot, target)) && !assignedControl) return false;
        if (damage && (!delrissa::AllowsDamage(bot, target) || !malacrass::AllowsDamage(bot, target))) return false;
        if (!nalorakk::AllowsDamage(bot, target))
        {
            // Keep rage and mitigation upkeep during the handoff. Ordinary
            // swings stay enabled; other threat skills wait for stable aggro.
            uint32 const first = sSpellMgr.GetFirstSpellInChain(spell->Id);
            bool upkeep = first == 6343 || first == 99 || first == 1160;
            if (first == 7386)
                for (auto const& aura : target->GetSpellAuraHolderMap())
                    if (sSpellMgr.GetFirstSpellInChain(aura.first) == 7386
                        && aura.second->GetAuraDuration() > 0 && aura.second->GetAuraDuration() <= 3000)
                    { upkeep = true; break; }
            if (!upkeep) return false;
        }
        if (damage && (direct || !PlayerbotAI::IsTank(bot)
            || (target->GetMapId() == vexallus::MapId && !target->GetMap()->IsRegularDifficulty()))
            && !vexallus::AllowsTarget(target, bot)) return false;
        if (target->GetMapId() == 568 && target->GetEntry() == NPC_AKILZON
            && (akilzon::OpeningHeld(bot, target)
                || (taunt && akilzon::MainTank(bot) && akilzon::MainTank(bot) != bot)))
            return false;
        if (!kargath::AllowsTarget(bot, target)) return false;
        if (!janalai::AllowsTarget(bot, target) && (direct || janalai::IsHatcher(target) || taunt)) return false;
        if (taunt && target->GetEntry() == NPC_JANALAI && janalai::ActiveInstance(bot)
            && janalai::AssignTanks(bot).main != bot) return false;
        auto const ignore = PossibleAttackTargetsValue::IgnoreModeOf(target);
        if (damage && targetpolicy::IgnoresThreat(ignore) && !target->IsInCombat()
            && !PossibleAttackTargetsValue::AllowsTarget(target, bot)) return false;
        if (target->GetMapId() == 568 && target->GetEntry() == akilzon::Eagle)
        {
            if (bot->getClass() == CLASS_WARLOCK && spell->Id == akilzon::SeedExplosion) return true;
            if (!PossibleAttackTargetsValue::AllowsTarget(target, bot)) return false;
        }
        if (disruption)
        {
            bool const allowed = encountertactics::InterruptAllowed(target)
                || interrupts::IsPlanningProbe(caster, spell, target);
            if (std::getenv("BOT_KARA_AUDIT"))
            {
                size_t count = 0;
                auto const* rules = spread::InterruptTimingRules(count);
                for (CurrentSpellTypes type : {CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL})
                    if (Spell* cast = target->GetCurrentSpell(type))
                    {
                        if (cast->getState() != SPELL_STATE_CASTING && cast->getState() != SPELL_STATE_CHANNELING)
                            continue;
                        for (size_t i = 0; i < count; ++i)
                            if (rules[i].mapId == target->GetMapId() && rules[i].entry == target->GetEntry()
                                && rules[i].spell == cast->m_spellInfo->Id)
                                sLog.outError("[ENCOUNTER-INTERRUPT] tick=%u inst=%u bot=%u caster=%u spell=%u target=%u targetSpell=%u state=%u remaining=%u allowed=%u direct=%u",
                                    WorldTimer::getMSTime(), bot->GetInstanceId(), bot->GetGUIDLow(), caster->GetGUIDLow(),
                                    spell->Id, target->GetGUIDLow(), cast->m_spellInfo->Id, uint32(cast->getState()),
                                    cast->GetCastedTime(), uint32(allowed), uint32(direct));
                    }
            }
            if (!allowed) return false;
        }
        bool const star = PossibleAttackTargetsValue::ProtectStar(target, bot);
        if (star && (damage || taunt)) return false;
        PullStrategy* pull = PullStrategy::Get(bot->GetPlayerbotAI());
        bool const manualTarget = direct && pull && pull->IsManualPullTarget(target);
        bool const damageIgnored = !manualTarget && !targetpolicy::Allows(ignore, PlayerbotAI::IsTank(bot));
        bool const admittedUtility = damageIgnored && !taunt
            && UtilityOverridesDamageIgnore(bot, caster, spell, target, mask);
        if (damageIgnored && !admittedUtility
            && !(star && !damage && !taunt && !targetpolicy::IgnoresAll(ignore))) return false;
        if (wizardofoz::ReservedLion(bot, target))
            return wizardofoz::AssignedFear(bot, caster, spell, target);
        if (damage && !operalovers::AllowsDamage(bot, target)) return false;
        if (direct && !IsReservedOpening(bot, caster, spell, target)
            && dpsfsm::WaitingForPreparation(bot->GetPlayerbotAI(), target)) return false;
        if (damage && direct && !AttackAction::IsDamageArea(spell)
            && akilzon::GauntletDamageHeld(bot, target)) return false;
        // Elite damage must recheck current threat when each hit is emitted,
        // before the interrupt/control shortcuts and ordinary AOE allowance.
        if (AttackAction::IsDamageArea(spell) && AttackAction::IsEliteThreatTarget(target)
            && AttackAction::WaitingForTankThreat(bot->GetPlayerbotAI(), bot, target, spell)) return false;
        // Utility admitted despite damage ignore still passes its own
        // effect, encounter and protected-control checks above.
        if (admittedUtility || star || assignedControl || emergencyFear || (IsEmergencyStun(spell)
            && AllowsEmergencyControl(bot, caster, spell, target))
            || (spell->Id == partycontrol::AngeredEarth && AllowsElementalRescue(bot, caster, target))
            || (longControl && !damage) || (interrupt
            && bot->GetPlayerbotAI()->IsInterruptableSpellCasting(target, spell->Id, mask))) return true;
        // The cast entry admitted the full footprint using its 50% budget.
        // Ordinary collateral may OT; elites passed the strict gate above.
        // Target/CC/mechanic restrictions above still apply.
        if (AttackAction::IsDamageArea(spell) && !AttackAction::UsesRankedTankCeiling(target, bot)
            && !creaturecombat::GetThreatRule(target->GetMapId(), target->GetEntry()).Enabled()) return true;
        return !AttackAction::WaitingForTankThreat(bot->GetPlayerbotAI(), bot, target, spell)
            && (predictsImmune || !direct || caster != bot || !AttackAction::WaitingForCastThreat(bot, target, spell));
    }
} }
