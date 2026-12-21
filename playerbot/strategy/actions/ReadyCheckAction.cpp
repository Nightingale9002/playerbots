
#include "playerbot/playerbot.h"
#include "ReadyCheckAction.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/ServerFacade.h"
#include "playerbot/EncounterGroupRuntime.h"
#include "Groups/Group.h"
#include "Maps/Map.h"

using namespace ai;

class ReadyChecker
{
public:
    virtual bool Check(Player* requester, PlayerbotAI *ai, AiObjectContext* context) = 0;
    virtual std::string GetName() = 0;
    virtual bool PrintAlways() { return true; }

    static std::list<ReadyChecker*> checkers;
};

std::list<ReadyChecker*> ReadyChecker::checkers;

class DistanceChecker : public ReadyChecker
{
public:
    bool Check(Player* requester, PlayerbotAI *ai, AiObjectContext* context) override
    {
        Player* bot = ai->GetBot();
        if (requester)
        {
            bool distance = sServerFacade.GetDistance2d(bot, requester) <= sPlayerbotAIConfig.sightDistance;
            if (!distance && !encountergroup::AtAssignedPost(bot, requester))
            {
                return false;
            }
        }

        return true;
    }

    virtual bool PrintAlways() override { return false; }
    virtual std::string GetName() override { return "Far away"; }
};

class HunterChecker : public ReadyChecker
{
public:
    bool Check(Player* requester, PlayerbotAI *ai, AiObjectContext* context) override
    {
        Player* bot = ai->GetBot();
        if (bot->getClass() == CLASS_HUNTER)
        {
            if (!bot->GetUInt32Value(PLAYER_AMMO_ID))
            {
                ai->TellError(requester, "Out of ammo!");
                return false;
            }

            if (!bot->GetPet())
            {
                ai->TellError(requester, "No pet!");
                return false;
            }

            if (bot->GetPet()->GetHappinessState() == UNHAPPY)
            {
                ai->TellError(requester, "Pet is unhappy!");
                return false;
            }
        }

        return true;
    }

    virtual bool PrintAlways() override { return false; }
    virtual std::string GetName() override { return "Far away"; }
};


bool ReadyCheckAction::Execute(Event& event)
{
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
    WorldPacket p = event.getPacket();
    ObjectGuid player;
    p.rpos(0);
    if (!p.empty())
    {
        p >> player;
        if (player == bot->GetObjectGuid())
            return false;
    }

    ReadyCheck(requester);
    return true;
}

bool ReadyCheckAction::ReplyToRequest(ObjectGuid requester)
{
    Group const* group = bot->GetGroup();
    if (!group || requester == bot->GetObjectGuid() || !group->IsMember(requester))
        return false;
    ReadyCheck(GetMaster());
    return true;
}

bool ReadyCheckAction::ReadyCheck(Player* requester)
{
    if (ReadyChecker::checkers.empty())
    {
        ReadyChecker::checkers.push_back(new DistanceChecker());
        ReadyChecker::checkers.push_back(new HunterChecker());
    }

    bool result = encountergroup::ReadyForCheck(bot);
    for (std::list<ReadyChecker*>::iterator i = ReadyChecker::checkers.begin(); i != ReadyChecker::checkers.end(); ++i)
    {
        ReadyChecker* checker = *i;
        bool ok = checker->Check(requester, ai, context);
        result = result && ok;
    }

    return SendReply(result);
}

bool ReadyCheckAction::ReplyToRaidPreparation(Player* requester, bool ready)
{
    return ready ? ReadyCheck(requester) : SendReply(false);
}

bool ReadyCheckAction::SendReply(bool result)
{
    WorldPacket packet(MSG_RAID_READY_CHECK);
    packet << uint8(result ? 1 : 0);
    bot->GetSession()->HandleRaidReadyCheckOpcode(packet);

    ai->ChangeStrategy("-ready check", BotState::BOT_STATE_NON_COMBAT);

    return result;
}

bool FinishReadyCheckAction::Execute(Event& event)
{
    if (bot->GetMap()->IsRaid() && bot->GetMap()->GetMaxPlayers() == 25)
        return false; // The native finish packet is handled by PlayerbotAI.
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
    ReadyCheck(requester);
    return true;
}
