#pragma once
#include "playerbot/strategy/Value.h"
#include "playerbot/TravelNode.h"
#include "playerbot/HazardModel.h"

namespace ai
{
    class LastMovement
    {
    public:
        LastMovement()
        {
            clear();
        }

        LastMovement(LastMovement& other)
        {
            taxiNodes = other.taxiNodes;
            taxiMaster = other.taxiMaster;
            lastFollow = other.lastFollow;
            lastAreaTrigger = other.lastAreaTrigger;
            lastTransportEntry = other.lastTransportEntry;
            lastPath = other.lastPath;
            lastMoveShort = other.lastMoveShort;
            nextTeleport = other.nextTeleport;
            aiFleeSpline = other.aiFleeSpline;
            aiFleeTarget = other.aiFleeTarget;
            aiFleeOrigin = other.aiFleeOrigin;
            aiFleeInstance = other.aiFleeInstance;
            aiFleeOriginSet = other.aiFleeOriginSet;
            hazardEscapeSpline = other.hazardEscapeSpline;
            hazardEscapeAuraSource = other.hazardEscapeAuraSource;
            hazardEscapeAuraSpell = other.hazardEscapeAuraSpell;
            hazardEscapeKind = other.hazardEscapeKind;
            moveEvent = Event();
        }

        void clear()
        {
            lastPath.clear();
            lastFollow = NULL;
            lastAreaTrigger = 0;
            lastTransportEntry = 0;
            lastFlee = 0;
            aiFleeSpline = 0;
            aiFleeTarget.Clear();
            aiFleeOrigin = WorldPosition();
            aiFleeInstance = 0;
            aiFleeOriginSet = false;
            lastMoveShort = WorldPosition();
            nextTeleport = 0;
            hazardEscapeSpline = 0;
            hazardEscapeAuraSource.Clear();
            hazardEscapeAuraSpell = 0;
            hazardEscapeKind = hazard::HazardKind::SelfAuraAoe;
            moveEvent = Event();
        }

        void Set(Unit* lastFollow)
        {
            setPath(TravelPath());
            this->lastFollow = lastFollow;
        }

        void setPath(TravelPath path) { lastPath = path; }
    public:
        std::vector<uint32> taxiNodes;
        ObjectGuid taxiMaster;
        Unit* lastFollow;
        uint32 lastAreaTrigger;
        uint32 lastTransportEntry;
        time_t lastFlee;
        uint32 aiFleeSpline;
        ObjectGuid aiFleeTarget;
        // A tankless automatic escape keeps its first combat origin. Recentring
        // on each new destination or pursuing enemy would recreate endless kiting.
        WorldPosition aiFleeOrigin;
        uint32 aiFleeInstance;
        bool aiFleeOriginSet;
        TravelPath lastPath;
        WorldPosition lastMoveShort;
        time_t nextTeleport;
        uint32 hazardEscapeSpline;
        ObjectGuid hazardEscapeAuraSource;
        uint32 hazardEscapeAuraSpell;
        hazard::HazardKind hazardEscapeKind;
        Event moveEvent;
    };

    class LastMovementValue : public ManualSetValue<LastMovement&>
    {
    public:
        LastMovementValue(PlayerbotAI* ai) : ManualSetValue<LastMovement&>(ai, data) {}
    private:
        LastMovement data = LastMovement();
    };

    class StayTimeValue : public ManualSetValue<time_t>
    {
    public:
        StayTimeValue(PlayerbotAI* ai) : ManualSetValue<time_t>(ai, 0) {}
    };

    class LastLongMoveValue : public CalculatedValue<WorldPosition>
    {
    public:
        LastLongMoveValue(PlayerbotAI* ai) : CalculatedValue<WorldPosition>(ai, "last long move", 30) {}

        WorldPosition Calculate() override;
    };


    class HomeBindValue : public CalculatedValue<WorldPosition>
    {
    public:
        HomeBindValue(PlayerbotAI* ai) : CalculatedValue<WorldPosition>(ai, "home bind", 30) {}

        WorldPosition Calculate() override;

        virtual std::string Format() override;
    };
}
