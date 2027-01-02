#pragma once

#include "playerbot/playerbot.h"
#include "Database/DatabaseEnv.h"
#include "Util/Timer.h"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <string>
#include <vector>

// ============================================================================
// [2026-12-04 危险源表] `tbcmangos.ai_playerbot_boss_hazard (ground)`
//
// 一张表同时表达"要躲"和"不躲"的召唤物/地面物件技能：
//   · source_type：0=生物，1=GameObject（不带光环或光环到期预警）。
//   · avoid=1：召唤物（或它带的 aura）落地的伤害区，登记成 `stored hazards`，
//     由既有 `move away from hazard` 走位躲开；半径可写死，也可只给法术让代码
//     从它的 SchoolDamage 效果推导。
//   · avoid=0：**已知但不要躲**（该打掉的图腾、要站住吃/坦克 soak 的光环类）。
//     这类行不登记避让，并会压掉同一 entry 的通用"怪身上自光环 AoE"推断 ——
//     避免"该站住的地方被通用逻辑赶出去"。
//   · dodge_roles：只在 avoid=1 时生效，0=全部角色；位 1 坦克 / 2 近战 /
//     4 远程 / 8 治疗（可组合）。用于"只有坦克吃、其他人躲"这类部分避让。
//
// 为什么做成表：585 烈焰撞击、568 炸弹、532 地狱火、门努新星图腾原来都是
// AoeValues.cpp 里的 map 分支；新 Boss 每次都要改代码+编译+发布。表化以后
// 新机制只加一行；"不躲"也能写成数据，而不是再在 EffectiveDodgeRoles() 里
// 加一个 entry 特判。
//
// 读法：每 5 秒重建一份快照；表缺失/查询失败保留上一份（初始为空），不阻塞
// 战斗。运行时只读，不需要 reload。
// ============================================================================
namespace groundhazard
{
    struct Rule
    {
        uint32 map = 0;            // 0 = 所有地图
        uint32 entry = 0;          // 召唤物/危险源 entry
        uint32 sourceType = 0;     // 0 = creature, 1 = gameobject
        uint32 spell = 0;          // 伤害法术；0 = 不限定（自光环压制时表示任意法术）
        float radius = 0.0f;       // 0 = 从 spell 的 SchoolDamage 半径推导
        uint32 requiredAura = 0;   // 有值 = 只在召唤物带该光环时才算危险
        float scanRange = 40.0f;   // 扫描半径
        uint8 warningClock = 0;    // 0=none 1=aura-expiry（对齐 hazard::WarningClock）
        bool avoid = true;         // false = 已知但不要躲
        uint8 dodgeRoles = 0;      // 0 = 全部角色；否则角色位掩码
    };

    inline void Load(std::vector<Rule>& out)
    {
        static std::mutex mutex;
        static std::vector<Rule> rules;
        static uint32 checked = 0;
        static bool loaded = false;

        std::lock_guard<std::mutex> lock(mutex);
        uint32 const now = WorldTimer::getMSTime();
        if (!loaded || WorldTimer::getMSTimeDiff(checked, now) >= 5000)
        {
            loaded = true;
            checked = now;

            std::vector<Rule> next;
            // Table may not exist on an un-migrated database: keep the last good
            // snapshot instead of clearing rules on a failed query.
            auto rows = WorldDatabase.Query(
                "SELECT "
                "map,entry,params->>'$.spell',params->>'$.radius',params->>'$.required_aura',params->>'$.scan_range',"
                "params->>'$.warning',params->>'$.avoid',params->>'$.dodge_roles',params->>'$.source_type',1"
                " AS is_rule FROM ai_playerbot_boss_hazard WHERE kind='ground' AND enabled=1 UNION ALL SELECT 0,0,0,0,0,0,0,0,0,0,0");
            bool valid = bool(rows);
            if (rows)
            {
                do
                {
                    Field* f = rows->Fetch();
                    // Query returns null for both SQL failure and zero rows.
                    // The sentinel makes a successful empty snapshot explicit.
                    if (!f[10].GetUInt32()) continue;
                    Rule rule;
                    rule.map = f[0].GetUInt32();
                    rule.entry = f[1].GetUInt32();
                    rule.spell = f[2].GetUInt32();
                    rule.radius = f[3].GetFloat();
                    rule.requiredAura = f[4].GetUInt32();
                    rule.scanRange = f[5].GetFloat();
                    rule.warningClock = uint8(f[6].GetUInt32());
                    rule.avoid = f[7].GetUInt32() != 0;
                    rule.dodgeRoles = uint8(f[8].GetUInt32());
                    rule.sourceType = f[9].GetUInt32();
                    if (!rule.entry || !std::isfinite(rule.radius) || rule.radius < 0.0f || rule.radius > 60.0f
                        || !std::isfinite(rule.scanRange) || rule.scanRange < 5.0f || rule.scanRange > 100.0f
                        || rule.warningClock > 1 || rule.dodgeRoles > 15 || rule.sourceType > 1
                        || (rule.sourceType == 1 && (rule.requiredAura || rule.warningClock)))
                    {
                        valid = false;
                        break;
                    }
                    next.push_back(rule);
                } while (rows->NextRow());
            }
            if (valid)
                rules.swap(next);
        }

        out = rules;
    }

    // `avoid=0` 的规则：已知但不要躲。spell=0 表示该 entry 任意法术都算豁免。
    inline bool Exempt(uint32 mapId, uint32 entry, uint32 spell)
    {
        std::vector<Rule> rules;
        Load(rules);
        for (Rule const& rule : rules)
        {
            if (rule.avoid || rule.sourceType != 0) continue;
            if (rule.map && rule.map != mapId) continue;
            if (rule.entry != entry) continue;
            if (rule.spell && rule.spell != spell) continue;
            return true;
        }
        return false;
    }
}
