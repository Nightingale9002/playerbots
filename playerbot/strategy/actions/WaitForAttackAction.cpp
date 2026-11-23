
#include "playerbot/playerbot.h"
#include "WaitForAttackAction.h"
#include "playerbot/strategy/generic/CombatStrategy.h"
#include "playerbot/strategy/values/PositionValue.h"

using namespace ai;

// [2026-11-23 站长口径] 仇恨门命中后的"**原地待命**"原语。
//   病根：这里每 tick 都重新 `GetBestPoint()`，而它用 `urand/frand` 取角度与距离
//   ⇒ 同一个"等坦克仇恨"的场景里，bot 每 tick 换一个安全点，配合
//   `MoveTowardTankAction`（跑向坦克 4 码）就成了"被仇恨门卡住后乱跑"。
//   现在记住上一次选中的点：5 秒内、同一张图、并且已经站在它 2 码内 ⇒ 直接站住。
//   按 bot guid 存，thread_local（地图线程各算各的）。
namespace
{
    struct HoldPoint
    {
        WorldPosition point;
        uint32 at = 0;
        uint32 map = 0;
    };
    thread_local std::map<uint32, HoldPoint> s_holdPoints;
}

bool WaitForAttackKeepSafeDistanceAction::Execute(Event& event)
{  
    if (ai->IsFollowingPlayerPull())
        return false;
    Unit* primaryTarget = ai->GetUnit(AI_VALUE(ObjectGuid, "current target"));
    Unit* target = primaryTarget;
    if (target)
    {
        WorldPosition basePos = WorldPosition(target);
        if (target->GetTarget())
        {
            target = target->GetTarget();
            basePos = WorldPosition(target);
            if (target->IsPlayer())
            {
                // If target's target is a bot, see if we can get the pull back pos
                // else we should just base it off of the player pos
                Player* player = (Player*)target;

                if (PlayerbotAI* pullerAI = player->GetPlayerbotAI())
                {
                    if (pullerAI->HasStrategy("pull back", BotState::BOT_STATE_COMBAT))
                    {
                        PositionMap& posMap = PAI_VALUE(PositionMap&, "position");
                        PositionEntry pullPosition = posMap["pull"];
                        if (pullPosition.valueSet)
                            basePos = pullPosition.Get();
                    }
                }
            }
        }

        if (target->IsAlive())
        {
            const float safeDistance = WaitForAttackStrategy::GetSafeDistance();
            const float safeDistanceThreshold = WaitForAttackStrategy::GetSafeDistanceThreshold();

            // only reposition if it makes sense, ie. we are actually too close to danger
            if (WorldPosition(bot).fDist(basePos) <= safeDistance)
            {
                // [2026-11-23] 已经站在上次选好的待命点上 ⇒ 站住，别再随机换点。
                uint32 const nowMs = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
                {
                    auto const it = s_holdPoints.find(bot->GetGUIDLow());
                    if (it != s_holdPoints.end() && it->second.at && it->second.map == bot->GetMapId()
                        && WorldTimer::getMSTimeDiff(it->second.at, nowMs) < 5000
                        && WorldPosition(bot).fDist(it->second.point) <= 2.0f)
                        return true;
                }

                // [safe-move 2026-10-18 站长口径] 附近敌对单位只扫一次（1 秒缓存），候选点用它做纯内存检查
                const std::vector<CombatHostileUnit> hostiles = GetNearbyCombatHostiles(ai);

                // Find the best point around the target.
                const WorldPosition bestPoint = GetBestPoint(basePos, (safeDistance - safeDistanceThreshold), safeDistance, hostiles, primaryTarget);
                if (bestPoint)
                {
                    // [2026-11-23] 记住这个点，之后 5 秒内就站这儿。
                    s_holdPoints[bot->GetGUIDLow()] = HoldPoint{bestPoint, nowMs, bot->GetMapId()};
                    // Move to the best point
                    bool success = MoveTo(bestPoint.getMapId(), bestPoint.getX(), bestPoint.getY(), bestPoint.getZ(), false, false, false, true);
                    if (success)
                        WaitForReach(WorldPosition(bot).fDist(bestPoint));
                    return success;
                }
            }
            else
            {
                // 距离已经合适 ⇒ 清掉待命点，下次需要躲避时重新选。
                s_holdPoints.erase(bot->GetGUIDLow());
            }

        }
    }

    return false;
}

const ai::WorldPosition WaitForAttackKeepSafeDistanceAction::GetBestPoint(const WorldPosition& pos, float minDistance, float maxDistance,
    const std::vector<CombatHostileUnit>& hostiles, Unit* ignoreUnit) const
{
    const WorldPosition botPosition(bot);
    const WorldPosition targetPosition = pos;
    const int8 startDir = urand(0, 1) * 2 - 1;
    const float radiansIncrement = (5.0f / 180.0f) * (M_PI_F);
    const float startAngle = targetPosition.getAngleTo(botPosition) + urand(0.f,radiansIncrement) * startDir;
    const float distance = frand(minDistance, maxDistance);
    const std::list<ObjectGuid> enemies = AI_VALUE(std::list<ObjectGuid>, "possible targets no los");

    if (ai->HasStrategy("debug move", BotState::BOT_STATE_COMBAT))
    {
        for (uint32 dist = 0; dist < distance; dist++)
        {
            WorldPosition point = targetPosition + WorldPosition(0, dist * cos(startAngle), dist * sin(startAngle), 1.0f);
            Creature* wpCreature = bot->SummonCreature(1, point.getX(), point.getY(), point.getZ(), 0.0f, TEMPSPAWN_TIMED_DESPAWN, 1000.0f + dist * 100.0f);
        }
    }

    std::list<WorldPosition> points;

    for (float tryAngle = 0.0f; tryAngle < M_PI_F; tryAngle += radiansIncrement)
    {
        for (int8 tryDir = -1; tryAngle && tryDir < 1; tryDir += 2)
        {
            float pointAngle = startAngle;
            pointAngle += tryAngle * startDir * tryDir;

            WorldPosition point = targetPosition + WorldPosition(0, distance * cos(pointAngle), distance * sin(pointAngle), 1.0f);

            point.setZ(point.getHeight());

            if (ai->HasStrategy("debug move", BotState::BOT_STATE_COMBAT))
            {
                Creature* wpCreature = bot->SummonCreature(1, point.getX(), point.getY(), point.getZ(), 0.0f, TEMPSPAWN_TIMED_DESPAWN, 5000.0f + tryAngle * 1000.0f);
            }

            // Check if the target is visible from the point
            if (!pos.IsInLineOfSight(WorldPosition(point.getMapId(), point.getX(), point.getY(), point.getZ() + bot->GetCollisionHeight())))
                continue;

            // Check if the point is not surrounded by other enemies
            // [safe-move 2026-10-18 站长口径] 统一安全检查：对"附近所有敌对单位"成立，而不再只看
            //   "possible targets no los"（那是按 free move center 的 attack 范围过滤过的列表，
            //   恰恰会漏掉远处/旁边的怪堆 ⇒ 远程 DPS 跑过去把它们引来了）。
            if (sPlayerbotAIConfig.combatMoveSafetyEnabled)
            {
                if (!IsCombatMovePointSafe(ai, hostiles, point, sPlayerbotAIConfig.combatMoveSafetyMargin, ignoreUnit))
                    continue;
            }
            else if (IsEnemyClose(point, enemies))
                continue;

            // Check if the bot can move to this point.
            if (!botPosition.canPathTo(point,bot))
                continue;

            if (ai->HasStrategy("debug move", BotState::BOT_STATE_COMBAT))
            {
                Creature* wpCreature = bot->SummonCreature(15631, point.getX(), point.getY(), point.getZ(), 0.0f, TEMPSPAWN_TIMED_DESPAWN, 5000.0f + tryAngle * 1000.0f);
            }

            points.push_back(point);
        }
    }

    // Use a minimal move from where we are to a safe spot. If no points were found just use original pos.
    WorldPosition minimumMove = botPosition;
    if (!points.empty())
    {
        auto it = std::min_element(points.begin(), points.end(),
            [botPosition](const WorldPosition& i, const WorldPosition& j) {
                return botPosition.fDist(i) < botPosition.fDist(j);
            });

        if (it != points.end())
            return *it;
    }
    return minimumMove;
}

bool WaitForAttackKeepSafeDistanceAction::IsEnemyClose(const WorldPosition& point, const std::list<ObjectGuid>& enemies) const
{
    for (const ObjectGuid& enemyGUID : enemies)
    {
        Unit* enemy = ai->GetUnit(enemyGUID);
        if (enemy)
        {
            // If the enemy is not neutral
            if (enemy->CanAttackOnSight(bot))
            {
                const float enemyAttackRange = enemy->GetAttackDistance(bot) + ATTACK_DISTANCE;
                const float distanceToPoint = WorldPosition(enemy).sqDistance(point);
                if (distanceToPoint <= (enemyAttackRange * enemyAttackRange))
                {
                    return true;
                }
            }
        }
    }

    return false;
}

bool WaitForAttackKeepSafeDistanceAction::isUseful()
{
    return !ai->HasStrategy("stay", ai->GetState()) && (!ai->HasStrategy("guard", ai->GetState()) ||  WaitForAttackStrategy::GetSafeDistance() <= ai->GetRange("guard")) && ai->GetRange("flee") > 5.0f;
}

// [threat-ot 2026-10-19] DPS OT 的正确反应：靠近坦克，让坦克接手仇恨；不是一直向后逃。
bool MoveTowardTankAction::Execute(Event& event)
{
    Group* group = bot->GetGroup();
    if (!group)
        return false;

    Player* tank = nullptr;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->getSource();
        if (!member || member == bot || !member->IsInWorld() || !member->IsAlive())
            continue;
        if (PlayerbotAI::IsTank(member))
        {
            tank = member;
            break;
        }
    }
    if (!tank)
        return false;

    // 已经靠近坦克：交给正常攻击/走位
    if (bot->GetDistance(tank) <= 6.0f)
        return false;

    // 跑向坦克 4 码（近战位）；移动本身会脱离当前目标，防止继续拉高仇恨
    return MoveNear(tank, 4.0f);
}
