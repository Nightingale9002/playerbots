#pragma once
#include <vector>

class Player;
class PlayerbotAI;
class Unit;

namespace ai::alar
{
    Player* CombatTank(Player* bot, Unit* target);
    Player* OpeningTank(Player* bot, Unit* target);
    bool PreferShadow(Player* bot);
    bool ReadyForCheck(Player* bot, Unit* target, bool move);
    bool WisdomCollector(Player* bot);
    bool HoldConsecration(Player* bot);
    bool RecallPet(Player* bot, Unit* target);
    bool MeleeWindow(Unit* ember);
    Unit* EmberFocus(Player* bot);
    Unit* PetEmber(Player* bot);
    bool Tick(PlayerbotAI* ai);
    bool OwnsPost(Player* bot);
    bool TankTargets(Player* bot, std::vector<Unit*>& targets, Unit*& handoff);
    bool AllowsTarget(Player* bot, Unit* target);
    bool FreeRangedDamage(Player* bot, Unit* target);
    bool Priority(Player* bot, Unit* target);
}
