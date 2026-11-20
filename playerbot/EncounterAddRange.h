#pragma once
#include "playerbot/playerbot.h"
#include "playerbot/EncounterSpreadPolicy.h"
#include "Database/DatabaseEnv.h"
#include "Util/Timer.h"
#include <cstring>
#include <map>
#include <mutex>
#include <set>

namespace encounteradds
{
    struct Rule { uint32 anchor = 0; float radius = 0.0f; };
    struct Match { bool configured = false; Unit* anchor = nullptr; float distance = 0.0f; bool urgent = false; };
    inline Unit* PolicyBoss(Player* bot)
    {
        if (!bot || !bot->IsInWorld() || !bot->IsAlive() || !bot->IsInCombat() || !bot->GetGroup()) return nullptr;
        static std::mutex mutex;
        static std::set<std::pair<uint32,uint32>> entries;
        static uint32 checked=0;
        static bool loaded=false;
        std::set<uint32> bosses;
        {
            std::lock_guard<std::mutex> lock(mutex);
            uint32 const now=WorldTimer::getMSTime();
            if (!loaded || WorldTimer::getMSTimeDiff(checked,now)>=5000)
            {
                loaded=true; checked=now;
                // 规则表在代码里（EncounterSpreadPolicy.h → AbilityRules()）：每 5s 重建同一集合，
                // 语义与原 DB 行（category='add_focus' AND generic_handling='adds_then_boss_ground_only'）等价。
                entries.clear();
                size_t ruleCount=0;
                ai::spread::AbilityRule const* rules=ai::spread::AbilityRules(ruleCount);
                for (size_t i=0;i<ruleCount;++i)
                {
                    ai::spread::AbilityRule const& rule=rules[i];
                    if (!ai::spread::HasAbilityKind(rule,ai::spread::AB_ADD_FOCUS)) continue;
                    if (!rule.genericHandling || std::strcmp(rule.genericHandling,"adds_then_boss_ground_only")!=0) continue;
                    if (!rule.bossEntry) continue;
                    entries.insert({rule.mapId,rule.bossEntry});
                }
            }
            for (auto const& e : entries) if (e.first==bot->GetMapId()) bosses.insert(e.second);
        }
        if (bosses.empty()) return nullptr;
        auto& store=bot->GetMap()->GetObjectsStore();
        for (auto i=store.begin<Creature>();i!=store.end<Creature>();++i)
        {
            Creature* boss=i->second;
            if (!boss || !boss->IsAlive() || !boss->IsInWorld() || !boss->IsInCombat() || !bosses.count(boss->GetEntry())) continue;
            for (GroupReference* r=bot->GetGroup()->GetFirstMember();r;r=r->next())
            {
                Player* member=r->getSource();
                if (member && member->IsAlive() && member->IsInWorld() && member->IsInMap(bot)
                    && (boss->GetVictim()==member || boss->getThreatManager().getThreat(member)>0)) return boss;
            }
        }
        return nullptr;
    }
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
            if (it!=rules.end()) rule=it->second;
        }
        size_t combatCount=0;
        auto const* combat=ai::spread::CombatRules(combatCount);
        for (size_t i=0;i<combatCount;++i)
            if (combat[i].mapId==add->GetMapId() && combat[i].priorityAdd==add->GetEntry())
                rule={combat[i].entry,combat[i].addRadius};
        if (!rule.anchor) return match;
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
