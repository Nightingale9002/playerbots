#pragma once
#include "playerbot/MovementPlanningTick.h"
#include "playerbot/EncounterAddRange.h"
#include "playerbot/EncounterGroupRuntime.h"
#include "playerbot/EncounterTactics.h"
#include "playerbot/GroundPacking.h"
#include "playerbot/GruulStrategy.h"
#include "playerbot/EncounterSpreadPolicy.h"
#include "playerbot/PartyEscort.h"
#include <cstdlib>
#include <functional>

// ---------------------------------------------------------------------------
// [跑位 2026-10-18 站长口径] 跑位是**队伍整体策略**：同一时刻每队只由**一个决策者**算阵型，
// 再把"占位槽"下发给每个机器人；bot 不各自判断该站哪。
//
// 决策层把跑位规则统一表达成**槽位约束**（角色 × 相对 BOSS 的距离带 × 相对 BOSS 朝向的角度），
// 一次算出每人坐标，再由 4 条**硬约束**统一后处理：
//   ① 不跑出 BOSS 战斗范围（leash 默认 40 码）且不贴脸（≥3 码）；
//   ② 槽位必须可达（有 navmesh 路径，否则不下发）—— 由 move to party slot 的寻路兜底；
//   ③ 不站不可站立点（水面/墙内，靠可达性 + z 兜底）；
//   ④ **不能引到未进入战斗的怪**：槽位到"还没参战的敌对怪"必须 ≥ 它的战斗半径 + 8 码，
//      不满足就在周围找安全点，找不到就不下发（宁可不动，也不引怪）。
//
// 模式（数据来自代码规则表 EncounterSpreadPolicy.h → AbilityRules() 的 kinds，优先级从高到低）：
//   los_all   卡视野（采样掩体点，全队非坦克进掩体）
//   frontal   避开怪物正面（非坦克绕到背后/侧面，坦克正面拉住让 BOSS 背对队伍）
//   knockback 击退/冲锋（最远者当沙包占最远点，其余横向错开）
//   stack     集合（分摊/治疗链/吃盾）
//   spread    按角度分散（每人均分方位，防链式 AOE）
// 后续：los_backline / los_pull / los_break / wall（贴墙防击飞）/ kite（风筝）。
//
// 用法：
//   - 决策者（队内 guid 最小的 bot）每 500ms 调 ComputeIfLeader()；
//   - 其他 bot 用 SlotFor(bot, slot) 读自己的目标点，交给 "move to party slot" 动作执行。
// ---------------------------------------------------------------------------

#include "playerbot/playerbot.h"
#include "playerbot/AiUpdatePerformance.h"
#include "playerbot/PullbackSafety.h"
#include "MotionGenerators/PathFinder.h"
#include "playerbot/QuagmirranGeometry.h"
#include "playerbot/EncounterStrategy.h"
#include "playerbot/AuraHazardRules.h"
#include "playerbot/DecisionWeights.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "Server/SQLStorages.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"

#include <cmath>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <atomic>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "Grids/GridNotifiers.h"
#include "Grids/GridNotifiersImpl.h"
#include "Grids/CellImpl.h"
#include "playerbot/AiFactory.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/values/HazardsValue.h"
#include "playerbot/HazardModel.h"
#include "Database/DatabaseEnv.h"

namespace partypos
{
    enum Role : uint8
    {
        ROLE_TANK = 0,
        ROLE_MELEE = 1,      // 近战输出（≤5 码）
        ROLE_MID = 2,        // 中距离输出（24-30 码：暗牧/奥法/术士/鸟德/元素萨等）
        ROLE_RANGED = 3,     // 远距离输出（36-40 码：猎人）
        ROLE_HEALER = 4,     // 治疗（36-40 码）
        ROLE_SANDBAG = 5,
        ROLE_NONE = 6,
    };

    enum Mode : uint8
    {
        MODE_NONE = 0,
        MODE_LOS_ALL = 1,
        MODE_FRONTAL = 2,
        MODE_KNOCKBACK = 3,
        MODE_STACK = 4,
        MODE_SPREAD = 5,
        MODE_WALL = 6,        // 贴墙防击飞
        MODE_LOS_PULL = 7,    // 卡视角拉怪（坦克把怪拉过来）
        MODE_LOS_BACKLINE = 8,// 只有远程/治疗卡视野
        MODE_LOS_BREAK = 9,   // 断读条卡视野
        MODE_TANK_WALL = 11,  // tank backs against terrain; teammates keep working positions
        MODE_ROLE_BANDS = 10, // 分带阵型（独立策略；未登记 BOSS 的兜底）（未登记本规则表的 BOSS）
    };

    struct Slot
    {
        uint32 guid;
        uint8 role;
        float x, y, z;

        Slot() : guid(0), role(ROLE_NONE), x(0), y(0), z(0) {}
    };

    // ---- 机制槽位提供方（EncounterPositioning 在首个 Tick 注册）-------------
    // SlotFor 的固定优先级：指名/危险拒因 > 机制槽位 > 座位(EncounterSpread)
    // > 通用阵型(Plans)。提供方为空时自动退回下一层，保证无机制地图行为不变。
    using MechanicActiveFn = bool (*)(Player*);
    using MechanicSlotFn = bool (*)(Player*, Slot&);
    using MechanicInterruptFn = bool (*)(Player*);
    using MechanicHazardFn = bool (*)(Player*);
    inline MechanicActiveFn& MechanicActiveProvider() { static MechanicActiveFn f = nullptr; return f; }
    inline MechanicSlotFn& MechanicSlotProvider() { static MechanicSlotFn f = nullptr; return f; }
    inline MechanicInterruptFn& MechanicInterruptProvider() { static MechanicInterruptFn f = nullptr; return f; }
    inline MechanicHazardFn& MechanicHazardProvider() { static MechanicHazardFn f = nullptr; return f; }
    inline void SetMechanicProviders(MechanicActiveFn active, MechanicSlotFn slot, MechanicInterruptFn mayCast,
        MechanicHazardFn mayShareHazard = nullptr)
    {
        MechanicActiveProvider() = active;
        MechanicSlotProvider() = slot;
        MechanicInterruptProvider() = mayCast;
        MechanicHazardProvider() = mayShareHazard;
    }

    // ---- 座位槽位提供方（EncounterSpread 注册；优先级 3）---------------------
    using SeatActiveFn = bool (*)(Player*);
    using SeatSlotFn = bool (*)(Player*, Slot&);
    inline SeatActiveFn& SeatActiveProvider() { static SeatActiveFn f = nullptr; return f; }
    inline SeatSlotFn& SeatSlotProvider() { static SeatSlotFn f = nullptr; return f; }
    inline void SetSeatProviders(SeatActiveFn active, SeatSlotFn slot)
    {
        SeatActiveProvider() = active;
        SeatSlotProvider() = slot;
    }

    struct Plan
    {
        uint32 groupId;
        uint32 mapId;
        uint32 instanceId;
        uint32 bossEntry;
        uint8 mode;
        uint32 computedAt;
        uint64 strategyGeneration = 0;
        uint32 mechanicSpell = 0;
        uint64 mechanicTarget = 0;
        bool tacticalSpread = false;
        // [2026-11-17 锥容量/临时跑位] 诊断与关联键（不是判定输入）
        uint32 capacity = 0;          // 本次计划生效的 N（0=旧分配）
        uint32 windowMax = 0;         // 无裕量的预测窗口最大人数
        uint32 planVersion = 0;
        uint32 channelEpoch = 0;
        uint32 targetRevision = 0;
        uint64 targetGuid = 0;
        uint8 reactPhase = 0;         // 0=常规/基础，1=引导中的临时跑位计划
        std::vector<Slot> slots;

        Plan() : groupId(0), mapId(0), instanceId(0), bossEntry(0), mode(MODE_NONE), computedAt(0) {}
    };

    // 硬约束参数（后续可用配置/数据调）
    const float LEASH_DIST = 40.0f;       // 距 BOSS 最远（不脱战）
    const float MIN_BOSS_DIST = 3.0f;     // 距 BOSS 最近（不贴脸）
    // [统一危险模型 2026-11-20] 两个余量参数的唯一定义搬到了 hazard 模型里，
    //   这里保留同名常量给既有消费者用（值不变，避免两处漂移）。
    const float HAZARD_MARGIN = hazard::HAZARD_MARGIN;   // 槽位/路径离地面 AOE 的余量（码）
    const float IDLE_MOB_MARGIN = hazard::IDLE_MOB_MARGIN; // 与"未参战怪"的额外安全余量

    std::mutex& PlanMutex();
    std::map<uint32, Plan>& Plans();                      // groupId -> Plan
    std::map<uint8, std::set<uint32>>& ModeEntries();     // mode -> 触发 entry
    void SetModeEntries(std::map<uint8, std::set<uint32>> const& entries);
    bool SlotFor(Player* bot, Slot& out, char const** reason = nullptr);
    bool Compute(Player* leader, Unit* encounterBoss = nullptr);
    void ComputeIfLeader(Player* bot, Unit* encounterBoss = nullptr);

    // ===== 实现（header-only）=======================
    inline std::mutex& PlanMutex() { static std::mutex m; return m; }
    inline std::map<uint32, Plan>& Plans() { static std::map<uint32, Plan> p; return p; }
    inline std::map<uint8, std::set<uint32>>& ModeEntries() { static std::map<uint8, std::set<uint32>> e; return e; }
    // [2026-10-26 站长口径] los_break = **读条触发**：boss/owner entry -> 需要断视线的技能 id
    inline std::map<uint32, std::set<uint32>>& BreakSpells() { static std::map<uint32, std::set<uint32>> b; return b; }

    inline void SetModeEntries(std::map<uint8, std::set<uint32>> const& entries)
    {
        std::scoped_lock lock(PlanMutex());
        ModeEntries() = entries;
    }

    // [2026-10-26] los_break 的"读条技能表"（boss/owner entry -> spell ids）
    inline void SetBreakSpells(std::map<uint32, std::set<uint32>> const& spells)
    {
        std::scoped_lock lock(PlanMutex());
        BreakSpells() = spells;
    }

    inline char const* ModeName(uint8 mode)
    {
        switch (mode)
        {
            case MODE_LOS_ALL:   return "los_all";
            case MODE_FRONTAL:   return "frontal";
            case MODE_KNOCKBACK: return "knockback";
            case MODE_STACK:     return "stack";
            case MODE_SPREAD:    return "spread";
            case MODE_TANK_WALL: return "tank_wall";
            case MODE_WALL:      return "wall";
            case MODE_LOS_PULL:  return "los_pull";
            case MODE_LOS_BACKLINE: return "los_backline";
            case MODE_LOS_BREAK: return "los_break";
            case MODE_ROLE_BANDS: return "role_bands";
            default:             return "none";
        }
    }

    inline float Dist2d(float x1, float y1, float x2, float y2)
    {
        float dx = x1 - x2, dy = y1 - y2;
        return sqrtf(dx * dx + dy * dy);
    }

    // Every point-arrival check is horizontal. Height differences belong to
    // terrain/path validity, not to whether a bot has reached a point.
    inline bool ReachedPoint2d(WorldObject const* unit, float x, float y, float tolerance)
    {
        return unit && Dist2d(unit->GetPositionX(), unit->GetPositionY(), x, y) <= tolerance;
    }

    // Resolve candidate ground height; core navmesh and collision decide walking.
    // WallAt below remains a tactical query for standing against a wall.
    inline bool TerrainOK(Map* map, float bz, float x, float y, float& outZ, bool = true)
    {
        if (!map || !MaNGOS::IsValidMapCoord(x, y, bz))
            return false;

        float ground = map->GetHeight(x, y, bz, true);
        if (!std::isfinite(ground) || ground <= INVALID_HEIGHT)
            return false;

        outZ = ground;
        return true;
    }

    // Candidate reachability uses the core navmesh, including routes around
    // walls and stairs. Physical collision is handled when the spline runs.
    inline bool PathLooksWalkable(Map* map, float x1, float y1, float z1, float x2, float y2, float z2,
        bool requireComplete = false)
    {
        if (!map) return false;
        PathFinder finder(map->GetId(), map->GetInstanceId());
        return finder.calculate(G3D::Vector3(x1, y1, z1), G3D::Vector3(x2, y2, z2))
            && !(finder.getPathType() & (PATHFIND_NOPATH | PATHFIND_SHORTCUT | PATHFIND_NOT_USING_PATH | PATHFIND_SHORT))
            && finder.getPath().size() >= 2
            && (!requireComplete || finder.IsPathComplete());
    }

    inline bool WallAt(Map* map, float x, float y, float z, float dx, float dy)
    {
        float zProbe = z + 0.5f;
        return !map->IsInLineOfSight(x, y, zProbe, x + dx * 3.0f, y + dy * 3.0f, zProbe, false);
    }

    inline bool WallBehind(Unit* boss, float x, float y, float z)
    {
        float const dx = x - boss->GetPositionX(), dy = y - boss->GetPositionY();
        float const length = std::hypot(dx, dy);
        return length > 0.01f && WallAt(boss->GetMap(), x, y, z, dx / length, dy / length);
    }

    // 贴墙点：BOSS 周围找"背后有墙、还能看见 BOSS"的点（防击飞）
    inline bool FindWallPoint(Map* map, Unit* boss, float radius, float& ox, float& oy, float& oz)
    {
        const float bx = boss->GetPositionX(), by = boss->GetPositionY(), bz = boss->GetPositionZ();
        for (int i = 0; i < 16; ++i)
        {
            float a = float(i) * 6.2831853f / 16.0f;
            float x = bx + radius * cosf(a);
            float y = by + radius * sinf(a);
            float z = 0.0f;
            if (!TerrainOK(map, bz, x, y, z))
                continue;
            if (!WallAt(map, x, y, z, cosf(a), sinf(a)))
                continue;
            if (!map->IsInLineOfSight(x, y, z + 0.5f, bx, by, bz + 0.5f, false))
                continue;
            ox = x; oy = y; oz = z;
            return true;
        }
        return false;
    }
    // ---- 禁站扇区（60° 一档 × 6）------------------------------------------------
    //   avoid_sectors: front/right/back/left（逗号分隔）；bit: front=1 right=2 back=4 left=8
    //   扇区索引 si：0=正前, ±1=侧前, ±2=侧后, ±3=正后（±60° 一档）
    inline std::map<uint32, uint8>& AvoidMasks() { static std::map<uint32, uint8> m; return m; }

    inline uint8 ParseAvoidMask(std::string const& text)
    {
        uint8 mask = 0;
        if (text.find("front") != std::string::npos) mask |= 1;
        if (text.find("right") != std::string::npos) mask |= 2;
        if (text.find("back") != std::string::npos) mask |= 4;
        if (text.find("left") != std::string::npos) mask |= 8;
        return mask;
    }

    inline void SetAvoidMasks(std::map<uint32, uint8> const& masks)
    {
        std::scoped_lock lock(PlanMutex());
        AvoidMasks() = masks;
    }

    inline uint8 AvoidMaskFor(uint32 entry)
    {
        std::scoped_lock lock(PlanMutex());
        auto it = AvoidMasks().find(entry);
        return it == AvoidMasks().end() ? 0 : it->second;
    }

    // ---- 朝向规则（2026-10-18 站长口径）-----------------------------------------
    //   away_group 默认：背对队伍；fixed：固定世界角度；open：面向最空旷方向；wall：面向最近的墙。
    //   数据：代码规则表 facingMode / facingDeg（EncounterSpreadPolicy.h）
    enum FacingMode : uint8
    {
        FACING_AWAY_GROUP = 0,
        FACING_FIXED = 1,
        FACING_OPEN = 2,
        FACING_WALL = 3,
    };

    struct FacingRule
    {
        uint8 mode;
        float deg;
        FacingRule() : mode(FACING_AWAY_GROUP), deg(0) {}
    };

    inline std::map<uint32, FacingRule>& FacingRules() { static std::map<uint32, FacingRule> f; return f; }
    inline void SetFacingRules(std::map<uint32, FacingRule> const& rules)
    {
        std::scoped_lock lock(PlanMutex());
        FacingRules() = rules;
    }
    inline FacingRule FacingRuleFor(uint32 entry)
    {
        std::scoped_lock lock(PlanMutex());
        auto it = FacingRules().find(entry);
        return it == FacingRules().end() ? FacingRule() : it->second;
    }
    inline char const* FacingName(uint8 mode)
    {
        switch (mode)
        {
            case FACING_FIXED: return "fixed";
            case FACING_OPEN:  return "open";
            case FACING_WALL:  return "wall";
            default:           return "away_group";
        }
    }

    // 从 BOSS 往 dir 方向能走多远（最远 20 码；地形/遮挡都算）——"空旷度"
    inline float Openness(Map* map, Unit* boss, float dx, float dy)
    {
        float bx = boss->GetPositionX(), by = boss->GetPositionY(), bz = boss->GetPositionZ();
        float best = 0.0f;
        for (float step = 2.0f; step <= 20.0f; step += 2.0f)
        {
            float x = bx + dx * step, y = by + dy * step;
            float z = 0.0f;
            if (!TerrainOK(map, bz, x, y, z))
                break;
            if (!map->IsInLineOfSight(bx, by, bz + 1.0f, x, y, z + 1.0f, false))
                break;
            best = step;
        }
        return best;
    }

    // 计算"BOSS 应该面向的方向"（单位向量）。awayFallback = 背对队伍的基准方向。
    inline void ComputeFaceDir(Map* map, Unit* boss, float baseDX, float baseDY,
                               float& outX, float& outY, uint8& usedMode)
    {
        FacingRule rule = FacingRuleFor(boss->GetEntry());
        usedMode = rule.mode;

        if (rule.mode == FACING_FIXED)
        {
            float rad = rule.deg * 3.14159265f / 180.0f;
            outX = cosf(rad); outY = sinf(rad);
            return;
        }

        if (rule.mode == FACING_OPEN || rule.mode == FACING_WALL)
        {
            float bestX = 0, bestY = 0, bestScore = -1e9f;
            for (int i = 0; i < 16; ++i)
            {
                float a = float(i) * 6.2831853f / 16.0f;
                float dx = cosf(a), dy = sinf(a);
                float openness = Openness(map, boss, dx, dy);
                // open：越空旷越好；wall：越早撞墙越好（但至少 3 码，别把怪顶进模型）
                float score = (rule.mode == FACING_OPEN) ? openness : (openness >= 2.0f && openness <= 10.0f ? 20.0f - openness : -1.0f);
                if (score <= -0.5f) continue;
                // 同分时偏向原基准方向（背对队伍），避免转向后把队伍包住
                score += 0.5f * (dx * baseDX + dy * baseDY);
                if (score > bestScore) { bestScore = score; bestX = dx; bestY = dy; }
            }
            if (bestScore > -0.5f) { outX = bestX; outY = bestY; return; }
            usedMode = FACING_AWAY_GROUP;
        }

        outX = baseDX; outY = baseDY;
    }

    inline uint8 SectorZone(int si)
    {
        if (si == 0) return 1;                 // front
        if (si >= 3 || si <= -3) return 4;     // back
        return si > 0 ? 2 : 8;                 // right / left
    }

    // [硬约束⑤] 非坦克不许站进"禁站扇区"：按 ±60° 逐档跳到最近的允许扇区（半径不变）
    inline void EnforceSectors(float bx, float by, float facing, uint8 mask, float& x, float& y)
    {
        if (!mask)
            return;

        const float PI = 3.14159265f;
        float radius = Dist2d(x, y, bx, by);
        if (radius < 0.1f)
            return;

        float rel = atan2f(y - by, x - bx) - facing;
        while (rel > PI) rel -= 2.0f * PI;
        while (rel < -PI) rel += 2.0f * PI;

        int si = (int)lroundf(rel / (PI / 3.0f));
        if (si > 3) si = 3;
        if (si < -3) si = -3;

        int dir = (rel >= 0.0f) ? 1 : -1;
        for (int step = 0; step < 6 && (mask & SectorZone(si)); ++step)
        {
            si += dir;
            if (si > 3) { si = 3; dir = -1; }
            if (si < -3) { si = -3; dir = 1; }
        }
        if (mask & SectorZone(si))
            return;   // 理论上不会（最多禁 front+back 或 right+left）

        float angle = facing + float(si) * (PI / 3.0f);
        x = bx + radius * cosf(angle);
        y = by + radius * sinf(angle);
    }

    // 从 world 库加载"按模式分类的触发 entry"，每 300s 刷新；表不存在则静默
    inline float RoleBand(uint8 role)
    {
        switch (role)
        {
            case ROLE_TANK:
            case ROLE_MELEE:   return dw::Get("position.band.melee");
            case ROLE_MID:     return dw::Get("position.band.mid_range");
            case ROLE_RANGED:  return dw::Get("position.band.ranged");
            case ROLE_HEALER:  return dw::Get("position.band.healer");
            case ROLE_SANDBAG: return 32.0f;
            default:           return dw::Get("position.band.ranged");
        }
    }

    // ---- 有近战 AOE 的 BOSS（数据：代码规则表 kind=AB_MELEE_AOE）----
    inline std::set<uint32>& MeleeAoeBosses() { static std::set<uint32> s; return s; }

    inline void SetMeleeAoeBosses(std::set<uint32> const& s)
    {
        std::scoped_lock lock(PlanMutex());
        MeleeAoeBosses() = s;
    }

    inline bool IsMeleeAoeBoss(uint32 entry)
    {
        std::scoped_lock lock(PlanMutex());
        return MeleeAoeBosses().count(entry) != 0;
    }

    // 远程/治疗的下限（默认 12；近战 AOE 的 BOSS 抬高）
    inline float RoleMinDistance(uint8 role, uint32 bossEntry)
    {
        if (role != ROLE_MID && role != ROLE_RANGED && role != ROLE_HEALER)
            return 0.0f;
        float lower = dw::Get("position.band.min_range");
        if (IsMeleeAoeBoss(bossEntry))
            lower = std::max(lower, dw::Get("position.melee_aoe_min"));
        return lower;
    }

    // 把 (x,y) 夹进 [下限, 上限] 环带（只对中距/远程/治疗；近战/坦克不动）
    inline void FitRoleBand(uint8 role, uint32 bossEntry, float bx, float by, float& x, float& y, bool clampMaximum = true)
    {
        if (role != ROLE_MID && role != ROLE_RANGED && role != ROLE_HEALER)
            return;
        float upper = RoleBand(role);
        float lower = RoleMinDistance(role, bossEntry);
        if (upper < lower)
            upper = lower;

        float dx = x - bx, dy = y - by;
        float d = sqrtf(dx * dx + dy * dy);
        if (d < 1e-3f) { dx = 1.0f; dy = 0.0f; d = 1.0f; }
        float want = d;
        if (clampMaximum && want > upper) want = upper;
        if (want < lower) want = lower;
        if (fabsf(want - d) > 0.01f)
        {
            x = bx + dx / d * want;
            y = by + dy / d * want;
        }
    }

    // 从**代码规则表**加载"按模式分类的触发 entry"，每 300s 重扫一次（加载的是静态表，
    // 因此幂等、可重复调用）；数据源：EncounterSpreadPolicy.h → AbilityRules()。
    // 坐标仍来自 ai_playerbot_boss_point；这里只装模式/断视线技能/禁站扇区/朝向/近战 AOE。
    inline void EnsureModeEntries()
    {
        static std::mutex m;
        static time_t loadedAt = 0;
        static bool tried = false;

        std::scoped_lock lock(m);
        const time_t now = time(nullptr);
        if (tried && now - loadedAt < 300)
            return;
        tried = true;
        loadedAt = now;

        struct KindMode { uint32 kind; uint8 mode; };
        // kind → 跑位模式。与原表的 category 集合一一对应（default 也走 role_bands）。
        static KindMode const kindModes[] =
        {
            { ai::spread::AB_SPREAD,       MODE_SPREAD },
            { ai::spread::AB_STACK,        MODE_STACK },
            { ai::spread::AB_FRONTAL,      MODE_FRONTAL },
            { ai::spread::AB_KNOCKBACK,    MODE_KNOCKBACK },
            { ai::spread::AB_WALL,         MODE_WALL },
            { ai::spread::AB_TANK_WALL,    MODE_TANK_WALL },
            { ai::spread::AB_LOS,          MODE_LOS_ALL },
            { ai::spread::AB_LOS_PULL,     MODE_LOS_PULL },
            { ai::spread::AB_LOS_BACKLINE, MODE_LOS_BACKLINE },
            { ai::spread::AB_LOS_BREAK,    MODE_LOS_BREAK },
            { ai::spread::AB_ROLE_BANDS,   MODE_ROLE_BANDS },
        };

        size_t ruleCount = 0;
        ai::spread::AbilityRule const* rules = ai::spread::AbilityRules(ruleCount);

        std::map<uint8, std::set<uint32>> entries;
        std::map<uint32, std::set<uint32>> breakSpells;
        std::map<uint32, uint8> masks;
        std::map<uint32, FacingRule> facingRules;
        std::set<uint32> meleeAoe;

        for (size_t i = 0; i < ruleCount; ++i)
        {
            ai::spread::AbilityRule const& rule = rules[i];
            if (!rule.bossEntry)
                continue;
            // owner_entry=0 表示施法单位就是 boss 本体；非 0 时两者都登记（与原表行一致）。
            uint32 const boss = rule.bossEntry;
            uint32 const owner = rule.ownerEntry ? rule.ownerEntry : rule.bossEntry;

            for (KindMode const& km : kindModes)
                if (ai::spread::HasAbilityKind(rule, km.kind))
                {
                    entries[km.mode].insert(boss);
                    entries[km.mode].insert(owner);
                }

            // [2026-10-26 站长口径] los_break 改为**读条触发**：记下每个 boss/owner 的"断视线技能 id"，
            //   只有它正在读这些技能时才进掩体；读条结束就回正常阵型。
            //   只取 los/los_backline/los_break 标注的 spell（heal_threat_pause 的光环不进来）。
            for (size_t s = 0; s < rule.spellCount; ++s)
            {
                uint32 const kind = rule.spells[s].kind;
                uint32 const spell = rule.spells[s].spell;
                if (!spell)
                    continue;
                if (kind != ai::spread::AB_LOS && kind != ai::spread::AB_LOS_BACKLINE
                    && kind != ai::spread::AB_LOS_BREAK)
                    continue;
                breakSpells[boss].insert(spell);
                breakSpells[owner].insert(spell);
            }

            if (rule.avoidSectors && *rule.avoidSectors)
            {
                uint8 const mask = ParseAvoidMask(rule.avoidSectors);
                if (mask)
                {
                    masks[boss] |= mask;
                    masks[owner] |= mask;
                }
            }

            if (rule.facingMode && strcmp(rule.facingMode, "away_group") != 0)
            {
                FacingRule facing;
                if (strcmp(rule.facingMode, "fixed") == 0) facing.mode = FACING_FIXED;
                else if (strcmp(rule.facingMode, "open") == 0) facing.mode = FACING_OPEN;
                else if (strcmp(rule.facingMode, "wall") == 0) facing.mode = FACING_WALL;
                // 未知模式按 away_group 处理（= 原查询的 continue，不写这条规则）。
                if (facing.mode != FACING_AWAY_GROUP)
                {
                    facing.deg = rule.facingDeg;
                    facingRules[boss] = facing;
                    facingRules[owner] = facing;
                }
            }

            // ---- 有近战 AOE 的 BOSS ----
            if (ai::spread::HasAbilityKind(rule, ai::spread::AB_MELEE_AOE))
            {
                meleeAoe.insert(boss);
                meleeAoe.insert(owner);
            }
        }

        SetBreakSpells(breakSpells);
        SetAvoidMasks(masks);
        SetFacingRules(facingRules);
        SetMeleeAoeBosses(meleeAoe);

        SetModeEntries(entries);
        uint32 count = 0;
        for (auto const& kv : entries)
            count += (uint32)kv.second.size();
        sLog.outString("[POSITION] 跑位触发集合: %u 个 entry（%u 种模式）", count, (uint32)entries.size());
    }


    // 硬约束④：与"还没参战的敌对怪"保持距离
    inline bool SafeFromIdleHostiles(Player* leader, float x, float y, std::list<Unit*> const& idle)
    {
        // [统一危险模型 2026-11-20] 改调 hazard::SafeFromIdleHostiles()（kind=IdleMobCircle）：
        //   包络仍是 combat reach + IDLE_MOB_MARGIN，pullback 过滤口径不变。
        return hazard::SafeFromIdleHostiles(leader, x, y, idle);
    }

    // 附近敌对单位扫描（只取"未参战"的用于安全距离；参战的由触发链路处理）
    // ---- 硬约束：当前地面 AOE（hazards）不能站、不能穿 -----------------------
    inline float HazardAvoidanceRadius(Player* bot, float radius)
    {
        // HazardPosition already includes the bot body (or the core's larger
        // persistent-aura retention reach). Do not inflate it a second time.
        (void)bot;
        return radius + HAZARD_MARGIN;
    }

    // [统一危险模型 2026-11-20] 判定改调 hazard::SafeFromStoredHazards()：
    //   `hazards` 值里的每一条现在都自带 hazard::Hazard（kind/source/spell），
    //   几何口径仍是 "2D 距离 <= 有效半径 + HAZARD_MARGIN"，逐条等价于旧实现。
    inline bool SafeFromHazards(Player* bot, float x, float y)
    {
        return hazard::SafeFromStoredHazards(bot, x, y);
    }

    // 槽位被 hazard 覆盖时就近找安全点（3/5/8 码，8 方向）
    inline bool AdjustForHazards(Player* bot, float& x, float& y)
    {
        if (SafeFromHazards(bot, x, y))
            return true;

        static float const radius[] = { 3.0f, 5.0f, 8.0f };
        for (float r : radius)
        {
            for (int i = 0; i < 8; ++i)
            {
                float a = float(i) * 3.14159265f / 4.0f;
                float nx = x + r * cosf(a);
                float ny = y + r * sinf(a);
                if (SafeFromHazards(bot, nx, ny))
                {
                    x = nx;
                    y = ny;
                    return true;
                }
            }
        }
        return false;
    }

    // 战术安全只检查实际落点；路径通行性由原生寻路/碰撞负责。
    inline bool PathSafeFromHazards(Player* bot, float x1, float y1, float z1,
                                    float x2, float y2, float z2)
    {
        return SafeFromHazards(bot, x2, y2);
    }

    inline std::list<Unit*> ScanHostiles(Player* leader, float radius)
    {
        std::list<Unit*> units;
        MaNGOS::AnyUnfriendlyUnitInObjectRangeCheck check(leader, radius);
        MaNGOS::UnitListSearcher<MaNGOS::AnyUnfriendlyUnitInObjectRangeCheck> searcher(units, check);
        Cell::VisitAllObjects((const WorldObject*)leader, searcher, radius);
        return units;
    }

    // 硬约束①：clamp 到 leash 内、不贴脸
    inline void ClampToLeash(float bx, float by, float& x, float& y)
    {
        float d = Dist2d(x, y, bx, by);
        if (d < 0.01f)
            return;
        float want = d;
        if (want > LEASH_DIST) want = LEASH_DIST;
        if (want < MIN_BOSS_DIST) want = MIN_BOSS_DIST;
        if (want != d)
        {
            float k = want / d;
            x = bx + (x - bx) * k;
            y = by + (y - by) * k;
        }
    }

    // 硬约束④：目标点不安全时，在周围试 8 个方向找安全点；找不到返回 false
    inline bool AdjustForIdleHostiles(Player* leader, std::list<Unit*> const& idle, float& x, float& y)
    {
        if (SafeFromIdleHostiles(leader, x, y, idle))
            return true;

        static float const radius[] = { 3.0f, 5.0f, 8.0f };
        for (float r : radius)
        {
            for (int i = 0; i < 8; ++i)
            {
                float a = float(i) * 3.14159265f / 4.0f;
                float nx = x + r * cosf(a);
                float ny = y + r * sinf(a);
                if (SafeFromIdleHostiles(leader, nx, ny, idle))
                {
                    x = nx;
                    y = ny;
                    return true;
                }
            }
        }
        return false;
    }

    inline bool IsBotSlotMember(Player* member)
    {
        return member->GetPlayerbotAI() && !member->isRealPlayer();
    }

    // [跑位分带 2026-10-19 站长口径 v2]
    //   中距离 = 只有暗牧 / 奥法（上限 20 码）
    //   远程   = 其余远程输出 + 治疗（上限 30 码）
    //   下限统一 12 码；有近战 AOE 的 BOSS 再抬高最近距离
    inline uint8 RoleOf(Player* member, Unit* boss)
    {
        if (!member || !boss)
            return ROLE_NONE;

        bool tank=false,healer=false;
        int spec=0;
        bool const frozen=ai::encountergroup::ReadyRole(member,boss,tank,healer,spec);
        // Tank identity must survive target switches and temporary aggro loss.
        if (frozen?tank:PlayerbotAI::IsTank(member))
            return ROLE_TANK;
        if (frozen?healer:PlayerbotAI::IsHeal(member))
            return ROLE_HEALER;

        if(!frozen)spec=AiFactory::GetPlayerSpecTab(member);
        switch (member->getClass())
        {
            case CLASS_MAGE:
                return spec == 0 ? ROLE_MID : ROLE_RANGED;   // 奥术=中距，火焰/冰霜=远程
            case CLASS_PRIEST:
                return spec == 2 ? ROLE_MID : ROLE_RANGED;   // 暗影=中距，戒律/神圣=远程
            case CLASS_HUNTER:
            case CLASS_WARLOCK:
                return ROLE_RANGED;
            case CLASS_DRUID:
                return spec == 1 ? ROLE_MELEE : ROLE_RANGED; // 野性=近战，平衡=远程
            case CLASS_SHAMAN:
                return spec == 1 ? ROLE_MELEE : ROLE_RANGED; // 增强=近战，元素=远程
            case CLASS_PALADIN:
                return spec == 2 ? ROLE_MELEE : ROLE_RANGED; // 惩戒=近战
            case CLASS_WARRIOR:
            case CLASS_ROGUE:
            default:
                return ROLE_MELEE;
        }
    }



    // [LOS 2026-10-19 站长口径] 远程/治疗/中距离的槽位必须能“看见”BOSS，否则会站成卡视角、放不出技能。
    inline bool SlotHasLosTo(Unit* boss, Map* map, float x, float y, float z)
    {
        if (!map || !boss)
            return true;
        float const eye = 1.5f;
        return map->IsInLineOfSight(x, y, z + eye,
            boss->GetPositionX(), boss->GetPositionY(), boss->GetPositionZ() + eye, false);
    }

    // 槽位被墙/柱子挡住时，围绕原点找 3/5/8 码内“有视线 + 地面合法 + 无 hazard”的点。
    inline bool AdjustForLos(Player* member, Map* map, Unit* boss, float& x, float& y, float& z)
    {
        if (SlotHasLosTo(boss, map, x, y, z))
            return true;

        static float const radius[] = { 3.0f, 5.0f, 8.0f };
        for (float r : radius)
        {
            for (int i = 0; i < 8; ++i)
            {
                float const a = float(i) * 3.14159265f / 4.0f;
                float const nx = x + r * cosf(a);
                float const ny = y + r * sinf(a);
                float ground = z;
                if (!TerrainOK(map, z, nx, ny, ground))
                    continue;
                if (!SafeFromHazards(member, nx, ny))
                    continue;
                if (!SlotHasLosTo(boss, map, nx, ny, ground))
                    continue;
                x = nx;
                y = ny;
                z = ground;
                return true;
            }
        }
        return false;
    }

    inline bool EngagedByParty(Player* bot, Unit* source)
    {
        if (!bot || !bot->IsInWorld() || bot->IsBeingTeleported() || !source
            || !source->IsAlive() || !source->IsInWorld() || !source->IsInMap(bot)
            || !source->IsInCombat()) return false;
        auto involved = [&](Player* member)
        {
            if (!member || !member->IsAlive() || !member->IsInWorld()
                || member->IsBeingTeleported() || !member->IsInMap(bot)) return false;
            if (source->GetVictim() == member || source->getThreatManager().getThreat(member) > 0) return true;
            if (Pet* pet = member->GetPet())
                if (source->GetVictim() == pet || source->getThreatManager().getThreat(pet) > 0) return true;
            return false;
        };
        if (ai::IsPartyEscort(bot, source->GetVictim())
            && bot->IsWithinDistInMap(source->GetVictim(), sPlayerbotAIConfig.sightDistance)) return true;
        if (involved(bot)) return true;
        if (Group* group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                if (involved(ref->getSource())) return true;
        return false;
    }

    // Current-spell slots may retain a finished spell until the next core update.
    // Inspect both slots so an unrelated generic spell cannot hide a live channel.
    inline Spell* LiveMechanicCast(Unit* source, uint32 spell)
    {
        if (!source) return nullptr;
        for (CurrentSpellTypes type : { CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL })
        {
            Spell* cast = source->GetCurrentSpell(type);
            if (!cast || !cast->m_spellInfo || cast->m_spellInfo->Id != spell) continue;
            uint32 const state = cast->getState();
            if (state == SPELL_STATE_CASTING || state == SPELL_STATE_DELAYED || state == SPELL_STATE_CHANNELING)
                return cast;
        }
        return nullptr;
    }

    struct CastCoverOwner { ObjectGuid source; uint32 spell = 0; };
    inline std::mutex& CastCoverMutex() { static std::mutex m; return m; }
    inline std::map<uint32, CastCoverOwner>& CastCoverOwners() { static std::map<uint32, CastCoverOwner> owners; return owners; }
    inline void SetCastCover(Player* bot, Unit* source, uint32 spell)
    {
        std::lock_guard<std::mutex> lock(CastCoverMutex());
        if (source) CastCoverOwners()[bot->GetGUIDLow()] = {source->GetObjectGuid(),spell};
        else CastCoverOwners().erase(bot->GetGUIDLow());
    }
    inline bool CastCoverActive(Player* bot)
    {
        if (!bot || !bot->IsInWorld() || bot->IsBeingTeleported()) return false;
        CastCoverOwner owner;
        {
            std::lock_guard<std::mutex> lock(CastCoverMutex());
            auto const it=CastCoverOwners().find(bot->GetGUIDLow());
            if(it==CastCoverOwners().end())return false;
            owner=it->second;
        }
        PlayerbotAI* ai=bot->GetPlayerbotAI();
        Unit* source=ai?ai->GetUnit(owner.source):nullptr;
        if(!EngagedByParty(bot,source))return false;
        return LiveMechanicCast(source, owner.spell) != nullptr;
    }

    // 第 3 个参数是可选的失败原因（DESIGN §6.1：分配缺失 / lookup 拒绝 / 不可移动
    // 必须分开计数，不能都算成"容量不足"）。默认值在文件顶部的声明里。
    inline bool SlotFor(Player* bot, Slot& out, char const** reason)
    {
        auto deny = [&](char const* why) { if (reason) *reason = why; return false; };
        if (!bot || !bot->IsAlive() || bot->HasCharmer() || CastCoverActive(bot))
            return deny(!bot || !bot->IsAlive() ? "not_alive" : bot->HasCharmer() ? "controlled"
                : "cover");
        bool const partyHazard = aurahazard::PartyActive(bot);
        MechanicHazardFn const mayShareHazard = MechanicHazardProvider();
        // An elected emergency mechanic owns the marked player too; the
        // encounter combines evacuation with the aura's separation constraint.
        if (partyHazard && (!mayShareHazard || !mayShareHazard(bot)))
            return deny("hazard");
        Group* group = bot->GetGroup();
        if (!group)
            return deny("no_group");

        // 优先级 2：机制槽位（Murmur 两状态等）。命中即返回，通用阵型不再参与。
        if (MechanicActiveFn active = MechanicActiveProvider())
        {
            if (active(bot))
            {
                if (MechanicSlotFn slot = MechanicSlotProvider())
                {
                    Slot mechanic;
                    if (slot(bot, mechanic))
                    {
                        if (reason) *reason = "mechanic";
                        out = mechanic;
                        return true;
                    }
                }
            }
        }

        // A provider may admit a hazard-safe emergency mechanic, never ordinary
        // seats/formations while a named party aura is active.
        if (partyHazard) return deny("hazard");
        if (encounteradds::PolicyBoss(bot)) return deny("boss_policy");

        // 优先级 3：座位（EncounterSpread 的 Maiden/Curator 等），只提供槽位，
        // 移动由 MoveToPartySlotAction 统一执行。
        if (SeatActiveFn seatActive = SeatActiveProvider())
        {
            if (seatActive(bot))
            {
                if (SeatSlotFn seatSlot = SeatSlotProvider())
                {
                    Slot seat;
                    if (seatSlot(bot, seat))
                    {
                        if (reason) *reason = "seats";
                        out = seat;
                        return true;
                    }
                }
            }
        }

        auto strategySnapshot = encounterstrategy::Acquire();
        std::scoped_lock lock(PlanMutex());
        auto it = Plans().find(group->GetId());
        if (it == Plans().end())
            return deny("no_plan");
        if (it->second.strategyGeneration && it->second.strategyGeneration != strategySnapshot->generation)
            return deny("generation");

        if (!bot->IsInWorld() || it->second.mapId != bot->GetMapId()
            || it->second.instanceId != bot->GetInstanceId())
            return deny("map");

        // 阵型过期（决策者没在刷新）⇒ 不再按旧点走，避免"追着已经作废的槽位跑"
        if (it->second.computedAt &&
            WorldTimer::getMSTimeDiff(it->second.computedAt, WorldTimer::getMSTime()) > 3000)
            return deny("stale");

        bool const combatLos = it->second.mode == MODE_LOS_ALL || it->second.mode == MODE_LOS_BACKLINE
            || it->second.mode == MODE_LOS_BREAK;
        auto liveLosSource = [&](Unit* source)
        {
            if (!source || source->GetEntry() != it->second.bossEntry || !EngagedByParty(bot, source)) return false;
            auto const spells = BreakSpells().find(source->GetEntry());
            if (spells == BreakSpells().end()) return false;
            for (uint32 spell : spells->second)
                if (LiveMechanicCast(source, spell)) return true;
            return false;
        };
        if (combatLos)
        {
            bool engaged = false;
            for (GroupReference* ref = group->GetFirstMember(); ref && !engaged; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (!member || !member->IsInWorld() || !member->IsInMap(bot)) continue;
                Unit* victim = member->GetVictim();
                if (liveLosSource(victim)) engaged = true;
                for (Unit* enemy : member->getAttackers())
                    if (liveLosSource(enemy)) engaged = true;
            }
            if (!engaged) return deny("los_idle");
        }
        for (std::vector<Slot>::const_iterator i = it->second.slots.begin(); i != it->second.slots.end(); ++i)
            if (i->guid == bot->GetGUIDLow()) { if (reason) *reason = "formation"; out = *i; return true; }
        return deny("missing");
    }

    // ---- 未登记阵型数据的 BOSS 兜底（2026-10-19 站长口径）------------------
    //   数据源：tbccharacters.ai_playerbot_boss_strategy（登记表，5 分钟重扫）
    //   判定：登记表 / ScriptName "boss_" / 世界 BOSS（rank>=3）⇒ 进默认阵型
    inline std::set<uint32>& RegisteredBosses() { static std::set<uint32> s; return s; }

    inline void EnsureRegisteredBosses()
    {
        static bool tried = false;
        static time_t loadedAt = 0;
        time_t now = time(0);
        if (tried && now - loadedAt < 300)
            return;
        tried = true;
        loadedAt = now;

        std::set<uint32> set;
        std::unique_ptr<QueryResult> res = CharacterDatabase.Query("SELECT entry FROM ai_playerbot_boss_strategy");
        if (res)
        {
            do
            {
                set.insert(res->Fetch()[0].GetUInt32());
            } while (res->NextRow());
        }

        std::scoped_lock lock(PlanMutex());
        RegisteredBosses() = set;
    }

    inline bool IsBossLike(Unit* unit)
    {
        Creature* creature = dynamic_cast<Creature*>(unit);
        if (!creature)
            return false;
        CreatureInfo const* info = creature->GetCreatureInfo();
        if (!info)
            return false;

        {
            std::scoped_lock lock(PlanMutex());
            if (RegisteredBosses().count(creature->GetEntry()))
                return true;
        }

        std::string script = creature->GetScriptName();
        if (script.size() > 5 && script.compare(0, 5, "boss_") == 0)
            return true;

        return info->Rank >= 3;      // CREATURE_ELITE_WORLDBOSS
    }

    // [2026-10-26 站长口径] los_break 只在"正在读断视线技能"时生效（变形术/魔爆术这类）。
    inline bool IsCastingBreakSpell(Unit* unit)
    {
        Creature* c = dynamic_cast<Creature*>(unit);
        if (!c)
            return false;
        std::set<uint32> ids;
        {
            std::scoped_lock lock(PlanMutex());
            auto it = BreakSpells().find(c->GetEntry());
            if (it == BreakSpells().end() || it->second.empty())
                return false;
            ids = it->second;
        }
        for (uint32 spell : ids)
            if (LiveMechanicCast(c, spell)) return true;
        return false;
    }

    inline Unit* TrackedConeEnemy(Player* bot, encounterstrategy::Rule* rule = nullptr, uint64* generation = nullptr)
    {
        if (!bot || !bot->IsInWorld() || !bot->GetGroup()) return nullptr;
        auto snapshot = encounterstrategy::Acquire();
        auto engaged = [&](Unit* enemy) -> bool
        {
            if (!enemy || !enemy->IsAlive() || !enemy->IsInMap(bot) || !enemy->IsInCombat()) return false;
            auto configured = snapshot->Find(bot->GetMapId(), enemy->GetEntry());
            if (!configured || configured->executor != encounterstrategy::Executor::TrackedCone) return false;
            if (rule) *rule = *configured;
            if (generation) *generation = snapshot->generation;
            return true;
        };
        if (engaged(bot->GetVictim())) return bot->GetVictim();
        if (Group* group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (!member || !member->IsAlive() || !member->IsInWorld() || !member->IsInMap(bot)) continue;
                if (engaged(member->GetVictim())) return member->GetVictim();
                for (Unit* enemy : member->getAttackers()) if (engaged(enemy)) return enemy;
            }
        return nullptr;
    }

    inline Spell* TrackedConeChannel(Unit* boss, encounterstrategy::Rule const& rule)
    {
        Spell* cast = boss ? boss->GetCurrentSpell(CURRENT_CHANNELED_SPELL) : nullptr;
        return cast && cast->m_spellInfo && cast->m_spellInfo->Id == rule.channelSpell ? cast : nullptr;
    }

    inline bool TrackedConeActive(Player* bot)
    {
        encounterstrategy::Rule rule;
        Unit* enemy = TrackedConeEnemy(bot, &rule);
        return enemy && TrackedConeChannel(enemy, rule);
    }

    inline bool EncounterPoisonTotem(Player* bot)
    {
        encounterstrategy::Rule rule;
        return TrackedConeEnemy(bot, &rule) && rule.poisonTotem;
    }

    inline bool EncounterPoisoned(Player* bot, Player* member)
    {
        encounterstrategy::Rule rule;
        return TrackedConeEnemy(bot, &rule) && rule.poisonTotem
            && ((rule.poisonAura && member->HasAura(rule.poisonAura))
                || (rule.heroicPoisonAura && member->HasAura(rule.heroicPoisonAura)));
    }

    inline float TrackedConeRadius(Unit* boss, encounterstrategy::Rule const& rule)
    {
        SpellEntry const* damage = sSpellTemplate.LookupEntry<SpellEntry>(rule.damageSpell);
        if (!damage) return 0.0f;
        SpellRadiusEntry const* radius = sSpellRadiusStore.LookupEntry(damage->EffectRadiusIndex[rule.radiusEffect]);
        return radius ? GetSpellRadius(radius) + (boss->IsMoving() && !boss->IsWalking() ? AOE_LEEWAY : 0.0f) : 0.0f;
    }

    inline float TrackedConeAngle(encounterstrategy::Rule const& rule)
    {
        SpellCone const* cone = sSpellCones.LookupEntry<SpellCone>(rule.damageSpell);
        return cone ? fabsf(cone->coneAngle) * float(M_PI) / 180.0f : rule.coneDegrees * float(M_PI) / 180.0f;
    }

    inline bool TrackedConeUnsafe(Player* member, Unit* boss, float x, float y, float z, encounterstrategy::Rule const& rule)
    {
        Spell* channel = TrackedConeChannel(boss, rule);
        if (!channel) return false;
        Unit* selected = channel->m_targets.getUnitTarget();
        float const bearing = selected ? atan2f(selected->GetPositionY() - boss->GetPositionY(),
            selected->GetPositionX() - boss->GetPositionX()) : boss->GetOrientation();
        return quagmirran::Unsafe(x - boss->GetPositionX(), y - boss->GetPositionY(), z - boss->GetPositionZ(),
            TrackedConeRadius(boss, rule), member->GetCombatReach(), boss->GetOrientation(), bearing,
            TrackedConeAngle(rule), selected == member);
    }

    // 安全裕量版：锥角两侧各加 angleMarginRad，半径加 radiusMargin。
    // 只给"临时点位"与"离开危险后不许再入锥"的判定用；容量统计仍用精确几何。
    inline bool TrackedConeUnsafeEx(Player* member, Unit* boss, float x, float y, float z,
        encounterstrategy::Rule const& rule, float angleMarginRad, float radiusMargin)
    {
        Spell* channel = TrackedConeChannel(boss, rule);
        if (!channel) return false;
        Unit* selected = channel->m_targets.getUnitTarget();
        float const bearing = selected ? atan2f(selected->GetPositionY() - boss->GetPositionY(),
            selected->GetPositionX() - boss->GetPositionX()) : boss->GetOrientation();
        return quagmirran::Unsafe(x - boss->GetPositionX(), y - boss->GetPositionY(), z - boss->GetPositionZ(),
            TrackedConeRadius(boss, rule) + radiusMargin, member->GetCombatReach(),
            boss->GetOrientation(), bearing, TrackedConeAngle(rule) + 2.0f * angleMarginRad, selected == member);
    }

    // =======================================================================
    // [2026-11-17 锥容量 + 点名临时跑位] 共享组状态（DESIGN.md §5.1）
    //
    // 为什么必须共享：channelEpoch / targetRevision 是全队口径。如果每个 bot 各生成一份，
    //   plan_ms=150 的节流会变成"每人一份"，临时点也会互相打架（A 已经冻结点位，
    //   B 还在按旧 epoch 重算）。
    //
    // 状态键 = group + map + instance + boss 完整 GUID；combatEpoch 表示"这一场战斗"，
    //   用于日志 pull_id 与 alpha0 基准角。通道有→无：channelEndMs 记录下来，
    //   300ms 连续确认后才进 Recover（DESIGN §5.1/§5.3）。
    // =======================================================================
    enum TcPhase : uint8
    {
        TC_BASE = 0,            // 无有效引导：常规阵型
        TC_AWAIT_TARGET = 1,    // 有 channel 但点名对象未解析：按 facing 单锥保守避险
        TC_EVADE = 2,           // 点名已确定，正在跑临时点
        TC_SELECTED_HOLD = 3,   // 被点名的坦克：钉住，不横移
        TC_SAFE_HOLD = 4,       // 已到临时安全点：持位，允许施法/治疗
        TC_RECOVER = 5,         // 引导结束后回位
    };

    inline char const* TcPhaseName(uint8 phase)
    {
        switch (phase)
        {
            case TC_AWAIT_TARGET: return "await_target";
            case TC_EVADE: return "evade";
            case TC_SELECTED_HOLD: return "selected_hold";
            case TC_SAFE_HOLD: return "safe_hold";
            case TC_RECOVER: return "recover";
            default: return "base";
        }
    }

    enum TcCounter : uint8
    {
        TC_CTR_EVALUATED = 0,
        TC_CTR_NO_SLOT = 1,
        TC_CTR_LOOKUP_DENIED = 2,
        TC_CTR_PATH_FAIL = 3,
        TC_CTR_BLOCKED = 4,
        TC_CTR_CAPACITY_FAIL = 5,
        TC_CTR_EVADE_ISSUED = 6,
        TC_CTR_PREEMPT = 7,
        TC_CTR_CANCEL = 8,
        TC_CTR_MAX = 9,
    };

    struct TcBot
    {
        uint8 phase = TC_BASE;
        bool hasSlot = false;
        float x = 0.0f, y = 0.0f, z = 0.0f;              // 当前临时/回位目标
        bool hasBase = false;
        float baseX = 0.0f, baseY = 0.0f, baseZ = 0.0f;  // 引导前的基准点（Recover 首选）
        uint32 issuedAt = 0;
        uint32 arrivedAt = 0;
        uint32 planVersion = 0;
        uint32 spline = 0;                                // 本执行器记录的在途 spline
        uint32 firstSeenAt = 0;                           // resolved 后首次可见
        uint32 latencyMs = 0;                             // resolved -> 首次发令
        float issueX = 0.0f, issueY = 0.0f, issueZ = 0.0f;
        float lastX = 0.0f, lastY = 0.0f, lastZ = 0.0f;   // 位移追踪
        uint32 lastSeenAt = 0;
        bool alreadySafe = false;
        bool capacityViolation = false;
    };

    struct TcGroup
    {
        bool used = false;
        uint32 groupId = 0, mapId = 0, instanceId = 0;
        uint64 bossGuid = 0;
        uint32 generation = 0;
        uint32 combatEpoch = 1;
        uint32 channelEpoch = 0;
        uint32 targetRevision = 0;
        uint64 targetGuid = 0;
        bool channelActive = false;
        uint32 firstSeenMs = 0;       // 本次 channel 首次出现
        uint32 resolvedMs = 0;        // 目标解析时刻（0=尚未解析）
        uint32 channelEndMs = 0;      // 最近一次引导结束时刻
        bool recoverDue = false;      // 结束已满 300ms
        uint32 planVersion = 0;
        uint32 lastPlanAt = 0;
        uint32 lastPlanMs = 0;
        bool forceNext = false;       // 目标确定/切换后首个决策绕过 plan_ms
        float alpha0 = 0.0f;          // 本场战斗冻结的基准角（DESIGN §4.1）
        bool alpha0Set = false;
        uint32 capacity = 0;          // 最近一次计划生效的 N
        uint32 windowMax = 0;         // 最近一次计划的无裕量预测窗口
        // 观测计数（内部每次累计，1 秒差值与 pull 总量都由这里出，DESIGN §6.1）
        uint64 counters[TC_CTR_MAX] = {};
        uint32 slotMissingSince = 0;
        uint32 slotMissingMaxMs = 0;
        uint32 lastCountersLog = 0;
        std::map<uint32, TcBot> bots;
    };

    inline std::mutex& TcMutex() { static std::mutex m; return m; }
    inline std::map<uint32, TcGroup>& TcGroups() { static std::map<uint32, TcGroup> g; return g; }
    // 进程里出现过 tracked_cone 战斗之前，追击热路径不碰 TcMutex（TcHoldsSlot 早退）。
    inline std::atomic<bool>& TcActiveFlag() { static std::atomic<bool> flag(false); return flag; }

    inline std::string TcKeys(TcGroup const& g)
    {
        char buf[320];
        std::snprintf(buf, sizeof(buf),
            "ms=%u map=%u inst=%u group=%u boss_guid=%llu pull_id=%u generation=%llu "
            "channel_epoch=%u target_revision=%u plan_version=%u",
            WorldTimer::getMSTime(), g.mapId, g.instanceId, g.groupId,
            static_cast<unsigned long long>(g.bossGuid), g.combatEpoch,
            static_cast<unsigned long long>(g.generation), g.channelEpoch,
            g.targetRevision, g.planVersion);
        return std::string(buf);
    }

    // 每个 bot 每次决策 tick 记一次，用于真值统计（不能用日志行数反推 tick）。
    inline void TcCounterAdd(Player* bot, TcCounter counter, uint64 amount = 1)
    {
        if (!bot || !bot->GetGroup()) return;
        std::scoped_lock lock(TcMutex());
        auto it = TcGroups().find(bot->GetGroup()->GetId());
        if (it == TcGroups().end()) return;
        it->second.counters[counter] += amount;
    }

    // channel / target / generation 的状态迁移。返回迁移后的状态副本。
    // 注意：只处理"组级"迁移；每名成员落在哪个 phase 由 ComputeTrackedCone 决定。
    inline TcGroup TcReconcile(Player* leader, Unit* boss, encounterstrategy::Rule const& rule,
        Spell* channel, uint64 generation)
    {
        std::scoped_lock lock(TcMutex());
        uint32 const groupId = leader->GetGroup()->GetId();
        TcGroup& g = TcGroups()[groupId];
        TcActiveFlag().store(true, std::memory_order_relaxed);
        uint32 const now = WorldTimer::getMSTime();
        uint64 const bossGuid = boss->GetObjectGuid().GetRawValue();
        bool const sameEncounter = g.used && g.mapId == leader->GetMapId()
            && g.instanceId == leader->GetInstanceId() && g.bossGuid == bossGuid;
        if (!sameEncounter)
        {
            uint32 const combatEpoch = g.used ? g.combatEpoch + 1 : 1;
            g = TcGroup();
            g.used = true;
            g.groupId = groupId;
            g.mapId = leader->GetMapId();
            g.instanceId = leader->GetInstanceId();
            g.bossGuid = bossGuid;
            g.combatEpoch = combatEpoch;
        }
        if (g.generation != generation)
        {
            // 配置 generation 变化：作废旧分配，但保留每 bot 的 phase 让执行器
            // 重新校验在途端点（DESIGN §5.1：generation 变化作废旧分配）。
            g.generation = generation;
            g.forceNext = true;
            for (auto& pair : g.bots)
                pair.second.planVersion = 0;
        }
        Unit* target = channel ? channel->m_targets.getUnitTarget() : nullptr;
        bool const resolved = channel && target && target->IsAlive() && target->IsInMap(leader);
        uint64 const targetGuid = resolved ? target->GetObjectGuid().GetRawValue() : 0;
        if (!g.channelActive)
        {
            if (channel)
            {
                // 新的有效引导：新 epoch（同一目标的连续两次引导也必须是新 epoch）
                ++g.channelEpoch;
                g.channelActive = true;
                g.firstSeenMs = now ? now : 1;
                g.resolvedMs = resolved ? (now ? now : 1) : 0;
                g.targetGuid = targetGuid;
                g.targetRevision = 0;
                g.channelEndMs = 0;
                g.recoverDue = false;
                g.forceNext = true;
                for (auto& pair : g.bots)
                    pair.second.phase = TC_AWAIT_TARGET;
                sLog.outError("[TRACKED-CONE] event=channel begin %s target_pending=%u target_guid=%llu "
                    "facing=%.3f actual_angle=%.1f radius=%.2f",
                    TcKeys(g).c_str(), uint32(!resolved),
                    static_cast<unsigned long long>(targetGuid), boss->GetOrientation(),
                    TrackedConeAngle(rule) * 180.0f / float(M_PI), TrackedConeRadius(boss, rule));
            }
        }
        else if (!channel)
        {
            g.channelActive = false;
            g.channelEndMs = now ? now : 1;
            g.forceNext = false;
            g.recoverDue = false;
            sLog.outError("[TRACKED-CONE] event=channel end %s target_guid=%llu resolved_ms=%u",
                TcKeys(g).c_str(), static_cast<unsigned long long>(g.targetGuid), g.resolvedMs);
        }
        else if (resolved && targetGuid != g.targetGuid)
        {
            // 目标切换（同一 channel 内换人）：新 revision，冻结新 bearing，节流立即作废
            g.targetGuid = targetGuid;
            ++g.targetRevision;
            g.resolvedMs = now ? now : 1;
            g.forceNext = true;
            sLog.outError("[TRACKED-CONE] event=channel target_changed %s target_guid=%llu facing=%.3f",
                TcKeys(g).c_str(), static_cast<unsigned long long>(targetGuid), boss->GetOrientation());
        }
        else if (resolved && !g.resolvedMs)
        {
            g.resolvedMs = now ? now : 1;      // target 从无到有：首个决策不等 plan_ms
            g.forceNext = true;
            sLog.outError("[TRACKED-CONE] event=channel target_resolved %s target_guid=%llu resolved_ms=%u",
                TcKeys(g).c_str(), static_cast<unsigned long long>(targetGuid), g.resolvedMs);
        }
        else if (!resolved && g.targetGuid)
        {
            // channel 还在但 target 对象失效（刚结束尚未清空一类）：退回保守 facing 判断
            g.targetGuid = 0;
            g.forceNext = true;
            sLog.outError("[TRACKED-CONE] event=channel target_pending %s", TcKeys(g).c_str());
        }
        if (!g.channelActive && g.channelEndMs
            && WorldTimer::getMSTimeDiff(g.channelEndMs, now) >= 300)
        {
            if (!g.recoverDue)
                sLog.outError("[TRACKED-CONE] event=channel recover_due %s", TcKeys(g).c_str());
            g.recoverDue = true;
        }
        // 1 秒一次 counters 差分（DESIGN §6.1：内部累计，不用日志行数估算 tick）
        if (!g.lastCountersLog || WorldTimer::getMSTimeDiff(g.lastCountersLog, now) >= 1000)
        {
            if (g.lastCountersLog)
                sLog.outError("[TRACKED-CONE] event=counters %s evaluated_bot_ticks=%llu "
                    "no_slot_bot_ticks=%llu lookup_denied_ticks=%llu path_fail_ticks=%llu "
                    "blocked_ticks=%llu capacity_fail_plans=%llu evade_issued=%llu preempt=%llu "
                    "cancel=%llu slot_missing_max_ms=%u",
                    TcKeys(g).c_str(),
                    static_cast<unsigned long long>(g.counters[TC_CTR_EVALUATED]),
                    static_cast<unsigned long long>(g.counters[TC_CTR_NO_SLOT]),
                    static_cast<unsigned long long>(g.counters[TC_CTR_LOOKUP_DENIED]),
                    static_cast<unsigned long long>(g.counters[TC_CTR_PATH_FAIL]),
                    static_cast<unsigned long long>(g.counters[TC_CTR_BLOCKED]),
                    static_cast<unsigned long long>(g.counters[TC_CTR_CAPACITY_FAIL]),
                    static_cast<unsigned long long>(g.counters[TC_CTR_EVADE_ISSUED]),
                    static_cast<unsigned long long>(g.counters[TC_CTR_PREEMPT]),
                    static_cast<unsigned long long>(g.counters[TC_CTR_CANCEL]),
                    g.slotMissingMaxMs);
            g.lastCountersLog = now ? now : 1;
        }
        return g;
    }

    inline TcBot TcBotState(Player* bot, TcGroup* groupOut = nullptr)
    {
        if (!bot || !bot->GetGroup()) return TcBot();
        std::scoped_lock lock(TcMutex());
        auto it = TcGroups().find(bot->GetGroup()->GetId());
        if (it == TcGroups().end()) return TcBot();
        if (groupOut) *groupOut = it->second;
        auto b = it->second.bots.find(bot->GetGUIDLow());
        return b == it->second.bots.end() ? TcBot() : b->second;
    }

    // 计划侧写状态：phase + 临时/回位点 + already_safe 标记。
    inline void TcBotStateSet(Player* bot, uint8 phase, bool hasSlot, float x, float y, float z,
        bool alreadySafe)
    {
        if (!bot || !bot->GetGroup()) return;
        std::scoped_lock lock(TcMutex());
        auto it = TcGroups().find(bot->GetGroup()->GetId());
        if (it == TcGroups().end()) return;
        TcGroup& group = it->second;
        TcBot& state = group.bots[bot->GetGUIDLow()];
        state.phase = phase;
        state.hasSlot = hasSlot;
        state.alreadySafe = alreadySafe;
        if (hasSlot) { state.x = x; state.y = y; state.z = z; }
        uint32 const now = WorldTimer::getMSTime();
        if (phase == TC_EVADE || phase == TC_SELECTED_HOLD || phase == TC_SAFE_HOLD)
        {
            if (!state.firstSeenAt) state.firstSeenAt = now ? now : 1;
            if (group.resolvedMs && !state.latencyMs)
                state.latencyMs = WorldTimer::getMSTimeDiff(group.resolvedMs, now ? now : 1);
        }
        state.lastSeenAt = now;
    }

    // slot_missing 的连续时长（DESIGN §6.1 counters）。missing=false 时清零计时。
    inline void TcNoteSlotMissing(Player* bot, bool missing)
    {
        if (!bot || !bot->GetGroup()) return;
        std::scoped_lock lock(TcMutex());
        auto it = TcGroups().find(bot->GetGroup()->GetId());
        if (it == TcGroups().end()) return;
        uint32 const now = WorldTimer::getMSTime();
        if (!missing) { it->second.slotMissingSince = 0; return; }
        if (!it->second.slotMissingSince) it->second.slotMissingSince = now ? now : 1;
        else it->second.slotMissingMaxMs = std::max(it->second.slotMissingMaxMs,
            WorldTimer::getMSTimeDiff(it->second.slotMissingSince, now ? now : 1));
    }

    // "临时安全点是否仍然拥有我的移动" —— 追击/射程修正入口用它做局部持位。
    // 只承认 SafeHold/Evade/SelectedHold 且当前引导仍在的短租约；不抢地面危险等更高优先级。
    inline bool TcHoldsSlot(Player* bot, TcBot* out = nullptr)
    {
        if (!bot || !bot->IsInWorld() || !bot->GetGroup()) return false;
        if (!TcActiveFlag().load(std::memory_order_relaxed)) return false;
        std::scoped_lock lock(TcMutex());
        auto it = TcGroups().find(bot->GetGroup()->GetId());
        if (it == TcGroups().end()) return false;
        TcGroup const& g = it->second;
        if (!g.used) return false;
        // 只有"有效引导"期间，或引导结束后 300ms 的连续确认窗口内才算持位
        //（DESIGN §5.1：结束连续确认 300ms 后进 Recover，期间仍按保守危险判断）。
        bool const holding = g.channelActive
            || (g.channelEndMs && WorldTimer::getMSTimeDiff(g.channelEndMs, WorldTimer::getMSTime()) < 300);
        if (!holding) return false;
        if (g.mapId != bot->GetMapId() || g.instanceId != bot->GetInstanceId()) return false;
        auto b = g.bots.find(bot->GetGUIDLow());
        if (b == g.bots.end() || !b->second.hasSlot) return false;
        uint8 const phase = b->second.phase;
        if (phase != TC_SAFE_HOLD && phase != TC_EVADE && phase != TC_SELECTED_HOLD) return false;
        if (out) *out = b->second;
        return true;
    }

    // 普通追击/射程修正想去 (x,y,z)：会离开当前安全临时槽或重新进锥 ⇒ 拒绝并记 owner guard。
    // 返回 true = 允许（包括"在安全槽内的微调"）。
    inline bool TcMayMoveTo(Player* bot, float x, float y, float z)
    {
        TcBot held;
        if (!TcHoldsSlot(bot, &held)) return true;
        // 追击入口是热路径：拒绝日志按 bot 每秒一条，计数器每次累计。
        auto noteBlocked = [&](char const* reason, char const* detail)
        {
            TcCounterAdd(bot, TC_CTR_BLOCKED);
            static std::mutex logMutex;
            static std::map<uint32, uint32> lastLog;
            uint32 const now = WorldTimer::getMSTime();
            {
                std::lock_guard<std::mutex> guard(logMutex);
                uint32& at = lastLog[bot->GetGUIDLow()];
                if (at && WorldTimer::getMSTimeDiff(at, now) < 1000) return;
                at = now ? now : 1;
            }
            sLog.outError("[TRACKED-CONE] event=decision decision=blocked_owner_guard bot=%s guid=%u "
                "reason=%s detail=%s phase=%s from=%.2f,%.2f,%.2f to=%.2f,%.2f,%.2f slot=%.2f,%.2f,%.2f",
                bot->GetName(), bot->GetGUIDLow(), reason, detail, TcPhaseName(held.phase),
                bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), x, y, z,
                held.x, held.y, held.z);
        };
        float const dx = x - held.x, dy = y - held.y, dz = z - held.z;
        if (dx*dx + dy*dy + dz*dz > 4.0f)   // 2 码以外算"离开临时槽"
        {
            noteBlocked("leave_slot", "owner_guard");
            return false;
        }
        encounterstrategy::Rule rule;
        if (Unit* boss = TrackedConeEnemy(bot, &rule))
            if (TrackedConeUnsafeEx(bot, boss, x, y, z, rule, 2.0f * float(M_PI) / 180.0f, 0.0f))
            {
                noteBlocked("cone_reentry", "owner_guard");
                return false;
            }
        return true;
    }

    inline bool HasEpochBreath(Unit const* boss)
    {
        return boss && (boss->GetEntry() == 18096 || boss->GetEntry() == 20531);
    }

    inline bool EpochBreathUnsafe(Unit* boss, float x, float y)
    {
        if (!HasEpochBreath(boss))
            return false;
        float const dx = x - boss->GetPositionX();
        float const dy = y - boss->GetPositionY();
        float const distance = sqrtf(dx * dx + dy * dy);
        if (distance < 0.1f) return true;
        if (SpellEntry const* spell = sSpellTemplate.LookupEntry<SpellEntry>(31914))
        {
            float radius = 0.0f;
            for (uint8 effect = 0; effect < MAX_EFFECT_INDEX; ++effect)
                if (SpellRadiusEntry const* entry = sSpellRadiusStore.LookupEntry(spell->EffectRadiusIndex[effect]))
                    radius = std::max(radius, GetSpellRadius(entry));
            if (radius > 0.0f && distance > radius + boss->GetObjectBoundingRadius() + 1.0f)
                return false;
        }
        float angle = float(M_PI) / 3.0f; // Spell::GetCone() default
        if (SpellCone const* cone = sSpellCones.LookupEntry<SpellCone>(31914))
            angle = cone->coneAngle * float(M_PI) / 180.0f;
        float const halfAngle = std::min(float(M_PI), fabsf(angle) * 0.5f + float(M_PI) / 36.0f);
        float const projection = dx * cosf(boss->GetOrientation()) + dy * sinf(boss->GetOrientation());
        return projection / distance >= cosf(halfAngle);
    }

    // [统一危险模型 2026-11-20] 几何改由 hazard::MeleeFrontUnsafe() 判定（kind=FrontCone，
    //   dodgeRoles 只含近战/远程/治疗）；包络仍是 combinedCombatReach + 1.0、正面半平面。
    inline bool MeleeFrontUnsafe(Player* member, Unit* enemy, float x, float y)
    {
        return hazard::MeleeFrontUnsafe(member, enemy, x, y);
    }

    // [2026-11-19 站长口径·S1] 「目标自己不是 idle 禁区」的唯一判据。
    //   `FindNearestCombatPosition(..., admittedPullTarget)` 的真实语义就是
    //   `hostiles.remove(target)`：**只把这一只目标**从 `ScanHostiles()` 的未参战敌对怪名单里摘掉
    //   `SafeFromIdleHostiles()` 的仇恨圈检查对该目标放行，包括直线和寻路沿线采样。
    //   其它 idle 怪一个都不摘；地形/LOS/hazard/`pullback::MoveAllowed` 一个都不省。
    //   坦克保留原准入；非坦克复用 ShouldControlThreat() 的野外/低等级/无坦克等豁免。
    //   统一障碍层也使用同一目标，避免落点已放行、执行移动时又被拦回。
    inline bool AdmitApproachTarget(Player* bot, Unit* target)
    {
        if (!bot || !target || !target->IsInWorld() || !target->IsAlive() || !bot->CanAttack(target))
            return false;
        if (!PlayerbotAI::IsTank(bot))
            return ai::pullback::AdmittedApproachTarget(bot) == target;
        if (bot->GetVictim() == target)
            return true;
        PlayerbotAI* ai = bot->GetPlayerbotAI();
        if (!ai) return false;
        Unit* current = ai->GetUnit(ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Get());
        return current == target;
    }

    inline bool IsBehindTarget(Unit* target, float x, float y)
    {
        return (x - target->GetPositionX()) * cosf(target->GetOrientation())
            + (y - target->GetPositionY()) * sinf(target->GetOrientation()) < -0.1f;
    }

    // Observations only: the solver keeps its existing gates and short-circuit
    // order. Collect details only for a tank whose five-second log window is due.
    struct CombatPositionDiagnostic
    {
        enum Check { Range, Behind, Terrain, Los, Idle, Hazard, Move, Walk, DetourBudget, Navmesh, Endpoint, Count };
        unsigned rejected[Count] = {};
        ai::pullback::Point firstProbe;
        Check first = Count;
        ai::pullback::FailureDetails obstacle;
        char const* moveFailure = nullptr;
        bool idleObserved = false;
        ai::pullback::Point idleProbe;
        bool storedObserved = false, moveObserved = false;
        ai::pullback::Point storedA, storedB, moveProbe;
        bool Reject(Check check, float x, float y, float z)
        {
            ++rejected[check];
            if (first == Count) { first = check; firstProbe = {x, y, z}; }
            return false;
        }
        void IdleObstacle(Player* member, float x, float y, std::list<Unit*> const& hostiles)
        {
            if (obstacle.reason) return;
            // Recheck only the first observed failure, using the same local
            // safety set; never perform an extra map-wide diagnostic scan.
            ai::pullback::FailureDetails failure;
            if (!ai::pullback::PositionSafe(member, x, y, member->GetPositionZ(), &failure))
            {
                if (failure.radius > 0) obstacle = failure;
                else if (!moveFailure) moveFailure = failure.reason;
                return;
            }
            for (Unit* unit : hostiles)
            {
                hazard::Hazard h;
                if (!hazard::IdleMobHazard(member, unit, h)
                    || !hazard::HazardBlocks(member, h, x, y, member->GetPositionZ())) continue;
                obstacle.reason = "idle-circle";
                obstacle.probe = {x, y, member->GetPositionZ()};
                obstacle.obstacle = {h.x, h.y, h.z};
                obstacle.distance = Dist2d(x, y, h.x, h.y);
                obstacle.radius = hazard::Reach(h);
                obstacle.sourceGuid = h.source.GetRawValue();
                obstacle.sourceEntry = unit->GetEntry();
                break;
            }
        }
        void NoteIdle(float x, float y, float z)
        {
            if (!idleObserved) { idleObserved = true; idleProbe = {x, y, z}; }
        }
        void NoteStored(float ax, float ay, float bx, float by)
        {
            if (!storedObserved)
            { storedObserved = true; storedA = {ax, ay, 0}; storedB = {bx, by, 0}; }
        }
        void NoteMove(float x, float y, float z)
        {
            if (!moveObserved) { moveObserved = true; moveProbe = {x, y, z}; }
        }
        void StoredObstacle(Player* member, float x, float y)
        {
            if (obstacle.reason || !member->GetPlayerbotAI()) return;
            auto const hazards = member->GetPlayerbotAI()->GetAiObjectContext()
                ->GetValue<std::list<HazardPosition>>("hazards")->Get();
            for (auto const& entry : hazards)
            {
                auto const& h = entry.info;
                if (entry.first.getMapId() != member->GetMapId()
                    || !hazard::HazardBlocks(member, h, x, y, member->GetPositionZ())) continue;
                obstacle.reason = "stored-hazard";
                obstacle.probe = {x, y, member->GetPositionZ()};
                obstacle.obstacle = {h.x, h.y, h.z};
                obstacle.distance = Dist2d(x, y, h.x, h.y);
                obstacle.radius = hazard::Reach(h);
                obstacle.sourceGuid = h.source.GetRawValue();
                break;
            }
        }
        void StoredSegmentObstacle(Player* member, float ax, float ay, float bx, float by)
        {
            if (obstacle.reason) return;
            StoredObstacle(member, ax, ay);
            StoredObstacle(member, bx, by);
            for (unsigned i = 1; i < 8 && !obstacle.reason; ++i)
                StoredObstacle(member, ax + (bx - ax) * float(i) / 8.0f,
                    ay + (by - ay) * float(i) / 8.0f);
        }
    };

    // A cheap first attempt for cast LOS recovery. This only proposes a point;
    // the caller retains its preparation/CC and movement-owner gates.
    inline bool FindNearbyCastPosition(Player* member, Unit* target, float minCenterRange,
        float maxCenterRange, float& x, float& y, float& z, char const** failure = nullptr)
    {
        auto fail = [&](char const* reason)
        { if (failure) *failure = reason; return false; };
        if (failure) *failure = nullptr;
        if (!ai::movementplanning::Frame::Allowed()) return fail("planning-deferred");
        if (!member || !target || !member->IsInMap(target) || !member->GetMap())
            return fail("invalid-target");
        if (!std::isfinite(minCenterRange) || !std::isfinite(maxCenterRange)
            || minCenterRange < 0.0f || maxCenterRange < minCenterRange)
            return fail("invalid-range");
        Map* const map = member->GetMap();
        float const cx = member->GetPositionX(), cy = member->GetPositionY(), cz = member->GetPositionZ();
        float const tx = target->GetPositionX(), ty = target->GetPositionY(), tz = target->GetPositionZ();
        float const minSq = minCenterRange * minCenterRange, maxSq = maxCenterRange * maxCenterRange;
        auto castable = [&](float px, float py, float pz)
        {
            float const dx = px - tx, dy = py - ty, dz = pz - tz;
            float const distanceSq = dx * dx + dy * dy + dz * dz;
            if (distanceSq < minSq || distanceSq > maxSq) return fail("range");
            if (!map->IsInLineOfSight(px, py, pz + member->GetCollisionHeight(),
                tx, ty, tz + target->GetCollisionHeight(), true)) return fail("los");
            return true;
        };
        std::list<Unit*> hostiles;
        bool scanned = false;
        auto safeSlot = [&](float px, float py, float pz)
        {
            if (!scanned)
            {
                hostiles = ScanHostiles(member, 40.0f);
                if (AdmitApproachTarget(member, target)) hostiles.remove(target);
                scanned = true;
            }
            if (!SafeFromIdleHostiles(member, px, py, hostiles)) return fail("idle");
            if (!SafeFromHazards(member, px, py)) return fail("hazard");
            if (!TcMayMoveTo(member, px, py, pz)) return fail("tracked-cone");
            if (!PlayerbotAI::IsTank(member))
            {
                if (MeleeFrontUnsafe(member, target, px, py) || EpochBreathUnsafe(target, px, py))
                    return fail("front");
                for (Unit* enemy : hostiles)
                    if (enemy != target && MeleeFrontUnsafe(member, enemy, px, py)) return fail("front");
                float sx = px, sy = py;
                EnforceSectors(tx, ty, target->GetOrientation(), AvoidMaskFor(target->GetEntry()), sx, sy);
                if (Dist2d(px, py, sx, sy) > 0.05f) return fail("sector");
            }
            return true;
        };
        // Fixed directions avoid trigonometry and cap cheap probes at 3 * 8.
        static float const radii[] = {1.5f, 3.0f, 5.0f};
        static float const directions[][2] = {{1,0}, {0.70710678f,0.70710678f}, {0,1},
            {-0.70710678f,0.70710678f}, {-1,0}, {-0.70710678f,-0.70710678f}, {0,-1},
            {0.70710678f,-0.70710678f}};
        unsigned routeChecks = 0;
        for (float radius : radii)
            for (auto const& direction : directions)
            {
                float const px = cx + radius * direction[0], py = cy + radius * direction[1];
                if (!MaNGOS::IsValidMapCoord(px, py, cz)) { fail("terrain"); continue; }
                float pz = map->GetHeight(px, py, cz, true);
                if (!std::isfinite(pz) || pz <= INVALID_HEIGHT)
                { fail("terrain"); continue; }
                if (!castable(px, py, pz)) continue;
                if (!TerrainOK(map, cz, px, py, pz)) { fail("terrain"); continue; }
                if (!safeSlot(px, py, pz)) continue;
                if (routeChecks == 4) return fail("route-budget");
                ++routeChecks;
                std::vector<ai::pullback::Point> path;
                ai::pullback::FailureDetails detail;
                // Reuse the generated route and combat-safety gate once.
                // An early allow without a checked path is insufficient here.
                ai::updateperf::Scope::PositionRoute();
                if (!ai::pullback::MoveAllowed(member, px, py, pz, &path, false, nullptr, &detail))
                { fail(detail.reason ? detail.reason : "route"); continue; }
                if (path.size() < 2) { fail("unchecked-route"); continue; }
                auto const& end = path.back();
                // A prefix or mmap projection can still restore casting range
                // and LOS. Choose its actual endpoint, never the requested point.
                if (!castable(end.x, end.y, end.z) || !safeSlot(end.x, end.y, end.z)) continue;
                if (!SafeFromHazards(member, end.x, end.y)) { fail("endpoint-hazard"); continue; }
                if (!SafeFromIdleHostiles(member, end.x, end.y, hostiles)) { fail("endpoint-idle"); continue; }
                if (!TcMayMoveTo(member, end.x, end.y, end.z)) { fail("endpoint-tracked-cone"); continue; }
                x = end.x; y = end.y; z = end.z;
                if (failure) *failure = nullptr;
                return true;
            }
        return false;
    }

    struct CombatPositionSweep
    {
        ObjectGuid target;
        uint32 map = 0, instance = 0;
        G3D::Vector3 origin, focus;
        float minimum = 0, maximum = 0;
        bool requireBehind = false, center3d = false, admittedPullTarget = false, ignoreIdleAdds = false;
        unsigned ring = 0, direction = 0;
        bool routePending = false;
        size_t routeIndex = 0;
        std::vector<G3D::Vector3> routePath;
        bool Pending() const { return routePending || ring || direction; }
    };

    inline bool FindCombatPositionAroundTarget(Player* member, Unit* target, float minCenterRange,
        float maxCenterRange, float& x, float& y, float& z, bool admittedPullTarget = false,
        bool center3d = false, bool requireBehind = false, bool playerDirected = false, bool ignoreIdleAdds = false,
        CombatPositionDiagnostic* diagnostic = nullptr,
        std::function<bool(float, float, float)> const& positionAllowed = {},
        CombatPositionSweep* sweep = nullptr, unsigned* routeBudget = nullptr);

    // Generate a route once and retain its actual endpoint, including a safe
    // executable prefix. Candidate geometry must validate that endpoint too.
    inline bool CheckedCombatPositionRoute(Player* member, float x, float y, float z,
        bool playerDirected, bool ignoreIdleAdds, std::list<Unit*> const& hostiles,
        ai::pullback::Point& endpoint)
    {
        if (!ai::movementplanning::Frame::Allowed()) return false;
        std::vector<ai::pullback::Point> path;
        ai::updateperf::Scope::PositionRoute();
        if (playerDirected)
        {
            PathFinder finder(member);
            if (!finder.calculate(x, y, z) || !finder.IsPathExecutable()) return false;
            for (auto const& point : finder.getPath()) path.push_back({point.x, point.y, point.z});
        }
        else if (!ai::pullback::MoveAllowed(member, x, y, z, &path, ignoreIdleAdds)) return false;
        if (path.size() < 2) return false;
        auto const& end = path.back();
        if (!playerDirected && (!SafeFromHazards(member, end.x, end.y)
            || (!ignoreIdleAdds && !SafeFromIdleHostiles(member, end.x, end.y, hostiles))
            || !TcMayMoveTo(member, end.x, end.y, end.z))) return false;
        endpoint = path.back();
        return true;
    }

    inline bool FindNearestCombatPosition(Player* member, Unit* target, float minCenterRange,
        float maxCenterRange, float& x, float& y, float& z, bool requireBehind = false, bool center3d = false,
        bool admittedPullTarget = false, bool playerDirected = false, bool ignoreIdleAdds = false,
        std::function<bool(float, float, float)> const& positionAllowed = {},
        CombatPositionSweep* sweep = nullptr)
    {
        if (!ai::movementplanning::Frame::Allowed()) return false;
        if (!member || !target || !member->IsInMap(target)) return false;
        if (playerDirected) sweep = nullptr;
        bool resumePath = false;
        unsigned routesLeft = 8;
        if (sweep)
        {
            G3D::Vector3 const origin(member->GetPositionX(), member->GetPositionY(), member->GetPositionZ());
            G3D::Vector3 const focus(target->GetPositionX(), target->GetPositionY(), target->GetPositionZ());
            bool const matchingSweep = sweep->Pending() && sweep->target == target->GetObjectGuid()
                && sweep->map == member->GetMapId() && sweep->instance == member->GetInstanceId()
                && sweep->minimum == minCenterRange && sweep->maximum == maxCenterRange
                && sweep->requireBehind == requireBehind && sweep->center3d == center3d
                && sweep->admittedPullTarget == admittedPullTarget && sweep->ignoreIdleAdds == ignoreIdleAdds
                && (sweep->origin - origin).squaredLength() <= 1.0f && (sweep->focus - focus).squaredLength() <= 1.0f;
            if (matchingSweep && sweep->routePending)
                resumePath = true;
            else if (matchingSweep)
                return FindCombatPositionAroundTarget(member, target, minCenterRange, maxCenterRange,
                    x, y, z, admittedPullTarget, center3d, requireBehind, false, ignoreIdleAdds,
                    nullptr, positionAllowed, sweep, &routesLeft);
            else
                *sweep = {target->GetObjectGuid(), member->GetMapId(), member->GetInstanceId(), origin, focus,
                    minCenterRange, maxCenterRange, requireBehind, center3d, admittedPullTarget, ignoreIdleAdds};
        }
        bool const resumeStoredPath = resumePath;
        CombatPositionDiagnostic observations;
        CombatPositionDiagnostic* diagnostic = !playerDirected && PlayerbotAI::IsTank(member)
            && ai::pullback::CombatPositionDiagnosticDue(member) ? &observations : nullptr;
        auto reject = [&](CombatPositionDiagnostic::Check check, float px, float py, float pz)
        { return diagnostic ? diagnostic->Reject(check, px, py, pz) : false; };
        float const cx = member->GetPositionX(), cy = member->GetPositionY(), cz = member->GetPositionZ();
        std::list<Unit*> hostiles;
        if (!playerDirected) hostiles = ScanHostiles(member, 40.0f);
        if (admittedPullTarget) hostiles.remove(target);
        auto pointAllowed = [&](float px, float py, float& pz, bool ground = true) -> bool
        {
            float const distance = Dist2d(px, py, target->GetPositionX(), target->GetPositionY());
            if (!center3d && (distance < minCenterRange || distance > maxCenterRange))
                return reject(CombatPositionDiagnostic::Range, px, py, pz);
            if (requireBehind && !IsBehindTarget(target, px, py))
                return reject(CombatPositionDiagnostic::Behind, px, py, pz);
            if (ground && !TerrainOK(member->GetMap(), cz, px, py, pz, false))
                return reject(CombatPositionDiagnostic::Terrain, px, py, pz);
            if (!SlotHasLosTo(target, member->GetMap(), px, py, pz))
                return reject(CombatPositionDiagnostic::Los, px, py, pz);
            if (positionAllowed && !positionAllowed(px, py, pz)) return false;
            if (!playerDirected)
            {
                if (!ignoreIdleAdds && !SafeFromIdleHostiles(member, px, py, hostiles))
                {
                    if (diagnostic) diagnostic->NoteIdle(px, py, pz);
                    return reject(CombatPositionDiagnostic::Idle, px, py, pz);
                }
                if (!SafeFromHazards(member, px, py))
                {
                    if (diagnostic) diagnostic->NoteStored(px, py, px, py);
                    return reject(CombatPositionDiagnostic::Hazard, px, py, pz);
                }
            }
            if (center3d)
            {
                float const dz = pz - target->GetPositionZ();
                float const distanceSq = distance * distance + dz * dz;
                if (distanceSq < minCenterRange * minCenterRange || distanceSq > maxCenterRange * maxCenterRange)
                    return reject(CombatPositionDiagnostic::Range, px, py, pz);
            }
            if (!playerDirected && !PlayerbotAI::IsTank(member))
            {
                if (MeleeFrontUnsafe(member, target, px, py)) return false;
                for (Unit* enemy : hostiles)
                    if (enemy != target && MeleeFrontUnsafe(member, enemy, px, py)) return false;
                if (EpochBreathUnsafe(target, px, py)) return false;
                float sx = px, sy = py;
                EnforceSectors(target->GetPositionX(), target->GetPositionY(), target->GetOrientation(),
                    AvoidMaskFor(target->GetEntry()), sx, sy);
                if (Dist2d(px, py, sx, sy) > 0.05f) return false;
            }
            return true;
        };
        ai::pullback::Point chosen;
        bool routeBudgetExhausted = false;
        auto usable = [&](float px, float py, float& pz)
        {
            if (!pointAllowed(px, py, pz)) return false;
            if (sweep)
            {
                if (!routesLeft)
                {
                    routeBudgetExhausted = true;
                    return false;
                }
                --routesLeft;
            }
            if (!CheckedCombatPositionRoute(member, px, py, pz, playerDirected, ignoreIdleAdds, hostiles, chosen))
            {
                if (diagnostic) diagnostic->NoteMove(px, py, pz);
                return reject(CombatPositionDiagnostic::Move, px, py, pz);
            }
            // Never advertise a requested cast point when only a prefix or a
            // projected endpoint was reached. All point rules apply there too.
            return pointAllowed(chosen.x, chosen.y, chosen.z, false);
        };
        auto scanPath = [&](std::vector<G3D::Vector3> const& path, size_t start, bool stored)
        {
            for (size_t i = start; i < path.size(); ++i)
            {
                float pz = path[i].z;
                if (usable(path[i].x, path[i].y, pz))
                {
                    x = chosen.x; y = chosen.y; z = chosen.z;
                    if (sweep) *sweep = {};
                    return true;
                }
                if (routeBudgetExhausted && sweep)
                {
                    if (!stored) sweep->routePath = path;
                    sweep->routeIndex = i;
                    sweep->routePending = true;
                    return false;
                }
            }
            if (stored && sweep)
            {
                sweep->routePending = false;
                sweep->routePath.clear();
                sweep->routeIndex = 0;
            }
            return false;
        };
        float ground = cz;
        if (!resumeStoredPath && usable(cx, cy, ground))
        { x = chosen.x; y = chosen.y; z = chosen.z; if (sweep) *sweep = {}; return true; }
        // [2026-11-17 站长口径] 第二顺位：**用 mmap 寻路到目标，沿路径由近到远找可用点**。
        //   路径点本身就是"真走得过去"的位置，比在自己周围瞎采样更贴近实际走位；
        //   `usable()` 里仍然守"不能进最小距离 / 要有视线 / 不踩火不撞仇恨圈"。
        if (resumeStoredPath)
        {
            if (scanPath(sweep->routePath, sweep->routeIndex, true)) return true;
            if (sweep->routePending) return false;
            resumePath = false;
        }
        if (!resumeStoredPath && (!sweep || routesLeft))
        {
            ai::updateperf::Scope::PositionRoute();
            if (sweep) --routesLeft;
            PathFinder finder(member);
            if (finder.calculate(target->GetPositionX(), target->GetPositionY(), target->GetPositionZ())
                && !(finder.getPathType() & PATHFIND_NOPATH))
            {
                auto const& path = finder.getPath();
                if (playerDirected)
                {
                    for (size_t i = 0; i < path.size(); ++i)
                    {
                        if (i)
                        {
                            G3D::Vector3 const delta = path[i] - path[i - 1];
                            unsigned const samples = std::max(1u, unsigned(std::ceil(delta.length())));
                            for (unsigned n = 1; n < samples; ++n)
                            {
                                G3D::Vector3 const point = path[i - 1] + delta * (float(n) / samples);
                                float pz = point.z;
                                if (usable(point.x, point.y, pz)) { x = chosen.x; y = chosen.y; z = chosen.z; return true; }
                            }
                        }
                        float pz = path[i].z;
                        if (usable(path[i].x, path[i].y, pz)) { x = chosen.x; y = chosen.y; z = chosen.z; return true; }
                    }
                }
                else if (scanPath(path, 0, false)) return true;
                if (sweep && sweep->routePending) return false;
            }
        }
        // 第三顺位：还不行就绕目标四周换方向找（同一条安全链）。
        bool const found = FindCombatPositionAroundTarget(member, target, minCenterRange, maxCenterRange,
            x, y, z, admittedPullTarget, center3d, requireBehind, playerDirected, ignoreIdleAdds,
            diagnostic, positionAllowed, sweep, sweep ? &routesLeft : nullptr);
        if (!found && diagnostic && ai::pullback::CombatPositionDiagnosticDue(member, true))
        {
            if (diagnostic->idleObserved && !diagnostic->obstacle.reason)
                diagnostic->IdleObstacle(member, diagnostic->idleProbe.x, diagnostic->idleProbe.y, hostiles);
            if (diagnostic->storedObserved && !diagnostic->obstacle.reason)
                diagnostic->StoredSegmentObstacle(member, diagnostic->storedA.x, diagnostic->storedA.y,
                    diagnostic->storedB.x, diagnostic->storedB.y);
            if (diagnostic->moveObserved && !diagnostic->obstacle.reason)
            {
                ai::pullback::FailureDetails failure;
                auto const& p = diagnostic->moveProbe;
                ai::pullback::MoveAllowed(member, p.x, p.y, p.z, nullptr, ignoreIdleAdds, nullptr, &failure);
                if (!diagnostic->moveFailure) diagnostic->moveFailure = failure.reason;
                if (failure.radius > 0) diagnostic->obstacle = failure;
            }
            auto const& d = *diagnostic;
            auto const& o = d.obstacle;
            sLog.outError("[TANK-COMBAT-POS-FAIL] bot=%u map=%u inst=%u target=%u range=%.2f..%.2f flags=%u,%u,%u "
                "reject(range,behind,terrain,los,idle,hazard,move,walk,detour,nav,end)=%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u "
                "first=%u probe=(%.2f,%.2f,%.2f) detail=%s obstacle=%llu/%u at=(%.2f,%.2f,%.2f) "
                "sample=(%.2f,%.2f,%.2f) distance=%.2f radius=%.2f",
                member->GetGUIDLow(), member->GetMapId(), member->GetInstanceId(), target->GetGUIDLow(),
                minCenterRange, maxCenterRange, uint32(center3d), uint32(requireBehind), uint32(ignoreIdleAdds),
                d.rejected[0], d.rejected[1], d.rejected[2], d.rejected[3], d.rejected[4], d.rejected[5],
                d.rejected[6], d.rejected[7], d.rejected[8], d.rejected[9], d.rejected[10], uint32(d.first),
                d.firstProbe.x, d.firstProbe.y, d.firstProbe.z,
                o.reason ? o.reason : (d.moveFailure ? d.moveFailure : "none"),
                static_cast<unsigned long long>(o.sourceGuid), o.sourceEntry, o.obstacle.x, o.obstacle.y, o.obstacle.z,
                o.probe.x, o.probe.y, o.probe.z, o.distance, o.radius);
        }
        return found;
    }

    // [2026-11-17 站长口径] 原地附近找不到站位时，**绕到目标周围换方向找**（360° × 多半径）。
    //   为什么需要：`FindNearestCombatPosition()` 是在**自己**周围扩半径搜；拉怪位/柱子把视线挡住时，
    //   自己附近可能整片都没有"有视线的射程点"，但目标另一侧通常是通的。
    //   判据与 `FindNearestCombatPosition()` 同一条安全链（地形/LOS/仇恨圈/危险区/可走），
    //   只把采样中心从"自己"换成"目标"，并按"离自己最近"挑第一个可用点。
    inline bool FindCombatPositionAroundTarget(Player* member, Unit* target, float minCenterRange,
        float maxCenterRange, float& x, float& y, float& z, bool admittedPullTarget, bool center3d,
        bool requireBehind, bool playerDirected, bool ignoreIdleAdds, CombatPositionDiagnostic* diagnostic,
        std::function<bool(float, float, float)> const& positionAllowed, CombatPositionSweep* sweep,
        unsigned* routeBudget)
    {
        if (!ai::movementplanning::Frame::Allowed()) return false;
        if (!member || !target || !member->IsInMap(target)) return false;
        float const cx = member->GetPositionX(), cy = member->GetPositionY(), cz = member->GetPositionZ();
        std::list<Unit*> hostiles;
        if (!playerDirected) hostiles = ScanHostiles(member, 40.0f);
        if (admittedPullTarget) hostiles.remove(target);
        float const tx = target->GetPositionX(), ty = target->GetPositionY();
        auto pointAllowed = [&](float px, float py, float& pz, bool ground = true)
        {
            if (requireBehind && !IsBehindTarget(target, px, py))
            { if (diagnostic) diagnostic->Reject(CombatPositionDiagnostic::Behind, px, py, pz); return false; }
            if (ground && !TerrainOK(member->GetMap(), cz, px, py, pz, false))
            { if (diagnostic) diagnostic->Reject(CombatPositionDiagnostic::Terrain, px, py, pz); return false; }
            // These filters must precede every route query, especially the 3D
            // range test for candidates on another floor.
            if (center3d)
            {
                float const distanceSq = target->GetDistance(px, py, pz, DIST_CALC_NONE);
                if (distanceSq < minCenterRange * minCenterRange || distanceSq > maxCenterRange * maxCenterRange)
                { if (diagnostic) diagnostic->Reject(CombatPositionDiagnostic::Range, px, py, pz); return false; }
            }
            else
            {
                float const distance = Dist2d(px, py, tx, ty);
                if (distance < minCenterRange || distance > maxCenterRange) return false;
            }
            if (!SlotHasLosTo(target, member->GetMap(), px, py, pz))
            { if (diagnostic) diagnostic->Reject(CombatPositionDiagnostic::Los, px, py, pz); return false; }
            if (positionAllowed && !positionAllowed(px, py, pz)) return false;
            if (!playerDirected)
            {
                if (!ignoreIdleAdds && !SafeFromIdleHostiles(member, px, py, hostiles))
                {
                    if (diagnostic)
                    { diagnostic->NoteIdle(px, py, pz); diagnostic->Reject(CombatPositionDiagnostic::Idle, px, py, pz); }
                    return false;
                }
                if (!SafeFromHazards(member, px, py))
                {
                    if (diagnostic)
                    { diagnostic->NoteStored(px, py, px, py); diagnostic->Reject(CombatPositionDiagnostic::Hazard, px, py, pz); }
                    return false;
                }
                if (!PlayerbotAI::IsTank(member))
                {
                    if (MeleeFrontUnsafe(member, target, px, py) || EpochBreathUnsafe(target, px, py)) return false;
                    for (Unit* enemy : hostiles)
                        if (enemy != target && MeleeFrontUnsafe(member, enemy, px, py)) return false;
                }
            }
            return true;
        };
        struct Candidate { float x, y, distance; };
        unsigned pointsLeft = 48, routesLeft = routeBudget ? *routeBudget : 8;
        unsigned ring = sweep ? sweep->ring : 0;
        float const firstRadius = center3d ? 0.0f : minCenterRange;
        for (float radius = firstRadius + float(ring) * 1.5f; radius <= maxCenterRange; radius += 1.5f, ++ring)
        {
            std::vector<Candidate> candidates;
            // Radius zero is one point, not 24 identical route queries.
            for (int direction = 0; direction < (radius == 0.0f ? 1 : 24); ++direction)
            {
                float const angle = float(direction) * float(M_PI) / 12.0f;
                float const ox = radius * cosf(angle), oy = radius * sinf(angle);
                float const px = tx + ox, py = ty + oy;
                // Keep the distance ordering stable across resumed frames.
                float const dx = sweep ? sweep->focus.x + ox - sweep->origin.x : px - cx;
                float const dy = sweep ? sweep->focus.y + oy - sweep->origin.y : py - cy;
                candidates.push_back({px, py, dx*dx + dy*dy});
            }
            // Preserve nearest-in-the-first-usable-ring selection without
            // pathfinding every farther point after the best one succeeds.
            std::stable_sort(candidates.begin(), candidates.end(),
                [](Candidate const& a, Candidate const& b) { return a.distance < b.distance; });
            for (unsigned i = sweep && ring == sweep->ring ? sweep->direction : 0; i < candidates.size(); ++i)
            {
                if (sweep && (!pointsLeft || !routesLeft))
                {
                    sweep->ring = ring;
                    sweep->direction = i;
                    return false;
                }
                if (sweep) --pointsLeft;
                auto const& candidate = candidates[i];
                float ground = cz;
                if (!pointAllowed(candidate.x, candidate.y, ground)) continue;
                if (sweep) --routesLeft;
                if (routeBudget) *routeBudget = routesLeft;
                ai::pullback::Point endpoint;
                if (!CheckedCombatPositionRoute(member, candidate.x, candidate.y, ground,
                    playerDirected, ignoreIdleAdds, hostiles, endpoint))
                {
                    if (diagnostic) diagnostic->Reject(CombatPositionDiagnostic::Move, candidate.x, candidate.y, ground);
                    continue;
                }
                if (!pointAllowed(endpoint.x, endpoint.y, endpoint.z, false)) continue;
                x = endpoint.x; y = endpoint.y; z = endpoint.z;
                if (sweep) *sweep = {};
                return true;
            }
        }
        if (sweep) *sweep = {};
        return false;
    }

    // Keep normal range correction out of an active encounter-owned position,
    // including ticks where the member has already reached its slot.
    inline bool MechanicOwnsPosition(Player* member)
    {
        if (member)
            if (MechanicActiveFn active = MechanicActiveProvider())
                if (active(member)) return true;
        if (CastCoverActive(member) || aurahazard::Active(member) || TrackedConeEnemy(member)) return true;
        Group* group = member ? member->GetGroup() : nullptr;
        if (!group) return false;
        Plan plan;
        {
            std::scoped_lock lock(PlanMutex());
            auto it = Plans().find(group->GetId());
            if (it == Plans().end()) return false;
            plan = it->second;
        }
        if (plan.mapId != member->GetMap()->GetId() || plan.instanceId != member->GetMap()->GetInstanceId())
            return false;
        bool assigned = false;
        for (Slot const& slot : plan.slots)
            if (slot.guid == member->GetGUIDLow()) { assigned = true; break; }
        if (!assigned) return false;
        // Tracked-cone ownership is decided from the live binding above.
        if (plan.strategyGeneration) return false;
        bool const owns = plan.mode == MODE_LOS_ALL || plan.mode == MODE_LOS_PULL
            || plan.mode == MODE_LOS_BACKLINE || plan.mode == MODE_LOS_BREAK
            || plan.mode == MODE_STACK || plan.mode == MODE_WALL || plan.mode == MODE_TANK_WALL;
        if (!owns) return false;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* other = ref->getSource();
            if (!other || !other->IsAlive() || !other->IsInWorld() || !other->IsInMap(member)) continue;
            for (Unit* enemy : other->getAttackers())
                if (enemy && enemy->IsAlive() && enemy->IsInMap(member) && enemy->GetEntry() == plan.bossEntry
                    && ((plan.mode != MODE_LOS_ALL && plan.mode != MODE_LOS_BACKLINE && plan.mode != MODE_LOS_BREAK)
                        || (EngagedByParty(member, enemy) && IsCastingBreakSpell(enemy)))) return true;
        }
        return false;
    }

    inline Unit* CombatRangeTarget(Player* member, Unit* fallback, bool preferCurrentTarget = false)
    {
        if (!preferCurrentTarget && member->getClass() != CLASS_WARLOCK) return fallback;
        Unit* target = nullptr;
        if (PlayerbotAI* ai = member->GetPlayerbotAI())
            target = ai->GetUnit(ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Get());
        if (!target) target = member->GetVictim();
        return target && target->IsAlive() && target->IsInMap(member) && member->CanAttack(target) ? target : fallback;
    }

    inline float MaxSpellRange(PlayerbotAI* ai, std::initializer_list<char const*> spells, float fallback)
    {
        float maximum = 0.0f;
        for (char const* spell : spells)
        {
            float range = 0.0f;
            if (ai && ai->GetSpellRange(spell, &range))
                maximum = std::max(maximum, range);
        }
        return maximum > 0.0f ? maximum : fallback;
    }

    // Position using sustained damage spells. Short finishers and optional fillers
    // check their own range when cast and do not set the movement distance.
    inline float RangedRotationRange(Player* member, float fallback)
    {
        PlayerbotAI* ai = member->GetPlayerbotAI();
        switch (member->getClass())
        {
            case CLASS_PRIEST:
                return MaxSpellRange(ai, { "mind flay" }, fallback);
            case CLASS_MAGE:
            {
                int const spec = AiFactory::GetPlayerSpecTab(member);
                return MaxSpellRange(ai, { spec == 0 ? "arcane blast" : spec == 1 ? "fireball" : "frostbolt" }, fallback);
            }
            case CLASS_WARLOCK:
            {
                int const spec = AiFactory::GetPlayerSpecTab(member);
                if (spec != 2)
                    return MaxSpellRange(ai, { "shadow bolt", "drain life" }, fallback);
                return MaxSpellRange(ai, { "shadow bolt", "incinerate" }, fallback);
            }
            case CLASS_SHAMAN:
                return MaxSpellRange(ai, { "lightning bolt" }, fallback);
            case CLASS_DRUID:
                return MaxSpellRange(ai, { "starfire", "wrath" }, fallback);
            case CLASS_HUNTER:
                return MaxSpellRange(ai, { "auto shot", "steady shot" }, fallback);
            default:
                return fallback;
        }
    }

    // Ability limits define a usable interval, never a preferred distance.
    inline float UsableCombatRange(Player* member, Unit* target, uint8 role, bool capSupport = true)
    {
        if (role == ROLE_MELEE || role == ROLE_TANK)
            return member->GetCombinedCombatReach(target, true);
        if (role != ROLE_HEALER)
            return RangedRotationRange(member, 30.0f);
        char const* spell = nullptr;
        switch (member->getClass())
        {
            case CLASS_PRIEST: spell = "flash heal"; break;
            case CLASS_PALADIN: spell = "flash of light"; break;
            case CLASS_SHAMAN: spell = "healing wave"; break;
            case CLASS_DRUID: spell = "healing touch"; break;
        }
        float maximum = 0.0f;
        PlayerbotAI* ai = member->GetPlayerbotAI();
        if (!(spell && ai && ai->GetSpellRange(spell, &maximum) && maximum > 0.0f))
            maximum = 30.0f;
        if (capSupport)
            return std::min(35.0f, std::max(0.0f, maximum - 0.75f));
        return maximum;
    }

    // Planned positions use center distances. Unit-targeted ranged spells include both combat reaches.
    inline float UsableCombatCenterRange(Player* member, Unit* target, uint8 role, bool capSupport = true)
    {
        float const range = UsableCombatRange(member, target, role, capSupport);
        if (role == ROLE_MID || role == ROLE_RANGED)
            return range + member->GetCombinedCombatReach(target, false);
        return range;
    }

    inline float HunterMinimumShotCenterRange(Player* member, Unit const* target)
    {
        float minimum = 0.0f;
        if (PlayerbotAI* ai = member->GetPlayerbotAI())
            if (ai->GetSpellRange("auto shot", nullptr, &minimum, target))
                return minimum;
        return 8.0f + member->GetObjectBoundingRadius() + target->GetObjectBoundingRadius();
    }

    template<class RangeFor>
    void OrderRangedSlotMembers(std::vector<Player*>::iterator first, std::vector<Player*>::iterator last, RangeFor rangeFor)
    {
        std::map<Player*, std::pair<float, float>> limits;
        for (auto it = first; it != last; ++it)
            limits.emplace(*it, rangeFor(*it));
        std::stable_sort(first, last, [&](Player* a, Player* b)
        {
            auto const& [minA, maxA] = limits.at(a);
            auto const& [minB, maxB] = limits.at(b);
            return maxA != maxB ? maxA < maxB : minA > minB;
        });
    }

    // =======================================================================
    // [2026-11-17 锥容量] 有界 beam 分配（DESIGN.md §4）
    //
    // 语义：**任一完整锥角窗口内最多 N 人**（ExposureWindow），不是"每个坐标槽 <= N"。
    //   两个相距 30° 的槽各自 2 人，一个 82° 锥照样能同时打 4 个；旧算法（半角 + separation
    //   的 peer 比较）对这种情形是**漏判**的。
    //
    // 搜索：cap 从 1 开始（先尝试全员真正单独暴露），逐级放宽到 N；每级内部有界 beam
    //   搜索（每人 <=96 个候选，beam <=64），评分按 §4.3 字典序：
    //     ① 最大化（升序）两两角间距向量 ⇒ 首项即最小间距
    //     ② 达到期望间距（全锥半角 + separation）的对数
    //     ③ 最少改变仍可行的旧槽
    //     ④ 最小总走位   ⑤ 最小总径向偏移   ⑥ 稳定 ID
    //   1° / 0.25 码量化只用于**评分**；容量与危险判定用精确值。
    //
    // 没有全局最优保证：无解时打 heuristic_exhausted，而不是 geometry_impossible。
    // =======================================================================
    struct TcCandidate
    {
        float x = 0.0f, y = 0.0f, z = 0.0f;
        float walk = 0.0f;      // 直线走位估算
        float radial = 0.0f;    // |r - r_cur|
        bool reused = false;    // 仍是可行的旧槽/基准点
        bool changed = false;   // 与旧槽不同（>0.5 码）
    };

    struct TcScore
    {
        std::vector<float> gaps;   // 升序、1° 量化
        uint32 expectedPairs = 0;
        uint32 changed = 0;
        float walk = 0.0f;         // 0.25 码量化
        float radial = 0.0f;       // 0.25 码量化
        uint32 id = 0;
    };

    inline bool TcScoreBetter(TcScore const& a, TcScore const& b)
    {
        size_t const n = std::min(a.gaps.size(), b.gaps.size());
        for (size_t i = 0; i < n; ++i)
            if (std::fabs(a.gaps[i] - b.gaps[i]) > 0.001f)
                return a.gaps[i] > b.gaps[i];
        // 出半径的成员不参与角间距：更短的 gaps 向量说明更多人真正出圈，更好。
        if (a.gaps.size() != b.gaps.size())
            return a.gaps.size() < b.gaps.size();
        if (a.expectedPairs != b.expectedPairs) return a.expectedPairs > b.expectedPairs;
        if (a.changed != b.changed) return a.changed < b.changed;
        if (std::fabs(a.walk - b.walk) > 0.001f) return a.walk < b.walk;
        if (std::fabs(a.radial - b.radial) > 0.001f) return a.radial < b.radial;
        return a.id < b.id;
    }

    // 点名后的临时安全点（DESIGN.md §5.2）。
    //   selected 非坦克：只沿冻结 bearing 径向**向外**，直到 InRadius 为假且有 0.5 码余量；
    //   其余成员：在两个预测锥（当前 facing + target bearing，各加 2°）之外找最近可达点；
    //   指针只接受"离开危险后不再入锥"的直线路线，真实 navmesh 路线由执行器再验一次。
    inline bool TcFindEvadePoint(Player* member, Unit* boss, encounterstrategy::Rule const& rule,
        std::list<Unit*> const& idle, bool selected, float frozenBearing,
        float& outX, float& outY, float& outZ)
    {
        Map* map = member->GetMap();
        float const bx = boss->GetPositionX(), by = boss->GetPositionY(), bz = boss->GetPositionZ();
        float const cx = member->GetPositionX(), cy = member->GetPositionY(), cz = member->GetPositionZ();
        float const curR = Dist2d(cx, cy, bx, by);
        float const marginAngle = 2.0f * float(M_PI) / 180.0f;
        float const marginRadius = 0.5f;
        auto safe = [&](float px, float py, float& pz) -> bool
        {
            if (!TerrainOK(map, cz, px, py, pz)) return false;
            if (TrackedConeUnsafeEx(member, boss, px, py, pz, rule, marginAngle, marginRadius)) return false;
            if (!SafeFromIdleHostiles(member, px, py, idle) || !SafeFromHazards(member, px, py)) return false;
            if (!PathLooksWalkable(map, cx, cy, cz, px, py, pz)
                || !PathSafeFromHazards(member, cx, cy, cz, px, py, pz)) return false;
            for (int sample = 1; sample <= 16; ++sample)
                if (!SafeFromIdleHostiles(member, cx + (px - cx) * float(sample) / 16.0f,
                    cy + (py - cy) * float(sample) / 16.0f, idle)) return false;
            return true;
        };
        float const step = std::max(rule.searchStep, 0.5f);
        struct Shortlist { float x, y; };
        std::vector<Shortlist> shortlist;
        auto add = [&](float px, float py) -> bool
        {
            if (Dist2d(cx, cy, px, py) > rule.searchDistance) return false;
            float pz = cz;
            // 先用"最便宜的判定"筛：地形 + 带裕量的锥外（DESIGN §4.1 的候选过滤）。
            if (!TerrainOK(map, cz, px, py, pz)) return false;
            if (TrackedConeUnsafeEx(member, boss, px, py, pz, rule, marginAngle, marginRadius)) return false;
            shortlist.push_back({px, py});
            return true;
        };
        if (selected)
        {
            // 被点名的非坦克：径向逃离（每段不内缩），禁止切向扫队伍。
            float const radialLimit = rule.radialDegrees * float(M_PI) / 180.0f;
            for (float distance = curR + step; distance <= curR + rule.searchDistance && distance <= 80.0f;
                distance += step)
            {
                float const px = bx + distance * cosf(frozenBearing);
                float const py = by + distance * sinf(frozenBearing);
                float const angle = atan2f(py - by, px - bx);
                if (quagmirran::AngleDifference(angle, frozenBearing) > radialLimit) continue;
                if (add(px, py) && shortlist.size() >= 6) break;
            }
        }
        else
        {
            // 非点名成员：按"离自己最近的角，再最近的半径"枚举（两侧对称，先左后右由 GUID 决定）。
            float const angle0 = atan2f(cy - by, cx - bx);
            float const escapeR = TrackedConeRadius(boss, rule) + member->GetCombatReach() + marginRadius;
            std::vector<float> bands;
            bands.push_back(curR);
            if (std::fabs(escapeR - curR) > 0.5f) bands.push_back(escapeR);
            bands.push_back(0.5f * (curR + escapeR));
            bool const preferLeft = (member->GetGUIDLow() & 1u) != 0;
            for (uint32 offset = 0; offset <= rule.directions / 2 && shortlist.size() < 8; ++offset)
                for (int side = 0; side < (offset ? 2 : 1) && shortlist.size() < 8; ++side)
                {
                    float const sign = (side == 0) == preferLeft ? 1.0f : -1.0f;
                    float const angle = angle0 + sign * float(offset) * quagmirran::GEO_TWO_PI / float(rule.directions);
                    for (float band : bands)
                    {
                        float const distance = std::max(0.0f, std::min(band, rule.searchDistance));
                        if (distance < 0.5f) continue;
                        add(bx + distance * cosf(angle), by + distance * sinf(angle));
                    }
                }
        }
        // 只对短名单做昂贵的路径/引怪/地面危险检查，命中即返回（保持枚举顺序不变）。
        for (Shortlist const& point : shortlist)
        {
            float pz = cz;
            if (!safe(point.x, point.y, pz)) continue;
            outX = point.x; outY = point.y; outZ = pz;
            return true;
        }
        return false;
    }

    // 容量模式分配（DESIGN.md §4）。返回 true 表示拿到"全员合格 + 任一路径/射程/治疗
    // 联合复核通过"的整表；false 时 plan.slots 仍是可用的部分计划（每人保留旧点或原地），
    // 由调用方决定是否复用旧计划，并如实记录失败原因。
    inline bool AllocateTrackedConeCapacity(Player* leader, Unit* boss,
        encounterstrategy::Rule const& rule, std::vector<Player*> const& members, Player* tank,
        Spell* channel, Unit* selected, float alpha0,
        std::function<bool(uint32, float&, float&, float&)> const& reuseOf, Plan& plan,
        uint32& outCap, uint32& outWindow, uint32& outCandidates, uint32& outBeam,
        char const*& outReason, std::vector<uint32>& outFailed)
    {
        Map* map = leader->GetMap();
        float const bx = boss->GetPositionX(), by = boss->GetPositionY(), bz = boss->GetPositionZ();
        float const radius = TrackedConeRadius(boss, rule);
        float const cone = TrackedConeAngle(rule);
        float const marginAngle = 2.0f * float(M_PI) / 180.0f;
        float const marginRadius = 0.5f;
        // 搜索用安全裕量锥（两侧各 2°）；日志里的 window 仍用无裕量的实际锥角。
        float const windowCone = cone + 2.0f * marginAngle;
        float const expectedGap = cone * 0.5f + rule.separationDegrees * float(M_PI) / 180.0f;
        std::list<Unit*> const idle = ScanHostiles(leader, 80.0f);
        uint32 const cap = std::min<uint32>(rule.coneMaxTargets, 5u);

        std::map<uint32, uint8> roles;
        std::map<uint32, bool> pinned;
        std::map<uint32, float> reach;
        for (Player* member : members)
        {
            uint32 const guid = member->GetGUIDLow();
            roles[guid] = member == tank ? ROLE_TANK : RoleOf(member, boss);
            reach[guid] = member->GetCombatReach();
            // 真人 / 被控制 / 点名坦克 / 当前安全的坦克 都是固定约束（DESIGN §4.3）。
            bool isPinned = !member->GetPlayerbotAI() || member->HasCharmer();
            if (member == selected && member == tank) isPinned = true;
            else if (member == tank && !TrackedConeUnsafe(member, boss, member->GetPositionX(),
                member->GetPositionY(), member->GetPositionZ(), rule)) isPinned = true;
            pinned[guid] = isPinned;
        }

        struct TcNode
        {
            std::vector<Slot> slots;
            std::vector<float> angles;      // 只在伤害半径内的成员角度
            float walk = 0.0f, radial = 0.0f;
            uint32 changed = 0;
            TcScore score;
        };

        auto append = [&](TcNode const& node, Player* member, TcCandidate const& cand) -> TcNode
        {
            TcNode child = node;
            Slot slot;
            slot.guid = member->GetGUIDLow();
            slot.role = roles[slot.guid];
            slot.x = cand.x; slot.y = cand.y; slot.z = cand.z;
            child.slots.push_back(slot);
            if (quagmirran::InRadius(cand.x - bx, cand.y - by, cand.z - bz, radius, reach[slot.guid]))
                child.angles.push_back(std::atan2(cand.y - by, cand.x - bx));
            child.walk += cand.walk;
            child.radial += cand.radial;
            if (cand.changed) ++child.changed;
            return child;
        };

        auto scoreOf = [&](TcNode const& node) -> TcScore
        {
            TcScore score;
            float const deg1 = float(M_PI) / 180.0f;
            std::vector<float> const gaps = quagmirran::PairwiseGaps(node.angles);
            for (float gap : gaps)
            {
                score.gaps.push_back(std::floor(gap / deg1 + 0.5f));
                if (gap >= expectedGap - 1e-3f) ++score.expectedPairs;
            }
            score.changed = node.changed;
            score.walk = std::floor(node.walk / 0.25f + 0.5f) * 0.25f;
            score.radial = std::floor(node.radial / 0.25f + 0.5f) * 0.25f;
            uint32 id = 0;
            for (Slot const& slot : node.slots)
                id = id * 131u + slot.guid * 7u + uint32(std::lround(slot.x * 4.0f)) * 13u
                    + uint32(std::lround(slot.y * 4.0f)) * 17u;
            score.id = id;
            return score;
        };
        auto byScore = [](TcNode const& a, TcNode const& b)
        {
            return TcScoreBetter(a.score, b.score);
        };

        // ---- 候选生成：角度网格 ∩ 半径带，复用点优先 -------------------------
        std::map<uint32, std::vector<TcCandidate>> candidates;
        uint32 totalCandidates = 0;
        for (Player* member : members)
        {
            uint32 const guid = member->GetGUIDLow();
            if (pinned[guid]) continue;
            uint8 const role = roles[guid];
            float const cx = member->GetPositionX(), cy = member->GetPositionY(), cz = member->GetPositionZ();
            float const curR = Dist2d(cx, cy, bx, by);
            float minRange = 0.0f;
            if (role == ROLE_RANGED || role == ROLE_MID || role == ROLE_HEALER)
            {
                minRange = std::min(RoleMinDistance(role, boss->GetEntry()), 8.0f);
                float const bossKeep = encountertactics::For(member->GetMapId(), boss->GetEntry()).rangedBossDistance;
                if (bossKeep > 0.0f) minRange = std::max(minRange, bossKeep);
            }
            Unit* anchor = role == ROLE_HEALER && tank ? static_cast<Unit*>(tank) : boss;
            float const ax = anchor->GetPositionX(), ay = anchor->GetPositionY(), az = anchor->GetPositionZ();
            float const maximum = channel ? 0.0f : UsableCombatCenterRange(member, anchor, role, false);
            float const shotMinimum = !channel && member->getClass() == CLASS_HUNTER
                ? HunterMinimumShotCenterRange(member, anchor) : 0.0f;
            auto validate = [&](float px, float py, float zRef, TcCandidate& out) -> bool
            {
                float pz = zRef;
                if (!TerrainOK(map, cz, px, py, pz)) return false;
                // 规划点必须带安全裕量（锥外 + 2°、半径外 + 0.5 码），而不是"刚好在边界上"。
                if (TrackedConeUnsafeEx(member, boss, px, py, pz, rule, marginAngle, marginRadius)) return false;
                // 被点名的非坦克：只许沿冻结 bearing 径向**向外**，禁止切向扫队伍
                // （与旧分支 ComputeTrackedCone 的 selected 规则一致；react=0/2-0 组合也走这里）。
                if (selected == member && channel)
                {
                    float const bearing = std::atan2(cy - by, cx - bx);
                    if (quagmirran::AngleDifference(std::atan2(py - by, px - bx), bearing)
                        > rule.radialDegrees * float(M_PI) / 180.0f) return false;
                    if (Dist2d(px, py, bx, by) < curR - 0.01f) return false;
                }
                if (!SafeFromIdleHostiles(member, px, py, idle) || !SafeFromHazards(member, px, py)) return false;
                if (!channel && MeleeFrontUnsafe(member, boss, px, py)) return false;
                if (minRange > 0.0f && Dist2d(px, py, bx, by) < minRange) return false;
                if (!channel)
                {
                    float const distanceSq = (px-ax)*(px-ax) + (py-ay)*(py-ay) + (pz-az)*(pz-az);
                    if (distanceSq > maximum * maximum || distanceSq < shotMinimum * shotMinimum) return false;
                    if (!map->IsInLineOfSight(px, py, pz + member->GetCollisionHeight(),
                        ax, ay, az + anchor->GetCollisionHeight(), true)) return false;
                }
                if (!PathLooksWalkable(map, cx, cy, cz, px, py, pz)
                    || !PathSafeFromHazards(member, cx, cy, cz, px, py, pz)) return false;
                for (int sample = 1; sample <= 16; ++sample)
                    if (!SafeFromIdleHostiles(member, cx + (px - cx) * float(sample) / 16.0f,
                        cy + (py - cy) * float(sample) / 16.0f, idle)) return false;
                out.x = px; out.y = py; out.z = pz;
                out.walk = Dist2d(cx, cy, px, py);
                out.radial = std::fabs(Dist2d(px, py, bx, by) - curR);
                return true;
            };
            auto clampRadius = [&](float r)
            {
                return std::max(minRange, std::min(r, rule.searchDistance));
            };
            std::vector<float> bands;
            bands.push_back(clampRadius(curR));
            float const escape = clampRadius(radius + reach[guid] + marginRadius);
            if (std::fabs(escape - bands[0]) > 0.5f) bands.push_back(escape);
            float const mid = clampRadius(0.5f * (curR + escape));
            if (std::fabs(mid - bands[0]) > 0.5f
                && (bands.size() < 2 || std::fabs(mid - bands[1]) > 0.5f)) bands.push_back(mid);

            std::vector<TcCandidate> list;
            // ① 当前位置（保持不动的优先级最高）
            TcCandidate cur;
            if (validate(cx, cy, cz, cur))
            {
                cur.reused = true;
                cur.changed = false;
                list.push_back(cur);
            }
            // ② 仍可行的旧槽 / 引导前基准点
            float ox = 0.0f, oy = 0.0f, oz = 0.0f;
            if (reuseOf(guid, ox, oy, oz))
            {
                TcCandidate old;
                if (validate(ox, oy, oz, old))
                {
                    bool duplicate = false;
                    for (TcCandidate const& have : list)
                        if (Dist2d(have.x, have.y, old.x, old.y) <= 0.05f) { duplicate = true; break; }
                    if (!duplicate)
                    {
                        old.reused = true;
                        old.changed = Dist2d(cx, cy, ox, oy) > 0.5f || std::fabs(oz - cz) > 0.5f;
                        list.push_back(old);
                    }
                }
            }
            // ③ 角度网格 × 半径带；每方向最多留 2 个（48×2 + 复用 ≈ 96 上限）
            std::vector<std::vector<TcCandidate>> sectors(rule.directions);
            for (uint32 j = 0; j < rule.directions; ++j)
            {
                float const angle = alpha0 + float(j) * quagmirran::GEO_TWO_PI / float(rule.directions);
                for (float band : bands)
                {
                    float const px = bx + band * cosf(angle);
                    float const py = by + band * sinf(angle);
                    if (Dist2d(cx, cy, px, py) > rule.searchDistance) continue;
                    TcCandidate cand;
                    if (!validate(px, py, cz, cand)) continue;
                    cand.changed = cand.walk > 0.5f;
                    sectors[j].push_back(cand);
                }
                std::stable_sort(sectors[j].begin(), sectors[j].end(),
                    [](TcCandidate const& a, TcCandidate const& b)
                    {
                        if (std::fabs(a.walk - b.walk) > 0.01f) return a.walk < b.walk;
                        if (std::fabs(a.radial - b.radial) > 0.01f) return a.radial < b.radial;
                        return a.x < b.x;
                    });
                if (sectors[j].size() > 2) sectors[j].resize(2);
                for (TcCandidate const& cand : sectors[j])
                    list.push_back(cand);
            }
            if (list.size() > 96) list.resize(96);
            totalCandidates += uint32(list.size());
            candidates[guid] = std::move(list);
        }

        std::vector<Slot> fixedSlots;
        std::vector<float> fixedAngles;
        for (Player* member : members)
        {
            uint32 const guid = member->GetGUIDLow();
            if (!pinned[guid]) continue;
            Slot slot;
            slot.guid = guid;
            slot.role = roles[guid];
            slot.x = member->GetPositionX();
            slot.y = member->GetPositionY();
            slot.z = member->GetPositionZ();
            fixedSlots.push_back(slot);
            if (quagmirran::InRadius(slot.x - bx, slot.y - by, slot.z - bz, radius, reach[guid]))
                fixedAngles.push_back(std::atan2(slot.y - by, slot.x - bx));
        }

        auto positionIn = [&](TcNode const& node, uint32 guid, float& x, float& y, float& z) -> bool
        {
            for (Slot const& slot : node.slots)
                if (slot.guid == guid) { x = slot.x; y = slot.y; z = slot.z; return true; }
            return false;
        };
        auto jointOk = [&](TcNode const& node) -> bool
        {
            if (channel) return true;    // 引导期间允许临时脱离输出/治疗射程
            for (Player* member : members)
            {
                uint32 const guid = member->GetGUIDLow();
                float px = member->GetPositionX(), py = member->GetPositionY(), pz = member->GetPositionZ();
                positionIn(node, guid, px, py, pz);
                uint8 const role = roles[guid];
                Unit* anchor = role == ROLE_HEALER && tank ? static_cast<Unit*>(tank) : boss;
                float ax = anchor->GetPositionX(), ay = anchor->GetPositionY(), az = anchor->GetPositionZ();
                if (anchor == tank) positionIn(node, tank->GetGUIDLow(), ax, ay, az);
                float const maximum = UsableCombatCenterRange(member, anchor, role, false);
                float const distanceSq = (px-ax)*(px-ax) + (py-ay)*(py-ay) + (pz-az)*(pz-az);
                float const shotMinimum = member->getClass() == CLASS_HUNTER ? HunterMinimumShotCenterRange(member, anchor) : 0.0f;
                if (distanceSq > maximum * maximum || distanceSq < shotMinimum * shotMinimum) return false;
                if (!map->IsInLineOfSight(px, py, pz + member->GetCollisionHeight(),
                    ax, ay, az + anchor->GetCollisionHeight(), true)) return false;
                if (role == ROLE_HEALER) continue;
                bool hasHealer = false, covered = false;
                for (Player* healer : members)
                {
                    if (!PlayerbotAI::IsHeal(healer) || !healer->GetPlayerbotAI()) continue;
                    hasHealer = true;
                    float hx = healer->GetPositionX(), hy = healer->GetPositionY(), hz = healer->GetPositionZ();
                    positionIn(node, healer->GetGUIDLow(), hx, hy, hz);
                    char const* heal = healer->getClass() == CLASS_PRIEST ? "flash heal"
                        : healer->getClass() == CLASS_PALADIN ? "flash of light"
                        : healer->getClass() == CLASS_SHAMAN ? "healing wave" : "healing touch";
                    float range = 0.0f;
                    if (healer->GetPlayerbotAI() && healer->GetPlayerbotAI()->GetSpellRange(heal, &range)
                        && (px-hx)*(px-hx) + (py-hy)*(py-hy) + (pz-hz)*(pz-hz) <= range * range
                        && map->IsInLineOfSight(px, py, pz+1.0f, hx, hy, hz+1.0f, true)) covered = true;
                }
                if (hasHealer && !covered) return false;
            }
            return true;
        };

        TcNode init;
        init.slots = fixedSlots;
        init.angles = fixedAngles;
        init.score = scoreOf(init);
        outBeam = 0;
        // 固定约束（真人/坦克/不可移动者）本身已经超 N：这是 fixed_overcapacity，
        // 不是"搜索没找到"（DESIGN §4.4/§6.2）。
        if (quagmirran::ExposureWindow(fixedAngles, cone) > cap)
            sLog.outError("[TRACKED-CONE] event=plan kind=capacity_fixed fixed_overcapacity "
                "window=%u cap=%u fixed=%u", quagmirran::ExposureWindow(fixedAngles, cone), cap,
                uint32(fixedSlots.size()));

        // ---- cap 1..N 逐级放宽 ------------------------------------------------
        for (uint32 tryCap = 1; tryCap <= cap; ++tryCap)
        {
            if (quagmirran::ExposureWindow(fixedAngles, windowCone) > tryCap) continue;
            std::vector<TcNode> beam;
            beam.push_back(init);
            bool exhausted = false;
            for (Player* member : members)
            {
                uint32 const guid = member->GetGUIDLow();
                if (pinned[guid]) continue;
                std::vector<TcNode> next;
                for (TcNode const& node : beam)
                    for (TcCandidate const& cand : candidates[guid])
                    {
                        TcNode child = append(node, member, cand);
                        if (quagmirran::ExposureWindow(child.angles, windowCone) > tryCap) continue;
                        child.score = scoreOf(child);
                        next.push_back(std::move(child));
                    }
                if (next.empty()) { exhausted = true; break; }
                std::stable_sort(next.begin(), next.end(), byScore);
                if (next.size() > 64) next.resize(64);
                beam = std::move(next);
                outBeam = uint32(beam.size());
            }
            if (exhausted) continue;
            std::stable_sort(beam.begin(), beam.end(), byScore);
            for (TcNode const& node : beam)
            {
                // 全员（含固定成员）都在节点里才算完整
                if (node.slots.size() != members.size()) continue;                if (!jointOk(node)) continue;
                // 成功：按成员顺序重排后发布
                plan.slots.clear();
                for (Player* member : members)
                {
                    float mx, my, mz;
                    if (!positionIn(node, member->GetGUIDLow(), mx, my, mz)) continue;
                    Slot slot;
                    slot.guid = member->GetGUIDLow();
                    slot.role = roles[member->GetGUIDLow()];
                    slot.x = mx; slot.y = my; slot.z = mz;
                    plan.slots.push_back(slot);
                }
                outCap = tryCap;
                outWindow = quagmirran::ExposureWindow(node.angles, cone);
                outCandidates = totalCandidates;
                outReason = "ok";
                return true;
            }
            sLog.outError("[TRACKED-CONE] event=plan cap=%u rejected=joint_recheck nodes=%u",
                tryCap, uint32(beam.size()));
        }

        // ---- 无解降级：每人保留仍可行旧点，否则原地 hold ---------------------
        TcNode degrade = init;
        for (Player* member : members)
        {
            uint32 const guid = member->GetGUIDLow();
            if (pinned[guid]) continue;
            bool placed = false;
            for (TcCandidate const& cand : candidates[guid])
            {
                TcNode child = append(degrade, member, cand);
                if (quagmirran::ExposureWindow(child.angles, windowCone) > cap) continue;
                child.score = scoreOf(child);
                degrade = std::move(child);
                placed = true;
                break;
            }
            if (!placed)
            {
                outFailed.push_back(guid);
                Slot slot;
                slot.guid = guid;
                slot.role = roles[guid];
                slot.x = member->GetPositionX();
                slot.y = member->GetPositionY();
                slot.z = member->GetPositionZ();
                degrade.slots.push_back(slot);
                if (quagmirran::InRadius(slot.x - bx, slot.y - by, slot.z - bz, radius, reach[guid]))
                    degrade.angles.push_back(std::atan2(slot.y - by, slot.x - bx));
            }
        }
        plan.slots.clear();
        for (Player* member : members)
        {
            float mx, my, mz;
            if (!positionIn(degrade, member->GetGUIDLow(), mx, my, mz)) continue;
            Slot slot;
            slot.guid = member->GetGUIDLow();
            slot.role = roles[member->GetGUIDLow()];
            slot.x = mx; slot.y = my; slot.z = mz;
            plan.slots.push_back(slot);
        }
        outCap = cap;
        outWindow = quagmirran::ExposureWindow(degrade.angles, cone);
        outCandidates = totalCandidates;
        outReason = outFailed.empty() ? "capacity_search_exhausted" : "no_candidate";
        return false;
    }

    // 引导前基准点：Recover 的首选（DESIGN §5.3）。只在该场战斗第一次收敛时记录，
    // 之后不再被临时点覆盖 —— 否则"回位"会回到上一次的临时安全点。
    inline void TcCaptureBase(std::vector<Player*> const& members, Plan const& previous)
    {
        std::scoped_lock lock(TcMutex());
        for (Player* member : members)
        {
            if (!member || !member->GetGroup()) continue;
            auto it = TcGroups().find(member->GetGroup()->GetId());
            if (it == TcGroups().end()) continue;
            TcBot& state = it->second.bots[member->GetGUIDLow()];
            if (state.hasBase) continue;
            float x = member->GetPositionX(), y = member->GetPositionY(), z = member->GetPositionZ();
            for (Slot const& slot : previous.slots)
                if (slot.guid == member->GetGUIDLow()) { x = slot.x; y = slot.y; z = slot.z; break; }
            state.baseX = x; state.baseY = y; state.baseZ = z;
            state.hasBase = true;
        }
    }

    inline bool TcBaseOf(Player* member, float& x, float& y, float& z)
    {
        if (!member || !member->GetGroup()) return false;
        std::scoped_lock lock(TcMutex());
        auto it = TcGroups().find(member->GetGroup()->GetId());
        if (it == TcGroups().end()) return false;
        auto found = it->second.bots.find(member->GetGUIDLow());
        if (found == it->second.bots.end() || !found->second.hasBase) return false;
        x = found->second.baseX; y = found->second.baseY; z = found->second.baseZ;
        return true;
    }

    // 绑定关闭 / bot 离队 / 失战：释放该 bot 的临时槽记录（不清组级 epoch）。
    inline void TcReleaseBot(Player* bot)
    {
        if (!bot || !bot->GetGroup()) return;
        std::scoped_lock lock(TcMutex());
        auto it = TcGroups().find(bot->GetGroup()->GetId());
        if (it == TcGroups().end()) return;
        it->second.bots.erase(bot->GetGUIDLow());
    }

    // 本场战斗冻结的角度基准（DESIGN §4.1）：只在 combatEpoch 首次生成，之后不随 boss
    // 微转转动整圈；新一场战斗（TcReconcile 重建状态）重新取朝向。
    inline float TcAlpha0(Player* leader, Unit* boss)
    {
        if (!leader || !leader->GetGroup()) return boss->GetOrientation();
        std::scoped_lock lock(TcMutex());
        auto it = TcGroups().find(leader->GetGroup()->GetId());
        if (it == TcGroups().end()) return boss->GetOrientation();
        if (!it->second.alpha0Set)
        {
            it->second.alpha0 = boss->GetOrientation();
            it->second.alpha0Set = true;
        }
        return it->second.alpha0;
    }

    // 点名确定后的临时跑位计划（DESIGN.md §5.2）。
    // 与容量分配分开实现：目标已定时"救出实际锥"优先于"抽象预分散"；
    // 被点名的非坦克只许径向向外，被点名的坦克钉住，已安全者不强制位移。
    inline void ComputeTrackedConeEvade(Player* leader, Unit* boss, encounterstrategy::Rule const& rule,
        std::vector<Player*> const& members, Player* tank, Spell* channel, Unit* selected,
        std::list<Unit*> const& idle, Plan& plan)
    {
        float const bx = boss->GetPositionX(), by = boss->GetPositionY(), bz = boss->GetPositionZ();
        float const marginAngle = 2.0f * float(M_PI) / 180.0f;
        float const radius = TrackedConeRadius(boss, rule);
        std::vector<float> angles;
        for (Player* member : members)
        {
            uint32 const guid = member->GetGUIDLow();
            uint8 const role = member == tank ? ROLE_TANK : RoleOf(member, boss);
            Slot slot; slot.guid = guid; slot.role = role;
            float const cx = member->GetPositionX(), cy = member->GetPositionY(), cz = member->GetPositionZ();
            slot.x = cx; slot.y = cy; slot.z = cz;
            uint8 phase = TC_BASE;
            bool alreadySafe = false;
            if (!member->GetPlayerbotAI() || member->HasCharmer())
            {
                // 真人与被控者只作为固定约束：不下发移动，也不宣称能保证 N。
                phase = TC_SAFE_HOLD;
                alreadySafe = true;
            }
            else if (selected == member && member == tank)
            {
                // 点名坦克钉住：一动整条锥就扫队伍（2026-11-16 实测 11 / 10.6 码）。
                phase = TC_SELECTED_HOLD;
            }
            else
            {
                bool const selectedMember = selected == member;
                float const bearing = atan2f(cy - by, cx - bx);
                bool const safeNow = !TrackedConeUnsafeEx(member, boss, cx, cy, cz, rule, marginAngle, 0.0f);
                if (safeNow)
                {
                    // 已经安全：不为"必须有点位移"强迫绕圈
                    phase = TC_SAFE_HOLD;
                    alreadySafe = true;
                }
                else
                {
                    float ex = cx, ey = cy, ez = cz;
                    if (TcFindEvadePoint(member, boss, rule, idle, selectedMember, bearing, ex, ey, ez))
                    {
                        slot.x = ex; slot.y = ey; slot.z = ez;
                        phase = TC_EVADE;
                    }
                    else
                    {
                        // 无路可逃：原地 hold（执行器只停自己的 spline），如实记录
                        phase = TC_AWAIT_TARGET;
                        sLog.outError("[TRACKED-CONE] event=decision decision=no_safe_route bot=%s guid=%u "
                            "reason=%s pos=%.2f,%.2f,%.2f", member->GetName(), guid,
                            selectedMember ? "selected_radial_blocked" : "no_candidate", cx, cy, cz);
                    }
                }
            }
            plan.slots.push_back(slot);
            if (quagmirran::InRadius(slot.x - bx, slot.y - by, slot.z - bz, radius, member->GetCombatReach()))
                angles.push_back(std::atan2(slot.y - by, slot.x - bx));
            TcBotStateSet(member, phase, true, slot.x, slot.y, slot.z, alreadySafe);
        }
        // 容量：先救出实际锥；仍然超 N 时如实记 capacity_violation，不留在抽象分散上。
        if (rule.coneMaxTargets)
        {
            uint32 const window = quagmirran::ExposureWindow(angles, TrackedConeAngle(rule));
            if (window > rule.coneMaxTargets)
            {
                sLog.outError("[TRACKED-CONE] event=plan kind=evade capacity_violation window=%u cap=%u "
                    "over=%u assigned=%u eligible=%u", window, rule.coneMaxTargets, window - rule.coneMaxTargets,
                    uint32(plan.slots.size()), uint32(members.size()));
            }
        }
    }


    // Tracked cone executor: the channel follows its selected unit. Establish angular
    // separation on engagement, not on the first damage tick; never rotate the
    // whole formation with the channel's changing orientation.
    inline bool ComputeTrackedCone(Player* leader, Unit* boss, encounterstrategy::Rule const& rule, uint64 generation)
    {
        Group* group = leader->GetGroup();
        Map* map = leader->GetMap();
        std::vector<Player*> members;
        Player* tank = nullptr;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || !member->IsInWorld() || !member->IsAlive() || !member->IsInMap(leader)) continue;
            members.push_back(member);
            if (!tank && PlayerbotAI::IsTank(member)) tank = member;
        }
        // Human positions and the tank anchor are fixed constraints. Plan healers
        // before DPS so the final DPS slots stay inside actual healing coverage.
        std::stable_sort(members.begin(), members.end(), [tank](Player* a, Player* b)
        {
            auto rank = [tank](Player* p) { return !p->GetPlayerbotAI() ? 0 : p == tank ? 1 : PlayerbotAI::IsHeal(p) ? 2 : 3; };
            return rank(a) < rank(b) || (rank(a) == rank(b) && a->GetGUIDLow() < b->GetGUIDLow());
        });
        Spell* channel = TrackedConeChannel(boss, rule);
        Unit* selected = channel ? channel->m_targets.getUnitTarget() : nullptr;
        uint64 const selectedGuid = selected ? selected->GetObjectGuid().GetRawValue() : 0;
        uint32 const planStartedAt = WorldTimer::getMSTime();
        // [2026-11-17] 点名临时跑位：共享组状态（epoch/revision/TTL）必须先于节流判断，
        // 否则"目标刚解析"的那一 tick 会被 plan_ms 吞掉（DESIGN §5.3 的首要要求）。
        TcGroup tc;
        bool reactForce = false;
        if (rule.coneReactOnTarget)
        {
            tc = TcReconcile(leader, boss, rule, channel, generation);
            reactForce = tc.forceNext;
        }
        Plan previous;
        {
            std::scoped_lock lock(PlanMutex());
            auto it = Plans().find(group->GetId());
            if (it != Plans().end() && it->second.mapId == map->GetId()
                && it->second.instanceId == map->GetInstanceId() && it->second.bossEntry == boss->GetEntry()) previous = it->second;
            if (previous.computedAt && previous.strategyGeneration == generation
                && previous.mechanicSpell == (channel ? rule.channelSpell : 0u)
                && previous.mechanicTarget == selectedGuid
                && WorldTimer::getMSTimeDiff(previous.computedAt, WorldTimer::getMSTime()) < rule.planMs
                && !reactForce) return true;
        }
        Plan plan;
        plan.groupId = group->GetId(); plan.mapId = map->GetId(); plan.instanceId = map->GetInstanceId();
        plan.bossEntry = boss->GetEntry(); plan.mode = MODE_SPREAD; plan.computedAt = WorldTimer::getMSTime();
        // [2026-11-17] 引导刚结束的 300ms 连续确认窗口内不改计划：否则"结束"瞬间就会
        //   把临时安全点收回基准点，和回位抢同一份 slots（DESIGN §5.1/§5.3）。
        if (rule.coneReactOnTarget && !channel && tc.channelEndMs && !tc.recoverDue)
            return true;
        float const bx = boss->GetPositionX(), by = boss->GetPositionY(), bz = boss->GetPositionZ();
        float const radius = TrackedConeRadius(boss, rule), separation = TrackedConeAngle(rule) * 0.5f + rule.separationDegrees * float(M_PI) / 180.0f;
        plan.strategyGeneration = generation;
        plan.mechanicSpell = channel ? rule.channelSpell : 0u; plan.mechanicTarget = selectedGuid;
        std::list<Unit*> const idle = ScanHostiles(leader, 80.0f);
        // 非 react 模式下也把基础键填进 tc，只用于日志（epoch/revision 恒为 0）。
        if (!rule.coneReactOnTarget)
        {
            tc.used = false;
            tc.groupId = plan.groupId;
            tc.mapId = plan.mapId;
            tc.instanceId = plan.instanceId;
            tc.bossGuid = boss->GetObjectGuid().GetRawValue();
            tc.generation = generation;
        }
        auto geometryOf = [&](std::vector<Slot> const& slots, uint32& windowOut, float& minGapOut)
        {
            std::vector<float> angles;
            for (Slot const& slot : slots)
            {
                float reach = 1.5f;
                for (Player* member : members)
                    if (member->GetGUIDLow() == slot.guid) { reach = member->GetCombatReach(); break; }
                if (quagmirran::InRadius(slot.x - bx, slot.y - by, slot.z - bz, radius, reach))
                    angles.push_back(std::atan2(slot.y - by, slot.x - bx));
            }
            windowOut = quagmirran::ExposureWindow(angles, TrackedConeAngle(rule));
            std::vector<float> const gaps = quagmirran::PairwiseGaps(angles);
            minGapOut = gaps.empty() ? 0.0f : gaps.front() * 180.0f / float(M_PI);
        };
        auto publishPlan = [&](char const* kind, uint32 cap, uint32 candidates, uint32 beam,
            uint32 elapsedMs)
        {
            uint32 window = 0;
            float minGap = 0.0f;
            geometryOf(plan.slots, window, minGap);
            uint32 planVersion = 0;
            {
                std::scoped_lock lock(PlanMutex());
                Plan& stored = Plans()[plan.groupId];
                planVersion = stored.planVersion + 1;
                plan.planVersion = planVersion;
                plan.capacity = cap;
                plan.windowMax = window;
                plan.channelEpoch = rule.coneReactOnTarget ? tc.channelEpoch : 0;
                plan.targetRevision = rule.coneReactOnTarget ? tc.targetRevision : 0;
                plan.targetGuid = rule.coneReactOnTarget ? tc.targetGuid : 0;
                plan.reactPhase = (rule.coneReactOnTarget && channel) ? uint8(1) : uint8(0);
                stored = plan;
            }
            if (rule.coneReactOnTarget)
            {
                std::scoped_lock lock(TcMutex());
                auto it = TcGroups().find(plan.groupId);
                if (it != TcGroups().end())
                {
                    it->second.planVersion = planVersion;
                    it->second.lastPlanAt = WorldTimer::getMSTime();
                    it->second.lastPlanMs = elapsedMs;
                    it->second.capacity = cap;
                    it->second.windowMax = window;
                    it->second.forceNext = false;
                }
            }
            // DESIGN §6.1 event=plan：assigned/eligible/fixed 数、window_max、cap、min_gap、
            // 计划耗时、候选数、beam 截断、reuse/fallback 原因都要能从这一行判定。
            // 节流：内容有实质变化立即报，否则同一份计划 1 秒一条摘要（plan_ms=150 会产生
            // 每秒约 7 个新版本，逐条打会把 Server.log 刷爆）。
            uint32 const assigned = uint32(plan.slots.size());
            static std::mutex logMutex;
            static std::map<uint32, std::pair<uint32, uint64>> lastLogged;
            uint64 sig = 1469598103934665603ull;
            for (char const* c = kind; *c; ++c) { sig ^= uint64(uint8(*c)); sig *= 1099511628211ull; }
            sig = sig * 131u + assigned;
            sig = sig * 131u + cap;
            sig = sig * 131u + window;
            sig = sig * 131u + uint32(rule.coneReactOnTarget) * 3u + uint32(tc.recoverDue);
            {
                std::lock_guard<std::mutex> guard(logMutex);
                auto& slot = lastLogged[plan.groupId];
                uint32 const now = WorldTimer::getMSTime();
                bool const same = slot.second == sig;
                if (same && WorldTimer::getMSTimeDiff(slot.first, now) < 1000) return;
                slot.first = now ? now : 1;
                slot.second = sig;
            }
            sLog.outError("[TRACKED-CONE] event=plan kind=%s %s assigned=%u eligible=%u cap=%u "
                "window_max=%u min_gap=%.1f elapsed_ms=%u candidates=%u beam=%u react=%u recover=%u",
                kind, TcKeys(tc).c_str(), assigned, uint32(members.size()), cap,
                window, minGap, elapsedMs, candidates, beam, uint32(rule.coneReactOnTarget),
                uint32(tc.recoverDue));
        };

        // ===== [2026-11-17] 点名确定后的临时跑位（react=1 且通道有效）=============
        //   放在容量分配之前：引导期间"救出实际锥"优先于抽象预分散（DESIGN §5.2）。
        if (rule.coneReactOnTarget && channel)
        {
            TcCaptureBase(members, previous);
            ComputeTrackedConeEvade(leader, boss, rule, members, tank, channel, selected, idle, plan);
            publishPlan("evade", rule.coneMaxTargets, 0, 0,
                uint32(WorldTimer::getMSTimeDiff(planStartedAt, WorldTimer::getMSTime())));
            return !plan.slots.empty();
        }

        // ===== [2026-11-17] 锥容量分配（cone_max_targets>=1，默认 0 不走这里）=====
        if (rule.coneMaxTargets >= 1)
        {
            std::vector<uint32> failed;
            uint32 cap = 0, window = 0, candidates = 0, beam = 0;
            char const* reason = "ok";
            auto reuseOf = [&](uint32 guid, float& x, float& y, float& z) -> bool
            {
                // Recover：引导前基准点优先；平时：上一次的可行槽。
                if (rule.coneReactOnTarget && tc.recoverDue)
                    for (Player* member : members)
                        if (member->GetGUIDLow() == guid) { if (TcBaseOf(member, x, y, z)) return true; break; }
                for (Slot const& old : previous.slots)
                    if (old.guid == guid) { x = old.x; y = old.y; z = old.z; return true; }
                return false;
            };
            bool const complete = AllocateTrackedConeCapacity(leader, boss, rule, members, tank,
                channel, selected, TcAlpha0(leader, boss), reuseOf, plan, cap, window, candidates,
                beam, reason, failed);
            uint32 exactWindow = 0;
            float minGap = 0.0f;
            geometryOf(plan.slots, exactWindow, minGap);
            if (complete && exactWindow > rule.coneMaxTargets)
            {
                // 安全裕量锥通过、精确窗口仍超 N：不伪报满员合格（DESIGN §3 末段）。
                TcCounterAdd(leader, TC_CTR_CAPACITY_FAIL);
                sLog.outError("[TRACKED-CONE] event=plan kind=capacity capacity_violation window=%u cap=%u",
                    exactWindow, rule.coneMaxTargets);
            }
            if (!complete)
            {
                // 降级 1：旧计划整体重新校验（几何/容量/角色/路径），通过则保留。
                uint32 previousWindow = 0;
                float previousGap = 0.0f;
                geometryOf(previous.slots, previousWindow, previousGap);
                bool reusable = !previous.slots.empty() && previousWindow <= rule.coneMaxTargets;
                for (Slot const& old : previous.slots)
                {
                    if (!reusable) break;
                    Player* member = nullptr;
                    for (Player* p : members) if (p->GetGUIDLow() == old.guid) { member = p; break; }
                    if (!member) { reusable = false; break; }
                    reusable = !TrackedConeUnsafeEx(member, boss, old.x, old.y, old.z, rule,
                            2.0f * float(M_PI) / 180.0f, 0.5f)
                        && PathLooksWalkable(map, member->GetPositionX(), member->GetPositionY(),
                            member->GetPositionZ(), old.x, old.y, old.z)
                        && PathSafeFromHazards(member, member->GetPositionX(), member->GetPositionY(),
                            member->GetPositionZ(), old.x, old.y, old.z)
                        && SafeFromHazards(member, old.x, old.y)
                        && SafeFromIdleHostiles(member, old.x, old.y, idle);
                }
                if (reusable)
                {
                    plan.slots = previous.slots;
                    reason = "reuse_previous";
                }
                else
                    TcCounterAdd(leader, TC_CTR_CAPACITY_FAIL);
                sLog.outError("[TRACKED-CONE] event=plan kind=degrade %s reason=%s failed=%u "
                    "window=%u cap=%u", TcKeys(tc).c_str(), reason, uint32(failed.size()),
                    exactWindow, rule.coneMaxTargets);
            }
            publishPlan(complete ? "capacity" : "degrade", rule.coneMaxTargets, candidates, beam,
                uint32(WorldTimer::getMSTimeDiff(planStartedAt, WorldTimer::getMSTime())));
            return !plan.slots.empty();
        }

        auto positionOf = [&](Player* member, float& x, float& y, float& z)
        {
            x = member->GetPositionX(); y = member->GetPositionY(); z = member->GetPositionZ();
            for (Slot const& slot : plan.slots)
                if (slot.guid == member->GetGUIDLow()) { x = slot.x; y = slot.y; z = slot.z; break; }
        };
        for (Player* member : members)
        {
            Slot slot; slot.guid = member->GetGUIDLow(); slot.role = member == tank ? ROLE_TANK : RoleOf(member, boss);
            float const cx = member->GetPositionX(), cy = member->GetPositionY(), cz = member->GetPositionZ();
            float x = cx, y = cy, z = cz;
            // [2026-11-16] 坦克被引导点名时钉住：引导锥跟着被点名的目标走，坦克一动整条锥
            //   就扫过队伍（实测两次点名各被改派约 11 / 10.6 码）。被点名期间不参与任何重排，
            //   引导结束、selected 不再是它时自然回到下面的常规判定。
            if (member == tank && selected == member)
            {
                slot.x = cx; slot.y = cy; slot.z = cz;
                plan.slots.push_back(slot);
                continue;
            }
            bool const movable = member->GetPlayerbotAI() && (member != tank || TrackedConeUnsafe(member, boss, cx, cy, cz, rule));
            if (movable)
            {
                auto valid = [&](float px, float py, float& pz) -> bool
                {
                    float const dx = px - bx, dy = py - by;
                    if (!TerrainOK(map, cz, px, py, pz)
                        || TrackedConeUnsafe(member, boss, px, py, pz, rule)
                        || !SafeFromIdleHostiles(member, px, py, idle) || !SafeFromHazards(member, px, py)) return false;
                    if (selected == member)
                    {
                        // A tracked beam still hits after a sideways dodge. Keep
                        // its bearing and escape radially, without sweeping allies.
                        float const bearing = atan2f(cy - by, cx - bx);
                        if (quagmirran::AngleDifference(atan2f(dy, dx), bearing) > rule.radialDegrees * float(M_PI) / 180.0f) return false;
                    }
                    if (!channel)
                    {
                        if (MeleeFrontUnsafe(member, boss, px, py)) return false;
                        for (Slot const& peer : plan.slots)
                        {
                            Player* other = nullptr;
                            for (Player* p : members) if (p->GetGUIDLow() == peer.guid) { other = p; break; }
                            if (!other) continue;
                            // Two truly out-of-radius members need no artificial
                            // angular offset. Offensive range includes boss size;
                            // acid radius only includes the receiving player's reach.
                            if (!quagmirran::InRadius(dx, dy, pz - bz, radius, member->GetCombatReach())
                                && !quagmirran::InRadius(peer.x - bx, peer.y - by, peer.z - bz, radius, other->GetCombatReach())) continue;
                            if (quagmirran::AngleDifference(atan2f(dy, dx), atan2f(peer.y - by, peer.x - bx)) < separation) return false;
                        }
                    }
                    // [2026-11-16] 候选点同样要守角色下限：这张图原来只有"最远射程"上限，
                    //   搜索步会往 boss 方向走 ⇒ 远程被摆到 2.65 码（实测）。下限用
                    //   RoleMinDistance（默认 12 码），坦克/近战不受影响。
                    //   [2026-11-17] 引导期间也要守：实测法师在 channel=0 时仍被摆到 6.23 码，
                    //   引导时的径向逃离只会往外，卡下限不会妨碍躲锥。
                    if (slot.role != ROLE_TANK && slot.role != ROLE_MELEE)
                    {
                        // [2026-11-17 站长口径] 远程不进近战的硬下限是 8 码（不是阵型的 12 码带），
                        //   与 ChaseTo / CorrectOffensivePosition / HunterCorrectRange 同一口径。
                        //   [2026-11-17 C] 特殊 boss 覆盖：encounter tactics 配了 ranged_boss_distance 时，
                        //   远程/治疗/中距的槽位下限抬到该值（数据驱动，只有配了的 boss 生效）。
                        float minRange = std::min(RoleMinDistance(slot.role, boss->GetEntry()), 8.0f);
                        float const bossKeep = encountertactics::For(member->GetMapId(), boss->GetEntry()).rangedBossDistance;
                        if (bossKeep > 0.0f
                            && (slot.role == ROLE_RANGED || slot.role == ROLE_MID || slot.role == ROLE_HEALER))
                            minRange = std::max(minRange, bossKeep);
                        if (minRange > 0.0f && Dist2d(px, py, bx, by) < minRange) return false;
                    }
                    // Survival can temporarily leave offensive/healing range.
                    // Otherwise retain real spell reach rather than role-band radii.
                    if (!channel)
                    {
                        Unit* anchor = slot.role == ROLE_HEALER && tank ? static_cast<Unit*>(tank) : boss;
                        float ax = anchor->GetPositionX(), ay = anchor->GetPositionY(), az = anchor->GetPositionZ();
                        if (anchor == tank) positionOf(tank, ax, ay, az);
                        float const maximum = UsableCombatCenterRange(member, anchor, slot.role, false);
                        float const distanceSq = (px-ax)*(px-ax) + (py-ay)*(py-ay) + (pz-az)*(pz-az);
                        float const shotMinimum = member->getClass() == CLASS_HUNTER ? HunterMinimumShotCenterRange(member, anchor) : 0.0f;
                        if (distanceSq > maximum * maximum || distanceSq < shotMinimum * shotMinimum
                            || !map->IsInLineOfSight(px, py, pz+member->GetCollisionHeight(), ax, ay, az+anchor->GetCollisionHeight(), true)) return false;
                        bool hasHealer = false, covered = false;
                        for (Player* healer : members)
                        {
                            if (!PlayerbotAI::IsHeal(healer) || !healer->GetPlayerbotAI()) continue;
                            hasHealer = true;
                            float hx, hy, hz; positionOf(healer, hx, hy, hz);
                            if (healer == member) { hx = px; hy = py; hz = pz; }
                            char const* heal = healer->getClass() == CLASS_PRIEST ? "flash heal"
                                : healer->getClass() == CLASS_PALADIN ? "flash of light"
                                : healer->getClass() == CLASS_SHAMAN ? "healing wave" : "healing touch";
                            float range = 0.0f;
                            if (healer->GetPlayerbotAI() && healer->GetPlayerbotAI()->GetSpellRange(heal, &range)
                                && (px-hx)*(px-hx)+(py-hy)*(py-hy)+(pz-hz)*(pz-hz) <= range*range
                                && map->IsInLineOfSight(px,py,pz+1.0f,hx,hy,hz+1.0f,true)) covered = true;
                        }
                        if (hasHealer && !covered) return false;
                    }
                    if (!PathLooksWalkable(map, cx, cy, cz, px, py, pz)
                        || !PathSafeFromHazards(member, cx, cy, cz, px, py, pz)) return false;
                    for (int sample = 1; sample <= 16; ++sample)
                        if (!SafeFromIdleHostiles(member, cx+(px-cx)*float(sample)/16.0f,
                            cy+(py-cy)*float(sample)/16.0f, idle)) return false;
                    return true;
                };
                bool found = valid(x, y, z);
                // [2026-11-17] Recover（react=1，引导结束满 300ms）：引导前基准点优先于
                //   上一次的临时点，避免"回位回到上一次的临时安全点"（DESIGN §5.3）。
                if (!found && rule.coneReactOnTarget && tc.recoverDue)
                {
                    float ux = 0.0f, uy = 0.0f, uz = 0.0f;
                    if (TcBaseOf(member, ux, uy, uz))
                    {
                        float oz = uz;
                        if (valid(ux, uy, oz)) { x = ux; y = uy; z = oz; found = true; }
                    }
                }
                // Keep a feasible in-flight endpoint stable while allies disperse.
                if (!found)
                    for (Slot const& old : previous.slots)
                        if (old.guid == slot.guid)
                        {
                            float oz = old.z;
                            if (valid(old.x, old.y, oz)) { x = old.x; y = old.y; z = oz; found = true; }
                            break;
                        }
                if (!found && selected == member)
                {
                    float const bearing = atan2f(cy-by, cx-bx);
                    for (float step = rule.searchStep; step <= rule.searchDistance && !found; step += rule.searchStep)
                    {
                        x = cx + step*cosf(bearing); y = cy + step*sinf(bearing); z = cz;
                        found = valid(x, y, z);
                    }
                }
                else
                    for (float step = rule.searchStep; step <= rule.searchDistance && !found; step += rule.searchStep)
                        for (uint32 direction = 0; direction < rule.directions && !found; ++direction)
                        {
                            float const angle = float(direction)*2.0f*float(M_PI)/float(rule.directions);
                            x = cx+step*cosf(angle); y = cy+step*sinf(angle); z = cz;
                            found = valid(x,y,z);
                        }
                if (!found) continue; // Never publish an unsafe fallback slot.
            }
            slot.x = x; slot.y = y; slot.z = z; plan.slots.push_back(slot);
        }
        // 旧分支（cap=0）的行为逐字未变，只把发布统一成 publishPlan 以便带
        // plan_version/geometry 日志；判定输入仍是同一份 plan.slots。
        publishPlan("base", 0, 0, 0,
            uint32(WorldTimer::getMSTimeDiff(planStartedAt, WorldTimer::getMSTime())));
        return !plan.slots.empty();
    }

    inline bool TankWallAssigned(Player* bot)
    {
        if (!bot || !bot->GetGroup() || !PlayerbotAI::IsTank(bot)) return false;
        std::scoped_lock lock(PlanMutex());
        auto it = Plans().find(bot->GetGroup()->GetId());
        if (it == Plans().end() || it->second.mode != MODE_TANK_WALL
            || it->second.mapId != bot->GetMapId() || it->second.instanceId != bot->GetInstanceId()
            || !it->second.computedAt || WorldTimer::getMSTimeDiff(it->second.computedAt, WorldTimer::getMSTime()) > 3000) return false;
        for (Slot const& slot : it->second.slots) if (slot.guid == bot->GetGUIDLow()) return true;
        return false;
    }

    inline bool FindTankWallPoint(Player* tank, Unit* boss, float& ox, float& oy, float& oz)
    {
        if (!tank || !boss || !tank->IsInMap(boss)) return false;
        Map* map = tank->GetMap();
        float const cx = tank->GetPositionX(), cy = tank->GetPositionY(), cz = tank->GetPositionZ();
        auto const hostiles = ScanHostiles(tank, 80.0f);
        auto usable = [&](float x, float y, float& z)
        {
            float const length = Dist2d(x, y, boss->GetPositionX(), boss->GetPositionY());
            if (length < 1.0f || length > 35.0f) return false;
            if (!TerrainOK(map, cz, x, y, z) || !WallBehind(boss, x, y, z)
                || !SlotHasLosTo(boss, map, x, y, z)
                || !SafeFromIdleHostiles(tank, x, y, hostiles) || !SafeFromHazards(tank, x, y)
                || !PathLooksWalkable(map, cx, cy, cz, x, y, z)
                || !PathSafeFromHazards(tank, cx, cy, cz, x, y, z)) return false;
            if (Dist2d(cx, cy, x, y) < 0.1f) return true;
            PathFinder path(tank);
            if (!path.calculate(x, y, z) || (path.getPathType() & (PATHFIND_NOPATH | PATHFIND_INCOMPLETE))) return false;
            auto const& points = path.getPath();
            if (points.size() < 2 || (points.back() - G3D::Vector3(x, y, z)).squaredLength() > 0.25f) return false;
            auto const& end = points.back();
            if (!SafeFromIdleHostiles(tank, end.x, end.y, hostiles) || !SafeFromHazards(tank, end.x, end.y)) return false;
            return true;
        };
        float z = cz;
        if (usable(cx, cy, z)) { ox = cx; oy = cy; oz = z; return true; }
        for (float radius = 0.75f; radius <= 35.0f; radius += 0.75f)
            for (int direction = 0; direction < 32; ++direction)
            {
                float const angle = float(direction) * 6.2831853f / 32.0f;
                float const x = cx + radius * cosf(angle), y = cy + radius * sinf(angle);
                z = cz;
                if (!usable(x, y, z)) continue;
                ox = x; oy = y; oz = z;
                return true;
            }
        return false;
    }

    inline bool TacticalSpreadAssigned(Player* bot)
    {
        if (!bot || !bot->GetGroup() || bot->HasCharmer()) return false;
        std::scoped_lock lock(PlanMutex());
        auto it = Plans().find(bot->GetGroup()->GetId());
        if (it == Plans().end() || !it->second.tacticalSpread
            || it->second.mapId != bot->GetMapId() || it->second.instanceId != bot->GetInstanceId()
            || WorldTimer::getMSTimeDiff(it->second.computedAt, WorldTimer::getMSTime()) > 1000) return false;
        for (Slot const& slot : it->second.slots)
            if (slot.guid == bot->GetGUIDLow())
                return slot.role == ROLE_MID || slot.role == ROLE_RANGED || slot.role == ROLE_HEALER;
        return false;
    }

    inline bool ApplyTacticalSpread(Player* leader, Unit* boss, Player* tank,
        std::vector<Player*> members, Plan& plan, encountertactics::Rule const& rule,
        ai::spread::Point const& center, encountertactics::FormationGeometry const* formation)
    {
        if (rule.separation <= 0.0f) return true;
        Plan previous;
        {
            std::scoped_lock lock(PlanMutex());
            auto const it = Plans().find(plan.groupId);
            if (it != Plans().end() && it->second.tacticalSpread && it->second.mapId == plan.mapId
                && it->second.instanceId == plan.instanceId && it->second.bossEntry == plan.bossEntry)
                previous = it->second;
        }
        Map* map = leader->GetMap();
        auto const hostiles = ScanHostiles(leader, 80.0f);
        std::vector<Player*> movable;
        std::set<uint32> pending;
        for (Player* member : members)
        {
            uint8 const role = RoleOf(member,boss);
            if (!member->HasCharmer() && member->GetPlayerbotAI()
                && (role == ROLE_MID || role == ROLE_RANGED || role == ROLE_HEALER))
            { movable.push_back(member); pending.insert(member->GetGUIDLow()); }
        }
        // Reserve healer coverage first. Existing tank-wall slots remain anchors.
        auto const rangedBegin = std::stable_partition(movable.begin(), movable.end(), [&](Player* member)
        {
            return RoleOf(member, boss) == ROLE_HEALER;
        });
        auto rangedTarget = [&](Player* member) { return formation ? boss : CombatRangeTarget(member, boss); };
        auto rangedMinimum = [&](Player* member, Unit* target)
        {
            return formation && member->getClass() == CLASS_HUNTER
                ? HunterMinimumShotCenterRange(member, target) : 0.0f;
        };
        OrderRangedSlotMembers(rangedBegin, movable.end(), [&](Player* member)
        {
            Unit* target = rangedTarget(member);
            return std::make_pair(rangedMinimum(member, target), UsableCombatCenterRange(member, target, RoleOf(member, boss)));
        });
        plan.slots.erase(std::remove_if(plan.slots.begin(),plan.slots.end(),[&](Slot const& s)
            { return pending.count(s.guid) != 0; }),plan.slots.end());
        auto position = [&](Player* member) -> Slot
        {
            if (formation && member == tank)
            {
                Slot slot;
                auto const& destination = formation->tankDestination;
                slot.x = destination.x; slot.y = destination.y; slot.z = destination.z;
                return slot;
            }
            for (Slot const& slot : plan.slots)
                if (slot.guid == member->GetGUIDLow()) return slot;
            Slot slot; slot.guid = member->GetGUIDLow(); slot.role = RoleOf(member, boss);
            slot.x = member->GetPositionX(); slot.y = member->GetPositionY(); slot.z = member->GetPositionZ();
            return slot;
        };
        ai::spread::LatticeConfig lattice;
        lattice.radiusMax = LEASH_DIST;
        lattice.spacing = rule.separation+0.1f;
        auto const grid = ai::spread::LatticePhase(center,lattice,boss->GetOrientation());
        std::vector<ai::spread::Point> sharedGrid;
        if (formation)
            sharedGrid = ai::spread::LatticePhase(formation->RangedGridCenter(), lattice, 0.0f);
        auto pairRejection = [&](Player* member, uint8 role, ai::spread::Point const& p,
            Player* other, Slot const& s) -> uint32
        {
            float const x = p.x, y = p.y, z = p.z;
            if (Dist2d(x,y,s.x,s.y) < rule.separation) return 3;
            float const dx=x-s.x,dy=y-s.y,dz=z-s.z;
            if (rule.subgroupRange > 0.0f
                && member->GetGroup()->GetMemberGroup(member->GetObjectGuid())
                    == other->GetGroup()->GetMemberGroup(other->GetObjectGuid())
                && dx*dx+dy*dy+dz*dz > rule.subgroupRange*rule.subgroupRange) return 4;
            // Every candidate preserves actual healing coverage, including
            // both final support slots and still-unmoved party members.
            Player* healer = role == ROLE_HEALER ? member : (PlayerbotAI::IsHeal(other) ? other : nullptr);
            if (!healer) return 0;
            // A cohesive raid party retains its own healing coverage;
            // requiring every healer to cover all 25 players makes a
            // nearest-position raid packing needlessly infeasible.
            if (rule.subgroupRange > 0.0f
                && member->GetGroup()->GetMemberGroup(member->GetObjectGuid())
                    != other->GetGroup()->GetMemberGroup(other->GetObjectGuid())) return 0;
            float const hr = UsableCombatRange(healer, role == ROLE_HEALER ? other : member, ROLE_HEALER);
            float const hx = x-s.x, hy = y-s.y, hz = z-s.z;
            if (hx*hx+hy*hy+hz*hz > hr*hr
                || !map->IsInLineOfSight(x,y,z+1.5f,s.x,s.y,s.z+1.5f,false)) return 4;
            return 0;
        };
        auto routeAllowed = [&](Player* member, float x, float y, float z)
        {
            float const cx = member->GetPositionX(), cy = member->GetPositionY(), cz = member->GetPositionZ();
            if (!PathLooksWalkable(map, cx, cy, cz, x, y, z)
                || !PathSafeFromHazards(member, cx, cy, cz, x, y, z)) return false;
            if (Dist2d(cx, cy, x, y) <= 0.1f) return true;
            PathFinder path(member);
            if (!path.calculate(x, y, z) || (path.getPathType() & (PATHFIND_NOPATH | PATHFIND_INCOMPLETE))) return false;
            auto const& points = path.getPath();
            if (points.size() < 2 || (points.back() - G3D::Vector3(x, y, z)).squaredLength() > 0.0625f) return false;
            auto const& end = points.back();
            return SafeFromHazards(member, end.x, end.y) && SafeFromIdleHostiles(leader, end.x, end.y, hostiles);
        };
        constexpr size_t branchLimit = 64;
        auto enumerate = [&](size_t index, size_t const& remaining, auto const& tryCandidate) -> bool
        {
            Player* member = movable[index];
            uint8 const role = RoleOf(member,boss);
            bool const preferFar = formation && role != ROLE_HEALER;
            float const clearance = preferFar ? encountertactics::FormationMeleeClearance(member, boss) : 0.0f;
            Unit* target = role == ROLE_HEALER ? static_cast<Unit*>(tank) : rangedTarget(member);
            float const range = target ? UsableCombatCenterRange(member, target, role) : 0.0f;
            float const minimum = preferFar ? rangedMinimum(member, target) : 0.0f;
            float const cx = member->GetPositionX(), cy = member->GetPositionY(), cz = member->GetPositionZ();
            uint32 rejected[6] = {};
            auto reject = [&](uint32 reason) -> bool { ++rejected[reason]; return false; };
            auto valid = [&](float x, float y, float& z) -> bool
            {
                float const bd = Dist2d(x, y, center.x, center.y);
                if (bd < rule.rangedBossDistance || bd > LEASH_DIST
                    || (preferFar && !formation->OutsideMeleeCorridors(x, y, clearance))) return reject(0);
                if (!target || (formation && bd > range)) return reject(2);
                if (!TerrainOK(map, cz, x, y, z)
                    || !SafeFromIdleHostiles(leader, x, y, hostiles) || !SafeFromHazards(member, x, y)) return reject(1);
                ai::spread::Point anchor{target->GetPositionX(), target->GetPositionY(), target->GetPositionZ()};
                if (formation)
                    anchor = center;
                else if (role == ROLE_HEALER && tank)
                { Slot const s = position(tank); anchor = {s.x, s.y, s.z}; }
                if (preferFar ? !formation->InRangeOfAnchors(map, x, y, z, minimum, range)
                    : !encountertactics::InRangeOfAnchor(map, x, y, z, anchor, 0.0f, range))
                    return reject(2);
                for (Player* other : members)
                {
                    if (other == member || pending.count(other->GetGUIDLow())) continue;
                    Slot const s = position(other);
                    if (uint32 const reason = pairRejection(member, role, {x, y, z}, other, s))
                        return reject(reason);
                }
                if (!formation && !routeAllowed(member, x, y, z)) return reject(5);
                return true;
            };
            std::vector<Slot> candidates;
            auto add = [&](float x,float y,float z)
            {
                if (!remaining || !valid(x,y,z)) return;
                Slot slot; slot.guid=member->GetGUIDLow(); slot.role=role; slot.x=x; slot.y=y; slot.z=z;
                for (Slot const& old : candidates)
                    if (formation ? (x == old.x && y == old.y && z == old.z) : Dist2d(x,y,old.x,old.y) < 2.0f)
                        return;
                candidates.push_back(slot);
            };
            if (!preferFar)
            {
                add(cx,cy,cz);
                if (!candidates.empty() && tryCandidate(candidates.back())) return true;
            }
            size_t const currentCount = candidates.size();
            for (Slot const& old : previous.slots)
                if (old.guid == member->GetGUIDLow()) { add(old.x,old.y,old.z); break; }
            if (candidates.size() > currentCount && tryCandidate(candidates.back())) return true;
            size_t const checked = candidates.size();
            if (preferFar) add(cx,cy,cz);
            auto preferred = [&](auto const& a, auto const& b)
            {
                if (preferFar)
                {
                    auto const band = [&](auto const& point)
                    {
                        return std::floor(formation->ClosestRangedAnchor(point.x, point.y) / 2.0f);
                    };
                    float const bandA = band(a), bandB = band(b);
                    if (bandA != bandB) return bandA > bandB;
                }
                return Dist2d(cx,cy,a.x,a.y) < Dist2d(cx,cy,b.x,b.y);
            };
            auto nearest = preferFar ? sharedGrid : grid;
            std::stable_sort(nearest.begin(),nearest.end(),preferred);
            for (auto const& point : nearest)
            {
                add(point.x,point.y,point.z);
                if (!formation && candidates.size() >= 12) break;
            }
            if (preferFar)
                std::stable_sort(candidates.begin() + checked, candidates.end(), preferred);
            else if (rule.preferWall)
                std::stable_sort(candidates.begin()+checked,candidates.end(),[&](Slot const& a,Slot const& b)
                {
                    auto backed=[&](Slot const& s)
                    {
                        float const d=std::max(0.1f,Dist2d(s.x,s.y,center.x,center.y));
                        return WallAt(map,s.x,s.y,s.z,(s.x-center.x)/d,(s.y-center.y)/d);
                    };
                    return backed(a) && !backed(b);
                });
            for (size_t i=checked;i<candidates.size();++i)
            {
                if (!remaining) break;
                if (tryCandidate(candidates[i])) return true;
            }
            if (std::getenv("PB_TACTIC_TRACE") && (!formation || candidates.empty()))
                sLog.outError("[TACTICAL-SPREAD] bot=%s guid=%u role=%u found=0 candidates=%u branches=%u reject=%u/%u/%u/%u/%u/%u",
                    member->GetName(),member->GetGUIDLow(),uint32(role),uint32(candidates.size()),uint32(branchLimit-remaining),
                    rejected[0],rejected[1],rejected[2],rejected[3],rejected[4],rejected[5]);
            return false;
        };
        bool solved;
        if (formation)
        {
            namespace spread = ai::spread;
            std::vector<std::vector<spread::Candidate>> domains(movable.size());
            std::vector<Slot> seats;
            std::vector<size_t> owners;
            for (size_t index = 0; index < movable.size(); ++index)
                enumerate(index, branchLimit, [&](Slot const& slot)
                {
                    domains[index].push_back({{slot.x, slot.y, slot.z, 0.0f, uint32(seats.size())}});
                    seats.push_back(slot);
                    owners.push_back(index);
                    return false;
                });
            enum class Route { Unchecked, Allowed, Blocked };
            std::vector<Route> routes(seats.size(), Route::Unchecked);
            // Candidate tags identify slots and owners throughout the search. A blocked
            // route is cached and rejected even when a different assignment uses it.
            auto const result = spread::SolveCandidateDomains(domains, {},
                [&](spread::Point const& p, std::vector<spread::Point> const& chosen)
                {
                    if (routes[p.tag] == Route::Blocked) return false;
                    for (spread::Point const& q : chosen)
                    {
                        spread::Point const* later = &p;
                        spread::Point const* earlier = &q;
                        if (owners[p.tag] < owners[q.tag]) std::swap(later, earlier);
                        Slot const& a = seats[later->tag];
                        if (pairRejection(movable[owners[later->tag]], a.role, *later,
                            movable[owners[earlier->tag]], seats[earlier->tag])) return false;
                    }
                    return true;
                }, spread::DefaultBudget, [&](std::vector<spread::Point> const& assignment)
                {
                    for (spread::Point const& p : assignment)
                    {
                        Route& route = routes[p.tag];
                        if (route == Route::Unchecked)
                            route = routeAllowed(movable[owners[p.tag]], p.x, p.y, p.z)
                                ? Route::Allowed : Route::Blocked;
                        if (route == Route::Blocked) return false;
                    }
                    return true;
                });
            solved = result.status == spread::Status::Solved;
            if (solved)
                for (spread::Point const& point : result.slots)
                    plan.slots.push_back(seats[point.tag]);
            else if (std::getenv("PB_TACTIC_TRACE"))
                sLog.outError("[TACTICAL-SPREAD] boss=%u members=%u status=%u probes=%u",
                    boss->GetEntry(), uint32(movable.size()), uint32(result.status), uint32(result.visited));
        }
        else
            solved = ai::spread::AssignGeneratedSlots(movable.size(), branchLimit,
                [&](size_t index, size_t const& remaining, auto const& advance)
                {
                    Player* member = movable[index];
                    return enumerate(index, remaining, [&](Slot const& candidate)
                    {
                        pending.erase(member->GetGUIDLow());
                        plan.slots.push_back(candidate);
                        if (advance()) return true;
                        plan.slots.pop_back();
                        pending.insert(member->GetGUIDLow());
                        return false;
                    });
                });
        if (rule.subgroupRange > 0.0f && !solved) return false;
        if (rule.subgroupRange > 0.0f)
            for (size_t i=0;i<members.size();++i)for (size_t j=i+1;j<members.size();++j)
                if (leader->GetGroup()->GetMemberGroup(members[i]->GetObjectGuid())
                    == leader->GetGroup()->GetMemberGroup(members[j]->GetObjectGuid()))
                {
                    Slot const a=position(members[i]),b=position(members[j]);
                    float const dx=a.x-b.x,dy=a.y-b.y,dz=a.z-b.z;
                    if (dx*dx+dy*dy+dz*dz > rule.subgroupRange*rule.subgroupRange) return false;
                }
        plan.tacticalSpread = true;
        return true;
    }

    inline bool Compute(Player* leader, Unit* encounterBoss)
    {        if (!leader || !leader->IsInWorld())
            return false;
        Group* group = leader->GetGroup();
        Map* map = leader->GetMap();
        if (!group || !map)
            return false;

        encounterstrategy::Rule rule;
        uint64 generation = 0;
        if (Unit* enemy = TrackedConeEnemy(leader, &rule, &generation))
            return ComputeTrackedCone(leader, enemy, rule, generation);

        std::map<uint8, std::set<uint32>> const& modeEntries = ModeEntries();
        EnsureRegisteredBosses();

        // 1) 危险怪：队里任何人正在被它打，且 entry 命中某模式（按优先级 los > frontal > knockback > stack > spread）
        Unit* danger = encounterBoss;
        uint8 mode = danger ? MODE_ROLE_BANDS : MODE_NONE;
        for (GroupReference* ref = group->GetFirstMember(); ref && !danger; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || !member->IsInWorld() || !member->IsAlive() || !member->IsInMap(leader))
                continue;
            for (Unit* attacker : member->getAttackers())
            {
                if (!attacker || !attacker->IsAlive() || attacker->GetTypeId() != TYPEID_UNIT)
                    continue;
                if (attacker->GetEntry() == 16457 || attacker->GetEntry() == 15691)
                {
                    danger = attacker;
                    mode = MODE_SPREAD;
                    break;
                }
                // Epoch Hunter uses EventAI rather than a boss_ ScriptName.
                // Sand Breath (31914) is a frontal cone in both difficulties;
                // treat its facing requirement as explicit encounter geometry.
                if (attacker->GetEntry() == 18096 || attacker->GetEntry() == 20531)
                {
                    danger = attacker;
                    mode = MODE_FRONTAL;
                    break;
                }
                // [决策参数化 2026-10-18] 模式选择也走权重表（position.mode.*）
                static uint8 const candidates[] = { MODE_LOS_ALL, MODE_LOS_PULL, MODE_LOS_BACKLINE, MODE_LOS_BREAK,
                                                    MODE_FRONTAL, MODE_KNOCKBACK, MODE_STACK, MODE_SPREAD, MODE_WALL, MODE_TANK_WALL,
                                                    MODE_ROLE_BANDS };
                float bestModeScore = -1e18f;
                for (uint8 want : candidates)
                {
                    auto it = modeEntries.find(want);
                    if (it == modeEntries.end() || !it->second.count(attacker->GetEntry()))
                        continue;
                    if ((want == MODE_LOS_ALL || want == MODE_LOS_BACKLINE || want == MODE_LOS_BREAK)
                        && !EngagedByParty(leader, attacker)) continue;
                    // Combat cover owns movement only during a configured live cast.
                    if ((want == MODE_LOS_ALL || want == MODE_LOS_BACKLINE || want == MODE_LOS_BREAK)
                        && !IsCastingBreakSpell(attacker))
                        continue;

                    float score = dw::Get(std::string("position.mode.") + ModeName(want));
                    if (score > bestModeScore)
                    {
                        bestModeScore = score;
                        danger = attacker;
                        mode = want;
                    }
                }
                if (!danger && IsBossLike(attacker))    // 未登记阵型的 BOSS ⇒ 默认阵型
                {
                    danger = attacker;
                    mode = MODE_ROLE_BANDS;
                }
                if (danger)
                    break;
            }
        }

        uint32 groupId = group->GetId();
        if (!danger || ai::gruul::OwnsFormation(leader, danger))
        {
            std::scoped_lock lock(PlanMutex());
            Plans().erase(groupId);
            return false;
        }

        const float facing = danger->GetOrientation();
        const float fx = cosf(facing), fy = sinf(facing);   // BOSS 正面方向

        std::list<Unit*> hostiles = ScanHostiles(leader, 40.0f);

        // 硬约束⑤的数据：这只怪禁站哪些扇区（攻略里"正面锥形 / 甩尾"等）
        const uint8 avoidMask = AvoidMaskFor(danger->GetEntry());
        encountertactics::Rule const tactics = encountertactics::For(map->GetId(), danger->GetEntry());
        bool const botSlotsOnly = mode == MODE_ROLE_BANDS || mode == MODE_SPREAD || tactics.separation > 0.0f;

        // 2) 成员 / 坦克
        Player* tank = nullptr;
        std::vector<Player*> members;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || !member->IsInWorld() || !member->IsAlive() || !member->IsInMap(leader))
                continue;
            if (!botSlotsOnly || IsBotSlotMember(member))
                members.push_back(member);
            // Keep the tank anchor while picking up adds or temporarily losing aggro.
            if (PlayerbotAI::IsTank(member) && (!tank || danger->GetVictim() == member))
                tank = member;
        }
        if (members.empty() || (!botSlotsOnly && members.size() < 2))
            return false;
        if(Player* assigned=ai::encountergroup::PlannedOwner(leader,danger->GetEntry()))tank=assigned;

        ai::spread::Point center{danger->GetPositionX(), danger->GetPositionY(), danger->GetPositionZ()};
        auto const formation = mode == MODE_ROLE_BANDS ? encountertactics::FormationFor(leader, danger)
            : encountertactics::FormationGeometry{};
        Player* const projectedTank = !formation.rangedAnchors.empty()
            ? ai::encountergroup::Owner(leader, danger) : nullptr;
        if (projectedTank)
        {
            tank = projectedTank;
            center = formation.bossDestination;
        }
        float const bx = center.x, by = center.y, bz = center.z;
        auto rangeDistanceSq = [&](Unit* anchor, float x, float y, float z)
        {
            if (!projectedTank) return anchor->GetDistance(x, y, z, DIST_CALC_NONE);
            float const dx = x - bx, dy = y - by, dz = z - bz;
            return dx * dx + dy * dy + dz * dz;
        };
        auto hasRangeLos = [&](Unit* anchor, float x, float y, float z)
        {
            return projectedTank ? map->IsInLineOfSight(x, y, z + 1.5f, bx, by, bz + 1.5f, false)
                : SlotHasLosTo(anchor, map, x, y, z);
        };

        Plan plan;
        plan.groupId = groupId;
        plan.mapId = map->GetId();
        plan.instanceId = map->GetInstanceId();
        plan.bossEntry = danger->GetEntry();
        plan.mode = mode;
        plan.computedAt = WorldTimer::getMSTime();

        // [调整朝向 2026-10-18 站长口径] 坦克站到"队伍质心的反方向"一侧：
        //   BOSS 面对坦克 ⇒ 自然转身、把正面/吐息背对队伍（近战可安全打背）。
        float gx = 0.0f, gy = 0.0f;
        int gn = 0;
        for (Player* member : members)
        {
            if (!member || member == tank) continue;
            gx += member->GetPositionX(); gy += member->GetPositionY(); ++gn;
        }
        if (gn) { gx /= float(gn); gy /= float(gn); }

        // 基准方向 = 背对队伍（away_group 的默认行为）
        float baseX = bx - gx, baseY = by - gy;
        float baseLen = sqrtf(baseX * baseX + baseY * baseY);
        if (baseLen < 1.0f) { baseX = fx; baseY = fy; baseLen = 1.0f; }
        baseX /= baseLen; baseY /= baseLen;

        // [朝向 2026-10-18] 按数据规则算"BOSS 应面向的方向"（away_group/fixed/open/wall）
        float awayX = baseX, awayY = baseY;
        uint8 facingMode = FACING_AWAY_GROUP;
        ComputeFaceDir(map, danger, baseX, baseY, awayX, awayY, facingMode);

        const float behindX = bx - awayX * 8.0f;
        const float behindY = by - awayY * 8.0f;
        int nonTank = 0;
        for (Player* member : members)
            if (member != tank)
                ++nonTank;

        // 卡视野：采样掩体点（对危险怪不可见 + 不引怪）
        float coverX = 0, coverY = 0, coverZ = 0;
        bool hasCover = false;
        bool const losMode = (mode == MODE_LOS_ALL || mode == MODE_LOS_PULL ||
                              mode == MODE_LOS_BACKLINE || mode == MODE_LOS_BREAK);
        if (losMode)
        {
            float bestScore = -1e18f;
            for (int ring = 0; ring < 2 && !hasCover; ++ring)
            {
                float radius = (ring == 0) ? 8.0f : 14.0f;
                for (int i = 0; i < 8; ++i)
                {
                    float angle = float(i) * 3.14159265f / 4.0f;
                    float x = leader->GetPositionX() + radius * cosf(angle);
                    float y = leader->GetPositionY() + radius * sinf(angle);
                    if (map->IsInLineOfSight(x, y, leader->GetPositionZ(), bx, by, bz, false))
                        continue;
                    if (!SafeFromIdleHostiles(leader, x, y, hostiles))
                        continue;
                    float d = Dist2d(x, y, leader->GetPositionX(), leader->GetPositionY());
                    float score = dw::Get("position.cover_distance") * d;
                    if (!hasCover || score > bestScore)
                    {
                        bestScore = score;
                        coverX = x; coverY = y; coverZ = leader->GetPositionZ();
                        hasCover = true;
                    }
                }
            }
        }

        // 贴墙防击飞：先找好背墙点（找不到就退回普通站位）
        float wallX = 0, wallY = 0, wallZ = 0;
        bool hasWallPoint = false;
        if (mode == MODE_WALL)
            hasWallPoint = FindWallPoint(map, danger, 26.0f, wallX, wallY, wallZ);

        Player* sandbagMember = nullptr;
        float sandbagDistance = -1.0f;
        if (mode == MODE_KNOCKBACK)
        {
            for (Player* member : members)
            {
                if (member == tank || RoleOf(member, danger) != ROLE_RANGED)
                    continue;
                float const distance = Dist2d(member->GetPositionX(), member->GetPositionY(), bx, by);
                if (distance > sandbagDistance)
                {
                    sandbagMember = member;
                    sandbagDistance = distance;
                }
            }
        }
        int spreadIndex = 0;
        for (Player* member : members)
        {
            Slot slot;
            slot.guid = member->GetGUIDLow();
            uint8 role = (member == tank) ? ROLE_TANK : RoleOf(member, danger);
            slot.role = role;

            if (mode == MODE_TANK_WALL)
            {
                if (member != tank) continue;
                float x = 0.0f, y = 0.0f, z = 0.0f;
                if (!FindTankWallPoint(member, danger, x, y, z)) continue;
                slot.x = x; slot.y = y; slot.z = z;
                plan.slots.push_back(slot);
                continue;
            }

            // Ordinary formation must not pull an add tank off its combat target.
            // Explicit LOS/stack/wall encounter mechanics retain their own handling.
            if (role == ROLE_TANK && (mode == MODE_ROLE_BANDS || mode == MODE_FRONTAL)
                && (member != tank || (member->GetVictim() && member->GetVictim() != danger)))
                continue;

            float x = member->GetPositionX(), y = member->GetPositionY(), z = member->GetPositionZ();

            if (member == projectedTank)
            {
                auto const& destination = formation.tankDestination;
                x = destination.x; y = destination.y; z = destination.z;
            }
            else if (member == tank && mode != MODE_LOS_PULL)
            {
                // [2026-11-16] 坦克被点名（引导技能以它为目标，例如夸格米拉酸液喷射 38153）时不重排：
                //   坦克一挪，怪跟着转，引导的正面锥就扫到远程；点名结束以后恢复原来的"能不能近战 +
                //   是否站在远离队伍一侧"的回位判定。判据只看当前引导的目标 GUID，不引入新的距离阈值。
                Spell* channel = danger->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
                bool const tankPinned = channel
                    && channel->m_targets.getUnitTargetGuid() == member->GetObjectGuid();
                if (!tankPinned)
                {
                    float const tankDX = member->GetPositionX() - bx;
                    float const tankDY = member->GetPositionY() - by;
                    float const tankDistance = sqrtf(tankDX * tankDX + tankDY * tankDY);
                    bool const facingSafe = tankDistance > 0.1f
                        && (tankDX * awayX + tankDY * awayY) / tankDistance >= 0.5f;
                    if (!member->CanReachWithMeleeAttack(danger) || !facingSafe)
                    {
                        x = bx + awayX * 3.2f;
                        y = by + awayY * 3.2f;
                        z = bz;
                    }
                }
            }
            else if (losMode && hasCover)
            {
                bool goCover = true;
                if (mode == MODE_LOS_PULL)
                    goCover = (member == tank);
                else if (mode == MODE_LOS_BACKLINE)
                    goCover = (role == ROLE_RANGED || role == ROLE_HEALER);

                if (!goCover)
                {
                    float band = RoleBand(role);
                    x = bx - fx * band;
                    y = by - fy * band;
                    z = bz;
                }
                else
                {
                    float a = float(spreadIndex++) * 2.0f;
                    x = coverX + 1.5f * cosf(a);
                    y = coverY + 1.5f * sinf(a);
                    z = coverZ;
                }
            }
            else if (mode == MODE_FRONTAL)
            {
                // 非坦克：绕到背后（与正面夹角 ≥ 120°）
                float band = RoleBand(role);
                float lateral = float(spreadIndex++ - (nonTank - 1) / 2.0f) * 2.5f;
                x = bx - fx * band - fy * lateral;
                y = by - fy * band + fx * lateral;
                z = bz;
            }
            else if (mode == MODE_KNOCKBACK)
            {
                bool sandbag = (member == sandbagMember);
                float band = sandbag ? std::min(32.0f, RoleBand(role)) : RoleBand(role);
                float lateral = sandbag ? 0.0f : float(spreadIndex) * 3.0f;
                x = bx - fx * band - fy * lateral;
                y = by - fy * band + fx * lateral;
                z = bz;
                if (sandbag)
                    slot.role = ROLE_SANDBAG;
                ++spreadIndex;
            }
            else if (mode == MODE_STACK)
            {
                float a = float(spreadIndex++) * 2.0f;
                x = behindX + 1.5f * cosf(a);
                y = behindY + 1.5f * sinf(a);
                z = bz;
            }
            else if (mode == MODE_WALL)
            {
                if (hasWallPoint)
                {
                    float a = float(spreadIndex++) * 1.0f;
                    x = wallX + 1.0f * cosf(a);
                    y = wallY + 1.0f * sinf(a);
                    z = wallZ;
                }
            }
            else if (mode == MODE_SPREAD)
            {
                // 按角度均分：从背后开始，每 360/nonTank 度一个方位
                float step = 6.2831853f / float(nonTank > 0 ? nonTank : 1);
                float a = 3.14159265f + step * float(spreadIndex++);
                float band = RoleBand(role);
                x = bx + band * cosf(a);
                y = by + band * sinf(a);
                z = bz;
            }
            else if (mode == MODE_ROLE_BANDS)
            {
                // 默认阵型：非坦克在 BOSS 背后按角色分带（近战 4.5 / 中距离 27 / 远程+治疗 38），横向错开
                float band = RoleBand(role);
                float lateral = float(spreadIndex++ - (nonTank - 1) / 2.0f) * 2.2f;
                x = bx - fx * band - fy * lateral;
                y = by - fy * band + fx * lateral;
                z = bz;
            }
            else
            {
                float band = RoleBand(role);
                x = bx - fx * band;
                y = by - fy * band;
                z = bz;
            }

            bool const ordinaryPosition = mode == MODE_ROLE_BANDS || mode == MODE_FRONTAL;
            bool const rangedDps = role == ROLE_MID || role == ROLE_RANGED;
            bool const useSpellReach = ordinaryPosition && rangedDps;
            bool const checkWorkingRange = useSpellReach
                || ((mode == MODE_SPREAD || mode == MODE_KNOCKBACK || ordinaryPosition)
                    && (role == ROLE_HEALER || member->getClass() == CLASS_WARLOCK));
            Unit* const rangeAnchor = role == ROLE_HEALER ? static_cast<Unit*>(tank)
                : (projectedTank ? danger : CombatRangeTarget(member, danger, useSpellReach));
            bool const useStableRangedSlot = rangedDps && projectedTank;
            float const clearance = useStableRangedSlot ? encountertactics::FormationMeleeClearance(member, danger) : 0.0f;
            float const workingRange = checkWorkingRange && rangeAnchor
                ? UsableCombatCenterRange(member, rangeAnchor, role) : 0.0f;
            float const shotMinimum = rangedDps && member->getClass() == CLASS_HUNTER
                ? HunterMinimumShotCenterRange(member, rangeAnchor) : 0.0f;
            auto withinWorkingRange = [&](float px, float py, float pz) -> bool
            {
                if (useStableRangedSlot
                    && !formation.AllowsRangedPosition(map, px, py, pz, clearance, shotMinimum, workingRange)) return false;
                if (!checkWorkingRange || !rangeAnchor) return true;
                float const distanceSq = rangeDistanceSq(rangeAnchor, px, py, pz);
                return distanceSq <= workingRange * workingRange && distanceSq >= shotMinimum * shotMinimum
                    && (mode != MODE_KNOCKBACK || Dist2d(px, py, bx, by) >= RoleMinDistance(role, danger->GetEntry()))
                    && hasRangeLos(rangeAnchor, px, py, pz);
            };

            // Ordinary combat positioning minimizes displacement. A safe usable
            // position is already a solution; fixed offsets are only a fallback.
            if (member != projectedTank && (ordinaryPosition || checkWorkingRange))
            {
                float const currentX = member->GetPositionX();
                float const currentY = member->GetPositionY();
                float const currentZ = member->GetPositionZ();
                float const usableRange = UsableCombatCenterRange(member, danger, role);
                float const minimum = useSpellReach ? RoleMinDistance(role, danger->GetEntry()) : 0.0f;
                auto usable = [&](float px, float py, float& pz) -> bool
                {
                    float const distance = Dist2d(px, py, bx, by);
                    if ((!checkWorkingRange && distance > usableRange) || distance < minimum)
                        return false;
                    if (member == tank)
                    {
                        // Turn the boss only when its mechanics constrain facing.
                        if ((mode == MODE_FRONTAL || avoidMask || facingMode != FACING_AWAY_GROUP)
                            && (distance <= 0.1f
                                || ((px - bx) * awayX + (py - by) * awayY) / distance < 0.5f))
                            return false;
                    }
                    else
                    {
                        float sx = px, sy = py;
                        EnforceSectors(bx, by, facing, avoidMask, sx, sy);
                        if (Dist2d(px, py, sx, sy) > 0.05f) return false;
                        if (mode == MODE_FRONTAL)
                        {
                            if (danger->GetEntry() == 18096 || danger->GetEntry() == 20531)
                            {
                                if (EpochBreathUnsafe(danger, px, py)) return false;
                            }
                            else if ((px - bx) * fx + (py - by) * fy > -0.5f * distance)
                                return false;
                        }
                    }
                    return SafeFromIdleHostiles(leader, px, py, hostiles)
                        && SafeFromHazards(member, px, py)
                        && TerrainOK(map, currentZ, px, py, pz)
                        && withinWorkingRange(px, py, pz)
                        && (role == ROLE_HEALER || checkWorkingRange || hasRangeLos(danger, px, py, pz))
                        && PathLooksWalkable(map, currentX, currentY, currentZ, px, py, pz);
                };
                float candidateZ = currentZ;
                if (usable(currentX, currentY, candidateZ))
                {
                    x = currentX; y = currentY; z = candidateZ;
                }
                else
                {
                    bool found = false;
                    // Concentric samples make movement distance the primary cost.
                    // Check every direction at a radius before considering a farther one.
                    for (float radius = 0.75f; radius <= 15.0f && !found; radius += 0.75f)
                        for (int direction = 0; direction < 24; ++direction)
                        {
                            float const angle = float(direction) * 6.2831853f / 24.0f;
                            float const px = currentX + radius * cosf(angle);
                            float const py = currentY + radius * sinf(angle);
                            float pz = currentZ;
                            if (!usable(px, py, pz)) continue;
                            x = px; y = py; z = pz;
                            found = true;
                            break;
                        }
                    // Do not issue a distant default formation point when no nearby
                    // feasible point exists. Normal chase/range and emergency escape
                    // actions retain ownership instead.
                    if (!found) continue;
                }
            }
            else if (member != tank && (mode == MODE_SPREAD || mode == MODE_KNOCKBACK))
            {
                float const currentX = member->GetPositionX();
                float const currentY = member->GetPositionY();
                float const currentDistance = Dist2d(currentX, currentY, bx, by);
                bool const inBand = role == ROLE_MELEE
                    ? member->CanReachWithMeleeAttack(danger)
                    : currentDistance >= RoleMinDistance(role, danger->GetEntry())
                        && currentDistance <= RoleBand(role);
                if (inBand && member->IsWithinLOSInMap(danger, true))
                {
                    x = currentX;
                    y = currentY;
                    z = member->GetPositionZ();
                }
            }

            // 硬约束⑤：非坦克不许站禁站扇区（正前/正后/侧面，60° 一档）；坦克在正面拉住 BOSS，豁免
            if (member != tank)
                EnforceSectors(bx, by, facing, avoidMask, x, y);

            // [跑位 2026-10-19] 通用分带阵型才夹距离带（stack/knockback 等特殊队形保持原样）
            // [2026-11-16] 正面/分带阵型**也夹**：以前只有 spread 夹距离带，任何路径算出来的近点
            //   （坦克重排、绕后扇区、阵型锚点）都会原样下发 ⇒ 远程被摆到 boss 脚下。
            //   通用远程站位已经过主技能射程校验，距离带只限制它的最小站位距离。
            if (member != projectedTank && (mode == MODE_SPREAD || mode == MODE_FRONTAL || mode == MODE_ROLE_BANDS))
                FitRoleBand(role, danger->GetEntry(), bx, by, x, y, !useSpellReach);

            if (mode != MODE_ROLE_BANDS && mode != MODE_FRONTAL)
                ClampToLeash(bx, by, x, y);

            if (!AdjustForIdleHostiles(leader, hostiles, x, y))             // 硬约束④（不引到未参战怪）
                continue;                                                   // 找不到安全点 ⇒ 这格不下发
            if (!AdjustForHazards(member, x, y))                            // 硬约束：不站在地面 AOE 里
                continue;

            if (mode == MODE_SPREAD)             // 安全点挪动后仍保持距离带
                FitRoleBand(role, danger->GetEntry(), bx, by, x, y);
            if (!SafeFromIdleHostiles(leader, x, y, hostiles) || !SafeFromHazards(member, x, y))
                continue;                                                   // 夹带后不满足安全 ⇒ 这格不下发

            // 硬约束③：场地几何 —— 同层 + 不在实体里 + 直线可走（全用服务端 terrain/vmap 数据）
            float groundZ = z;
            if (!TerrainOK(map, bz, x, y, groundZ))
                continue;
            z = groundZ;
            if (!PathLooksWalkable(map, member->GetPositionX(), member->GetPositionY(),
                                   member->GetPositionZ(), x, y, z))
                continue;

            // [LOS 2026-10-19] 远程/治疗/中距离：槽位必须能看见 BOSS（LOS 专属模式除外）
            if (!projectedTank && !losMode && (role == ROLE_RANGED || role == ROLE_MID))
            {
                if (!AdjustForLos(member, map, rangeAnchor, x, y, z))
                {
                    sLog.outDebug("[POSITION] %s 的 %u 号槽位无视线，跳过（避免卡视角）",
                        member->GetName(), uint32(role));
                    continue;
                }
            }

            float sectorX = x, sectorY = y;
            if (member != tank)
                EnforceSectors(bx, by, facing, avoidMask, sectorX, sectorY);
            if (!withinWorkingRange(x, y, z) || Dist2d(x, y, sectorX, sectorY) > 0.05f
                || (member != tank && EpochBreathUnsafe(danger, x, y))
                || !SafeFromIdleHostiles(leader, x, y, hostiles)
                || !SafeFromHazards(member, x, y))
                continue;

            slot.x = x;
            slot.y = y;
            slot.z = z;
            plan.slots.push_back(slot);
        }

        if (mode == MODE_SPREAD && danger->GetEntry() != 16457 && danger->GetEntry() != 15691)
        {
            ai::spread::Point const center{bx,by,bz};
            ai::spread::LatticeConfig lattice;
            lattice.radiusMax = LEASH_DIST;
            lattice.spacing = 5.1f;
            auto const grid = ai::spread::LatticePhase(center,lattice,facing);
            std::vector<Slot> assigned;
            for (Slot const& slot : plan.slots)
                if (slot.role == ROLE_TANK || slot.role == ROLE_MELEE) assigned.push_back(slot);
            for (Slot slot : plan.slots)
            {
                if (slot.role == ROLE_TANK || slot.role == ROLE_MELEE) continue;
                auto const member = std::find_if(members.begin(),members.end(),[&](Player* p){return p->GetGUIDLow()==slot.guid;});
                if (member == members.end()) continue;
                Unit* target = slot.role == ROLE_HEALER ? static_cast<Unit*>(tank) : CombatRangeTarget(*member,danger);
                if (!target) continue;
                float const range = UsableCombatCenterRange(*member,target,slot.role);
                float const minimum = (*member)->getClass() == CLASS_HUNTER ? HunterMinimumShotCenterRange(*member, target) : 0.0f;
                auto const current = (*member)->GetPosition();
                auto nearest = grid;
                std::stable_sort(nearest.begin(),nearest.end(),[&](auto const& a,auto const& b)
                {return Dist2d(slot.x,slot.y,a.x,a.y)<Dist2d(slot.x,slot.y,b.x,b.y);});
                for (auto point : nearest)
                {
                    float const radius=Dist2d(bx,by,point.x,point.y);
                    if (radius<RoleMinDistance(slot.role,danger->GetEntry()) || radius>RoleBand(slot.role)) continue;
                    float x=point.x,y=point.y;
                    EnforceSectors(bx,by,facing,avoidMask,x,y);
                    if (Dist2d(point.x,point.y,x,y)>0.05f
                        || std::any_of(assigned.begin(),assigned.end(),[&](Slot const& used)
                            {return Dist2d(x,y,used.x,used.y)<5.0f;})) continue;
                    if (!TerrainOK(map,bz,x,y,point.z)) continue;
                    float const distanceSq=target->GetDistance(x,y,point.z,DIST_CALC_NONE);
                    if (distanceSq>range*range || distanceSq<minimum*minimum || !SlotHasLosTo(target,map,x,y,point.z)
                        || !SafeFromIdleHostiles(leader,x,y,hostiles) || !SafeFromHazards(*member,x,y)
                        || !PathLooksWalkable(map,current.x,current.y,current.z,x,y,point.z)
                        || !PathSafeFromHazards(*member,current.x,current.y,current.z,x,y,point.z)) continue;
                    slot.x=x; slot.y=y; slot.z=point.z;
                    assigned.push_back(slot);
                    break;
                }
            }
            plan.slots.swap(assigned);
        }

        std::vector<Slot> const beforeSpacing = plan.slots;
        for (size_t i = 0; i < plan.slots.size(); ++i)
        {
            Slot& s = plan.slots[i];
            if (s.role != ROLE_RANGED && s.role != ROLE_HEALER)
                continue;
            float gz = s.z;
            Player* member = nullptr;
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                if (Player* candidate = ref->getSource())
                    if (candidate->GetGUIDLow() == s.guid) { member = candidate; break; }
            float sectorX = s.x, sectorY = s.y;
            EnforceSectors(bx, by, facing, avoidMask, sectorX, sectorY);
            bool const ordinaryPosition = mode == MODE_ROLE_BANDS || mode == MODE_FRONTAL;
            Unit* anchor = nullptr;
            if (member)
                anchor = s.role == ROLE_HEALER ? static_cast<Unit*>(tank)
                    : (projectedTank ? danger : CombatRangeTarget(member, danger, ordinaryPosition));
            bool workingRangeOK = true;
            if (anchor && !losMode
                && (ordinaryPosition || mode == MODE_SPREAD || mode == MODE_KNOCKBACK))
            {
                if (!TerrainOK(map, bz, s.x, s.y, gz)) { plan.slots[i] = beforeSpacing[i]; continue; }
                float const range = UsableCombatCenterRange(member, anchor, s.role);
                float const minimum = member->getClass() == CLASS_HUNTER ? HunterMinimumShotCenterRange(member, anchor) : 0.0f;
                float const distanceSq = rangeDistanceSq(anchor, s.x, s.y, gz);
                bool const useStableRangedSlot = s.role == ROLE_RANGED && projectedTank;
                float const clearance = useStableRangedSlot ? encountertactics::FormationMeleeClearance(member, danger) : 0.0f;
                workingRangeOK = distanceSq <= range * range && distanceSq >= minimum * minimum
                    && (!useStableRangedSlot
                        || formation.AllowsRangedPosition(map, s.x, s.y, gz, clearance, minimum, range))
                    && (mode != MODE_KNOCKBACK || Dist2d(s.x, s.y, bx, by) >= RoleMinDistance(s.role, danger->GetEntry()))
                    && hasRangeLos(anchor, s.x, s.y, gz);
            }
            if (member && workingRangeOK && TerrainOK(map, bz, s.x, s.y, gz)
                && Dist2d(s.x, s.y, sectorX, sectorY) <= 0.05f
                && SafeFromIdleHostiles(leader, s.x, s.y, hostiles)
                && SafeFromHazards(member, s.x, s.y)
                && (losMode || s.role == ROLE_HEALER || hasRangeLos(anchor, s.x, s.y, gz))
                && PathLooksWalkable(map, member->GetPositionX(), member->GetPositionY(), member->GetPositionZ(), s.x, s.y, gz)
                && PathSafeFromHazards(member, member->GetPositionX(), member->GetPositionY(), member->GetPositionZ(), s.x, s.y, gz))
                s.z = gz;
            else
                plan.slots[i] = beforeSpacing[i];        // 推坏了就恢复原槽位
        }

        if (danger->GetEntry() == 16457 || danger->GetEntry() == 15691)
        {
            // Plan support positions first; every later member must be reachable
            // by a healer and a magic dispeller at their planned positions.
            std::stable_sort(members.begin(), members.end(), [](Player* a, Player* b)
            { return PlayerbotAI::IsHeal(a) && !PlayerbotAI::IsHeal(b); });
            std::vector<Slot> dispersed;
            ai::spread::Point const center{bx,by,bz};
            ai::spread::LatticeConfig lattice;
            lattice.radiusMax = LEASH_DIST;
            lattice.spacing = 6.55f;
            auto const grid = ai::spread::LatticePhase(center,lattice,facing);

            auto supportRange = [](Player* support, bool dispel) -> float
            {
                if (!support || !support->GetPlayerbotAI()) return 0.0f;
                char const* spell = nullptr;
                switch (support->getClass())
                {
                    case CLASS_PRIEST: spell = dispel ? "dispel magic" : "flash heal"; break;
                    case CLASS_PALADIN: spell = dispel ? "cleanse" : "flash of light"; break;
                    case CLASS_SHAMAN: if (!dispel) spell = "healing wave"; break;
                    case CLASS_DRUID: if (!dispel) spell = "healing touch"; break;
                }
                float maximum = 0.0f;
                return spell && support->GetPlayerbotAI()->GetSpellRange(spell, &maximum)
                    ? std::max(0.0f, maximum - 1.0f) : 0.0f;
            };
            for (Player* member : members)
            {
                uint8 const role = member == tank ? ROLE_TANK : RoleOf(member, danger);
                float const maxRange = UsableCombatCenterRange(member, danger, role);
                float const shotMinimum = member->getClass() == CLASS_HUNTER ? HunterMinimumShotCenterRange(member, danger) : 0.0f;
                auto healerWorking = [&](float px, float py, float pz, std::vector<Slot> const& slots) -> bool
                {
                    if (role != ROLE_HEALER || !tank) return true;
                    float tx = tank->GetPositionX(), ty = tank->GetPositionY(), tz = tank->GetPositionZ();
                    for (Slot const& slot : slots)
                        if (slot.guid == tank->GetGUIDLow()) { tx = slot.x; ty = slot.y; tz = slot.z; break; }
                    float const range = UsableCombatRange(member, tank, ROLE_HEALER);
                    float const dx = px-tx, dy = py-ty, dz = pz-tz;
                    return dx*dx + dy*dy + dz*dz <= range*range
                        && map->IsInLineOfSight(px, py, pz+1.5f, tx, ty, tz+1.5f, false);
                };
                auto valid = [&](float px, float py, float& pz) -> bool
                {
                    float const distance = Dist2d(px, py, bx, by);
                    bool const warlock = member->getClass() == CLASS_WARLOCK;
                    if ((role != ROLE_HEALER && !warlock && distance > maxRange)
                        || !TerrainOK(map, member->GetPositionZ(), px, py, pz)
                        || (shotMinimum > 0.0f && danger->GetDistance(px, py, pz, DIST_CALC_NONE) < shotMinimum * shotMinimum)
                        || !healerWorking(px, py, pz, plan.slots)
                        || (role != ROLE_HEALER && !SlotHasLosTo(CombatRangeTarget(member, danger), map, px, py, pz))
                        || !SafeFromIdleHostiles(leader, px, py, hostiles)
                        || !SafeFromHazards(member, px, py)
                        || !PathLooksWalkable(map, member->GetPositionX(), member->GetPositionY(), member->GetPositionZ(), px, py, pz)
                        || !PathSafeFromHazards(member, member->GetPositionX(), member->GetPositionY(), member->GetPositionZ(), px, py, pz)) return false;
                    if (warlock)
                    {
                        Unit* target = CombatRangeTarget(member, danger);
                        float const range = UsableCombatCenterRange(member, target, role);
                        float const dx = px-target->GetPositionX(), dy = py-target->GetPositionY(), dz = pz-target->GetPositionZ();
                        if (dx*dx + dy*dy + dz*dz > range*range) return false;
                    }
                    for (Slot const& other : dispersed)
                        if (Dist2d(px, py, other.x, other.y) < 6.5f) return false;
                    bool healed = false, dispelled = danger->GetEntry() != 15691;
                    for (Player* support : members)
                    {
                        float sx = support->GetPositionX(), sy = support->GetPositionY(), sz = support->GetPositionZ();
                        for (Slot const& slot : dispersed)
                            if (slot.guid == support->GetGUIDLow()) { sx = slot.x; sy = slot.y; sz = slot.z; break; }
                        if (support == member) { sx = px; sy = py; sz = pz; }
                        if (!map->IsInLineOfSight(sx, sy, sz + 1.0f, px, py, pz + 1.0f, false)) continue;
                        float const d = sqrtf((sx-px)*(sx-px)+(sy-py)*(sy-py)+(sz-pz)*(sz-pz));
                        if (PlayerbotAI::IsHeal(support) && d <= supportRange(support, false)) healed = true;
                        if (d <= supportRange(support, true) && supportRange(support, true) > 0.0f) dispelled = true;
                    }
                    return healed && dispelled;
                };
                float x = member->GetPositionX(), y = member->GetPositionY(), z = member->GetPositionZ();
                bool found = valid(x, y, z);
                auto nearest = grid;
                float const fromX=x, fromY=y;
                std::stable_sort(nearest.begin(),nearest.end(),[&](auto const& a,auto const& b)
                { return Dist2d(fromX,fromY,a.x,a.y)<Dist2d(fromX,fromY,b.x,b.y); });
                for (auto const& point : nearest)
                {
                    if (found) break;
                    x=point.x; y=point.y; z=point.z;
                    found=valid(x,y,z);
                }
                if (!found) { dispersed.clear(); break; }
                Slot slot; slot.guid = member->GetGUIDLow(); slot.role = role; slot.x = x; slot.y = y; slot.z = z;
                dispersed.push_back(slot);
            }
            // Recheck earlier members against the FINAL support positions.
            for (Slot const& patient : dispersed)
            {
                bool healed = false, dispelled = danger->GetEntry() != 16457;
                if (patient.role == ROLE_HEALER && tank)
                {
                    Player* healer = nullptr;
                    Slot const* tankSlot = nullptr;
                    for (Player* candidate : members)
                        if (candidate->GetGUIDLow() == patient.guid) healer = candidate;
                    for (Slot const& slot : dispersed)
                        if (slot.guid == tank->GetGUIDLow()) tankSlot = &slot;
                    if (!healer || !tankSlot) { dispersed.clear(); break; }
                    float const range = UsableCombatRange(healer, tank, ROLE_HEALER);
                    float const dx = patient.x-tankSlot->x, dy = patient.y-tankSlot->y, dz = patient.z-tankSlot->z;
                    if (dx*dx + dy*dy + dz*dz > range*range
                        || !map->IsInLineOfSight(patient.x, patient.y, patient.z+1.5f,
                            tankSlot->x, tankSlot->y, tankSlot->z+1.5f, false)) { dispersed.clear(); break; }
                }
                for (Slot const& supportSlot : dispersed)
                {
                    Player* support = nullptr;
                    for (Player* candidate : members)
                        if (candidate->GetGUIDLow() == supportSlot.guid) { support = candidate; break; }
                    if (!support || !map->IsInLineOfSight(supportSlot.x, supportSlot.y, supportSlot.z + 1.0f,
                        patient.x, patient.y, patient.z + 1.0f, false)) continue;
                    float const dx = supportSlot.x - patient.x, dy = supportSlot.y - patient.y, dz = supportSlot.z - patient.z;
                    float const distance = sqrtf(dx*dx + dy*dy + dz*dz);
                    if (PlayerbotAI::IsHeal(support) && distance <= supportRange(support, false)) healed = true;
                    float const dispelRange = supportRange(support, true);
                    if (dispelRange > 0.0f && distance <= dispelRange) dispelled = true;
                }
                if (!healed || !dispelled) { dispersed.clear(); break; }
            }
            // Do not publish a partially covered or non-dispersed plan.
            if (dispersed.size() != members.size())
            {
                std::scoped_lock lock(PlanMutex());
                Plans().erase(groupId);
                return false;
            }
            plan.slots = dispersed;
        }

        if (!ApplyTacticalSpread(leader, danger, tank, members, plan, tactics, center, projectedTank ? &formation : nullptr))
        {
            std::scoped_lock lock(PlanMutex());
            Plans().erase(groupId);
            return false;
        }

        if (plan.slots.empty())
        {
            std::scoped_lock lock(PlanMutex());
            Plans().erase(groupId);
            return false;
        }

        {
            std::scoped_lock lock(PlanMutex());
            Plans()[groupId] = plan;
        }
        sLog.outString("[POSITION] group=%u plan=%s facing=%s danger=%u slots=%u",
            groupId, ModeName(mode), FacingName(facingMode), plan.bossEntry, uint32(plan.slots.size()));
        return true;
    }

    inline void ComputeIfLeader(Player* bot, Unit* encounterBoss)
    {
        if (!bot || !bot->IsInWorld())
            return;
        Group* group = bot->GetGroup();
        if (!group)
            return;
        // 已登记机制/座位的 boss 不再算通用阵型（数据行因此自动失效，不删数据）。
        if (MechanicActiveFn active = MechanicActiveProvider())
            if (active(bot))
                return;

        // 队内最小 guid 的 bot = 决策者（真人玩家不当决策者）
        uint32 leaderGuid = 0;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || !member->IsInWorld() || !member->IsAlive() || member->HasCharmer()
                || !member->IsInMap(bot) || !member->GetPlayerbotAI())
                continue;
            if (!leaderGuid || member->GetGUIDLow() < leaderGuid)
                leaderGuid = member->GetGUIDLow();
        }
        if (!leaderGuid || bot->GetGUIDLow() != leaderGuid)
            return;

        static std::mutex throttleMutex;
        static std::map<uint32, uint32> lastAt;
        const uint32 now = WorldTimer::getMSTime();
        {
            std::scoped_lock lock(throttleMutex);
            uint32& last = lastAt[group->GetId()];
            if (last && WorldTimer::getMSTimeDiff(last, now) < 500)
                return;
            last = now;
        }

        EnsureModeEntries();
        EnsureRegisteredBosses();
        Compute(bot, encounterBoss);
    }
}
