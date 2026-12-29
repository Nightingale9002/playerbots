#pragma once
#include "playerbot/BotHazardPath.h"
#include "playerbot/BossPullGeometry.h"

#include "playerbot/TankCarryPolicy.h"
#include "playerbot/playerbot.h"
#include "Util/Timer.h"
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <vector>

// Shared by manual pulls, combat push and boss positioning. Route stages and
// wave progression have been removed.
namespace ai::combatmovement
{
    struct BotState
    {
        struct KnockbackReturn
        {
            uint32 at = 0, map = 0, instance = 0;
            ObjectGuid victim;
            ai::spread::Point origin;
        } knockback;
        // Explicit in-combat push is independent of the noncombat opening queue.
        ObjectGuid combatPushTarget, combatPushRequester;
        std::vector<ObjectGuid> combatPushHeld;
        uint32 combatPushAt = 0, combatPushMap = 0, combatPushInstance = 0, combatPushGroup = 0;
        uint32 combatPushLogAt = 0;
        ai::tankcarry::State combatPushCarry, bossCarry;
        uint64 tankGatherCommandId = 0;
        uint32 tankGatherCommandPart = 0;
        ai::tankcarry::State tankGatherCarry;
        bool bossCarryWasMoving = false;
        ObjectGuid bossCarryTarget;
        ai::spread::Point bossCarryCenter;
        uint32 bossCarryUntil = 0;
        bool manualPullbackSet = false;
        uint32 manualPullbackMap = 0, manualPullbackInstance = 0;
        ObjectGuid manualPullbackOwner;
        float manualPullbackX = 0, manualPullbackY = 0, manualPullbackZ = 0;
        float manualPullbackRadius = 4.0f;
        uint32 manualPullbackUntil = 0, manualPullbackMoveAt = 0;
        bool manualPullbackRecovering = false;
        std::vector<ObjectGuid> manualPullbackHeld;
        // [2026-12-12 站长口径] pullback 到位标准收紧：记住这一趟**实际派去的落点**，
        //   到位 = 水平 1 码 / 高度差 1.5 码且连续 2 tick 都满足（不再"进区域即到位"）。
        float manualPullbackStopX = 0, manualPullbackStopY = 0, manualPullbackStopZ = 0;
        uint32 manualPullbackSettleTicks = 0, manualPullbackSettleAt = 0;
        uint32 combatPositionLogged = 0;
        // A point request retains its accepted native spline until arrival,
        // interruption, a changed goal, or an obstacle invalidates the suffix.
        uint32 pointRouteSpline = 0, pointRouteMap = 0, pointRouteInstance = 0;
        float pointRouteX = 0, pointRouteY = 0, pointRouteZ = 0;
        bool pointRouteBackpedal = false;
        uint8 pointRouteEnd = 0;
        ObjectGuid pointRouteFace, pointRouteTarget;
        botmove::HazardPathCache pointHazards, escapeHazards;
        // A dodge can be due before this bot's next path-planning frame.
        // Suppress new stationary casts for this update only, never cancel a
        // running cast on a deferred or rejected movement request.
        uint32 escapeCastTick = 0;
        uint32 threatHolds = 0;
        uint32 threatLogAt = 0;
        // Preserve the resume threshold for each enemy while considering other targets.
        // First raid-opening request starts the shared countdown; reset for the next pull.
        uint32 lastSeenAt = 0;
    };
    inline std::mutex& StateMutex() { static std::mutex m; return m; }
    inline std::map<Player*, BotState>& States() { static std::map<Player*, BotState> s; return s; }

    inline BotState& StateOf(Player* bot)
    {
        std::scoped_lock lock(StateMutex());
        uint32 now = WorldTimer::getMSTime();
        auto& s = States();
        if (s.size() > 1024)      // 僵尸清理：10 分钟没动过的 bot 记录丢掉
        {
            for (auto it = s.begin(); it != s.end();)
                it = (it->second.lastSeenAt && WorldTimer::getMSTimeDiff(it->second.lastSeenAt, now) > 600000)
                ? s.erase(it) : std::next(it);
        }
        BotState& st = s[bot];
        st.lastSeenAt = now;
        return st;
    }

    inline bool EscapePending(Player* bot)
    {
        uint32 const tick = WorldTimer::tickTime();
        return tick && StateOf(bot).escapeCastTick == tick;
    }
}
