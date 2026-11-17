#pragma once

// [BEHAVIOR-AUDIT 2026-11-17 阶段1] 只读审计：不改任何判定，只记录"谁在写移动 / 谁在写目标"。
//
// 背景（dev/_agent_tmp/behavior_refactor_20261117/DESIGN.md 阶段 1）：
//   当前有 8 个以上的 owner 能直接写 MotionMaster 或 current target，所有权靠布尔门表达，
//   出问题只能靠五轮复测人肉复盘。阶段 1 先只加观测：每次写入前登记 owner/reason，
//   同一 bot 在同一个粗粒度 tick（100ms 桶）里出现两个不同 owner 时打冲突行。
//
// 开关：**没有开关，常开**（站长口径：留开关等于没观测）。
//   为了不把 Server.log 刷爆：只在副本/团本内记录；ATTEMPT 行按 (bot,kind,owner) 每 500ms 最多一条；
//   CONFLICT 行不节流（冲突少，且是最关键的证据）。
// 适用范围：仅 world thread 的玩家 bot；非 bot 玩家不记录。
//
// 注意：这里的"副本/团本 + 500ms"是**采样与范围限制**，不是开关 —— 不会出现"忘了开所以没数据"。

#include "playerbot/playerbot.h"
#include "Log/Log.h"
#include "Util/Timer.h"

#include <cstdio>
#include <map>
#include <mutex>
#include <string>
#include <utility>

namespace behavoraudit
{
    enum class Kind : uint8
    {
        Move = 0,
        Target = 1,
    };

    inline uint32 TickBucket()
    {
        return WorldTimer::getMSTime() / 100;      // 100ms 桶，足够抓到同 tick 抢写
    }

    inline char const* KindName(Kind kind)
    {
        return kind == Kind::Move ? "MOVE" : "TARGET";
    }

    // owner/reason 必须是稳定短字符串（字面量或静态串），不要传临时 std::string。
    inline void Note(Player* bot, Kind kind, char const* owner, char const* reason, char const* detail = "")
    {
        if (!bot || !bot->GetPlayerbotAI())
            return;
        Map* map = bot->GetMap();
        if (!map || !map->IsDungeon())
            return;

        struct Slot
        {
            uint32 tick = 0;
            std::string owner;
            uint32 attemptAt = 0;
        };
        static std::mutex mutex;
        static std::map<std::pair<uint32, uint8>, Slot> slots;

        uint32 const tick = TickBucket();
        uint32 const now = WorldTimer::getMSTime();

        std::string line;
        std::string prevOwner;
        bool conflict = false;
        bool attempt = false;

        {
            std::lock_guard<std::mutex> guard(mutex);
            Slot& slot = slots[std::make_pair(bot->GetGUIDLow(), uint8(kind))];
            if (slot.tick == tick && !slot.owner.empty() && slot.owner != owner)
            {
                conflict = true;
                prevOwner = slot.owner;             // 同 tick 的上一个 owner = winner
            }
            if (slot.tick != tick || slot.attemptAt == 0 || WorldTimer::getMSTimeDiff(slot.attemptAt, now) >= 500)
            {
                attempt = true;
                slot.attemptAt = now;
            }
            slot.tick = tick;
            slot.owner = owner;
        }

        if (conflict)
        {
            sLog.outError("[%s-CONFLICT] bot=%s guid=%u tick=%u winner=%s loser=%s reason=%s detail=%s",
                KindName(kind), bot->GetName(), bot->GetGUIDLow(), tick, prevOwner.c_str(), owner, reason, detail);
        }
        if (attempt)
        {
            sLog.outError("[%s-ATTEMPT] bot=%s guid=%u tick=%u owner=%s reason=%s detail=%s",
                KindName(kind), bot->GetName(), bot->GetGUIDLow(), tick, owner, reason, detail);
        }
    }
}
