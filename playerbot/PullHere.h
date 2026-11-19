#pragma once
#include "playerbot/SpreadGeometry.h"
#include <map>
#include <mutex>

// Boss fight point: one fixed coordinate per boss, stored in
// ai_playerbot_boss_point and written by the `pullhere` console command.
// The tank drags the boss onto it after the pull and every standing rule is
// measured from that point, never from the boss's live position.
//
// A boss without a row fights normally: the encounter layout is not applied, so
// in-place spread falls back to the hexagonal ground packing.
namespace ai { namespace spread {
    struct BossPointKey
    {
        uint32 map=0,entry=0;
        bool operator<(BossPointKey const& o) const
        {
            return map!=o.map ? map<o.map : entry<o.entry;
        }
    };
    inline std::map<BossPointKey,Point>& BossPointCache()
    {
        static std::map<BossPointKey,Point> points;
        return points;
    }
    inline std::mutex& BossPointMutex()
    {
        static std::mutex m;
        return m;
    }
    // Replaces the whole cache from the database snapshot read by the caller.
    inline void ReplaceBossPoints(std::map<BossPointKey,Point> const& points)
    {
        std::lock_guard<std::mutex> lock(BossPointMutex());
        BossPointCache()=points;
    }
    inline void SetBossPoint(uint32 map,uint32 entry,Point const& p)
    {
        std::lock_guard<std::mutex> lock(BossPointMutex());
        BossPointCache()[BossPointKey{map,entry}]=p;
    }
    inline bool BossPoint(uint32 map,uint32 entry,Point& out)
    {
        std::lock_guard<std::mutex> lock(BossPointMutex());
        auto const found=BossPointCache().find(BossPointKey{map,entry});
        if(found==BossPointCache().end())return false;
        out=found->second;
        return true;
    }
    inline std::size_t BossPointCount()
    {
        std::lock_guard<std::mutex> lock(BossPointMutex());
        return BossPointCache().size();
    }
} }
