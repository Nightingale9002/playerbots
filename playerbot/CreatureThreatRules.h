#pragma once

#include "playerbot/playerbot.h"
#include "Database/DatabaseEnv.h"
#include "Util/Timer.h"
#include <map>
#include <mutex>
#include <utility>

// WorldDatabase.ai_playerbot_boss_rule (threat) applies to any creature, including
// normal mobs and elites. Existing rank/pct columns retain their pickup meaning;
// tank_rank/dps_pct/melee_only configure the DPS ceiling independently.
namespace creaturecombat
{
    struct ThreatRule
    {
        uint32 tankRank = 0; // zero disables this explicit creature rule
        float dpsPct = 90.0f;
        bool meleeTanksOnly = false;
        bool Enabled() const { return tankRank != 0; }
    };

    inline ThreatRule GetThreatRule(uint32 mapId, uint32 entry)
    {
        struct Cache
        {
            std::mutex mutex;
            bool loaded = false;
            bool failed = false;
            uint32 checkedAt = 0;
            std::map<std::pair<uint32, uint32>, ThreatRule> rules;
        };
        static Cache cache;
        std::lock_guard<std::mutex> lock(cache.mutex);
        uint32 const now = WorldTimer::getMSTime();
        uint32 const refreshMs = cache.failed ? 5000 : 300000;
        if (!cache.loaded || WorldTimer::getMSTimeDiff(cache.checkedAt, now) >= refreshMs)
        {
            std::map<std::pair<uint32, uint32>, ThreatRule> rules;
            // The sentinel distinguishes a successful empty result (all rules
            // deleted/disabled) from a query error. Keep last-good data on error.
            auto result = WorldDatabase.Query(
                "SELECT map,entry,params->>'$.tank_rank',params->>'$.dps_pct',params->>'$.melee_only' FROM "
                "ai_playerbot_boss_rule WHERE kind='threat' AND enabled=1 AND CAST(params->>'$.tank_rank' AS UNSIGNED)>0 UNION ALL SELECT 0,0,0,0,0");
            bool valid = bool(result);
            if (result)
            {
                do
                {
                    Field* fields = result->Fetch();
                    uint32 const creature = fields[1].GetUInt32();
                    if (!creature) continue;
                    ThreatRule rule;
                    rule.tankRank = fields[2].GetUInt32();
                    rule.dpsPct = fields[3].GetFloat();
                    uint32 const meleeOnly = fields[4].GetUInt32();
                    if (!rule.tankRank || rule.tankRank > 40
                        || !(rule.dpsPct > 0.0f && rule.dpsPct <= 100.0f) || meleeOnly > 1)
                    {
                        valid = false;
                        sLog.outError("[CREATURE-THREAT] invalid rule map=%u entry=%u; keeping previous rules",
                            fields[0].GetUInt32(), creature);
                        break;
                    }
                    rule.meleeTanksOnly = meleeOnly != 0;
                    rules[{fields[0].GetUInt32(), creature}] = rule;
                } while (result->NextRow());
            }
            if (valid)
            {
                cache.rules.swap(rules);
                sLog.outString("[CREATURE-THREAT] loaded %u creature threat rules", uint32(cache.rules.size()));
            }
            else
                sLog.outError("[CREATURE-THREAT] refresh failed; keeping %u previous rules, retry in 5 seconds",
                    uint32(cache.rules.size()));
            cache.loaded = true;
            cache.failed = !valid;
            cache.checkedAt = now;
        }
        auto const found = cache.rules.find({mapId, entry});
        return found == cache.rules.end() ? ThreatRule{} : found->second;
    }
}
