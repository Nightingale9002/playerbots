#include "playerbot/TargetCastAdmission.h"
#include "playerbot/EncounterSpread.h"
#include "playerbot/playerbot.h"
#include "playerbot/EncounterCombat.h"
#include "playerbot/EncounterGroupRuntime.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "playerbot/strategy/actions/AttackAction.h"
#include "playerbot/CreatureThreatRules.h"
#include "playerbot/CombatControl.h"
#include "Spells/SpellMgr.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/strategy/DpsFsmPolicy.h"
#include "playerbot/strategy/generic/PullStrategy.h"
#include "playerbot/EncounterTactics.h"
#include "playerbot/BossHealingThreat.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/PartyControl.h"
#include "playerbot/encounters/the_eye_kaelthas/the_eye_kaelthas.h"
#include "playerbot/DispelPolicy.h"
#include "playerbot/InterruptControl.h"
#include "playerbot/ChainCrowdControl.h"

namespace ai { namespace targetadmission {
    bool SpellHasPeriodicDamage(SpellEntry const* e)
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

    bool MaintainingControlCast(Player* bot)
    {
        Spell* cast = partycontrol::ActiveCast(bot);
        if (!cast || !bot->IsInWorld() || !partycontrol::IsLongControl(cast->m_spellInfo)) return false;
        Unit* target = bot->GetMap()->GetUnit(cast->m_targets.getUnitTargetGuid());
        return target && target->IsAlive() && target->IsInWorld() && target->IsInMap(bot)
            && !target->GetCombatManager().IsInEvadeMode();
    }
    bool RefreshesAssignedControl(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target)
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
    bool CanPrecastBanish(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target)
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
    Player* Controller(Unit* caster)
    {
        Player const* owner = caster ? caster->GetControllingPlayer() : nullptr;
        Player* player = const_cast<Player*>(owner);
        return player && player->GetPlayerbotAI() ? player : nullptr;
    }
    bool AllowsAttack(Unit* caster, Unit* target, bool* preserveTarget)
    {
        if (preserveTarget) *preserveTarget = false;
        Player* bot = Controller(caster);
        if (!AllowsEncounterAttack(bot, caster, target)) return false;
        // The native swing gate also runs after the tank FSM restarts Attack().
        // A held off-tank must not rebuild threat through automatic melee.
        if (bot && encountercombat::ThreatFor(bot, target).Holds()) return false;
        if (bot && caster == bot)
            if (PullStrategy* pull = PullStrategy::Get(bot->GetPlayerbotAI());
                pull && pull->GetTarget() == target && pull->HasAcceptedPlayerPull()
                && (pull->GetOpeningMode() == PullStrategy::OpeningMode::Push
                    || (pull->GetOpeningMode() == PullStrategy::OpeningMode::Ranged
                        && (!pull->IsPullPendingToStart() || pull->UsesMeleeFallback(target)))))
                return PossibleAttackTargetsValue::AllowsDamageTarget(target, bot, true);

        // Only the assigned Infinity Blade wielder can break this charm
        // by swinging. Spell admission and pet attacks keep CC protection.
        if (bot && caster == bot && bot->GetMapId() == 550
            && the_eye_kaelthas::AssignedDaggerSwing(bot, target)) return true;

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
            && AllowsIdleAttack(bot, target));
    }
    bool AllowsPetAutonomousAttack(Unit* caster, Unit* target)
    {
        Player* bot = Controller(caster);
        if (!bot || caster != bot->GetPet()) return true;
        if (encountercombat::RecallPet(bot,target)) return false;
        if (bot->getClass() != CLASS_HUNTER) return true;
        // Automatic assist/retaliation/LOS may follow the owner's admitted fight,
        // never choose another pack. Explicit pet commands still use AllowsAttack.
        PlayerbotAI* ai = bot->GetPlayerbotAI();
        return target && target == bot->GetVictim() && partypos::EngagedByParty(bot, target)
            && AllowsAttack(caster, target) && !dpsfsm::WaitingForPreparation(ai, target)
            && !AttackAction::WaitingForTankThreat(ai, bot, target);
    }
    bool AllowsOpeningBounce(Player* bot, Unit* primary, Unit* target)
    {
        if (!primary || !target || PossibleAttackTargetsValue::IsCcMarked(target, bot)
            || PossibleAttackTargetsValue::ProtectBreakableCC(target, bot)
            || !PossibleAttackTargetsValue::AllowsDamageTarget(target, bot)) return false;
        if (partypos::EngagedByParty(bot, target)) return true;
        // Only the selected pack's registered spawn group shares the opener.
        auto& spawns = bot->GetMap()->GetSpawnManager();
        auto const pack = spawns.GetGroupIdForObject(primary->GetObjectGuid());
        return pack && !target->IsInCombat() && spawns.GetGroupIdForObject(target->GetObjectGuid()) == pack;
    }

    bool AllowsConsecrationHit(Player* bot, Unit* target)
    {
        return (partypos::EngagedByParty(bot, target) || (PlayerbotAI::IsTank(bot) && encountercombat::CommittedWaveTarget(bot, target)))
            && !PossibleAttackTargetsValue::IsCcMarked(target, bot)
            && !PossibleAttackTargetsValue::ProtectBreakableCC(target, bot);
    }

    bool AllowsOpeningChain(Player* bot, Unit* primary, SpellEntry const* spell)
    {
        // Use the core's candidate collector and nearest-hop filter without
        // preparing a cast, rolling hits or consuming a spell modifier.
        struct Preview final : Spell
        {
            using Spell::Spell;
            bool Safe(Player* owner, Unit* first, SpellEffectIndex index)
            {
                m_targets.setUnitTarget(first);
                float minimum = 0.f, radius = 0.f;
                GetChainJumpRange(m_spellInfo, index, minimum, radius);
                UnitList candidates;
                FillAreaTargets(candidates, radius, 0.f, PUSH_TARGET_CENTER, SPELL_TARGETS_CHAIN_ATTACKABLE);
                candidates.remove_if([&](Unit* enemy)
                {
                    return enemy == first || !enemy->IsVisibleForOrDetect(owner, owner, false, false, true, false,
                        m_spellInfo->HasAttribute(SPELL_ATTR_EX6_IGNORE_PHASE_SHIFT))
                        || !CheckTarget(enemy, index, false, false);
                });
                candidates.push_front(first);
                uint32 count = m_spellInfo->EffectChainTarget[index];
                owner->ApplySpellMod(m_spellInfo->Id, SPELLMOD_JUMP_TARGETS, count, false);
                FilterTargetMap(candidates, m_filteringScheme[index][0], count);
                for (Unit* enemy : candidates)
                    if (enemy != first && !AllowsOpeningBounce(owner, first, enemy)) return false;
                return true;
            }
        };
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            if (spell->EffectChainTarget[i] > 1 && spell->EffectImplicitTargetA[i] == TARGET_UNIT_ENEMY)
                return Preview(bot, spell, TRIGGERED_NONE).Safe(bot, primary, SpellEffectIndex(i));
        return true;
    }

    bool IsReservedOpening(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target)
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
    bool IsManualOpening(Player* bot, Unit* caster, SpellEntry const* spell, Unit* primary)
    {
        if (!bot || caster != bot || !spell || !primary || !bot->GetPlayerbotAI()) return false;
        PlayerbotAI* ai = bot->GetPlayerbotAI();
        PullStrategy* pull = PullStrategy::Get(ai);
        return pull && pull->GetTarget() == primary && pull->IsManualPullTarget(primary)
            && !pull->GetManualPullFailure()
            && (pull->IsPullPendingToStart() || pull->HasPullStarted())
            && ai->GetAiObjectContext()->GetValue<uint32>("spell id", pull->GetSpellName())->Get() == spell->Id;
    }
    // Check the live charm both at selection and at cast admission. Never
    // turn a teammate into a legal damage target for the normal rotation.
    bool CharmDispelTarget(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target)
    {
        if (!spell || !caster || !partycontrol::CharmedMember(bot, target)
            || !target->IsAlive() || encountercombat::IsControlledTarget(bot, target)) return false;
        bool magic = false, hit = false;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
        {
            if (!spell->Effect[i]) continue;
            if (spell->Effect[i] == SPELL_EFFECT_SCHOOL_DAMAGE)
            {
                uint32 const root = sSpellMgr.GetFirstSpellInChain(spell->Id);
                if (root != 3044 && root != 23922) return false;
                hit = true;
                continue;
            }
            if (spell->Effect[i] != SPELL_EFFECT_DISPEL)
                return false;
            magic |= spell->EffectMiscValue[i] == DISPEL_MAGIC;
        }
        if (!magic || (spell->EffectImplicitTargetA[0] == TARGET_UNIT_FRIEND && !caster->CanAssistSpell(target, spell))
            || (spell->EffectImplicitTargetA[0] == TARGET_UNIT_ENEMY && !caster->CanAttackSpell(target, spell)))
            return false;
        if (hit && (target->GetHealthPercent() <= 50.0f || target->HasBreakableByDamageCrowdControlAura()
            || partycontrol::PendingLongControl(bot, caster, target))) return false;
        for (auto const& row : target->GetSpellAuraHolderMap())
        {
            SpellAuraHolder const* aura = row.second;
            if (!aura || aura->IsDeleted() || aura->GetSpellProto()->Dispel != DISPEL_MAGIC) continue;
            if (aura->IsCharm() && !dispelpolicy::IgnoredAura(aura)
                && aura->IsDispellableByMask(GetDispellMask(DISPEL_MAGIC), caster, spell)) return true;
        }
        return false;
    }
    bool AllowsUtility(Player* bot, SpellEntry const* spell, Unit* target, uint8 mask)
    {
        if (bot->IsFriend(target)) return true;
        // Judgement consumes the seal via a dummy effect. The subsequent
        // hostile proc is not part of the original spell's damage mask.
        if (spell->Id == 20271 && target->IsPlayer()
            && PossibleAttackTargetsValue::ProtectBreakableCC(target, bot)) return false;
        auto const ignore = PossibleAttackTargetsValue::IgnoreModeOf(target);
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            if (mask & (1 << i))
            {
                if (targetpolicy::IgnoresControl(ignore)
                    && partycontrol::IsLongControlEffect(spell, SpellEffectIndex(i))) return false;
                // A charmed group member is temporarily hostile. Spellsteal
                // strips the raid's buffs and cannot remove the hostile charm.
                if (spell->Effect[i] == SPELL_EFFECT_STEAL_BENEFICIAL_BUFF
                    && partycontrol::CharmedMember(bot, target)) return false;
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
    bool AllowsPriorityControl(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target, uint8 mask)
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
            || AssignedFear(bot, caster, spell, target)
            || PossibleAttackTargetsValue::PriorityRankOf(target) != 0;
    }
    // Reuse the final utility policy before preparing an explicit dispel target.
    // Ordinary damage probes do not need an ignore-rule lookup here.
    bool AllowsDispelTarget(Player* bot, SpellEntry const* spell, Unit* target, uint8 mask)
    {
        if (!bot || !spell || !target) return true;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            if ((mask & (1 << i))
                && (spell->Effect[i] == SPELL_EFFECT_DISPEL
                    || spell->Effect[i] == SPELL_EFFECT_STEAL_BENEFICIAL_BUFF))
                return AllowsUtility(bot, spell, target, mask);
        return true;
    }
    bool AllowsAoePrimary(Player*, SpellEntry const*, Unit*)
    {
        // Ignore AOE only excludes a creature from strategy counts. It does
        // not prohibit hitting it or choosing it as the area spell's center.
        return true;
    }
    // These fears disrupt an engaged enemy to interrupt or rescue a party member.
    // Keep IsLongControl's aura protection, but do not require a spare kill target.
    bool IsEmergencyFear(SpellEntry const* spell)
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
    bool IsEmergencyStun(SpellEntry const* spell)
    {
        if (!spell) return false;
        uint32 const first = sSpellMgr.GetFirstSpellInChain(spell->Id);
        return first == 853 || first == 5211; // Hammer of Justice, Bash
    }

    bool AllowsEmergencyControl(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target)
    {
        return caster == bot && (IsEmergencyFear(spell) || IsEmergencyStun(spell))
            && partycontrol::PartyAttackVictim(bot, target)
            && !target->HasBreakableByDamageCrowdControlAura();
    }

    bool UtilityOverridesDamageIgnore(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target,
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

    bool AllowsElementalRescue(Player* bot, Unit* caster, Unit* target)
    {
        return partycontrol::IsEarthElemental(bot, caster) && partycontrol::PartyAttackVictim(bot, target)
            && !PossibleAttackTargetsValue::ProtectStar(target, bot)
            && !PossibleAttackTargetsValue::ProtectBreakableCC(target, bot);
    }
    bool AllowsLongControl(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target,
        bool direct, bool assigned)
    {
        if (assigned || IsEmergencyFear(spell) || AssignedFear(bot, caster, spell, target))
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

    bool Allows(Unit* caster, SpellEntry const* spell, Unit* target, uint8 mask, bool direct, Unit* primary)
    {
        Player* bot = Controller(caster);
        if (!bot || !spell || !target) return true;
        auto reject = [&](char const* gate)
        {
            if (std::getenv("BOT_KARA_AUDIT") && PlayerbotAI::IsHealSpell(spell))
                sLog.outString("[HEAL-REJECT] tick=%u instance=%u bot=%u spell=%u primary=%u target=%u direct=%u hp=%u max=%u mask=%u gate=%s",
                    WorldTimer::getMSTime(), bot->GetInstanceId(), bot->GetGUIDLow(), spell->Id,
                    primary ? primary->GetGUIDLow() : 0u, target->GetGUIDLow(), unsigned(direct),
                    target->GetHealth(), target->GetMaxHealth(), unsigned(mask), gate);
            return false;
        };
        EncounterSpell const encounter{bot, caster, spell, target, mask, direct};
        if (!encounter.AllowsStart()) return reject("encounter-start");
        if (!direct && sSpellMgr.GetFirstSpellInChain(spell->Id) == 26573
            && !AllowsConsecrationHit(bot, target)) return reject("consecration");
        if (!AllowsUtility(bot, spell, target, mask)) return reject("utility");
        if (!AllowsPriorityControl(bot, caster, spell, target, mask)) return reject("priority-control");
        if (auto const decision = encounter.Opening()) return *decision || reject("opening");
        // Apply to native secondary targets as well as the planning probe, before
        // manual opener/control shortcuts. Buffs and resurrection keep their rules.
        if (encountergroup::Active(bot))
        {
            if (!encounter.AllowsAssignedDispel()) return reject("assigned-dispel");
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
                if (healing && !tankPatient && !encountergroup::AllowsHealing(bot, target))
                {
                    return reject("group");
                }
            }
            else if (offense && !encountergroup::AllowsTarget(bot, target)) return reject("group-offense");
            if (groupTaunt && encountergroup::HasAssignedOwner(bot, target)
                && encountergroup::Owner(bot, target) != bot) return reject("group-taunt");
        }
        if (direct && !AllowsAoePrimary(bot, spell, target)) return reject("aoe-primary");
        // A manual command authorizes the primary. Recheck every actual
        // bounce here, even when the pre-cast preview passed.
        bool chain = false;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            chain |= spell->EffectChainTarget[i] > 1 && spell->EffectImplicitTargetA[i] == TARGET_UNIT_ENEMY;
        Unit* const openingTarget = direct ? target : primary;
        if ((direct || chain) && IsManualOpening(bot, caster, spell, openingTarget)
            && IsReservedOpening(bot, caster, spell, openingTarget))
            return direct ? PossibleAttackTargetsValue::AllowsDamageTarget(target, bot, true)
                          : AllowsOpeningBounce(bot, openingTarget, target);
        if (!chaincc::Allows(caster, spell, openingTarget)) return reject("chain-control");
        if (!encounter.AllowsDirectEffects()) return reject("direct-effects");
        if (bot->IsFriend(target))
        {
            bool const allowed = bosshealing::Allows(bot, caster, target, spell, mask);
            if (!allowed) reject("healing-threat");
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
        if (!encounter.AllowsHostileEffect(damage, taunt)) return false;
        bool const predictsImmune = caster == bot && damage && target->GetTypeId() == TYPEID_UNIT
            && ai::combatcontrol::IsImmuneToTaunt(target);
        if (predictsImmune && AttackAction::WaitingForCastThreat(bot, target, spell)) return false;
        if(taunt && !encountercombat::AllowsTaunt(bot,target))return false;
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
        if (!encounter.AllowsPickup(damage, taunt)) return false;
        // Native spell resolution already misses an evading creature. Ignore it
        // as collateral instead of letting it veto an otherwise legal area cast.
        if (target->GetTypeId() == TYPEID_UNIT && target->GetCombatManager().IsInEvadeMode()) return !direct;
        // CheckBotTargets admits the entire cast. It never removes a secondary hit.
        if (damage && PossibleAttackTargetsValue::ProtectBreakableCC(target, bot)
            && !(direct && caster == bot && (mask & (1u << EFFECT_INDEX_0))
                && spell->Effect[0] == SPELL_EFFECT_DISPEL
                && CharmDispelTarget(bot, caster, spell, target))) return false;
        if (damage && !direct && (bot->getClass() == CLASS_HUNTER || AttackAction::IsDamageArea(spell))
            && !partypos::EngagedByParty(bot, target)
            && !(encountercombat::CommittedWaveTarget(bot, target)
                && (spell->Id == 10 || spell->Id == 42208
                    || (sSpellMgr.GetFirstSpellInChain(spell->Id) == 26573 && PlayerbotAI::IsTank(bot))))) return false;
        bool const assignedControl = AssignedControl(bot, caster, spell, target);
        bool const longControl = partycontrol::IsLongControl(spell);
        bool const emergencyFear = IsEmergencyFear(spell);
        if (emergencyFear && (target->HasBreakableByDamageCrowdControlAura()
            || !partypos::EngagedByParty(bot, target))) return false;
        if (longControl && !AllowsLongControl(bot, caster, spell, target, direct, assignedControl)) return false;
        if (!encounter.AllowsRole(damage, taunt, assignedControl)) return false;
        auto const ignore = PossibleAttackTargetsValue::IgnoreModeOf(target);
        if (damage && targetpolicy::IgnoresThreat(ignore) && !target->IsInCombat()
            && !PossibleAttackTargetsValue::AllowsTarget(target, bot)) return false;
        if (auto const decision = encounter.PriorityTarget()) return *decision;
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
        if (auto const decision = encounter.ReservedTarget(damage)) return *decision;
        if (direct && !IsReservedOpening(bot, caster, spell, target)
            && dpsfsm::WaitingForPreparation(bot->GetPlayerbotAI(), target)) return false;
        if (damage && direct && !AttackAction::IsDamageArea(spell)
            && encounter.DamageHeld()) return false;
        // A planted seed explodes passively. CheckBotTargets accepts or rejects
        // the entire cast: a new engaged add may actually be hit as collateral.
        // Never treat it as a valid primary or waive the protection checks above.
        if (damage && !direct && primary && spell->Id == dpsfsm::policy::kSeedExplosionSpell
            && primary->GetTypeId() == TYPEID_UNIT && primary->GetEntry() == target->GetEntry()
            && primary->IsInMap(bot) && static_cast<Creature*>(primary)->IsTemporarySummon()
            && encountercombat::waves::PackThreat(bot, target).Holds()
            && (encountercombat::waves::IsHatchling(primary) || encountercombat::IsPackSeedTarget(bot, primary))
            && partypos::EngagedByParty(bot, target)) return true;
        // A normal-rank hatchling has the same first-pass budget as an elite fish.
        if (AttackAction::IsDamageArea(spell)
            && (AttackAction::IsEliteThreatTarget(target)
                || encountercombat::waves::PackThreat(bot, target).control)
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
