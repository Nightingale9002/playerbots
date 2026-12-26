#pragma once
#include <vector>

class Player;
class PlayerbotAI;
class Unit;

namespace ai::alar
{
    bool Tick(PlayerbotAI* ai);
    bool OwnsPost(Player* bot);
    bool TankTargets(Player* bot, std::vector<Unit*>& targets, Unit*& handoff);
    bool AllowsTarget(Player* bot, Unit* target);
    bool Priority(Player* bot, Unit* target);
}
