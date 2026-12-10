#!/usr/bin/env python3
"""Compile the production melee escape controller with explicit world/navigation stubs."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--output-dir', type=Path)
parser.add_argument('--module', type=Path, help='Explicit module source for a temporary fixture copy')
args = parser.parse_args()
module = args.module or Path(__file__).resolve().parents[1]
core = module.parents[2]
out = args.output_dir or Path(tempfile.mkdtemp(prefix='melee-target-escape-'))
out.mkdir(parents=True, exist_ok=True)
header = module / 'playerbot/MeleeTargetEscape.h'


def extract(source, marker):
    begin = source.index(marker)
    brace = source.index('{', begin)
    depth = 1
    end = brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[begin:end]


ai_source = (module/'playerbot/PlayerbotAI.cpp').read_text()
fsm_source = (module/'playerbot/strategy/DpsFsm.cpp').read_text()
dispatch = extract(ai_source, '    if (ai::meleeescape::Tick(ai, ai->meleeEscapeMovement))')
emergency_entry = extract(fsm_source, '    bool TickEmergencyInstants(PlayerbotAI* ai)')
working_position = extract(fsm_source, '    static bool CorrectHealerWorkingPosition(')
production = '\n'.join(line for line in header.read_text().splitlines()
                       if not line.startswith(('#include', '#pragma')))
flee_policy = '\n'.join(line for line in (module/'playerbot/FleeTargetPolicy.h').read_text().splitlines()
                       if not line.startswith(('#include', '#pragma')))
state = '\n'.join(line for line in (module/'playerbot/BotMovementState.h').read_text().splitlines()
                  if not line.startswith(('#include', '#pragma')))
core_creature = (core/'src/game/Entities/Creature.h').read_text()
native_trivial_difference = extract((core/'src/game/Tools/Formulas.h').read_text(), '        inline bool IsTrivialLevelDifference(')
native_trivial = extract((core/'src/game/Entities/Relations.cpp').read_text(), 'bool Unit::IsTrivialForTarget(')
native_elite = extract(core_creature, '        bool IsElite() const')
native_worldboss = extract(core_creature, '        bool IsWorldBoss() const')
native_creature_level = extract((core/'src/game/Entities/Creature.cpp').read_text(), 'uint32 Creature::GetLevelForTarget(')
native_creature_ranks = extract((core/'src/game/Globals/SharedDefines.h').read_text(), 'enum CreatureEliteType') + ';'
stub = r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>
#include <set>
#include <list>
#include <functional>
#include <utility>
#include <string>
#include <map>
#include <ctime>
#include <type_traits>
using uint32=uint32_t;
enum { TYPEID_UNIT, TYPEID_PLAYER };
constexpr unsigned UNIT_STAT_FLEEING=0x00200000u;
constexpr int SPELL_AURA_MOD_FEAR=7;
#define MANGOS_ASSERT(condition) assert(condition);
struct ObjectGuid { uint32 id=0; void Clear(){id=0;}
 bool operator==(ObjectGuid other) const{return id==other.id;} bool operator!=(ObjectGuid other) const{return id!=other.id;} };
struct Unit;
struct WorldPosition {uint32 map=0;float x=0,y=0,z=0;WorldPosition()=default;explicit WorldPosition(Unit*);
 uint32 getMapId() const{return map;}float getX() const{return x;}float getY() const{return y;}float getZ() const{return z;} };
struct LastMovement { uint32 aiFleeSpline=0; ObjectGuid aiFleeTarget; time_t lastFlee=0;
 WorldPosition aiFleeOrigin;uint32 aiFleeInstance=0;bool aiFleeOriginSet=false; };
struct Context {
    LastMovement movement;
    std::list<ObjectGuid> dynamicObjects;
    template<class T> struct Value {std::remove_reference_t<T>* data; T Get(){return *data;}};
    template<class T> Value<T>* GetValue(char const*){static Value<T> value;
      if constexpr(std::is_same_v<T,LastMovement&>)value.data=&movement;
      else if constexpr(std::is_same_v<T,std::list<ObjectGuid>>)value.data=&dynamicObjects;
      else { static std::remove_reference_t<T> storage{}; value.data=&storage; }
      return &value;}
};
namespace G3D { struct Vector3 { float x=0,y=0,z=0; Vector3()=default;
Vector3(float a,float b,float c):x(a),y(b),z(c) {} }; }
'''
stub += '#include "' + (core/'src/game/MotionGenerators/MovementOwnership.h').as_posix() + '"\n'
stub += '#include "' + (module/'playerbot/TargetRulePolicy.h').as_posix() + '"\n'
stub += state
stub += r'''
constexpr int FORCED_MOVEMENT_RUN=1;
struct DynamicObject;
struct Map {std::map<uint32,DynamicObject*> grounds;DynamicObject* GetDynamicObject(ObjectGuid guid){return grounds.count(guid.id)?grounds[guid.id]:nullptr;}};
struct Unit {
    float x=0,y=0,z=0,radius=0.5f; uint32 guid=1,map=1,instance=1;
    uint32 level=70; int health=100,maxHealth=100; bool losVisible=true;
    bool alive=true,world=true,hostile=true,melee=true,casting=false,ignored=false;
    Unit* victim=nullptr;
    struct Threat {std::map<Unit*,float> values;float getThreat(Unit* member){return values[member];}} threat;
    Threat& getThreatManager(){return threat;}
    virtual ~Unit()=default;
    virtual int GetTypeId() const{return TYPEID_UNIT;}
    uint32 GetLevel() const{return level;}
    virtual uint32 GetLevelForTarget(Unit const*) const{return GetLevel();}
    bool IsTrivialForTarget(Unit const*) const;
    bool IsAlive() const { return alive; } bool IsInWorld() const { return world; }
    bool IsInMap(Unit* other) const { return map==other->map && instance==other->instance; }
    Unit* GetVictim() const { return victim; }
    ObjectGuid GetObjectGuid() const {return {guid};}
    float GetPositionX() const { return x; } float GetPositionY() const { return y; } float GetPositionZ() const { return z; }
    float GetObjectBoundingRadius() const { return radius; } uint32 GetGUIDLow() const { return guid; }
    float GetCollisionHeight() const { return 1.8f; }
    int GetHealth() const { return health; } int GetMaxHealth() const { return maxHealth; }
    bool IsWithinLOS(float,float,float,bool) const { return losVisible; }
    bool hasUnitState(unsigned) const { return false; }
    bool HasAuraType(int) const { return false; }
    float GetDistance(Unit* other) const { return std::max(0.0f,std::sqrt((x-other->x)*(x-other->x)+(y-other->y)*(y-other->y)+(z-other->z)*(z-other->z))-radius-other->radius); }
    float GetDistance(float px,float py,float pz) const{return std::max(0.0f,std::sqrt((x-px)*(x-px)+(y-py)*(y-py)+(z-pz)*(z-pz))-radius);}
};
'''
stub += '\nnamespace MaNGOS::XP {\n'+native_trivial_difference+'\n}\n'+native_trivial+'\n'+native_creature_ranks+'\n'
stub += r'''
struct Creature : Unit {
    struct Info {uint32 Rank=CREATURE_ELITE_ELITE;} info;
    bool pet=false;
    bool IsPet() const{return pet;}
    Info const* GetCreatureInfo() const{return &info;}
    uint32 GetLevelForTarget(Unit const*) const override;
'''+native_elite+'\n'+native_worldboss+r'''
};
enum { CONFIG_UINT32_WORLD_BOSS_LEVEL_DIFF };
struct World {uint32 getConfig(int) const{return 3;}} sWorld;
'''+native_creature_level+r'''
WorldPosition::WorldPosition(Unit* u):map(u->map),x(u->x),y(u->y),z(u->z){}
struct DynamicObject:Unit {uint32 spell=26573,duration=1000;ObjectGuid caster;
 uint32 GetSpellId(){return spell;}uint32 GetDuration(){return duration;}ObjectGuid GetCasterGuid(){return caster;}float GetRadius(){return radius;}};
struct SpellMgr {uint32 GetFirstSpellInChain(uint32 spell){return spell==27173?26573:spell;}} sSpellMgr;
struct Spline { uint32 id=1; bool finalized=true; uint32 GetId() const { return id; } bool Finalized() const { return finalized; } };
struct Player;
struct GroupReference { Player* member=nullptr; GroupReference* following=nullptr;
    Player* getSource(){return member;} GroupReference* next(){return following;} };
struct Group { GroupReference first; GroupReference* GetFirstMember(){return &first;} };
class MotionMaster {
public:
    Player* bot; MovementOwnership movement; MovementOwner requested=MovementOwner::Ordinary;
    bool physical=true,launch=true,cyclic=false,flying=false; int submissions=0,stops=0; std::vector<G3D::Vector3> path;
    explicit MotionMaster(Player* p):bot(p) {}
    struct MovementScope { MotionMaster& motion; MovementOwner previous;
        MovementScope(MotionMaster& m,MovementOwner owner):motion(m),previous(m.requested) {m.requested=owner;}
        ~MovementScope(){motion.requested=previous;} };
    bool CanChangeMovement() { return physical && movement.MaySubmit(requested); }
    bool OwnsBotMovement(MovementOwner owner) { return movement.Owns(owner); }
    bool ReserveBotMovement(MovementOwner owner) { return movement.Reserve(owner); }
    void StopOwnedBotMovement(MovementOwner owner);
    void Clear(bool){++stops;movement.Reset();}
    void MovePath(std::vector<G3D::Vector3>& points,int,bool flying=false,bool cyclic=true);
};
struct Player : Unit {
    int GetTypeId() const override{return TYPEID_PLAYER;}
    bool real=false,charmed=false,tank=false,heal=false,ranged=true,teleport=false,crowd=false,combat=true;
    int interrupts=0; Map worldMap; Spline spline; Spline* movespline=&spline;
    Group* group=nullptr; Group* GetGroup(){return group;}
    std::set<Unit*> attackers; MotionMaster motion{this};
    bool IsBeingTeleported() const { return teleport; } bool isRealPlayer() const { return real; }
    bool HasCharmer() const { return charmed; } uint32 GetMapId() const { return map; }
    bool IsCrowdControlled(){return crowd;} void StopMoving(){spline.finalized=true;}
    uint32 GetInstanceId() const { return instance; } Map* GetMap() { return &worldMap; }
    std::set<Unit*> const& getAttackers() const { return attackers; } MotionMaster* GetMotionMaster() { return &motion; }
    void InterruptNonMeleeSpells(bool) { ++interrupts; casting=false; }
    bool HasAura(int){return false;} bool IsNonMeleeSpellCasted(bool,bool,bool){return casting;}
    bool IsInCombat(){return combat;} bool IsMoving(){return !spline.finalized;}
    bool IsWithinLOSInMap(Unit*,bool){return true;}
};
void MotionMaster::StopOwnedBotMovement(MovementOwner owner) {
    if(movement.Owns(owner)) {++stops; bot->spline.finalized=true;} movement.Release(owner);
}
void MotionMaster::MovePath(std::vector<G3D::Vector3>& points,int,bool flight,bool cycle) {
    if(!CanChangeMovement() || !launch) return;
    ++submissions; flying=flight; cyclic=cycle; path=points; ++bot->spline.id; bot->spline.finalized=false; movement.Commit(requested);
}
struct PlayerbotAI {
    Player* bot; bool movable=true;
    Context context{};
    Context* GetAiObjectContext(){return &context;}
    Unit* GetUnit(ObjectGuid guid){for(Unit* u:bot->attackers)if(u->guid==guid.id)return u;return nullptr;}
    Player* GetBot() { return bot; } bool CanMove() { return movable; }
    bool IsRanged(Player* p) { return p->ranged; }
    static bool IsHeal(Player* p) { return p->heal; } static bool IsTank(Player* p) { return p->tank; }
};
struct Facade { bool IsHostileTo(Player*,Unit* enemy) { return enemy->hostile; } } sServerFacade;
namespace ai {
namespace janalai {bool HoldAgainstHatchlings(Player*){return false;}}
struct PossibleAttackTargetsValue { static bool IsMeleeAttacker(Unit* unit,bool ignore) {
    return unit->melee && (ignore || !unit->casting); }
    static targetpolicy::IgnoreMode IgnoreModeOf(Unit* unit){return static_cast<targetpolicy::IgnoreMode>(unit->ignored?16:0);}
};
namespace partypos {
bool terrain=true,mechanic=false,seat=false,los=true; float healRange=35;
std::list<Unit*> hostiles; std::set<Unit*> engaged;
std::vector<G3D::Vector3> workingCandidates;
constexpr int ROLE_HEALER=3;
bool EngagedByParty(Player*,Unit* enemy){return engaged.count(enemy);}
bool MechanicOwnsPosition(Player*){return mechanic;}
using SeatActiveFn=bool(*)(Player*);
bool AssignedSeat(Player*){return seat;}
SeatActiveFn SeatActiveProvider(){return &AssignedSeat;}
std::list<Unit*> ScanHostiles(Player*,float){return hostiles;}
float UsableCombatRange(Player*,Unit*,int){return healRange;}
bool SlotHasLosTo(Unit*,Map*,float,float,float){return los;}
bool MeleeFrontUnsafe(Player*,Unit*,float,float){return false;}
bool FindNearestCombatPosition(Player*,Unit*,float,float,float& x,float& y,float& z,bool,bool,bool,bool,bool,
    std::function<bool(float,float,float)> const& allowed){
    for(auto const& p:workingCandidates) if(allowed(p.x,p.y,p.z)){x=p.x;y=p.y;z=p.z;return true;}
    return false;
}
bool TerrainOK(Map*,float bz,float,float,float& z) { z=bz; return terrain; }
}
namespace pullback {
struct Point {float x,y,z;};
bool navigable=true,hazardSafe=true,idleSafe=true,arenaSafe=true,empty=false,detour=false;
bool MoveAllowed(Player* bot,float x,float y,float z,std::vector<Point>* checked) {
    checked->clear(); if(!navigable || !hazardSafe || !idleSafe || !arenaSafe) return false;
    if(empty) return true;
    checked->push_back({bot->x,bot->y,bot->z});
    if(detour) checked->push_back({bot->x-3,bot->y,bot->z});
    checked->push_back({x,y,z}); return true;
}
}
}
namespace WorldTimer { uint32 getMSTime(){return 1000;} uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;} }
struct Log { template<class... T> void outError(T...) {} } sLog;
'''
stub += '\n'+flee_policy+'\n'
planner = extract((module/'playerbot/FleeManager.cpp').read_text(), 'bool FleeManager::CalculatePursuitPath(')
stub += '\nusing namespace ai;\nstruct FleeManager {static bool CalculatePursuitPath(PlayerbotAI*,Unit*,std::vector<G3D::Vector3>&);};\n'+planner+'\n'

# Execute the actual UpdateAI escape branch and actual emergency admission.
# The existing EmergencyExecutionTest.py tests the native instant executor;
# this fixture isolates same-tick dispatch, cooldown failure and FSM ownership.
integration = r'''
namespace ai::dpsfsm {
struct BotMem {uint32 hunterRangeMoveAt=0; time_t burstUntil=0,lastBurst=0;};
bool CombatPrepActive(Player*,BotMem*,uint32){return false;}
bool PartyInCombat(Player*,bool){return true;}
'''+working_position+r'''
BotMem memory;
bool ownsMaintenance=true,ready=true;
int calls=0;
bool OwnsMaintenance(PlayerbotAI*) { return ownsMaintenance; }
BotMem* Mem(uint32) { return &memory; }
bool TickSurvivalInstants(PlayerbotAI*,BotMem*,Player*) { ++calls; return ready; }
'''+emergency_entry+r'''
}
namespace dpsfsm=ai::dpsfsm;
struct UpdateFixture : PlayerbotAI {
    BotMeleeEscapeMovement meleeEscapeMovement;
    int resets=0; bool normalRan=false;
    explicit UpdateFixture(Player* player):PlayerbotAI{player} {}
    void ResetAIInternalUpdateDelay(){++resets;}
    void Update(){
'''+dispatch+r'''
        normalRan=true;
    }
};
'''
frost = extract(fsm_source, '    State EvalFrost(')
integration += r'''
namespace ai::dpsfsm {
enum class State {Idle,Flee,Recover,Aoe,Burst,Approach,Burn};
enum class ThreatLevel {Open};
struct Snapshot {Player* bot;Unit* target;float selfHp=20,power=100;};
double TP(BotMem*,char const*,double fallback){return fallback;}
int AoeCount30(Snapshot&,BotMem*){return 0;} int AoEPack(BotMem*){return 3;}
ThreatLevel EvalThreat(BotMem*,Snapshot&){return ThreatLevel::Open;}
float RangedDistance(Snapshot&){return 10;} float MageCastRange(PlayerbotAI*,BotMem*){return 30;}
namespace vexallus {bool OverloadBoss(Player*){return false;}}
'''+frost+r'''
}
'''
movement_source = (module/'playerbot/strategy/actions/MovementActions.cpp').read_text()
flee_body = extract(movement_source, 'bool MovementAction::Flee(')
flee_entry = flee_body[flee_body.index('{')+1:flee_body.index('    if (!sPlayerbotAIConfig.fleeingEnabled)')]
flee_track_gate = next(line for line in flee_body.splitlines() if 'if (succeeded && respectFleeRules)' in line)
bounded_entry = extract(flee_body, '    if (respectFleeRules && !PlayerbotAI::IsTank(bot) && fleerules::Pursuing(bot, target))')
integration += r'''
namespace encounteradds {bool PolicyBoss(Player*){return false;}}
namespace fleerules=ai::fleerules;
struct Event {std::string source;std::string getSource(){return source;}};
#define AI_VALUE(T,name) ai->GetAiObjectContext()->GetValue<T>(name)->Get()
class MovementAction {
public:
 PlayerbotAI* ai;Player* bot;ObjectGuid currentGuid,masterGuid;
 explicit MovementAction(PlayerbotAI* a):ai(a),bot(a->GetBot()){}
 Player* GetMaster(){return nullptr;}
 bool Flee(Unit* target,bool respectFleeRules=true) {
'''+flee_entry+r'''
  if(!ai->CanMove())return false;
  uint32 const previousSpline=bot->movespline->GetId();
'''+bounded_entry+r'''
  return true; // Legacy/manual navigation is outside this bounded-path fixture.
 }
 bool FinishFlee(Unit* target,bool succeeded,bool respectFleeRules,uint32 previousSpline) {
'''+flee_track_gate+r'''
  return succeeded;
 }
};
class FleeAction:public MovementAction {public:using MovementAction::MovementAction;bool Execute(Event&);};
class RunAwayAction:public MovementAction {public:using MovementAction::MovementAction;bool Execute(Event&);};
#undef AI_VALUE
#define AI_VALUE(T,name) (std::string(name)=="current target"?currentGuid:masterGuid)
'''+extract(movement_source,'bool FleeAction::Execute(')+'\n'+extract(movement_source,'bool RunAwayAction::Execute(')+r'''
#undef AI_VALUE
'''
test = r'''
int checks=0,failures=0;
void check(char const* label,bool ok){++checks;if(!ok){++failures;std::cout<<"FAIL "<<label<<std::endl;}}
bool noDeeper(Player* bot,std::vector<Unit*> threats,std::vector<G3D::Vector3> const& path){
 for(Unit* enemy:threats){float const start=std::hypot(bot->x-enemy->x,bot->y-enemy->y);
  for(size_t i=1;i<path.size();++i)for(int sample=0;sample<=100;++sample){float t=float(sample)/100;
   if(std::hypot(path[i-1].x+(path[i].x-path[i-1].x)*t-enemy->x,
     path[i-1].y+(path[i].y-path[i-1].y)*t-enemy->y)+0.002f<start)return false;}}
 return true;
}
struct Scene {
    Player bot; Creature enemy,other; PlayerbotAI ai{&bot}; BotMeleeEscapeMovement state;
    Scene(){enemy.x=-5;enemy.guid=2;enemy.victim=&bot;other.x=20;other.guid=3;other.victim=&bot;bot.attackers={&enemy};
        ai::partypos::terrain=true; ai::partypos::mechanic=false; ai::partypos::seat=false; ai::partypos::los=true;
        ai::partypos::healRange=35; ai::partypos::hostiles.clear(); ai::partypos::engaged.clear(); ai::partypos::workingCandidates.clear(); ai::pullback::navigable=ai::pullback::hazardSafe=ai::pullback::idleSafe=ai::pullback::arenaSafe=true;
        ai::pullback::empty=ai::pullback::detour=false;}
    bool tick(){bot.motion.movement.BeginUpdate();return ai::meleeescape::Tick(&ai,state);}
};
int main(){
    using namespace ai::meleeescape;
    {Scene s;check("null flee sources and missing observer are harmless",
      !ai::fleerules::Ignored(&s.bot,nullptr) && !ai::fleerules::Ignored(nullptr,&s.enemy));}
    for(auto rank : {CREATURE_ELITE_NORMAL,CREATURE_ELITE_RARE}) {
      Scene s;s.enemy.info.Rank=rank;s.enemy.level=80;s.bot.casting=true;
      check("native nonelite ranks are ignored even above bot level",ai::fleerules::Ignored(&s.bot,&s.enemy));
      check("ordinary pursuer never interrupts casting for automatic flight",!s.tick() && !s.bot.interrupts && s.bot.casting);
      ai::dpsfsm::Snapshot snap{&s.bot,&s.enemy};
      check("ordinary pursuer does not drive Frost panic",ai::dpsfsm::EvalFrost(&s.ai,&ai::dpsfsm::memory,snap)!=ai::dpsfsm::State::Flee);
      FleeAction flee(&s.ai);flee.currentGuid={s.enemy.guid};Event panic{"panic"},floor{"has area debuff"},mechanic{"val::boss mechanic"};
      check("ordinary pursuer cannot drive legacy automatic Flee",!flee.Execute(panic));
      check("ordinary rank preserves ground escape and scripted movement",flee.Execute(floor) && flee.Execute(mechanic));
      s.other.x=4;s.bot.attackers.insert(&s.other);
      check("ordinary current target cannot hide a real elite pursuer",ai::fleerules::Source(&s.bot,&s.enemy)==&s.other && s.tick());
    }
    for(auto rank : {CREATURE_ELITE_ELITE,CREATURE_ELITE_RAREELITE,CREATURE_UNKNOWN}) {
      Scene s;s.enemy.info.Rank=rank;
      check("native elite ranks at bot level remain automatic danger",!ai::fleerules::Ignored(&s.bot,&s.enemy) && s.tick());
    }
    for(auto levels : {std::pair<uint32,uint32>{10,4},{20,13},{30,22},{40,31},{70,61}}) {
      Scene s;s.bot.level=levels.first;s.enemy.level=levels.second;
      check("core trivial boundary ignores low-level elite pursuer",ai::fleerules::Ignored(&s.bot,&s.enemy) && !s.tick());
      s.enemy.level=levels.second+1;
      check("first nontrivial elite level still triggers pursuit recovery",!ai::fleerules::Ignored(&s.bot,&s.enemy) && s.tick());
    }
    {Scene s;s.bot.level=5;s.enemy.level=1;
      check("lowest ordinary player bracket keeps nontrivial four-level elite gap",!ai::fleerules::Ignored(&s.bot,&s.enemy));}
    {Scene s;s.enemy.info.Rank=CREATURE_ELITE_WORLDBOSS;s.enemy.level=1;
      check("native relative boss level prevents low database level from ignoring boss",!ai::fleerules::Ignored(&s.bot,&s.enemy) && s.tick());
      s.enemy.ignored=true;check("explicit DB flee bit still overrides creature classification",ai::fleerules::Ignored(&s.bot,&s.enemy) && !s.tick());}
    {Scene s;Player opponent;opponent.level=1;
      check("low-level player is outside ordinary-creature flee rule",!ai::fleerules::Ignored(&s.bot,&opponent));}
    {Scene s;s.bot.heal=true;s.bot.attackers.clear();s.enemy.victim=&s.other;s.enemy.info.Rank=CREATURE_ELITE_NORMAL;
      ai::partypos::hostiles={&s.enemy};ai::partypos::engaged={&s.enemy};
      check("ordinary melee does not force healer active escape",!s.tick() && !s.bot.interrupts);
      check("ordinary melee still participates in safe healer working-position checks",ThreatensHealer(&s.bot,&s.enemy));}
    {Scene s;check("nontrivial elite begins ordinary escape",s.tick());s.enemy.info.Rank=CREATURE_ELITE_NORMAL;
      check("native rank change releases only owned automatic escape",!s.tick() && s.bot.motion.stops==1 && !s.state.spline);}
    {Scene s;s.enemy.level=62;check("level 62 elite begins level 70 bot recovery",s.tick());s.bot.level=71;
      check("observer level change is evaluated without stale per-entry ignore cache",!s.tick() && s.bot.motion.stops==1);}
    { Scene s; s.bot.casting=true; check("full-health ranged immediately escapes",s.tick());
      check("escape interrupts current cast",!s.bot.casting && s.bot.interrupts==1);
      check("escape owns ordinary melee clearance movement",s.bot.motion.OwnsBotMovement(MovementOwner::MeleeEscape));
      check("destination clears eight yards including both bounding radii",ClearAt(&s.bot,{&s.enemy},s.bot.motion.path.back()));
      check("command executes a checked path",s.bot.motion.path.size()>=2);
      check("escape runs once along a ground path",!s.bot.motion.cyclic && !s.bot.motion.flying);
      check("continuing escape still preempts decisions",s.tick()); }
    {Scene s;s.bot.heal=true;s.bot.ranged=false;check("melee-class healer escapes too",s.tick());}
    for(float gap : {0.0f,0.1f,4.0f,7.99f,8.0f,8.01f,15.0f}) {
      Scene s;s.enemy.x=-(gap+s.enemy.radius+s.bot.radius);
      check("eight-yard threshold",s.tick()==(gap<8.0f));
    }
    {Scene s;s.enemy.x=s.bot.x;s.enemy.y=s.bot.y;check("overlapping actor has escape candidates",s.tick());}
    {Scene s;s.enemy.casting=true;check("melee temporarily casting still counts",s.tick());}
    {Scene s;s.enemy.melee=false;check("pure ranged threat does not trigger",!s.tick() && !s.bot.interrupts);}
    {Scene s;s.enemy.victim=&s.other;check("enemy attacking someone else does not trigger",!s.tick());}
    {Scene s;s.bot.ranged=false;check("melee DPS excluded",!s.tick());}
    {Scene s;s.bot.heal=true;s.bot.attackers.clear();s.enemy.victim=&s.other;
      ai::partypos::hostiles={&s.enemy};ai::partypos::engaged={&s.enemy};
      check("healer escapes melee enemy attacking tank",s.tick());
      check("tank-targeted enemy remains outside healer clearance",ClearAt(&s.bot,{&s.enemy},s.bot.motion.path.back()));}
    {Scene s;s.bot.heal=true;s.bot.attackers.clear();s.enemy.victim=nullptr;ai::partypos::hostiles={&s.enemy};
      check("idle enemies do not move healer",!s.tick() && !s.bot.interrupts);}
    {Scene s;s.bot.attackers.clear();s.enemy.victim=&s.other;
      ai::partypos::hostiles={&s.enemy};ai::partypos::engaged={&s.enemy};
      check("ambient party melee does not change ranged DPS behavior",!s.tick());}
    for(bool healer : {false,true}) {
      {Scene s;s.bot.heal=healer;s.bot.casting=true;ai::partypos::mechanic=true;
       check("stationary mechanic protects ranged and healer position and cast",!s.tick() && !s.bot.interrupts && s.bot.casting && !s.bot.motion.submissions);}
      {Scene s;s.bot.heal=healer;s.bot.casting=true;ai::partypos::seat=true;
       check("stationary Boss seat protects ranged and healer before a movement owner exists",!s.tick() && !s.bot.interrupts && s.bot.casting && !s.bot.motion.submissions);}
      {Scene s;s.bot.heal=healer;check("escape begins before mechanic activates",s.tick());
       ai::partypos::mechanic=true;int const interrupts=s.bot.interrupts;
       check("mechanic activation stops only our old escape and yields immediately",!s.tick() && s.bot.motion.stops==1
         && s.bot.spline.finalized && !s.state.spline && s.bot.interrupts==interrupts);}
      {Scene s;s.bot.heal=healer;s.tick();ai::partypos::seat=true;
       check("Boss seat activation releases an existing escape",!s.tick() && s.bot.motion.stops==1 && !s.state.spline);}
    }
    {Scene s;Player tank;tank.tank=true;tank.x=-25;Group group;group.first.member=&tank;s.bot.group=&group;s.bot.heal=true;
      check("healer escape retains tank healing range",s.tick() && HealingPositionUsable(&s.bot,&tank,s.bot.motion.path.back()));}
    {Scene s;Player tank;tank.tank=true;tank.x=-20;Group group;group.first.member=&tank;s.bot.group=&group;s.bot.heal=true;
      ai::partypos::los=false;check("healer does not escape into lost tank LOS",!s.tick() && !s.bot.interrupts);}
    {Scene s;Player tank;tank.tank=true;tank.x=-20;Group group;group.first.member=&tank;s.bot.group=&group;s.bot.heal=true;
      check("healer begins usable escape",s.tick());ai::partypos::los=false;
      check("healer revalidates tank LOS on existing escape",!s.tick() && s.bot.motion.stops==1);}
    {Scene s;s.bot.tank=true;s.bot.heal=true;check("tank excluded",!s.tick());}
    {Scene s;s.bot.real=true;check("real player not controlled",!s.tick());}
    {Scene s;s.bot.charmed=true;check("charm stays native",!s.tick());}
    {Scene s;s.enemy.hostile=false;check("friendly attacker excluded",!s.tick());}
    {Scene s;s.enemy.alive=false;check("dead attacker excluded",!s.tick());}
    {Scene s;s.enemy.world=false;check("out-of-world attacker excluded",!s.tick());}
    {Scene s;++s.enemy.instance;check("different instance excluded",!s.tick());}
    {Scene s;++s.enemy.map;check("different map excluded",!s.tick());}
    {Scene s;s.bot.alive=false;check("dead bot excluded",!s.tick());}
    {Scene s;s.bot.world=false;check("out-of-world bot excluded",!s.tick());}
    {Scene s;s.bot.teleport=true;check("teleport excluded",!s.tick());}
    {Scene s;s.ai.movable=false;s.bot.casting=true;check("root retains spell decisions",!s.tick() && s.bot.casting);}
    {Scene s;s.bot.motion.physical=false;check("native movement lock remains authoritative",!s.tick() && !s.bot.interrupts);}
    for(auto owner : {MovementOwner::Ordinary,MovementOwner::Follow,MovementOwner::Combat,MovementOwner::Stay,
        MovementOwner::Opening,MovementOwner::Pullback,MovementOwner::Arena}) {
      Scene s;s.bot.motion.movement.Commit(owner);check("preempts ordinary movement",s.tick());
      check("ordinary owner cannot reclaim escape movement",!s.bot.motion.movement.MaySubmit(owner));
    }
    for(auto owner : {MovementOwner::ManualPullback,MovementOwner::ManualPull,MovementOwner::Formation,MovementOwner::Seat,MovementOwner::Mechanic,MovementOwner::Reaction,
        MovementOwner::TrackedCone,MovementOwner::CastAvoidance,MovementOwner::AuraSeparation,MovementOwner::Escape}) {
      {Scene s;s.bot.casting=true;s.bot.motion.movement.Commit(owner);
       check("encounter active movement cannot be preempted by melee escape",!s.tick() && !s.bot.interrupts && s.bot.motion.movement.Owns(owner));}
      {Scene s;s.bot.motion.movement.Reserve(owner);
       check("stationary encounter reservation blocks melee escape",!ai::meleeescape::Tick(&s.ai,s.state) && !s.bot.interrupts);}
      {Scene s;s.tick();
       check("encounter can preempt an already-running escape",s.bot.motion.movement.MaySubmit(owner) && s.bot.motion.movement.Reserve(owner));
       check("same update escape cannot reclaim encounter reservation",!ai::meleeescape::Tick(&s.ai,s.state));}
    }
    {Scene s;s.tick();s.bot.motion.movement.Commit(MovementOwner::Mechanic);++s.bot.spline.id;ai::partypos::mechanic=true;
      check("yield never stops a newer Boss movement spline",!s.tick() && !s.bot.motion.stops && s.bot.motion.movement.Owns(MovementOwner::Mechanic));}
    { Scene s;s.tick();s.enemy.victim=&s.other;check("target switch releases escape immediately",!s.tick() && s.bot.motion.stops==1); }
    { Scene s;s.tick();s.bot.x=10;check("eight-yard clearance releases escape",!s.tick() && s.bot.motion.stops==1); }
    { Scene s;s.tick();s.bot.motion.movement.Commit(MovementOwner::Follow);++s.bot.spline.id;
      s.enemy.victim=&s.other;check("stale escape does not stop another owner",!s.tick() && s.bot.motion.stops==0); }
    { Scene s;s.tick();s.state.map=9;check("map change discards old route bookkeeping",s.tick() && s.state.map==s.bot.map); }
    {Scene s;s.other.x=5;s.bot.attackers.insert(&s.other);check("opposed pursuers find side escape",s.tick());
      check("multi-threat short step stays inside local bound without approaching either pursuer",
        !s.bot.motion.path.empty() && std::hypot(s.bot.motion.path.back().x,s.bot.motion.path.back().y)<=8
          && ClearAt(&s.bot,{&s.enemy,&s.other},s.bot.motion.path.back()));}
    {Scene s;s.other.x=12;s.bot.attackers.insert(&s.other);check("escape never moves toward another pursuer",s.tick());
      check("bounded short path has a safe melee endpoint",ClearAt(&s.bot,{&s.enemy,&s.other},s.bot.motion.path.back()));}
    {Scene s;ai::pullback::detour=true;check("detour through attacker admits a safe endpoint",s.tick() && !s.bot.motion.path.empty());}
    {Scene s;ai::pullback::empty=true;check("empty checked path rejected",!s.tick());}
    {Scene s;ai::partypos::terrain=false;check("invalid terrain rejected",!s.tick());}
    {Scene s;ai::pullback::navigable=false;check("no path rejected",!s.tick() && !s.bot.interrupts);}
    {Scene s;ai::pullback::hazardSafe=false;check("hazard route rejected",!s.tick());}
    {Scene s;ai::pullback::idleSafe=false;check("unengaged add clearance retained",!s.tick());}
    {Scene s;ai::pullback::arenaSafe=false;check("arena constraint retained",!s.tick());}
    {Scene s;s.tick();ai::pullback::hazardSafe=false;check("new hazard stops existing escape",!s.tick() && s.bot.motion.stops==1);}
    {Scene s;check("null AI is harmless",!Tick(nullptr,s.state));}
    {Scene s;Player tank;tank.tank=true;tank.x=40;Group group;group.first.member=&tank;s.bot.group=&group;s.bot.heal=true;
      s.enemy.x=20;s.enemy.victim=&tank;ai::partypos::hostiles={&s.enemy};ai::partypos::engaged={&s.enemy};
      ai::partypos::workingCandidates={{14,0,0},{10,0,0}};ai::dpsfsm::BotMem m;
      check("working position search skips melee-unsafe candidate",ai::dpsfsm::CorrectHealerWorkingPosition(&s.ai,&m,&s.bot)
        && s.bot.motion.path.back().x==10);
      check("working correction follows checked route outside melee",RouteClear(&s.bot,{&s.enemy},s.bot.motion.path));}
    {Scene s;Player tank;tank.tank=true;tank.x=40;Group group;group.first.member=&tank;s.bot.group=&group;s.bot.heal=true;
      s.enemy.x=-5;s.enemy.victim=&tank;ai::partypos::hostiles={&s.enemy};ai::partypos::engaged={&s.enemy};
      ai::partypos::workingCandidates={{10,0,0}};ai::pullback::detour=true;ai::dpsfsm::BotMem m;
      check("working correction admits safe endpoint through melee",ai::dpsfsm::CorrectHealerWorkingPosition(&s.ai,&m,&s.bot)
        && s.bot.motion.submissions>0);}
    {Scene s;Player tank;tank.tank=true;tank.x=40;Group group;group.first.member=&tank;s.bot.group=&group;s.bot.heal=true;
      s.enemy.x=20;s.enemy.victim=nullptr;ai::partypos::hostiles={&s.enemy};
      ai::partypos::workingCandidates={{14,0,0}};ai::dpsfsm::BotMem m;
      check("working correction does not classify idle pack as engaged melee",ai::dpsfsm::CorrectHealerWorkingPosition(&s.ai,&m,&s.bot)
        && s.bot.motion.path.back().x==14);}
    for(bool fsmOwned : {false,true}) {
      Scene s;UpdateFixture update(&s.bot);ai::dpsfsm::ownsMaintenance=fsmOwned;
      ai::dpsfsm::calls=0;ai::dpsfsm::ready=true;update.Update();
      check("same tick attempts emergency during escape for either AI engine",ai::dpsfsm::calls==1);
      check("emergency dispatch preserves melee escape path",s.bot.motion.OwnsBotMovement(MovementOwner::MeleeEscape) && !s.bot.spline.finalized);
      check("escape still excludes ordinary actions",!update.normalRan && update.resets==1);
    }
    {Scene s;UpdateFixture update(&s.bot);ai::dpsfsm::calls=0;ai::dpsfsm::ready=false;
      update.Update();check("unavailable emergency still attempts without stopping escape",ai::dpsfsm::calls==1 && !s.bot.spline.finalized && !update.normalRan);}
    {Scene s;ai::dpsfsm::ownsMaintenance=false;ai::dpsfsm::calls=0;
      check("non-FSM bypass limited to owned melee escape",!ai::dpsfsm::TickEmergencyInstants(&s.ai) && !ai::dpsfsm::calls);}
    {Scene s;ai::dpsfsm::ownsMaintenance=true;ai::dpsfsm::ready=true;ai::dpsfsm::calls=0;
      check("existing FSM emergency admission retained",ai::dpsfsm::TickEmergencyInstants(&s.ai) && ai::dpsfsm::calls==1);}
    {ai::dpsfsm::calls=0;check("null emergency AI is harmless",!ai::dpsfsm::TickEmergencyInstants(nullptr) && !ai::dpsfsm::calls);}
    {Scene s;s.enemy.ignored=true;check("ignored sole pursuer does not trigger melee flight",!s.tick() && !s.bot.interrupts);
      ai::dpsfsm::Snapshot snap{&s.bot,&s.enemy};
      check("ignored sole pursuer does not trigger low health Frost flight",
        ai::dpsfsm::EvalFrost(&s.ai,&ai::dpsfsm::memory,snap)!=ai::dpsfsm::State::Flee);}
    {Scene s;s.enemy.ignored=true;s.other.x=4;s.bot.attackers.insert(&s.other);
      check("nonignored secondary pursuer still triggers melee flight",s.tick());
      check("source selection uses nonignored secondary attacker",ai::fleerules::Source(&s.bot,&s.enemy)==&s.other);
      ai::dpsfsm::Snapshot snap{&s.bot,&s.enemy};
      check("mixed pursuers preserve low health Frost flight",ai::dpsfsm::EvalFrost(&s.ai,&ai::dpsfsm::memory,snap)==ai::dpsfsm::State::Flee);}
    {Scene s;check("escape launches before ignore rule changes",s.tick());s.enemy.ignored=true;
      check("ignore rule change releases own active melee escape",!s.tick() && s.bot.motion.stops==1 && !s.state.spline);}
    {Scene s;s.bot.heal=true;s.bot.attackers.clear();s.enemy.victim=&s.other;s.enemy.ignored=true;
      ai::partypos::hostiles={&s.enemy};ai::partypos::engaged={&s.enemy};
      check("ignored enemy does not trigger healer active escape",!s.tick());
      check("ignored enemy still counts as healer working-position danger",ThreatensHealer(&s.bot,&s.enemy));}
    {Scene s;s.bot.spline.finalized=false;ai::fleerules::Track(&s.ai,&s.enemy,0);s.enemy.ignored=true;
      ai::fleerules::StopObsolete(&s.ai);
      check("legacy flee stops exact recorded spline when source becomes ignored",s.bot.spline.finalized && s.bot.motion.stops==1 && !s.ai.context.movement.aiFleeSpline);}
    {Scene s;s.bot.spline.finalized=false;ai::fleerules::Track(&s.ai,&s.enemy,0);s.enemy.ignored=true;++s.bot.spline.id;
      ai::fleerules::StopObsolete(&s.ai);check("new mechanic spline is never stopped",!s.bot.spline.finalized && !s.bot.motion.stops);}
    {Scene s;s.bot.spline.finalized=false;ai::fleerules::Track(&s.ai,&s.enemy,0);s.enemy.ignored=true;s.bot.crowd=true;
      ai::fleerules::StopObsolete(&s.ai);check("native fear control never gets stopped",!s.bot.spline.finalized && !s.bot.motion.stops);}
    {Scene s;s.bot.spline.finalized=false;ai::fleerules::Track(&s.ai,&s.enemy,0);s.enemy.ignored=true;s.bot.attackers.insert(&s.other);
      ai::fleerules::StopObsolete(&s.ai);check("mixed pursuit retains recorded legacy flee",!s.bot.spline.finalized && !s.bot.motion.stops);}
    {Scene s;MovementAction action(&s.ai);s.bot.spline.finalized=false;uint32 old=s.bot.spline.id;
      check("real Flee completion accepts MoveTo wait without fabricating ownership",action.FinishFlee(&s.enemy,true,true,old) && !s.ai.context.movement.aiFleeSpline);
      s.enemy.ignored=true;ai::fleerules::StopObsolete(&s.ai);
      check("unchanged script spline remains active after ignored source",!s.bot.spline.finalized && !s.bot.motion.stops);
      ++s.bot.spline.id;action.FinishFlee(&s.enemy,true,true,old);
      check("real Flee completion records only newly submitted spline",s.ai.context.movement.aiFleeSpline==s.bot.spline.id);
      ai::fleerules::StopObsolete(&s.ai);check("newly submitted ignored flee is stopped",s.bot.spline.finalized && s.bot.motion.stops==1);}
    {Scene s;s.enemy.ignored=true;FleeAction flee(&s.ai);flee.currentGuid={s.enemy.guid};Event normal{"panic"};
      check("production legacy Flee preflight rejects ignored sole pursuit",!flee.Execute(normal));
      Event aoe{"has area debuff"};check("AvoidAoe source preserves explicit escape",flee.Execute(aoe));
      Event script{"val::boss mechanic"};check("script source preserves explicit escape",flee.Execute(script));
      s.bot.attackers.insert(&s.other);check("production legacy Flee preflight retains mixed pursuit",flee.Execute(normal));
      RunAwayAction kite(&s.ai);kite.masterGuid={s.enemy.guid};Event aggro{"has aggro"};
      check("legacy kite uses all pursuers when master/current source ignored",kite.Execute(aggro));}
    {Scene s;Player nearTank,receivingTank;nearTank.tank=receivingTank.tank=true;nearTank.guid=10;receivingTank.guid=11;
      nearTank.x=10;receivingTank.x=-20;Group group;GroupReference second{&receivingTank,nullptr};
      group.first={&nearTank,&second};s.bot.group=&group;s.enemy.threat.values[&receivingTank]=1;
      check("tank with actual pursuer threat outranks a nearer idle tank",ai::fleerules::ReceivingTank(&s.bot,&s.enemy)==&receivingTank);
      std::vector<G3D::Vector3> path;check("OT returns toward receiving tank even across the pursuing mob",
        FleeManager::CalculatePursuitPath(&s.ai,&s.enemy,path) && path.back().x<0);
      receivingTank.alive=false;check("dead receiving tank is excluded",ai::fleerules::ReceivingTank(&s.bot,&s.enemy)==&nearTank);
      receivingTank.alive=true;++receivingTank.instance;
      check("same map different instance tank is excluded",ai::fleerules::ReceivingTank(&s.bot,&s.enemy)==&nearTank);
      receivingTank.instance=s.bot.instance;++receivingTank.map;
      check("different map tank is excluded",ai::fleerules::ReceivingTank(&s.bot,&s.enemy)==&nearTank);
      receivingTank.map=s.bot.map;receivingTank.crowd=true;
      check("controlled tank cannot be receiving anchor",ai::fleerules::ReceivingTank(&s.bot,&s.enemy)==&nearTank);
      receivingTank.crowd=false;s.enemy.threat.values.clear();receivingTank.victim=&s.enemy;
      check("tank actively attacking pursuer also counts as receiving",ai::fleerules::ReceivingTank(&s.bot,&s.enemy)==&receivingTank);}
    {Scene s;Player tank;tank.tank=true;tank.guid=10;tank.x=-20;Group group;group.first.member=&tank;s.bot.group=&group;
      DynamicObject ground;ground.guid=30;ground.x=-16;ground.radius=8;ground.spell=27173;ground.caster=tank.GetObjectGuid();
      s.ai.context.dynamicObjects={{30}};s.bot.worldMap.grounds[30]=&ground;s.bot.x=-10;s.enemy.x=-11;
      check("real receiving tank Consecration uses native center and radius",ai::fleerules::Bounds(&s.ai,&s.enemy).x==-16
        && ai::fleerules::Bounds(&s.ai,&s.enemy).radius==8);
      std::vector<G3D::Vector3> path;
      check("already inside real Consecration holds instead of dragging farther",!FleeManager::CalculatePursuitPath(&s.ai,&s.enemy,path));
      ground.duration=0;check("expired Consecration falls back to receiving tank",ai::fleerules::Bounds(&s.ai,&s.enemy).x==-20);
      ground.duration=1000;ground.caster={999};check("foreign friendly ground is not receiving tank Consecration",ai::fleerules::Bounds(&s.ai,&s.enemy).x==-20);
      ground.caster=tank.GetObjectGuid();ground.spell=999;check("unrelated ground spell is excluded",ai::fleerules::Bounds(&s.ai,&s.enemy).x==-20);
      ground.spell=27173;ground.instance=2;check("ground in another instance is excluded",ai::fleerules::Bounds(&s.ai,&s.enemy).x==-20);
      ground.instance=1;ground.x=10;check("old Consecration abandoned by tank is excluded",ai::fleerules::Bounds(&s.ai,&s.enemy).x==-20);}
    {Scene s;bool bounded=true;std::vector<G3D::Vector3> path;
      for(int tick=0;tick<250;++tick){s.enemy.x=s.bot.x-2;s.enemy.y=s.bot.y;
        if(FleeManager::CalculatePursuitPath(&s.ai,&s.enemy,path)){
          for(auto const& point:path)bounded=bounded && std::hypot(point.x,point.y)<=8.001f;
          s.bot.x=path.back().x;s.bot.y=path.back().y;}
        bounded=bounded && s.ai.context.movement.aiFleeOrigin.getX()==0 && s.ai.context.movement.aiFleeOrigin.getY()==0;}
      check("250 chasing updates retain fixed eight-yard tankless origin including world zero",bounded);
      ++s.bot.instance;s.bot.x=50;auto bounds=ai::fleerules::Bounds(&s.ai,&s.enemy);
      check("new instance establishes its own local origin",bounds.x==50 && s.ai.context.movement.aiFleeInstance==s.bot.instance);
      s.bot.combat=false;ai::fleerules::StopObsolete(&s.ai);
      check("combat end clears local boundary even with no active flee spline",!s.ai.context.movement.aiFleeOriginSet);}
    {Scene s;Player tank;tank.tank=true;tank.x=20;Group group;group.first.member=&tank;s.bot.group=&group;
      std::vector<G3D::Vector3> path;bool approaches=true;float previous=20;
      for(int tick=0;tick<30;++tick){s.enemy.x=s.bot.x-2;
        if(FleeManager::CalculatePursuitPath(&s.ai,&s.enemy,path)){s.bot.x=path.back().x;s.bot.y=path.back().y;}
        float now=std::hypot(s.bot.x-tank.x,s.bot.y-tank.y);approaches=approaches && now<=previous;previous=now;}
      check("continuous OT reaches tank vicinity and does not drift away",approaches && previous<=5 && s.bot.x<=tank.x);}
    {Scene s;FleeAction flee(&s.ai);flee.currentGuid={s.enemy.guid};Event panic{"panic"};
      check("real automatic Flee entry calls bounded planner",flee.Execute(panic) && s.ai.context.movement.aiFleeOriginSet
        && s.bot.motion.OwnsBotMovement(MovementOwner::MeleeEscape));
      s.bot.motion.movement.Commit(MovementOwner::Escape);++s.bot.spline.id;int const interruptions=s.bot.interrupts;
      check("ground Escape owns existing automatic Flee without being stopped or interrupted",!flee.Execute(panic)
        && s.bot.motion.OwnsBotMovement(MovementOwner::Escape) && s.bot.interrupts==interruptions && !s.bot.motion.stops);}
    {Scene s;FleeAction flee(&s.ai);flee.currentGuid={s.enemy.guid};Event manual{"chat command"};Event mechanic{"val::boss mechanic"};
      check("manual flee bypasses bounded pursuit branch",flee.Execute(manual) && !s.ai.context.movement.aiFleeOriginSet && !s.bot.motion.submissions);
      check("script flee bypasses bounded pursuit branch",flee.Execute(mechanic) && !s.ai.context.movement.aiFleeOriginSet && !s.bot.motion.submissions);
      s.ai.movable=false;Event panic{"panic"};check("native control prevents automatic bounded movement",!flee.Execute(panic) && !s.bot.motion.submissions);}
    std::cout<<"checks="<<checks<<" failures="<<failures<<"; production controller and movement ownership, explicit world/navigation stubs\n";
    return failures?1:0;
}
'''
cpp = out/'melee_target_escape.cpp'
cpp.write_text(stub+'\n'+production+'\n'+integration+'\n'+test)
binary = out/'melee_target_escape'
subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-g','-O0',
                '-fsanitize=address,undefined','-no-pie',str(cpp),'-o',str(binary)],check=True,timeout=60)
result = subprocess.run([str(binary)],text=True,capture_output=True,timeout=30)
(out/'result.log').write_text(result.stdout+result.stderr)
(out/'manifest.json').write_text(json.dumps({'header_sha256':hashlib.sha256(header.read_bytes()).hexdigest(),
    'planner_sha256':hashlib.sha256((module/'playerbot/FleeManager.cpp').read_bytes()).hexdigest(),
    'policy_sha256':hashlib.sha256((module/'playerbot/FleeTargetPolicy.h').read_bytes()).hexdigest(),
    'native_rule_sha256':{name:hashlib.sha256(body.encode()).hexdigest() for name,body in (
        ('IsElite',native_elite),('IsWorldBoss',native_worldboss),('GetLevelForTarget',native_creature_level),
        ('IsTrivialForTarget',native_trivial),('IsTrivialLevelDifference',native_trivial_difference),('CreatureEliteType',native_creature_ranks))},
    'limits':'Actual controller, bounded planner, target policy, native creature-rank and relative trivial-level rules, automatic Flee branch and movement ownership; explicit world, role, physics, boss-level-difference configuration, spell-chain and navigation stubs. No live game, actual pathfinding, DynamicObject lifecycle or damage.'},indent=2))
print(result.stdout,end='')
result.check_returncode()

# Verify source ordering of UpdateAI's early dispatch before blocking gates.
# This does not execute the complete UpdateAI loop or its dependencies.
update = ai_source
begin = update.index('void PlayerbotAI::UpdateAI(')
end = update.index('void PlayerbotAI::',begin+10)
update = update[begin:end]
call = '    if (ai::meleeescape::Tick(ai, ai->meleeEscapeMovement))'
assert update.count(call)==1
for earlier in ['dpsfsm::TickSurvival(this)', 'if (!survivalChecked && dpsfsm::TickSurvival(this))']:
    assert update.index(earlier)<update.index(call), 'Register and escape live hazards before ordinary melee clearance'
for later in ['UpdateAIReaction(elapsed', 'CanUpdateAIInternal()']:
    assert update.index(call)<update.index(later), 'Escape must precede '+later
print('UpdateAI ordering: hazard survival precedes melee clearance; reaction and cast waits follow it')
