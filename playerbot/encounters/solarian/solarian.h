#pragma once
#include <vector>
#include <string>
#include <utility>

class Aura;
class Player;
class PlayerbotAI;
class Unit;

namespace ai::solarian
{
    std::pair<unsigned,unsigned> ChooseReceivers(Player* scope);
    bool WearingArcaneSet(Player* bot);
    std::string ReadyBrief(Player* scope);
    bool ArcaneGearFor(Player* bot);
    bool OwnsPost(Player* bot);
    bool Tick(PlayerbotAI* ai);
    Player* SoakPatient(Player* bot);
    bool AllowsTarget(Unit const* target);
    bool ClearAgent(Player* bot, Unit* target);
    bool IsWave(Unit const* target);
    Player* AssignedTank(Player* bot, Unit* target);
    bool TankTargets(Player* bot, std::vector<Unit*>& targets);
    Unit* DamageFocus(Player* bot);
    Aura* MissilePulse(Unit* patient);
    bool FreeDamage(Player* bot, Unit* target);
    bool VoidPhase(Player* bot);
}
