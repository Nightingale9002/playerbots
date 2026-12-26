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
#include "playerbot/EncounterPointGrid.h"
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
#include <memory>
#include <mutex>
#include <set>

namespace ai::encountercombat { struct ThreatDecision; }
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
    bool NeedsPackSlow(Player* bot);
    bool Center(Player* bot, float& x, float& y, float& z);
    bool OnPlatform(Player* bot);
    bool PositionActive(Player* bot, Creature* boss);
    bool PositionSlot(Player* bot, Creature* boss, partypos::Slot& out);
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
    bool HoldConsecration(Player* bot);
    bool CollectorBossTarget(Player* bot, Unit* target);
    WarlockPhase WarlockWork(Player* bot);
    bool CollectorRecovering(Player* bot);
    bool RescueNova(Player* bot, Unit* target);
    bool AllowsTarget(Player* bot, Unit* target);
    std::vector<Creature*> Hatchlings(Player* bot);
    bool HeldBy(Player* tank, Creature* add);
    encountercombat::ThreatDecision PackThreat(Player* bot, Unit* target);
    bool CollectingHatchlings(Player* bot);
    bool HoldAgainstHatchlings(Player* bot);
    bool DamageTargetCollected(Player* bot, Unit* target);
    Player* HatchlingProtectionTarget(Player* bot);
    bool CastTaunt(PlayerbotAI* ai, Creature* enemy);
    void KeepTankTarget(PlayerbotAI* ai, Creature* target);
    bool TryPickup(PlayerbotAI* ai, instance_zulaman* instance, std::vector<Creature*> const& adds);
    bool NeedsFrostTrapPlacement(Player* bot);
    bool TryFrostTrap(PlayerbotAI* ai, Player* bot, std::vector<Creature*> const& hatchlings);
    bool TryAreaSlow(PlayerbotAI* ai, std::vector<Creature*> const& hatchlings);

template<class Points> inline bool FirewallPathSafe(Player* bot, Points const& points)
    {
        if (!ActiveInstance(bot)) return true;
        if (points.empty()) return false;
        return FirewallPointSafe(bot, points.back().x, points.back().y);
    }

} // ai::janalai

namespace ai::janalai::bombgrid {

    using Point = pointgrid::Point;
    using Circle = pointgrid::Circle;
    using Member = pointgrid::Member;


    struct State
    {
        std::vector<Point> points;
        std::set<ObjectGuid> seen;
        std::map<ObjectGuid, Member> members;
        uint32 tick = 0, touched = 0;
        size_t cursor = 0;
        bool active = false, throwing = false, warning = false;
        bool firewallReady = false;
        float x = 0, y = 0, z = 0, margin = 1.0f;
        float bombRadius = 0, wallRadius = 0;
    };



    // The grid is shared by the encounter, without occupancy reservations.
    float Radius(uint32 spell);
    void Begin(Player* bot, State& state);
    // lock, when supplied, is released around native navigation work so one
    // member's PathFinder never blocks other encounters sharing the grid code.
    void Update(Player* bot, Creature* boss, State& state, bool throwing,
        std::unique_lock<std::mutex>* lock = nullptr);
    // safeToCast: 到达/保持安全格点时置 true（炸弹威胁仍在，但可原地继续输出）。
    bool Tick(PlayerbotAI* ai, bool* safeToCast = nullptr);

} // ai::janalai::bombgrid

namespace ai::janalai::bombgrid
{
    // Map 568, spell 43098 center (-34.316, 1149.64, 19.155). Regenerate
    // if the center, firewall spawns, spell radius or navmesh changes.
    // Original 3 yd grid in X/Y order, clipped at the four 21252 triggers
    // with the minimum 43114 margin (3 + 1 yd). Keep complete Detour ground
    // paths from center with at most 0.5 yd horizontal projection error.
    // Terrain height, live hazards and each player's route remain dynamic.
    struct BombPointXY { float x, y; };
    inline constexpr BombPointXY BombPoints[] =
    {
        {-47.0f, 1131.64f}, {-47.0f, 1134.64f}, {-47.0f, 1137.64f}, {-47.0f, 1140.64f},
        {-47.0f, 1143.64f}, {-47.0f, 1146.64f}, {-47.0f, 1149.64f}, {-47.0f, 1152.64f},
        {-47.0f, 1155.64f}, {-47.0f, 1158.64f}, {-47.0f, 1161.64f}, {-47.0f, 1164.64f},
        {-47.0f, 1167.64f},
        {-44.0f, 1128.64f}, {-44.0f, 1131.64f}, {-44.0f, 1134.64f}, {-44.0f, 1137.64f},
        {-44.0f, 1140.64f}, {-44.0f, 1143.64f}, {-44.0f, 1146.64f}, {-44.0f, 1149.64f},
        {-44.0f, 1152.64f}, {-44.0f, 1155.64f}, {-44.0f, 1158.64f}, {-44.0f, 1161.64f},
        {-44.0f, 1164.64f}, {-44.0f, 1167.64f}, {-44.0f, 1170.64f}, {-44.0f, 1173.64f},
        {-41.0f, 1128.64f}, {-41.0f, 1131.64f}, {-41.0f, 1134.64f}, {-41.0f, 1137.64f},
        {-41.0f, 1140.64f}, {-41.0f, 1143.64f}, {-41.0f, 1146.64f}, {-41.0f, 1149.64f},
        {-41.0f, 1152.64f}, {-41.0f, 1155.64f}, {-41.0f, 1158.64f}, {-41.0f, 1161.64f},
        {-41.0f, 1164.64f}, {-41.0f, 1167.64f}, {-41.0f, 1170.64f}, {-41.0f, 1173.64f},
        {-38.0f, 1128.64f}, {-38.0f, 1131.64f}, {-38.0f, 1134.64f}, {-38.0f, 1137.64f},
        {-38.0f, 1140.64f}, {-38.0f, 1143.64f}, {-38.0f, 1146.64f}, {-38.0f, 1149.64f},
        {-38.0f, 1152.64f}, {-38.0f, 1155.64f}, {-38.0f, 1158.64f}, {-38.0f, 1161.64f},
        {-38.0f, 1164.64f}, {-38.0f, 1167.64f}, {-38.0f, 1170.64f}, {-38.0f, 1173.64f},
        {-35.0f, 1128.64f}, {-35.0f, 1131.64f}, {-35.0f, 1134.64f}, {-35.0f, 1137.64f},
        {-35.0f, 1140.64f}, {-35.0f, 1143.64f}, {-35.0f, 1146.64f}, {-35.0f, 1149.64f},
        {-35.0f, 1152.64f}, {-35.0f, 1155.64f}, {-35.0f, 1158.64f}, {-35.0f, 1161.64f},
        {-35.0f, 1164.64f}, {-35.0f, 1167.64f}, {-35.0f, 1170.64f}, {-35.0f, 1173.64f},
        {-32.0f, 1128.64f}, {-32.0f, 1131.64f}, {-32.0f, 1134.64f}, {-32.0f, 1137.64f},
        {-32.0f, 1140.64f}, {-32.0f, 1143.64f}, {-32.0f, 1146.64f}, {-32.0f, 1149.64f},
        {-32.0f, 1152.64f}, {-32.0f, 1155.64f}, {-32.0f, 1158.64f}, {-32.0f, 1161.64f},
        {-32.0f, 1164.64f}, {-32.0f, 1167.64f}, {-32.0f, 1170.64f}, {-32.0f, 1173.64f},
        {-29.0f, 1128.64f}, {-29.0f, 1131.64f}, {-29.0f, 1134.64f}, {-29.0f, 1137.64f},
        {-29.0f, 1140.64f}, {-29.0f, 1143.64f}, {-29.0f, 1146.64f}, {-29.0f, 1149.64f},
        {-29.0f, 1152.64f}, {-29.0f, 1155.64f}, {-29.0f, 1158.64f}, {-29.0f, 1161.64f},
        {-29.0f, 1164.64f}, {-29.0f, 1167.64f}, {-29.0f, 1170.64f}, {-29.0f, 1173.64f},
        {-26.0f, 1128.64f}, {-26.0f, 1131.64f}, {-26.0f, 1134.64f}, {-26.0f, 1137.64f},
        {-26.0f, 1140.64f}, {-26.0f, 1143.64f}, {-26.0f, 1146.64f}, {-26.0f, 1149.64f},
        {-26.0f, 1152.64f}, {-26.0f, 1155.64f}, {-26.0f, 1158.64f}, {-26.0f, 1161.64f},
        {-26.0f, 1164.64f}, {-26.0f, 1167.64f}, {-26.0f, 1170.64f}, {-26.0f, 1173.64f},
        {-23.0f, 1131.64f}, {-23.0f, 1134.64f}, {-23.0f, 1137.64f}, {-23.0f, 1140.64f},
        {-23.0f, 1143.64f}, {-23.0f, 1146.64f}, {-23.0f, 1149.64f}, {-23.0f, 1152.64f},
        {-23.0f, 1155.64f}, {-23.0f, 1158.64f}, {-23.0f, 1161.64f}, {-23.0f, 1164.64f},
        {-23.0f, 1167.64f},
        {-20.0f, 1131.64f}, {-20.0f, 1134.64f}, {-20.0f, 1137.64f}, {-20.0f, 1140.64f},
        {-20.0f, 1143.64f}, {-20.0f, 1146.64f}, {-20.0f, 1149.64f}, {-20.0f, 1152.64f},
        {-20.0f, 1155.64f}, {-20.0f, 1158.64f}, {-20.0f, 1161.64f}, {-20.0f, 1164.64f},
        {-20.0f, 1167.64f},
        {-17.0f, 1131.64f}, {-17.0f, 1134.64f}, {-17.0f, 1137.64f}, {-17.0f, 1140.64f},
        {-17.0f, 1143.64f}, {-17.0f, 1146.64f}, {-17.0f, 1149.64f}, {-17.0f, 1152.64f},
        {-17.0f, 1155.64f}, {-17.0f, 1158.64f}, {-17.0f, 1161.64f}, {-17.0f, 1164.64f},
        {-17.0f, 1167.64f},
    };
}
