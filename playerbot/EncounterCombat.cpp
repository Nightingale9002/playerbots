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

}
