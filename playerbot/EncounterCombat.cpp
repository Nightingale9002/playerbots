#include "playerbot/EncounterCombat.h"
#include "playerbot/playerbot.h"
#include "playerbot/PlayerbotAI.h"
#include "Entities/Creature.h"
#include "playerbot/encounters/curator/curator.h"
#include "playerbot/encounters/hydross/hydross.h"
#include "playerbot/encounters/ikiss/ikiss.h"
#include "playerbot/encounters/illhoof/illhoof.h"
#include "playerbot/encounters/leotheras/leotheras.h"
#include "playerbot/encounters/morogrim/morogrim.h"
#include "playerbot/encounters/lurker/lurker.h"
#include "playerbot/encounters/zuljin/zuljin.h"
#include "playerbot/encounters/malacrass/malacrass.h"
#include "playerbot/encounters/kaelthas/kaelthas.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "playerbot/ServerFacade.h"
#include <algorithm>

namespace ai::encountercombat
{
    Pickup PickupFor(Player* member, Creature* enemy)
    {
        // Pack AoE is gated separately. A random fixate also needs no tank.
        if (morogrim::ManagesSummon(member, enemy) || leotheras::Whirling(enemy))
            return Pickup::Proceed;
        Player* tank = leotheras::DemonTank(member, enemy);
        if (!tank) return Pickup::Default;
        return AssignedPickup(enemy->getThreatManager().getThreat(tank));
    }

    Redirect RedirectThreat(PlayerbotAI* ai)
    {
        bool handled = false;
        bool const cast = leotheras::TryRedirect(ai, handled);
        return RedirectResult(handled, cast);
    }

    bool CanRebuffAsOffTank(Player* bot, Unit* target)
    {
        if (!leotheras::IsBoss(target)) return false;
        Unit* victim = target->GetVictim();
        return victim && victim != bot && victim->IsPlayer()
            && (PlayerbotAI::IsTank(static_cast<Player*>(victim))
                || leotheras::DemonTank(bot, target) == victim);
    }

    Unit* SharedTankFocus(Player* bot)
    {
        Unit* target = curator::FocusTarget(bot);
        return curator::IsBoss(target) ? target : nullptr;
    }

    bool UsesPeriodicTriage(Player* bot)
    {
        return bot->GetMapId() == 548;
    }

    bool FireResistanceTankTarget(Unit const* target)
    {
        if (!target || !target->IsAlive() || !target->IsCreature()) return false;
        switch (target->GetEntry())
        {
            case 17225: // Nightbane
            case 19514: // Al'ar
            case 20062: // Capernian
            case 21215: // Leotheras
            case 22997: // Flame of Azzinoth
                return true;
            default:
                return false;
        }
    }

    bool HoldSpellForMana(Player* bot, Unit* target, SpellEntry const* spell)
    {
        return leotheras::ReserveMana(bot, target, spell);
    }

    unsigned ManaReserve(Player* bot)
    {
        return leotheras::InnerManaReserve(bot);
    }

    bool RecallPet(Player* bot)
    {
        return leotheras::RecallPet(bot);
    }

    bool HoldThreatRelief(Player* bot)
    {
        return leotheras::HoldThreatRelief(bot);
    }

    bool HasFireResistanceDuty(Player* bot)
    {
        return leotheras::FireGearFor(bot);
    }

    bool PreloadDot(Player* bot, Unit* boss, unsigned firstRank)
    {
        return leotheras::PreloadDot(bot, boss, firstRank);
    }

    bool PreferDirectDamage(Unit* target, unsigned lifetimeMs)
    {
        return leotheras::ReserveDirectDamage(target, lifetimeMs);
    }

    bool UsesTimedDoom(Unit const* target)
    {
        return curator::IsBoss(target);
    }

    bool DoomWindow(Unit* target, unsigned spell)
    {
        return curator::DoomWindow(target, spell);
    }

    Creature* TimedDoomTarget(Player* bot)
    {
        return curator::ActiveBoss(bot);
    }

    bool HoldConsecration(Player* bot)
    {
        return hydross::HoldConsecration(bot) || morogrim::HoldConsecration(bot) || leotheras::HoldConsecration(bot);
    }

    bool PreferAgony(Unit* target)
    {
        return hydross::HasFormation(target) || leotheras::IsBoss(target);
    }

    bool HoldManaPet(Unit* target, unsigned lifetimeMs)
    {
        return leotheras::IsBoss(target) && target->GetHealthPercent() > 15.f
            && leotheras::ReserveDirectDamage(target, lifetimeMs);
    }

    bool PreferVengeance(Unit const* target)
    {
        return leotheras::Humanoid(target);
    }

    Player* SpecialHealingAnchor(Player* bot)
    {
        return leotheras::HealingAnchor(bot);
    }

    bool MaintainHealerSalvation(Player* bot)
    {
        return leotheras::InEncounterArea(bot);
    }

    bool NeedsPeriodicHealing(Unit* patient)
    {
        return leotheras::BleedingPlayer(patient);
    }

    bool PeriodicDamageDue(Unit* patient, unsigned withinMs)
    {
        return leotheras::BleedDue(patient, withinMs);
    }

    bool Isolated(Player* bot)
    {
        return leotheras::Whispered(bot);
    }

    bool TickIsolated(PlayerbotAI* ai)
    {
        return leotheras::Tick(ai);
    }

    bool PersonalTarget(Player* bot, Unit* target)
    {
        return leotheras::PersonalTarget(bot, target);
    }

    Player* ControlledTarget(Player* bot)
    {
        return leotheras::MadnessTarget(bot);
    }

    bool IsControlledTarget(Player* bot, Unit* target)
    {
        return leotheras::Madness(bot, target);
    }

    Creature* ReleasedBoss(Player* bot)
    {
        return leotheras::TankPickupBoss(bot);
    }

    bool UsesStationaryAttack(Unit const* target)
    {
        return curator::IsFlare(target);
    }

    bool BurnFocus(Player* bot)
    {
        return curator::BurnPhase(bot, curator::FocusTarget(bot));
    }

    bool AllowAddRescore(Unit* target)
    {
        return illhoof::IsBoss(target);
    }

    bool UrgentFocus(Unit* target)
    {
        return illhoof::IsChain(target);
    }

    bool TickCastCover(PlayerbotAI* ai)
    {
        return ikiss::Tick(ai);
    }

    DamagePlan DamageTargets(PlayerbotAI* ai, bool melee, std::function<Unit*()> const& priority)
    {
        Player* bot = ai->GetBot();
        bool ready = false;
        if (Creature* boss = morogrim::DamageFocus(bot, ready))
            return {boss, DamageMode(true, false, ready)};

        bool submerged = false;
        Unit* target = lurker::DamageFocus(ai, melee, priority, submerged);
        return {target, DamageMode(target != nullptr, submerged, false)};
    }

    bool HoldAutomaticFocus(Player* bot)
    {
        lurker::Post post{};
        Creature* boss = nullptr;
        return lurker::SubmergedPost(bot, post, boss);
    }

    bool PackReady(Player* bot)
    {
        bool ready = false;
        return morogrim::DamageFocus(bot, ready) && ready;
    }

    TankAssignment TankTargets(Player* bot, Unit* current, std::vector<Unit*>& targets)
    {
        if (morogrim::TankTargets(bot, targets))
        {
            if (targets.empty()) return {true, nullptr};
            Unit* first = targets.front();
            bool const change = std::find(targets.begin(), targets.end(), current) == targets.end()
                || (current != first && first == morogrim::LooseTarget(bot));
            return {true, change ? first : nullptr};
        }

        lurker::Post post{};
        Creature* boss = nullptr;
        if (!lurker::SubmergedPost(bot, post, boss)) return {};
        if (!post.pickup) return {true, nullptr};
        Creature* guardian = lurker::AddFocus(bot, boss, post,
            [bot](Creature* add) { return PossibleAttackTargetsValue::AllowsTarget(add, bot); });
        if (!guardian) return {true, nullptr};
        targets.push_back(guardian);
        return {true, (current != guardian || bot->GetVictim() != guardian) ? guardian : nullptr};
    }

    Recovery CollectorRecovery(Player* bot)
    {
        if (bot->getClass() == CLASS_PALADIN)
            if (Creature* boss = morogrim::RecoveryBoss(bot))
                return {boss, "morogrim-collector-recovery"};
        if (Creature* boss = hydross::CollectorRecoveryBoss(bot))
            return {boss, "hydross-collector-recovery"};
        return {};
    }

    bool UsesTankRotation(Unit const* target)
    {
        return hydross::HasFormation(target);
    }

    bool HasResistanceGear(Player* tank)
    {
        return hydross::GearFor(tank) != hydross::ResistanceGear::None;
    }

    Player* NatureResistanceAnchor(Player* hunter)
    {
        return hydross::ResistanceTank(hunter, false);
    }

    Player* FrostTotemAnchor(Player* bot)
    {
        return hydross::FrostTotemAnchor(bot);
    }

    Player* FrostCoverageAnchor(Player* bot)
    {
        return morogrim::Engaged(bot) && !bot->HasAura(27152) ? bot : hydross::FrostTotemAnchor(bot);
    }

    bool NeedsFrostAura(Player* bot)
    {
        return hydross::IsCollector(bot) || morogrim::Engaged(bot);
    }

    Player* RotationHealingAnchor(Player* bot)
    {
        return hydross::HealingAnchor(bot);
    }

    Player* AssignedBossTank(Player* bot, Unit* target, Player** scheduled)
    {
        return hydross::AssignedBossTank(bot, target, scheduled);
    }

    bool RotationReady(Player* bot, Unit* target)
    {
        return hydross::ReadyForPull(bot, target);
    }

    bool CollectorWave(Player* bot)
    {
        return hydross::CollectorWave(bot);
    }

    Player* SpawnRescueTarget(Player* bot)
    {
        return hydross::SpawnRescueTarget(bot);
    }

    bool RescueNova(Player* bot)
    {
        return morogrim::RescueNova(bot);
    }

    Creature* LooseTarget(Player* bot)
    {
        return morogrim::LooseTarget(bot);
    }

    bool CollectingPack(Player* bot)
    {
        return morogrim::Collecting(bot);
    }

    bool PreparingPack(Player* bot)
    {
        return hydross::CollectorWave(bot) || morogrim::Collecting(bot);
    }

    bool UsesCollectedPack(Player* bot)
    {
        return morogrim::Engaged(bot);
    }

    bool HasRecoveryApproach(Player* bot)
    {
        return morogrim::Engaged(bot);
    }

    bool RequiresIndividualPickup(Unit* enemy)
    {
        return lurker::GuardianRoute(enemy) != 0;
    }

    bool HasCollectorRecovery(Player* bot)
    {
        return hydross::CollectorRecoveryBoss(bot) || morogrim::RecoveryBoss(bot);
    }

    bool IsRecoveryTarget(Player* bot, Unit* victim)
    {
        return victim == hydross::CollectorRecoveryBoss(bot) || victim == morogrim::RecoveryBoss(bot);
    }

    bool HoldCollectorCharge(Player* bot, Unit* target)
    {
        return target && target->GetEntry() == morogrim::Lurker && morogrim::Owner(bot, target)
            && morogrim::LooseTarget(bot) != target;
    }

    bool IsPackSeedTarget(Player* bot, Unit* target)
    {
        return target && target->GetTypeId() == TYPEID_UNIT && target->GetEntry() == morogrim::Lurker
            && morogrim::ManagesSummon(bot, static_cast<Creature*>(target));
    }

    bool InPackExplosionRange(Player* bot, Unit* target)
    {
        return target->GetEntry() == morogrim::Lurker && bot->IsWithinDistInMap(target, 10.f);
    }

    bool MovingForCast(Player const* bot) { return kaelthas::MovingForCast(bot); }
    bool TickFlight(PlayerbotAI* ai, FlightState& state, bool& moving)
    {
        return kaelthas::TickGravity(ai, state, moving);
    }

    Creature* DedicatedTankAdd(Player* bot) { return kaelthas::TankPhoenix(bot); }
    bool RequiresDirectPickup(Unit const* enemy) { return kaelthas::PhoenixBoss(enemy) != nullptr; }
    bool IsDedicatedAdd(Unit const* enemy) { return kaelthas::IsPhoenix(enemy); }
    bool ReservedAdd(Player* bot, Unit const* target) { return !kaelthas::MayFocusPhoenix(bot, target); }
    bool AllowsFocus(Player* bot, Unit const* target) { return kaelthas::AllowsTarget(bot, target); }
    bool AllowsDamageCast(Player* bot, Unit const* target)
    {
        return AllowsFocus(bot, target) && !ReservedAdd(bot, target);
    }

    VolleyWindow VolleyFor(Player* bot, std::vector<partycontrol::ControlTask>* controls)
    {
        auto plan = malacrass::Current(bot);
        if (controls) controls->swap(plan.controls);
        return {plan.active, plan.bolts, plan.nextBolts, plan.boltsEnd};
    }

    bool PullPreparationReady(Player* bot, Unit* target)
    {
        return target->GetMapId() != malacrass::MapId || target->GetEntry() != malacrass::Boss
            || malacrass::PreparationReady(bot);
    }

    unsigned ControlRenewal(Player* bot, partycontrol::ControlTask const& task, unsigned castMs)
    {
        return malacrass::RenewBefore(bot, task, castMs);
    }

    bool HasUncontrolledAttacker(Player* bot)
    {
        Unit* boss = malacrass::ActiveBoss(bot);
        auto active = [&](Player* member)
        {
            for (Unit* enemy : member->getAttackers())
                if (enemy && enemy != boss && enemy->IsAlive() && enemy->IsInMap(bot)
                    && enemy->GetVictim() && !enemy->IsCrowdControlled()
                    && !enemy->hasUnitState(UNIT_STAT_ISOLATED)
                    && !enemy->HasBreakableByDamageCrowdControlAura()) return true;
            return false;
        };
        if (active(bot)) return true;
        if (Group* group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                if (Player* member = ref->getSource())
                    if (member != bot && member->IsAlive() && member->IsInWorld()
                        && member->IsInMap(bot) && active(member)) return true;
        return false;
    }


    bool CastPenalty(Player* bot) { return zuljin::Eagle(bot); }
    bool OwnCurseOnly(Player* bot, Unit* target) { return zuljin::EagleCurseTarget(bot, target); }
    bool NeedsDirectHeal(float hp, float emergency) { return zuljin::EagleNeedsDirectHeal(hp, emergency); }
    bool PureHot(SpellEntry const* spell) { return zuljin::PureHot(spell); }
    char const* EmergencyHeal(unsigned playerClass) { return zuljin::EagleBigHealName(uint8(playerClass)); }
    Player* ProtectionTarget(Player* bot) { return zuljin::ProtectionTarget(bot); }
    void TraceProtection(Player* bot, Player* target, unsigned spell)
    {
        sLog.outError("[ZULJIN-PROTECTION] caster=%u target=%u spell=%u claw=%u rush=%u",
            bot->GetGUIDLow(), target->GetGUIDLow(), spell,
            uint32(target->HasAura(zuljin::ClawRage)), uint32(target->HasAura(zuljin::LynxRush)));
    }

    Creature* GroupDispelBoss(Player* bot)
    {
        Creature* boss = zuljin::ActiveBoss(bot);
        return boss && boss->HasAura(zuljin::BearForm) ? boss : nullptr;
    }

    std::vector<Player*> GroupDispelTargets(Player* bot) { return zuljin::ParalysisTargets(bot); }
    unsigned GroupDebuff() { return zuljin::Paralysis; }
    unsigned GroupDispelSpell() { return zuljin::MassDispel; }

    DispelPoint PlanGroupDispel(PlayerbotAI* ai, std::vector<Player*> const& affected)
    {
        Player* bot = ai->GetBot();
        SpellEntry const* spell = sServerFacade.LookupSpellInfo(zuljin::MassDispel);
        float radius = GetSpellRadius(sSpellRadiusStore.LookupEntry(spell->EffectRadiusIndex[0]));
        bot->ApplySpellMod(spell->Id, SPELLMOD_RADIUS, radius, false);
        std::vector<G3D::Vector3> points;
        for (Player* member : affected)
            points.emplace_back(member->GetPositionX(), member->GetPositionY(), member->GetPositionZ());
        auto centers = zuljin::DispelCenters(points, std::max(0.0f, radius - 0.25f));
        return BestDispelPoint(points, centers, radius, [&](G3D::Vector3 const& point)
        {
            SpellCastResult result = SPELL_CAST_OK;
            return ai->CanCastSpell(spell->Id, point.x, point.y, point.z,
                0, true, nullptr, false, false, false, &result) || result == SPELL_FAILED_SPELL_IN_PROGRESS;
        });
    }

    std::vector<DamageCandidate> PenaltyCasts(Player* bot, Unit* target,
        std::function<float(SpellEntry const*)> const& damage)
    {
        std::vector<DamageCandidate> candidates;
        for (SpellEntry const* spell : zuljin::EagleDamageSpells(bot, target))
        {
            bool const channel = IsChanneledSpell(spell);
            Spell probe(bot, spell, false);
            uint32 const occupied = channel ? uint32(std::max(1000, GetSpellDuration(spell)))
                : std::max(1500u, GetSpellCastTime(spell, bot, &probe));
            int const priority = CastPriority(zuljin::PeriodicOffense(spell), channel);
            candidates.push_back({spell, priority, damage(spell) / float(occupied)});
        }
        std::stable_sort(candidates.begin(), candidates.end(), PreferCast);
        return candidates;
    }
}
