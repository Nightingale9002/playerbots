#pragma once
#include "playerbot/playerbot.h"
#include "playerbot/EncounterSpreadPolicy.h"
#include "playerbot/BossPullGeometry.h"
#include "playerbot/EncounterGroups.h"
#include "playerbot/PullHere.h"
#include "Database/DatabaseEnv.h"
#include "Util/Timer.h"
#include <map>
#include <mutex>
#include <string>

namespace ai { namespace spread {
    struct Profile
    {
        Rule geometry;
        LayoutPolicy layout;
        Point center;
        bool centerSet=false;
        uint32 mainTank=0; // live melee tank or the current fixed-formation driver
        float tankBearing=0, bossTolerance=BossCarryTolerance;
        float dpsBossRangeMax=0, healerMemberRangeMax=0;
        bool local=false, pairLos=false;
        float preferredRadius=20, replanDistance=3, sampleStep=2;
        // 200000 is the raised default for shared ground packing. Operator rows
        // keep their own value; ValidProfile only bounds it.
        uint32 moveMask=28, countMask=28, budget=200000;
        bool operator==(Profile const& b) const
        {
            Rule const& a=geometry; Rule const& c=b.geometry;
            return layout==b.layout && centerSet==b.centerSet && center.x==b.center.x && center.y==b.center.y && center.z==b.center.z
                && dpsBossRangeMax==b.dpsBossRangeMax && healerMemberRangeMax==b.healerMemberRangeMax
                && tankBearing==b.tankBearing && bossTolerance==b.bossTolerance && local==b.local && pairLos==b.pairLos && preferredRadius==b.preferredRadius
                && replanDistance==b.replanDistance && sampleStep==b.sampleStep
                && moveMask==b.moveMask && countMask==b.countMask && budget==b.budget
                && a.radiusMin==c.radiusMin && a.radiusMax==c.radiusMax && a.separation==c.separation
                && a.bounceDistance==c.bounceDistance && a.distanceMode==c.distanceMode
                && a.angularMode==c.angularMode && a.coneAngle==c.coneAngle && a.coneRange==c.coneRange
                && a.maxAffected==c.maxAffected && a.pairDistanceMax==c.pairDistanceMax
                && a.arrivalTolerance==c.arrivalTolerance && a.maxOccupants==c.maxOccupants;
        }
    };
    inline bool ValidProfile(Profile const& p)
    {
        return p.centerSet && std::isfinite(p.center.x) && std::isfinite(p.center.y) && std::isfinite(p.center.z)
            && std::isfinite(p.tankBearing) && std::isfinite(p.bossTolerance) && p.bossTolerance>0 && p.bossTolerance<=5
            && ValidRule(p.geometry) && std::isfinite(p.preferredRadius)
            && p.preferredRadius>=p.geometry.radiusMin && p.preferredRadius<=p.geometry.radiusMax
            && std::isfinite(p.replanDistance) && p.replanDistance>0
            && std::isfinite(p.sampleStep) && p.sampleStep>=0.5f && p.sampleStep<=5
            && p.geometry.radiusMax<=100 && p.moveMask && !(p.moveMask & ~31u)
            && !(p.countMask & ~31u) && (p.countMask&p.moveMask)==p.moveMask
            && p.budget>=1 && p.budget<=1000000
            && std::isfinite(p.dpsBossRangeMax) && p.dpsBossRangeMax>=0 && p.dpsBossRangeMax<=100
            && std::isfinite(p.healerMemberRangeMax) && p.healerMemberRangeMax>=0 && p.healerMemberRangeMax<=100
            && (!p.local || (p.geometry.pairDistanceMax>0 && p.pairLos) || p.healerMemberRangeMax>0);
    }
    // Query failures retain the snapshot. Invalid rows retain only their own
    // last valid profile so unrelated encounters still load on the same refresh.
    inline std::map<std::pair<uint32,uint32>,Profile> Profiles()
    {
        static std::mutex mutex;
        static uint32 checked=0;
        static bool loaded=false;
        // Akil'zon uses Maiden's fixed inner/outer seats on the native platform.
        static Profile const akilzon = []
        {
            Profile p;
            p.center = {376.353f, 1407.340f, 75.531f};
            p.centerSet = true;
            p.layout = SplitMeleeRing(3, 0);
            p.layout.outerSlots = 8;
            p.layout.outerRadius = 18.0f;
            p.geometry.arrivalTolerance = 0.5f;
            p.geometry.maxOccupants = 1;
            p.moveMask = p.countMask = 31u;
            return p;
        }();
        static std::map<std::pair<uint32,uint32>,Profile> snapshot{{{568, 23574}, akilzon}};
        std::lock_guard<std::mutex> lock(mutex);
        uint32 const now=WorldTimer::getMSTime();
        if (loaded && WorldTimer::getMSTimeDiff(checked,now)<5000) return snapshot;
        checked=now;loaded=true;
        // The sentinel preserves the distinction between an empty configuration
        // and a failed query; no live rules is a valid explicit unbinding.
        auto rows=CharacterDatabase.Query(
            "SELECT map,boss_entry,layout,distance_mode,angular_mode,radius_min,radius_max,preferred_radius,"
            "min_separation,bounce_distance,cone_angle_deg,cone_range,max_affected,pair_distance_max,"
            "move_role_mask,count_role_mask,pair_los,arrival_tolerance,replan_distance,sample_step,search_budget,center_set,center_x,center_y,center_z,tank_bearing_deg,boss_tolerance,dps_boss_range_max,healer_member_range_max "
            "FROM ai_playerbot_spread_rule WHERE enabled=1 "
            "UNION ALL SELECT 0,0,'ring',1,0,0,40,20,10,8,0,0,1,0,28,28,0,0.5,3,2,200000,1,0,0,0,0,2,0,0");
        if (!rows) return snapshot;
        // Boss fight points come from ai_playerbot_boss_point and are written by
        // the `pullhere` command. A boss without a row is simply not a positioned
        // encounter: it keeps normal fighting and hexagonal in-place spread.
        std::map<BossPointKey,Point> bossPoints;
        if (auto pointRows=CharacterDatabase.Query("SELECT map,boss_entry,x,y,z FROM ai_playerbot_boss_point"))
        {
            do
            {
                Field* s=pointRows->Fetch();
                Point p;
                p.x=s[2].GetFloat();p.y=s[3].GetFloat();p.z=s[4].GetFloat();
                bossPoints[BossPointKey{s[0].GetUInt32(),s[1].GetUInt32()}]=p;
            } while(pointRows->NextRow());
        }
        ReplaceBossPoints(bossPoints);
        // Encounter groups are cached independently of spread profiles. Combat
        // runtime validates the complete bot roster before acquiring duties.
        // A missing table is an empty set (normal fighting); an
        // invalid or duplicated row is skipped with one error each while the valid
        // rows of the same refresh are kept.
        std::map<EncounterGroupKey,std::vector<EncounterGroupSpec>> encounterGroups;
        if (auto groupRows=CharacterDatabase.Query(
            "SELECT map,encounter_entry,group_index,name,point_x,point_y,point_z,targets,composition,healers "
            "FROM ai_playerbot_encounter_group ORDER BY map,encounter_entry,group_index"))
        {
            do
            {
                Field* f=groupRows->Fetch();
                EncounterGroupSpec spec;
                spec.map=f[0].GetUInt32();spec.encounterEntry=f[1].GetUInt32();
                spec.index=f[2].GetUInt32();spec.name=f[3].GetCppString();
                spec.point={f[4].GetFloat(),f[5].GetFloat(),f[6].GetFloat(),0};
                std::string const targetText=f[7].GetCppString();
                std::string const compositionText=f[8].GetCppString();
                spec.healers=f[9].GetUInt32();
                if (!ParseTargets(targetText,spec.targets) || !ParseComposition(compositionText,spec.composition)
                    || !ValidGroupSpec(spec))
                {
                    sLog.outError("[ENCOUNTER-GROUP] invalid row map=%u encounter=%u index=%u name=%s targets=%s composition=%s healers=%u",
                        spec.map,spec.encounterEntry,spec.index,spec.name.c_str(),targetText.c_str(),compositionText.c_str(),spec.healers);
                    continue;
                }
                std::vector<EncounterGroupSpec>& groups=encounterGroups[EncounterGroupKey{spec.map,spec.encounterEntry}];
                bool duplicate=false;
                for(EncounterGroupSpec const& existing:groups)
                    if(existing.index==spec.index){duplicate=true;break;}
                if (duplicate)
                {
                    sLog.outError("[ENCOUNTER-GROUP] duplicate group index map=%u encounter=%u index=%u",
                        spec.map,spec.encounterEntry,spec.index);
                    continue;
                }
                groups.push_back(std::move(spec));
            } while(groupRows->NextRow());
        }
        // Deterministic order even if the query's ordering is ever changed.
        for (auto& entry:encounterGroups)
            std::stable_sort(entry.second.begin(),entry.second.end(),
                [](EncounterGroupSpec const& a,EncounterGroupSpec const& b){return a.index<b.index;});
        bool const groupsChanged=EncounterGroupSnapshot()!=encounterGroups;
        ReplaceEncounterGroups(encounterGroups);
        if (groupsChanged)
            for (auto const& entry:encounterGroups)
                sLog.outError("[ENCOUNTER-GROUP] map=%u encounter=%u groups=%u",
                    entry.first.first,entry.first.second,unsigned(entry.second.size()));
        std::map<std::pair<uint32,uint32>,Profile> next;
        do
        {
            Field* f=rows->Fetch();
            uint32 const map=f[0].GetUInt32(),entry=f[1].GetUInt32();
            if (!entry && !map) continue;
            auto const key=std::make_pair(map,entry);
            auto const retainProfile=[&]()
            {
                auto const old=snapshot.find(key);
                if(old!=snapshot.end()) next.emplace(key,old->second);
            };
            Profile p;Rule& g=p.geometry;
            std::string const layout=f[2].GetCppString();
            if (layout!="ring" && layout!="local")
            {
                sLog.outError("[SPREAD-CONFIG] invalid layout map=%u entry=%u",map,entry);
                retainProfile();
                continue;
            }
            p.local=layout=="local";g.distanceMode=f[3].GetBool();g.angularMode=f[4].GetBool();
            g.radiusMin=f[5].GetFloat();g.radiusMax=f[6].GetFloat();p.preferredRadius=f[7].GetFloat();
            // [2026-12-10 站长口径] 表里填**实际连锁距离**；代码 +1 作为阈值余量。
            g.separation=f[8].GetFloat()+1.0f;g.bounceDistance=f[9].GetFloat();
            g.coneAngle=f[10].GetFloat()*Pi/180;g.coneRange=f[11].GetFloat();g.maxAffected=f[12].GetUInt32();
            g.pairDistanceMax=f[13].GetFloat();p.moveMask=f[14].GetUInt32();p.countMask=f[15].GetUInt32();
            p.pairLos=f[16].GetBool();g.arrivalTolerance=f[17].GetFloat();p.replanDistance=f[18].GetFloat();
            p.sampleStep=f[19].GetFloat();p.budget=f[20].GetUInt32();
            p.centerSet=f[21].GetBool();p.center={f[22].GetFloat(),f[23].GetFloat(),f[24].GetFloat(),0};
            p.tankBearing=f[25].GetFloat()*Pi/180;p.bossTolerance=f[26].GetFloat();
            p.dpsBossRangeMax=f[27].GetFloat();p.healerMemberRangeMax=f[28].GetFloat();
            // The fight point, when present, is the formation centre.
            auto const point=bossPoints.find(BossPointKey{map,entry});
            if (point!=bossPoints.end()) { p.centerSet=true;p.center=point->second; }
            if (!ValidProfile(p))
            {
                sLog.outError("[SPREAD-CONFIG] invalid parameters map=%u entry=%u",map,entry);
                retainProfile();
                continue;
            }
            p.layout=EncounterLayout(map,entry);
            if (p.layout.slotFirst)
            {
                if (point==bossPoints.end())
                {
                    // No fight point: no forced formation, normal fighting.
                    p.layout=LayoutPolicy();
                    sLog.outDetail("[SPREAD-CONFIG] boss point missing, normal fighting map=%u entry=%u",map,entry);
                }
                else
                    g.separation=BossSlotSeparation;
            }
            g.maxOccupants=p.layout.slotFirst?p.layout.maxOccupants:1u;
            if(p.layout.liveMelee)
            {
                g.distanceMode=true;
                g.maxOccupants=2;
                g.bounceDistance=std::max(g.bounceDistance,AstralFlareJumpDistance);
                g.separation=std::max(g.separation,g.bounceDistance+1.05f);
            }
            p.budget=EncounterBudget(map,entry,p.budget);
            if(p.layout.controlledRoleMask)p.moveMask=p.countMask=p.layout.controlledRoleMask;
            next[key]=p;
        } while(rows->NextRow());

        // Kargath shares the Curator seat solver around the prescribed fight point.
        // Arena movement puts the tank opposite the reinforcement corridor.
        Profile kargath;
        kargath.center = {ai::kargath::BossX, ai::kargath::BossY, ai::kargath::BossZ};
        kargath.centerSet = true;
        kargath.tankBearing = ai::kargath::TankBearing;
        kargath.geometry.distanceMode = true;
        kargath.geometry.radiusMin = 10.0f;
        kargath.geometry.radiusMax = 20.0f;
        kargath.geometry.separation = 7.0f;
        kargath.geometry.pairDistanceMax = 35.0f;
        kargath.moveMask = 30u;
        kargath.countMask = 31u;
        kargath.layout.unified = true;
        kargath.layout.liveMelee = true;
        kargath.layout.innerRoleMask = 3u;
        next[{540, 16808}] = kargath;
        next[{568, 23574}] = akilzon;
        snapshot.swap(next);return snapshot;
    }
} }
