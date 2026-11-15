#pragma once

#include "playerbot/playerbot.h"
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
        auto result = CharacterDatabase.Query(
            "SELECT b.map,b.entry,p.id,p.executor,p.channel_spell,p.damage_spell,p.radius_effect,"
            "p.cone_degrees,p.separation_degrees,p.radial_degrees,p.search_step,p.search_distance,"
            "p.directions,p.plan_ms,p.poison_totem,p.poison_aura,p.heroic_poison_aura "
            "FROM ai_playerbot_encounter_binding b LEFT JOIN ai_playerbot_strategy_profile p "
            "ON p.id=b.profile_id WHERE b.enabled=1 "
            "UNION ALL SELECT 0,0,0,'',0,0,0,0,0,0,0,0,0,0,0,0,0");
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
                // Positive, bounded comparisons reject NaN and infinities as well.
                if (!entry || !r.profile || executor != "tracked_cone"
                    || !r.channelSpell || !r.damageSpell || r.radiusEffect >= 3
                    || !(r.coneDegrees > 0 && r.coneDegrees <= 360)
                    || !(r.separationDegrees >= 0 && r.separationDegrees <= 90)
                    || !(r.radialDegrees > 0 && r.radialDegrees <= 45)
                    || !(r.searchStep >= 0.25f && r.searchStep <= 5)
                    || !(r.searchDistance >= r.searchStep && r.searchDistance <= 80)
                    || r.directions < 8 || r.directions > 128 || !r.planMs || r.planMs > 5000 || poison > 1)
                {
                    valid = false;
                    sLog.outError("[ENCOUNTER-STRATEGY] invalid binding map=%u entry=%u profile=%u executor=%s; retaining snapshot",
                        map, entry, r.profile, executor.c_str());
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
                && a.poisonTotem == b.poisonTotem && a.poisonAura == b.poisonAura && a.heroicPoisonAura == b.heroicPoisonAura;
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
            sLog.outString("[ENCOUNTER-STRATEGY] generation=%llu loaded %u bindings",
                static_cast<unsigned long long>(next->generation), uint32(next->rules.size()));
        }
        return cache.snapshot;
    }
}
