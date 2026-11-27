#pragma once

#include "playerbot/playerbot.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "playerbot/strategy/values/LastMovementValue.h"
#include "playerbot/JanalaiTactics.h"
#include "MotionGenerators/MotionMaster.h"
#include "Movement/MoveSpline.h"
#include <string>

namespace ai::fleerules
{
    inline bool Ignored(Unit* enemy)
    {
        return enemy && targetpolicy::IgnoresFlee(PossibleAttackTargetsValue::IgnoreModeOf(enemy));
    }

    inline bool Pursuing(Player* bot, Unit* enemy)
    {
        return bot && enemy && enemy->IsAlive() && enemy->IsInWorld() && enemy->IsInMap(bot)
            && enemy->GetVictim() == bot && sServerFacade.IsHostileTo(bot, enemy);
    }

    // Every live pursuer participates. An ignored current damage target must
    // neither hide another attacker nor cause flight on its own.
    inline Unit* Source(Player* bot, Unit* fallback)
    {
        if (!bot) return nullptr;
        bool pursued = false;
        Unit* closest = nullptr;
        auto consider = [&](Unit* enemy)
        {
            if (!Pursuing(bot, enemy)) return;
            pursued = true;
            if (!Ignored(enemy) && (!closest || bot->GetDistance(enemy) < bot->GetDistance(closest)))
                closest = enemy;
        };
        for (Unit* enemy : bot->getAttackers()) consider(enemy);
        consider(fallback);
        return pursued ? closest : (Ignored(fallback) ? nullptr : fallback);
    }

    inline bool HasDanger(Player* bot, Unit* fallback = nullptr)
    {
        if (!bot) return false;
        // Janalai's fixed collection positions own ordinary pursuit decisions.
        // Ground and bomb escapes use their own higher-priority movement path.
        if (janalai::HoldAgainstHatchlings(bot)) return false;
        if (Source(bot, fallback)) return true;
        if (fallback) return false;
        for (Unit* enemy : bot->getAttackers())
            if (Pursuing(bot, enemy)) return false;
        // Preserve resource/health decisions when there is no pursuing enemy.
        return true;
    }

    inline bool AutomaticSource(std::string const& source)
    {
        return source.empty() || source == "panic" || source == "outnumbered"
            || source == "being meleed low health" || source == "enemy too close for spell"
            || source == "has aggro" || source == "has nearest adds";
    }

    inline void Track(PlayerbotAI* ai, Unit* source, uint32 previousSpline)
    {
        Player* bot = ai->GetBot();
        auto& last = ai->GetAiObjectContext()->GetValue<LastMovement&>("last movement")->Get();
        // A successful movement action can merely wait for another owner.
        // Never label that pre-existing spline as one we just started.
        if (bot->movespline->GetId() == previousSpline) return;
        last.aiFleeSpline = bot->movespline->Finalized() ? 0 : bot->movespline->GetId();
        last.aiFleeTarget = source ? source->GetObjectGuid() : ObjectGuid();
    }

    inline void Forget(PlayerbotAI* ai)
    {
        auto& last = ai->GetAiObjectContext()->GetValue<LastMovement&>("last movement")->Get();
        last.aiFleeSpline = 0;
        last.aiFleeTarget.Clear();
    }

    inline void StopObsolete(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        auto& last = ai->GetAiObjectContext()->GetValue<LastMovement&>("last movement")->Get();
        if (!last.aiFleeSpline) return;
        if (last.aiFleeSpline != bot->movespline->GetId() || bot->movespline->Finalized())
        { last.aiFleeSpline = 0; last.aiFleeTarget.Clear(); return; }
        if (HasDanger(bot, ai->GetUnit(last.aiFleeTarget)) || bot->IsCrowdControlled() || bot->HasCharmer()) return;
        auto& motion = *bot->GetMotionMaster();
        MotionMaster::MovementScope owner(motion, MovementOwner::Escape);
        if (!motion.CanChangeMovement()) return;
        motion.Clear(false);
        bot->StopMoving();
        last.aiFleeSpline = 0;
        last.aiFleeTarget.Clear();
        last.lastFlee = 0;
    }
}
