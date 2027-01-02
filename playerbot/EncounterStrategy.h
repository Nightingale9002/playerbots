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

    inline std::shared_ptr<Snapshot const> Acquire()
    {
        struct Cache
        {
            std::mutex mutex;
            bool checked = false;
            uint32 checkedAt = 0;
            std::shared_ptr<Snapshot const> snapshot = std::make_shared<Snapshot>();
        };
        static Cache cache;
        std::lock_guard<std::mutex> lock(cache.mutex);
        uint32 const now = WorldTimer::getMSTime();
        if (cache.checked && WorldTimer::getMSTimeDiff(cache.checkedAt, now) < 5000)
            return cache.snapshot;
        cache.checked = true;
        cache.checkedAt = now;
        // One statement gives a consistent binding/profile view. LEFT JOIN detects
        // broken bindings; sentinel distinguishes an empty configuration from failure.
        auto result = WorldDatabase.Query(
            "SELECT "
            "b.map,b.entry,p.entry,p.params->>'$.executor',p.params->>'$.channel_spell',"
            "p.params->>'$.damage_spell',p.params->>'$.radius_effect',p.params->>'$.cone_degrees',"
            "p.params->>'$.separation_degrees',p.params->>'$.radial_degrees',p.params->>'$.search_step',"
            "p.params->>'$.search_distance',p.params->>'$.directions',p.params->>'$.plan_ms',"
            "p.params->>'$.poison_totem',p.params->>'$.poison_aura',p.params->>'$.heroic_poison_aura',"
            "p.params->>'$.cone_max_targets',p.params->>'$.cone_react_on_target'"
            " FROM ai_playerbot_boss b LEFT JOIN ai_playerbot_boss_position p ON p.kind='cone' AND p.map=0 AND "
            "p.entry=b.profile_id AND p.enabled=1 WHERE b.enabled=1 AND b.profile_id<>0 UNION ALL SELECT "
            "0,0,0,'',0,0,0,0,0,0,0,0,0,0,0,0,0,0,0");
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
                r.coneMaxTargets = f[17].GetUInt32();
                uint32 const react = f[18].GetUInt32();
                r.coneReactOnTarget = react != 0;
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
            // 新字段的生效值必须能从日志判定（N 生效与否、反应模式是否开启）。
            for (auto const& pair : next->rules)
                sLog.outError("[ENCOUNTER-STRATEGY] binding map=%u entry=%u profile=%u "
                    "cone_max_targets=%u cone_react_on_target=%u",
                    pair.first.first, pair.first.second, pair.second.profile,
                    pair.second.coneMaxTargets, uint32(pair.second.coneReactOnTarget));
        }
        return cache.snapshot;
    }
}
