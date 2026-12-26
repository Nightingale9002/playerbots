#pragma once
#include <list>

class Player;
class PlayerbotAI;
class WorldPacket;
namespace ai { struct HazardPosition; }

namespace ai::void_reaver
{
    void Forget(PlayerbotAI* owner);
    void ObserveLaunch(Player* bot, WorldPacket const& packet);
    void AppendHazards(Player* bot, std::list<HazardPosition>& hazards);
}
