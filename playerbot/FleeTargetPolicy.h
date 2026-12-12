#pragma once

#include "playerbot/playerbot.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "playerbot/strategy/values/LastMovementValue.h"
#include "playerbot/encounters/janalai/janalai.h"
#include "playerbot/encounters/magtheridon/magtheridon.h"
#include "MotionGenerators/MotionMaster.h"
#include "Movement/MoveSpline.h"
#include "Entities/DynamicObject.h"
#include "Entities/Creature.h"
#include "Groups/Group.h"
#include <cmath>
#include <string>

namespace ai::fleerules
{
    inline bool Ignored(Player* bot, Unit* enemy)
    {
        if (!enemy) return false;
        if (magtheridon::IgnoresFlee(enemy) || targetpolicy::IgnoresFlee(PossibleAttackTargetsValue::IgnoreModeOf(enemy))) return true;
        // Ordinary creatures never drive automatic flight. Low-level elites use
        // the core's player-relative trivial test, including native boss levels.
        // This is flee-only: target admission, threat and mechanic escapes stay
        // with their existing policies and higher-priority movement owners.
        return bot && enemy->GetTypeId() == TYPEID_UNIT
            && (!static_cast<Creature*>(enemy)->IsElite() || enemy->IsTrivialForTarget(bot));
    }

    // [2026-12-10 站长口径] **被恐惧/自己正在逃跑的怪不算追兵**：它会自己跑开，
    //   不需要 bot 再"远离"；以前把它当追兵 ⇒ 两边一起跑、bot 越逃越远。
    inline bool FleeingAway(Unit* enemy)
    {
        return enemy && (enemy->hasUnitState(UNIT_STAT_FLEEING)
            || enemy->HasAuraType(SPELL_AURA_MOD_FEAR));
    }

    inline bool Pursuing(Player* bot, Unit* enemy)
    {
        return bot && enemy && enemy->IsAlive() && enemy->IsInWorld() && enemy->IsInMap(bot)
            && enemy->GetVictim() == bot && sServerFacade.IsHostileTo(bot, enemy)
            && !FleeingAway(enemy);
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
            if (!Ignored(bot, enemy) && (!closest || bot->GetDistance(enemy) < bot->GetDistance(closest)))
                closest = enemy;
        };
        for (Unit* enemy : bot->getAttackers()) consider(enemy);
        consider(fallback);
        return pursued ? closest : (Ignored(bot, fallback) ? nullptr : fallback);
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

    // [2026-12-10 站长口径] 远离落点必须保留"看得见目标"：
    //   否则 bot 躲到柱子后面，视线恢复链路（reach/贴脸补视线）把它拉回目标，
    //   两边每 tick 互相推翻 —— 观感就是原地卡住、一直重试同一个点。
    //   "要看见谁"**复用策略自己选的治疗对象**（`party member to heal`，与治疗 FSM 同源），
    //   其余职业看当前战斗目标；不再另造一套"谁该被治疗"的口径。
    inline Unit* ViewedTarget(PlayerbotAI* ai)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot) return nullptr;
        AiObjectContext* ctx = ai->GetAiObjectContext();
        if (!ctx) return nullptr;
        Unit* viewed = nullptr;
        // PartyMemberToHeal is a UnitCalculatedValue: it stores ObjectGuid,
        // not Unit*. A mismatched GetValue<T>() returns nullptr.
        if (PlayerbotAI::IsHeal(bot))
            if (Value<ObjectGuid>* value = ctx->GetValue<ObjectGuid>("party member to heal"))
                viewed = ai->GetUnit(value->Get());
        if (!viewed)
            if (Value<ObjectGuid>* value = ctx->GetValue<ObjectGuid>("current target"))
                viewed = ai->GetUnit(value->Get());
        if (!viewed) viewed = bot->GetVictim();
        if (!viewed || !viewed->IsAlive() || !viewed->IsInWorld() || !viewed->IsInMap(bot)) return nullptr;
        return viewed;
    }

    // 与消费方（`RangeTriggers`/`ReachTargetActions`）逐字相同的视线谓词，避免口径漂移。
    inline bool KeepsView(Player* bot, Unit* viewed, float x, float y, float z)
    {
        return !bot || !viewed || viewed->IsWithinLOS(x, y, z + bot->GetCollisionHeight(), true);
    }

    inline Player* ReceivingTank(Player* bot, Unit* enemy)
    {
        Player* best = nullptr;
        bool receiving = false;
        if (Group* group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* tank = ref->getSource();
                if (!tank || tank == bot || !tank->IsAlive() || !tank->IsInWorld()
                    || !tank->IsInMap(bot) || tank->IsBeingTeleported() || tank->HasCharmer()
                    || tank->IsCrowdControlled() || !PlayerbotAI::IsTank(tank)) continue;
                bool const handles = enemy && (tank->GetVictim() == enemy
                    || enemy->getThreatManager().getThreat(tank) > 0.0f);
                if (!best || (handles != receiving ? handles : bot->GetDistance(tank) < bot->GetDistance(best)))
                { best = tank; receiving = handles; }
            }
        return best;
    }

    struct PursuitBounds
    {
        float x, y, z, radius;
        Player* tank;
        float Distance(float px, float py, float pz) const
        { return std::sqrt((px-x)*(px-x)+(py-y)*(py-y)+(pz-z)*(pz-z)); }
    };

    inline PursuitBounds Bounds(PlayerbotAI* ai, Unit* enemy)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot || !bot->GetMap())
            return PursuitBounds{0.f, 0.f, 0.f, 0.f, nullptr};
        Player* tank = ReceivingTank(bot, enemy);
        if (tank)
        {
            PursuitBounds bounds{tank->GetPositionX(), tank->GetPositionY(), tank->GetPositionZ(), 5.0f, tank};
            // An actual, unexpired field owned by the receiving tank is useful
            // only while that tank remains inside it. Never invent a cast/slot.
            Value<std::list<ObjectGuid>>* dyn = ai->GetAiObjectContext()
                ? ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid>>("nearest dynamic objects no los") : nullptr;
            for (ObjectGuid const& guid : dyn ? dyn->Get() : std::list<ObjectGuid>())
            {
                DynamicObject* ground = bot->GetMap()->GetDynamicObject(guid);
                if (!ground || !ground->IsInWorld() || !ground->IsInMap(bot) || !ground->GetDuration()
                    || ground->GetCasterGuid() != tank->GetObjectGuid() || !(ground->GetRadius() > 0.0f)
                    || sSpellMgr.GetFirstSpellInChain(ground->GetSpellId()) != 26573) continue;
                float const dx = ground->GetPositionX()-tank->GetPositionX(), dy = ground->GetPositionY()-tank->GetPositionY();
                float const dz = ground->GetPositionZ()-tank->GetPositionZ(), radius = ground->GetRadius();
                if (dx*dx+dy*dy+dz*dz > radius*radius) continue;
                bounds = {ground->GetPositionX(), ground->GetPositionY(), ground->GetPositionZ(), radius, tank};
                break;
            }
            return bounds;
        }
        auto& last = ai->GetAiObjectContext()->GetValue<LastMovement&>("last movement")->Get();
        if (!last.aiFleeOriginSet || last.aiFleeOrigin.getMapId() != bot->GetMapId() || last.aiFleeInstance != bot->GetInstanceId())
        { last.aiFleeOrigin = WorldPosition(bot); last.aiFleeInstance = bot->GetInstanceId(); last.aiFleeOriginSet = true; }
        return {last.aiFleeOrigin.getX(), last.aiFleeOrigin.getY(), last.aiFleeOrigin.getZ(), 8.0f, nullptr};
    }

    inline void Track(PlayerbotAI* ai, Unit* source, uint32 previousSpline)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot || !bot->movespline || !ai->GetAiObjectContext()) return;
        Value<LastMovement&>* value = ai->GetAiObjectContext()->GetValue<LastMovement&>("last movement");
        if (!value) return;
        auto& last = value->Get();
        // A successful movement action can merely wait for another owner.
        // Never label that pre-existing spline as one we just started.
        if (bot->movespline->GetId() == previousSpline) return;
        last.aiFleeSpline = bot->movespline->Finalized() ? 0 : bot->movespline->GetId();
        last.aiFleeTarget = source ? source->GetObjectGuid() : ObjectGuid();
    }

    inline void Forget(PlayerbotAI* ai)
    {
        if (!ai || !ai->GetAiObjectContext()) return;
        Value<LastMovement&>* value = ai->GetAiObjectContext()->GetValue<LastMovement&>("last movement");
        if (!value) return;
        auto& last = value->Get();
        last.aiFleeSpline = 0;
        last.aiFleeTarget.Clear();
    }

    inline void StopObsolete(PlayerbotAI* ai)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot || !bot->movespline || !ai->GetAiObjectContext()) return;
        Value<LastMovement&>* value = ai->GetAiObjectContext()->GetValue<LastMovement&>("last movement");
        if (!value) return;
        auto& last = value->Get();
        if (!bot->IsInCombat())
        { last.aiFleeOrigin = WorldPosition(); last.aiFleeInstance = 0; last.aiFleeOriginSet = false; }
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
