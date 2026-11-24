#include "DungeonActions.h"
#include "playerbot/strategy/values/PositionValue.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/ServerFacade.h"
#include "Grids/GridNotifiers.h"
#include "Grids/GridNotifiersImpl.h"
#include "Grids/CellImpl.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/strategy/values/LastMovementValue.h"
#include "Movement/MoveSpline.h"
#include "MotionGenerators/PathFinder.h"
#include "playerbot/EscapePathSafety.h"
#include "playerbot/PullbackSafety.h"

using namespace ai;

namespace
{
    bool EscapeRouteSafe(Player* bot, WorldPosition const& from, WorldPosition const& to,
        std::list<HazardPosition> const& hazards)
    {
        for (HazardPosition const& hazard : hazards)
        {
            if (hazard.first.getMapId() != from.getMapId()) continue;
            // [统一危险模型 2026-11-20] 角色豁免（含坦克 soak）先过闸；
            //   半径 = 模型 Reach（= 有效半径 + 2.0 余量，与旧 HazardAvoidanceRadius 同值）。
            if (!hazard::Dodges(bot, hazard.info)) continue;
            float const radius = hazard::Reach(hazard.info);
            float previous = partypos::Dist2d(from.getX(), from.getY(), hazard.first.getX(), hazard.first.getY());
            bool outside = previous >= radius;
            for (int step = 1; step <= 12; ++step)
            {
                float const t = float(step) / 12.0f;
                float const distance = partypos::Dist2d(from.getX() + (to.getX() - from.getX()) * t,
                    from.getY() + (to.getY() - from.getY()) * t, hazard.first.getX(), hazard.first.getY());
                if ((outside && distance < radius) || (!outside && distance + 0.05f < previous))
                    return false;
                outside = outside || distance >= radius;
                previous = distance;
            }
            if (!outside) return false;
        }
        return true;
    }

    bool EscapePathSafe(Player* bot, Movement::PointsArray const& path,
        std::list<HazardPosition> const& hazards)
    {
        if (path.size() < 2) return false;
        float length = 0.0f;
        for (size_t i = 1; i < path.size(); ++i)
            length += (path[i] - path[i - 1]).length();
        if (!std::isfinite(length) || length > hazard::MaxEscapeRange)
            return false;
        G3D::Vector3 const& end = path.back();
        for (HazardPosition const& hazard : hazards)
        {
            if (hazard.first.getMapId() != bot->GetMapId()) continue;
            if (!hazard::Dodges(bot, hazard.info)) continue;
            if (hazard::HazardBlocks(bot, hazard.info, end.x, end.y, end.z))
                return false;
        }

        for (size_t i = 1; i < path.size(); ++i)
        {
            G3D::Vector3 const& a = path[i - 1];
            G3D::Vector3 const& b = path[i];
            for (HazardPosition const& hazard : hazards)
            {
                if (hazard.first.getMapId() != bot->GetMapId()) continue;
                if (!hazard::Dodges(bot, hazard.info)) continue;
                if (!pathsafety::NonIntrudingSegment2D(a.x, a.y, b.x, b.y,
                        hazard.first.getX(), hazard.first.getY(), hazard::Reach(hazard.info)))
                    return false;
            }

            // Check both feet and body: head-height LOS alone can pass over a
            // low wall. The spline's actual Z must stay on the sampled floor,
            // not merely have some ground within TerrainOK's three-yard band.
            for (float height : { 0.5f, bot->GetCollisionHeight() })
                if (!bot->GetMap()->IsInLineOfSight(a.x, a.y, a.z + height, b.x, b.y, b.z + height, false))
                    return false;
            uint32 const steps = std::max(1u, uint32(std::ceil((b - a).length() / 0.5f)));
            for (uint32 step = 0; step <= steps; ++step)
            {
                float const t = float(step) / steps;
                G3D::Vector3 const point = a + (b - a) * t;
                float ground;
                if (!partypos::TerrainOK(bot->GetMap(), point.z, point.x, point.y, ground)
                    || fabsf(ground - point.z) > 0.75f)
                    return false;
            }
        }
        std::vector<ai::pullback::Point> addPath;
        for (auto const& point : path) addPath.push_back({point.x, point.y, point.z});
        return ai::pullback::PathAllowed(bot, addPath);
    }

    Movement::PointsArray RemainingEscapePath(Player* bot)
    {
        Movement::PointsArray path;
        path.emplace_back(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
        auto const& spline = bot->movespline->_Spline();
        for (int32 i = bot->movespline->GetRawPathIndex() + 1; i <= spline.last(); ++i)
            path.push_back(spline.getPoint(i));
        return path;
    }

    bool PathFollowsWall(Unit* boss, Movement::PointsArray const& path)
    {
        for (size_t i = 1; i < path.size(); ++i)
        {
            G3D::Vector3 const segment = path[i] - path[i - 1];
            unsigned const samples = std::max(1u, unsigned(std::ceil(segment.length() / 2.0f)));
            for (unsigned j = 1; j <= samples; ++j)
            {
                auto const point = path[i - 1] + segment * (float(j) / samples);
                if (!partypos::WallBehind(boss, point.x, point.y, point.z)) return false;
            }
        }
        return true;
    }
}

void MoveAwayFromHazard::StopObsoleteAuraEscape()
{
    LastMovement& lastMove = AI_VALUE(LastMovement&, "last movement");
    if (lastMove.hazardEscapeAuraSource.IsEmpty())
        return;

    if (!bot->movespline->Finalized() && lastMove.hazardEscapeSpline == bot->movespline->GetId())
    {
        hazard::Hazard aura;
        aura.kind = lastMove.hazardEscapeKind;
        aura.source = lastMove.hazardEscapeAuraSource;
        aura.spell = lastMove.hazardEscapeAuraSpell;
        if (hazard::Dodges(bot, aura))
            return;
        bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::Escape);
        if (!bot->movespline->Finalized() && lastMove.hazardEscapeSpline == bot->movespline->GetId())
            return;
    }
    lastMove.hazardEscapeAuraSource.Clear();
    lastMove.hazardEscapeAuraSpell = 0;
}

bool MoveAwayFromHazard::Execute(Event& event)
{
        MotionMaster::MovementScope movementOwner(*bot->GetMotionMaster(), MovementOwner::Escape);
        if (!bot->GetMotionMaster()->CanChangeMovement()) return false;
    const std::list<HazardPosition>& hazards = AI_VALUE(std::list<HazardPosition>, "hazards");

    // Get the closest hazard to move away from
    const HazardPosition* closestHazard = nullptr;
    float closestHazardDistance = 9999.0f;
    for (const HazardPosition& hazard : hazards)
    {
        const WorldPosition& hazardPosition = hazard.first;
        if (hazardPosition.getMapId() != bot->GetMapId()) continue;
        // [统一危险模型 2026-11-20] "我是否站在这个危险里"改由模型判定：
        //   几何（2D 距离 <= 有效半径 + 余量）等价于旧 HazardAvoidanceRadius 比较，
        //   另外套用角色豁免（坦克 soak 之后这里就不会再把它当成要躲的地板）。
        if (!hazard::HazardBlocks(bot, hazard.info, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()))
            continue;
        const float distance = partypos::Dist2d(bot->GetPositionX(), bot->GetPositionY(), hazardPosition.getX(), hazardPosition.getY());
        if (distance < closestHazardDistance)
        {
            closestHazardDistance = distance;
            closestHazard = &hazard;
        }
    }

    if (closestHazard)
    {
        // Check if the bot is inside the closest hazard
        const float hazardRadius = hazard::Reach(closestHazard->info);
        if (closestHazardDistance <= hazardRadius)
        {
            // [BOT-METRICS 2026-10-17] 记一次"被地面技覆盖"（= 需要躲），用于量化躲地板能力。
            sPlayerbotAIConfig.logEvent(ai, "bm_dodge", std::to_string((int)closestHazardDistance));

            const WorldPosition initialPosition(closestHazard->first);
            const WorldPosition origin(bot);
            const float maxEscapeDistance = std::min(hazard::MaxEscapeRange, hazardRadius * 2.0f + 3.0f);
            LastMovement& lastMove = AI_VALUE(LastMovement&, "last movement");
            if (!bot->GetTransport() && !bot->movespline->Finalized()
                && lastMove.hazardEscapeSpline == bot->movespline->GetId())
            {
                if (EscapePathSafe(bot, RemainingEscapePath(bot), hazards))
                    return true;
                ai->StopMoving();
            }
            lastMove.hazardEscapeSpline = 0;
            lastMove.hazardEscapeAuraSource.Clear();
            lastMove.hazardEscapeAuraSpell = 0;

            // Every direction must leave the floor hazard without entering an idle
            // hostile's aggro radius. A rejected path advances to the next direction.
            auto escape = [&](Unit* wallBoss)
            {
                // Start with the outward direction, then test the full circle.
                float angle = initialPosition.getAngleTo(origin);
                const uint8 attempts = 24;
                float angleIncrement = (float)((2 * M_PI) / attempts);

                for (float distance = 0.75f; distance <= maxEscapeDistance; distance += 0.75f)
                for (uint8 i = 0; i < attempts; i++)
                {
                    WorldPosition point = origin + WorldPosition(0, distance * cos(angle), distance * sin(angle), 0.0f);
                    float ground;
                    bool const onFloor = partypos::TerrainOK(bot->GetMap(), origin.getZ(), point.getX(), point.getY(), ground);
                    if (onFloor) point.setZ(ground);

                    // Exit the current floor hazard without entering another one.
                    if (onFloor && (!wallBoss || partypos::WallBehind(wallBoss, point.getX(), point.getY(), point.getZ()))
                        && !IsHazardNearby(point, hazards) && EscapeRouteSafe(bot, origin, point, hazards)
                        && partypos::PathLooksWalkable(bot->GetMap(), origin.getX(), origin.getY(), origin.getZ(),
                            point.getX(), point.getY(), point.getZ()))
                    {
                        if (bot->IsWithinLOS(point.getX(), point.getY(), point.getZ() + bot->GetCollisionHeight()))
                        {
                            PathFinder finder(bot);
                            if (finder.calculate(point.getX(), point.getY(), point.getZ())
                                && !(finder.getPathType() & (PATHFIND_NOPATH | PATHFIND_INCOMPLETE)))
                            {
                                Movement::PointsArray path = finder.getPath();
                                if (!path.empty()) path.front() = origin.getVector3();
                                if (path.size() >= 2
                                    && (path.back() - point.getVector3()).squaredLength() <= 1.0f
                                    && EscapePathSafe(bot, path, hazards)
                                    && (!wallBoss || PathFollowsWall(wallBoss, path)))
                                {
                                    if (ai->HasStrategy("debug move", BotState::BOT_STATE_COMBAT))
                                        bot->SummonCreature(15631, path.back().x, path.back().y, path.back().z, 0.0f, TEMPSPAWN_TIMED_DESPAWN, 5000.0f);

                                    if (IsReaction()) bot->InterruptNonMeleeSpells(false);
                                    if (!ai->CanMoveDuringFsmCast() || !ai->CanMove() || bot->GetTransport())
                                        return false;
                                    bot->GetMotionMaster()->MovePath(path, FORCED_MOVEMENT_RUN, false, false);
                                    if (bot->movespline->Finalized()) return false;
                                    lastMove.hazardEscapeSpline = bot->movespline->GetId();
                                    if (closestHazard->info.kind == hazard::HazardKind::SelfAuraAoe
                                        || closestHazard->info.kind == hazard::HazardKind::EnemyBuffGround)
                                    {
                                        lastMove.hazardEscapeKind = closestHazard->info.kind;
                                        lastMove.hazardEscapeAuraSource = closestHazard->info.source;
                                        lastMove.hazardEscapeAuraSpell = closestHazard->info.spell;
                                    }
                                    if (!IsReaction()) WaitForReach(path);
                                    return true;
                                }
                            }
                        }
                    }

                    if (ai->HasStrategy("debug move", BotState::BOT_STATE_COMBAT))
                    {
                        bot->SummonCreature(1, point.getX(), point.getY(), point.getZ(), 0.0f, TEMPSPAWN_TIMED_DESPAWN, 5000.0f);
                    }

                    angle += angleIncrement;
                }
                return false;
            };
            Unit* boss = bot->GetVictim();
            if (bot->GetMapId() == 532 && PlayerbotAI::IsTank(bot) && boss && boss->GetEntry() == 15690
                && boss->GetVictim() == bot)
            {
                if (partypos::WallBehind(boss, origin.getX(), origin.getY(), origin.getZ())
                    && escape(boss)) return true;
            }
            return escape(nullptr);
        }
    }

    return false;
}

bool MoveAwayFromHazard::isPossible()
{
    if (MovementAction::isPossible())
    {
        return ai->CanMove();
    }

    return false;
}

bool MoveAwayFromHazard::IsHazardNearby(const WorldPosition& point, const std::list<HazardPosition>& hazards) const
{
    for (const HazardPosition& hazard : hazards)
    {
        if (hazard.first.getMapId() != point.getMapId()) continue;
        // [统一危险模型 2026-11-20] 单点判定统一走 HazardBlocks（含角色豁免）。
        if (hazard::HazardBlocks(bot, hazard.info, point.getX(), point.getY(), point.getZ()))
        {
            return true;
        }
    }

    return false;
}

bool MoveAwayFromCreature::CreatureSearchHelperFunction(Event& event, uint32 creatureId)
{
    // Get the active attacking creatures
    std::list<Creature*> creatures;
    size_t closestCreatureIdx = 0;
    float closestCreatureDistance = 9999.0f;

    // Iterate through the near creatures
    std::list<Unit*> units;
    MaNGOS::AllCreaturesOfEntryInRangeCheck u_check(bot, creatureID, range);
    MaNGOS::UnitListSearcher<MaNGOS::AllCreaturesOfEntryInRangeCheck> searcher(units, u_check);
    Cell::VisitAllObjects(bot, searcher, range);

    for (Unit* unit : units)
    {
        Creature* creature = (Creature*)unit;
        if (creature)
        {
            creatures.push_back(creature);

            // Get the closest creature to the bot
            const float distance = bot->GetDistance(creature);
            if (distance < closestCreatureDistance)
            {
                closestCreatureDistance = distance;
                closestCreatureIdx = creatures.size() - 1;
            }
        }
    }

    if (creatures.empty() || closestCreatureDistance >= range)
    {
        return false;
    }

    const std::list<HazardPosition>& hazards = AI_VALUE(std::list<HazardPosition>, "hazards");

    // Get the closest creature reference
    auto it = creatures.begin();
    advance(it, closestCreatureIdx);
    Creature* closestCreature = *it;
    // Remove the closest creature from the list to prevent checking it twice
    creatures.erase(it);

    // [2026-11-18] 逃跑不许每 tick 重新下发：
    //   MoveTo() → DispatchMovement() 开头是无条件 `mm.Clear()`，而"离 BOSS 太近"这种
    //   触发器每 tick 都会叫一次 ⇒ 每一步刚起步就被清掉重来，被点名的人会原地卡住。
    //   判据只用既有的有效性校验：上一次下发的落点**仍然通过 IsValidPoint**
    //   （不在怪堆、不在危险地面、有视线、可达），且角色还在朝它走，就让它走完。
    struct Escape { WorldPosition point; uint32 creature; };
    static std::map<uint32, Escape> s_escape;
    auto previous = s_escape.find(bot->GetGUIDLow());
    if (previous != s_escape.end() && previous->second.creature == closestCreature->GetGUIDLow()
        && previous->second.point.getMapId() == bot->GetMapId()
        && bot->IsMoving()
        && previous->second.point.distance(WorldPosition(bot)) > 0.5f
        && IsValidPoint(previous->second.point, creatures, hazards))
    {
        return true;
    }

    // Generate the initial angle directly behind the bot looking at the closest creature
    WorldPosition botPosition(bot);
    WorldPosition targetPosition(closestCreature);
    float angleLeft = targetPosition.getAngleTo(botPosition);
    float angleRight = angleLeft;

    Group* group = bot->GetGroup();
    bool shouldRunToHeal = group && healersSafe && !ai->IsHeal(bot, true);
    if (shouldRunToHeal)
    {
        std::list<WorldPosition> points;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || !sServerFacade.IsAlive(member))
                continue;

            if (ai->IsHeal(member, true))
            {
                WorldPosition healPosition(member);
                points.push_back(healPosition);
            }
        }
        // Use a minimal move from where we are to a safe spot.
        if (!points.empty())
        {
            points.sort([botPosition](WorldPosition i, WorldPosition j) { return botPosition.fDist(i) < botPosition.fDist(j); });
            WorldPosition* validPoint = &points.front();
            if (IsValidPoint(points.front(), creatures, hazards))
            {
                if (MoveTo(bot->GetMapId(), validPoint->getX(), validPoint->getY(), validPoint->getZ(), false, IsReaction(), false, false))
                {
                    s_escape[bot->GetGUIDLow()] = {*validPoint, closestCreature->GetGUIDLow()};
                    if (!IsReaction())
                        WaitForReach(validPoint->distance(botPosition));
                    return true;
                }
            }

        }
    }

    const uint8 attempts = 20;
    const uint8 halfAtempts = (uint8)(attempts * 0.5f);
    float angleIncrement = (float)((M_PI) / halfAtempts);

    const float sizeFactor = bot->GetCombatReach() + closestCreature->GetCombatReach();
    const float distance = (range + sizeFactor);

    for (uint8 i = 0; i < halfAtempts; i++)
    {
        WorldPosition* validPoint = nullptr;

        // Calculate a point to the left and right
        WorldPosition pointLeft = targetPosition + WorldPosition(0, distance * cos(angleLeft), distance * sin(angleLeft), 1.0f);
        pointLeft.setZ(pointLeft.getHeight());
        WorldPosition pointRight = targetPosition + WorldPosition(0, distance * cos(angleRight), distance * sin(angleRight), 1.0f);
        pointRight.setZ(pointRight.getHeight());

        if (IsValidPoint(pointLeft, creatures, hazards))
        {
            validPoint = &pointLeft;
        }
        else if (IsValidPoint(pointRight, creatures, hazards))
        {
            validPoint = &pointRight;
        }

        if (validPoint)
        {
            if (ai->HasStrategy("debug move", BotState::BOT_STATE_COMBAT))
            {
                bot->SummonCreature(15631, validPoint->getX(), validPoint->getY(), validPoint->getZ(), 0.0f, TEMPSPAWN_TIMED_DESPAWN, 5000.0f);
            }

                if (MoveTo(bot->GetMapId(), validPoint->getX(), validPoint->getY(), validPoint->getZ(), false, IsReaction(), false, true))
                {
                    s_escape[bot->GetGUIDLow()] = {*validPoint, closestCreature->GetGUIDLow()};
                    if (!IsReaction())
                    {
                        WaitForReach(validPoint->distance(botPosition));
                    }

                    return true;
                }
        }

        if (ai->HasStrategy("debug move", BotState::BOT_STATE_COMBAT))
        {
            bot->SummonCreature(1, pointLeft.getX(), pointLeft.getY(), pointLeft.getZ(), 0.0f, TEMPSPAWN_TIMED_DESPAWN, 5000.0f);
            bot->SummonCreature(1, pointRight.getX(), pointRight.getY(), pointRight.getZ(), 0.0f, TEMPSPAWN_TIMED_DESPAWN, 5000.0f);
        }

        angleLeft += angleIncrement;
        angleRight -= angleIncrement;
    }

    return false;
}

bool MoveAwayFromCreature::Execute(Event& event)
{
    return CreatureSearchHelperFunction(event, creatureID);
}

bool MoveAwayFromCreature::isPossible()
{
    if (MovementAction::isPossible())
    {
        return ai->CanMove();
    }

    return false;
}

bool MoveAwayFromCreature::IsValidPoint(const WorldPosition& point, const std::list<Creature*>& creatures, const std::list<HazardPosition>& hazards)
{
    // Check if the point is not near other game objects
    if (!HasCreaturesNearby(point, creatures) && !IsHazardNearby(point, hazards))
    {
        if (bot->IsWithinLOS(point.getX(), point.getY(), point.getZ() + bot->GetCollisionHeight()))
        {
            const WorldPosition botPosition(bot);
            return botPosition.canPathTo(point, bot);
        }
    }

    return false;
}

bool MoveAwayFromCreature::HasCreaturesNearby(const WorldPosition& point, const std::list<Creature*>& creatures) const
{
    for (const Creature* creature : creatures)
    {
        const float distance = creature->GetDistance(point.getX(), point.getY(), point.getZ());
        if (distance <= range)
        {
            return true;
        }
    }

    return false;
}

bool MoveAwayFromCreature::IsHazardNearby(const WorldPosition& point, const std::list<HazardPosition>& hazards) const
{
    for (const HazardPosition& hazard : hazards)
    {
        if (hazard.first.getMapId() != point.getMapId()) continue;
        // [统一危险模型 2026-11-20] 单点判定统一走 HazardBlocks（含角色豁免）。
        if (hazard::HazardBlocks(bot, hazard.info, point.getX(), point.getY(), point.getZ()))
        {
            return true;
        }
    }

    return false;
}

bool MoveAwayFromSpecificCreatures::Execute(Event& event)
{
    std::set<uint32>&creatureIDList = AI_VALUE(std::set<uint32>&, "avoid creature list");
    for (const uint32 creatureToCheck : creatureIDList)
    {
        bool result = CreatureSearchHelperFunction(event, creatureToCheck);
        if (result)
            return result;
    }
    return false;
}
