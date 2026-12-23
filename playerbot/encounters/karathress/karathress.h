#pragma once
#include <memory>
#include <vector>

class Creature;
class Player;
class PlayerbotAI;
class Unit;
class WorldPacket;
namespace ai::healing { struct RaidHealthPolicy; }
namespace ai::encountergroup { struct ReadyMember; }
namespace ai::karathress
{
    constexpr unsigned Map = 548, Boss = 21214, Priest = 21964, Shaman = 21965, Hunter = 21966;
    constexpr unsigned Fire = 22091, Cyclone = 22104;
    struct State;
    std::shared_ptr<State> Bind(Creature* boss, unsigned main, std::vector<encountergroup::ReadyMember> const& roster);
    Creature* BoundActor(State const& state, Player* member, unsigned entry);
    Player* Owner(Player* bot, Unit* target);
    unsigned OpeningPatient(State const& s, unsigned guid);
    char const* GuardDuty(State const& s, unsigned guid);
    bool HealDuty(Player* bot, Player*& tank, bool& pressure, bool& dedicated);
    bool AllowsHealing(State const& state, Player* bot, Unit* target);
    void ObserveLaunch(Player* bot, WorldPacket const& packet);
    healing::RaidHealthPolicy RaidHealth(Player* bot);
    bool HasPrepullPost(Player* bot);
    bool ReadyForCheck(Player* bot, bool move);
    bool OwnsPost(Player* bot);
    bool Collecting(Player* bot);
    bool OwnsRedirect(Player* bot);
    bool Tick(PlayerbotAI* ai);
    bool TankTargets(Player* bot, std::vector<Unit*>& out);
    Unit* Focus(Player* bot, bool melee);
    bool CanAssist(Player* bot, Unit* target);
    bool AllowsDamage(Player* bot, Unit* target);
}
namespace ai::encountergroup { std::shared_ptr<karathress::State> CouncilState(Player* bot); }
