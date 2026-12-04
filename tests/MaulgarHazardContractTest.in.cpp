#include <algorithm>
#include <cstdint>
#include <iostream>
#include <set>
#include <stdexcept>
#include <vector>
using uint32=std::uint32_t;
using uint8=std::uint8_t;
enum { TYPEID_UNIT=3, CHASE_MOTION_TYPE=8, UNIT_STAT_NO_COMBAT_MOVEMENT=1 };
struct ObjectGuid { unsigned id=0; bool IsDynamicObject() const { return false; } };
struct Player;
struct WorldObject { virtual ~WorldObject()=default; unsigned GetTypeId() const { return TYPEID_UNIT; } };
struct MovementGenerator { unsigned GetMovementGeneratorType() const { return 0; } };
struct ChaseMovementGenerator : MovementGenerator { Player* GetCurrentTarget() const { return nullptr; } };
struct Map { WorldObject* GetDynamicObject(ObjectGuid) const { return nullptr; } };
struct Unit : WorldObject
{
    unsigned entry=18831;
    bool alive=true;
    std::set<unsigned> auras;
    std::vector<MovementGenerator const*> movement;
    bool IsAlive() const { return alive; }
    bool IsInWorld() const { return true; }
    bool IsInMap(Player*) const { return true; }
    bool HasAura(unsigned id) const { return auras.count(id); }
    unsigned GetEntry() const { return entry; }
    unsigned GetMapId() const { return 565; }
    Player* GetVictim() const { return nullptr; }
    bool IsCreature() const { return true; }
    bool hasUnitState(unsigned) const { return false; }
    std::vector<MovementGenerator const*>* GetMotionMaster() { return &movement; }
};
struct Player : Unit
{
    Map map;
    Map* GetMap() { return &map; }
    void* GetGroup() const { return (void*)this; }
    void* GetPlayerbotAI() const { return (void*)this; }
    bool isRealPlayer() const { return false; }
};
using Creature=Unit;
struct PlayerbotAI { static bool IsTank(Player*) { return false; } };
namespace ai::zuljin { bool EagleSoaks(Player*) { return false; } }
namespace ai::encountergroup {
Player* PlannedOwner(Player*,unsigned) { return nullptr; }
bool Active(Player*) { return true; }
}
namespace enemyground { float TankRadius(Player*,WorldObject*,float) { return 0; } }
Creature boss;
namespace hazard {
enum class HazardKind { FrontCone, SelfAuraAoe, GroundAoe, EnemyBuffGround };
enum { DODGE_TANK=1, DODGE_ALL=7 };
constexpr float HAZARD_MARGIN=1;
struct Hazard { HazardKind kind; ObjectGuid source; uint32 spell=0; float radius=0; uint8 dodgeRoles=0; };
Unit* SourceUnit(Player*,Hazard const&) { return &boss; }
@DODGE_ROLES@
}
namespace ai::maulgarmovement {
using Hazard=hazard::Hazard;
Creature* Boss(Player*,unsigned entry) { return entry==18831?&boss:nullptr; }
float Radius(Player*,unsigned spell) { return spell==33239?12.0f:5.0f; }
Hazard SpellHazard(WorldObject*,hazard::HazardKind kind,uint32 spell,float radius)
{ return {kind,{},spell,radius,0}; }
@COMBAT_HAZARDS@
}
unsigned checks=0;
void Check(bool pass,char const* message)
{ ++checks; if(!pass)throw std::runtime_error(message); }
int main()
{
    Player bot;
    boss.auras={33238}; // 33239 is a direct damage spell and is never an aura.
    auto hazards=ai::maulgarmovement::CombatHazards(&bot);
    auto whirl=std::find_if(hazards.begin(),hazards.end(),[](auto const& h){return h.kind==hazard::HazardKind::SelfAuraAoe;});
    Check(whirl!=hazards.end(),"native whirlwind aura creates the hazard");
    Check(whirl->spell==33238,"hazard activation refers to the actual aura");
    Check(whirl->radius==11.0f,"radius still uses the triggered damage spell");
    Check(hazard::EffectiveDodgeRoles(&bot,*whirl)==hazard::DODGE_ALL,"real shared aura gate admits whirlwind avoidance");
    boss.auras.clear();
    Check(hazard::EffectiveDodgeRoles(&bot,*whirl)==0,"removed aura invalidates the recorded hazard");
    hazards=ai::maulgarmovement::CombatHazards(&bot);
    Check(std::none_of(hazards.begin(),hazards.end(),[](auto const& h){return h.kind==hazard::HazardKind::SelfAuraAoe;}),
        "inactive whirlwind is not generated");
    std::cout<<"MaulgarHazardContract: "<<checks<<" assertions passed; world objects and radius lookup are doubles\n";
}
