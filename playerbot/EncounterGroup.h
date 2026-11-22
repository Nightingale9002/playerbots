#pragma once
#include "playerbot/SpreadGeometry.h"
#include <algorithm>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

// One fighting group of a multi-target encounter.
//
// A group owns exactly one stand anchor, the members that fight from it, the
// healers that cover it, the boss entries it is responsible for, and the order
// in which those entries should die. The single-boss encounters (Maiden,
// Curator) are the degenerate case: one group holding the whole party and one
// target, so nothing about them changes.
//
// Pure data and pure predicates: no Map, Unit, spell or movement access, so the
// release/coverage rules are unit-testable offline.
namespace ai { namespace spread {
    struct EncounterGroup
    {
        std::string name;
        Point anchor;                       // where the group stands and pulls its boss
        std::vector<unsigned> members;      // everyone fighting from this anchor
        std::vector<unsigned> healers;      // subset of members that heal here
        std::vector<unsigned> targets;      // boss entries this group is responsible for
        bool rangedOnly=false;              // group holds its targets at range

        bool Empty() const { return members.empty(); }
        bool Owns(uint32 entry) const
        {
            return std::find(targets.begin(),targets.end(),entry)!=targets.end();
        }
        bool IsHealer(unsigned guid) const
        {
            return std::find(healers.begin(),healers.end(),guid)!=healers.end();
        }
    };

    using EncounterGroupMembership = std::map<unsigned, unsigned>;

    inline bool WithinEncounterGroupRange(Point const& a, Point const& b,
        EncounterGroupMembership const& membership, float arrivalTolerance)
    {
        auto const first = membership.find(a.tag);
        auto const second = membership.find(b.tag);
        return first == membership.end() || second == membership.end() || first->second != second->second
            || Distance(a, b) + 2 * arrivalTolerance <= 35.0f;
    }
    // A group is finished once every boss it owns is dead. An empty target list
    // never finishes on its own: a group without targets is a configuration
    // error, not a completed fight.
    inline bool GroupFinished(EncounterGroup const& group,std::set<uint32> const& deadEntries)
    {
        if(group.targets.empty())return false;
        for(uint32 entry:group.targets)
            if(deadEntries.find(entry)==deadEntries.end())return false;
        return true;
    }
    // Healers whose own group is finished may join another active group. They
    // only count there once they stand at that group's anchor, so this returns
    // the healers still bound to their own group.
    inline std::vector<unsigned> BoundHealers(std::vector<EncounterGroup> const& groups,
        std::set<uint32> const& deadEntries,std::size_t index)
    {
        std::vector<unsigned> out;
        if(index>=groups.size())return out;
        if(GroupFinished(groups[index],deadEntries))return out;
        return groups[index].healers;
    }
    // Coverage is a property of one group: every member must be reachable by at
    // least one healer of that same group. Cross-group coverage is never required
    // because the anchors can be tens of yards apart.
    struct CoverageState
    {
        unsigned uncoveredMembers=0;
        unsigned uncoveredHealers=0;
    };
    inline CoverageState EvaluateCoverage(EncounterGroup const& group,
        std::map<unsigned,Point> const& positions,
        std::function<bool(Point const&,Point const&)> const& healerCovers)
    {
        CoverageState state;
        for(unsigned member:group.members)
        {
            auto const at=positions.find(member);
            if(at==positions.end()){++state.uncoveredMembers;continue;}
            bool covered=false;
            for(unsigned healer:group.healers)
            {
                if(healer==member)continue;
                auto const from=positions.find(healer);
                if(from==positions.end())continue;
                if(healerCovers(from->second,at->second)){covered=true;break;}
            }
            if(!covered)++state.uncoveredMembers;
        }
        // A healer nobody can reach is a wasted slot, not an error: report it so
        // the composition can be adjusted instead of silently passing.
        for(unsigned healer:group.healers)
        {
            auto const from=positions.find(healer);
            if(from==positions.end()){++state.uncoveredHealers;continue;}
            bool reaches=false;
            for(unsigned member:group.members)
            {
                if(member==healer)continue;
                auto const at=positions.find(member);
                if(at==positions.end())continue;
                if(healerCovers(from->second,at->second)){reaches=true;break;}
            }
            if(!reaches)++state.uncoveredHealers;
        }
        return state;
    }
} }
