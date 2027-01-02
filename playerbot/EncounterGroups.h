#pragma once
#include "playerbot/SpreadGeometry.h"
#include <map>
#include <string>
#include <utility>
#include <vector>

// Shared duty data for single-boss and council encounters. The gathering
// point is independent of spread formations and does not define seats.
namespace ai { namespace spread {
    struct EncounterGroupSpec
    {
        uint32 map=0,encounterEntry=0;
        unsigned index=0;
        std::string name;
        Point point;                                  // gather point only
        std::vector<uint32> targets;                  // kill order
        std::vector<std::pair<unsigned,unsigned>> composition; // actual roster, never a quota
        unsigned healers=0;
        // A change in targets, roster or gathering point invalidates the opening plan.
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
    };
    // Playable TBC class IDs.
    inline bool IsPlayerClassId(unsigned classId)
    {
        switch(classId)
        {
            case 1: case 2: case 3: case 4: case 5: case 7: case 8: case 9: case 11: return true;
            default: return false;
        }
    }
} }
