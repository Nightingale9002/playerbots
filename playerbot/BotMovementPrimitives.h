#pragma once
#include "playerbot/playerbot.h"
#include "playerbot/PullbackSafety.h"
#include "MotionGenerators/MotionMaster.h"
#include "Movement/MoveSplineInit.h"
#include "Movement/MoveSpline.h"
#include "G3D/Vector3.h"
#include <algorithm>
#include <cmath>
#include <vector>
#include <functional>
#include <optional>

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
        std::optional<float> orientation;
        char const** failure = nullptr;
        Movement::PathOrigin origin = Movement::PathOrigin::Navmesh;
        bool complete = true;
        bool backpedal = false;
        bool continueEscape = false;
        // A straight carry leg may use the player direction protocol so observers see
        // strafe/backpedal. Bent routes keep the monster spline: direction packets
        // quantize the polyline and extrapolate between the 100 ms corrections.
        bool playerMovement = false;
    };

    // 只执行调用方已准入的完整路线，不重复规划或准入。成功不代表到达。
    inline bool ExecutePath(Player* bot, Movement::PointsArray const& path, PathOptions const& options)
    {
        auto reject = [&](char const* reason) { if (options.failure) *options.failure = reason; return false; };
        if (!bot) return reject("no-bot");
        if (path.size() < 2) return reject("empty-path");
        auto& motion = *bot->GetMotionMaster();
        if (!motion.CanChangeMovement()) return reject("movement-owner");
        // Direct bot splines are hosted on Idle. Keep that generator and the
        // running spline until Launch accepts its replacement; no stop packet
        // or stationary frame between two pieces of the same owner's route.
        bool const continuing = !bot->movespline->Finalized()
            && motion.GetCurrentMovementGeneratorType() == IDLE_MOTION_TYPE
            && motion.OwnsBotMovement(motion.RequestedBotMovementOwner());
        if (!continuing)
        {
            motion.Clear(false, true);
            motion.MoveIdle();
        }
        bot->clearUnitState(UNIT_STAT_CHASE | UNIT_STAT_FOLLOW | UNIT_STAT_CHASE_MOVE | UNIT_STAT_FOLLOW_MOVE);
        Movement::MoveSplineInit movement(*bot);
        movement.MovebyPath(path, options.origin, options.complete);
        // A straight leg can carry the player direction protocol: the client then plays
        // the same walk/run/strafe/backpedal animation a real player's client would.
        // Bent routes stay on the monster spline, because direction packets quantize
        // the polyline and extrapolate between the 100 ms corrections.
        bool const straightLeg = [&]()
        {
            if (path.size() <= 2) return true;
            float const ax = bot->GetPositionX(), ay = bot->GetPositionY();
            float const dx = path.back().x - ax, dy = path.back().y - ay;
            float const lengthSq = dx * dx + dy * dy;
            if (lengthSq < 0.25f) return false;
            for (size_t i = 1; i + 1 < path.size(); ++i)
            {
                float const px = path[i].x - ax, py = path[i].y - ay;
                float const t = std::min(1.0f, std::max(0.0f, (px * dx + py * dy) / lengthSq));
                float const ex = px - t * dx, ey = py - t * dy;
                if (ex * ex + ey * ey > 0.25f) return false;         // more than half a yard off the line
            }
            return true;
        }();
        bool const playerProtocol = options.playerMovement && straightLeg
            && !bot->isRealPlayer()
            && !bot->GetTransport()
            && !bot->IsFlying() && !bot->IsLevitating() && !bot->IsHovering()
            && !bot->movespline->IsFalling();
        float const dx = path.back().x - bot->GetPositionX();
        float const dy = path.back().y - bot->GetPositionY();
        float const moveAngle = std::atan2(dy, dx);
        bool haveFacing = options.orientation.has_value();
        float facingAngle = haveFacing ? *options.orientation : 0.0f;
        if (!haveFacing && options.face)
        {
            facingAngle = bot->GetAngle(options.face);
            haveFacing = true;
        }
        if (!haveFacing) facingAngle = moveAngle;
        // The client derives its speed from the direction octant it picks, so a
        // backward octant must run at MOVE_RUN_BACK or the 100 ms corrections pull
        // the model every tick.
        float constexpr kPi = 3.14159265358979323846f;
        float const relative = std::remainder(moveAngle - facingAngle, 2.0f * kPi);
        bool const backward = std::fabs(relative) >= 0.625f * kPi;
        if (playerProtocol)
            movement.SetFacing(facingAngle);
        else if (options.orientation) movement.SetFacing(*options.orientation);
        else if (options.face) movement.SetFacing(options.face);
        movement.SetWalk(false);
        movement.SetVelocity(bot->GetSpeed(playerProtocol
            ? (backward ? MOVE_RUN_BACK : MOVE_RUN)
            : (options.backpedal ? MOVE_RUN_BACK : MOVE_RUN)));
        if (playerProtocol) movement.SetPlayerMovement();
        else if (options.backpedal && options.face && !options.orientation) bot->SetFacingToObject(options.face);
        if (!movement.Launch()) return reject("spline-launch");
        motion.AdoptBotSpline();
        return true;
    }

    // 通用准入完成后执行同一条路线；专用控制器已准入的路线使用 ExecutePath。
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
        if (options.continueEscape && !bot->movespline->Finalized()
            && motion.OwnsBotMovement(MovementOwner::Escape)
            && (bot->movespline->FinalDestination() - path.back()).squaredLength() <= 0.0625f)
        {
            if (!motion.CanChangeMovement()) return reject("movement-owner");
            if (options.failure) *options.failure = "continuing";
            return true;
        }
        return ExecutePath(bot, path, options);
    }

    inline bool MoveAlongPath(Player* bot, Movement::PointsArray const& path,
        Movement::PathOrigin origin = Movement::PathOrigin::Navmesh,
        bool complete = true)
    {
        PathOptions options;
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
