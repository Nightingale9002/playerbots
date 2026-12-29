#pragma once
#include <list>

class Player;
class PlayerbotAI;
class WorldPacket;
class Unit;
namespace ai::spread { struct Point; }
namespace ai { struct HazardPosition; }

namespace ai::void_reaver
{
    bool IsReaver(Unit const* target);
    spread::Point OpeningPost(Player* member, Unit* boss);
    void PositionRaid(PlayerbotAI* ai);
    Unit* SharedBoss(Player* bot);
    Player* TankPatient(Player* healer);
    bool TankCeiling(Player* bot, Unit* target, float& threat);
    bool Pounding(Unit* patient, unsigned withinMs);
    void Forget(PlayerbotAI* owner);
    void ObserveLaunch(Player* bot, WorldPacket const& packet);
    void AppendHazards(Player* bot, std::list<HazardPosition>& hazards);
}
