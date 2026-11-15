#pragma once
#include "playerbot/playerbot.h"
#include "Database/DatabaseEnv.h"
#include "Util/Timer.h"
#include <map>
#include <mutex>

namespace encounteradds
{
    struct Rule { uint32 anchor = 0; float radius = 0.0f; };
    struct Match { bool configured = false; Unit* anchor = nullptr; float distance = 0.0f; bool urgent = false; };
    inline Match Inspect(Unit* add)
    {
        Match match;
        if (!add || !add->IsInWorld() || !add->IsAlive()) return match;
        static std::mutex mutex;
        static std::map<std::pair<uint32,uint32>,Rule> rules;
        static bool loaded=false;
        static uint32 checked=0;
        Rule rule;
        {
            std::lock_guard<std::mutex> lock(mutex);
            uint32 const now=WorldTimer::getMSTime();
            if (!loaded || WorldTimer::getMSTimeDiff(checked,now)>=5000)
            {
                loaded=true; checked=now;
                auto rows=CharacterDatabase.Query("SELECT map,add_entry,boss_entry,radius FROM ai_playerbot_encounter_add_range WHERE enabled=1 UNION ALL SELECT 0,0,0,0");
                std::map<std::pair<uint32,uint32>,Rule> next;
                bool valid=bool(rows);
                if (rows) do
                {
                    Field* f=rows->Fetch();
                    uint32 const map=f[0].GetUInt32(),entry=f[1].GetUInt32(),boss=f[2].GetUInt32();
                    float const radius=f[3].GetFloat();
                    if (!map && !entry) continue;
                    if (!entry || !boss || !(radius>0 && radius<=80)) { valid=false; break; }
                    next[{map,entry}]={boss,radius};
                } while (rows->NextRow());
                if (valid) rules.swap(next);
            }
            auto it=rules.find({add->GetMapId(),add->GetEntry()});
            if (it==rules.end()) return match;
            rule=it->second;
        }
        match.configured=true;
        auto& store=add->GetMap()->GetObjectsStore();
        for (auto it=store.begin<Creature>();it!=store.end<Creature>();++it)
        {
            Creature* boss=it->second;
            if (!boss || !boss->IsAlive() || !boss->IsInWorld() || !boss->IsInCombat() || boss->GetEntry()!=rule.anchor) continue;
            float const distance=std::sqrt(add->GetDistance(boss,true,DIST_CALC_NONE));
            if (!match.anchor || distance<match.distance) { match.anchor=boss; match.distance=distance; }
        }
        match.urgent=match.anchor && match.distance<=rule.radius;
        return match;
    }
}
