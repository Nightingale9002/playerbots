#pragma once
#include "Movement/MoveSplineInit.h"

class Player;
class Unit;
class PlayerbotAI;
class Creature;
namespace partypos { struct Slot; }
namespace ai::nightbane
{
    bool Active(Player* bot);
    bool Airborne(Player* bot);
    bool Slot(Player* bot, partypos::Slot& out);
    bool Tick(PlayerbotAI* ai, bool& moving);
    bool FormationReady(Player* bot);
    bool AllowsTarget(Player* bot, Unit* target);
    bool Handles(Player* bot, Unit* target);
    Player* Owner(Player* bot, Unit* target);
    Player* MainTank(Player* bot);
    Player* FullHealthPatient(Player* bot);
    bool HealingActive(Player* bot);
    bool SoaksCharredEarth(Player* bot);
    bool MayCrossCharredEarth(Player* bot);
    Creature* CollectorRecoveryBoss(Player* bot);
    bool IsTank(Player* bot, Unit* patient);
    bool RouteAllowed(Player* bot, Movement::PointsArray const& path);
}
