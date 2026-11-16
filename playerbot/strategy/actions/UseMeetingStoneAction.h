#pragma once
#include "MovementActions.h"
#include "playerbot/strategy/Trigger.h"

namespace ai
{
    class SummonAction : public MovementAction
    {
    public:
        SummonAction(PlayerbotAI* ai, std::string name = "summon") : MovementAction(ai, name) {}
        bool isPossible() override { return true; }
        bool isUseful() override { return true; }
        bool isUsefulWhenStunned() override { return true; }
        virtual bool Execute(Event& event) override;

    protected:
        bool Teleport(Player* requester, Player *summoner, Player *player);
        bool SummonUsingGos(Player* requester, Player *summoner, Player *player);
        bool SummonUsingNpcs(Player* requester, Player *summoner, Player *player);
    };

    class UseMeetingStoneAction : public SummonAction
    {
    public:
        UseMeetingStoneAction(PlayerbotAI* ai) : SummonAction(ai, "use meeting stone") {}
        virtual bool Execute(Event& event) override;
    };

    // [meeting stone 2026-11-16] 集合石召唤门（GO 179944）不是玩家专属：
    //   真人点集合石会开启召唤仪式并引导，召唤门在脚下生成；仪式的第二个参与者
    //   必须点这扇门。机器人以前只在主人点门时直接传送到主人身边，从不参与仪式，
    //   所以只有一名真人在场时集合石永远拉不到人。下面两个类让机器人像玩家一样
    //   走过去点门：Trigger 负责发现“有一个本队成员正在引导的召唤门，且自己是最
    //   近的可执行机器人”，Action 负责靠近并发送 CMSG_GAMEOBJ_USE。
    class UseMeetingStonePortalAction : public MovementAction
    {
    public:
        UseMeetingStonePortalAction(PlayerbotAI* ai) : MovementAction(ai, "use meeting stone portal") {}
        virtual bool Execute(Event& event) override;
        // 原地点击不需要移动；stay 策略下的机器人也应能帮点（只在够得着时）。
        virtual bool isUseful() override;
    };

    class MeetingStonePortalTrigger : public Trigger
    {
    public:
        MeetingStonePortalTrigger(PlayerbotAI* ai) : Trigger(ai, "meeting stone portal") {}
        virtual bool IsActive() override;
    };

    class AcceptSummonAction : public Action
    {
    public:
        AcceptSummonAction(PlayerbotAI* ai) : Action(ai, "accept summon") {}
        virtual bool Execute(Event& event) override;
    };
}
