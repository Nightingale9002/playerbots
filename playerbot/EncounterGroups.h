#pragma once
#include "playerbot/SpreadGeometry.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cctype>
#include <map>
#include <queue>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

// Encounter groups: the data layer only.
//
// One encounter (a leader boss such as Maulgar) can be fought by several groups,
// each with its own gather point, required class composition, healer count and the
// boss entries it owns in kill order. A group is NOT a formation: the point says
// only where that group walks, and no seat, slot, ring or packing is derived from
// it. EncounterSpread uses group membership to check proximity between planned
// positions. Its formation still comes from the encounter's spread profile.
//
// Everything here is pure data and pure predicates - no Map, Unit, spell or
// movement access - so parsing and the deterministic auto-assignment are testable
// offline. The database read lives in EncounterSpreadRules.h and fills the cache
// below.
namespace ai { namespace spread {
    struct EncounterGroupSpec
    {
        uint32 map=0,encounterEntry=0;
        unsigned index=0;
        std::string name;
        Point point;                                  // gather point only
        std::vector<uint32> targets;                  // kill order
        std::vector<std::pair<unsigned,unsigned>> composition; // class id -> count
        unsigned healers=0;
        // Equality is what lets the loader detect a changed snapshot. Point has no
        // operator== of its own, so compare the three coordinates explicitly.
        bool operator==(EncounterGroupSpec const& other) const
        {
            return map==other.map && encounterEntry==other.encounterEntry && index==other.index
                && name==other.name
                && point.x==other.point.x && point.y==other.point.y && point.z==other.point.z
                && targets==other.targets && composition==other.composition
                && healers==other.healers;
        }
        bool operator!=(EncounterGroupSpec const& other) const { return !(*this==other); }
    };
    // One potential group member as the caller knows it: guid, client class id and
    // whether the player is healer-specced right now.
    struct GroupMember
    {
        unsigned guid=0;
        unsigned classId=0;
        bool healer=false;
        bool tank=false;
    };
    struct GroupAssignment
    {
        std::vector<std::vector<unsigned>> membersPerGroup; // parallel to specs
        std::vector<unsigned> unassigned;                   // left over
        bool complete=true;                                 // every spec filled exactly
    };
    // Client class ids a player can actually have on this server. 6 (death knight)
    // and 10 do not exist in the TBC client; rogue (4) does, even though no seed
    // composition uses one yet.
    inline bool IsPlayerClassId(unsigned classId)
    {
        switch(classId)
        {
            case 1: case 2: case 3: case 4: case 5: case 7: case 8: case 9: case 11: return true;
            default: return false;
        }
    }
    inline std::string TrimGroupText(std::string const& text)
    {
        std::size_t begin=0,end=text.size();
        while(begin<end && std::isspace(static_cast<unsigned char>(text[begin])))++begin;
        while(end>begin && std::isspace(static_cast<unsigned char>(text[end-1])))--end;
        return text.substr(begin,end-begin);
    }
    // Strict unsigned parse: digits only, at least one, no sign, no overflow.
    inline bool ParseGroupUnsigned(std::string const& text,unsigned& value)
    {
        if(text.empty())return false;
        unsigned long long parsed=0;
        for(char c:text)
        {
            if(c<'0' || c>'9')return false;
            parsed=parsed*10ull+static_cast<unsigned long long>(c-'0');
            if(parsed>0xffffffffull)return false;
        }
        value=static_cast<unsigned>(parsed);
        return true;
    }
    // `class_id:count` pairs, comma separated. Strict: at least one pair, positive
    // counts, exactly one colon per pair, no empty pair, no trailing comma, no
    // garbage. Surrounding whitespace around a pair or a number is tolerated
    // because the column is operator-edited; anything else is rejected.
    inline bool ParseComposition(std::string const& text,
        std::vector<std::pair<unsigned,unsigned>>& out)
    {
        std::vector<std::pair<unsigned,unsigned>> parsed;
        std::size_t begin=0;
        while(begin<=text.size())
        {
            std::size_t const comma=text.find(',',begin);
            std::string const token=TrimGroupText(text.substr(begin,
                comma==std::string::npos?std::string::npos:comma-begin));
            if(token.empty())return false;
            std::size_t const colon=token.find(':');
            if(colon==std::string::npos || token.find(':',colon+1)!=std::string::npos)return false;
            unsigned classId=0,count=0;
            if(!ParseGroupUnsigned(TrimGroupText(token.substr(0,colon)),classId) || !classId)return false;
            if(!ParseGroupUnsigned(TrimGroupText(token.substr(colon+1)),count) || !count)return false;
            parsed.push_back({classId,count});
            if(comma==std::string::npos)break;
            begin=comma+1;
        }
        if(parsed.empty())return false;
        out=std::move(parsed);
        return true;
    }
    // Comma separated boss entries. Same strictness as ParseComposition: at least
    // one entry, positive ids, no empty item, no trailing comma.
    inline bool ParseTargets(std::string const& text,std::vector<uint32>& out)
    {
        std::vector<uint32> parsed;
        std::size_t begin=0;
        while(begin<=text.size())
        {
            std::size_t const comma=text.find(',',begin);
            std::string const token=TrimGroupText(text.substr(begin,
                comma==std::string::npos?std::string::npos:comma-begin));
            unsigned value=0;
            if(!ParseGroupUnsigned(token,value) || !value)return false;
            parsed.push_back(static_cast<uint32>(value));
            if(comma==std::string::npos)break;
            begin=comma+1;
        }
        if(parsed.empty())return false;
        out=std::move(parsed);
        return true;
    }
    // A spec is usable only if every field can actually be matched: a real map and
    // leader, a gather point that exists, at least one owned boss with no repeats
    // (a kill order cannot contain the same entry twice), a composition of real
    // classes with positive counts and no repeated class, and no more required
    // healer slots than composed members. A group may not exceed a 40-player raid.
    inline bool ValidGroupSpec(EncounterGroupSpec const& spec)
    {
        if(!spec.map || !spec.encounterEntry || spec.index>255)return false;
        if(spec.name.empty() || spec.name.size()>32)return false;
        if(!std::isfinite(spec.point.x) || !std::isfinite(spec.point.y) || !std::isfinite(spec.point.z))return false;
        if(spec.targets.empty())return false;
        for(std::size_t i=0;i<spec.targets.size();++i)
        {
            if(!spec.targets[i])return false;
            for(std::size_t j=0;j<i;++j)
                if(spec.targets[i]==spec.targets[j])return false;
        }
        if(spec.composition.empty())return false;
        unsigned total=0;
        for(std::size_t i=0;i<spec.composition.size();++i)
        {
            unsigned const classId=spec.composition[i].first;
            unsigned const count=spec.composition[i].second;
            if(!IsPlayerClassId(classId) || !count || count>40)return false;
            for(std::size_t j=0;j<i;++j)
                if(spec.composition[i].first==spec.composition[j].first)return false;
            total+=count;
            if(total>40)return false;
        }
        return spec.healers<=total;
    }
    // Solve healer quotas across ALL groups before choosing individual guids.
    // Lower-bounded circulation prevents a locally valid choice from consuming
    // the only healer/non-healer needed by a later group. No role substitution.
    // Tanks are selected before same-class DPS, then guid order breaks ties.
    inline GroupAssignment AssignByComposition(std::vector<EncounterGroupSpec> const& specs,
        std::vector<GroupMember> const& roster)
    {
        GroupAssignment out;
        out.membersPerGroup.assign(specs.size(),std::vector<unsigned>());
        auto fail=[&]() {
            out.complete=false;
            for(auto const& member:roster)out.unassigned.push_back(member.guid);
            return out;
        };
        if(specs.size()>40 || roster.size()>40)return fail();
        unsigned heal[12]={},other[12]={},demand[12]={},total=0;
        std::vector<unsigned> guids;
        for(auto const& member:roster)
        {
            if(!member.guid || !IsPlayerClassId(member.classId)
                || std::find(guids.begin(),guids.end(),member.guid)!=guids.end())return fail();
            guids.push_back(member.guid);
            ++(member.healer?heal[member.classId]:other[member.classId]);
        }
        for(auto const& spec:specs)
        {
            if(!ValidGroupSpec(spec))return fail();
            for(auto const& requirement:spec.composition)
            { demand[requirement.first]+=requirement.second;total+=requirement.second; }
        }
        if(total>40)return fail();
        for(unsigned c=1;c<12;++c)if(demand[c]>heal[c]+other[c])return fail();

        unsigned const source=0,firstGroup=13,sink=firstGroup+specs.size(),superSource=sink+1,
            superSink=sink+2,nodes=sink+3;
        std::vector<std::vector<int>> cap(nodes,std::vector<int>(nodes)),initial=cap;
        std::vector<int> balance(nodes);
        auto edge=[&](unsigned a,unsigned b,unsigned lower,unsigned upper) {
            cap[a][b]=int(upper-lower);balance[a]-=int(lower);balance[b]+=int(lower);
        };
        for(unsigned c=1;c<12;++c)
            edge(source,c,demand[c]>other[c]?demand[c]-other[c]:0,std::min(demand[c],heal[c]));
        for(std::size_t g=0;g<specs.size();++g)
        {
            for(auto const& requirement:specs[g].composition)
                edge(requirement.first,firstGroup+g,0,requirement.second);
            edge(firstGroup+g,sink,specs[g].healers,specs[g].healers);
        }
        edge(sink,source,0,40);
        int needed=0;
        for(unsigned i=0;i<=sink;++i)
            if(balance[i]>0){cap[superSource][i]=balance[i];needed+=balance[i];}
            else cap[i][superSink]=-balance[i];
        initial=cap;
        int flow=0;
        for(;;)
        {
            std::vector<int> parent(nodes,-1);parent[superSource]=int(superSource);
            std::queue<unsigned> queue;queue.push(superSource);
            while(!queue.empty() && parent[superSink]<0)
            {
                unsigned const a=queue.front();queue.pop();
                for(unsigned b=0;b<nodes;++b)
                    if(cap[a][b]>0 && parent[b]<0){parent[b]=int(a);queue.push(b);}
            }
            if(parent[superSink]<0)break;
            int amount=40;
            for(unsigned b=superSink;b!=superSource;b=unsigned(parent[b]))
                amount=std::min(amount,cap[parent[b]][b]);
            for(unsigned b=superSink;b!=superSource;b=unsigned(parent[b]))
            { cap[parent[b]][b]-=amount;cap[b][parent[b]]+=amount; }
            flow+=amount;
        }
        if(flow!=needed)return fail();

        std::vector<std::size_t> order(specs.size());
        for(std::size_t i=0;i<order.size();++i)order[i]=i;
        std::stable_sort(order.begin(),order.end(),[&specs](std::size_t a,std::size_t b)
            { return specs[a].index<specs[b].index; });
        std::vector<bool> used(roster.size(),false);
        for(std::size_t group:order)
        {
            EncounterGroupSpec const& spec=specs[group];
            std::vector<unsigned>& members=out.membersPerGroup[group];
            for(auto const& requirement:spec.composition)
            {
                unsigned const healerCount=unsigned(initial[requirement.first][firstGroup+group]
                    -cap[requirement.first][firstGroup+group]);
                for(unsigned n=0;n<requirement.second;++n)
                {
                    bool const wantHealer=n<healerCount;
                    std::size_t pick=roster.size();
                    for(std::size_t i=0;i<roster.size();++i)
                        if(!used[i] && roster[i].classId==requirement.first
                            && roster[i].healer==wantHealer
                            && (pick==roster.size() || roster[i].tank>roster[pick].tank
                                || (roster[i].tank==roster[pick].tank && roster[i].guid<roster[pick].guid)))pick=i;
                    if(pick==roster.size())return fail();
                    used[pick]=true;
                    members.push_back(roster[pick].guid);
                }
            }
        }
        for(std::size_t i=0;i<roster.size();++i)
            if(!used[i])out.unassigned.push_back(roster[i].guid);
        return out;
    }
    // ---------------------------------------------------------------- cache
    // Same pattern as PullHere.h: the database read lives in EncounterSpreadRules.h
    // and replaces the whole cache, readers only ever get a copy.
    using EncounterGroupKey=std::pair<uint32,uint32>; // map, encounter leader entry
    inline std::map<EncounterGroupKey,std::vector<EncounterGroupSpec>>& EncounterGroupCache()
    {
        static std::map<EncounterGroupKey,std::vector<EncounterGroupSpec>> groups;
        return groups;
    }
    inline std::mutex& EncounterGroupMutex()
    {
        static std::mutex mutex;
        return mutex;
    }
    // Replaces the whole cache from the validated database snapshot read by the
    // caller. An empty map is a valid state: no encounter has a group layer and
    // every boss fights normally.
    inline void ReplaceEncounterGroups(std::map<EncounterGroupKey,std::vector<EncounterGroupSpec>> const& groups)
    {
        std::lock_guard<std::mutex> lock(EncounterGroupMutex());
        EncounterGroupCache()=groups;
    }
    // Copy of the whole cache, used by the loader to detect a changed set.
    inline std::map<EncounterGroupKey,std::vector<EncounterGroupSpec>> EncounterGroupSnapshot()
    {
        std::lock_guard<std::mutex> lock(EncounterGroupMutex());
        return EncounterGroupCache();
    }
    // Group specs of one encounter, ordered by group index. An empty list means
    // normal fighting: nothing about that encounter is forced.
    inline std::vector<EncounterGroupSpec> EncounterGroups(uint32 map,uint32 encounterEntry)
    {
        std::lock_guard<std::mutex> lock(EncounterGroupMutex());
        auto const found=EncounterGroupCache().find(EncounterGroupKey{map,encounterEntry});
        if(found==EncounterGroupCache().end())return {};
        return found->second;
    }
} }
