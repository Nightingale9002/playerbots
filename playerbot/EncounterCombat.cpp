#include "playerbot/EncounterCombat.h"
#include "playerbot/encounters/gruul/gruul.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/TargetRulePolicy.h"
#include "Spells/SpellMgr.h"
#include "Server/DBCStores.h"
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
#include "playerbot/encounters/malacrass/malacrass.h"
#include "playerbot/encounters/kaelthas/kaelthas.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include <algorithm>

namespace ai::encountercombat
{
    bool OwnsMisdirection(Player* bot)
    {
        return gruul::OwnsMisdirection(bot) || council::OwnsRedirect(bot);
    }

    bool UsesWorkingPositionSweep(Player const* bot)
    {
        return gruul::EncounterInProgress(bot);
    }

    unsigned CountUnslowed(std::vector<Creature*> const& adds, float x, float y, float z, float radius)
    {
        unsigned count = 0;
        for (Creature* add : adds)
            if (!targetpolicy::IgnoresAoe(PossibleAttackTargetsValue::IgnoreModeOf(add))
                && add->GetMaxNegativeAuraModifier(SPELL_AURA_MOD_DECREASE_SPEED) == 0
                && add->GetDistance(x, y, z, DIST_CALC_NONE) <= radius * radius)
                ++count;
        return count;
    }

    bool HasImprovedBlizzard(Player* bot)
    {
        return bot->HasOverrideScript(836) || bot->HasOverrideScript(988) || bot->HasOverrideScript(989);
    }

    bool TryBlizzardSlow(PlayerbotAI* ai, std::vector<Creature*> const& adds, float x, float y, float z, bool rankOne)
    {
        Player* bot = ai->GetBot();
        uint32 spellId = rankOne ? 10u : ai->GetAiObjectContext()->GetValue<uint32>("spell id", "blizzard")->Get();
        SpellEntry const* spell = nullptr;
        // Let native cast checks choose the highest learned rank we can use now.
        for (; spellId; spellId = sSpellMgr.GetPrevSpellInChain(spellId))
        {
            spell = sSpellTemplate.LookupEntry<SpellEntry>(spellId);
            if (spell && bot->HasSpell(spellId) && bot->IsSpellReady(*spell)
                && ai->CanCastSpell(spellId, x, y, z, 0))
                break;
        }
        if (!spellId) return false;

        float radius = GetSpellRadius(sSpellRadiusStore.LookupEntry(spell->EffectRadiusIndex[EFFECT_INDEX_0]));
        bot->ApplySpellMod(spellId, SPELLMOD_RADIUS, radius, false);
        if (radius <= 0.0f)
            return false;

        unsigned const count = CountUnslowed(adds, x, y, z, radius);
        if (count < 2
            || !dpsfsm::CanStartDamageArea(bot, spell, x, y, z)
            || !ai->CastSpell(spellId, x, y, z))
            return false;

        PlayerbotAI::RecordSpellCast(bot->GetObjectGuid(), spellId);
        sLog.outDebug("[AREA-SLOW] Blizzard bot=%s spell=%u pickup=%.2f/%.2f/%.2f targets=%u",
            bot->GetName(), spellId, x, y, z, count);
        return true;
    }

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
}
