#pragma once

#include "Grids/CellImpl.h"
#include "Grids/GridNotifiers.h"
#include "Grids/GridNotifiersImpl.h"
#include "playerbot/playerbot.h"
#include "playerbot/ServerFacade.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/ScriptDevAI/scripts/eastern_kingdoms/zulaman/zulaman.h"
#include "Spells/SpellMgr.h"
#include "playerbot/EscapePathSafety.h"
#include <limits>
#include "playerbot/PlayerbotAI.h"
#include "Entities/Creature.h"
#include "Entities/GameObject.h"
#include "Entities/Player.h"
#include "Globals/ObjectMgr.h"
#include "Log/Log.h"
#include "Server/DBCStores.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include <algorithm>
#include <vector>
#include "playerbot/BotMovementPrimitives.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "MotionGenerators/PathFinder.h"
#include "AI/ScriptDevAI/include/sc_grid_searchers.h"
#include <map>
#include <mutex>
#include <set>

namespace ai::janalai {

    constexpr uint32 HatcherRight = 23818;


    constexpr uint32 HatcherLeft = 24504;

struct ArenaBounds
    {
        float left = -56.0f, right = -9.0f;
        float bottom = -std::numeric_limits<float>::infinity();
        float top = std::numeric_limits<float>::infinity();
    };

struct Tanks
    {
        Player* main = nullptr;
        Player* adds = nullptr;
    };

enum class WarlockPhase { None, Boss, Hatcher, Hatchlings };

    constexpr uint32 FrostTrapSpell = 13809;


    constexpr unsigned MinSlowTargets = 2;

    bool IsHatcher(Unit const* unit);
    instance_zulaman* ActiveInstance(Player* bot);
    bool Center(Player* bot, float& x, float& y, float& z);
    bool OnPlatform(Player* bot);
    std::vector<Creature*> ArenaCreatures(Player* bot);
    bool EntryPoint(Player* bot, float& x, float& y, float& z);
    std::vector<Creature*> Hatchlings(Player* bot);
    bool SecondFormation(Player* bot);
    bool ReceivingPoint(Player* bot, bool north, float& x, float& y, float& z,
        float setback = 9.5f);
    float FormationAngle(unsigned index);
    bool PickupPoint(Player* bot, float& x, float& y, float& z);
    bool HunterPoint(Player* bot, float& x, float& y, float& z);
    bool HunterTrapPoint(Player* bot, float& x, float& y, float& z);
    std::vector<Creature*> Firewalls(Player* bot);
    float FirewallRadius(Player* bot);
    ArenaBounds FirewallBounds(Player* bot, std::vector<Creature*> const& walls, float margin);
    bool Inside(ArenaBounds const& bounds, float x, float y);
    bool FirewallPointSafe(Player* bot, float x, float y);
    bool IsPackCaster(Player const* bot);
    bool AtPickupPoint(Player* bot, Unit const* target, float radius);
    bool UnslowedHatchling(Unit const* target);
    Tanks AssignTanks(Player* bot);
    bool LooseHatchling(Player* bot, Unit* target);
    bool CollectorAwaitingHatchlings(Player* bot);
    bool CollectorBossTarget(Player* bot, Unit* target);
    WarlockPhase WarlockWork(Player* bot);
    bool CollectorRecovering(Player* bot);
    bool AllowsTarget(Player* bot, Unit* target);
    std::vector<Creature*> Hatchlings(Player* bot);
    bool HeldBy(Player* tank, Creature* add);
    bool CollectingHatchlings(Player* bot);
    bool HoldAgainstHatchlings(Player* bot);
    bool DamageTargetCollected(Player* bot, Unit* target);
    Player* HatchlingProtectionTarget(Player* bot);
    bool CastTaunt(PlayerbotAI* ai, Creature* enemy);
    void KeepTankTarget(PlayerbotAI* ai, Creature* target);
    bool TryPickup(PlayerbotAI* ai, instance_zulaman* instance, std::vector<Creature*> const& adds);
    bool NeedsFrostTrapPlacement(Player* bot);
    unsigned CountUnslowed(std::vector<Creature*> const& hatchlings,
        float x, float y, float z, float radius);
    bool TryImprovedBlizzard(PlayerbotAI* ai, Player* bot, std::vector<Creature*> const& hatchlings);
    bool TryFrostTrap(PlayerbotAI* ai, Player* bot, std::vector<Creature*> const& hatchlings);
    bool TryAreaSlow(PlayerbotAI* ai, std::vector<Creature*> const& hatchlings);

template<class Points> inline bool FirewallPathSafe(Player* bot, Points const& points)
    {
        if (!ActiveInstance(bot)) return true;
        if (points.empty()) return false;
        auto const walls = Firewalls(bot);
        float const radius = FirewallRadius(bot);
        auto const bounds = FirewallBounds(bot, walls, radius);
        if (!Inside(bounds, points.back().x, points.back().y)) return false;
        float ax = bot->GetPositionX(), ay = bot->GetPositionY();
        for (size_t i = 1; i < points.size(); ++i)
        {
            float const bx = points[i].x, by = points[i].y;
            // Late arrivals may enter the inner rectangle; a member already
            // inside cannot leave it. Never make an outside start move farther out.
            if (bx < std::min(ax, bounds.left) || bx > std::max(ax, bounds.right)
                || by < std::min(ay, bounds.bottom) || by > std::max(ay, bounds.top)) return false;
            for (Creature* wall : walls)
                if (!pathsafety::NonIntrudingSegment2D(ax, ay, bx, by,
                        wall->GetPositionX(), wall->GetPositionY(), radius)) return false;
            ax = bx; ay = by;
        }
        return true;
    }

} // ai::janalai

namespace ai::janalai::bombgrid {

    struct Point { float x, y, z; bool safe = true, checked = false, terrainSafe = true, arenaSafe = true; };


    struct Circle { float x, y, radius; };

struct Member
    {
        std::set<size_t> rejected, late;
        size_t goal = size_t(-1);
        uint32 spline = 0;
        float speed = 0;
        bool blockedLogged = false, controlled = false;
    };


    struct State
    {
        std::vector<Point> points;
        std::set<ObjectGuid> seen;
        std::map<ObjectGuid, Member> members;
        uint32 tick = 0, touched = 0;
        size_t cursor = 0;
        bool active = false, throwing = false;
        bool firewallReady = false;
        float x = 0, y = 0, z = 0, margin = 1.0f;
        float bombRadius = 0, wallRadius = 0;
    };



    // The grid is shared by the encounter, without occupancy reservations.
    void Exclude(std::vector<Point>& points, Circle const& danger);
    size_t Nearest(std::vector<Point> const& points, float x, float y, std::set<size_t> const& rejected);
    float PathLength(Movement::PointsArray const& path);
    bool CanArrive(float length, float speed, uint32 remaining);
    float Radius(uint32 spell);
    void Begin(Player* bot, State& state);
    void Update(Player* bot, Creature* boss, State& state, bool throwing);
    bool Tick(PlayerbotAI* ai);

} // ai::janalai::bombgrid
