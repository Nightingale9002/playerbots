#pragma once

class Player;
class PlayerbotAI;
class Unit;
namespace ai::encountercombat { struct WavePost; }

namespace ai::hyjal
{
    bool Invader(Player* bot, Unit* enemy);
    Player* SlowMage(Player* bot);
    bool ReadyToClear(Player* bot, Unit* enemy);
    bool Preparing(Player* bot);
    bool Defend(PlayerbotAI* ai, encountercombat::WavePost& post);
}
