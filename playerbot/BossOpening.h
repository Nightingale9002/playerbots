#pragma once
#include "playerbot/encounters/alar/alar.h"
#include "playerbot/encounters/the_eye_kaelthas/the_eye_kaelthas.h"
#include "playerbot/EncounterSpread.h"
#include "playerbot/strategy/generic/PullStrategy.h"

namespace ai::dpsfsm
{
    bool IsBossSummon(Creature* enemy);
    bool WaitingForEncounterThreat(Player* bot, Unit* target, SpellEntry const* spell);
    bool AllowsPickupCast(Unit* caster, SpellEntry const* spell, Unit* target, bool resolving);
}

namespace bossopening
{
    inline bool ReleasesPickup(Creature const* boss)
    {
        return ai::the_eye_kaelthas::ScriptedOpening(boss);
    }

    constexpr float FollowDistance = 15.0f;
    inline bool InSupportRange(Player* member, Player* tank)
    {
        float const range = PlayerbotAI::IsHeal(member)
            ? std::min(35.0f, partypos::UsableCombatRange(member, tank, partypos::ROLE_HEALER)) : 45.0f;
        float const dx = member->GetPositionX() - tank->GetPositionX();
        float const dy = member->GetPositionY() - tank->GetPositionY();
        float const dz = member->GetPositionZ() - tank->GetPositionZ();
        return dx * dx + dy * dy + dz * dz <= range * range && member->IsWithinLOSInMap(tank, true);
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
        bool const platforms = ai::alar::OpeningTank(tank, target) != nullptr;
        for (GroupReference* ref = tank->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || member == tank || !member->IsAlive() || !member->IsInWorld()
                || member->IsBeingTeleported() || !member->IsInMap(tank) || !member->GetPlayerbotAI()) continue;
            if (platforms ? !ai::alar::ReadyForCheck(member, target, false) : !InSupportRange(member, tank))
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

        Unit* pending = ai::PullStrategy::Get(tank->GetPlayerbotAI())->GetTarget();
        if (ai::alar::OpeningTank(tank, pending))
        {
            motion.StopOwnedBotMovement(MovementOwner::Opening);
            return !ai::alar::ReadyForCheck(bot, pending, true);
        }
        bool const nearby = InSupportRange(bot, tank);
        if (nearby)
        {
            motion.StopOwnedBotMovement(MovementOwner::Opening);
            return false;
        }
        MotionMaster::MovementScope owner(motion, MovementOwner::Opening);
        if (!motion.ReserveBotMovement(MovementOwner::Opening)) return false;
        if (ai->CanMove() && motion.CanChangeMovement()
            && (!motion.OwnsBotMovement(MovementOwner::Opening) || sServerFacade.GetChaseTarget(bot) != tank))
        {
            motion.MoveFollow(tank, FollowDistance, float(M_PI), true);
        }
        // Preparation can still cast buffs and drink once within formation distance.
        return !nearby && bot->IsMoving();
    }
}
