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
    std::map<std::pair<uint32,uint32>,Profile> Profiles();
} }
