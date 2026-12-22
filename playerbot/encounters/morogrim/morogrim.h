#pragma once
#include <memory>
#include <vector>

class Creature;
class Player;
class PlayerbotAI;
class Unit;
namespace ai::encountergroup { struct ReadyMember; }
namespace ai::morogrim
{
    constexpr unsigned Map = 548, Boss = 21213, Lurker = 21920;
    struct State;
    std::shared_ptr<State> Bind(Creature* boss, unsigned mainTank, std::vector<encountergroup::ReadyMember> const& roster);
    bool ManagesSummon(Player* bot, Creature* enemy);
    Player* Owner(Player* bot, Unit* target);
    Creature* RecoveryBoss(Player* bot);
    Creature* LooseTarget(Player* bot);
    bool Collecting(Player* bot);
    bool RescueNova(Player* bot, Unit* target = nullptr);
    bool HoldConsecration(Player* bot);
    bool HealDuty(Player* bot, Player*& tank, bool& pressure, bool& dedicated);
    bool Engaged(Player* bot);
    bool Tick(PlayerbotAI* ai);
    Creature* DamageFocus(Player* bot, bool& areaReady);
    bool TankTargets(Player* bot, std::vector<Unit*>& targets);
}
namespace ai::encountergroup { std::shared_ptr<morogrim::State> TideState(Player* bot); }
