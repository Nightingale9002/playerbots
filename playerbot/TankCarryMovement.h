#pragma once

#include "playerbot/TankCarryPolicy.h"
#include "playerbot/PullbackSafety.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "Entities/Player.h"
#include "Movement/MoveSpline.h"
#include "Movement/MoveSplineInit.h"
#include "MotionGenerators/MotionMaster.h"

namespace ai::tankcarry
{
    inline bool Available(Player* bot)
    {
        return bot && bot->IsInWorld() && bot->IsAlive() && !bot->IsBeingTeleported() && !bot->GetTransport();
    }

    inline Progress Poll(Player* bot, State& state, MovementOwner owner, uint32 threatSequence)
    {
        if (!Available(bot) || (state.actor && (state.actor != bot->GetObjectGuid().GetRawValue()
            || state.map != bot->GetMapId() || state.instance != bot->GetInstanceId())))
        {
            state = State();
            return Progress::Ready;
        }
        auto& motion = *bot->GetMotionMaster();
        MotionMaster::MovementScope scope(motion, owner);
        bool const canRequest = motion.CanChangeMovement();
        bool const finalized = bot->movespline->Finalized();
        bool const completed = finalized && bot->movespline->Initialized() && bot->movespline->Duration()
            && bot->movespline->GetElapsedValue() >= 1.0f;
        return Advance(state, {bot->movespline->GetId(), finalized, completed,
            !finalized && motion.OwnsBotMovement(owner), canRequest}, threatSequence);
    }

    inline void Stop(Player* bot, State& state, MovementOwner owner)
    {
        if (bot && (state.spline || state.needsThreat) && state.actor == bot->GetObjectGuid().GetRawValue()
            && state.map == bot->GetMapId() && state.instance == bot->GetInstanceId()
            && (state.spline == bot->movespline->GetId() || bot->movespline->Finalized()))
        {
            auto& motion = *bot->GetMotionMaster();
            MotionMaster::MovementScope scope(motion, owner);
            // Also release a stationary threat-beat reservation; never stop a different
            // live spline, even if its caller happens to use the same owner enum.
            if (!motion.OwnsBotMovement(owner) || motion.CanChangeMovement())
                motion.StopOwnedBotMovement(owner);
        }
        state = State();
    }

    // A live chase can invalidate a guide endpoint before its short step ends.
    // Finish only our own active step, and still require a new threat beat.
    inline bool FinishEarlyForThreat(Player* bot, State& state, MovementOwner owner, uint32 threatSequence)
    {
        if (!Available(bot) || !state.spline || state.spline != bot->movespline->GetId()
            || bot->movespline->Finalized() || state.actor != bot->GetObjectGuid().GetRawValue()
            || state.map != bot->GetMapId() || state.instance != bot->GetInstanceId()) return false;
        auto& motion = *bot->GetMotionMaster();
        MotionMaster::MovementScope scope(motion, owner);
        if (!motion.OwnsBotMovement(owner) || !motion.CanChangeMovement()) return false;
        motion.StopOwnedBotMovement(owner);
        motion.ReserveBotMovement(owner);
        state.spline = 0;
        state.needsThreat = true;
        state.threatSequence = threatSequence;
        state.threatDeferred = false;
        return true;
    }

    // checkedPath is the caller's already admitted route, possibly ShortPrefix(route).
    // Do not re-route or repeat idle-add admission here: push and boss callers own that policy.
    inline bool Launch(Player* bot, std::vector<ai::pullback::Point> const& checkedPath, Unit* preferred,
        MovementOwner owner, State& state, uint32 threatSequence)
    {
        Progress const progress = Poll(bot, state, owner, threatSequence);
        if (progress == Progress::Moving) return true;
        if (progress != Progress::Ready || !Available(bot) || owner == MovementOwner::Native
            || checkedPath.size() < 2 || bot->IsNonMeleeSpellCasted(false, false, true)) return false;
        auto& motion = *bot->GetMotionMaster();
        MotionMaster::MovementScope scope(motion, owner);
        if (!motion.CanChangeMovement()) return false;

        float const length = PathLength(checkedPath);
        if (!std::isfinite(length) || length <= 0.01f || length > MaxStep + 0.001f) return false;
        // Launch replaces spline point zero by its real position; reject a stale checked prefix.
        if (!bot->movespline->Finalized()) bot->UpdateSplinePosition();
        Point const origin{bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()};
        Point const checkedOrigin{checkedPath.front().x, checkedPath.front().y, checkedPath.front().z};
        if (Distance(origin, checkedOrigin) > 0.1f) return false;
        Point const firstEnd{checkedPath[1].x, checkedPath[1].y, checkedPath[1].z};
        float const actualLength = length - Distance(checkedPath[0], checkedPath[1]) + Distance(origin, firstEnd);
        if (actualLength > MaxStep + 0.001f) return false;

        Movement::PointsArray route;
        std::vector<Point> path, threats;
        for (auto const& point : checkedPath)
        {
            route.emplace_back(point.x, point.y, point.z);
            path.push_back({point.x, point.y, point.z});
        }
        for (Unit* enemy : bot->getAttackers())
            if (enemy && enemy->IsAlive() && enemy->IsInWorld() && enemy->IsInMap(bot)
                && enemy->GetVictim() == bot && enemy->CanReachWithMeleeAttack(bot)
                && PossibleAttackTargetsValue::IsMeleeAttacker(enemy))
                threats.push_back({enemy->GetPositionX(), enemy->GetPositionY(), enemy->GetPositionZ()});
        Point preferredAt;
        bool const hasPreferred = preferred && preferred->IsAlive() && preferred->IsInWorld() && preferred->IsInMap(bot);
        if (hasPreferred) preferredAt = {preferred->GetPositionX(), preferred->GetPositionY(), preferred->GetPositionZ()};
        Facing const facing = ChooseFacing(path, threats, bot->GetOrientation(), hasPreferred ? &preferredAt : nullptr);

        motion.Clear(false, true);
        motion.MoveIdle();
        bot->clearUnitState(UNIT_STAT_CHASE | UNIT_STAT_FOLLOW | UNIT_STAT_CHASE_MOVE | UNIT_STAT_FOLLOW_MOVE);
        Movement::MoveSplineInit movement(*bot);
        movement.MovebyPath(route);
        movement.SetFacing(facing.orientation);
        movement.SetWalk(false);
        movement.SetVelocity(bot->GetSpeed(facing.backward ? MOVE_RUN_BACK : MOVE_RUN));
        if (!movement.Launch()) return false;
        motion.AdoptBotSpline();
        if (!motion.OwnsBotMovement(owner)) return false;
        state = State();
        state.spline = bot->movespline->GetId();
        state.actor = bot->GetObjectGuid().GetRawValue();
        state.map = bot->GetMapId();
        state.instance = bot->GetInstanceId();
        return true;
    }
}
