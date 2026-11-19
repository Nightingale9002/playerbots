#pragma once
#include "playerbot/SpreadGeometry.h"

// Formation and support requirements belong to an encounter policy. The solver,
// candidate admission and movement gates do not identify individual bosses.
//
// Role bits follow the spread-rule schema (partypos::Role): 0 tank, 1 melee,
// 2 mid, 3 ranged, 4 healer. A mask of 0 means "no such requirement", so the
// default LayoutPolicy leaves every existing encounter rule unchanged.
namespace ai { namespace spread {
    struct LayoutPolicy
    {
        unsigned innerRoleMask=0;      // roles placed on the inner ring
        unsigned innerCapacity=0;      // maximum inner roster; 0 disables the ring
        unsigned controlledRoleMask=0; // roles the shared assignment controls
        unsigned magicProviderMask=0;  // roles that must supply dispel coverage
        bool unified=false;            // one solve covers inner and outer members
        bool overflowOnly=false;       // normal n seats first; surplus may share
        bool IsInner(unsigned role) const { return innerRoleMask&(1u<<role); }
        bool RequiresMagicCoverage() const { return magicProviderMask!=0; }
        bool operator==(LayoutPolicy const& p) const
        {
            return innerRoleMask==p.innerRoleMask && innerCapacity==p.innerCapacity
                && controlledRoleMask==p.controlledRoleMask && magicProviderMask==p.magicProviderMask
                && unified==p.unified && overflowOnly==p.overflowOnly;
        }
    };
    inline LayoutPolicy SplitMeleeRing(unsigned capacity, unsigned providers)
    {
        LayoutPolicy p;
        p.innerRoleMask=3u; // tank and melee
        p.innerCapacity=capacity;p.controlledRoleMask=31u;
        p.magicProviderMask=providers;p.unified=true;p.overflowOnly=true;
        return p;
    }
    // Roster predicates are pure: roles only, no map, player or configuration
    // access. The split planner and its offline tests share exactly these counts,
    // so an inner overflow or a missing magic provider cannot be papered over by
    // treating the combined roster as one capacity.
    inline unsigned CountRoleMask(std::vector<unsigned> const& roles,unsigned mask)
    {
        unsigned count=0;
        for(unsigned role:roles)
            if(mask&(1u<<role))++count;
        return count;
    }
    inline unsigned CountInner(std::vector<unsigned> const& roles,LayoutPolicy const& p)
    {
        return CountRoleMask(roles,p.innerRoleMask);
    }
    inline unsigned CountOuter(std::vector<unsigned> const& roles,LayoutPolicy const& p)
    {
        return CountRoleMask(roles,~p.innerRoleMask);
    }
    inline bool InnerRosterWithin(std::vector<unsigned> const& roles,LayoutPolicy const& p)
    {
        return !p.innerRoleMask || CountInner(roles,p)<=p.innerCapacity;
    }
    inline bool MagicProvidersPresent(std::vector<unsigned> const& roles,LayoutPolicy const& p)
    {
        return !p.RequiresMagicCoverage() || CountRoleMask(roles,p.magicProviderMask)>0;
    }
    inline unsigned EncounterBudget(unsigned map,unsigned entry,unsigned configured)
    {
        return map==532 && (entry==16457 || entry==15691)?std::min(configured,20000u):configured;
    }
    inline LayoutPolicy EncounterLayout(unsigned map,unsigned entry)
    {
        // Explicit binding is the only boss identity in the planning layer.
        // 16457 keeps the original tank+2 melee inner ring and all-healer healing
        // edges; 16u (healer) is the only magic provider today, and a future
        // binding may add roles without touching the solver or movement gates.
        if(map==532 && entry==16457)return SplitMeleeRing(3,16u);
        if(map==532 && entry==15691){LayoutPolicy p;p.overflowOnly=true;return p;}
        return {};
    }
} }
