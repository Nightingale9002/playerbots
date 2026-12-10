
#include "playerbot.h"
#include "FleeManager.h"
#include "playerbot/FleeTargetPolicy.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "Groups/Group.h"
#include "strategy/values/MoveStyleValue.h"
#include "playerbot/ServerFacade.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/PullbackSafety.h"

using namespace ai;

bool FleeManager::CalculatePursuitPath(PlayerbotAI* ai, Unit* source, std::vector<G3D::Vector3>& path)
{
    path.clear();
    if (!ai || !source)
        return false;
    Player* bot = ai->GetBot();
    // [2026-12-10 崩溃定位] 云端 20:00:12 segfault 在 CalculatePursuitPath：
    //   meleeescape::Tick 传进来的 pursuer/bot 可能是"已离开地图/已被移除"的对象
    //   （GUID 缓存命中但实体已销毁），后续 SlotHasLosTo/MoveAllowed/GetDistance 直接解引用空图或悬垂指针。
    //   这里只做"对象仍可用"的前置校验，不改任何选点语义。
    if (!bot || !bot->IsInWorld() || !bot->GetMap() || !bot->IsAlive())
        return false;
    if (!source->IsInWorld() || !source->IsInMap(bot))
        return false;
    if (!fleerules::Pursuing(bot, source) || fleerules::Ignored(bot, source)) return false;
    auto const bounds = fleerules::Bounds(ai, source);
    // [2026-12-10 站长口径] 落点必须保留"看得见目标"的视线（治疗 = 要治疗的人），
    //   否则躲到柱子后会被视线恢复链路拉回去，两边每 tick 互相推翻。
    Unit* const viewed = fleerules::ViewedTarget(ai);
    float const bx = bot->GetPositionX(), by = bot->GetPositionY(), bz = bot->GetPositionZ();
    float const start = bounds.Distance(bx, by, bz);
    if (bounds.tank && start <= bounds.radius) return false;
    float const angle = bounds.tank ? std::atan2(bounds.y-by, bounds.x-bx)
        : std::atan2(by-source->GetPositionY(), bx-source->GetPositionX());
    float const sourceDistance = bot->GetDistance(source);
    for (float step : {4.0f, 2.0f, 1.0f})
        for (int direction = 0; direction < 12; ++direction)
        {
            int const offset = direction % 2 ? (direction+1)/2 : -direction/2;
            float const heading = angle + float(offset)*float(M_PI)/6.0f;
            float const x = bx+step*std::cos(heading), y = by+step*std::sin(heading);
            float z;
            if (!partypos::TerrainOK(bot->GetMap(), bz, x, y, z)) continue;
            float const distance = bounds.Distance(x, y, z);
            if (bounds.tank ? distance >= start-0.5f : distance > bounds.radius) continue;
            if (bounds.tank && !partypos::SlotHasLosTo(bounds.tank, bot->GetMap(), x, y, z)) continue;
            if (!bounds.tank && source->GetDistance(x, y, z) < sourceDistance+1.0f) continue;
            std::vector<pullback::Point> checked;
            if (!pullback::MoveAllowed(bot, x, y, z, &checked) || checked.size() < 2) continue;
            // Admit the actual destination; native navigation owns intermediate points.
            auto const& end = checked.back();
            if (viewed && !fleerules::KeepsView(bot, viewed, end.x, end.y, end.z)) continue;
            bool bounded = bounds.Distance(end.x, end.y, end.z) <= std::max(start, bounds.radius)+0.001f;
            if (!bounds.tank)
                for (Unit* enemy : bot->getAttackers())
                {
                    if (!fleerules::Pursuing(bot, enemy) || fleerules::Ignored(bot, enemy)) continue;
                    if (std::hypot(end.x-enemy->GetPositionX(),end.y-enemy->GetPositionY())+0.001f
                        < std::hypot(bx-enemy->GetPositionX(),by-enemy->GetPositionY())) bounded=false;
                }
            if (!bounded) continue;
            for (auto const& point : checked) path.emplace_back(point.x, point.y, point.z);
            return true;
        }
    return false;
}

void FleeManager::calculateDistanceToCreatures(FleePoint *point)
{
    point->minDistance = -1.0f;
    point->sumDistance = 0.0f;
    std::list<ObjectGuid> units = *bot->GetPlayerbotAI()->GetAiObjectContext()->GetValue<std::list<ObjectGuid> >("possible targets no los");
	for (std::list<ObjectGuid>::iterator i = units.begin(); i != units.end(); ++i)
    {
		Unit* unit = bot->GetPlayerbotAI()->GetUnit(*i);
        if (!unit || (respectFleeRules && fleerules::Ignored(bot, unit)))
		    continue;

        // do not count non-LOS mobs
        if (!unit->IsWithinLOS(point->x, point->y, point->z + unit->GetCollisionHeight(), true))
            continue;

		float d = sServerFacade.GetDistance2d(unit, point->x, point->y);
        point->sumDistance += d;
        if (point->minDistance < 0 || point->minDistance > d) point->minDistance = d;
	}
}

bool intersectsOri(float angle, std::list<float>& angles, float angleIncrement)
{
    for (std::list<float>::iterator i = angles.begin(); i != angles.end(); ++i)
    {
        float ori = *i;
        if (abs(angle - ori) < angleIncrement) return true;
    }

    return false;
}

void FleeManager::calculatePossibleDestinations(std::list<FleePoint*> &points)
{
    PlayerbotAI* ai = bot->GetPlayerbotAI();
    Unit *target = ai->GetUnit(ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Get());

    float botPosX = startPosition.getX();
    float botPosY = startPosition.getY();
    float botPosZ = startPosition.getZ();
    
    FleePoint start(bot->GetPlayerbotAI(), botPosX, botPosY, botPosZ);
    calculateDistanceToCreatures(&start);

    std::list<float> enemyOri;
    std::list<ObjectGuid> units = *bot->GetPlayerbotAI()->GetAiObjectContext()->GetValue<std::list<ObjectGuid> >("possible targets no los");
    for (std::list<ObjectGuid>::iterator i = units.begin(); i != units.end(); ++i)
    {
        Unit* unit = bot->GetPlayerbotAI()->GetUnit(*i);
        if (!unit || (respectFleeRules && fleerules::Ignored(bot, unit)))
            continue;

        float ori = bot->GetAngle(unit);
        enemyOri.push_back(ori);
    }

    float distIncrement = std::max(sPlayerbotAIConfig.followDistance, (maxAllowedDistance - sPlayerbotAIConfig.tooCloseDistance) / 10.0f);
    for (float dist = maxAllowedDistance; dist >= sPlayerbotAIConfig.tooCloseDistance; dist -= distIncrement)
    {
        float angleIncrement = std::max(M_PI / 20, M_PI / 4 / (1.0 + dist - sPlayerbotAIConfig.tooCloseDistance));
        for (float add = 0.0f; add < M_PI / 4 + angleIncrement; add += angleIncrement)
        {
            for (float angle = add; angle < add + 2 * M_PI_F + angleIncrement; angle += M_PI_F / 4)
            {
                if (intersectsOri(angle, enemyOri, angleIncrement)) continue;

                float x = botPosX + cos(angle) * maxAllowedDistance, y = botPosY + sin(angle) * maxAllowedDistance, z = botPosZ + CONTACT_DISTANCE;
                if (MoveStyleValue::CheckForEdges(bot->GetPlayerbotAI()) && isTooCloseToEdge(x, y, z, angle)) continue;

                if (forceMaxDistance && sServerFacade.IsDistanceLessThan(sServerFacade.GetDistance2d(bot, x, y), maxAllowedDistance - sPlayerbotAIConfig.tooCloseDistance))
                    continue;

                bot->UpdateAllowedPositionZ(x, y, z);

                const TerrainInfo* terrain = startPosition.getTerrain();
                if (terrain && terrain->IsInWater(x, y, z))
                    continue;

                if (/*!bot->IsWithinLOS(x, y, z + bot->GetCollisionHeight(), true) || */(target && !target->IsWithinLOS(x, y, z + bot->GetCollisionHeight(), true)))
                    continue;

                FleePoint *point = new FleePoint(bot->GetPlayerbotAI(), x, y, z);
                calculateDistanceToCreatures(point);

                if (sServerFacade.IsDistanceGreaterOrEqualThan(point->minDistance - start.minDistance, sPlayerbotAIConfig.followDistance))
                    points.push_back(point);
                else
                    delete point;
            }
        }
	}
}

bool FleeManager::isTooCloseToEdge(float x, float y, float z, float angle)
{
    Map* map = bot->GetMap();
    const TerrainInfo* terrain = map->GetTerrain();
    for (double a = angle; a <= angle + 2*M_PI; a += M_PI / 4)
    {
        float dist = sPlayerbotAIConfig.followDistance;
        float tx = x + cos(a) * dist;
        float ty = y + sin(a) * dist;
        float tz = z;
        bot->UpdateAllowedPositionZ(tx, ty, tz);

        if (terrain && terrain->IsInWater(tx, ty, tz))
            return true;

        if (!bot->IsWithinLOS(tx, ty, tz))
            return true;
    }

    return false;
}

void FleeManager::cleanup(std::list<FleePoint*> &points)
{
	for (std::list<FleePoint*>::iterator i = points.begin(); i != points.end(); i++)
    {
		FleePoint* point = *i;
		delete point;
	}
	points.clear();
}

bool FleeManager::isBetterThan(FleePoint* point, FleePoint* other)
{
    return point->sumDistance - other->sumDistance > 0;
}

FleePoint* FleeManager::selectOptimalDestination(std::list<FleePoint*> &points)
{
	FleePoint* best = NULL;
	for (std::list<FleePoint*>::iterator i = points.begin(); i != points.end(); i++)
    {
		FleePoint* point = *i;
        if (!best || isBetterThan(point, best))
            best = point;
	}

	return best;
}

bool FleeManager::CalculateDestination(float* rx, float* ry, float* rz)
{
    std::list<FleePoint*> points;
	calculatePossibleDestinations(points);

    FleePoint* point = selectOptimalDestination(points);
    if (!point)
    {
        cleanup(points);
        return false;
    }

	*rx = point->x;
	*ry = point->y;
	*rz = point->z;

    cleanup(points);
	return true;
}

bool FleeManager::isUseful()
{
    // It the bot is a victim of an aoe attack it should move no matter the target attack distance
    bool const inAoe = bot->GetPlayerbotAI()->GetAiObjectContext()->GetValue<bool>("has area debuff", "self target")->Get();
    if (!inAoe)
    {
        std::list<ObjectGuid> units = *bot->GetPlayerbotAI()->GetAiObjectContext()->GetValue<std::list<ObjectGuid> >("possible targets no los");
        for (std::list<ObjectGuid>::iterator i = units.begin(); i != units.end(); ++i)
        {
            Unit* unit = bot->GetPlayerbotAI()->GetUnit(*i);
            if (unit && (!respectFleeRules || !fleerules::Ignored(bot, unit)))
            {
                float const distanceSquared = startPosition.sqDistance(WorldPosition(unit));
                float attackDistanceSquared = unit->GetAttackDistance(bot);
                attackDistanceSquared *= attackDistanceSquared;
                if (distanceSquared < attackDistanceSquared)
                {
                    return true;
                }

                //float d = sServerFacade.GetDistance2d(unit, bot);
                //if (sServerFacade.IsDistanceLessThan(d, sPlayerbotAIConfig.aggroDistance)) return true;
            }
        }

        return false;
    }

    return true;
}
