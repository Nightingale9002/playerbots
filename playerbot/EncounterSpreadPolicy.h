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
        bool IsInner(unsigned role) const { return innerRoleMask&(1u<<role); }
        bool RequiresMagicCoverage() const { return magicProviderMask!=0; }
        bool operator==(LayoutPolicy const& p) const
        {
            return innerRoleMask==p.innerRoleMask && innerCapacity==p.innerCapacity
                && controlledRoleMask==p.controlledRoleMask && magicProviderMask==p.magicProviderMask
                && unified==p.unified;
        }
    };
    inline LayoutPolicy SplitMeleeRing(unsigned capacity, unsigned providers)
    {
        LayoutPolicy p;
        p.innerRoleMask=3u; // tank and melee
        p.innerCapacity=capacity;p.controlledRoleMask=31u;
        p.magicProviderMask=providers;p.unified=true;
        return p;
    }
    inline LayoutPolicy EncounterLayout(unsigned map,unsigned entry)
    {
        // Explicit binding is the only boss identity in the planning layer.
        // 16457 keeps the original tank+2 melee inner ring and all-healer healing
        // edges; 16u (healer) is the only magic provider today, and a future
        // binding may add roles without touching the solver or movement gates.
        if(map==532 && entry==16457)return SplitMeleeRing(3,16u);
        return {};
    }
} }
