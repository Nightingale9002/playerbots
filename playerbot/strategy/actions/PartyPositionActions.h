#pragma once
#include "MovementActions.h"

// [跑位 2026-10-18 站长口径] 执行"队伍统一决策层"下发的占位槽。
//   - 决策层（PartyPositionCoordinator）每队只有一个 bot 在算，结果按 group 共享；
//   - 本动作只读自己那一格，走到位后停住（不自己判断该站哪）；
//   - 优先级由挂它的触发器/策略给（低于紧急躲圈、高于默认追击）。
namespace ai
{
    // This action's receipt, not a query of every active position provider.
    // A stationary mechanic may already own position without executing this action.
    enum class PartySlotMoveResult
    {
        NotOwned,
        ContinueRotation,
        HoldRotation
    };

    class MoveToPartySlotAction : public MovementAction
    {
    public:
        MoveToPartySlotAction(PlayerbotAI* ai) : MovementAction(ai, "move to party slot") {}

        bool Execute(Event& event) override;
        bool isPossible() override;

        // Keeps the existing cast/readiness gate. A successful reservation does
        // not imply that the tank must stop its threat rotation for this update.
        PartySlotMoveResult ExecuteForFsm(Event& event, bool urgent = false);

        // [2026-11-19] 反应层不得砍断本动作的样条。
        //   副本策略把 "party position active" -> "move to party slot" 注册成反应动作，
        //   MovementAction 默认 ShouldReactionInterruptMovement()==true，于是反应每 tick
        //   StopMoving() 把刚下发的座位样条清掉（少女实测 [BOT-REACTION-STOP] 2448 次/134s，
        //   一个 bot 45 次 launch、0 次 arrived）。座位/机制槽位只由本动作（+FSM 座位块）
        //   下发移动，反应层不需要也不应该打断它。
        //   读条让位由 ExecuteSeatMove()/机制分支在路径成功后处理；
        //   反应层不提前取消施法或另起一次移动。
        //   [2026-11-19] 同一问题的第一道闸在 GenericTriggers.cpp →
        //   PartyPositionTrigger::IsActive()：reason=seats/mechanic 时不再当反应触发
        //   （座位/机制由 FSM 独占）。这里的 override 仍保留作第二道防线。
        bool ShouldReactionInterruptMovement() const override { return false; }
        bool ShouldReactionInterruptCast() const override { return false; }

#ifdef GenerateBotHelp
        virtual std::string GetHelpName() { return "move to party slot"; }
        virtual std::string GetHelpDescription()
        {
            return "Move to the position slot assigned by the party positioning coordinator.";
        }
        virtual std::vector<std::string> GetUsedActions() { return {}; }
        virtual std::vector<std::string> GetUsedValues() { return {}; }
#endif

    private:
        bool positionReserved = false;
    };
}
