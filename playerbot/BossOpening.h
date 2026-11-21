#pragma once
#include "playerbot/EncounterSpread.h"
#include "playerbot/strategy/generic/PullStrategy.h"

namespace bossopening
{
    constexpr float FollowDistance = 15.0f;
    constexpr float FollowTolerance = 3.0f;

    inline bool InFollowBand(Player* member, Player* tank)
    {
        float const distance = member->GetDistance(tank);
        return distance >= FollowDistance - FollowTolerance && distance <= FollowDistance + FollowTolerance
            && member->IsWithinLOSInMap(tank, true);
    }

    inline bool IsPulling(Player* tank, Unit* target = nullptr)
    {
        if (!tank || !tank->IsAlive() || !tank->IsInWorld() || tank->IsBeingTeleported()
            || tank->IsInCombat() || !PlayerbotAI::IsTank(tank) || !tank->GetPlayerbotAI()) return false;
        ai::PullStrategy* pull = ai::PullStrategy::Get(tank->GetPlayerbotAI());
        if (!pull || !pull->IsPullPendingToStart() || pull->GetManualPullFailure()) return false;
        Unit* pending = pull->GetTarget();
        return pending && pending->IsAlive() && !pending->IsInCombat() && (!target || pending == target);
    }

    inline Player* PullingTank(Player* member)
    {
        Group* group = member->GetGroup();
        if (!group) return nullptr;
        Player* tank = member->GetMap()->GetPlayer(group->GetMainTankGuid());
        if (IsPulling(tank)) return tank;
        tank = member->GetMap()->GetPlayer(group->GetLeaderGuid());
        if (IsPulling(tank)) return tank;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            tank = ref->getSource();
            if (tank && tank->IsInMap(member) && IsPulling(tank)) return tank;
        }
        return nullptr;
    }

    inline bool EntryReady(PlayerbotAI* ai, Unit* target)
    {
        Player* tank = ai ? ai->GetBot() : nullptr;
        if (!tank || !tank->GetGroup() || !IsPulling(tank, target) || !partypos::IsBossLike(target))
            return true;
        for (GroupReference* ref = tank->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || member == tank || !member->IsAlive() || !member->IsInWorld()
                || member->IsBeingTeleported() || !member->IsInMap(tank) || !member->GetPlayerbotAI()) continue;
            if (!InFollowBand(member, tank))
                return false;
        }
        return true;
    }

    inline bool MoveEntry(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        if (!bot->IsInWorld()) return false;
        auto& motion = *bot->GetMotionMaster();
        Player* tank = !bot->IsInCombat() && !bot->IsBeingTeleported() ? PullingTank(bot) : nullptr;
        if (!tank || tank == bot)
        {
            motion.StopOwnedBotMovement(MovementOwner::Opening);
            return false;
        }

        MotionMaster::MovementScope owner(motion, MovementOwner::Opening);
        if (!motion.ReserveBotMovement(MovementOwner::Opening)) return false;
        bool const nearby = InFollowBand(bot, tank);
        if (ai->CanMove() && motion.CanChangeMovement()
            && (!motion.OwnsBotMovement(MovementOwner::Opening) || sServerFacade.GetChaseTarget(bot) != tank))
        {
            motion.MoveFollow(tank, FollowDistance, float(M_PI), true);
        }
        // Preparation can still cast buffs and drink once within formation distance.
        return !nearby && bot->IsMoving();
    }
}
