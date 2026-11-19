#pragma once

#include "playerbot/playerbot.h"
#include "playerbot/EncounterSpreadPolicy.h"
#include "Database/DatabaseEnv.h"
#include "Util/Timer.h"
#include "Server/SQLStorages.h"
#include "Server/DBCStores.h"
#include <cmath>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>

// Executors are compiled C++; profiles and encounter bindings are live DB data.
namespace encounterstrategy
{
    enum class Executor { TrackedCone };

    struct Rule
    {
        uint32 profile = 0;
        Executor executor = Executor::TrackedCone;
        uint32 channelSpell = 0, damageSpell = 0, radiusEffect = 0;
        float coneDegrees = 60.0f, separationDegrees = 4.0f, radialDegrees = 2.0f;
        float searchStep = 0.75f, searchDistance = 45.0f;
        uint32 directions = 48, planMs = 150;
        bool poisonTotem = false;
        uint32 poisonAura = 0, heroicPoisonAura = 0;
        // [2026-11-17 锥容量] 新字段，默认 0/0 必须等于旧的分配与反应行为。
        //   coneMaxTargets: 0=旧分配；1..5=任一完整伤害锥窗口内最多 N 人（见 partypos 容量分配）。
        //   coneReactOnTarget: 0=旧反应路径；1=点名确定后的临时跑位状态机。
        uint32 coneMaxTargets = 0;
        bool coneReactOnTarget = false;
    };

    using Rules = std::map<std::pair<uint32, uint32>, Rule>;
    struct Snapshot
    {
        uint64 generation = 0;
        Rules rules;
        Rule const* Find(uint32 map, uint32 entry) const
        {
            auto it = rules.find({map, entry});
            return it == rules.end() ? nullptr : &it->second;
        }
    };

    // [2026-11-17 锥容量] 旧库兼容探测（只读，不写库）。返回值：
    //   0 = 两列都不存在（旧 schema，走旧 SELECT + 0/0）；3 = 两列齐备；
    //   1/2 = 只有一列（迁移不完整，调用方保留上一快照）。
    inline uint8 ProbeReactionColumns()
    {
        auto has = [](char const* column)
        {
            std::string const sql = std::string(
                "SELECT 1 FROM information_schema.columns WHERE table_schema = DATABASE() "
                "AND table_name = 'ai_playerbot_strategy_profile' AND column_name = '") + column + "'";
            return CharacterDatabase.Query(sql.c_str()) != nullptr;
        };
        return uint8((has("cone_max_targets") ? 1 : 0) | (has("cone_react_on_target") ? 2 : 0));
    }

    inline std::shared_ptr<Snapshot const> Acquire()
    {
        struct Cache
        {
            std::mutex mutex;
            bool checked = false;
            uint32 checkedAt = 0;
            // 0xFF = 未探测；0 = 旧 schema（两列都没有）；3 = 两列齐备；1/2 = 迁移不完整。
            uint8 reactionColumns = 0xFF;
            std::shared_ptr<Snapshot const> snapshot = std::make_shared<Snapshot>();
        };
        static Cache cache;
        std::lock_guard<std::mutex> lock(cache.mutex);
        uint32 const now = WorldTimer::getMSTime();
        if (cache.checked && WorldTimer::getMSTimeDiff(cache.checkedAt, now) < 5000)
            return cache.snapshot;
        cache.checked = true;
        cache.checkedAt = now;
        // [2026-11-17 锥容量] 旧库兼容：只读探测两列是否存在（information_schema，不写库）。
        //   两列都没有 ⇒ 用旧 SELECT 并显式映射 0/0（默认行为不变）；
        //   只缺一列 ⇒ 迁移不完整，保留上一快照而不是悄悄降级成空配置。
        //   探到齐备后不再探，避免每 5 秒多一次查询；日志里保留 generation 便于排查。
        if (cache.reactionColumns != 3)
            cache.reactionColumns = ProbeReactionColumns();
        if (cache.reactionColumns == 1 || cache.reactionColumns == 2)
        {
            sLog.outError("[ENCOUNTER-STRATEGY] ai_playerbot_strategy_profile has only one of "
                "cone_max_targets/cone_react_on_target (migration incomplete, see "
                "src/modules/PlayerBots/sql/characters/260_20261117_quagmirran_cone_capacity_react_on_target.sql); "
                "retaining generation=%llu",
                static_cast<unsigned long long>(cache.snapshot->generation));
            return cache.snapshot;
        }
        bool const twoColumns = cache.reactionColumns == 3;
        // One statement gives a consistent binding/profile view. LEFT JOIN detects
        // broken bindings; sentinel distinguishes an empty configuration from failure.
        std::string sql =
            "SELECT b.map,b.entry,p.id,p.executor,p.channel_spell,p.damage_spell,p.radius_effect,"
            "p.cone_degrees,p.separation_degrees,p.radial_degrees,p.search_step,p.search_distance,"
            "p.directions,p.plan_ms,p.poison_totem,p.poison_aura,p.heroic_poison_aura";
        if (twoColumns)
            sql += ",p.cone_max_targets,p.cone_react_on_target";
        sql += " FROM ai_playerbot_encounter_binding b LEFT JOIN ai_playerbot_strategy_profile p "
            "ON p.id=b.profile_id WHERE b.enabled=1 "
            "UNION ALL SELECT 0,0,0,'',0,0,0,0,0,0,0,0,0,0,0,0,0";
        if (twoColumns)
            sql += ",0,0";
        auto result = CharacterDatabase.Query(sql.c_str());
        auto next = std::make_shared<Snapshot>();
        bool valid = bool(result);
        if (result)
        {
            do
            {
                Field* f = result->Fetch();
                uint32 const map = f[0].GetUInt32(), entry = f[1].GetUInt32();
                if (!entry && !map) continue;
                Rule r;
                r.profile = f[2].GetUInt32();
                std::string const executor = f[3].GetCppString();
                r.channelSpell = f[4].GetUInt32(); r.damageSpell = f[5].GetUInt32();
                r.radiusEffect = f[6].GetUInt32();
                r.coneDegrees = f[7].GetFloat(); r.separationDegrees = f[8].GetFloat();
                r.radialDegrees = f[9].GetFloat(); r.searchStep = f[10].GetFloat();
                r.searchDistance = f[11].GetFloat(); r.directions = f[12].GetUInt32();
                r.planMs = f[13].GetUInt32();
                uint32 const poison = f[14].GetUInt32(); r.poisonTotem = poison != 0;
                r.poisonAura = f[15].GetUInt32(); r.heroicPoisonAura = f[16].GetUInt32();
                // 旧 schema 没有这两列 ⇒ 保持 0/0，等价于旧行为。
                uint32 react = 0;
                if (twoColumns)
                {
                    r.coneMaxTargets = f[17].GetUInt32();
                    react = f[18].GetUInt32();
                    r.coneReactOnTarget = react != 0;
                }
                // Positive, bounded comparisons reject NaN and infinities as well.
                // 锥容量只接受 0..5（0=旧分支）；越界不静默夹取，整份配置不发布。
                if (!entry || !r.profile || executor != "tracked_cone"
                    || !r.channelSpell || !r.damageSpell || r.radiusEffect >= 3
                    || !(r.coneDegrees > 0 && r.coneDegrees <= 360)
                    || !(r.separationDegrees >= 0 && r.separationDegrees <= 90)
                    || !(r.radialDegrees > 0 && r.radialDegrees <= 45)
                    || !(r.searchStep >= 0.25f && r.searchStep <= 5)
                    || !(r.searchDistance >= r.searchStep && r.searchDistance <= 80)
                    || r.directions < 8 || r.directions > 128 || !r.planMs || r.planMs > 5000 || poison > 1
                    || r.coneMaxTargets > 5 || react > 1)
                {
                    valid = false;
                    sLog.outError("[ENCOUNTER-STRATEGY] invalid binding map=%u entry=%u profile=%u executor=%s "
                        "cone_max_targets=%u cone_react_on_target=%u; retaining snapshot",
                        map, entry, r.profile, executor.c_str(), r.coneMaxTargets, react);
                    break;
                }
                SpellEntry const* damage = sSpellTemplate.LookupEntry<SpellEntry>(r.damageSpell);
                SpellRadiusEntry const* radius = damage && r.radiusEffect < 3
                    ? sSpellRadiusStore.LookupEntry(damage->EffectRadiusIndex[r.radiusEffect]) : nullptr;
                if (!sSpellTemplate.LookupEntry<SpellEntry>(r.channelSpell) || !radius || radius->Radius <= 0.0f
                    || (r.poisonAura && !sSpellTemplate.LookupEntry<SpellEntry>(r.poisonAura))
                    || (r.heroicPoisonAura && !sSpellTemplate.LookupEntry<SpellEntry>(r.heroicPoisonAura)))
                {
                    valid = false;
                    sLog.outError("[ENCOUNTER-STRATEGY] invalid spell geometry map=%u entry=%u profile=%u; retaining snapshot",
                        map, entry, r.profile);
                    break;
                }
                next->rules[{map, entry}] = r;
            } while (result->NextRow());
        }
        // [2026-11-19 代码规则] 夸格米拉(547/17942) 的锥参数唯一数据源改为代码规则表
        //   （EncounterSpreadPolicy.h → AbilityRules()，kind=TrackedCone）。
        //   规则装配完成后只覆盖表里声明了 TrackedCone 的那一条；当前表里仅 547/17942，
        //   其它 boss 继续用各自绑定/profile 行的值，一律不动。
        uint32 codeOverrides = 0;
        if (valid)
        {
            size_t abilityCount = 0;
            ai::spread::AbilityRule const* abilities = ai::spread::AbilityRules(abilityCount);
            for (size_t i = 0; i < abilityCount; ++i)
            {
                ai::spread::AbilityRule const& a = abilities[i];
                if (!ai::spread::HasAbilityKind(a, ai::spread::AB_TRACKED_CONE))
                    continue;
                auto it = next->rules.find({a.mapId, a.bossEntry});
                if (it == next->rules.end())
                    continue;   // 只覆盖已装配的行，不凭代码表凭空造一条 binding
                Rule& r = it->second;
                r.channelSpell = a.channelSpell;
                r.damageSpell = a.damageSpell;
                r.radiusEffect = a.radiusEffect;
                r.coneDegrees = a.coneDegrees;
                r.separationDegrees = a.separationDegrees;
                r.radialDegrees = a.radialDegrees;
                r.searchStep = a.searchStep;
                r.searchDistance = a.searchDistance;
                r.directions = a.directions;
                r.planMs = a.planMs;
                r.poisonTotem = a.poisonTotem;
                r.poisonAura = a.poisonAura;
                r.heroicPoisonAura = a.heroicPoisonAura;
                r.coneMaxTargets = a.coneMaxTargets;
                r.coneReactOnTarget = a.coneReactOnTarget;
                ++codeOverrides;
            }
        }
        if (!valid)
        {
            sLog.outError("[ENCOUNTER-STRATEGY] refresh failed; retaining generation=%llu, retry in 5 seconds",
                static_cast<unsigned long long>(cache.snapshot->generation));
            return cache.snapshot;
        }
        // No generation churn when the database has not changed.
        auto same = [](Rule const& a, Rule const& b)
        {
            return a.profile == b.profile && a.executor == b.executor
                && a.channelSpell == b.channelSpell && a.damageSpell == b.damageSpell && a.radiusEffect == b.radiusEffect
                && a.coneDegrees == b.coneDegrees && a.separationDegrees == b.separationDegrees
                && a.radialDegrees == b.radialDegrees && a.searchStep == b.searchStep
                && a.searchDistance == b.searchDistance && a.directions == b.directions && a.planMs == b.planMs
                && a.poisonTotem == b.poisonTotem && a.poisonAura == b.poisonAura && a.heroicPoisonAura == b.heroicPoisonAura
                && a.coneMaxTargets == b.coneMaxTargets && a.coneReactOnTarget == b.coneReactOnTarget;
        };
        bool changed = next->rules.size() != cache.snapshot->rules.size();
        if (!changed)
            for (auto const& pair : next->rules)
            {
                auto old = cache.snapshot->rules.find(pair.first);
                if (old == cache.snapshot->rules.end() || !same(pair.second, old->second)) { changed = true; break; }
            }
        if (changed || !cache.snapshot->generation)
        {
            next->generation = cache.snapshot->generation + 1;
            cache.snapshot = next;
            sLog.outError("[ENCOUNTER-STRATEGY] generation=%llu loaded %u bindings",
                static_cast<unsigned long long>(next->generation), uint32(next->rules.size()));
            if (codeOverrides)
                sLog.outError("[ENCOUNTER-STRATEGY] %u tracked-cone rule(s) take their parameters from "
                    "code (EncounterSpreadPolicy.h -> AbilityRules())", codeOverrides);
            // 新字段的生效值必须能从日志判定（N 生效与否、反应模式是否开启）。
            for (auto const& pair : next->rules)
                sLog.outError("[ENCOUNTER-STRATEGY] binding map=%u entry=%u profile=%u "
                    "cone_max_targets=%u cone_react_on_target=%u schema=%s",
                    pair.first.first, pair.first.second, pair.second.profile,
                    pair.second.coneMaxTargets, uint32(pair.second.coneReactOnTarget),
                    twoColumns ? "new" : "legacy");
        }
        return cache.snapshot;
    }
}
