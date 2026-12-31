#pragma once
#include <cstddef>
#include <optional>
#include "playerbot/SpreadGeometry.h"

// Formation and support requirements belong to an encounter policy. The solver,
// candidate admission and movement gates do not identify individual bosses.
//
// Role bits follow the spread-rule schema (partypos::Role): 0 tank, 1 melee,
// 2 mid, 3 ranged, 4 healer. A mask of 0 means "no such requirement", so the
// default LayoutPolicy leaves every existing encounter rule unchanged.
namespace ai { namespace spread {
    // Distance two boss-fight slots must keep so the boss's chain ability cannot
    // jump between them. This is a standing rule, so it lives here rather than in
    // the per-encounter rule row.
    constexpr float BossSlotSeparation = 10.0f;
    constexpr float AstralFlareJumpDistance = 10.0f; // SpellTargetMgr::GetJumpRadius(), spell 30235
    struct LayoutPolicy
    {
        unsigned innerRoleMask=0;      // roles placed on the inner ring
        unsigned innerCapacity=0;      // maximum inner roster; 0 disables the ring
        unsigned controlledRoleMask=0; // roles the shared assignment controls
        unsigned magicProviderMask=0;  // roles that must supply dispel coverage
        bool unified=false;            // one solve covers inner and outer members
        bool slotFirst=false;          // fixed formation around the boss fight point
        bool liveMelee=false;          // place the tank and melee after the boss settles
        // Standing rules live in code. The fight point comes from the database;
        // radius, slot count and the anchor bearing do not.
        unsigned outerSlots=0;         // ranged points on the ring
        unsigned maxOccupants=2;       // capacity per fixed seat
        float outerRadius=0;           // ring radius around the fight point
        float outerAnchorRad=0;        // bearing of the first point
        bool IsInner(unsigned role) const { return innerRoleMask&(1u<<role); }
        bool RequiresMagicCoverage() const { return magicProviderMask!=0; }
        bool operator==(LayoutPolicy const& p) const
        {
            return innerRoleMask==p.innerRoleMask && innerCapacity==p.innerCapacity
                && controlledRoleMask==p.controlledRoleMask && magicProviderMask==p.magicProviderMask
                && unified==p.unified && slotFirst==p.slotFirst && liveMelee==p.liveMelee
                && outerSlots==p.outerSlots && maxOccupants==p.maxOccupants
                && outerRadius==p.outerRadius && outerAnchorRad==p.outerAnchorRad;
        }
    };
    inline LayoutPolicy SplitMeleeRing(unsigned capacity, unsigned providers)
    {
        LayoutPolicy p;
        p.innerRoleMask=3u; // tank and melee
        p.innerCapacity=capacity;p.controlledRoleMask=31u;
        p.magicProviderMask=providers;p.unified=true;p.slotFirst=true;
        return p;
    }
    // Roster predicates are pure: roles only, no map, player or configuration
    // access. The split planner and its offline tests share exactly these counts,
    // so an inner overflow or a missing magic provider cannot be papered over by
    // treating the combined roster as one capacity.
    inline unsigned CountRoleMask(std::vector<unsigned> const& roles,unsigned mask)
    {
        unsigned count=0;
        for(unsigned role:roles)
            if(mask&(1u<<role))++count;
        return count;
    }
    inline unsigned CountInner(std::vector<unsigned> const& roles,LayoutPolicy const& p)
    {
        return CountRoleMask(roles,p.innerRoleMask);
    }
    inline unsigned CountOuter(std::vector<unsigned> const& roles,LayoutPolicy const& p)
    {
        return CountRoleMask(roles,~p.innerRoleMask);
    }
    inline bool InnerRosterWithin(std::vector<unsigned> const& roles,LayoutPolicy const& p)
    {
        return !p.innerRoleMask || CountInner(roles,p)<=p.innerCapacity;
    }
    inline bool MagicProvidersPresent(std::vector<unsigned> const& roles,LayoutPolicy const& p)
    {
        return !p.RequiresMagicCoverage() || CountRoleMask(roles,p.magicProviderMask)>0;
    }
    inline unsigned EncounterBudget(unsigned map,unsigned entry,unsigned configured)
    {
        return map==532 && (entry==16457 || entry==15691)?std::min(configured,20000u):configured;
    }
    inline LayoutPolicy EncounterLayout(unsigned map,unsigned entry)
    {
        // Omor: melee keep attacking on the inner ring. Only the named aura
        // holder temporarily leaves it through the shared aura separation rule.
        if(map==543 && entry==17308)
        {
            LayoutPolicy p=SplitMeleeRing(5,0);
            p.outerSlots=5;p.outerRadius=18.0f;p.maxOccupants=1;
            return p;
        }
        // Explicit binding is the only boss identity in the planning layer.
        // 16457 keeps the original tank+2 melee inner ring and all-healer healing
        // edges; 16u (healer) is the only magic provider today, and a future
        // binding may add roles without touching the solver or movement gates.
        // Maiden of Virtue: eight ranged points on an 18 yd circle, three
        // tank/melee points inside. Only the circle's centre comes from the
        // database (ai_playerbot_boss_point); the rule itself is fixed here.
        if(map==532 && entry==16457)
        {
            LayoutPolicy p=SplitMeleeRing(3,16u);
            p.outerSlots=8;p.outerRadius=18.0f;p.outerAnchorRad=0.0f;
            return p;
        }
        if(map==532 && entry==15691)
        {
            LayoutPolicy p;
            p.innerRoleMask=3u;
            p.controlledRoleMask=31u;
            p.unified=true;
            p.liveMelee=true;
            return p;
        }
        return {};
    }

    // -----------------------------------------------------------------------
    // Boss position mechanics（位置机制的参数表）。
    // 行为函数在 EncounterPositioning.h 的 mechanics:: 里按 mechanic 分派；
    // 以后加一个 boss = 本表加一行 + 一个行为函数，**不新增 per-boss 文件**。
    // 所有距离都是"中心距"（Object::GetDistance(..., DIST_CALC_NONE)）语义。
    // -----------------------------------------------------------------------
    enum class PositionMechanic : uint8
    {
        None = 0,
        MaidenWake = 1,   // Karazhan：忏悔期间坦克去唤醒沉睡治疗
        MurmurBand = 2,   // Shadow Labyrinth：雷暴内圈 / 音爆读条外跑 两状态
        SpawnAnchor,    // Tank positions the boss at its original spawn.
    };

    struct PositionRule
    {
        uint32 mapId = 0;
        uint32 entry = 0;
        PositionMechanic mechanic = PositionMechanic::None;
        // Murmur（中心距）：
        float innerRadius = 0.0f;   // 雷暴安全内边界（脚本常量 25）
        float innerMargin = 0.0f;   // 内圈目标 = innerRadius - innerMargin
        float boomMargin = 0.0f;    // 音爆逃跑目标 = DBC 半径 + boomMargin
        float hysteresis = 0.0f;    // 距离带死区
        uint32 stateHoldMs = 0;     // 状态滞回（读条结束后保持）
    };

    inline PositionRule const* PositionRules(size_t& count)
    {
        static PositionRule const rules[] =
        {
            // Karazhan · Maiden of Virtue：唤醒机制无距离参数，entry 即身份。
            { 532u, 16457u, PositionMechanic::MaidenWake, 0.0f, 0.0f, 0.0f, 0.0f, 0u },
            { 532u, 15688u, PositionMechanic::SpawnAnchor },
            // Shadow Labyrinth · Murmur：25 是 ThunderingStorm::OnCheckTarget 的
            // DIST_CALC_NONE 常量；34 是 33666/38795 的 DBC 半径（运行时读）。
            { 555u, 18708u, PositionMechanic::MurmurBand, 25.0f, 1.0f, 3.0f, 2.0f, 1500u },
        };
        count = sizeof(rules) / sizeof(rules[0]);
        return rules;
    }

    struct CombatRule
    {
        uint32 mapId, entry;
        bool ignoreThreat;
        std::optional<Point> backline;
        uint32 priorityAdd;
        float addRadius;
        uint32 backlineEscapeSpell = 0;
        bool rangedAddsInRange = false;
        uint32 ignoredGroundSpell = 0;
        uint32 meleeGroundSpell = 0;
    };

    inline CombatRule const* CombatRules(size_t& count)
    {
        static CombatRule const rules[] = {
            // 35 yd from the Blink (29967) marker (17176) toward the library door (184517).
            // Z is the navigation endpoint observed at this point in the closed-room trial.
            {532u, 16524u, true, Point{-11186.568359375f, -1884.603271484375f, 231.72154235839844f},
             17167u, 100.0f, 29973u, true, 29951u, 29951u},
            // Break the chains first; otherwise use the ordinary AoE rotation.
            {532u, 15688u, false, std::nullopt, 17248u, 100.0f, 0u, true},
        };
        count = sizeof(rules) / sizeof(rules[0]);
        return rules;
    }

    inline bool AvoidGroundSpell(uint32 mapId,uint32 spell)
    {
        size_t count=0;
        auto const* rules=CombatRules(count);
        for (size_t i=0;i<count;++i)
            if (rules[i].mapId==mapId && rules[i].ignoredGroundSpell==spell) return false;
        return true;
    }

    // Encounter movement constraints share the same policy bindings as position
    // and combat rules. The executor only evaluates live casts and party auras.
    struct MovementLockRule
    {
        uint32 mapId, entry;
        uint32 castSpell, partyAura;
        float castRadius;
    };

    inline MovementLockRule const* MovementLockRules(size_t& count)
    {
        static MovementLockRule const rules[] = {
            {532u, 16524u, 30004u, 29946u, 120.0f},
        };
        count = sizeof(rules) / sizeof(rules[0]);
        return rules;
    }

    struct HealingTargetRule
    {
        uint32 mapId, aura;
    };

    inline HealingTargetRule const* HealingTargetRules(size_t& count)
    {
        static HealingTargetRule const rules[] = {
            // Prince Malchezaar: Enfeeble fixes health at one and prevents healing.
            {532u, 30843u},
        };
        count = sizeof(rules) / sizeof(rules[0]);
        return rules;
    }

    struct InterruptTimingRule
    {
        uint32 mapId, entry, spell;
        uint32 remainingMs; // zero = any time during the initial cast
        bool urgent = false; // May interrupt a damage rotation and use the reserved interrupt.
    };

    inline InterruptTimingRule const* InterruptTimingRules(size_t& count)
    {
        static InterruptTimingRule const rules[] = {
            {532u, 16524u, 29953u, 1000u}, // fireball: final second
            {532u, 16524u, 29954u, 1000u}, // frostbolt: final second
            {532u, 16524u, 29955u, 0u},    // arcane missiles: initial cast only
            {550u, 19622u, 36805u, 0u, true}, // Kael: interrupt Fireball from the first cast.
            {550u, 19622u, 36819u, 0u, true}, // Kael: interrupt Pyroblast as soon as Shock Barrier falls.
            {534u, 17906u, 31664u, 0u, true}, // Gargoyle Strike: lock out the main spell to force melee.
            {568u, 24239u, 43428u, 0u, true}, // Malacrass: stolen Frostbolt
        };
        count = sizeof(rules) / sizeof(rules[0]);
        return rules;
    }

    // =======================================================================
    // Boss 站位/能力规则（代码唯一数据源；原 characters 规则表已全量迁入，C++ 不再读库）。
    // 一个 boss 一条；多 kind 位掩码；坐标不在这里（ai_playerbot_boss_point 为唯一坐标源）。
    // TrackedCone 参数原值来自 ai_playerbot_strategy_profile id=1（17942）。
    // =======================================================================
    enum AbilityKind : uint32
    {
        AB_SPREAD = 1u << 0, AB_KNOCKBACK = 1u << 1, AB_FRONTAL = 1u << 2, AB_LOS = 1u << 3,
        AB_LOS_BREAK = 1u << 4, AB_WALL = 1u << 5, AB_STACK = 1u << 6, AB_ADD_FOCUS = 1u << 7,
        AB_TANK_WALL = 1u << 8, AB_HEAL_THREAT_PAUSE = 1u << 9, AB_ROLE_BANDS = 1u << 10,
        AB_MELEE_AOE = 1u << 11, AB_LOS_PULL = 1u << 12, AB_LOS_BACKLINE = 1u << 13,
        AB_TRACKED_CONE = 1u << 14,
    };

    // 一个技能必须带它所服务的 kind：同一个 boss 的 los/los_break 断视线技能与
    // heal_threat_pause 的免疫/清仇恨光环不能混成一个 id 列表 —— 9438 只属于后者，
    // 混用会让"读条才进掩体"在停手阶段被误触发。
    struct AbilitySpell { uint32 kind; uint32 spell; };

    struct AbilityRule
    {
        uint32 mapId, bossEntry, ownerEntry;   // ownerEntry=0 表示与 bossEntry 相同
        uint32 kinds;
        AbilitySpell const* spells;            // 按 kind 标注的 spell（los/los_break + heal_threat_pause）
        size_t spellCount;
        char const* avoidSectors;              // "" / "front" / "back,front"
        char const* facingMode;                // away_group / fixed / open / wall
        float facingDeg;
        char const* genericHandling;           // add_focus / heal_threat_pause 语义
        // TrackedCone（仅 547/17942 使用）
        uint32 channelSpell, damageSpell, radiusEffect;
        float coneDegrees, separationDegrees, radialDegrees, searchStep, searchDistance;
        uint32 directions, planMs;
        bool poisonTotem;
        uint32 poisonAura, heroicPoisonAura, coneMaxTargets;
        bool coneReactOnTarget;
    };

    inline AbilityRule const* AbilityRules(size_t& count)
    {
        // spell 按 kind 拆分（原表是两套行）：los/los_break 只喂 BreakSpells()，
        // heal_threat_pause 只喂 HealingThreatPause.h → Rules()。9438 属后者。
        static AbilitySpell const s18473[] =
        {
            { AB_HEAL_THREAT_PAUSE, 9438u },
            { AB_LOS_BREAK, 38197u }, { AB_LOS_BREAK, 38245u },
            { AB_LOS_BREAK, 40425u }, { AB_LOS_BREAK, 43309u },
        };
        static AbilitySpell const s20706[] = { { AB_HEAL_THREAT_PAUSE, 9438u } };
        static AbilityRule const rules[] =
        {
            { 540u, 16808u, 0u, AB_KNOCKBACK|AB_SPREAD, nullptr, 0, "front", "away_group", 0, nullptr },
            { 540u, 16809u, 0u, AB_SPREAD, nullptr, 0, "", "away_group", 0, nullptr },
            { 540u, 20923u, 0u, AB_FRONTAL, nullptr, 0, "front", "away_group", 0, nullptr },
            { 542u, 17381u, 0u, AB_KNOCKBACK|AB_SPREAD, nullptr, 0, "", "away_group", 0, nullptr },
            { 543u, 17306u, 0u, AB_FRONTAL|AB_KNOCKBACK, nullptr, 0, "front", "away_group", 0, nullptr },
            { 543u, 17308u, 0u, AB_SPREAD, nullptr, 0, "", "away_group", 0, nullptr },
            { 545u, 17796u, 0u, AB_FRONTAL, nullptr, 0, "front", "away_group", 0, nullptr },
            { 546u, 17770u, 0u, AB_SPREAD|AB_STACK, nullptr, 0, "", "away_group", 0, nullptr },
            { 546u, 17826u, 0u, AB_SPREAD|AB_WALL, nullptr, 0, "", "away_group", 0, nullptr },
            { 546u, 17882u, 0u, AB_FRONTAL|AB_SPREAD, nullptr, 0, "back,front", "away_group", 0, nullptr },
            { 546u, 18105u, 0u, AB_KNOCKBACK|AB_WALL, nullptr, 0, "back", "away_group", 0, nullptr },
            { 547u, 17942u, 0u, AB_TRACKED_CONE|AB_FRONTAL|AB_KNOCKBACK|AB_SPREAD, nullptr, 0, "front", "away_group", 0, nullptr,
              38153u, 38163u, 1u, 82.0f, 20.0f, 2.0f, 0.75f, 45.0f, 48u, 150u, true, 34780u, 39340u, 2u, true },
            { 552u, 20870u, 0u, AB_KNOCKBACK|AB_LOS|AB_SPREAD|AB_WALL, nullptr, 0, "front", "away_group", 0, nullptr },
            { 552u, 20886u, 0u, AB_KNOCKBACK, nullptr, 0, "", "away_group", 0, nullptr },
            { 552u, 20912u, 0u, AB_SPREAD, nullptr, 0, "front", "away_group", 0, nullptr },
            { 553u, 17977u, 0u, AB_SPREAD|AB_STACK, nullptr, 0, "", "away_group", 0, nullptr },
            { 553u, 17980u, 0u, AB_SPREAD, nullptr, 0, "", "away_group", 0, nullptr },
            { 554u, 19219u, 0u, AB_SPREAD, nullptr, 0, "", "away_group", 0, nullptr },
            { 554u, 19220u, 0u, AB_SPREAD, nullptr, 0, "", "away_group", 0, nullptr },
            { 554u, 19221u, 0u, AB_KNOCKBACK, nullptr, 0, "", "away_group", 0, nullptr },
            { 555u, 18708u, 0u, AB_SPREAD|AB_STACK, nullptr, 0, "", "away_group", 0, nullptr },
            { 555u, 18732u, 0u, AB_ADD_FOCUS, nullptr, 0, "", "away_group", 0, "adds_then_boss_ground_only" },
            { 532u, 16524u, 0u, AB_ADD_FOCUS, nullptr, 0, "", "open", 0, "adds_then_boss_ground_only" },
            { 556u, 18473u, 0u, AB_HEAL_THREAT_PAUSE|AB_LOS|AB_LOS_BREAK, s18473, 5, "", "away_group", 0, nullptr },
            { 556u, 20706u, 0u, AB_HEAL_THREAT_PAUSE, s20706, 1, "", "away_group", 0, nullptr },
            { 557u, 18341u, 0u, AB_KNOCKBACK, nullptr, 0, "", "away_group", 0, nullptr },
            { 557u, 18343u, 0u, AB_FRONTAL, nullptr, 0, "front", "away_group", 0, nullptr },
            { 557u, 18344u, 0u, AB_ROLE_BANDS, nullptr, 0, "", "away_group", 0, nullptr },
            { 557u, 22930u, 0u, AB_KNOCKBACK, nullptr, 0, "", "away_group", 0, nullptr },
            { 558u, 18371u, 0u, AB_SPREAD, nullptr, 0, "", "away_group", 0, nullptr },
        };
        count = sizeof(rules) / sizeof(rules[0]);
        return rules;
    }

    inline bool HasAbilityKind(AbilityRule const& r, uint32 kind) { return (r.kinds & kind) != 0; }
} }
