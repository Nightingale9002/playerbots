#pragma once
#include <vector>

class Player;
class PlayerbotAI;
class Unit;
namespace ai::encountercombat { struct WavePost; }

namespace ai::hyjal
{
    bool Invader(Player* bot, Unit* enemy);
    Player* SlowMage(Player* bot);
    bool HoldingGate(Player* bot);
    bool Approach(PlayerbotAI* ai);
    Player* Owner(Player* bot, Unit* enemy, bool* canAssist = nullptr);
    bool TankTargets(Player* bot, std::vector<Unit*>& targets);
    bool Preparing(Player* bot);
    bool Defend(PlayerbotAI* ai, encountercombat::WavePost& post);
}
