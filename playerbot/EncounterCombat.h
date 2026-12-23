#pragma once
#include <cmath>
#include <functional>
#include <vector>

class Creature;
class Player;
class PlayerbotAI;
class Unit;
struct SpellEntry;
namespace ai::delrissa { struct Task; }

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

    // An exclusive phase with no target must suppress ordinary boss selection.
    enum class FocusMode { Default, Hold, Single, AreaFirst };
    struct DamagePlan
    {
        Unit* target = nullptr;
        FocusMode mode = FocusMode::Default;
    };
    constexpr FocusMode DamageMode(bool hasTarget, bool exclusive, bool areaReady)
    {
        if (!hasTarget) return exclusive ? FocusMode::Hold : FocusMode::Default;
        return areaReady ? FocusMode::AreaFirst : FocusMode::Single;
    }
    DamagePlan DamageTargets(PlayerbotAI* ai, bool melee, std::function<Unit*()> const& priority);
    bool HoldAutomaticFocus(Player* bot);
    bool PackReady(Player* bot);

    // Empty owned lists intentionally suppress the generic hostile scan.
    struct TankAssignment
    {
        bool ownsTargets = false;
        Unit* focus = nullptr;
    };
    TankAssignment TankTargets(Player* bot, Unit* current, std::vector<Unit*>& targets);
    struct Recovery
    {
        Creature* boss = nullptr;
        char const* reason = nullptr;
    };
    Recovery CollectorRecovery(Player* bot);

    bool UsesTankRotation(Unit const* target);
    bool HasResistanceGear(Player* tank);
    Player* NatureResistanceAnchor(Player* hunter);
    Player* FrostTotemAnchor(Player* bot);
    Player* FrostCoverageAnchor(Player* bot);
    bool NeedsFrostAura(Player* bot);
    Player* RotationHealingAnchor(Player* bot);
    Player* AssignedBossTank(Player* bot, Unit* target, Player** scheduled = nullptr);
    bool RotationReady(Player* bot, Unit* target);

    bool CollectorWave(Player* bot);
    Player* SpawnRescueTarget(Player* bot);
    bool RescueNova(Player* bot);
    Creature* LooseTarget(Player* bot);
    bool CollectingPack(Player* bot);
    bool PreparingPack(Player* bot);
    bool UsesCollectedPack(Player* bot);
    bool HasRecoveryApproach(Player* bot);
    bool RequiresIndividualPickup(Unit* enemy);

    bool HasCollectorRecovery(Player* bot);
    bool IsRecoveryTarget(Player* bot, Unit* victim);
    bool HoldCollectorCharge(Player* bot, Unit* target);
    bool IsPackSeedTarget(Player* bot, Unit* target);
    bool InPackExplosionRange(Player* bot, Unit* target);

    struct FlightState
    {
        bool active = false;
        unsigned addedFlags = 0;
        unsigned traceAt = 0;
        char const* traceDecision = nullptr;
    };

    bool MovingForCast(Player const* bot);
    bool TickFlight(PlayerbotAI* ai, FlightState& state, bool& moving);
    Creature* DedicatedTankAdd(Player* bot);
    bool RequiresDirectPickup(Unit const* enemy);
    bool IsDedicatedAdd(Unit const* enemy);
    bool ReservedAdd(Player* bot, Unit const* target);
    bool AllowsFocus(Player* bot, Unit const* target);
    bool AllowsDamageCast(Player* bot, Unit const* target);

    struct VolleyWindow
    {
        bool active, bolts;
        unsigned nextBolts, boltsEnd;
    };
    VolleyWindow VolleyFor(Player* bot, std::vector<delrissa::Task>* controls = nullptr);
    bool PullPreparationReady(Player* bot, Unit* target);
    unsigned ControlRenewal(Player* bot, delrissa::Task const& task, unsigned castMs);
    bool HasUncontrolledAttacker(Player* bot);

    bool CastPenalty(Player* bot);
    bool OwnCurseOnly(Player* bot, Unit* target);
    bool NeedsDirectHeal(float hp, float emergency);
    bool PureHot(SpellEntry const* spell);
    char const* EmergencyHeal(unsigned playerClass);
    Player* ProtectionTarget(Player* bot);
    void TraceProtection(Player* bot, Player* target, unsigned spell);
    Creature* GroupDispelBoss(Player* bot);
    std::vector<Player*> GroupDispelTargets(Player* bot);
    unsigned GroupDebuff();
    unsigned GroupDispelSpell();
    struct DispelPoint { unsigned covered = 0; float x = 0, y = 0, z = 0; };
    DispelPoint PlanGroupDispel(PlayerbotAI* ai, std::vector<Player*> const& affected);

    template<class Point, class CanCast>
    DispelPoint BestDispelPoint(std::vector<Point> const& points, std::vector<Point> const& centers,
        float radius, CanCast canCast)
    {
        DispelPoint best;
        for (auto const& point : centers)
        {
            unsigned count = 0;
            for (auto const& patient : points)
                if ((patient - point).squaredLength() < radius * radius) ++count;
            if (count > best.covered && canCast(point))
                best = {count, point.x, point.y, point.z};
        }
        return best;
    }

    struct DamageCandidate
    {
        SpellEntry const* spell;
        int priority;
        float score;
    };
    constexpr int CastPriority(bool periodic, bool channel)
    {
        return periodic ? (channel ? 1 : 2) : 0;
    }
    constexpr bool PreferCast(DamageCandidate const& a, DamageCandidate const& b)
    {
        return a.priority != b.priority ? a.priority > b.priority : a.score > b.score;
    }
    std::vector<DamageCandidate> PenaltyCasts(Player* bot, Unit* target,
        std::function<float(SpellEntry const*)> const& damage);
}
