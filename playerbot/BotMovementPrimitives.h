#pragma once
#include "playerbot/playerbot.h"
#include "playerbot/PullbackSafety.h"
#include "MotionGenerators/MotionMaster.h"
#include "Movement/MoveSplineInit.h"
#include "Movement/MoveSpline.h"
#include "G3D/Vector3.h"
#include <vector>
#include <functional>

// 轻量移动原语：只依赖 MotionMaster/MoveSplineInit，不依赖 EncounterPositioning，
// 供策略层（DpsFsm、boss tactics、arena）与 BotMovement.h 共用。
// 这里的每个函数都对应客户端能做的原生移动：直线点移动、沿路径移动、下落、
// 服务器计算的击退；不做 bot 侧自算轨迹。
namespace ai::botmove
{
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

    inline bool MovePointTo(Player* bot, float x, float y, float z,
        ForcedMovement forced = FORCED_MOVEMENT_RUN, bool generatePath = true)
    {
        if (!bot)
            return false;
        bot->GetMotionMaster()->MovePoint(0, x, y, z, forced, generatePath);
        return true;
    }

    inline bool MovePointTo(Player* bot, Position const& position,
        ForcedMovement forced = FORCED_MOVEMENT_RUN, bool generatePath = true,
        float speed = 0.0f, uint32 id = 0)
    {
        if (!bot)
            return false;
        bot->GetMotionMaster()->MovePoint(id, position, forced, speed, generatePath);
        return true;
    }

    inline bool MovePathTo(Player* bot, Movement::PointsArray const& path,
        ForcedMovement forced = FORCED_MOVEMENT_RUN)
    {
        if (!bot || path.empty())
            return false;
        // MovePath 需要非 const 引用；复制一份，调用方路线保持不变。
        Movement::PointsArray copy = path;
        bot->GetMotionMaster()->MovePath(copy, forced, false, false);
        return true;
    }

    struct PathOptions
    {
        std::function<bool(Movement::PointsArray const&)> admits;
        WorldObject* face = nullptr;
        char const** failure = nullptr;
        Movement::PathOrigin origin = Movement::PathOrigin::Navmesh;
        bool complete = true;
        bool walk = false;
        bool backpedal = false;
        bool continueEscape = false;
    };

    // 执行调用方已规划的路线，不重新寻路；成功表示已下发/继续，不代表到达。
    inline bool MoveAlongPath(Player* bot, Movement::PointsArray const& path, PathOptions const& options)
    {
        auto reject = [&](char const* reason) { if (options.failure) *options.failure = reason; return false; };
        if (!bot) return reject("no-bot");
        if (path.size() < 2) return reject("empty-path");
        if (options.admits && !options.admits(path)) return reject("encounter-path");
        std::vector<ai::pullback::Point> checkedPath;
        for (auto const& point : path) checkedPath.push_back({point.x, point.y, point.z});
        if (!ai::pullback::PathAllowed(bot, checkedPath)) return reject("pullback");
        auto& motion = *bot->GetMotionMaster();
        if (!motion.CanChangeMovement()) return reject("movement-owner");
        if (options.continueEscape && !bot->movespline->Finalized()
            && motion.OwnsBotMovement(MovementOwner::Escape)
            && (bot->movespline->FinalDestination() - path.back()).squaredLength() <= 0.0625f)
        {
            if (options.failure) *options.failure = "continuing";
            return true;
        }
        motion.Clear(false, true);
        motion.MoveIdle();
        bot->clearUnitState(UNIT_STAT_CHASE | UNIT_STAT_FOLLOW | UNIT_STAT_CHASE_MOVE | UNIT_STAT_FOLLOW_MOVE);
        Movement::MoveSplineInit movement(*bot);
        movement.MovebyPath(path, options.origin, options.complete);
        if (options.face) movement.SetFacing(options.face);
        movement.SetWalk(options.walk || options.backpedal);
        if (options.backpedal)
        {
            movement.SetVelocity(bot->GetSpeed(MOVE_RUN_BACK));
            if (options.face) bot->SetFacingToObject(options.face);
        }
        if (!movement.Launch()) return reject("spline-launch");
        motion.AdoptBotSpline();
        return true;
    }

    inline bool MoveAlongPath(Player* bot, Movement::PointsArray const& path,
        bool walk = false, Movement::PathOrigin origin = Movement::PathOrigin::Navmesh,
        bool complete = true)
    {
        PathOptions options;
        options.walk = walk;
        options.origin = origin;
        options.complete = complete;
        return MoveAlongPath(bot, path, options);
    }

    // 下落与击退都由服务器 MotionMaster 计算并下发坐标更新/移动标识。
    inline bool Fall(Player* bot)
    {
        return bot && bot->GetMotionMaster()->MoveFall();
    }

    inline bool Knockback(Player* bot, std::vector<G3D::Vector3> const& trajectory,
        float speed, bool supported)
    {
        return bot && bot->GetMotionMaster()->MoveBotKnockback(trajectory, speed, supported);
    }
}
