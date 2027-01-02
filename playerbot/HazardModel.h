#pragma once

// ============================================================================
// [统一危险模型 2026-11-20] 原来分散的 7 套"危险/躲避"来源合并成：
//     enum HazardKind -> struct Hazard -> BuildHazards() -> HazardBlocks()
//   - 每条来源一个转换函数（见下方"来源 -> 转换函数"注释），逐条等价于原实现；
//   - 所有消费者（SafeFromHazards / castavoid::SafeAt / AuraSeparation /
//     IdleHostiles / MeleeFront / MoveAwayFromHazard）都改调这里的判定；
//   - radius 口径：**建好时已经算进去的"有效中心半径"**（含 bot 身位、含源自身
//     combat reach；与旧 partypos::HazardAvoidanceRadius(bot, hazard.second) 的入参
//     完全一致），不含 1 码固定余量；Reach() 再按 kind 补余量。
//   - dodgeRoles = 0 表示"全部角色都要躲"（保持现状）；置位 = 只对这些角色生效。
//
// ⚠ 实现放在 strategy/values/HazardsValue.cpp（不新增 .cpp；header-only 会引出
//   PartyPositionCoordinator.h <-> CastAvoidance.h 的包含环）。本头只放声明。
// ============================================================================

#include "Common.h"
#include "Entities/ObjectGuid.h"

#include <list>
#include <vector>

class Player;
class Unit;

namespace castavoid
{
    struct Rule { uint32 spell = 0; float radius = 0; bool cover = false; };
    std::vector<Rule> ConfiguredCasts(uint32 map);
}

namespace hazard
{
    enum class HazardKind : uint8
    {
        GroundAoe = 0,   // 3. 敌方地面 AOE：DynamicObject / 召唤型地板 / 炸弹 GO
        SelfAuraAoe,     // 4. 怪身上"自光环周期触发"（Disease Cloud / Whirlwind …）
        CastAoe,         // 1. castavoid：遭遇模块的读条 AOE
        PlayerAura,      // 2. ai_playerbot_aura_hazard：点名光环（持有者远离队友）
        ScriptPoint,     // 5. 脚本预置危险物（CloseToHazardTrigger）
        IdleMobCircle,   // 7. 未参战怪的仇恨圈（ADD-AVOID）
        FrontCone,       // 6. 近战正面锥（MeleeFrontUnsafe，只对非坦克）
        EnemyBuffGround  // Enemy-beneficial ground: the holding tank must drag its mobs clear.
    };

    // dodgeRoles 位掩码：坦克 / 近战 / 远程 / 治疗。0 = 全部都要躲。
    enum DodgeBits : uint8
    {
        DODGE_TANK   = 0x01,
        DODGE_MELEE  = 0x02,
        DODGE_RANGED = 0x04,
        DODGE_HEALER = 0x08,
        DODGE_ALL    = 0x0F
    };

    enum class WarningClock : uint8 { None, ScriptForecast, AuraExpiry };

    // Explicit initial, harmless warning; never inferred from hazard kind or age.
    struct Warning
    {
        WarningClock clock = WarningClock::None;
        ObjectGuid source;       // Clock owner; empty means the hazard source.
        uint32 aura = 0;          // Warning aura on the hazard source, if required.
    };

    struct Hazard
    {
        HazardKind kind = HazardKind::GroundAoe;
        ObjectGuid source;        // 危险源（怪 / GO / 队友）；空 = 纯坐标危险
        uint32 spell = 0;         // 触发法术（SelfAuraAoe 时 = 光环 id）
        float x = 0.0f, y = 0.0f, z = 0.0f;
        float radius = 0.0f;      // 已含 bot 身位的有效中心半径（不含固定余量）
        uint32 expiresAt = 0;     // 绝对时间（秒）；0 = 不按时间失效
        uint8 dodgeRoles = 0;     // 0 = 全部角色；置位 = 只对这些角色生效
        Warning warning;
        uint32 impactAtMs = 0;   // Map clock for a visible missile. Keep its landing circle a ground obstacle.
    };

    // 余量参数唯一定义处（旧 partypos::HAZARD_MARGIN / IDLE_MOB_MARGIN 改为别名）
    constexpr float HAZARD_MARGIN = 1.0f;      // 地面/读条/自光环/脚本点的固定余量（码）
    constexpr float IDLE_MOB_MARGIN = 8.0f;    // 未参战怪仇恨圈额外余量（码）
    constexpr float MaxEscapeRange = 35.0f;

    inline uint8 KindBit(HazardKind kind) { return uint8(1u << uint8(kind)); }
    constexpr uint8 HAZARD_KIND_ALL = 0xFF;    // GroundAoe .. EnemyBuffGround

    // ---- 角色 / 半径 / 判定 ------------------------------------------------
    uint8 RoleMask(Player* bot);                                   // 只返回一个角色位
    uint8 EffectiveDodgeRoles(Player* bot, Hazard const& hazard);  // 0 means no role needs to dodge
    bool  Dodges(Player* bot, Hazard const& hazard);               // 角色与范围判定
    float Reach(Hazard const& hazard);                             // 半径 + kind 对应余量
    uint32 WarningRemaining(Player* bot, Hazard const& hazard);     // Live native initial-warning clock, milliseconds; 0 = active/unknown.
    bool  HazardBlocks(Player* bot, Hazard const& hazard, float x, float y, float z);
    bool  IsHazardSafe(Player* bot, float x, float y, float z);    // 聚合入口（全部来源）

    // ---- 每条来源的转换函数 ------------------------------------------------
    // 1. castavoid 的活读条
    bool CastHazard(Player* bot, Unit* source, uint32 spell, float radius, Hazard& out);
    // 2. 点名光环：持有者与"某个队友"之间必须拉开的距离
    bool PeerHazard(Player* bot, Player* peer, uint32 aura, float radius, float margin, Hazard& out);
    // 7. 未参战怪的仇恨圈
    bool IdleMobHazard(Player* bot, Unit* unit, Hazard& out);
    // 6. 近战正面锥（非坦克、非本人 victim、近战怪、已参战）
    bool FrontConeHazard(Player* bot, Unit* enemy, Hazard& out);

    // ---- 收集器 ------------------------------------------------------------
    // kinds = KindBit(...) 的组合；默认全部来源（会做扫描，只有聚合入口用）。
    uint32 BuildHazards(Player* bot, std::list<Hazard>& out, uint8 kinds = HAZARD_KIND_ALL);
    // 3/4/5：从 `stored hazards`（已经按 tick 注册好、带 kind 标签）转换。
    uint32 BuildStoredHazards(Player* bot, std::list<Hazard>& out);

    // ---- 逐来源判定入口（消费者改调这些，内部全部落到 HazardBlocks）--------
    // 3/4/5：旧 partypos::SafeFromHazards 的语义
    // Layout selection reads raw hazards to decide an encounter soak; ordinary
    // movement applies that decision when admitting its actual destination.
    bool SafeFromStoredHazards(Player* bot, float x, float y, bool applyEncounterPolicy = true);
    // 7：旧 partypos::SafeFromIdleHostiles
    bool SafeFromIdleHostiles(Player* bot, float x, float y, std::list<Unit*> const& idle);
    // 6：旧 partypos::MeleeFrontUnsafe
    bool MeleeFrontUnsafe(Player* bot, Unit* enemy, float x, float y);
    // 2：旧 DpsFsm::TickAuraSeparation 里的 separated()（3D 距离 + peer combat reach）
    bool AuraSeparationSafe(Player* bot, uint32 aura, float radius, float margin,
                            float x, float y, float z);
}
