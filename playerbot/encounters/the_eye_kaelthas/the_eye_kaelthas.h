#pragma once

class Player;
class PlayerbotAI;
class Unit;
class WorldPacket;

namespace ai::the_eye_kaelthas
{
    void Observe(Player* bot, WorldPacket const& packet);
    void Forget(PlayerbotAI* owner);
    bool Priority(Player* bot, Unit* target);
}
