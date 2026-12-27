#pragma once
#include <vector>

class Aura;
class Player;
class Unit;

namespace ai::solarian
{
    bool AllowsTarget(Unit const* target);
    bool IsWave(Unit const* target);
    bool TankTargets(Player* bot, std::vector<Unit*>& targets);
    Unit* DamageFocus(Player* bot);
    Aura* MissilePulse(Unit* patient);
    bool FreeDamage(Player* bot, Unit* target);
    bool VoidPhase(Player* bot);
}
