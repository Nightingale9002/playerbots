#pragma once
#include <algorithm>
#include <cmath>
#include <ctime>
#include <functional>
#include <vector>
#include <set>
#include <map>

class ObjectGuid;
class DynamicObject;
class Creature;
namespace ai::encounterposition { struct Result; }
class Player;
class PlayerbotAI;
class Unit;
struct SpellEntry;
namespace ai::partycontrol { struct ControlTask; }

// The rotation asks about combat decisions. Encounter identity, phase and
// ordering of competing rules stay behind this interface.
namespace ai::encountercombat
{
    bool RankedTankCeiling(Unit* target, Player* bot);
    bool MaintainFocusDots(Player* bot, Unit* focus, Unit* other);
    bool UseVictimThreatCeiling(Player* bot, Unit* target);
    bool PreferLightningBolt(Player* bot, Unit* target);
    bool BypassesThreatControl(Player* bot, Unit* target);
    bool BurnWithoutThreatCap(Player* bot, Unit* target);
    bool WaiveOpeningLead(Player* bot, Unit* target);
    Unit* ForcedAttackTarget(Player* bot);
    bool AllowsFacingTarget(Player* bot, Unit* target);

    unsigned CountUnslowed(std::vector<Creature*> const& adds, float x, float y, float z, float radius);
    bool HasImprovedBlizzard(Player* bot);
    Creature* IncomingBlizzardTarget(Player* bot,float x,float y,float z,float radius);
    bool PreferFlamestrike(Player* bot);
    bool ManagesPackSlow(Player* bot);
    Player* PackSlowMage(Player* member, Unit* center = nullptr);
    bool IncomingToTank(Unit* add);
    namespace waves
    {
        struct CollectedAdd { unsigned tank; bool clear = false; };
        using Pickups = std::map<ObjectGuid, CollectedAdd>;
        // Fixed baselines retained for the offline comparator.
        constexpr unsigned ClearCapacity(unsigned warlocks, unsigned mages,
            unsigned perWarlock = 5000, unsigned perMage = 1200)
        {
            return warlocks * perWarlock + mages * perMage;
        }

        struct ClearWindow
        {
            unsigned base, cap;
            constexpr bool Covers(unsigned hp) const { return hp <= cap; }
            constexpr unsigned RequiredLead(unsigned hp) const { return hp > base ? hp - base : 0; }
        };

        // A collected pack uses the full estimate. An individual caster may
        // spend its own threat lead to extend a smaller base up to the same cap.
        constexpr ClearWindow ClearThreshold(unsigned capacity, unsigned percent = 100)
        {
            return {static_cast<unsigned>(capacity * 1ULL * (percent < 100 ? percent : 100) / 100), capacity};
        }
        // Only count time before melee contact, including the verified part of
        // the current slow. Reserve one second and round DOWN to half seconds.
        inline unsigned ChaseTicks(float gap, float speed, float freeSpeed, float slowSeconds)
        {
            if (!(gap > 0 && speed > 0 && freeSpeed > 0)) return 0;
            float const slowed = std::min(gap / speed, slowSeconds);
            float const arrival = slowed + std::max(0.f, gap - slowed * speed) / freeSpeed;
            if (!(arrival > 1.f)) return 0;
            return static_cast<unsigned>(std::min(5.f, arrival - 1.f) * 2.f);
        }

        struct ClearRoster
        {
            unsigned seedHits[10] = {};
            unsigned fire = 0, arcane = 0, beast = 0, fury = 0;

            // Same-caster, same-victim Seed GO -> explosion GO cumulative
            // counts at 500 ms steps. Missing explosions contribute zero.
            static constexpr unsigned SeedExpected(unsigned ms, unsigned attempts)
            {
                constexpr unsigned hits[] = {0,0,9,61,107,138,160,173,180,191,193};
                unsigned const i = ms / 500;
                unsigned const count = i >= 10 ? hits[10] * 500
                    : hits[i] * 500 + (hits[i + 1] - hits[i]) * (ms % 500);
                return 1612 * count / (500 * attempts);
            }

            constexpr void AddSeed(unsigned castMs, bool planted)
            {
                if (!castMs) return;
                // A planted seed has already passed the cast-success check.
                for (unsigned i = 0; i < 10; ++i)
                {
                    unsigned const end = (i + 1) * 500;
                    if (planted) seedHits[i] += SeedExpected(end, 245);
                    for (unsigned t = castMs; t < end; t += castMs)
                        seedHits[i] += SeedExpected(end - t, 273);
                }
            }

            // Cumulative damage per mob in [0, n * 500 ms). Odd ticks of
            // whole-second combat-log curves use linear interpolation.
            constexpr unsigned Damage(unsigned ticks) const
            {
                if (!ticks) return 0;
                unsigned const i = ticks > 10 ? 9 : ticks - 1;
                constexpr unsigned fireHits[]  = {153,306,331,356,392,428,661,894,927,961};
                constexpr unsigned arcaneHits[] = {29,59,98,137,173,209,241,274,309,344};
                constexpr unsigned beastHits[] = {0,0,33,66,96,126,147,168,190,213};
                constexpr unsigned furyHits[]  = {210,420,420,420,420,420,420,420,420,420};
                return seedHits[i] + fire * fireHits[i] + arcane * arcaneHits[i]
                    + beast * beastHits[i] + fury * furyHits[i];
            }

            constexpr ClearWindow Window(unsigned ticks) const
            {
                return { Damage(ticks), ticks ? Damage(10) : 0u };
            }
        };

        void ObservePickup(Pickups& history, Unit* add, Player* collector);
    }
    bool TryChaseSlow(PlayerbotAI* ai, std::vector<Creature*> const& adds);
    bool TryPackSlow(PlayerbotAI* ai, std::vector<Creature*> const& adds,
        waves::Pickups const& collected);
    bool TryBlizzardSlow(PlayerbotAI* ai, std::vector<Creature*> const& adds, float x, float y, float z, bool rankOne = false, bool refreshChase = false);

    // Default alone falls through to ordinary targeting and threat rules.
    enum class Pickup { Default, Wait, Proceed };
    enum class Redirect { Default, Hold, Cast };
    // Only Default delegates to ordinary threat rules. A controlled actor
    // can still be allowed to attack (for example, the second tank).
    enum class ThreatAction { Default, Allow, Hold };
    struct ThreatDecision
    {
        ThreatAction action = ThreatAction::Default;
        bool control = false;
        constexpr bool Applies() const { return action != ThreatAction::Default; }
        constexpr bool Holds() const { return action == ThreatAction::Hold; }
        constexpr bool OverridesSpell(bool immune) const { return Holds() || (Applies() && !immune); }
    };
    ThreatDecision ThreatFor(Player* bot, Unit* target);
    bool TankThreat(Player* bot, Unit* target, unsigned rank, float& threat);
    bool AllowsTaunt(Player* bot, Unit* target);
    bool TankReadyForRebirth(Player* bot);
    bool OwnsMisdirection(Player* bot);

    bool EntranceReady(Player* bot, Unit* boss);
    bool OwnsFormation(Player* bot, Unit* boss);
    bool SuspendOrdinaryFormation(Player* leader);
    bool OwnsPosition(Player* bot);
    bool UsesWorkingPositionSweep(Player const* bot);

    enum class PreventiveHealing { None, Tanks, Raid };
    PreventiveHealing PrepareHealing(Player* bot);
    Player* AssignedTankPatient(Player* bot);
    float HealingGoal(Player* healer, Unit* patient);

    bool HealDuringPickup(Player* member, Creature* enemy);
    Pickup PickupFor(Player* member, Creature* enemy);
    Redirect RedirectThreat(PlayerbotAI* ai);
    bool CanRebuffAsOffTank(Player* bot, Unit* target);
    bool FireResistanceTankTarget(Unit const* target);
    Unit* SharedTankFocus(Player* bot);
    bool UsesPeriodicTriage(Player* bot);

    bool HoldSpellForMana(Player* bot, Unit* target, SpellEntry const* spell);
    unsigned ManaReserve(Player* bot);
    bool RecallPet(Player* bot, Unit* target=nullptr);
    bool HoldThreatRelief(Player* bot);
    bool HasFireResistanceDuty(Player* bot);

    bool PreloadDot(Player* bot, Unit* boss, unsigned firstRank);
    bool PreferDirectDamage(Unit* target, unsigned lifetimeMs);
    bool QuickKillPack(Unit* target);
    bool QuickKillAdd(Unit* target);
    bool UsesTimedDoom(Unit const* target);
    bool DoomWindow(Unit* target, unsigned spell);
    Creature* TimedDoomTarget(Player* bot);
    bool KeepWisdomSeal(Player* bot);
    bool HoldConsecration(Player* bot);
    bool PreferAgony(Unit* target);
    bool HoldManaPet(Unit* target, unsigned lifetimeMs);
    bool PreferVengeance(Unit const* target);

    Player* SpecialHealingAnchor(Player* bot);
    bool MaintainHealerSalvation(Player* bot);
    bool NeedsPeriodicHealing(Unit* patient);
    bool NeedsDirectPrecast(Unit* patient, bool* opening = nullptr);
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

    // One current binding and one unused item cooldown for a resurrection.
    constexpr bool ReserveSoulstone(unsigned earlierReady, bool covered)
    {
        return earlierReady < (covered ? 1u : 2u);
    }
    bool SoulstoneReserved(Player* bot);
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
    enum class FocusMode { Default, Hold, Single, AreaFirst, AreaPair };
    struct DamagePlan
    {
        Unit* target = nullptr;
        FocusMode mode = FocusMode::Default;
        // Optional exact second target for a mixed pair in this decision only.
        Unit* areaPartner = nullptr;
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
        Unit* handoff = nullptr;
    };
    TankAssignment TankTargets(Player* bot, Unit* current, std::vector<Unit*>& targets);
    struct Recovery
    {
        Creature* boss = nullptr;
        char const* reason = nullptr;
        bool engageMelee = false;
    };
    Recovery CollectorRecovery(Player* bot);

    bool UsesTankRotation(Unit const* target);
    bool HasResistanceGear(Player* tank);
    Player* NatureResistanceAnchor(Player* hunter);
    bool MaintainTremor(Player* bot);
    Player* FrostTotemAnchor(Player* bot);
    Player* GroundingAnchor(Player* bot);
    Player* FrostCoverageAnchor(Player* bot);
    bool NeedsFrostAura(Player* bot);
    Player* RotationHealingAnchor(Player* bot);
    Player* AssignedBossTank(Player* bot, Unit* target, Player** scheduled = nullptr);
    bool RotationReady(Player* bot, Unit* target);

    bool CollectorWave(Player* bot);
    Player* SpawnRescueTarget(Player* bot);
    float RescueNovaRadius(Player* bot);
    bool RescueNova(Player* bot, Unit* target = nullptr);
    Creature* LooseTarget(Player* bot);
    bool CollectingPack(Player* bot);
    bool PreparingPack(Player* bot);
    struct WavePost
    {
        unsigned instance = 0, wave = 0;
        bool field = false, arrived = false;
    };
    bool DefendWave(PlayerbotAI* ai, WavePost& post);
    bool CommittedWaveTarget(Player* bot, Unit* enemy);
    bool RaidPickupTarget(Player* member, Creature* enemy);
    bool UsesCollectedPack(Player* bot);
    bool HasRecoveryApproach(Player* bot);
    Creature* HealerRecoveryAdd(Player* bot, bool& inPosition);
    bool ApproachRecoveryAdd(Player* bot, Creature* add);
    bool RequiresIndividualPickup(Unit* enemy);

    bool HasCollectorRecovery(Player* bot);
    bool IsRecoveryTarget(Player* bot, Unit* victim);
    bool HoldCollectorCharge(Player* bot, Unit* target);
    uint64 FlameWave(Player* bot);
    bool IsPackSeedTarget(Player* bot, Unit* target);
    bool InPackExplosionRange(Player* bot, Unit* target);

    struct FlightState
    {
        bool active = false;
        unsigned addedFlags = 0;
        unsigned traceAt = 0;
        char const* traceDecision = nullptr;
    };

    bool InterruptShielded(Unit const* target);
    bool GravityFlight(Player const* bot);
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
    VolleyWindow VolleyFor(Player* bot, std::vector<partycontrol::ControlTask>* controls = nullptr);
    bool PullPreparationReady(Player* bot, Unit* target);
    unsigned ControlRenewal(Player* bot, partycontrol::ControlTask const& task, unsigned castMs);
    bool HasUncontrolledAttacker(Player* bot);

    bool CastPenalty(Player* bot);
    unsigned CastPenaltyDamage(Player* bot);
    bool OwnCurseOnly(Player* bot, Unit* target);
    bool NeedsDirectHeal(float hp, float emergency);
    bool PureHot(SpellEntry const* spell);
    char const* EmergencyHeal(unsigned playerClass);
    Player* ProtectionTarget(Player* bot);
    void TraceProtection(Player* bot, Player* target, unsigned spell);
    using LastGroupDispel = std::time_t (*)(Player*);
    unsigned ReservedDispelAura(Player* bot, LastGroupDispel lastCast);
    struct DispelPoint { unsigned covered = 0; float x = 0, y = 0, z = 0; };
    enum class DispelAction { None, Area, Single };
    constexpr DispelAction ChooseDispel(bool assigned, bool self, bool instantOnly)
    {
        if (!assigned) return DispelAction::Single;
        return self && !instantOnly ? DispelAction::Area : DispelAction::None;
    }
    struct DispelPlan
    {
        Creature* boss = nullptr;
        DispelPoint area;
        std::vector<Player*> affected;
    };
    // A null boss means no cast. Area and ordered single casts are mutually exclusive.
    DispelPlan PlanGroupDispel(PlayerbotAI* ai, bool instantOnly, LastGroupDispel lastCast);
    void TraceDispel(Player* bot, DispelPlan const& plan, Player* single);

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

    namespace council
    {
        using ResolveSpell = std::function<unsigned(char const*)>;
        using SpellReady = std::function<bool(unsigned)>;
        using AuraTime = std::function<int(char const*)>;
        using CastShield = std::function<bool(Unit*, char const*, Unit*, unsigned)>;
        bool Shield(PlayerbotAI* ai, ResolveSpell const& resolve, SpellReady const& ready,
            AuraTime const& aura, CastShield const& cast);
        void TryOpening(Player* bot, Unit* target, std::function<bool()> const& prepare);
        bool UrgentPosition(PlayerbotAI* ai, encounterposition::Result& result,
            std::function<void()> const& survival);
        bool Reserved(Player* bot, SpellEntry const* spell, Unit* target);
        bool CurseDuty(Player* bot, Unit* target);
        bool TraceCurse(Unit const* target);
        void NoteHealRejected(Player* bot, Unit* target, unsigned spell, unsigned result);
        bool PrioritizeFullHealth(Player* bot, Unit* target);
        bool TimedOpening(Unit* target);
        bool Prepare(Player* bot, Unit* target);
        bool OwnsRedirect(Player* bot);
        Unit* BanishTarget(Player* bot);
        bool TickPreparation(PlayerbotAI* ai, bool& consumed);
        bool RolePosition(PlayerbotAI* ai, encounterposition::Result& result);
    }

    namespace gauntlet
    {
        enum class Ride { None, Riding, Arrived };
        struct Pack
        {
            DynamicObject* ground;
            std::set<Unit*> enemies;
            unsigned gathered;
            bool NeedsProtection(Player* warlock) const;
        };
        Pack GatheredPack(Player* bot);
        DynamicObject* SlowGround(Player* bot);
        Unit* SlowAnchor(Player* bot, DynamicObject* ground, float radius, unsigned& count);
        Ride Travel(Player* bot);
        bool BeginMount(Player* bot);
        bool HoldRotation(Player* bot);
        constexpr unsigned RescueThreshold(bool active) { return active ? 2u : 4u; }
        bool Active(Player* bot);
        bool ProtectedAoe(Player* bot, Unit* enemy);
        bool AllowsAoe(Player* bot, Unit* target);
        void GroundPoint(Player* bot, unsigned spell, float& x, float& y, float& z);
        std::set<Unit*> Enemies(Player* bot);
        bool CampOpening(Player* bot);
        void NoteConsecration(Player* bot);
        bool OpeningStage(Player* bot);
        bool HasStage(Player* bot);
        bool PermitsPull(Player* bot, Unit* target);
        void AppendPullTargets(Player* bot, float range, std::vector<Unit*>& targets);
        bool UpdateFocus(PlayerbotAI* ai);
        bool IsAirborneAdd(Unit const* target);
        bool WantsMount(Player* bot);
        void MountResolved(Player* bot);
        bool TravelHeld(Player* bot);
        bool OnFoot(Player* lead);
        bool CampReady(Player* bot, Player* lead);
        Player* Lead(Player* bot);
        void BeginFrame(Player* bot);
        Creature* StormBoss(Player* bot);
        bool StormActive(Player* bot);
    }

    namespace waves
    {
        struct Arena { bool active; Creature* boss; };
        struct Entries
        {
            unsigned instance = 0, wave = 0;
            std::set<unsigned long long> entered;

            void Reset()
            {
                instance = wave = 0;
                entered.clear();
            }
            void Begin(unsigned nextInstance, unsigned nextWave)
            {
                if (instance == nextInstance && wave == nextWave) return;
                instance = nextInstance;
                wave = nextWave;
                entered.clear();
            }
            static constexpr unsigned Required(bool warlock) { return warlock ? 15u : 10u; }
        };
        Arena Current(Player* bot);
        bool AoeReady(Player* bot, Entries& (*entriesFor)(Player*));
        Unit* ControlTarget(PlayerbotAI* ai, bool melee);
        unsigned AddPriority(Player* collector, Unit* add, bool packCaster, bool packWork);
        constexpr unsigned Priority(bool hatcher, bool packWork, bool loose, bool slowNeeded)
        {
            if (hatcher) return packWork ? 4u : 0u;
            return loose ? 1u : slowNeeded ? 2u : 3u;
        }

        template<class Guid>
        constexpr bool PreferSeed(unsigned health, unsigned count, Guid guid,
            unsigned bestHealth, unsigned bestCount, Guid bestGuid)
        {
            if (health != bestHealth) return health > bestHealth;
            if (count != bestCount) return count > bestCount;
            return guid < bestGuid;
        }
        bool Active(Player* bot);
        Creature* SeedTarget(PlayerbotAI* ai, unsigned seedId, SpellEntry const* explosion, float radius,
            bool (*occupied)(Player*, Unit*), std::function<bool(Creature*)> const& safe);
        Player* Collector(Player* bot);
        bool IsHatchling(Unit const* target);
        bool IsHatcher(Unit const* target);
        bool IsBoss(Unit const* target);
        bool HatcherDuty(Player* bot);
        bool IsPackCaster(Player* bot);
        bool CasterOnBoss(Player* bot);
        bool RefillBeforeHatcher(Player* bot);
        bool ReleasedHatcher(Player* bot, Unit* target);
        Creature* AssistHatcher(Player* bot);
        bool WisdomCollector(Player* bot);
        bool Loose(Player* bot, Unit* target);
        bool LooseFor(Player* collector, Unit* target);
        bool HeldNearby(Player* collector, Unit* target);
        bool Incoming(Player* collector, Unit* target);
        bool AtPickup(Player* bot, Unit const* target);
        bool PickupPoint(Player* bot, float& x, float& y, float& z);
        bool AllowsTarget(Player* bot, Unit* target);
        // Hold until pickup. Default keeps ordinary first-pass threat.
        // Only the cleanup phase can spend beyond the collector's lead.
        bool Collected(Player* bot, Unit* target);
        ThreatDecision PackThreat(Player* bot, Unit* target);
        bool DamageReady(Player* bot, Unit* target);
        std::vector<Creature*> Hatchlings(Player* bot);
        std::vector<Creature*> ArenaCreatures(Player* bot);
        bool Collecting(Player* bot);
        bool CollectorBossTarget(Player* bot, Unit* target);
        bool CollectorRecovering(Player* bot);
        bool AwaitingAdds(Player* bot);
        Player* ProtectionTarget(Player* bot);
        bool TryAreaSlow(PlayerbotAI* ai);
    bool TickBombs(PlayerbotAI* ai, bool* safeToCast = nullptr);
    }

    namespace airphase
    {
        Player* MainTank(Player* bot);
        bool Airborne(Player* bot);
        Creature* RecoveryBoss(Player* bot);
        Creature* GroundBoss(Player* bot);
        Creature* PickupBoss(Player* bot, bool& landing);
        bool IgnoresThreat(Player* bot, Unit* target);
        bool IsSummon(Player* bot, Unit* target);
        bool Tick(PlayerbotAI* ai, bool& moving);
    }

    namespace arena
    {
        bool Active(Player* bot);
        Unit* ActiveBoss(Player* bot);
        bool SingleTarget(Player* bot);
        bool ImmediatePickup(Player* bot, Unit* target);
        bool DeferRearPickup(Player* bot, Unit* target);
        bool AllowsPickup(Player* bot, Unit* target);
    }

    enum class ControlResult { Inactive, Interrupted, Assigned };
    ControlResult AssignedControls(Player* bot, std::vector<partycontrol::ControlTask>& tasks,
        std::function<bool(Unit*)> const& interrupt);
    Unit* AssignedEnergy(Player* bot);
    bool HoldWand(Player* bot);
    Creature* OverloadBoss(Player* bot);
    bool AllowsTankHealing(Player* bot, Unit* patient);
    bool HoldCleanse(unsigned debuff, Player* patient);
    bool ChannelerPullReady(Player* bot, Unit* target);
    bool IsChanneler(Unit const* target);
    Player* ChannelerTank(Player* bot, Unit* target);
    bool PrepareBanish(PlayerbotAI* ai, Unit* target, unsigned spell);
}
