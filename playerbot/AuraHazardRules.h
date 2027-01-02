#pragma once

#include "playerbot/playerbot.h"
#include "Database/DatabaseEnv.h"
#include "Server/SQLStorages.h"
#include "Server/DBCStores.h"
#include "Spells/SpellAuras.h"
#include "Groups/Group.h"
#include "Util/Timer.h"
#include <map>
#include <mutex>
#include <vector>

// Data binds a boss-applied aura to its real triggered area damage. The named
// holder alone moves away from party members; shared path checks validate escape.
namespace aurahazard
{
    bool TickSeparation(PlayerbotAI* ai, Player* bot);

    struct Rule
    {
        uint32 boss = 0, aura = 0, damage = 0, effect = 0;
        float radius = 0, margin = 0;
    };

    inline std::vector<Rule> Rules(uint32 map)
    {
        struct Cache
        {
            std::mutex mutex;
            bool checked = false;
            uint32 checkedAt = 0;
            std::map<uint32, std::vector<Rule>> maps;
        };
        static Cache cache;
        std::lock_guard<std::mutex> lock(cache.mutex);
        uint32 const now = WorldTimer::getMSTime();
        if (!cache.checked || WorldTimer::getMSTimeDiff(cache.checkedAt, now) >= 5000)
        {
            cache.checked = true; cache.checkedAt = now;
            auto result = WorldDatabase.Query(
                "SELECT "
                "map,entry,params->>'$.aura_spell',params->>'$.damage_spell',params->>'$.effect_index',params->>'$.margin'"
                " FROM ai_playerbot_boss_hazard WHERE kind='aura' AND enabled=1 UNION ALL SELECT 0,0,0,0,0,0");
            std::map<uint32, std::vector<Rule>> next;
            bool valid = bool(result);
            if (result)
                do
                {
                    Field* f = result->Fetch();
                    if (!f[0].GetUInt32() && !f[1].GetUInt32()) continue;
                    Rule r;
                    r.boss = f[1].GetUInt32(); r.aura = f[2].GetUInt32(); r.damage = f[3].GetUInt32();
                    r.effect = f[4].GetUInt32(); r.margin = f[5].GetFloat();
                    SpellEntry const* aura = sSpellTemplate.LookupEntry<SpellEntry>(r.aura);
                    SpellEntry const* damage = sSpellTemplate.LookupEntry<SpellEntry>(r.damage);
                    SpellRadiusEntry const* radius = damage && r.effect < MAX_EFFECT_INDEX
                        ? sSpellRadiusStore.LookupEntry(damage->EffectRadiusIndex[r.effect]) : nullptr;
                    if (!r.boss || !aura || !damage || !radius || !(radius->Radius > 0 && radius->Radius <= 100)
                        || damage->Effect[r.effect] != SPELL_EFFECT_SCHOOL_DAMAGE
                        || !(r.margin >= 0 && r.margin <= 5))
                    {
                        valid = false;
                        sLog.outError("[AURA-HAZARD] invalid rule map=%u boss=%u aura=%u damage=%u; retaining previous rules",
                            f[0].GetUInt32(), r.boss, r.aura, r.damage);
                        break;
                    }
                    r.radius = radius->Radius;
                    next[f[0].GetUInt32()].push_back(r);
                } while (result->NextRow());
            if (valid) cache.maps.swap(next);
            else sLog.outError("[AURA-HAZARD] refresh failed; retaining previous rules, retry in 5 seconds");
        }
        auto const found = cache.maps.find(map);
        return found == cache.maps.end() ? std::vector<Rule>{} : found->second;
    }

    // Only the named aura holder owns this movement. Peers remain constraints,
    // never become actors instructed to scatter by this rule.
    inline bool Active(Player* bot, Rule* selected = nullptr)
    {
        if (!bot || !bot->IsAlive() || !bot->IsInWorld() || !bot->GetGroup()) return false;
        for (Rule const& r : Rules(bot->GetMapId()))
        {
            SpellAuraHolder const* holder = bot->GetSpellAuraHolder(r.aura);
            if (!holder || holder->GetCasterGuid().GetEntry() != r.boss) continue;
            if (selected) *selected = r;
            return true;
        }
        return false;
    }

    inline bool PartyActive(Player* bot)
    {
        if (!bot || !bot->IsInWorld() || !bot->GetGroup()) return false;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (member && member->IsAlive() && member->IsInWorld() && member->IsInMap(bot) && Active(member)) return true;
        }
        return false;
    }
}
