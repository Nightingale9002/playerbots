#pragma once

#include "Entities/ObjectGuid.h"
#include "Server/WorldPacket.h"
#include <atomic>

class Player;

namespace ai
{
    class Event
	{
	public:
        Event(Event const& other)
        {
            source = other.source;
            param = other.param;
            packet = other.packet;
            owner = other.owner;
            pullAssignee = other.pullAssignee;
            pullTarget = other.pullTarget;
            pullTargetSet = other.pullTargetSet;
            commandId = other.commandId;
            commandPart = other.commandPart;
        }
        Event() {}
        Event(std::string source) : source(source) {}
        Event(std::string source, std::string param, Player* owner = NULL) : source(source), param(param), owner(owner) {}
        Event(std::string source, WorldPacket &packet, Player* owner = NULL) : source(source), packet(packet), owner(owner) {}
        Event(std::string source, ObjectGuid object, Player* owner = NULL) : source(source), owner(owner) { packet << object; }
        virtual ~Event() {}

	public:
        std::string getSource() const { return source; }
        std::string getParam() { return param; }
        WorldPacket& getPacket() { return packet; }
        ObjectGuid getObject();
        Player* getOwner() { return owner; }
        ObjectGuid getPullAssignee() const { return pullAssignee; }
        ObjectGuid getPullTarget() const { return pullTarget; }
        static uint64 NextCommandId()
        {
            static std::atomic<uint64> next{0};
            return ++next;
        }
        uint64 getCommandId() { if (!commandId) commandId = NextCommandId(); return commandId; }
        uint32 getCommandPart() const { return commandPart; }
        void SetCommandIdentity(uint64 id, uint32 part = 0) { commandId = id; commandPart = part; }
        bool hasPullTarget() const { return pullTargetSet; }
        void SetPullTarget(ObjectGuid target) { pullTarget = target; pullTargetSet = true; }
        void SetPullAssignment(ObjectGuid tank, ObjectGuid target) { pullAssignee = tank; SetPullTarget(target); }
        bool operator! () const { return source.empty(); }

    protected:
        std::string source;
        std::string param;
        WorldPacket packet;
        Player* owner = nullptr;
        ObjectGuid pullAssignee, pullTarget;
        bool pullTargetSet = false;
        uint64 commandId = 0;
        uint32 commandPart = 0;
	};
}
