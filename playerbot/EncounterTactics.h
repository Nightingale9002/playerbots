#pragma once

#include "playerbot/playerbot.h"
#include "Database/DatabaseEnv.h"
#include "Util/Timer.h"
#include <map>
#include <mutex>
#include <string>
#include <vector>

// Encounter choices are database data. This cache returns values, never borrowed
// pointers, so refreshes cannot invalidate a caller's rule.
namespace encountertactics
{
    struct Rule
    {
        float rangedBossDistance = 0.0f;
        float separation = 0.0f;
        bool preferWall = false;
        float healFloor = 0.0f;
        bool openingCooldowns = false;
        std::map<uint8, std::vector<std::string>> openingSpells;
    };

    inline Rule For(uint32 map, uint32 entry)
    {
        static std::mutex mutex;
        static std::map<std::pair<uint32, uint32>, Rule> rules;
        static uint32 checked = 0;
        static bool loaded = false;
        std::lock_guard<std::mutex> lock(mutex);
        uint32 const now = WorldTimer::getMSTime();
        if (!loaded || WorldTimer::getMSTimeDiff(checked, now) >= 5000)
        {
            loaded = true; checked = now;
            auto result = CharacterDatabase.Query(
                "SELECT t.map,t.boss_entry,t.ranged_boss_distance,t.separation,t.prefer_wall,t.heal_floor,t.opening_cooldowns,"
                "COALESCE(c.class,0),COALESCE(c.spell_name,''),COALESCE(c.priority,0) "
                "FROM ai_playerbot_encounter_tactics t LEFT JOIN ai_playerbot_encounter_cooldown c "
                "ON c.map=t.map AND c.boss_entry=t.boss_entry WHERE t.enabled=1 "
                "UNION ALL SELECT 0,0,0,0,0,0,0,0,'',0 ORDER BY 1,2,10 DESC,9");
            std::map<std::pair<uint32, uint32>, Rule> next;
            bool valid = bool(result);
            if (result)
                do
                {
                    Field* f = result->Fetch();
                    uint32 const mapId = f[0].GetUInt32(), boss = f[1].GetUInt32();
                    if (!mapId && !boss) continue;
                    Rule& r = next[{mapId, boss}];
                    r.rangedBossDistance = f[2].GetFloat(); r.separation = f[3].GetFloat();
                    uint32 const wall = f[4].GetUInt32(), opening = f[6].GetUInt32();
                    r.preferWall = wall != 0; r.healFloor = f[5].GetFloat(); r.openingCooldowns = opening != 0;
                    if (!boss || !(r.rangedBossDistance >= 0 && r.rangedBossDistance <= 35)
                        || !(r.separation >= 0 && r.separation <= 30)
                        || !(r.healFloor >= 0 && r.healFloor <= 90) || wall > 1 || opening > 1)
                    { valid = false; break; }
                    uint32 const cls = f[7].GetUInt32();
                    std::string const spell = f[8].GetCppString();
                    if (cls)
                    {
                        if (cls > 11 || cls == 6 || cls == 10 || spell.empty() || spell.size() > 64)
                        { valid = false; break; }
                        r.openingSpells[uint8(cls)].push_back(spell);
                    }
                } while (result->NextRow());
            if (valid) rules.swap(next);
        }
        auto it = rules.find({map, entry});
        return it == rules.end() ? Rule() : it->second;
    }

    // Actual engagement is required; merely selecting a boss must not spend CDs.
    inline Unit* Enemy(Player* bot, Rule* rule = nullptr)
    {
        if (!bot || !bot->IsInWorld() || !bot->IsInCombat() || !bot->GetGroup()) return nullptr;
        auto accept = [&](Unit* enemy) -> bool
        {
            if (!enemy || enemy->GetTypeId() != TYPEID_UNIT || !enemy->IsAlive()
                || !enemy->IsInMap(bot) || !enemy->IsInCombat()) return false;
            Rule const r = For(bot->GetMapId(), enemy->GetEntry());
            if (!r.separation && !r.healFloor && !r.openingCooldowns) return false;
            if (rule) *rule = r;
            return true;
        };
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || !member->IsAlive() || !member->IsInWorld() || !member->IsInMap(bot)) continue;
            if (accept(member->GetVictim())) return member->GetVictim();
            for (Unit* enemy : member->getAttackers()) if (accept(enemy)) return enemy;
        }
        return nullptr;
    }
}
