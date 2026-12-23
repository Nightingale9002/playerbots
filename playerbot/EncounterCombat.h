#pragma once
#include <cmath>

class Creature;
class Player;
class PlayerbotAI;
class Unit;
struct SpellEntry;

// The rotation asks about combat decisions. Encounter identity, phase and
// ordering of competing rules stay behind this interface.
namespace ai::encountercombat
{
    // Default alone falls through to ordinary targeting and threat rules.
    enum class Pickup { Default, Wait, Proceed };
    enum class Redirect { Default, Hold, Cast };
    Pickup PickupFor(Player* member, Creature* enemy);
    Redirect RedirectThreat(PlayerbotAI* ai);
    bool CanRebuffAsOffTank(Player* bot, Unit* target);
    bool FireResistanceTankTarget(Unit const* target);
    Unit* SharedTankFocus(Player* bot);
    bool UsesPeriodicTriage(Player* bot);

    bool HoldSpellForMana(Player* bot, Unit* target, SpellEntry const* spell);
    unsigned ManaReserve(Player* bot);
    bool RecallPet(Player* bot);
    bool HoldThreatRelief(Player* bot);
    bool HasFireResistanceDuty(Player* bot);

    bool PreloadDot(Player* bot, Unit* boss, unsigned firstRank);
    bool PreferDirectDamage(Unit* target, unsigned lifetimeMs);
    bool UsesTimedDoom(Unit const* target);
    bool DoomWindow(Unit* target, unsigned spell);
    Creature* TimedDoomTarget(Player* bot);
    bool HoldConsecration(Player* bot);
    bool PreferAgony(Unit* target);
    bool HoldManaPet(Unit* target, unsigned lifetimeMs);
    bool PreferVengeance(Unit const* target);

    Player* SpecialHealingAnchor(Player* bot);
    bool MaintainHealerSalvation(Player* bot);
    bool NeedsPeriodicHealing(Unit* patient);
    bool PeriodicDamageDue(Unit* patient, unsigned withinMs);

    bool Isolated(Player* bot);
    bool TickIsolated(PlayerbotAI* ai);
    bool PersonalTarget(Player* bot, Unit* target);
    Player* ControlledTarget(Player* bot);
    bool IsControlledTarget(Player* bot, Unit* target);
    Creature* ReleasedBoss(Player* bot);

    bool UsesStationaryAttack(Unit const* target);
    bool BurnFocus(Player* bot);
    bool AllowAddRescore(Unit* target);
    bool UrgentFocus(Unit* target);
    bool TickCastCover(PlayerbotAI* ai);

    constexpr Pickup AssignedPickup(float threat)
    {
        return threat <= 0.f ? Pickup::Wait : Pickup::Proceed;
    }

    constexpr Redirect RedirectResult(bool handled, bool cast)
    {
        return !handled ? Redirect::Default : cast ? Redirect::Cast : Redirect::Hold;
    }

    constexpr bool PeriodicTickDue(int timerMs, int remainingMs, unsigned withinMs)
    {
        int const next = timerMs < 0 ? 0 : timerMs;
        return next <= remainingMs && static_cast<unsigned>(next) <= withinMs;
    }

    // Off-lane healers still need to leave the current damage circle.
    // Keep the cheap distance check ahead of victim lookup and projection.
    enum class Pursuit { Safe, Escape, CheckLane };

    inline Pursuit PursuitRange(float distanceSq, float reach, float warning, float travel, bool laneOnly)
    {
        float const immediate = laneOnly ? reach : warning;
        if (distanceSq <= immediate * immediate) return Pursuit::Escape;
        return distanceSq > (travel + reach) * (travel + reach) ? Pursuit::Safe : Pursuit::CheckLane;
    }

    inline bool InPursuitLane(float x, float y, float dx, float dy, float reach)
    {
        float const length = std::hypot(dx, dy);
        if (length < 0.01f) return false;
        float const along = (x * dx + y * dy) / length;
        float const cross = (x * dy - y * dx) / length;
        return along > 0.f && along <= length + reach && std::abs(cross) <= reach;
    }

    enum class SoulstoneRole { Preferred, Healer, Tank, Other, Skip };

    constexpr SoulstoneRole SoulstonePriority(bool preferred, bool self, bool covered,
                                              bool pending, bool healer, bool tank)
    {
        if (covered || pending || (self && !preferred)) return SoulstoneRole::Skip;
        if (preferred) return SoulstoneRole::Preferred;
        if (healer) return SoulstoneRole::Healer;
        return tank ? SoulstoneRole::Tank : SoulstoneRole::Other;
    }
}
