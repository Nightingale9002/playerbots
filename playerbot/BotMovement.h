#pragma once
#include "playerbot/EncounterPositioning.h"
#include "playerbot/BotMovementPrimitives.h"

// bot 基础移动/跳跃的公共入口：客户端会做的基础位移，策略层只调这里，
// 不再各自拼 MoveSplineInit / PathFinder / Clear+MoveIdle / 跳跃参数。
// 目前覆盖：
//   走/跑/后退      MoveTo(..., {walk/backpedal})   → EncounterPositioning::MoveToPoint
//   朝目标点跳跃    JumpTo(bot, toward)             → 既有 JumpAction 落点/高度计算
//   停步            Stop()                          → StopMoving + Clear/MoveIdle
//   转向            Face(target)
// 仍由原生/既有模块提供、不在此重复造：击退（MoveKnockback/MoveBotKnockback）、
// 下落（MoveFall）、游泳（MovePoint 自动 swim）、坐骑/飞行（taxi/travel）、
// 载具/电梯（transport）、传送/召唤。
namespace ai::botmove
{
    struct MoveOptions
    {
        bool walk = false;
        bool backpedal = false;
        float tolerance = 1.0f;
    };

    inline bool MoveTo(Player* bot, float x, float y, float z, MoveOptions const& options = {})
    {
        if (!bot)
            return false;
        return encounterposition::MoveToPoint(bot, ai::spread::Point{x, y, z}, {},
            nullptr, options.tolerance, options.backpedal);
    }

    // 保持与目标 distance 码的落点（客户端“走到目标附近”的常用形式）。
    inline bool MoveTo(Player* bot, Unit* target, float distance, MoveOptions const& options = {})
    {
        if (!bot || !target)
            return false;
        float const dx = target->GetPositionX() - bot->GetPositionX();
        float const dy = target->GetPositionY() - bot->GetPositionY();
        float const length = std::hypot(dx, dy);
        if (length < 0.01f)
            return false;
        float const keep = std::min(distance, length);
        return MoveTo(bot,
            target->GetPositionX() - dx / length * keep,
            target->GetPositionY() - dy / length * keep,
            target->GetPositionZ(), options);
    }

    // 朝一个点跳；jumpBackward=true 为后退跳。跳跃只做位移，不锁定朝向。
    bool JumpTo(Player* bot, float x, float y, float z, bool jumpBackward = false);
    bool JumpTo(Player* bot, Unit* toward, float maxDistance = 4.0f, bool jumpBackward = false);
    // 没有目标点时原地跳（jumpBackward: 后退起跳）。
    bool JumpInPlace(Player* bot, bool jumpBackward = false);
    // 击退/下落见 BotMovementPrimitives.h（只转调服务器 MotionMaster）。

    // 左右平移（客户端 A/D）：按当前朝向取侧向点，交给 MoveTo 统一下发；
    // MoveSplineInit 会按第一步方向自动发 STRAFE_LEFT/RIGHT 移动标识。
    inline bool Strafe(Player* bot, bool left, float distance = 2.0f)
    {
        if (!bot || distance <= 0.0f)
            return false;
        float const angle = bot->GetOrientation() + (left ? float(M_PI) / 2.0f : -float(M_PI) / 2.0f);
        return MoveTo(bot,
            bot->GetPositionX() + std::cos(angle) * distance,
            bot->GetPositionY() + std::sin(angle) * distance,
            bot->GetPositionZ());
    }

    inline bool Stop(Player* bot)
    {
        if (!bot)
            return false;
        auto& motion = *bot->GetMotionMaster();
        if (!motion.CanChangeMovement())
            return false;
        if (PlayerbotAI* ai = bot->GetPlayerbotAI())
            ai->StopMoving();
        motion.Clear(false, true);
        motion.MoveIdle();
        return true;
    }

    inline bool Reserve(Player* bot, MovementOwner owner)
    {
        return bot && bot->GetMotionMaster()->ReserveBotMovement(owner);
    }

    inline bool Hold(Player* bot, MovementOwner owner)
    {
        return bot && bot->GetMotionMaster()->HoldBotPosition(owner);
    }

    inline void StopOwned(Player* bot, MovementOwner owner)
    {
        if (bot) bot->GetMotionMaster()->StopOwnedBotMovement(owner);
    }

    inline void AdoptActivePath(Player* bot)
    {
        if (bot) bot->GetMotionMaster()->AdoptBotSpline();
    }

    inline bool Face(Player* bot, WorldObject* target)
    {
        if (!bot || !target)
            return false;
        bot->SetFacingToObject(target);
        return true;
    }
}
