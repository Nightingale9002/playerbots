#pragma once
#include <map>
#include <string>
class Creature;
#include <vector>

class Player;
class PlayerbotAI;
class Unit;

namespace ai::alar
{
    void DescribeDuties(Player* scope, Creature* boss, std::map<unsigned, std::string>& duties);
    Player* CombatTank(Player* bot, Unit* target);
    Player* OpeningTank(Player* bot, Unit* target);
    bool PreferShadow(Player* bot);
    bool ReadyForCheck(Player* bot, Unit* target, bool move);
    bool HasTankDuty(Player* bot);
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
