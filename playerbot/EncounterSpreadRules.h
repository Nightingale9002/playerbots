#pragma once
#include "playerbot/playerbot.h"
#include "playerbot/EncounterSpreadPolicy.h"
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
        float tankBearing=0, bossTolerance=2;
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
                && a.arrivalTolerance==c.arrivalTolerance && a.allowCoincident==c.allowCoincident && a.maxCoincident==c.maxCoincident;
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
    // A refresh swaps a fully validated snapshot. Query/schema failures or any
    // invalid active row retain the prior snapshot, and are not interpreted as unbinding.
    inline std::map<std::pair<uint32,uint32>,Profile> Profiles()
    {
        static std::mutex mutex;
        static uint32 checked=0;
        static bool loaded=false;
        static std::map<std::pair<uint32,uint32>,Profile> snapshot;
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
        std::map<std::pair<uint32,uint32>,Profile> next;
        do
        {
            Field* f=rows->Fetch();
            uint32 const map=f[0].GetUInt32(),entry=f[1].GetUInt32();
            if (!entry && !map) continue;
            Profile p;Rule& g=p.geometry;
            std::string const layout=f[2].GetCppString();
            if (layout!="ring" && layout!="local") { sLog.outError("[SPREAD-CONFIG] invalid layout map=%u entry=%u",map,entry);return snapshot; }
            p.local=layout=="local";g.distanceMode=f[3].GetBool();g.angularMode=f[4].GetBool();
            g.radiusMin=f[5].GetFloat();g.radiusMax=f[6].GetFloat();p.preferredRadius=f[7].GetFloat();
            g.separation=f[8].GetFloat();g.bounceDistance=f[9].GetFloat();
            g.coneAngle=f[10].GetFloat()*Pi/180;g.coneRange=f[11].GetFloat();g.maxAffected=f[12].GetUInt32();
            g.pairDistanceMax=f[13].GetFloat();p.moveMask=f[14].GetUInt32();p.countMask=f[15].GetUInt32();
            p.pairLos=f[16].GetBool();g.arrivalTolerance=f[17].GetFloat();p.replanDistance=f[18].GetFloat();
            p.sampleStep=f[19].GetFloat();p.budget=f[20].GetUInt32();
            p.centerSet=f[21].GetBool();p.center={f[22].GetFloat(),f[23].GetFloat(),f[24].GetFloat(),0};
            p.tankBearing=f[25].GetFloat()*Pi/180;p.bossTolerance=f[26].GetFloat();
            p.dpsBossRangeMax=f[27].GetFloat();p.healerMemberRangeMax=f[28].GetFloat();
            if (!ValidProfile(p)) { sLog.outError("[SPREAD-CONFIG] invalid parameters map=%u entry=%u",map,entry);return snapshot; }
            p.layout=EncounterLayout(map,entry);
            g.allowCoincident=p.layout.overflowOnly;g.maxCoincident=std::max(2u,g.maxAffected);
            p.budget=EncounterBudget(map,entry,p.budget);
            if(p.layout.controlledRoleMask)p.moveMask=p.countMask=p.layout.controlledRoleMask;
            next[{map,entry}]=p;
        } while(rows->NextRow());
        snapshot.swap(next);return snapshot;
    }
} }
