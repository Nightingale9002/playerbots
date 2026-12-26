
#include "playerbot/playerbot.h"
#include "playerbot/strategy/values/PositionValue.h"
#include "playerbot/strategy/values/FreeMoveValues.h"
#include "PositionAction.h"
#include "PullActions.h"
#include "playerbot/strategy/generic/PullStrategy.h"
#include "playerbot/CombatMovementState.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/PartyControl.h"
#include "playerbot/strategy/TankSplit.h"
#include "playerbot/TankCarryMovement.h"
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
        auto& st = ai::combatmovement::StateOf(bot);
        std::istringstream input(param);
        std::string command, action, radiusText, extra;
        input >> command >> action;
        bool const immediate = action.empty();
        bool const combatReturn = (immediate || action == "go") && (bot->IsInCombat() || IsTankCombatPickup(ai));
        ObjectGuid const commandTarget = combatReturn ? ObjectGuid() :
            (event.hasPullTarget() ? event.getPullTarget() : requester->GetSelectionGuid());
        if ((immediate || action == "go") && !event.getPullAssignee())
        {
            auto const assignment = tankorders::Assign(bot, requester, commandTarget,
                immediate && !combatReturn ? "pullback" : "pullback go", event.getCommandId(), event.getCommandPart(), true);
            if (!assignment.fresh) return true;
            if (!assignment.tank)
            {
                ai->TellPlayer(requester, "命令未执行，请检查目标和坦克状态。");
                return false;
            }
            event.SetPullAssignment(assignment.tank->GetObjectGuid(), commandTarget);
            if (assignment.tank != bot)
            {
                PositionAction assigned(assignment.tank->GetPlayerbotAI());
                return assigned.Execute(event);
            }
        }
        if (event.getPullAssignee() && event.getPullAssignee() != bot->GetObjectGuid()) return false;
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
            tankorders::Cancel(bot);
            st.manualPullbackUntil = 0;
            st.manualPullbackRecovering = false;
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
            if (!immediate && requester->GetDistance(bot) > 60.0f)
            {
                ai->TellPlayer(requester, "请在坦克 60 码内设置拉回位置。");
                return false;
            }
            st.manualPullbackHeld.clear();
            bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::ManualPullback);
            st.manualPullbackSet = true;
            st.manualPullbackUntil = 0;
            st.manualPullbackRecovering = false;
            st.manualPullbackMap = bot->GetMapId();
            st.manualPullbackInstance = bot->GetInstanceId();
            st.manualPullbackOwner = requester->GetObjectGuid();
            st.manualPullbackX = requester->GetPositionX();
            st.manualPullbackY = requester->GetPositionY();
            st.manualPullbackZ = requester->GetPositionZ();
            st.manualPullbackRadius = radius;
            if (!immediate) tankorders::SetRally(bot, requester, radius);
            auto const rally = tankorders::GetRally(bot);
            if (rally.set)
            {
                st.manualPullbackX = rally.x;
                st.manualPullbackY = rally.y;
                st.manualPullbackZ = rally.z;
                st.manualPullbackRadius = rally.radius;
            }
            // 到位落点默认就是区域中心；真正派出移动时会被实际路径终点覆盖。
            st.manualPullbackStopX = st.manualPullbackX;
            st.manualPullbackStopY = st.manualPullbackY;
            st.manualPullbackStopZ = st.manualPullbackZ;
            st.manualPullbackSettleTicks = 0;
            if (!immediate)
            {
                ai->TellPlayer(requester, "已将你当前位置保存为拉回区域；进入战斗后使用 position pullback go。");
                return true;
            }
            // [2026-12-10 站长口径 v6] 战斗中 pullback = **只回位**，不顺带拉新怪：
            //   回位点仍是下面统一使用的 `tankorders::GetRally()`（= 下令者当时站的位置），
            //   只有脱战时才允许"开怪→把怪带回"。
            if (!combatReturn)
            {
                Event pullEvent("pull", "", requester);
                pullEvent.SetPullAssignment(bot->GetObjectGuid(), event.getPullTarget());
                bool const accepted = ai->DoSpecificAction("pull my target", pullEvent, true);
                PullStrategy* pull = PullStrategy::Get(ai);
                // The request can emit its opener synchronously and clear pending.
                // Its return must already be bound before that opener starts.
                bool const admitted = pull && pull->GetTarget()
                    && pull->GetTarget()->GetObjectGuid() == event.getPullTarget()
                    && pull->HasAcceptedPlayerPull() && pull->IsPlayerPullback()
                    && pull->GetOpeningMode() == PullStrategy::OpeningMode::Ranged
                    && (pull->HasPendingManualPull()
                        || (pull->HasPullStarted() && !pull->IsPullPendingToStart()));
                if (!accepted || !admitted)
                {
                    tankorders::Release(bot, event.getPullTarget());
                    return false;
                }
                tankorders::MarkReturning(bot);
                tankorders::ShareReturn(bot, requester);
                ai->TellPlayer(requester, "我来开怪，其他坦克一起回到接怪点。");
                return true;
            }
        }
        if (action == "go")
        {
            auto const rally = tankorders::GetRally(bot);
            if (rally.set)
            {
                st.manualPullbackSet = true;
                st.manualPullbackMap = bot->GetMapId();
                st.manualPullbackInstance = bot->GetInstanceId();
                st.manualPullbackX = rally.x;
                st.manualPullbackY = rally.y;
                st.manualPullbackZ = rally.z;
                st.manualPullbackRadius = rally.radius;
                st.manualPullbackStopX = rally.x;
                st.manualPullbackStopY = rally.y;
                st.manualPullbackStopZ = rally.z;
                st.manualPullbackSettleTicks = 0;
            }
        }
        if ((immediate || action == "go") && !(input >> extra) && st.manualPullbackSet
            && st.manualPullbackMap == bot->GetMapId() && st.manualPullbackInstance == bot->GetInstanceId()
            && combatReturn)
        {
            auto const rally = tankorders::GetRally(bot);
            if (rally.set)
            {
                st.manualPullbackX = rally.x;
                st.manualPullbackY = rally.y;
                st.manualPullbackZ = rally.z;
                st.manualPullbackRadius = rally.radius;
            }
            PullEndAction end(ai);
            end.Execute(event);
            // [2026-12-12 站长口径] 新命令清理旧命令：战斗内 `pullback` 覆盖进行中的 pull/push。
            if (PullStrategy* pull = PullStrategy::Get(ai))
                pull->ClearManualPull();
            st.manualPullbackHeld.clear();
            bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::ManualPullback);
            st.manualPullbackOwner = requester->GetObjectGuid();
            st.manualPullbackUntil = WorldTimer::getMSTime() + 30000;
            st.manualPullbackRecovering = false;
            st.manualPullbackMoveAt = 0;
            st.manualPullbackStopX = st.manualPullbackX;
            st.manualPullbackStopY = st.manualPullbackY;
            st.manualPullbackStopZ = st.manualPullbackZ;
            st.manualPullbackSettleTicks = 0;
            tankorders::MarkReturning(bot);
            for (Unit* enemy : bot->getAttackers())
                if (enemy && enemy->IsAlive() && enemy->IsInWorld() && enemy->IsInMap(bot)
                    && enemy->GetVictim() == bot)
                    st.manualPullbackHeld.push_back(enemy->GetObjectGuid());
            tankorders::ShareReturn(bot, requester);
            ai->TellPlayer(requester, "已通知同队机器人坦克一起拉回指定区域。");
            sLog.outError("[PLAYER-PULLBACK] bot=%u map=%u inst=%u phase=start center=(%.2f,%.2f,%.2f) radius=%.1f",
                bot->GetGUIDLow(), bot->GetMapId(), bot->GetInstanceId(), st.manualPullbackX,
                st.manualPullbackY, st.manualPullbackZ, st.manualPullbackRadius);
            return true;
        }
        if ((immediate || action == "go") && event.getPullAssignee() == bot->GetObjectGuid())
            tankorders::Release(bot, commandTarget);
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


void ai::SyncAssignedPullback(PlayerbotAI* ai)
{
    Player* bot = ai->GetBot();
    bool peer = false;
    if (!tankorders::ShouldReturn(bot, peer)) return;
    PullStrategy* pull = PullStrategy::Get(ai);
    if (peer && pull && pull->HasTarget())
    {
        Event event("shared pullback");
        PullEndAction end(ai);
        end.Execute(event);
    }
    if (!peer && pull && pull->IsPlayerPullback()) { tankorders::MarkReturning(bot); return; }
    bool const opening = !peer && pull && pull->GetOpeningMode() == PullStrategy::OpeningMode::Ranged && pull->GetTarget();
    // Only this tank's explicit pullback order can request a return.
    if (!peer && !opening && (!bot->IsInCombat() || bot->getAttackers().empty())) return;
    auto const rally = tankorders::GetRally(bot);
    Player* requester = tankorders::Requester(bot);
    if (!rally.set || !requester) return;
    auto& st = ai::combatmovement::StateOf(bot);
    st.manualPullbackSet = true;
    st.manualPullbackMap = bot->GetMapId();
    st.manualPullbackInstance = bot->GetInstanceId();
    st.manualPullbackOwner = requester->GetObjectGuid();
    st.manualPullbackX = rally.x;
    st.manualPullbackY = rally.y;
    st.manualPullbackZ = rally.z;
    st.manualPullbackRadius = rally.radius;
    st.manualPullbackStopX = rally.x;
    st.manualPullbackStopY = rally.y;
    st.manualPullbackStopZ = rally.z;
    st.manualPullbackSettleTicks = 0;
    tankorders::MarkReturning(bot);
    if (opening)
    {
        pull->RequestPlayerPullback();
        if (pull->HasPullStarted() && !pull->IsPullPendingToStart())
        {
            pull->OnPullStarted();
            tankorders::MarkPullOrigin(bot);
        }
    }
    else
    {
        // A newer manual order replaces the older one. Without this, an active
        // ManualPull keeps the 110-priority reservation and the new pullback can
        // never move while its 30s timer still suppresses the whole update.
        if (pull) pull->ClearManualPull();
        bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::ManualPullback);
        st.manualPullbackHeld.clear();
        for (Unit* enemy : bot->getAttackers())
            if (enemy && enemy->IsAlive() && enemy->GetVictim() == bot)
                st.manualPullbackHeld.push_back(enemy->GetObjectGuid());
        st.manualPullbackUntil = WorldTimer::getMSTime() + 30000;
        st.manualPullbackRecovering = false;
        st.manualPullbackMoveAt = 0;
    }
}

bool ai::TickCombatPlayerPullback(PlayerbotAI* ai)
{
    Player* bot = ai ? ai->GetBot() : nullptr;
    if (!bot || !bot->IsInCombat() || !PlayerbotAI::IsTank(bot)
        || !ai::combatmovement::StateOf(bot).manualPullbackUntil) return false;
    if (tankorders::GatherFor(bot).commandId) return false;
    PullStrategy* pull = PullStrategy::Get(ai);
    if (pull && pull->IsPlayerPullback()) return false;
    (void)TickPlayerPullback(ai);
    return ai::combatmovement::StateOf(bot).manualPullbackUntil != 0
        && !ai::combatmovement::StateOf(bot).manualPullbackRecovering && bot->IsMoving();
}

bool ai::TickPlayerPullback(PlayerbotAI* ai)
{
    Player* bot = ai ? ai->GetBot() : nullptr;
    if (!bot || !bot->IsInWorld() || bot->IsBeingTeleported()) return false;
    MotionMaster::MovementScope movementOwner(*bot->GetMotionMaster(), MovementOwner::ManualPullback);
    auto& st = ai::combatmovement::StateOf(bot);
    if (!st.manualPullbackUntil || tankorders::GatherFor(bot).commandId) return false;
    PullStrategy* pull = PullStrategy::Get(ai);
    bool const afterPull = pull && pull->IsPlayerPullback();
    uint32 const now = WorldTimer::getMSTime();
    // [2026-12-06 站长口径] 自动集结点取**最新**一次拉怪命令的位置：
    //   回位途中若又有人下了新的 pull，目标点随之更新，几包怪最终收拢到同一个新点。
    // [2026-12-12 站长口径] 纯战斗中的调整（不是"开怪后带回"）同样每 tick 跟最新 rally 刷新：
    //   30 秒回位窗口里又下了一次 pull/pullback，坦克必须往新点走，不能死在旧点上。
    {
        auto const rally = tankorders::GetRally(bot);
        if (rally.set && (rally.x != st.manualPullbackX || rally.y != st.manualPullbackY
            || rally.z != st.manualPullbackZ || rally.radius != st.manualPullbackRadius))
        {
            st.manualPullbackX = rally.x;
            st.manualPullbackY = rally.y;
            st.manualPullbackZ = rally.z;
            st.manualPullbackRadius = rally.radius;
            st.manualPullbackStopX = rally.x;
            st.manualPullbackStopY = rally.y;
            st.manualPullbackStopZ = rally.z;
            st.manualPullbackSettleTicks = 0;
            st.manualPullbackMoveAt = 0;
            bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::ManualPullback);
        }
    }
    Player* owner = bot->GetMap()->GetPlayer(st.manualPullbackOwner);
    auto finish = [&](char const* reason, char const* message)
    {
        st.manualPullbackUntil = 0;
        st.manualPullbackRecovering = false;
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
    if (!st.manualPullbackSet || !PlayerbotAI::IsTank(bot) || !bot->IsAlive() || (!afterPull && !bot->IsInCombat() && !tankorders::HasActiveReturn(bot))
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
    if (afterPull && !st.manualPullbackSettleTicks && (bot->IsNonMeleeSpellCasted(false, false, true)
        || (bot->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL) && !bot->IsInCombat()))) return true;
    if (!bot->GetMotionMaster()->CanChangeMovement()) return false;
    if (afterPull)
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
    // The opener can be in flight before the linked targets enter combat.
    // Do not start the return during that gap or while the first CC lands.
    // Existing owner checks and emergency pickup take precedence above.
    if (afterPull && !st.manualPullbackMoveAt && !st.manualPullbackRecovering)
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || member == bot || !member->IsAlive() || !member->IsInWorld() || !member->IsInMap(bot)) continue;
            // Do not spend the controller's cast time on the tank's windup.
            // After the startup grace only a real opening control can hold us.
            bool const grace = int32(st.manualPullbackUntil - now) > 27500;
            Spell* cast = grace ? nullptr : partycontrol::ActiveCast(member);
            if (!grace && (!cast || !partycontrol::IsLongControl(cast->m_spellInfo)
                || cast->getState() != SPELL_STATE_CASTING)) continue;
            Unit* mark = PossibleAttackTargetsValue::OpeningMark(member, pull->GetTarget());
            if (cast && cast->m_targets.getUnitTarget() != mark) continue;
            if (!mark || !member->IsWithinDistInMap(mark, 30.f) || !member->IsWithinLOSInMap(mark, true)) continue;
            if (pull->GetTarget()->IsInCombat() && !partypos::EngagedByParty(bot, mark)) continue;
            bot->GetMotionMaster()->HoldBotPosition(MovementOwner::ManualPullback);
            return true;
        }
    // Remember the carried pack even when OT removes a mob from getAttackers.
    // With DPS held, only a real threat deficit needs a stationary recovery.
    for (Unit* enemy : bot->getAttackers())
        if (enemy && enemy->IsAlive() && enemy->GetVictim() == bot
            && std::find(st.manualPullbackHeld.begin(), st.manualPullbackHeld.end(), enemy->GetObjectGuid()) == st.manualPullbackHeld.end())
            st.manualPullbackHeld.push_back(enemy->GetObjectGuid());
    std::vector<tankcarry::ThreatSample> carried;
    for (ObjectGuid guid : st.manualPullbackHeld) carried.push_back({guid.GetRawValue()});
    bool const secured = tankcarry::BasicThreatSecured(bot, carried);
    if (!secured)
    {
        st.manualPullbackRecovering = true;
        st.manualPullbackMoveAt = 0;
        st.manualPullbackSettleTicks = 0;
        bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::ManualPullback);
        return false;
    }
    st.manualPullbackRecovering = false;
    bot->GetMotionMaster()->ReserveBotMovement(MovementOwner::ManualPullback);
    // Point arrival is horizontal only. Keep the two-tick settle and spline
    // completion gates; terrain height is validated separately.
    constexpr float kPullbackArriveHorizontal = 1.0f;
    constexpr uint32 kPullbackArriveTicks = 2;
    if (st.manualPullbackStopX == 0.0f && st.manualPullbackStopY == 0.0f && st.manualPullbackStopZ == 0.0f)
    {
        st.manualPullbackStopX = st.manualPullbackX;
        st.manualPullbackStopY = st.manualPullbackY;
        st.manualPullbackStopZ = st.manualPullbackZ;
    }
    bool const atStopPoint = partypos::ReachedPoint2d(bot, st.manualPullbackStopX,
        st.manualPullbackStopY, kPullbackArriveHorizontal)
        && bot->movespline->Finalized() && !bot->IsMoving();
    uint32 const mapTick = bot->GetMap()->GetCurrentMSTime();
    if (!atStopPoint)
        st.manualPullbackSettleTicks = 0;
    else if (!st.manualPullbackSettleTicks || st.manualPullbackSettleAt != mapTick)
    {
        st.manualPullbackSettleAt = mapTick;
        st.manualPullbackSettleTicks = std::min(st.manualPullbackSettleTicks + 1, kPullbackArriveTicks);
    }
    if (st.manualPullbackSettleTicks >= kPullbackArriveTicks)
    {
        // 到位后必须面向目标，否则回到点上是背对怪开局。
        if (Unit* facing = afterPull ? pull->GetTarget() : bot->GetVictim())
            if (facing->IsInMap(bot))
                bot->SetFacingTo(bot->GetAngle(facing->GetPositionX(), facing->GetPositionY()));
        if (!afterPull)
        {
            bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::ManualPullback);
            // 稳定站住的点就是坦克"最近一次稳定站位"，记进开怪点记录供后续调整参考。
            tankorders::MarkPullOrigin(bot);
            bool together = true;
            for (auto const& sample : carried)
                if (Unit* enemy = tankcarry::ThreatEnemy(bot, sample))
                    if (!bot->CanReachWithMeleeAttack(enemy) || !bot->IsWithinLOSInMap(enemy, true)) together = false;
            if (together) finish("arrived", "已到达指定拉回区域并接稳目标。");
            else bot->GetMotionMaster()->HoldBotPosition(MovementOwner::ManualPullback);
            return false;
        }
        if (bot->IsMoving()) bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::ManualPullback);
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* mate = ref->getSource();
            if (!mate || !mate->IsAlive() || !mate->IsInMap(bot)) continue;
            for (Unit* enemy : mate->getAttackers())
                if (enemy && enemy->IsAlive() && enemy->IsInWorld() && enemy->IsInMap(bot)
                    && enemy == pull->GetTarget()
                    && enemy->GetVictim() == mate && bot->CanReachWithMeleeAttack(enemy)
                    && tanksplit::AllowsPullAttack(bot, enemy)
                    && bot->IsWithinLOSInMap(enemy, true))
                {
                    finish("arrived", "已到达拉回区域，开始接怪。");
                    MotionMaster::MovementScope pickup(*bot->GetMotionMaster(), MovementOwner::Combat);
                    return ExecuteTankCombatPickup(ai, enemy, owner);
                }
        }
        for (Unit* enemy : bot->getAttackers())
        {
            if (enemy && enemy == pull->GetTarget() && enemy->IsAlive() && enemy->GetVictim() == bot
                && bot->CanReachWithMeleeAttack(enemy) && bot->IsWithinLOSInMap(enemy, true))
            {
                finish("arrived", "已到达拉回区域并接住目标。");
                return false;
            }
        }
        bot->GetMotionMaster()->HoldBotPosition(MovementOwner::ManualPullback);
        return false; // Hold the spot and let the tank attack while the target approaches.
    }
    // Keep the actual endpoint through the first stable observation. A new
    // path here resets the counter and can send the tank off a valid fallback.
    if (atStopPoint) return false;
    if (bot->GetDistance(st.manualPullbackX, st.manualPullbackY, st.manualPullbackZ, DIST_CALC_NONE) > 60.0f * 60.0f)
    {
        finish("out-of-range", "拉回已结束：指定位置超出 60 码。");
        return false;
    }
    if (!afterPull)
    {
        if (!ai->CanMove()) return false;
        bot->InterruptNonMeleeSpells(false);
    }
    if (bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::ManualPullback)
        && !bot->movespline->Finalized())
        return afterPull;
    if (st.manualPullbackMoveAt && WorldTimer::getMSTimeDiff(st.manualPullbackMoveAt, now) < 500)
        return afterPull;
    st.manualPullbackMoveAt = now ? now : 1;
    if (afterPull)
    {
        std::vector<ai::pullback::Point> route;
        if (pull->GetPlayerPullbackReturnPath(route) && !route.empty()
            && (G3D::Vector3(route.back().x, route.back().y, route.back().z)
                - G3D::Vector3(st.manualPullbackX, st.manualPullbackY, st.manualPullbackZ)).squaredLength()
                <= st.manualPullbackRadius * st.manualPullbackRadius)
        {
            bot->InterruptNonMeleeSpells(false);
            st.manualPullbackStopX = route.back().x;
            st.manualPullbackStopY = route.back().y;
            st.manualPullbackStopZ = route.back().z;
            st.manualPullbackSettleTicks = 0;
            if (ai::pullback::MoveFacingEnemy(bot, route, pull->GetTarget(), true,
                Movement::PathOrigin::Unverified, true))
                return true;
        }
    }
    // The command chooses an area: one blocked point on its near edge must not
    // reject every other endpoint. Bound the search to ten points inside it.
    // [2026-12-12 站长口径] 到位标准收紧到 1 码后，**先走区域中心**（命令点本身），
    //   中心不可达才退回周边的备选点；否则永远停在半径边缘、算不上到位。
    float const dx = bot->GetPositionX() - st.manualPullbackX;
    float const dy = bot->GetPositionY() - st.manualPullbackY;
    float const dz = bot->GetPositionZ() - st.manualPullbackZ;
    float const length = std::sqrt(dx*dx + dy*dy + dz*dz);
    float const radius = st.manualPullbackRadius - 0.5f;
    std::vector<ai::pullback::Point> candidates;
    candidates.push_back({st.manualPullbackX, st.manualPullbackY, st.manualPullbackZ});
    if (length > 0.01f)
        candidates.push_back({st.manualPullbackX + dx * radius / length,
            st.manualPullbackY + dy * radius / length, st.manualPullbackZ + dz * radius / length});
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
            || !path.IsPathExecutable() || !path.IsPathComplete() || path.getPath().size() < 2) continue;
        auto const& end = path.getPath().back();
        if ((end - G3D::Vector3(candidate.x, candidate.y, candidate.z)).squaredLength() > 1.5f * 1.5f
            || (end - G3D::Vector3(st.manualPullbackX, st.manualPullbackY, st.manualPullbackZ)).squaredLength()
                > st.manualPullbackRadius * st.manualPullbackRadius) continue;
        std::vector<ai::pullback::Point> route;
        for (auto const& point : path.getPath()) route.push_back({point.x, point.y, point.z});
        route.front() = {bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()};
        // 这一趟实际会被派到的落点 = 路径终点；到位判据按它算。
        st.manualPullbackStopX = end.x;
        st.manualPullbackStopY = end.y;
        st.manualPullbackStopZ = end.z;
        st.manualPullbackSettleTicks = 0;
        if (!afterPull)
        {
            if (ai::pullback::MoveFacingEnemy(bot, route, bot->GetVictim(), true, Movement::PathOrigin::Navmesh, true))
                return false;
            continue;
        }
        // The player explicitly requested this return. Do not reclassify a
        // native reachable path as unsafe; the complete navmesh path is required.
        bot->InterruptNonMeleeSpells(false);
        if (ai::pullback::MoveFacingEnemy(bot, route, pull->GetTarget(), true, Movement::PathOrigin::Navmesh, true))
            return true;
    }
    finish("unreachable", "拉回已结束：暂时没有可达路线。");
    return false;
}

bool MoveToPositionAction::Execute(Event& event)
{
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
    if (!PlayerbotAI::IsTank(bot))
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
    if (!path.calculate(point.x, point.y, point.z) || !path.IsPathExecutable() || !path.IsPathComplete())
        return false;
    auto const& points = path.getPath();
    if (points.size() < 2 || (points.back() - G3D::Vector3(point.x, point.y, point.z)).squaredLength() > 1.0f)
        return false;
    std::vector<ai::pullback::Point> route;
    for (auto const& node : points)
        route.push_back({node.x, node.y, node.z});
    if (!ai::pullback::MoveAllowed(bot, point.x, point.y, point.z))
        return false;
    return ai::pullback::MoveFacingEnemy(bot, route, target, false, Movement::PathOrigin::Navmesh, true);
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

