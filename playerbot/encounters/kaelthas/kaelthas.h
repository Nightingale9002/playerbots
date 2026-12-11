#pragma once
#include "playerbot/BossBurstPolicy.h"

#include "playerbot/PlayerbotAI.h"
#include "playerbot/BotMovementPrimitives.h"
#include "playerbot/HazardModel.h"
#include "Entities/Creature.h"
#include "Entities/Pet.h"
#include "Maps/Map.h"
#include "MotionGenerators/MotionMaster.h"
#include "Movement/MoveSpline.h"
#include "Server/Opcodes.h"
#include "Server/WorldPacket.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <vector>

namespace ai { namespace kaelthas {

    // Spell 44264 has a 5 yd DBC radius. The core adds AOE_LEEWAY
    // while its caster runs, so a pursuing sphere reaches 7 yd.
    constexpr float SphereClearance = 5.f + AOE_LEEWAY + 3.f;


    constexpr float SphereAvoidanceDistance = SphereClearance + 6.f;


    constexpr float BossCleanupHealth = 60.f;


    // Ranged DPS help finish a weakened phoenix; melee wait for its egg.
    constexpr float PhoenixFocusHealth = 60.f;

struct FlightState
    {
        bool active = false;
        uint32 addedFlags = 0;
        uint32 traceAt = 0;
        char const* traceDecision = nullptr;
    };

    bool PhaseTwo(Unit const* boss);
    bool MeleeDamage(Player* bot);
    Creature* PhoenixBoss(Unit const* phoenix);
// Burn removes 5% every two seconds. Let it do the early work while DPS
    // stays on the boss; tanks may always establish threat on a new phoenix.
    // Eggs retain their independent database priority and idle-target permission.
    bool MayFocusPhoenix(Player* bot, Unit const* target);
    bool PhoenixOf(Unit const* actor, Unit const* boss);
    bool PhoenixCleanupRequired(Unit const* boss);
    Creature* TankPhoenix(Player* bot);
    bool AllowsTarget(Player const* bot, Unit const* target);
    bool GravityFlight(Player const* bot);
// The native flight flag persists while hovering. It is not displacement;
    // unfinished flight, ordinary movement and falling still prevent hard casts.
    bool MovingForCast(Player const* bot);
    void TraceFlight(PlayerbotAI* ai, FlightState& state, char const* decision,
        Creature* sphere = nullptr, float distance = -1.f, G3D::Vector3 const* destination = nullptr);
    float DistanceSquared(G3D::Vector3 const& a, G3D::Vector3 const& b);
// Relative-motion clearance for a straight flight, including the sphere's
    // current pursuit. A sphere can fly; horizontal separation alone is unsafe.
    float FlightClearance(G3D::Vector3 const& start, G3D::Vector3 const& end,
        float speed, Creature* sphere);
// Only the native flight aura authorizes this controller. It owns movement,
    // while stationary bots retain their ordinary healing and damage decisions.
    bool TickGravity(PlayerbotAI* ai, FlightState& state, bool& moving);

} }

namespace ai::kaelthas { bool IsPhoenix(Unit const* unit); }

namespace ai::kaelthas
{
    bossburst::Decision BurstDecision(Player* bot);
    bool TryBurst(PlayerbotAI* ai, bossburst::Actions const& actions);
}
