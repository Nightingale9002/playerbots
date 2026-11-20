
#include "playerbot/playerbot.h"
#include "playerbot/strategy/generic/PullStrategy.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/strategy/values/AttackersValue.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "PullActions.h"
#include "AttackAction.h"
#include "playerbot/strategy/values/PositionValue.h"
#include "ReachTargetActions.h"
#include "playerbot/PartyPositionCoordinator.h"

using namespace ai;

namespace
{
    std::string PullCastWaitReason(SpellCastResult result)
    {
        switch (result)
        {
            case SPELL_FAILED_NOT_READY: return "起手技能或公共冷却尚未结束";
            case SPELL_FAILED_NO_POWER: return "起手技能所需资源不足";
            case SPELL_FAILED_OUT_OF_RANGE: return "目标尚未进入起手技能射程";
            case SPELL_FAILED_LINE_OF_SIGHT: return "目标被遮挡，缺少施法视线";
            case SPELL_FAILED_MOVING: return "仍在移动，需要停稳后施法";
            case SPELL_FAILED_SPELL_IN_PROGRESS: return "当前施法尚未结束";
            case SPELL_FAILED_NOT_SHAPESHIFT:
            case SPELL_FAILED_ONLY_SHAPESHIFT: return "当前姿态或形态不符合起手技能要求";
            case SPELL_FAILED_NO_AMMO: return "缺少起手所需弹药";
            case SPELL_FAILED_EQUIPPED_ITEM:
            case SPELL_FAILED_EQUIPPED_ITEM_CLASS: return "装备不符合起手技能要求";
            default: return "起手技能未通过施法检查，请检查当前技能、装备和目标状态";
        }
    }

    bool PullFallsBackToAttack(PlayerbotAI* ai)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot || ai->IsTank(bot) || ai->IsHeal(bot))
            return false;

        if (Group* group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (member && member->IsAlive() && member->IsInWorld()
                    && member->IsInMap(bot) && ai->IsTank(member))
                    return false;
            }
        return true;
    }
}

bool ReachPullAction::isUseful()
{
    PullStrategy* pull = PullStrategy::Get(ai);
    Unit* target = pull ? pull->GetTarget() : nullptr;
    if (!target || !target->IsAlive() || !bot->IsInMap(target)
        || ai->HasStrategy("stay", ai->GetState())
        || bot->IsNonMeleeSpellCasted(true, false, true))
        return false;
    // Form preparation and movement are separate prerequisites. A not-yet-ready
    // opening spell must not make its own reach prerequisite unusable.
    return bot->GetDistance(target) > pull->GetRange()
        || !bot->IsWithinLOSInMap(target, true);
}

bool ReachPullAction::Execute(Event& event)
{
    PullStrategy* pull = PullStrategy::Get(ai);
    Unit* target = pull ? pull->GetTarget() : nullptr;
    if (!target) return false;
    float maximum = pull->GetRange();
    float minimum = 0.0f, spellMaximum = 0.0f;
    ai->GetSpellRange(pull->GetSpellName(), &spellMaximum, &minimum);
    float const bounds = bot->GetObjectBoundingRadius() + target->GetObjectBoundingRadius();
    // Pull with the ranged opening, even when the puller is a melee tank. In
    // particular, never hand this to ChaseTo's melee-only range calculation.
    float x, y, z;
    auto trace = [&](char const* reason, bool result)
    {
        static std::map<uint32,uint32> last;
        uint32 const now=WorldTimer::getMSTime();
        uint32& at=last[bot->GetGUIDLow()];
        if (pull->IsCloseBossPull() && (!at || WorldTimer::getMSTimeDiff(at,now)>=1000))
        {
            at=now?now:1;
            sLog.outError("[BOSS-REACH] bot=%u reason=%s result=%u useful=%u canMove=%u stay=%u casting=%u distance=%.2f range=%.2f idleClearance=%.2f",bot->GetGUIDLow(),reason,uint32(result),uint32(isUseful()),uint32(ai->CanMove()),uint32(ai->HasStrategy("stay",ai->GetState())),uint32(bot->IsNonMeleeSpellCasted(true,false,true)),bot->GetDistance(target),maximum,target->GetCombatReach()+partypos::IDLE_MOB_MARGIN);
        }
        return result;
    };
    bool const closeBoss=pull->IsCloseBossPull();
    bool const admittedClose=closeBoss && PlayerbotAI::IsTank(bot)
        && ai::dpsfsm::CanExecutePreparedPull(ai,target);
    if (closeBoss && !admittedClose) return trace("prep-pending",false);
    if (!isUseful() || !ai->CanMove())
    {
        pull->ReportStatus(ai->HasStrategy("stay", ai->GetState())
            ? "暂未接近：stay 原地待命指令限制了移动。"
            : (bot->IsNonMeleeSpellCasted(true, false, true)
                ? "暂未接近：当前施法尚未结束。" : "暂未接近：当前无法移动。"));
        return trace("movement-disabled",false);
    }
    if (!partypos::FindNearestCombatPosition(bot, target,
        minimum > 0.0f ? minimum + bounds + 0.75f : 0.0f,
        std::max(0.0f, maximum - 0.75f) + bounds, x, y, z, false, false, admittedClose))
    {
        pull->ReportStatus("暂未接近：未找到满足射程、视线和安全要求的站位。");
        return trace("position-rejected",false);
    }
    bool const moved = MoveTo(bot->GetMapId(), x, y, z, false, IsReaction());
    pull->ReportStatus(moved ? "正在接近目标，寻找可起手的位置。" : "暂未接近：移动请求未成功执行。");
    return trace("move-result", moved);
}

bool ai::IsTankCombatPickup(PlayerbotAI* ai)
{
    Player* bot = ai ? ai->GetBot() : nullptr;
    if (!bot || !ai->IsTank(bot))
        return false;
    // Only a real enemy counts. A stale UNIT_FLAG_IN_COMBAT with no victim and no
    // attacker is not combat and must not divert a pending pull into the pickup path.
    if (HasCombatEnemy(bot))
        return true;
    if (Group* group = bot->GetGroup())
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (member && member->IsAlive() && member->IsInWorld()
                && member->IsInMap(bot) && HasCombatEnemy(member))
                return true;
        }
    return false;
}

bool ai::ExecuteTankCombatPickup(PlayerbotAI* ai, Unit* target, Player* requester)
{
    // IsTankCombatPickup now requires a victim or an attacker on the tank or a group
    // member, so a stale combat flag alone is rejected here and never ends the
    // pending pull: the prepared path keeps running on the following ticks.
    if (!IsTankCombatPickup(ai) || !target || !target->IsAlive()
        || !target->IsInWorld() || !target->IsInMap(ai->GetBot()))
        return false;
    if (PullStrategy* pull = PullStrategy::Get(ai))
    {
        pull->ReportStatus("队伍已进入战斗，结束开怪准备并转入战斗接怪。", true);
        pull->ClearFeedback();
    }
    // Release the ranged opener's multiplier, return position and pet state.
    PullEndAction end(ai);
    Event event;
    end.Execute(event);
    class PickupAttack : public AttackAction
    {
    public:
        explicit PickupAttack(PlayerbotAI* ai) : AttackAction(ai, "tank combat pickup") {}
        using AttackAction::Attack;
    } attack(ai);
    // This only selects/engages the target. The tank FSM chooses threat skills
    // and chase/range normally; it does not enter the ranged pull queue again.
    return attack.Attack(requester, target);
}

bool PullRequestAction::Execute(Event& event)
{
    ai->TracePullAdmission("pull-request-entry-generic");
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
    std::string const source = event.getSource();
    bool const manual = event.getOwner() && event.getOwner()->isRealPlayer()
        && (source == "pull" || source == "pull rti" || source == "do");
    auto reply = [&](std::string const& text)
    {
        if (manual)
            ai->TellPlayerNoFacing(requester, "[pull] " + text,
                PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, true, false);
    };

    Unit* target = GetTarget(event);
    if (!target)
    {
        if (manual) reply("未执行：没有可用目标，请先选中敌人或设置团队标记。");
        else ai->TellPlayerNoFacing(requester,BOT_TEXT("You have no target"));
        return false;
    }

    if (PullFallsBackToAttack(ai))
    {
        // DPS without a live local tank use the normal attack path, even if
        // their class has no ranged-pull strategy. Preserve the resolved target.
        PullStrategy* pending = PullStrategy::Get(ai);
        if (pending && pending->HasTarget())
        {
            PullEndAction end(ai);
            end.Execute(event);
        }
        class PullAttack : public AttackAction
        {
        public:
            explicit PullAttack(PlayerbotAI* ai) : AttackAction(ai, "pull as attack") { MakeVerbose(true); }
            using AttackAction::Attack;
        } attack(ai);
        if (!attack.isPossible() || !attack.Attack(requester, target))
        {
            reply("未能发起普通攻击：攻击条件未满足，请检查目标和自身状态。");
            return false;
        }
        SET_AI_VALUE(ObjectGuid, "attack target", target->GetObjectGuid());
        reply("附近没有存活坦克，已按普通攻击处理，目标：" + std::string(target->GetName()) + "。");
        return true;
    }

    PullStrategy* strategy = PullStrategy::Get(ai);
    if (!strategy)
    {
        reply("未执行：当前没有可用的拉怪策略，请向具备拉怪能力的坦克下令。");
        return false;
    }

    // A new pull request clears only stale combat flags (in combat, no victim, no
    // attacker) so a leftover flag cannot force the pickup path or keep the party in
    // "waiting-existing-party-combat" for the rest of the instance.
    ClearStalePartyCombat(bot);

    const float maxPullDistance = sPlayerbotAIConfig.reactDistance * 3;
    const float distanceToPullTarget = target->GetDistance(ai->GetBot());
    if (distanceToPullTarget > maxPullDistance)
    {
        if (manual) reply("未执行：目标距离过远，超出拉怪指令允许的范围。");
        else ai->TellPlayerNoFacing(requester,BOT_TEXT("The target is too far away"));
        return false;
    }

    if (!AttackersValue::IsValid(target, bot, nullptr, false))
    {
        if (manual) reply("未执行：目标不满足可攻击条件，无法拉怪。");
        else ai->TellPlayerNoFacing(requester,BOT_TEXT("The target can't be pulled"));
        return false;
    }

    if (IsTankCombatPickup(ai))
    {
        bool const pickedUp = ExecuteTankCombatPickup(ai, target, requester);
        reply(pickedUp ? "队伍已在战斗，已转为接怪，目标：" + std::string(target->GetName()) + "。"
            : "队伍已在战斗，但本次接怪未成功执行。");
        return pickedUp;
    }

    if (manual) strategy->BeginFeedback(requester, target);
    if (!ai::dpsfsm::CanRequestPreparedPull(ai, target))
    {
        if (manual) strategy->ClearFeedback();
        return false;
    }

    // [2026-10-20 站长口径] 拉怪策略自己找"能拉到的位置"：LOS/距离检查不过时不再原地拒绝，
    //   坦克在周围环形采样找有视线的点，走过去下一 tick 再拉。
    Map* map = bot->GetMap();
    float const bx = bot->GetPositionX(), by = bot->GetPositionY(), bz = bot->GetPositionZ();
    float const tx = target->GetPositionX(), ty = target->GetPositionY(), tz = target->GetPositionZ();
    auto findPullSpot = [&](float radius) -> bool
    {
        for (int i = 0; i < 12; ++i)
        {
            float const ang = float(i) * M_PI_F / 6.0f;
            float const px = bx + radius * cosf(ang);
            float const py = by + radius * sinf(ang);
            float const pz = map->GetHeight(px, py, bz + 2.0f);
            if (pz < -1000.0f)
                continue;
            if (!map->IsInLineOfSight(px, py, pz + 1.5f, tx, ty, tz + 1.0f, false))
                continue;
            bot->GetMotionMaster()->MovePoint(0, px, py, pz, FORCED_MOVEMENT_RUN);
            return true;
        }
        return false;
    };

    if (!PossibleAttackTargetsValue::CanReachTarget(target, bot) || !strategy->CanDoPullAction(target))
    {
        for (float r : {3.0f, 5.0f, 8.0f, 12.0f})
            if (findPullSpot(r))
            {
                reply("已请求移动寻找起手位置；当前无法直接起手。本次尚未进入拉怪队列，到位后请重发 pull。");
                if (manual) strategy->ClearFeedback();
                return true;
            }

        // [2026-10-20 站长口径] 四个半径都找不到能拉的位置：用 mmap 寻路继续往怪身上走，
        //   走到进近战范围为止；返回 true 表示本 tick 已处理（在移动），下一 tick 重新判定。
        bot->GetMotionMaster()->MovePoint(0, tx, ty, tz, FORCED_MOVEMENT_RUN);
        reply("未找到可直接起手的位置，已请求向目标寻路。本次尚未进入拉怪队列，到位后请重发 pull。");
        if (manual) strategy->ClearFeedback();
        return true;
    }

    //Set position to return to after pulling.
    PositionMap& posMap = AI_VALUE(PositionMap&, "position");
    PositionEntry pullPosition = posMap["pull"];

    pullPosition.Set(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), bot->GetMapId());
    posMap["pull"] = pullPosition;

    strategy->RequestPull(target);
    strategy->ReportStatus("已接收拉怪指令，正在准备起手。");
    bot->GetMotionMaster()->Clear(false);
    bot->clearUnitState(UNIT_STAT_FOLLOW | UNIT_STAT_CHASE);
    ai->StopMoving();

    // Force change combat state to have a faster reaction time
    ai->OnCombatStarted();

    return true;
}

Unit* PullMyTargetAction::GetTarget(Event& event)
{
    Unit* target = nullptr;

    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
    if (event.getSource() == "attack anything")
    {
        ObjectGuid guid = event.getObject();
        target = ai->GetCreature(guid);
    }
    else if (requester)
    {
        target = ai->GetUnit(requester->GetSelectionGuid());
    }

    return target;
}

Unit* PullRTITargetAction::GetTarget(Event& event)
{
    return ai->GetUnit(AI_VALUE(ObjectGuid, "rti target"));
}

bool PullStartAction::Execute(Event& event)
{
    // Actions are cached: a previous form change must not delay a later pull
    // whose opening stance is already ready.
    SetDuration(sPlayerbotAIConfig.reactDelay);
    if (IsTankCombatPickup(ai))
    {
        PullStrategy* pull = PullStrategy::Get(ai);
        return ExecuteTankCombatPickup(ai, pull ? pull->GetTarget() : nullptr,
            event.getOwner() ? event.getOwner() : GetMaster());
    }
    bool result = false;
    PullStrategy* strategy = PullStrategy::Get(ai);
    if (strategy)
    {
        Unit* target = strategy->GetTarget();
        // Maintain the opening stance independently of distance. Reach uses
        // the selected ranged spell; an already-bear pull has no form pre-action.
        if (target)
        {
            if (strategy->GetPreActionName().empty())
                result = true;
            else
            {
                result = ai->DoSpecificAction(strategy->GetPreActionName(), event, true);
                strategy->ReportStatus(result ? "已执行起手前的姿态或形态准备。"
                    : "暂未起手：起手前的姿态或形态准备尚未完成。");
                if(result)
                    SetDuration(3000);
            }

            // Save the original reaction once; retries must not overwrite it with PASSIVE.
            Pet* pet = bot->GetPet();
            if (pet && !strategy->HasSavedPetReactState())
            {
                UnitAI* creatureAI = ((Creature*)pet)->AI();
                if (creatureAI)
                {
                    strategy->SetPetReactState(creatureAI->GetReactState());
                    creatureAI->SetReactState(REACT_PASSIVE);
                }
            }

            strategy->TracePull(PullStrategy::TRACE_START_ACTION, target, result, 0);
            // Keep the admitted opening pending until its spell actually succeeds.
            // A transient cast failure must retain both the trigger and cast permission.
        }
    }

    return result;
}


PullAction::PullAction(PlayerbotAI* ai, std::string name) : CastSpellAction(ai, name)
{
    InitPullAction();
}

bool PullAction::Execute(Event& event)
{
    if (IsTankCombatPickup(ai))
    {
        PullStrategy* pull = PullStrategy::Get(ai);
        return ExecuteTankCombatPickup(ai, pull ? pull->GetTarget() : nullptr,
            event.getOwner() ? event.getOwner() : GetMaster());
    }
    InitPullAction();

    PullStrategy* strategy = PullStrategy::Get(ai);
    if (strategy && strategy->IsCloseBossPull())
    {
        Unit* target = strategy->GetTarget();
        if (!target || !ai::dpsfsm::CanExecutePreparedPull(ai, target)) return false;
        if (bot->GetDistance(target) > strategy->GetRange() || !bot->IsWithinLOSInMap(target, true))
        {
            ReachPullAction reach(ai);
            return reach.Execute(event);
        }
        SET_AI_VALUE(ObjectGuid, "current target", target->GetObjectGuid());
        std::string const action = strategy->GetPullActionName();
        bool pulled = false;
        if (action != "melee")
        {
            // Charge is instant and may start while approaching; cast-time skills stop near the boss.
            if (action != "charge") ai->StopMoving();
            pulled = ai->DoSpecificAction(action, event, true);
        }
        if (!pulled && bot->CanReachWithMeleeAttack(target))
        {
            class CloseAttack : public AttackAction
            {
            public: CloseAttack(PlayerbotAI* ai, Unit* target) : AttackAction(ai, "boss close pull"), target(target) {}
            protected: Unit* GetTarget() override { return target; }
            private: Unit* target;
            } attack(ai, target);
            pulled = attack.Execute(event);
        }
        strategy->TracePull(PullStrategy::TRACE_ACTION, target, pulled);
        if (pulled)
        {
            // The next combat tick owns threat and short backsteps, never a return to the ranged origin.
            strategy->OnPullStarted();
            PositionMap& positions = AI_VALUE(PositionMap&, "position");
            positions.erase("pull");
            sLog.outError("[BOSS-CLOSE-PULL] bot=%u entry=%u action=%s range=%.2f",
                bot->GetGUIDLow(), target->GetEntry(), action.c_str(), bot->GetDistance(target));
            return true;
        }
        // A currently unusable ranged skill must not strand the tank at its minimum range.
        bool const reaching = ai->DoSpecificAction("reach melee", event, true);
        strategy->ReportStatus(reaching
            ? "起手动作未成功，已请求继续接近目标进入近战范围。"
            : "暂未起手：起手动作和近战接近均未成功执行。");
        return reaching;
    }
    if (strategy)
    {
        Unit* target = strategy->GetTarget();
        strategy->TracePull(PullStrategy::TRACE_EXECUTE, target);
        if (target)
        {
            // Check if we are on pull range
            const float distanceToTarget = target->GetDistance(bot);
            if (distanceToTarget <= strategy->GetRange())
            {
                if (sServerFacade.isMoving(bot))
                {
                    // Force stop
                    strategy->TracePull(PullStrategy::TRACE_EXIT, target, 0, 1);
                    ai->StopMoving();
                    strategy->ReportStatus("已到起手范围，正在停步，停稳后再施放技能。");
                    strategy->RequestPull(target, false);
                    return false;
                }

                std::string actionName = strategy->GetPullActionName();

                // Admission remains live until the native action, not just RequestPull.
                if (!ai::dpsfsm::CanExecutePreparedPull(ai, target))
                    return false;
                SET_AI_VALUE(ObjectGuid, "current target", GetTarget()->GetObjectGuid());
                uint64 const primaryCall = ai->TracePullAdmission("native-primary-call", target);
                bool pulled = ai->DoSpecificAction(actionName, event, true);
                ai->TracePullAdmission("native-primary-result", target, int(pulled), primaryCall);
                strategy->TracePull(PullStrategy::TRACE_ACTION, target, pulled);
            // [2026-11-03 站长口径·更正] 起手按序：throw 放不出来 ⇒ 回退 shoot（要有远程武器）
            if (!pulled && strategy->GetPullActionName() != "shoot" &&
                ai->GetBot()->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_RANGED))
            {
                // A failed primary can change resources, GCD or combat state.
                if (!ai::dpsfsm::CanExecutePreparedPull(ai, target))
                    return false;
                uint64 const shootCall = ai->TracePullAdmission("native-shoot-call", target);
                pulled = ai->DoSpecificAction("shoot", event, true);
                ai->TracePullAdmission("native-shoot-result", target, int(pulled), shootCall);
                strategy->TracePull(PullStrategy::TRACE_FALLBACK, target, pulled);
            }
            if (pulled)
                {
                    strategy->RequestPull(target); //extend pull timer to walk back.
                    strategy->OnPullStarted(); // Acknowledge only the successful primary or shoot fallback.
                    return true;
                }
                else
                {
                    strategy->ReportStatus("本次起手技能未成功执行，保留拉怪请求等待重试。");
                    return false;
                }
            }
            else
            {
                strategy->TracePull(PullStrategy::TRACE_EXIT, target, 0, 2);
                // Retry the reach pull action
                strategy->ReportStatus("暂未起手：目标超出起手射程，需要继续接近。");
                strategy->RequestPull(target, false);
            }
        }
        else
            strategy->TracePull(PullStrategy::TRACE_EXIT, nullptr, 0, 3);
    }

    return false;
}

namespace
{
    // Check the real shoot action against the pull target, without changing current target.
    class PullTargetShootAction : public CastShootAction
    {
    public:
        PullTargetShootAction(PlayerbotAI* ai, Unit* target) : CastShootAction(ai), pullTarget(target) {}
    protected:
        Unit* GetTarget() override { return pullTarget; }
    private:
        Unit* pullTarget;
    };
}

bool PullAction::isUseful()
{
    PullStrategy* strategy = PullStrategy::Get(ai);
    if (strategy && strategy->IsCloseBossPull())
    {
        Unit* target = strategy->GetTarget();
        return target && target->IsAlive() && target->IsInWorld() && target->IsInMap(bot)
            && strategy->IsPullPendingToStart();
    }
    return CastSpellAction::isUseful();
}

bool PullAction::isPossible()
{
    PullStrategy* close = PullStrategy::Get(ai);
    if (close && close->IsCloseBossPull())
    {
        Unit* target = close->GetTarget();
        return target && target->IsAlive() && target->IsInWorld() && target->IsInMap(bot);
    }
    if (IsTankCombatPickup(ai))
    {
        PullStrategy* pull = PullStrategy::Get(ai);
        Unit* target = pull ? pull->GetTarget() : nullptr;
        return target && target->IsAlive() && target->IsInWorld() && target->IsInMap(bot);
    }
    InitPullAction();

    PullStrategy* strategy = PullStrategy::Get(ai);
    if (strategy)
    {
        std::string spellName = strategy->GetSpellName();
        Unit* target = strategy->GetTarget();
        if (!spellName.empty() && target)
        {
            SpellCastResult checkResult = SPELL_CAST_OK;
            bool const possible = ai->CanCastSpell(spellName, target, true, nullptr, true,
                false, false, &checkResult); // Same single call and defaults; expose its result.
            strategy->TracePull(PullStrategy::TRACE_POSSIBLE, target, possible, int(checkResult));
            if (!possible)
            {
                // Execute already tries shoot after a failed non-shoot primary action.
                // Its admission must admit that same fallback only when genuinely possible.
                if (strategy->GetPullActionName() != "shoot" &&
                    bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_RANGED))
                {
                    PullTargetShootAction shoot(ai, target);
                    bool const fallbackPossible = shoot.isPossible();
                    strategy->TracePull(PullStrategy::TRACE_FALLBACK_POSSIBLE, target, fallbackPossible);
                    if (!fallbackPossible)
                        strategy->ReportStatus("暂未起手：" + PullCastWaitReason(checkResult) + "，备用射击也暂不可用。");
                    return fallbackPossible;
                }
                strategy->ReportStatus("暂未起手：" + PullCastWaitReason(checkResult) + "。");
                return false;
            }
        }
        else
            strategy->TracePull(PullStrategy::TRACE_POSSIBLE, target, 1, -1);
    }

    return true;
}

void PullAction::InitPullAction()
{
    // Get the pull action spell name from the strategy
    PullStrategy* strategy = PullStrategy::Get(ai);
    if (strategy)
    {
        std::string spellName = strategy->GetSpellName();
        if (!spellName.empty())
        {
            SetSpellName(spellName);

            float spellRange;
            if (ai->GetSpellRange(spellName, &spellRange))
            {
                range = spellRange;
            }
        }
    }
}

bool PullEndAction::Execute(Event& event)
{
    PullStrategy* strategy = PullStrategy::Get(ai);
    if (strategy)
    {
        // Restore the pet react state
        Pet* pet = bot->GetPet();
        if (pet)
        {
            UnitAI* creatureAI = ((Creature*)pet)->AI();
            if (creatureAI)
            {
                creatureAI->SetReactState(strategy->GetPetReactState());
                Unit* target = ai->GetUnit(AI_VALUE(ObjectGuid, "current target"));
                if (creatureAI->GetReactState() != REACT_PASSIVE && target)
                    creatureAI->AttackStart(target);
            }
        }

        // Remove the saved pull position
        AiObjectContext* context = ai->GetAiObjectContext();
        PositionMap& posMap = AI_VALUE(PositionMap&, "position");
        PositionEntry stayPosition = posMap["pull"];
        if (stayPosition.isSet())
        {
            posMap.erase("pull");
        }

        strategy->OnPullEnded();
        return true;
    }

    return false;
}
