#pragma once
#include <memory>
#include <vector>

class Creature;
class Player;
class PlayerbotAI;
class Unit;
namespace ai::encountergroup { struct ReadyMember; }
namespace ai::karathress
{
    constexpr unsigned Map = 548, Boss = 21214, Priest = 21964, Shaman = 21965, Hunter = 21966;
    constexpr unsigned Fire = 22091, Cyclone = 22104;
    struct State;
    std::shared_ptr<State> Bind(Creature* boss, unsigned main, std::vector<encountergroup::ReadyMember> const& roster);
    Player* Owner(Player* bot, Unit* target);
    unsigned OpeningPatient(State const& s, unsigned guid);
    char const* GuardDuty(State const& s, unsigned guid);
    bool HealDuty(Player* bot, Player*& tank, bool& pressure, bool& dedicated);
    bool Collecting(Player* bot);
    bool OwnsRedirect(Player* bot);
    bool Tick(PlayerbotAI* ai);
    bool TankTargets(Player* bot, std::vector<Unit*>& out);
    Unit* Focus(Player* bot, bool melee);
    bool AllowsDamage(Player* bot, Unit* target);
}
namespace ai::encountergroup { std::shared_ptr<karathress::State> CouncilState(Player* bot); }
