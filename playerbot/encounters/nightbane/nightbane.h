#pragma once
#include "Movement/MoveSplineInit.h"
#include "playerbot/HealingStrategy.h"

class Player;
class Unit;
class PlayerbotAI;
class Creature;
struct SpellEntry;
namespace partypos { struct Slot; }
namespace ai::nightbane
{
    Creature* TerraceBoss(Player* requester);
    bool Active(Player* bot);
    uint64 AirWave(Player* bot);
    bool Airborne(Player* bot);
    bool Slot(Player* bot, partypos::Slot& out);
    bool Tick(PlayerbotAI* ai, bool& moving, bool* holdActions = nullptr);
    bool FormationReady(Player* bot);
    bool AllowsTarget(Player* bot, Unit* target);
    bool Handles(Player* bot, Unit* target);
    bool IsSummonedSkeleton(Player* bot, Unit* target);
    bool IgnoresThreat(Player* bot, Unit* target);
    Player* Owner(Player* bot, Unit* target);
    Player* MainTank(Player* bot);
    Creature* GroundTankBoss(Player* bot);
    Creature* TankPickupBoss(Player* bot, bool& landing);
    Player* FullHealthPatient(Player* bot);
    healing::Strategy HealingStrategy(Player* bot);
    bool Heal(Player* bot, healing::Execute const& execute, dpsfsm::TickResult& result);
    bool SoaksCharredEarth(Player* bot);
    bool MayCrossCharredEarth(Player* bot);
    Creature* CollectorRecoveryBoss(Player* bot);
    bool AllowsSpell(Player* bot, SpellEntry const* spell);
    bool IsTank(Player* bot, Unit* patient);
    bool RouteAllowed(Player* bot, Movement::PointsArray const& path);
    Movement::PointsArray NavigationPoints(Player* bot);
    bool OrderEscapePoints(Player* bot, Movement::PointsArray& points);
    bool SnapDestination(Player* bot, G3D::Vector3 const& requested, G3D::Vector3& destination);
}
