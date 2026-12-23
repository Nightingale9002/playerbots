#pragma once
#include "playerbot/playerbot.h"
#include "playerbot/PullbackSafety.h"
#include "playerbot/BotHazardEscape.h"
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
    // Try a native jump after ground navigation fails. The caller supplies route admission.
    bool TryRecoveryJump(Player* bot, float x, float y, float z,
        std::function<bool(Movement::PointsArray const&)> const& admits);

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
        // Core keeps the checked spline and aligns forward/strafe packets with
        // each current segment, including bends, at the advertised run speed.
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
        bool const playerProtocol = options.playerMovement
            && !bot->isRealPlayer()
            && !bot->GetTransport()
            && !bot->IsFlying() && !bot->IsLevitating() && !bot->IsHovering()
            && !bot->movespline->IsFalling();
        // Facing is a preference; the shared player protocol keeps each leg
        // forward or lateral without reducing its run speed on a turn.
        if (options.orientation) movement.SetFacing(*options.orientation);
        else if (options.face) movement.SetFacing(options.face);
        movement.SetWalk(false);
        movement.SetVelocity(bot->GetSpeed(!playerProtocol && options.backpedal ? MOVE_RUN_BACK : MOVE_RUN));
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
        Movement::PointsArray detour;
        if (!ai::pullback::PathAllowed(bot, checkedPath,
            options.origin == Movement::PathOrigin::Navmesh ? &detour : nullptr)) return reject("pullback");
        if (!detour.empty())
        {
            if (options.admits && !options.admits(detour)) return reject("encounter-path");
            HazardRouteValidationScope validate(bot);
            return ExecutePath(bot, detour, options);
        }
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
