
#include "playerbot/playerbot.h"
#include "playerbot/strategy/values/PositionValue.h"
#include "playerbot/strategy/values/FreeMoveValues.h"
#include "PositionAction.h"
#include "PullActions.h"
#include "playerbot/strategy/generic/PullStrategy.h"
#include "playerbot/DungeonRoute.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/strategy/TankSplit.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "Movement/MoveSpline.h"
#include <cmath>
#include <cstdlib>

using namespace ai;

void TellPosition(PlayerbotAI* ai, Player* requester, std::string name, ai::PositionEntry pos)
{
    std::ostringstream out; out << "Position " << name;
    if (pos.isSet())
    {
        float x = pos.x, y = pos.y;
        Map2ZoneCoordinates(x, y, ai->GetBot()->GetZoneId());
        out << " is set to " << x << "," << y;
    }
    else
        out << " is not set";
    ai->TellPlayer(requester, out);
}

bool PositionAction::Execute(Event& event)
{
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
    std::string param = event.getParam();
	if (param.empty())
		return false;

    if (!requester)
        return false;

    if (param == "pullback" || param.compare(0, 9, "pullback ") == 0)
    {
        if (!PlayerbotAI::IsTank(bot) || !bot->IsAlive() || !bot->IsInWorld()
            || bot->IsBeingTeleported() || !requester->IsAlive() || !requester->IsInWorld()
            || !bot->GetGroup() || !requester->IsInMap(bot)
            || requester->GetGroup() != bot->GetGroup()
            || (requester != GetMaster() && bot->GetGroup()->GetLeaderGuid() != requester->GetObjectGuid()))
        {
            ai->TellPlayer(requester, "拉回需要同队、同副本内存活的坦克，并由主人或队长下令。");
            return false;
        }
        auto& st = dungeonroute::StateOf(bot);
        std::istringstream input(param);
        std::string command, action, radiusText, extra;
        input >> command >> action;
        bool const immediate = action.empty();
        if (action == "cancel" || action == "reset" || action == "set")
        {
            if (PullStrategy* pull = PullStrategy::Get(ai))
                if (pull->IsPlayerPullback())
                {
                    PullEndAction end(ai);
                    end.Execute(event);
                }
        }
        if (action == "cancel" || action == "reset")
        {
            st.manualPullbackUntil = 0;
            st.manualPullbackSet = false;
            st.manualPullbackHeld.clear();
            bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::ManualPullback);
            ai->TellPlayer(requester, "已取消拉回并清除拉回位置。");
            return true;
        }
        if (action == "set" || immediate)
        {
            float radius = 4.0f;
            if (input >> radiusText)
            {
                char* end = nullptr;
                radius = std::strtof(radiusText.c_str(), &end);
                if (!end || *end || !std::isfinite(radius) || radius < 2.0f || radius > 10.0f || (input >> extra))
                {
                    ai->TellPlayer(requester, "用法：position pullback set [半径]，半径为 2 至 10 码。");
                    return false;
                }
            }
            if (requester->GetDistance(bot) > 60.0f)
            {
                ai->TellPlayer(requester, "请在坦克 60 码内设置拉回位置。");
                return false;
            }
            st.manualPullbackHeld.clear();
            bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::ManualPullback);
            st.manualPullbackSet = true;
            st.manualPullbackUntil = 0;
            st.manualPullbackMap = bot->GetMapId();
            st.manualPullbackInstance = bot->GetInstanceId();
            st.manualPullbackOwner = requester->GetObjectGuid();
            st.manualPullbackX = requester->GetPositionX();
            st.manualPullbackY = requester->GetPositionY();
            st.manualPullbackZ = requester->GetPositionZ();
            st.manualPullbackRadius = radius;
            if (!immediate)
            {
                ai->TellPlayer(requester, "已将你当前位置保存为拉回区域；进入战斗后使用 position pullback go。");
                return true;
            }
            if (!bot->IsInCombat())
            {
                Event pullEvent("pull", "", requester);
                bool const accepted = ai->DoSpecificAction("pull my target", pullEvent, true);
                PullStrategy* pull = PullStrategy::Get(ai);
                if (!accepted || !pull || !pull->HasPendingManualPull()
                    || pull->GetOpeningMode() != PullStrategy::OpeningMode::Ranged)
                    return false;
                pull->RequestPlayerPullback();
                ai->TellPlayer(requester, "[pullback] 已安排拉怪，起手后回到你当前位置，等怪进入近战范围接怪。");
                return true;
            }
        }
        if ((immediate || action == "go") && !(input >> extra) && st.manualPullbackSet
            && st.manualPullbackMap == bot->GetMapId() && st.manualPullbackInstance == bot->GetInstanceId()
            && bot->IsInCombat() && bot->GetDistance(st.manualPullbackX, st.manualPullbackY, st.manualPullbackZ) <= 60.0f)
        {
            PullEndAction end(ai);
            end.Execute(event);
            st.manualPullbackHeld.clear();
            bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::ManualPullback);
            st.manualPullbackOwner = requester->GetObjectGuid();
            st.manualPullbackUntil = WorldTimer::getMSTime() + 30000;
            st.manualPullbackMoveAt = 0;
            for (Unit* enemy : bot->getAttackers())
                if (enemy && enemy->IsAlive() && enemy->IsInWorld() && enemy->IsInMap(bot)
                    && enemy->GetVictim() == bot)
                    st.manualPullbackHeld.push_back(enemy->GetObjectGuid());
            ai->TellPlayer(requester, "已接收战斗拉回：仇恨稳定后侧移带怪到指定区域，优先救人和躲避危险。");
            sLog.outError("[PLAYER-PULLBACK] bot=%u map=%u inst=%u phase=start center=(%.2f,%.2f,%.2f) radius=%.1f",
                bot->GetGUIDLow(), bot->GetMapId(), bot->GetInstanceId(), st.manualPullbackX,
                st.manualPullbackY, st.manualPullbackZ, st.manualPullbackRadius);
            return true;
        }
        ai->TellPlayer(requester, "用法：position pullback set [半径] 设置位置，战斗中用 position pullback go 拉回，或 cancel 取消。");
        return false;
    }

    ai::PositionMap& posMap = context->GetValue<ai::PositionMap&>("position")->Get();
    if (param == "?")
    {
        for (ai::PositionMap::iterator i = posMap.begin(); i != posMap.end(); ++i)
        {
            if (i->second.isSet())
                TellPosition(ai, requester, i->first, i->second);
        }
        return true;
    }

    std::vector<std::string> params = split(param, ' ');
    if (params.size() != 2)
    {
        ai->TellPlayer(requester,BOT_TEXT("Whisper position <name> ?/set/reset"));
        return false;
    }

    std::string name = params[0];
    std::string action = params[1];
	ai::PositionEntry pos = posMap[name];
	if (action == "?")
	{
	    TellPosition(ai, requester, name, pos);
	    return true;
	}

    std::vector<std::string> coords = split(action, ',');
    if (coords.size() == 3)
    {
        pos.Set(atoi(coords[0].c_str()), atoi(coords[1].c_str()), atoi(coords[2].c_str()), ai->GetBot()->GetMapId());
        posMap[name] = pos;

        std::ostringstream out; out << "Position " << name << " is set";
        ai->TellPlayer(requester, out);
        return true;
    }

	if (action == "set")
	{
        pos.Set(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), ai->GetBot()->GetMapId());
	    posMap[name] = pos;

	    std::ostringstream out; out << "Position " << name << " is set";
	    ai->TellPlayer(requester, out);
	    return true;
	}

	if (action == "reset")
	{
	    pos.Reset();
	    posMap[name] = pos;

	    std::ostringstream out; out << "Position " << name << " is reset";
	    ai->TellPlayer(requester, out);
	    return true;
	}

    return false;
}

bool ai::TickPlayerPullback(PlayerbotAI* ai)
{
    Player* bot = ai ? ai->GetBot() : nullptr;
    if (!bot || !bot->IsInWorld() || bot->IsBeingTeleported()) return false;
    MotionMaster::MovementScope movementOwner(*bot->GetMotionMaster(), MovementOwner::ManualPullback);
    auto& st = dungeonroute::StateOf(bot);
    if (!st.manualPullbackUntil) return false;
    PullStrategy* pull = PullStrategy::Get(ai);
    bool const afterPull = pull && pull->IsPlayerPullback();
    uint32 const now = WorldTimer::getMSTime();
    Player* owner = bot->GetMap()->GetPlayer(st.manualPullbackOwner);
    auto finish = [&](char const* reason, char const* message)
    {
        st.manualPullbackUntil = 0;
        st.manualPullbackHeld.clear();
        bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::ManualPullback);
        if (afterPull)
        {
            PullEndAction end(ai);
            Event event("player pullback complete");
            end.Execute(event);
        }
        sLog.outError("[PLAYER-PULLBACK] bot=%u map=%u inst=%u phase=%s",
            bot->GetGUIDLow(), bot->GetMapId(), bot->GetInstanceId(), reason);
        if (owner) ai->TellPlayer(owner, std::string("[pullback] ") + message);
    };
    if (!st.manualPullbackSet || !PlayerbotAI::IsTank(bot) || !bot->IsAlive() || (!afterPull && !bot->IsInCombat())
        || (afterPull && (!pull->GetTarget() || !pull->GetTarget()->IsAlive()
            || !pull->GetTarget()->IsInWorld() || !pull->GetTarget()->IsInMap(bot)
            || pull->GetTarget()->GetCombatManager().IsInEvadeMode()))
        || bot->IsBeingTeleported() || bot->GetMapId() != st.manualPullbackMap
        || bot->GetInstanceId() != st.manualPullbackInstance || !owner || !owner->IsInMap(bot)
        || !bot->GetGroup() || owner->GetGroup() != bot->GetGroup()
        || (owner != ai->GetMaster() && bot->GetGroup()->GetLeaderGuid() != owner->GetObjectGuid())
        || int32(now - st.manualPullbackUntil) >= 0)
    {
        finish("ended", "拉回已结束：状态已变化或指令已超时。");
        return false;
    }
    // CastSpell can accept a cast before its projectile is emitted. Auto-repeat
    // registration also precedes the first shot's windup; wait for engagement
    // before return movement cancels that slot.
    if (afterPull && (bot->IsNonMeleeSpellCasted(false, false, true)
        || (bot->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL) && !bot->IsInCombat()))) return true;
    if (!bot->GetMotionMaster()->CanChangeMovement()) return false;
    for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
    {
        Player* mate = ref->getSource();
        if (!mate || mate == bot || !mate->IsAlive() || !mate->IsInMap(bot) || PlayerbotAI::IsTank(mate)) continue;
        for (Unit* enemy : mate->getAttackers())
            if (enemy && enemy->IsAlive() && enemy->GetVictim() == mate
                && (mate->GetHealthPercent() <= 40.0f
                    || (enemy->hasUnitState(UNIT_STAT_MELEE_ATTACKING) && enemy->CanReachWithMeleeAttack(mate))))
            {
                finish("rescue", "已中止拉回，优先接怪救援队友。");
                return false;
            }
    }
    if (afterPull)
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* mate = ref->getSource();
            if (!mate || !mate->IsAlive() || !mate->IsInMap(bot)) continue;
            for (Unit* enemy : mate->getAttackers())
                if (enemy && enemy->IsAlive() && enemy->IsInWorld() && enemy->IsInMap(bot)
                    && enemy->GetVictim() == mate && bot->CanReachWithMeleeAttack(enemy)
                    && bot->IsWithinLOSInMap(enemy, true))
                {
                    finish("arrived", "目标已进入近战范围，开始接怪。");
                    MotionMaster::MovementScope pickup(*bot->GetMotionMaster(), MovementOwner::Combat);
                    return ExecuteTankCombatPickup(ai, enemy, owner);
                }
        }
    if (!afterPull)
    {
        // Keep the accepted pack across stops, OT and movement preemption.
        for (Unit* enemy : bot->getAttackers())
            if (enemy && enemy->IsAlive() && enemy->IsInWorld() && enemy->IsInMap(bot)
                && enemy->GetVictim() == bot
                && std::find(st.manualPullbackHeld.begin(), st.manualPullbackHeld.end(), enemy->GetObjectGuid())
                    == st.manualPullbackHeld.end())
                st.manualPullbackHeld.push_back(enemy->GetObjectGuid());
        bool const secured = std::all_of(st.manualPullbackHeld.begin(), st.manualPullbackHeld.end(),
            [&](ObjectGuid guid)
            {
                Unit* enemy = ai->GetUnit(guid);
                return !enemy || !enemy->IsAlive() || !enemy->IsInWorld() || !enemy->IsInMap(bot)
                    || tanksplit::HasSecuredMob(*enemy, *bot, tanksplit::ThreatLead(*enemy, *bot));
            });
        if (!secured) bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::ManualPullback);
        bot->GetMotionMaster()->ReserveBotMovement(MovementOwner::ManualPullback);
        // Only movement belongs to this command; the tank FSM must keep casting.
        if (!secured) return false;
    }
    float const distance = bot->GetDistance(st.manualPullbackX, st.manualPullbackY, st.manualPullbackZ);
    if (distance <= st.manualPullbackRadius)
    {
        if (!afterPull)
        {
            bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::ManualPullback);
            bot->GetMotionMaster()->ReserveBotMovement(MovementOwner::ManualPullback);
            bool const gathered = std::all_of(st.manualPullbackHeld.begin(), st.manualPullbackHeld.end(),
                [&](ObjectGuid guid)
                {
                    Unit* enemy = ai->GetUnit(guid);
                    return !enemy || !enemy->IsAlive() || !enemy->IsInWorld() || !enemy->IsInMap(bot)
                        || !PossibleAttackTargetsValue::IsMeleeAttacker(enemy)
                        || (bot->CanReachWithMeleeAttack(enemy) && bot->IsWithinLOSInMap(enemy, true));
                });
            if (gathered) finish("arrived", "已带怪到指定拉回区域。");
            return false;
        }
        if (bot->IsMoving()) bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::ManualPullback);
        for (Unit* enemy : bot->getAttackers())
        {
            if (enemy && enemy->IsAlive() && enemy->GetVictim() == bot
                && bot->CanReachWithMeleeAttack(enemy) && bot->IsWithinLOSInMap(enemy, true))
            {
                finish("arrived", "已到达拉回区域并接住目标。");
                return false;
            }
        }
        return true; // Stay inside the chosen area while the pulled target approaches.
    }
    if (distance > 60.0f) { finish("out-of-range", "拉回已结束：指定位置超出 60 码。"); return false; }
    if (!afterPull && (!ai->CanMove() || bot->IsNonMeleeSpellCasted(false, false, true))) return false;
    if (bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::ManualPullback)
        && !bot->movespline->Finalized())
        return afterPull;
    if (st.manualPullbackMoveAt && WorldTimer::getMSTimeDiff(st.manualPullbackMoveAt, now) < 500)
        return afterPull;
    st.manualPullbackMoveAt = now ? now : 1;
    if (afterPull)
    {
        std::vector<ai::pullback::Point> route;
        if (pull->GetPlayerPullbackReturnPath(route))
        {
            bot->InterruptNonMeleeSpells(false);
            return ai::pullback::MoveFacingEnemy(bot, route, pull->GetTarget());
        }
    }
    // The command chooses an area: one blocked point on its near edge must not
    // reject every other endpoint. Bound the search to ten points inside it.
    float const dx = bot->GetPositionX() - st.manualPullbackX;
    float const dy = bot->GetPositionY() - st.manualPullbackY;
    float const dz = bot->GetPositionZ() - st.manualPullbackZ;
    float const length = std::sqrt(dx*dx + dy*dy + dz*dz);
    float const radius = st.manualPullbackRadius - 0.5f;
    std::vector<ai::pullback::Point> candidates;
    candidates.push_back({st.manualPullbackX + dx * radius / length,
        st.manualPullbackY + dy * radius / length, st.manualPullbackZ + dz * radius / length});
    candidates.push_back({st.manualPullbackX, st.manualPullbackY, st.manualPullbackZ});
    float const bearing = std::atan2(dy, dx);
    for (unsigned i = 0; i < 8; ++i)
    {
        float const angle = bearing + float(i) * M_PI_F / 4.0f;
        candidates.push_back({st.manualPullbackX + radius * std::cos(angle),
            st.manualPullbackY + radius * std::sin(angle), st.manualPullbackZ});
    }
    for (auto const& candidate : candidates)
    {
        PathFinder path(bot);
        if (!path.calculate(candidate.x, candidate.y, candidate.z)
            || (path.getPathType() & (PATHFIND_NOPATH | PATHFIND_INCOMPLETE | PATHFIND_SHORTCUT
                | PATHFIND_NOT_USING_PATH | PATHFIND_SHORT)) || path.getPath().size() < 2) continue;
        auto const& end = path.getPath().back();
        if ((end - G3D::Vector3(candidate.x, candidate.y, candidate.z)).squaredLength() > 1.5f * 1.5f
            || (end - G3D::Vector3(st.manualPullbackX, st.manualPullbackY, st.manualPullbackZ)).squaredLength()
                > st.manualPullbackRadius * st.manualPullbackRadius) continue;
        std::vector<ai::pullback::Point> route;
        for (auto const& point : path.getPath()) route.push_back({point.x, point.y, point.z});
        route.front() = {bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()};
        if (!afterPull)
        {
            if (!ai::pullback::PlayerPullbackPathAllowed(bot, route)) continue;
            ai::pullback::MoveFacingEnemy(bot, route, bot->GetVictim(), true);
            return false;
        }
        // The player explicitly requested this return. Do not reclassify a
        // native reachable path as unsafe; the complete navmesh path is required.
        bot->InterruptNonMeleeSpells(false);
        return ai::pullback::MoveFacingEnemy(bot, route);
    }
    finish("unreachable", "拉回已结束：暂时没有可达且安全的路线。");
    return false;
}

bool MoveToPositionAction::Execute(Event& event)
{
    if (qualifier == "pull" && ai::pullback::Active(bot))
        return ai::pullback::Tick(ai);
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
	ai::PositionEntry pos = context->GetValue<ai::PositionMap&>("position")->Get()[qualifier];
    if (!pos.isSet())
    {
        std::ostringstream out; out << "Position " << qualifier << " is not set";
        ai->TellPlayer(requester, out);
        return false;
    }

    return MoveTo(bot->GetMapId(), pos.x, pos.y, pos.z, idle);
}

bool MoveToPositionAction::isUseful()
{
    ai::PositionEntry pos = context->GetValue<ai::PositionMap&>("position")->Get()[qualifier];
    float distance = AI_VALUE2(float, "distance", std::string("position_") + qualifier);
    return pos.isSet() && distance > ai->GetRange("follow") && ai->CanMove();
}

bool GuardAction::isUseful()
{
    if (ai->IsStateActive(BotState::BOT_STATE_COMBAT))
    {
        Unit* target = ai->GetUnit(AI_VALUE(ObjectGuid, "current target"));

        if (!target)
            return true;

        if (target->GetTarget() == bot) //Try pulling target to guard position
            return true;

        if (!ai->IsRanged(bot)) //Melee bots stay in melee.
            return false;

        WorldPosition formationPosition = AI_VALUE(WorldPosition, "formation position");

        if (formationPosition.sqDistance2d(target) > ai->GetRange("spell")) //Do not move to guard if we can't attack from that position.
            return false;
    }
    else
    {
        if (AI_VALUE(GuidPosition, "rpg target") && CanFreeMoveValue::CanFreeMoveTo(ai, AI_VALUE(GuidPosition, "rpg target")))
        {
            return false;
        }
    }
            
    return true;
}

bool SetReturnPositionAction::Execute(Event& event)
{
    ai::PositionMap& posMap = context->GetValue<ai::PositionMap&>("position")->Get();
    ai::PositionEntry returnPos = posMap["return"];
    ai::PositionEntry randomPos = posMap["random"];
    if (returnPos.isSet() && !randomPos.isSet())
    {
        float angle = 2 * M_PI * urand(0, 1000) / 100.0f;
        float dist = ai->GetRange("follow") * urand(0, 1000) / 1000.0f;
        float x = returnPos.x + cos(angle) * dist,
             y = returnPos.y + sin(angle) * dist,
             z = bot->GetPositionZ();
        bot->UpdateAllowedPositionZ(x, y, z);

        if (!bot->IsWithinLOS(x, y, z, true))
            return false;

        randomPos.Set(x, y, z, bot->GetMapId());
        posMap["random"] = randomPos;
        return true;
    }
    return false;
}

bool SetReturnPositionAction::isUseful()
{
    ai::PositionMap& posMap = context->GetValue<ai::PositionMap&>("position")->Get();
    return posMap["return"].isSet() && !posMap["random"].isSet();
}


bool ReturnAction::isUseful()
{
    ai::PositionEntry pos = context->GetValue<ai::PositionMap&>("position")->Get()[qualifier];
    return pos.isSet() && AI_VALUE2(float, "distance", "position_random") > ai->GetRange("follow");
}

bool ReturnToStayPositionAction::isPossible()
{
    PositionMap& posMap = AI_VALUE(PositionMap&, "position");
    PositionEntry stayPosition = posMap["stay"];
    if (stayPosition.isSet())
    {
        const float distance = bot->GetDistance(stayPosition.x, stayPosition.y, stayPosition.z);
        if (distance > sPlayerbotAIConfig.reactDistance)
        {
            ai->TellError(GetMaster(), "The stay position is too far to return. I am going to stay where I am now");
            
            // Set the stay position to current position
            stayPosition.Set(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), bot->GetMapId());
            posMap["stay"] = stayPosition;
        }

        return true;
    }

    return false;
}

bool ReturnToPullPositionAction::Execute(Event& event)
{
    if (ai::pullback::Active(bot) || !PlayerbotAI::IsTank(bot))
        return MoveToPositionAction::Execute(event);

    PullStrategy* pull = PullStrategy::Get(ai);
    Unit* target = pull ? pull->GetTarget() : nullptr;
    PositionEntry point = AI_VALUE(PositionMap&, "position")["pull"];
    if (!target || !point.isSet() || bot->GetDistance(point.x, point.y, point.z) <= ai->GetRange("follow"))
        return false;

    MotionMaster::MovementScope movementOwner(*bot->GetMotionMaster(), MovementOwner::Pullback);
    if (!ai->CanMove() || !bot->GetMotionMaster()->CanChangeMovement())
        return false;
    PathFinder path(bot);
    if (!path.calculate(point.x, point.y, point.z) || (path.getPathType() & (PATHFIND_NOPATH | PATHFIND_INCOMPLETE)))
        return false;
    auto const& points = path.getPath();
    if (points.size() < 2 || (points.back() - G3D::Vector3(point.x, point.y, point.z)).squaredLength() > 1.0f)
        return false;
    std::vector<ai::pullback::Point> route;
    for (auto const& node : points)
        route.push_back({node.x, node.y, node.z});
    if (!ai::pullback::MoveAllowed(bot, point.x, point.y, point.z))
        return false;
    return ai::pullback::MoveFacingEnemy(bot, route, target);
}

bool ReturnToPullPositionAction::isPossible()
{
    PositionMap& posMap = AI_VALUE(PositionMap&, "position");
    PositionEntry stayPosition = posMap["pull"];
    if (stayPosition.isSet())
    {
        PullStrategy* strategy = PullStrategy::Get(ai);
        if (strategy && strategy->HasPullStarted())
        {
            Unit* target = strategy->GetTarget();
            if (target && partypos::EngagedByParty(bot, target))
            {
                if (target->GetTarget() == bot)
                {
                    const float distance = bot->GetDistance(stayPosition.x, stayPosition.y, stayPosition.z);
                    if (distance > sPlayerbotAIConfig.reactDistance)
                    {
                        ai->TellError(GetMaster(), "The pull position is too far to return. I am going to pull where I am now");

                        // Set the stay position to current position
                        stayPosition.Set(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), bot->GetMapId());
                        posMap["pull"] = stayPosition;
                    }

                    return true;
                }
            }
        }
    }

    return false;
}

