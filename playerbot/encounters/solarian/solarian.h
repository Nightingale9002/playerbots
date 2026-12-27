#pragma once
#include <vector>

class Aura;
class Player;
class PlayerbotAI;
class Unit;

namespace ai::solarian
{
    bool ArcaneGearFor(Player* bot);
    bool OwnsPost(Player* bot);
    bool Tick(PlayerbotAI* ai);
    Player* SoakPatient(Player* bot);
    bool AllowsTarget(Unit const* target);
    bool IsWave(Unit const* target);
    bool TankTargets(Player* bot, std::vector<Unit*>& targets);
    Unit* DamageFocus(Player* bot);
    Aura* MissilePulse(Unit* patient);
    bool FreeDamage(Player* bot, Unit* target);
    bool VoidPhase(Player* bot);
}
