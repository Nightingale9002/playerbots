#pragma once
// 2026-12-09 站长口径：在团队里统一分配治疗量，再发给治疗 bot。
// 做法：一名"主治疗"（团队内 guid 最小的活治疗）按全团缺口算出派单，
// 其余治疗只读派单；同一目标被派的治疗量不超过缺口 +10%，避免多治疗重叠过量。
// v1 只做计划与派单记录（常开日志），施法选择仍由治疗执行器决定，便于先拿一场数据。
#include <algorithm>
#include <cstdint>
#include <map>
#include <mutex>
#include <utility>
#include <vector>

namespace ai::healplan
{
    struct Need
    {
        uint32 guid = 0;
        float missing = 0.0f;
        float hpPct = 100.0f;
        bool tank = false;
        float priority = 0.0f;
    };

    struct State
    {
        uint32 at = 0;
        bool valid = false;
        std::map<uint32, uint32> assign;   // healer guid -> patient guid
        std::map<uint32, float> need;      // patient guid -> missing hp
        uint32 patients = 0, healers = 0;
        uint32 loggedAt = 0;
    };

    inline std::mutex& Mutex() { static std::mutex mutex; return mutex; }
    inline std::map<uint32, State>& States() { static std::map<uint32, State> states; return states; }

    // 本治疗在团队计划里的目标；0 表示没有派单（执行器退回本地 triage）。
    inline uint32 AssignedTo(uint32 groupId, uint32 healerGuid)
    {
        std::lock_guard<std::mutex> lock(Mutex());
        auto const state = States().find(groupId);
        if (state == States().end() || !state->second.valid) return 0;
        auto const it = state->second.assign.find(healerGuid);
        return it == state->second.assign.end() ? 0 : it->second;
    }

    // 每 200ms 由主治疗重算一次；其它治疗调用会直接返回。
    // 假设单次有效治疗量 2500：缺 1000 派 1 人，缺 6000 派 3 人（不超过缺口+10%）。
    inline void Refresh(uint32 groupId, uint32 selfGuid,
        std::vector<Need> const& needs, std::vector<std::pair<uint32, float>> const& healers)
    {
        if (!groupId || !selfGuid || healers.empty()) return;
        uint32 owner = healers.front().first;
        for (auto const& healer : healers) owner = std::min(owner, healer.first);
        if (selfGuid != owner) return;

        uint32 const now = WorldTimer::getMSTime();
        std::lock_guard<std::mutex> lock(Mutex());
        State& state = States()[groupId];
        if (state.valid && WorldTimer::getMSTimeDiff(state.at, now) < 200) return;

        std::vector<Need> order = needs;
        std::sort(order.begin(), order.end(),
            [](Need const& a, Need const& b) { return a.priority > b.priority; });
        std::vector<std::pair<uint32, float>> byDistance = healers;
        std::sort(byDistance.begin(), byDistance.end(),
            [](std::pair<uint32, float> const& a, std::pair<uint32, float> const& b)
            { return a.second < b.second; });

        constexpr float kAssumedHeal = 2500.0f;
        std::map<uint32, uint32> assign;
        std::map<uint32, float> claimed;
        std::map<uint32, float> missing;
        size_t next = 0;
        for (Need const& need : order)
        {
            if (!need.guid) continue;
            missing[need.guid] = need.missing;
            float const budget = need.missing * 1.10f;
            while (next < byDistance.size() && claimed[need.guid] < budget)
            {
                uint32 const healer = byDistance[next].first;
                if (assign.count(healer)) { ++next; continue; }
                assign[healer] = need.guid;
                claimed[need.guid] += kAssumedHeal;
                ++next;
            }
            if (next >= byDistance.size()) break;
        }

        bool const logNow = !state.loggedAt || WorldTimer::getMSTimeDiff(state.loggedAt, now) >= 10000;
        for (auto const& pair : assign)
        {
            auto const old = state.assign.find(pair.first);
            if (old != state.assign.end() && old->second == pair.second) continue;
            auto const miss = missing.find(pair.second);
            sLog.outError("[HEAL-ASSIGN] healer=%u patient=%u assumed=%.0f missing=%.0f",
                pair.first, pair.second, kAssumedHeal, miss == missing.end() ? 0.0f : miss->second);
        }
        if (logNow)
            sLog.outError("[HEAL-PLAN] group=%u patients=%u healers=%u assigned=%u missing=%.0f",
                groupId, unsigned(order.size()), unsigned(healers.size()), unsigned(assign.size()),
                [&]() { float sum = 0.0f; for (auto const& m : missing) sum += m.second; return sum; }());
        if (logNow) state.loggedAt = now;
        state.assign.swap(assign);
        state.need.swap(missing);
        state.patients = unsigned(order.size());
        state.healers = unsigned(healers.size());
        state.at = now;
        state.valid = true;
    }
}
