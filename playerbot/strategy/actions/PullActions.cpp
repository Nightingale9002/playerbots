
#include "playerbot/playerbot.h"
#include "playerbot/strategy/generic/PullStrategy.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/strategy/values/AttackersValue.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "playerbot/strategy/values/PossibleTargetsValue.h"
#include "PullActions.h"
#include "AttackAction.h"
#include "playerbot/strategy/values/PositionValue.h"
#include "ReachTargetActions.h"
#include "PositionAction.h"
#include "MotionGenerators/TargetedMovementGenerator.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "Movement/MoveSpline.h"
#include "playerbot/TankPullPolicy.h"
#include "playerbot/TankPullHealer.h"
#include "playerbot/strategy/TankSplit.h"
#include "playerbot/encounters/alar/alar.h"
#include "playerbot/CombatMovementState.h"
#include "playerbot/EncounterCombat.h"
#include "playerbot/EncounterPullCountdown.h"

using namespace ai;

namespace
{
    // The FSM advances pull phases explicitly. Executing a known leaf must not
    // enqueue an ActionNode continuer in an ordinary engine.
    bool ExecutePullLeaf(PlayerbotAI* ai, std::string const& name, Event& event)
    {
        Action* action = ai->GetAiObjectContext()->GetAction(name);
        if (!action)
            return false;
        action->SetReaction(false);
        if (!action->isUseful() || !action->isPossible())
            return false;
        action->MakeVerbose(event.getOwner() != nullptr);
        ai->SetLastEvent(event);
        if (!action->Execute(event))
            return false;
        ai->SetActionDuration(action);
        return true;
    }

    // [2026-11-23 站长口径] **开怪距离整体压低 2 码**。
    //   熊的 `faerie fire (feral)` 上限贴着"安全拉怪距离"，站在上限上时一旦附近找不到
    //   合法落点就会原地重试（"寻路过去然后停下"）。与其在边界上碰运气，不如统一提前
    //   2 码进入射程：预检阈值 = `maxRange - 2`，落点上限也提前 2 码，两边同一口径。
    //   需要更贴身/更远时只改这一个常量（1.0 / 3.0）即可。
    constexpr float kPullRangeShorten = 2.0f;

    float PullMaxDistance(float minimum, float maximum)
    {
        return std::max(minimum, maximum - kPullRangeShorten);
    }

    bool PullFallsBackToAttack(PlayerbotAI* ai)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        return bot && !ai->IsTank(bot) && !ai->IsHeal(bot);
    }

    // Al'ar always lands on platform one. Keep the pull order on its
    // receiver, but let a ready raid member tag the patrol from their post.
    bool TagAlarFromPost(Player* tank, Unit* target)
    {
        if (!tank->GetGroup() || alar::OpeningTank(tank, target) != tank) return false;
        for (GroupReference* ref = tank->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* p = ref->getSource();
            if (!p || p == tank || p->isRealPlayer() || !p->IsAlive() || !p->IsInWorld()
                || !p->IsInMap(tank) || p->IsGameMaster() || p->HasCharmer() || p->IsInCombat()
                || p->IsMoving() || p->IsNonMeleeSpellCasted(false, false, true)
                || PlayerbotAI::IsHeal(p) || !p->CanAttack(target)) continue;
            PlayerbotAI* helper = p->GetPlayerbotAI();
            if (!helper || helper->SkillIssuedThisTick()) continue;
            char const* tag = nullptr;
            switch (p->getClass())
            {
                case CLASS_HUNTER: tag = "arcane shot"; break;
                case CLASS_DRUID:
                    if (PlayerbotAI::IsTank(p)) tag = "faerie fire (feral)";
                    else if (!helper->IsMelee(p)) tag = "moonfire";
                    else continue;
                    break;
                case CLASS_WARLOCK: tag = "curse of agony"; break;
                case CLASS_PRIEST: tag = "shadow word: pain"; break;
                case CLASS_MAGE: tag = "ice lance"; break;
                default: continue;
            }
            float hi = 0.f, lo = 0.f;
            if (!helper->GetSpellRange(tag, &hi, &lo, target)) continue;
            float const d2 = p->GetDistance(target, true, DIST_CALC_NONE);
            if (d2 > hi*hi || d2 < lo*lo || !p->IsWithinLOSInMap(target, true)
                || !alar::ReadyForCheck(p, target, false)) continue;
            if (!p->HasInArc(target)) sServerFacade.SetFacingTo(p, target);
            if (helper->CanCastSpell(tag, target, 0) && helper->CastSpell(tag, target)) return true;
        }
        return false;
    }

    bool NeedsPullPosition(PlayerbotAI* ai, PullStrategy* pull, Unit* target)
    {
        if (!target)
            return false;
        Player* bot = ai->GetBot();
        if (!bot->IsWithinLOSInMap(target, true))
            return true;
        if (pull->GetOpeningMode() == PullStrategy::OpeningMode::Push || pull->GetPullActionName() == "melee"
            || pull->UsesMeleeFallback(target))
            return !bot->CanReachWithMeleeAttack(target);
        if (pull->IsCloseBossPull(target) && !alar::OpeningTank(bot, target))
            return bot->GetDistance(target) > pull->GetRange();

        float maximum = 0.0f, minimum = 0.0f;
        if (!ai->GetSpellRange(pull->GetSpellName(), &maximum, &minimum, target) || maximum <= 0.0f)
            return bot->GetDistance(target) > pull->GetRange();

        // With a target, GetSpellRange already includes combat reach, as Spell::CheckRange expects.
        float const distanceSq = bot->GetDistance(target, true, DIST_CALC_NONE);
        float const effective = PullMaxDistance(minimum, maximum);
        return distanceSq > effective * effective || distanceSq < minimum * minimum;
    }
}

bool ReachPullAction::isUseful()
{
    PullStrategy* pull = PullStrategy::Get(ai);
    if (pull) pull->RecordPlayerPullbackPath();
    Unit* target = pull ? pull->GetTarget() : nullptr;
    if (!target || !target->IsAlive() || !bot->IsInMap(target) || !pull->IsPullPendingToStart()
        || pull->GetManualPullFailure() || (IsTankCombatPickup(ai) && !pull->HasPendingPlayerOpening())
        || (!pull->HasPendingManualPull() && ai->HasStrategy("stay", ai->GetState()))
        || bot->IsNonMeleeSpellCasted(true, false, true))
        return false;
    // Form preparation and movement are separate prerequisites. A not-yet-ready
    // opening spell must not make its own reach prerequisite unusable.
    return NeedsPullPosition(ai, pull, target);
}

bool ReachPullAction::Execute(Event& event)
{
    PullStrategy* pull = PullStrategy::Get(ai);
    if (pull) pull->RecordPlayerPullbackPath();
    if (pull && !pull->RefreshManualPullOpener()) return false;
    Unit* target = pull ? pull->GetTarget() : nullptr;
    if (!target) return false;
    bool const push = pull->GetOpeningMode() == PullStrategy::OpeningMode::Push;
    bool const meleeFallback = pull->UsesMeleeFallback(target);
    bool const melee = push || pull->GetPullActionName() == "melee" || meleeFallback;
    float maximum = melee ? 0.0f : pull->GetRange();
    float minimum = 0.0f, spellMaximum = 0.0f;
    bool const explicitOpening = pull->GetOpeningMode() != PullStrategy::OpeningMode::Automatic;
    bool const spellRange = !melee && !pull->IsCloseBossPull()
        && ai->GetSpellRange(pull->GetSpellName(), &spellMaximum, &minimum, target) && spellMaximum > 0.0f;
    if (spellRange) maximum = spellMaximum;
    // Normal ranged openings retain their spell range. Inside a nonzero minimum
    // range, approach for a melee opener with the native zero-gap chase.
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
    bool const closeBoss = pull->IsCloseBossPull();
    if ((explicitOpening || closeBoss) && !ai::dpsfsm::CanExecutePreparedPull(ai,target))
        return trace("prep-pending",false);
    // Al'ar patrols above the gallery. Wait on the first lip for a legal
    // shot instead of re-planning a route to its changing airborne position.
    if (alar::OpeningTank(bot, target)) return !alar::ReadyForCheck(bot, target, true);
    if (!isUseful() || !ai->CanMove()) return trace("movement-disabled",false);
    float const aim = spellRange ? PullMaxDistance(minimum, maximum) : maximum;
    // GetSpellRange(target) and native chase both include the two combat reaches.
    // A fallback GetDistance(target) instead measures between bounding radii.
    float const centerRange = spellRange ? aim : aim + bot->GetObjectBoundingRadius() + target->GetObjectBoundingRadius();
    float const chaseGap = melee ? 0.0f : std::max(0.0f, centerRange - bot->GetCombinedCombatReach(target, false));
    bool const tooFar = !melee && bot->GetDistance(target, true, DIST_CALC_NONE) > centerRange * centerRange;
    auto& motion = *bot->GetMotionMaster();
    if (push && bot->getClass() == CLASS_DRUID)
    {
        std::string const preAction = pull->GetPreActionName();
        if (!preAction.empty())
            return ExecutePullLeaf(ai, preAction, event);
    }
    bool const chasing = motion.GetCurrentMovementGeneratorType() == CHASE_MOTION_TYPE;
    ChaseMovementGenerator const* chase = chasing
        ? static_cast<ChaseMovementGenerator const*>(motion.GetCurrent()) : nullptr;
    bool const reusableChase = chase
        && sServerFacade.GetChaseTarget(bot) == target
        && !chase->IsCombat() && chase->GetOffset() == chaseGap && chase->GetAngle() == 0.0f;
    if (pull->IsManualPullMoving() && ((!tooFar && !meleeFallback && !chasing) || reusableChase))
        return true;

    // [2026-11-25 站长口径] 起手位接近**参考生物追击**：直接 `MoveChase()`。
    //   追击生成器自己持续跟随目标（只在必需时重算路径），不像"每 tick 求一个点再
    //   MoveTo"那样把移动包刷成一帧一个（观感"鬼畜"）。
    //   已经在追这一只 ⇒ 直接返回，绝不重发。
    MotionMaster::MovementScope owner(motion, pull->HasPendingManualPull()
        ? MovementOwner::ManualPull : MovementOwner::Opening);
    if (reusableChase && !bot->movespline->Finalized())
        return true;
    if (!motion.CanChangeMovement())
    {
        if (pull->HasPendingManualPull())
        {
            pull->ReportStatus("暂未移动：当前移动由其他动作占用。");
            pull->ReportManualPullSpellFailure(pull->GetSpellName(), target, SPELL_CAST_OK, -1,
                "当前移动由其他动作占用");
        }
        return trace("movement-disabled", false);
    }
    // A gap closer can shorten the approach, but its range, cooldown or form
    // must never become a prerequisite for walking into melee.
    if (push && (bot->getClass() == CLASS_WARRIOR || bot->getClass() == CLASS_DRUID))
    {
        std::string const spell = pull->GetSpellName();
        uint32 const previousSpline = bot->movespline->GetId();
        if (ai->CanCastSpell(spell, target, 0) && ai->CastSpell(spell, target)
            && !bot->movespline->Finalized() && bot->movespline->GetId() != previousSpline)
        {
            if (pull->HasPendingManualPull())
                pull->SetManualPullMovement(bot->movespline->GetId());
            pull->RecordPlayerPullbackPath();
            return true;
        }
    }
    if (!melee && !tooFar && !bot->IsWithinLOSInMap(target, true))
    {
        float x = 0.0f, y = 0.0f, z = 0.0f;
        char const* failure = nullptr;
        if (partypos::FindNearbyCastPosition(bot, target, minimum,
            spellRange ? PullMaxDistance(minimum, maximum) : maximum, x, y, z, &failure))
        {
            uint32 const oldSpline = bot->movespline->GetId();
            bool const moved = MoveTo(bot->GetMapId(), x, y, z);
            if (pull->HasPendingManualPull() && moved && !bot->movespline->Finalized()
                && bot->movespline->GetId() != oldSpline)
            {
                pull->SetManualPullMovement(bot->movespline->GetId());
                pull->RecordPlayerPullbackPath();
            }
            return trace("recover-los", moved);
        }
        // No local cast position. Let chase resolve LOS along the approach.
        // Native chase still follows its navmesh route and only cuts it where
        // both the opening range and target LOS are satisfied.
    }
    uint32 const oldSpline = bot->movespline->GetId();
    // Chase expects an angle relative to the target's orientation. Zero keeps
    // the current approach side; a world bearing can select the far side of a
    // wall or ledge even when the near side is a valid ranged opening point.
    // The opening target is not a native attack victim until the opener lands.
    motion.MoveChase(target, chaseGap, 0.0f, false, false, false);
    pull->RecordPlayerPullbackPath();
    if (pull->HasPendingManualPull() && !bot->movespline->Finalized()
        && bot->movespline->GetId() != oldSpline)
        pull->SetManualPullMovement(bot->movespline->GetId());
    bool const moving = !bot->movespline->Finalized();
    if (pull->HasPendingManualPull() && !moving)
        pull->ReportManualPullSpellFailure(pull->GetSpellName(), target, SPELL_CAST_OK, -1,
            "原生追击暂未生成移动路线");
    return trace("move-result", moving);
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

bool ai::ExecuteTankCombatPickup(PlayerbotAI* ai, Unit* target, Player* requester, bool manualOrder)
{
    // IsTankCombatPickup now requires a victim or an attacker on the tank or a group
    // member, so a stale combat flag alone is rejected here and never ends the
    // pending pull: the prepared path keeps running on the following ticks.
    // [2026-12-10 站长口径] 目标自己已经进战斗也算接怪（不再走开怪），由坦克正常建立仇恨。
    bool const engagedTarget = target && target->IsInCombat();
    if (!(IsTankCombatPickup(ai) || engagedTarget) || !target || !target->IsAlive()
        || !target->IsInWorld() || !target->IsInMap(ai->GetBot()))
        return false;
    // Release the ranged opener's multiplier, return position and pet state.
    PullStrategy* pull = PullStrategy::Get(ai);
    if (pull && pull->IsPlayerPullback())
    {
        // The group can engage while this opener is still being prepared.
        // Continue the requested return instead of changing it into a chase.
        pull->OnPullStarted();
        tankorders::MarkPullOrigin(ai->GetBot());
        return true;
    }
    bool const manualTarget = pull && (pull->IsManualPullTarget(target)
        || manualOrder);
    bool const playerPull = pull && pull->IsPlayerRangedPullTarget(target);
    bool const playerPush = pull && pull->IsPlayerPushTarget(target);
    PullEndAction end(ai);
    Event event;
    end.Execute(event);
    if (manualTarget)
        pull->AllowManualPull(target, (playerPull || playerPush) ? requester : nullptr,
            playerPull ? PullStrategy::OpeningMode::Ranged
                       : playerPush ? PullStrategy::OpeningMode::Push : PullStrategy::OpeningMode::Automatic);
    class PickupAttack : public AttackAction
    {
    public:
        explicit PickupAttack(PlayerbotAI* ai) : AttackAction(ai, "tank combat pickup") {}
        using AttackAction::Attack;
    } attack(ai);
    // This only selects/engages the target. The tank FSM chooses threat skills
    // and chase/range normally; it does not enter the ranged pull queue again.
    bool const attacked = attack.Attack(requester, target, manualTarget);
    if (!attacked && manualTarget) pull->ClearManualPull();
    return attacked;
}

namespace
{
    void SetPullEscort(PlayerbotAI* ai, Unit* target, Player* requester)
    {
        Player* bot = ai->GetBot();
        if (!requester || !bot->GetGroup()) return;
        Player* holder = bot;
        tanksplit::PullPlan plan;
        plan.puller = bot->GetObjectGuid();
        if (holder) plan.holder = holder->GetObjectGuid();
        plan.target = target->GetObjectGuid();
        plan.requester = requester->GetObjectGuid();
        plan.map = bot->GetMapId();
        plan.instance = bot->GetInstanceId();
        plan.at = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
        plan.started = true;
        auto const escort = tankpullhealer::Select(bot, holder);
        if (escort.healer) plan.healer = escort.healer->GetObjectGuid();
        plan.sharedHealer = escort.sharedHealer;
        // Wake tanks and marked controllers for the opening formation, never issue
        // a second attack order or move a player directly from this command.
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* peer = ref->getSource();
            if (peer && peer != bot && peer->IsInWorld() && peer->IsAlive() && peer->IsInMap(bot)
                && !peer->isRealPlayer() && peer->GetPlayerbotAI()
                && (PlayerbotAI::IsTank(peer) || PossibleAttackTargetsValue::OpeningMark(peer, target)))
                peer->GetPlayerbotAI()->WakeForManualCommand();
        }
        tanksplit::SetPullPlan(bot, plan);
    }
}

bool PullRequestAction::Execute(Event& event)
{
    ai->TracePullAdmission("pull-request-entry-generic");
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
    std::string const source = event.getSource();
    bool const push = source == "push" || source == "push rti";
    bool const ranged = source == "pull" || source == "pull rti";
    bool const manual = event.getOwner() && event.getOwner()->isRealPlayer()
        && (ranged || push || source == "do");
    bool const manualTank = manual && ai->IsTank(bot);
    Unit* target = GetTarget(event);
    if (manualTank && ranged && target && !event.getPullAssignee())
    {
        target = encounterpull::ResolveTarget(requester,target);
        if (!target)
        {
            ai->TellPlayerNoFacing(requester, "首领仍被放逐，附近没有可攻击的缚法者。");
            return false;
        }
    }
    if (manualTank && target && !event.getPullAssignee())
    {
        // pull/push share the tank roster and still have one opener for the selected target.
        auto const assignment = tankorders::Assign(bot, requester, target->GetObjectGuid(), push ? "push" : ranged ? "pull" : source,
            event.getCommandId(), event.getCommandPart(), false);
        if (!assignment.fresh) return true;
        if (!assignment.tank)
        {
            ai->TellPlayerNoFacing(requester, "命令未执行，请检查目标和坦克状态。");
            return false;
        }
        event.SetPullAssignment(assignment.tank->GetObjectGuid(), target->GetObjectGuid());
        if (assignment.tank != bot)
            return assignment.tank->GetPlayerbotAI()->DoSpecificAction(
                source == "pull rti" || source == "push rti" ? "pull rti target" : "pull my target", event, true);
    }
    if (manualTank && event.getPullAssignee() && event.getPullAssignee() != bot->GetObjectGuid()) return false;
    MotionMaster::MovementScope commandOwner(*bot->GetMotionMaster(), manualTank
        ? MovementOwner::ManualPull : MovementOwner::Combat);
    if (manual && (push || ranged) && !manualTank && !PullFallsBackToAttack(ai))
        return false;
    struct CommandReply
    {
        PlayerbotAI* ai;
        Player* requester;
        bool push;
        ObjectGuid target;
        uint64 commandId;
        uint32 commandPart;
        PullStrategy* strategy = nullptr;
        bool keepManualTarget = false;
        std::string text;
        ~CommandReply()
        {
            if (!requester) return;
            std::string const reason = strategy ? strategy->TakeFeedback() : "";
            if (strategy && !keepManualTarget) strategy->ClearManualPull();
            if (!keepManualTarget && ai) tankorders::Release(ai->GetBot(), target);
            if (keepManualTarget && commandId)
                tankorders::AcceptGather(ai->GetBot(), target, commandId, commandPart);
            if (!reason.empty())
                text += (text.empty() ? "" : " ") + reason;
            if (text.empty()) text = "本次拉怪未执行，请检查自身和目标状态。";
            // [2026-11-23] 每条手动 pull 命令都把"给玩家的原话"落一条日志：
            //   线上"命令卡住"时，这句话就是唯一能区分"为什么没动"的证据。
            sLog.outError("[PULLREPLY] bot=%s -> %s: %s",
                ai && ai->GetBot() ? ai->GetBot()->GetName() : "?", requester->GetName(), text.c_str());
            ai->TellPlayerNoFacing(requester, text,
                PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, true, false);
        }
    } response{ai, manualTank ? requester : nullptr, push, target ? target->GetObjectGuid() : ObjectGuid(),
        manualTank && (ranged || push) ? event.getCommandId() : 0, event.getCommandPart()};
    auto reply = [&](std::string const& text)
    {
        response.text = text;
    };

    if (!target)
    {
        if (manual) reply("未执行：没有可用目标，请先选中敌人或设置团队标记。");
        else ai->TellPlayerNoFacing(requester, "没有可用目标，请先选中敌人或设置团队标记。");
        return false;
    }

    if (!encountercombat::EntranceReady(bot,target))
    {
        reply("未执行：等全团存活并进到格鲁尔闸门内侧后再起手。");
        return false;
    }

    if (PullFallsBackToAttack(ai))
    {
        // DPS pull commands always use the ordinary attack path and stay silent.
        PullStrategy* pending = PullStrategy::Get(ai);
        if (pending && pending->HasTarget())
        {
            PullEndAction end(ai);
            end.Execute(event);
        }
        AttackAction attack(ai, "pull as attack");
        attack.MakeVerbose(false);
        if (!attack.AttackOrdered(requester, target))
        {
            reply("未能发起普通攻击：攻击条件未满足，请检查目标和自身状态。");
            return false;
        }
        return true;
    }

    PullStrategy* strategy = PullStrategy::Get(ai);
    if (!strategy)
    {
        reply("未执行：当前没有可用的拉怪策略，请向具备拉怪能力的坦克下令。");
        return false;
    }

    // An explicit pull may originate from a player closer to the mob than
    // the assigned tank. Only that visible, named unit may bypass the scan range.
    float const distanceToPullTarget = target->GetDistance(bot);
    bool const orderedPull = manualTank && ranged && target->IsInMap(bot) && requester->IsInMap(bot)
        && target->IsVisibleForOrDetect(requester, requester->GetCamera().GetBody(), true);
    bool const remoteOrder = orderedPull && !bot->IsWithinDistInMap(target,
        bot->GetVisibilityData().GetVisibilityDistanceFor(target));
    float const maxPullDistance = orderedPull ? std::sqrt(bot->GetDistance(target, true, DIST_CALC_NONE)) + CONTACT_DISTANCE
        : sPlayerbotAIConfig.reactDistance * 3;
    if (distanceToPullTarget > maxPullDistance)
    {
        if (manual) reply("未执行：目标距离过远，超出拉怪指令允许的范围。");
        else ai->TellPlayerNoFacing(requester, "目标距离过远，超出拉怪指令允许的范围。");
        return false;
    }

    if (push && alar::OpeningTank(bot, target))
    {
        reply("奥在空中巡逻，请用 pull 从一号台远程开怪。");
        return false;
    }
    bool const manualOpening = manualTank;
    // Validate the named target before AllowManualPull installs the order.
    // The explicit opening can engage idle ignore-threat targets and break control.
    char const* rejected = nullptr;
    if (!manualOpening)
    {
        if (!AttackersValue::IsValid(target, bot, nullptr, false)) rejected = "目标不满足可攻击条件";
    }
    else if (!PossibleTargetsValue::IsValid(target, bot, remoteOrder, true))
    {
        if (!target->IsInWorld() || !target->IsInMap(bot)) rejected = "目标不在当前地图或实例";
        else if (!target->IsAlive()) rejected = "目标已死亡";
        else if (!bot->CanAttack(target) || bot->IsFriend(target)) rejected = "目标当前不可攻击或为友方";
        else if (!remoteOrder && !target->IsVisibleForOrDetect(bot, bot->GetCamera().GetBody(), true))
            rejected = "坦克看不到目标，请靠近后重试";
        else rejected = "目标当前不可选中";
    }
    else if (!AttackersValue::IsValid(target, bot, nullptr, false, false))
        rejected = target->GetCombatManager().IsInEvadeMode() ? "目标正在闪避或归位" : "目标未通过敌对单位检查";
    else if (!PossibleAttackTargetsValue::IsPossibleTarget(target, bot, maxPullDistance, false, true))
    {
        if (PossibleAttackTargetsValue::IsImmuneToDamage(target, bot)) rejected = "目标当前免疫伤害";
        else if (!PossibleAttackTargetsValue::AllowsTarget(target, bot, true)) rejected = "目标受控制保护或遭遇分工限制";
        else if (!bot->IsWithinDistInMap(target, maxPullDistance)) rejected = "目标超出当前实例内的拉怪范围";
        else rejected = "目标归属或类型不允许拉怪";
    }
    if (rejected)
    {
        if (manual) reply(std::string("未执行：") + rejected + "（目标 " + std::to_string(target->GetEntry()) + "）。");
        else ai->TellPlayerNoFacing(requester, "目标不满足可攻击条件，无法拉怪。");
        return false;
    }

    // [2026-12-10 站长口径] **只有"还没进战斗"的目标才走开怪/接新怪**：
    //   目标已经进战斗（有 victim 或自己 IsInCombat）⇒ 退回接怪分支，按正常战斗建立仇恨；
    //   否则重复 pull 会把坦克继续按在开怪移动态，仇恨轮转被压住（实测战斗里重复 pull 坦克不出手）。
    bool const targetEngaged = target->IsInCombat() || target->GetVictim() != nullptr;
    // [2026-12-10 站长口径 v6] 战斗中 `pull` 一只**已经进战**的怪 = 让坦克拉住这只怪：
    //   ① **新命令覆盖旧命令**：先结束上一张开怪/回位（含回位计时与回位订单），
    //      否则坦克会被残留的 pullback 回位态/旧开怪队列拖走，根本不建仇恨；
    //   ② 绝不进开怪队列：已经进战的目标再"开怪"只会把坦克按在开怪移动态。
    if (manualTank && targetEngaged)
    {
        if (PullStrategy* pull = PullStrategy::Get(ai))
        {
            // [2026-12-12 站长口径] 新命令清理旧命令：`ClearManualPull()` 连同已接受未开完的
            //   旧开怪、残留回位态、进行中的 push 一起清；后面再按这条命令重新建立目标。
            pull->ClearManualPull();
            PullEndAction end(ai);
            end.Execute(event);
        }
        auto& st = ai::combatmovement::StateOf(bot);
        st.manualPullbackUntil = 0;
        st.manualPullbackSet = false;
        st.manualPullbackRecovering = false;
        st.manualPullbackHeld.clear();
        bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::ManualPullback);
        ai->Unmount();
        bool const pickedUp = ExecuteTankCombatPickup(ai, target, requester, manualTank);
        response.keepManualTarget = pickedUp;
        reply(pickedUp
            ? "目标已在战斗中，已改为拉住该目标：" + std::string(target->GetName()) + "。"
            : "接怪未成功执行。");
        return pickedUp;
    }
    if (manualTank)
    {
        // [2026-12-12 站长口径] 新命令清理旧命令：`pull`/`push` 一被接受就先清掉上一条手动指令
        //   （未开完的旧开怪、残留的 pullback 回位态、进行中的 push），再按本条命令建立目标。
        //   否则旧命令的移动状态会在下一 tick 把坦克往旧方向拖，这条命令看起来像没执行。
        strategy->ClearManualPull();
        PullEndAction end(ai);
        end.Execute(event);
        // Explicit opening replaces travel, just like an ordered attack. The
        // direct pull/push path does not run AttackAction's dismount step, so
        // mounted tanks otherwise retry form/seal preparation without progress.
        ai->Unmount();
        using OpeningMode = PullStrategy::OpeningMode;
        strategy->AllowManualPull(target, requester, push ? OpeningMode::Push
            : ranged ? OpeningMode::Ranged : OpeningMode::Automatic);
        response.strategy = strategy;
        if (ranged && strategy->GetPullActionName() != "melee")
        {
            float range = 0.0f;
            if (!ai->GetSpellRange(strategy->GetSpellName(), &range, nullptr, target) || range <= 0.0f)
            {
                reply("当前没有可用的起手技能。");
                return false;
            }
        }
    }
    if ((IsTankCombatPickup(ai) || targetEngaged) && !ranged && !push)
    {
        bool const pickedUp = ExecuteTankCombatPickup(ai, target, requester, manualTank);
        response.keepManualTarget = pickedUp;
        reply(pickedUp ? (targetEngaged && !IsTankCombatPickup(ai)
                ? "目标已在战斗中，已转为接怪，目标：" + std::string(target->GetName()) + "。"
                : "队伍已在战斗，已转为接怪，目标：" + std::string(target->GetName()) + "。")
            : "接怪未成功执行。");
        return pickedUp;
    }

    if (manualTank)
    {
        strategy->BeginFeedback(requester, target);
        response.strategy = strategy;
    }
    // Explicit openings use their own spell prerequisites, without waiting for
    // the autonomous route's full-party preparation acknowledgments.
    if (!strategy->IsPlayerRangedPullTarget(target) && !strategy->IsPlayerPushTarget(target)
        && !ai::dpsfsm::CanRequestPreparedPull(ai, target))
    {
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

    if (!manualTank && !alar::OpeningTank(bot, target) && (!PossibleAttackTargetsValue::CanReachTarget(target, bot)
        || !strategy->CanDoPullAction(target)))
    {
        // [2026-11-25 站长口径] **回执必须与实际状态一致**。
        //   这一支以前只做"移动去找有视线的起手位置"，却直接 `return true`（= 已处理），
        //   而 `RequestPull()` 从未被调用 ⇒ 拉怪队列里根本没有这次拉怪。上层/夹具把
        //   "已处理"当成"已提交"，之后一直等开战（熊坦克的起手是短距 faerie fire，
        //   最容易走到这一支：距离/视线不满足 ⇒ CanDoPullAction()=false）。
        //   现在两种结局都写清楚：
        //     · 起手技能**存在**、只是此刻距离/视线/姿态还不满足 ⇒ **真正入队**再移动，
        //       到位后由 pull 状态机（pull approach → pull action）自动起手，不再要求重发；
        //     · 起手技能**根本不可用**（没学会/没远程武器/没有近战起手）⇒ 不入队，
        //       返回 false（回执 = 未提交），不再骗上层。
        auto hasOpener = [&]() -> bool
        {
            std::string const opener = strategy->GetSpellName();
            if (opener.empty())
                return false;
            if (opener == "melee")
                return true;
            if (opener == "shoot" || opener == "throw")
                return bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_RANGED) != nullptr;
            return ai->HasSpell(opener);
        };
        if (!hasOpener())
        {
            reply("我没有可用的开怪技能，请检查技能和远程武器。");
            return false;
        }

        strategy->RequestPull(target);
        if (manualTank) SetPullEscort(ai, target, requester);
        response.keepManualTarget = true;
        // [2026-11-25 站长口径] 准备开怪 ⇒ 立刻停止吃喝（摘掉魔法点心光环并站起来）。
        ai::StopFoodDrink(bot);
        for (float r : {3.0f, 5.0f, 8.0f, 12.0f})
            if (findPullSpot(r))
            {
                reply("被挡住了，我换个位置再开怪。");
                return true;
            }

        // 四个半径都没找到能起手的位置：用 mmap 寻路继续往目标走。
        //   队列已经入好，同样不需要玩家重发。
        bot->GetMotionMaster()->MovePoint(0, tx, ty, tz, FORCED_MOVEMENT_RUN);
        reply("我先绕过去，到位后开怪。");
        return true;
    }

    // Preserve the original return point while moving to the opening range.
    PositionMap& posMap = AI_VALUE(PositionMap&, "position");
    if (strategy->GetOpeningMode() == PullStrategy::OpeningMode::Automatic)
        posMap["pull"].Set(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), bot->GetMapId());
    else
        posMap.erase("pull");

    strategy->RequestPull(target);
    if (manualTank) SetPullEscort(ai, target, requester);
    response.keepManualTarget = true;
    // [2026-11-25 站长口径] 准备开怪 ⇒ 立刻停止吃喝（摘光环 + 站起来）。
    ai::StopFoodDrink(bot);
    reply(push || strategy->GetPullActionName() == "melee" || strategy->UsesMeleeFallback(target) ? "我走到目标身边，近战接怪。" : manualTank && NeedsPullPosition(ai, strategy, target)
        ? "我先靠近一点，到位后远程开怪。"
        : "收到，我来开怪。");
    bot->GetMotionMaster()->Clear(false);
    bot->clearUnitState(UNIT_STAT_FOLLOW | UNIT_STAT_CHASE);
    ai->StopMoving();

    // Force change combat state to have a faster reaction time
    ai->OnCombatStarted();
    if (manualOpening)
    {
        ai->WakeForManualCommand();
        ai::SyncAssignedPullback(ai);
        PullAction opening(ai);
        (void)opening.Execute(event);
    }

    return true;
}

Unit* PullMyTargetAction::GetTarget(Event& event)
{
    if (event.hasPullTarget()) return ai->GetUnit(event.getPullTarget());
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
    return ai->GetUnit(event.getPullAssignee() ? event.getPullTarget() : AI_VALUE(ObjectGuid, "rti target"));
}

bool PullStartAction::Execute(Event& event)
{
    if (PullStrategy* pull = PullStrategy::Get(ai))
        if (!pull->RefreshManualPullOpener() || pull->GetManualPullFailure())
            return false;
    // Actions are cached: a previous form change must not delay a later pull
    // whose opening stance is already ready.
    SetDuration(sPlayerbotAIConfig.reactDelay);
    PullStrategy* pending = PullStrategy::Get(ai);
    if (IsTankCombatPickup(ai) && !(pending && pending->HasPendingPlayerOpening()))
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
            std::string const preAction = strategy->GetPreActionName();
            if (preAction.empty() || (strategy->GetOpeningMode() == PullStrategy::OpeningMode::Push
                && bot->getClass() != CLASS_DRUID))
                result = true;
            else
            {
                result = ExecutePullLeaf(ai, preAction, event);
                if (result && strategy->GetOpeningMode() == PullStrategy::OpeningMode::Automatic)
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
    PullStrategy* command = PullStrategy::Get(ai);
    if (command && !command->RefreshManualPullOpener()) return false;
    MotionMaster::MovementScope commandOwner(*bot->GetMotionMaster(), command && command->HasPendingManualPull()
        ? MovementOwner::ManualPull : MovementOwner::Opening);
    if (PullStrategy* pull = PullStrategy::Get(ai)) pull->RecordPlayerPullbackPath();
    if (PullStrategy* pull = PullStrategy::Get(ai))
        if (pull->GetManualPullFailure())
            return false;
    if (IsTankCombatPickup(ai) && !(command && command->HasPendingPlayerOpening()))
    {
        PullStrategy* pull = PullStrategy::Get(ai);
        return ExecuteTankCombatPickup(ai, pull ? pull->GetTarget() : nullptr,
            event.getOwner() ? event.getOwner() : GetMaster());
    }
    InitPullAction();

    PullStrategy* strategy = PullStrategy::Get(ai);
    if (strategy && strategy->GetOpeningMode() != PullStrategy::OpeningMode::Automatic)
    {
        Unit* target = strategy->GetTarget();
        if (!target || !strategy->IsPullPendingToStart() || !ai::dpsfsm::CanExecutePreparedPull(ai, target))
            return false;
        if (!ai::encountercombat::ChannelerPullReady(bot, target)) return false;
        if (alar::OpeningTank(bot, target) && !alar::ReadyForCheck(bot, target, true)) return false;
        bool const meleeFallback = strategy->UsesMeleeFallback(target);
        bool const melee = strategy->GetOpeningMode() == PullStrategy::OpeningMode::Push
            || strategy->GetPullActionName() == "melee" || meleeFallback;
        if (strategy->GetOpeningMode() == PullStrategy::OpeningMode::Push && bot->getClass() == CLASS_DRUID)
        {
            std::string const preAction = strategy->GetPreActionName();
            if (!preAction.empty())
                return ExecutePullLeaf(ai, preAction, event);
        }
        bool const outOfRange = NeedsPullPosition(ai, strategy, target);
        bool const assisted = outOfRange && !melee && target->GetEntry() == 19514
            && strategy->GetOpeningMode() == PullStrategy::OpeningMode::Ranged
            && !strategy->WaitForOpeningControllers(target) && TagAlarFromPost(bot, target);
        if (outOfRange && !assisted)
        {
            ReachPullAction reach(ai);
            return reach.Execute(event);
        }
        if (!outOfRange && strategy->WaitForOpeningControllers(target)) return false;
        if (melee && !bot->GetMotionMaster()->CanChangeMovement())
            return false;

        std::string const spell = strategy->GetSpellName();
        uint32 const spellId = context->GetValue<uint32>("spell id", spell)->Get();
        SpellEntry const* spellInfo = sServerFacade.LookupSpellInfo(spellId);
        bool needsStop = melee;
        if (spellInfo && !needsStop)
        {
            Spell probe(bot, spellInfo, false);
            needsStop = GetSpellCastTime(spellInfo, bot, &probe) > 0 || IsChanneledSpell(spellInfo);
        }
        if (!assisted && bot->IsMoving() && needsStop)
        {
            ai->StopMoving();
            if (bot->IsMoving())
                return false;
        }
        if (melee)
        {
            AttackAction attack(ai, meleeFallback ? "pull melee" : "push melee");
            if (!attack.AttackOrdered(event.getOwner() ? event.getOwner() : GetMaster(), target))
                return false;
            if (meleeFallback)
            {
                PositionMap& positions = AI_VALUE(PositionMap&, "position");
                positions["pull"].Set(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), bot->GetMapId());
            }
            strategy->RequestPull(target);
            strategy->OnPullStarted();
            tankorders::MarkPullOrigin(ai->GetBot());
            if (!meleeFallback || strategy->GetPullActionName() == "melee")
            {
                PullEndAction end(ai);
                end.Execute(event);
            }
            return true;
        }
        if (!bot->IsStandState())
            bot->SetStandState(UNIT_STAND_STATE_STAND);
        if (!assisted && !bot->HasInArc(target))
            sServerFacade.SetFacingTo(bot, target);
        if (!assisted && !ai->CastSpell(spell, target))
        {
            // Explicit pull/push bypass the action wrapper below. Preserve the
            // same failure evidence here instead of silently retrying forever.
            static thread_local std::map<uint32, uint32> lastFailure;
            uint32 const now = WorldTimer::getMSTime();
            uint32& last = lastFailure[bot->GetGUIDLow()];
            if (!last || WorldTimer::getMSTimeDiff(last, now) >= 2000)
            {
                last = now ? now : 1;
                uint32 const id = context->GetValue<uint32>("spell id", spell)->Get();
                SpellCastResult result = SPELL_CAST_OK;
                bool const canCast = id && ai->CanCastSpell(id, target, 0, false,
                    nullptr, false, false, false, &result);
                bool const area = ai::dpsfsm::CanStartDamageArea(bot, sServerFacade.LookupSpellInfo(id), target);
                strategy->ReportManualPullSpellFailure(spell, target, result, area);
                sLog.outError("[PULLWHY] %s opener=%s id=%u target=%u entry=%u dist=%.2f canCast=%u res=%d area=%u issued=%u moving=%u casting=%u los=%u mana=%d/%u",
                    bot->GetName(), spell.c_str(), id, target->GetGUIDLow(), target->GetEntry(),
                    bot->GetDistance(target), uint32(canCast), int(result), uint32(area),
                    uint32(ai->SkillIssuedThisTick()),
                    uint32(sServerFacade.isMoving(bot)), uint32(bot->IsNonMeleeSpellCasted(true, false, true)),
                    uint32(bot->IsWithinLOSInMap(target, true)), bot->GetPower(POWER_MANA), bot->GetMaxPower(POWER_MANA));
            }
            return false;
        }

        PositionMap& positions = AI_VALUE(PositionMap&, "position");
        bool const rangedOpening = strategy->GetOpeningMode() == PullStrategy::OpeningMode::Ranged;
        if (rangedOpening)
            positions["pull"].Set(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), bot->GetMapId());
        strategy->RequestPull(target);
        strategy->OnPullStarted();
        tankorders::MarkPullOrigin(ai->GetBot());
        if (!rangedOpening)
        {
            PullEndAction end(ai);
            end.Execute(event);
        }
        return true;
    }
    if (strategy && strategy->IsCloseBossPull())
    {
        Unit* target = strategy->GetTarget();
        if (!target || !ai::dpsfsm::CanExecutePreparedPull(ai, target)) return false;
        bool const platform = alar::OpeningTank(bot, target) != nullptr;
        if (platform && !alar::ReadyForCheck(bot, target, true)) return false;
        if (platform ? NeedsPullPosition(ai, strategy, target)
                     : bot->GetDistance(target) > strategy->GetRange() || !bot->IsWithinLOSInMap(target, true))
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
            pulled = ExecutePullLeaf(ai, action, event);
        }
        if (platform && !pulled) return false;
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
            tankorders::MarkPullOrigin(ai->GetBot());
            PositionMap& positions = AI_VALUE(PositionMap&, "position");
            positions.erase("pull");
            sLog.outError("[BOSS-CLOSE-PULL] bot=%u entry=%u action=%s range=%.2f",
                bot->GetGUIDLow(), target->GetEntry(), action.c_str(), bot->GetDistance(target));
            return true;
        }
        // A currently unusable ranged skill must not strand the tank at its minimum range.
        return ExecutePullLeaf(ai, "reach melee", event);
    }
    if (strategy)
    {
        Unit* target = strategy->GetTarget();
        strategy->TracePull(PullStrategy::TRACE_EXECUTE, target);
        if (target)
        {
            // Check if we are on pull range
            bool const manual = strategy->HasPendingManualPull();
            bool const atPullRange = manual ? !NeedsPullPosition(ai, strategy, target)
                : target->GetDistance(bot) <= strategy->GetRange();
            if (atPullRange)
            {
                if (manual && strategy->WaitForOpeningControllers(target)) return false;
                std::string const actionName = strategy->GetPullActionName();
                // Faerie Fire (Feral) is instant even with a follow spline active.
                // Keep the standstill prerequisite for pull spells with a cast time.
                bool const canPullMoving = manual && actionName == "faerie fire (feral)";
                if (sServerFacade.isMoving(bot) && !canPullMoving)
                {
                    // Force stop
                    strategy->TracePull(PullStrategy::TRACE_EXIT, target, 0, 1);
                    ai->StopMoving();
                    if (!manual)
                    {
                        strategy->RequestPull(target, false);
                        return false;
                    }
                    if (sServerFacade.isMoving(bot))
                        return false;
                }

                // Admission remains live until the native action, not just RequestPull.
                if (!ai::dpsfsm::CanExecutePreparedPull(ai, target))
                {
                    // [2026-11-23 站长口径] "已接收拉怪指令，正在准备起手"之后卡住 ⇒
                    //   这一句就是卡点：准备窗口不满足。以前这里静默 return false，
                    //   线上只能看到"没反应"。现在每 2 秒把各条判据原样打出来。
                    static std::map<uint32, uint32> s_lastBlock;
                    uint32 const nowMs = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
                    uint32& llast = s_lastBlock[bot->GetGUIDLow()];
                    if (!llast || WorldTimer::getMSTimeDiff(llast, nowMs) >= 2000)
                    {
                        llast = nowMs;
                        Group* grp = bot->GetGroup();
                        if (!bot->GetGroup() || !strategy->GetManualPullFailure())
                        {
                            sLog.outError("[PULLBLOCK] %s target=%s entry=%u dist=%.1f pending=%u "
                                "selfCombat=%u selfVictim=%u targetCombat=%u targetVictim=%u form=%u "
                                "prepActive=%u prepStage=%u group=%u reason=%s",
                                bot->GetName(), target->GetName(), target->GetEntry(), bot->GetDistance(target),
                                uint32(strategy->IsPullPendingToStart()),
                                uint32(bot->IsInCombat()), uint32(bot->GetVictim() != nullptr),
                                uint32(target->IsInCombat()), uint32(target->GetVictim() != nullptr),
                                uint32(bot->GetShapeshiftForm()),
                                uint32(ai::dpsfsm::PrepActiveOf(bot)), uint32(ai::dpsfsm::PrepStageOf(bot)),
                                grp ? grp->GetMembersCount() : 0,
                                strategy->GetManualPullFailure() ? strategy->GetManualPullFailure() : "-");
                        }
                    }
                    return false;
                }
                if (manual)
                {
                    if (!bot->IsStandState())
                        bot->SetStandState(UNIT_STAND_STATE_STAND);
                    if (!bot->HasInArc(target))
                        sServerFacade.SetFacingTo(bot, target);
                }
                SET_AI_VALUE(ObjectGuid, "current target", GetTarget()->GetObjectGuid());
                uint64 const primaryCall = ai->TracePullAdmission("native-primary-call", target);
                bool pulled = ExecutePullLeaf(ai, actionName, event);
                ai->TracePullAdmission("native-primary-result", target, int(pulled), primaryCall);
                strategy->TracePull(PullStrategy::TRACE_ACTION, target, pulled);
                // [2026-11-23] 起手失败必须留回执：以前这条路径 `return false` 是静默的，
                //   线上只看到"pull 命令没反应"，看不出是距离/视线/资源/施法被拒/移动中。
                //   （注：曾把原因归到"目标已有 faerie fire ⇒ isUseful 拒绝"，站长判定不成立，
                //    那条推测的"已起手"分支已撤掉，这里只加诊断。）
                if (!pulled)
                {
                    static std::map<uint32, uint32> s_lastOpenLog;
                    uint32 const nowMs = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
                    uint32& last = s_lastOpenLog[bot->GetGUIDLow()];
                    if (!last || WorldTimer::getMSTimeDiff(last, nowMs) >= 2000)
                    {
                        last = nowMs;
                        uint32 const spellId = context->GetValue<uint32>("spell id", actionName)->Get();
                        // [2026-11-23] 把"核心判不判这一发"也打出来：canCast=0 + res 直接给
                        //   出 SPELL_FAILED_* 码（形态/距离/视线/资源/沉默…），
                        //   canCast=1 却失败 ⇒ 是动作层判定（isUseful/isPossible），不是核心拒绝。
                        SpellCastResult res = SPELL_CAST_OK;
                        bool const canCast = spellId && ai->CanCastSpell(spellId, target, 0, false,
                            nullptr, false, false, false, &res);
                        sLog.outError("[PULLWHY] %s opener=%s id=%u 失败 target=%s entry=%u dist=%.1f "
                            "hasAura=%u canCast=%u res=%d moving=%u form=%u mana=%d/%u",
                            bot->GetName(), actionName.c_str(), spellId, target->GetName(), target->GetEntry(),
                            bot->GetDistance(target), uint32(ai->HasAura(actionName, target)),
                            uint32(canCast), int(res),
                            uint32(sServerFacade.isMoving(bot)),
                            uint32(bot->GetShapeshiftForm()), bot->GetPower(POWER_MANA),
                            bot->GetMaxPower(POWER_MANA));
                    }
                }

            // [2026-11-03 站长口径·更正] 起手按序：throw 放不出来 ⇒ 回退 shoot（要有远程武器）
            if (!pulled && strategy->GetPullActionName() != "shoot" &&
                ai->GetBot()->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_RANGED))
            {
                // A failed primary can change resources, GCD or combat state.
                if (!ai::dpsfsm::CanExecutePreparedPull(ai, target))
                    return false;
                uint64 const shootCall = ai->TracePullAdmission("native-shoot-call", target);
                pulled = ExecutePullLeaf(ai, "shoot", event);
                ai->TracePullAdmission("native-shoot-result", target, int(pulled), shootCall);
                strategy->TracePull(PullStrategy::TRACE_FALLBACK, target, pulled);
            }
            if (pulled)
                {
                    if (canPullMoving)
                        ai->StopMoving();
                    strategy->RequestPull(target); //extend pull timer to walk back.
                    strategy->OnPullStarted(); // Acknowledge only the successful primary or shoot fallback.
                    tankorders::MarkPullOrigin(ai->GetBot());
                    return true;
                }
                else
                {
                    return false;
                }
            }
            else
            {
                strategy->TracePull(PullStrategy::TRACE_EXIT, target, 0, 2);
                if (manual)
                {
                    ReachPullAction reach(ai);
                    return reach.Execute(event);
                }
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
    if (strategy && strategy->GetOpeningMode() != PullStrategy::OpeningMode::Automatic)
        return strategy->HasPendingManualPull() && !strategy->GetManualPullFailure();
    if (strategy && strategy->HasPendingManualPull())
    {
        if (strategy->GetManualPullFailure())
            return false;
        if (!strategy->IsCloseBossPull() && !IsTankCombatPickup(ai)
            && NeedsPullPosition(ai, strategy, strategy->GetTarget()))
            return false;
    }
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
    if (close && close->GetOpeningMode() != PullStrategy::OpeningMode::Automatic)
        return close->HasPendingManualPull() && !close->GetManualPullFailure();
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
                    return fallbackPossible;
                }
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
        if (char const* reason = strategy->GetManualPullFailure())
            strategy->ReportManualPullFailure(reason);
        bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::Opening);
        bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::ManualPull);

        // Restore the pet react state
        Pet* pet = bot->GetPet();
        if (pet && strategy->HasSavedPetReactState())
        {
            UnitAI* creatureAI = ((Creature*)pet)->AI();
            if (creatureAI)
            {
                creatureAI->SetReactState(strategy->GetPetReactState());
                Unit* target = ai->GetUnit(AI_VALUE(ObjectGuid, "current target"));
                if (creatureAI->GetReactState() != REACT_PASSIVE && target && !ai::encountercombat::RecallPet(bot,target))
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
