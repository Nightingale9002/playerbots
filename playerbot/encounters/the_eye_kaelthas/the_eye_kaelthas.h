#pragma once
#include <map>
#include <string>

#include <functional>
#include <list>
#include <vector>

class Creature;
class Player;
class PlayerbotAI;
class Unit;
class WorldPacket;
namespace ai { struct HazardPosition; }

namespace ai::the_eye_kaelthas
{
    void DescribeDuties(Player* scope, Creature* boss, std::map<unsigned, std::string>& duties);
    void Observe(Player* bot, WorldPacket const& packet);
    void Forget(PlayerbotAI* owner);
    void AppendHazards(Player* bot, std::list<HazardPosition>& hazards);
    Unit* WingsPickup(Player* bot);
    bool WeaponsActive(Player* bot);
    bool WeaponBurst(Player* bot, Unit* target);
    bool Priority(Player* bot, Unit* target);
    Unit* WeaponDamageFocus(Player* bot, std::function<Unit*()> const& priority, bool& areaFirst);
    Creature* Prince(Player* bot);
    bool ScriptedOpening(Creature const* boss);
    bool SkipHealPrediction(Creature const* boss);
    Player* MainTank(Player* bot);
    Player* AdvisorTank(Player* bot, Unit* target);
    Player* AdvisorPatient(Player* healer);
    bool ReserveFireTankHealth(Player* bot);
    bool PriorityRevival(Player* member);
    bool IdleRebirth(Player* bot);
    bool FireGearFor(Player* bot);
    bool AllowsAdvisor(Player* bot, Unit* target);
    bool TankTargets(Player* bot, std::vector<Unit*>& targets);
    bool UseEquipped(PlayerbotAI* ai, unsigned entry, Unit* target);
    bool TickAdvisorsAndWeapons(PlayerbotAI* ai);
    void RestoreAfterTransition(Player* bot);
}

namespace ai::encountercombat { struct FlightState; }
namespace ai::the_eye_kaelthas
{
    bool TickLate(PlayerbotAI* ai);
    bool AssignedDaggerSwing(Player* bot, Unit* target);
    bool LateTanks(Player* bot, std::vector<Unit*>& targets);
    Unit* LateDamage(Player* bot);
    bool AllowsLateDamage(Player* bot, Unit* target);
    bool Barrier(Unit const* target);
    bool GravityFlight(Player const* bot);
    bool TickGravity(PlayerbotAI* ai, encountercombat::FlightState& state, bool& moving);
}
