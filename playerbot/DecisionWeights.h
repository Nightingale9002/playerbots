#pragma once
#include "playerbot/playerbot.h"

#include <map>
#include <mutex>
#include <string>

// ---------------------------------------------------------------------------
// [决策参数化 2026-10-18 站长口径] 把"策略里写死的权重"挪到数据表，方便离线调参/后续 RL：
//   表：tbcmangos.ai_playerbot_decision_weight(`key`,`weight`,`note`)
//   读路径：thread_local 缓存 + 300s 重读（改数据不用重启）
//   缺表 / 查询失败 ⇒ 用代码里的默认值（绝不因为缺数据影响出怪）
//
// 约定 key（当前已接入）：
//   target.threat_tier      目标：威胁等级权重（默认 100）
//   target.distance         目标：距离权重（默认 -1，每码）
//   target.casting          目标：正在读条加成（默认 30）
//   target.skull            目标：被标骷髅加成（默认 800）
//   position.cover_distance 卡视野掩体点：距离权重（默认 -1，取最近）
// 未列出的 key 可以随时加行，代码里用 dw::Get(key, default)。
// ---------------------------------------------------------------------------

namespace dw
{
    inline std::mutex& WeightMutex() { static std::mutex m; return m; }
    inline std::map<std::string, float>& Weights() { static std::map<std::string, float> w; return w; }

    // 代码默认值（表里没有该 key 时用）
    inline float DefaultWeight(std::string const& key)
    {
        if (key == "target.threat_tier")      return 100.0f;
        if (key == "target.distance")         return -1.0f;
        if (key == "target.casting")          return 30.0f;
        if (key == "position.cover_distance") return -1.0f;
        if (key == "log.decision")            return 0.0f;

        // [2026-10-22] 战斗策略工具（AoE 破控 / 目标重选 / 路上遭遇 pull）
        if (key == "aoe.cc_guard.radius")             return 12.0f;
        if (key == "aoe.cc_guard.penalty")            return 0.0f;
        if (key == "target.reselect.waiting_penalty") return 0.2f;
        if (key == "pull.encounter.range")            return 30.0f;
        if (key == "pull.encounter_boost")            return 1.6f;
        if (key == "pull.patrol.wait_max_sec")        return 30.0f;
        // [2026-10-22] 拉怪安全判定总开关：1=严格（默认）  0=宽松（cheat 验证寻路：只拦巡逻怪）
        if (key == "pull.safe.strict")                return 1.0f;
        // [2026-10-22] boss 可达性（mmaps PathFinder）：终点容差 / 重查间隔 / 卡住判定窗口
        if (key == "boss.path_tolerance_yd")          return 3.0f;
        if (key == "boss.path_recheck_sec")           return 3.0f;
        if (key == "boss.stuck_sec")                  return 90.0f;
        // [2026-10-22] 坦克"去帮队友"的最大距离（超过就不追，避免被巡逻/空中怪牵走）
        if (key == "sim.assist.max_dist")             return 60.0f;
        // [2026-10-22] 坦克已在战斗中/有攻击者时，pull 类动作的权重乘数（压掉反复拉怪）
        if (key == "pull.action.incombat_penalty")    return 0.05f;
        // [2026-10-22] 非坦克等仇恨：等待动作权重、输出动作惩罚
        if (key == "wait.attack.boost")               return 4.0f;
        if (key == "wait.attack.dps_penalty")         return 0.2f;
        // [2026-10-22] 坦克被多只怪打时提高威胁动作权重；DPS 被怪打时压低输出
        if (key == "tank.threat.mult")                return 2.5f;
        if (key == "dps.overaggro_penalty")           return 0.3f;
        // [2026-10-22 站长口径] 540"同类怪攒够多少才清"的全局倍率：表里 engage_count × 这个值（下限 1）。
        //   站长说 engage_count 偏大 ⇒ 数据调小后，再用这个倍率在线扫参（300s 热加载，不用重启）。
        if (key == "mob.count.engage_scale")          return 1.0f;

        // 控制（CC）目标排序
        if (key == "cc.needs_control")        return 100.0f;
        if (key == "cc.dps")                  return 1.0f;
        if (key == "cc.priority_rank")        return 15.0f;
        if (key == "cc.distance")             return -1.0f;

        // [2026-10-20 站长口径] "（变羊/放逐这类控制的优先级）应该能根据战斗情况动态调整"
        //   人工标记（`.bot rti` 的 cc 标记 / 星星标记）**不参与**动态 ⇒ 保持策略里的原优先级；
        //   其余自动挑的目标按"场面压力"给**绝对优先级**（见 strategy/generic/ClassStrategy.cpp）：
        //     base + per_enemy*(同时交战怪数-1) + hurt_ally*(队内血量低于 hurt_health% 的成员数)
        //   再夹到 [1, max]。单怪/安全 ⇒ 压到普通输出位（控得少）；多怪/有人快死 ⇒ 抬到打断~治疗之间。
        if (key == "cc.dyn.base")             return 10.0f;
        if (key == "cc.dyn.per_enemy")        return 12.0f;
        if (key == "cc.dyn.hurt_ally")        return 10.0f;
        if (key == "cc.dyn.hurt_health")      return 60.0f;   // 血线（%）
        if (key == "cc.dyn.max")              return 80.0f;   // 上限（低于治疗 80/90 档）

        // 治疗目标排序
        if (key == "heal.missing_health")     return 100.0f;
        if (key == "heal.tank_bonus")         return 30.0f;
        if (key == "heal.incoming_damage")    return 1.0f;
        if (key == "heal.distance")           return -0.5f;

        // 进攻驱散排序
        if (key == "dispel.buff_count")       return 50.0f;
        if (key == "dispel.casting")          return 30.0f;
        if (key == "dispel.priority_rank")    return 20.0f;
        if (key == "dispel.distance")         return -1.0f;

        // 跑位模式选择（同一只怪同时命中多种模式时用）
        if (key == "position.mode.los_all")      return 100.0f;
        if (key == "position.mode.los_pull")     return 95.0f;
        if (key == "position.mode.los_backline") return 90.0f;
        if (key == "position.mode.los_break")    return 85.0f;
        if (key == "position.mode.frontal")      return 70.0f;
        if (key == "position.mode.knockback")    return 60.0f;
        if (key == "position.mode.stack")        return 40.0f;
        if (key == "position.mode.spread")       return 30.0f;
        if (key == "position.mode.wall")         return 20.0f;

        // [跑位 2026-10-19] 每种阵型一条权重（以后靠权重选站位）
        if (key == "position.mode.role_bands")    return 10.0f;
        // [跑位 2026-10-19] 距离带：上限 + 下限（码）
        if (key == "position.band.min_range")     return 12.0f;
        if (key == "position.band.melee")         return 4.5f;
        if (key == "position.band.mid_range")     return 20.0f;   // 暗牧/奥法
        if (key == "position.band.ranged")        return 30.0f;   // 其它远程
        if (key == "position.band.healer")        return 30.0f;   // 治疗
        // 有近战 AOE 的 BOSS：远程/治疗不能站太近（默认 18 码）
        if (key == "position.melee_aoe_min")      return 18.0f;

        return 0.0f;
    }

    inline void EnsureWeightsLoaded()
    {
        static std::mutex loadMutex;
        static time_t loadedAt = 0;
        static bool tried = false;

        std::scoped_lock lock(loadMutex);
        const time_t now = time(nullptr);
        if (tried && now - loadedAt < 300)
            return;
        tried = true;
        loadedAt = now;

        std::unique_ptr<QueryResult> table = CharacterDatabase.Query(
            "SELECT 1 FROM information_schema.tables WHERE table_schema = DATABASE() "
            "AND table_name = 'ai_playerbot_decision_weight'");
        if (!table)
            return;

        std::unique_ptr<QueryResult> res = CharacterDatabase.Query(
            "SELECT `key`,`weight` FROM `ai_playerbot_decision_weight`");
        if (!res)
            return;

        std::map<std::string, float> loaded;
        do
        {
            Field* fields = res->Fetch();
            loaded[fields[0].GetString()] = fields[1].GetFloat();
        } while (res->NextRow());

        {
            std::scoped_lock wlock(WeightMutex());
            Weights() = loaded;
        }

        static size_t lastCount = (size_t)-1;
        if (loaded.size() != lastCount)
        {
            lastCount = loaded.size();
            sLog.outString("[WEIGHTS] 决策权重已载入 %u 项（其余用代码默认值）", (uint32)loaded.size());
        }
    }

    inline float Get(std::string const& key)
    {
        EnsureWeightsLoaded();

        std::scoped_lock lock(WeightMutex());
        auto it = Weights().find(key);
        return it == Weights().end() ? DefaultWeight(key) : it->second;
    }
}
