#pragma once
#include <vector>

class Player;
class Unit;

namespace ai::solarian
{
    bool AllowsTarget(Unit const* target);
    bool IsWave(Unit const* target);
    bool TankTargets(Player* bot, std::vector<Unit*>& targets);
    Unit* DamageFocus(Player* bot);
    bool VoidPhase(Player* bot);
}
