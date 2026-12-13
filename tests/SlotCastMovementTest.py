#!/usr/bin/env python3
"""Exercise production slot/cast executors with explicit path, spell and motion doubles."""
import argparse
import json
from pathlib import Path
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--output-dir', type=Path)
parser.add_argument('--negative-controls', action='store_true')
args = parser.parse_args()
root = Path(__file__).resolve().parents[1]
out = args.output_dir or Path(tempfile.mkdtemp(prefix='slot-cast-'))
out.mkdir(parents=True, exist_ok=True)


def extract(text, marker):
    start = text.index(marker)
    end = text.index('{', start) + 1
    depth = 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


position = (root / 'playerbot/EncounterPositioning.h').read_text(encoding='utf-8-sig')
actions = (root / 'playerbot/strategy/actions/PartyPositionActions.cpp').read_text(encoding='utf-8-sig')
action_header = (root / 'playerbot/strategy/actions/PartyPositionActions.h').read_text(encoding='utf-8-sig')
outer = (root / 'playerbot/PlayerbotAI.cpp').read_text(encoding='utf-8-sig')
core = root.parents[1] / 'game/MotionGenerators'
ownership = (core / 'MovementOwnership.h').read_text(encoding='utf-8-sig')
motion_header = (core / 'MotionMaster.h').read_text(encoding='utf-8-sig')
shared_damage = (root / 'playerbot/SharedDamagePositioning.h').read_text(encoding='utf-8-sig')
dps = (root / 'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8-sig')
update = extract(outer, 'void ai::dpsfsm::Update(')
window = extract(update, '        if (TickUrgentPosition(ai))')
# A source binding checks real ordering, rather than inventing an UpdateAI model.
window_start = update.index(window)
assert update.index('if (zulaman.boss && zulaman.boss->GetEntry() == NPC_JANALAI)') < window_start
assert update.index('if (dpsfsm::TickSurvival(ai))') < window_start
assert window_start < update.index('if (!survivalChecked && dpsfsm::TickSurvival(ai))')
assert window_start < update.index('dpsfsm::TickInterrupt(ai)')
assert window_start < update.index('SetAIInternalUpdateDelay(currentSpell->GetCastedTime()')
native_update = extract(outer, 'void PlayerbotAI::UpdateAI(')
assert native_update.count('dpsfsm::Update(this, elapsed, minimal)') == 1
assert 'TickSurvival(' not in native_update
assert 'MoveToPartySlotAction' not in update
assert 'IsNonMeleeSpellCasted' not in window
survival = extract(dps, '    bool TickSurvival(PlayerbotAI* ai)')
assert 'MoveToPartySlotAction' not in survival
assert 'ExecuteSeatMove(' not in survival

fixture = r'''
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <list>
#include <map>
#include <mutex>
#include <string>
#include <vector>
using uint32=uint32_t;using int32=int32_t;
enum { CURRENT_GENERIC_SPELL=0,CURRENT_CHANNELED_SPELL=1,DIST_CALC_NONE=7,
       NPC_AKILZON=23574,UNIT_STAT_PROPELLED=1,FORCED_MOVEMENT_RUN=1,
       PATHFIND_NOPATH=1,PATHFIND_INCOMPLETE=2 };
// MOVEMENT_OWNERSHIP
namespace G3D {
struct Vector3 {
    float x=0,y=0,z=0;
    Vector3()=default;Vector3(float a,float b,float c):x(a),y(b),z(c){}
    Vector3 operator+(Vector3 p)const{return{x+p.x,y+p.y,z+p.z};}
    Vector3 operator-(Vector3 p)const{return{x-p.x,y-p.y,z-p.z};}
    Vector3 operator*(float s)const{return{x*s,y*s,z*s};}
    float squaredLength()const{return x*x+y*y+z*z;}float length()const{return std::sqrt(squaredLength());}
};
}
namespace Movement {using PointsArray=std::vector<G3D::Vector3>;enum class PathOrigin{Navmesh};}
std::vector<std::string> events;
struct Player;struct PlayerbotAI;
struct Map {bool dungeon=true;bool IsDungeon()const{return dungeon;}} world,other;
struct SpellEntry {uint32 Id=1;};
struct Spell {SpellEntry const* m_spellInfo;bool interruptible=true;bool CanBeInterrupted()const{return interruptible;}};
struct Spline {
    bool finalized=true,falling=false;G3D::Vector3 destination;
    bool Finalized()const{return finalized;}bool IsFalling()const{return falling;}
    G3D::Vector3 FinalDestination()const{return destination;}
    int _currentSplineIdx()const{return 0;}int last()const{return 0;}
    Spline const& _Spline()const{return *this;}G3D::Vector3 getPoint(int)const{return destination;}
};
namespace env {bool launch=true,path=true,hazard=true,idle=true,permit=true,reserve=true;int pathType=0;}
struct MotionMaster {
    Spline* spline=nullptr;unsigned launches=0,holds=0,stops=0,reservations=0;
    MovementOwner m_requestedOwner=MovementOwner::Ordinary;
    MovementOwner lastHold=MovementOwner::Native,lastStop=MovementOwner::Native;
    MovementOwnership ownership;
    // MOVEMENT_SCOPE
    bool CanChangeMovement()const{return env::reserve&&ownership.MaySubmit(m_requestedOwner);}
    bool ReserveBotMovement(MovementOwner owner){MovementScope scope(*this,owner);++reservations;return CanChangeMovement()&&ownership.Reserve(owner);}
    bool OwnsBotMovement(MovementOwner owner)const{return ownership.Owns(owner);}
    void MovePath(Movement::PointsArray const& path,int,bool,bool){
        if(!CanChangeMovement())return;
        ++launches;events.push_back("launch");
        if(env::launch){spline->destination=path.back();spline->finalized=false;ownership.Commit(m_requestedOwner);}
    }
    void HoldBotPosition(MovementOwner owner){MovementScope scope(*this,owner);if(!CanChangeMovement())return;++holds;lastHold=owner;spline->finalized=true;ownership.InvalidateMotion();ownership.Reserve(owner);}
    void StopOwnedBotMovement(MovementOwner owner){++stops;lastStop=owner;if(ownership.Owns(owner))spline->finalized=true;ownership.Release(owner);}
};
struct Unit {
    int guid=1,mapId=568,entry=0;float x=0,y=0,z=0;bool alive=true,world=true,combat=true;
    Map* map=&::world;Unit* victim=nullptr;
    bool IsAlive()const{return alive;}bool IsInWorld()const{return world;}bool IsInCombat()const{return combat;}
    bool IsInMap(Unit* u)const{return map==u->map;}uint32 GetMapId()const{return mapId;}
    Map* GetMap()const{return map;}int GetEntry()const{return entry;}Unit* GetVictim()const{return victim;}
    float GetPositionX()const{return x;}float GetPositionY()const{return y;}float GetPositionZ()const{return z;}
};
struct Creature:Unit{};
struct GroupReference {Player* p=nullptr;GroupReference* following=nullptr;
    Player* getSource(){return p;}GroupReference* next(){return following;}};
struct Group {GroupReference* first=nullptr;GroupReference* GetFirstMember(){return first;}};
struct Player:Unit {
    bool tank=false,moving=false,propelled=false,maiden=false,reach=true;
    Group* group=nullptr;Spell* casts[2]={nullptr,nullptr};Spline spline;Spline* movespline=&spline;MotionMaster motion;
    Player(){motion.spline=&spline;}
    Group* GetGroup()const{return group;}uint32 GetGUIDLow()const{return guid;}uint32 GetObjectGuid()const{return guid;}uint32 GetInstanceId()const{return 1;}
    MotionMaster* GetMotionMaster(){return &motion;}bool HasAura(int)const{return false;}
    bool IsMounted()const{return false;}
    bool IsNonMeleeSpellCasted(bool,bool=false,bool=false)const{return casts[0]||casts[1];}
    Spell* GetCurrentSpell(int type)const{return casts[type];}
    void InterruptSpell(int type){events.push_back("interrupt");casts[type]=nullptr;}
    bool hasUnitState(int)const{return propelled;}bool IsMoving()const{return moving||!spline.finalized;}
    bool CanReachWithMeleeAttack(Unit*)const{return reach;}
    void UpdateGroundPositionZ(float,float,float&){}
    float GetDistance(float a,float b,float c,int)const{return G3D::Vector3(x-a,y-b,z-c).squaredLength();}
    float GetDistance(float a,float b,float c)const{return G3D::Vector3(x-a,y-b,z-c).length();}
    char const* GetName()const{return "fixture";}
};
struct Event{};
struct PlayerbotAI {
    Player* bot=nullptr;bool resurrect=false,canMove=true,jumping=false;unsigned interrupts=0,resets=0;
    Player* GetBot()const{return bot;}bool CanMove()const{return canMove;}
    bool IsJumping()const{return jumping;}bool IsResurrectingPartyMember()const{return resurrect;}
    void SpellInterrupted(uint32){++interrupts;events.push_back("receipt");}
    void ResetAIInternalUpdateDelay(){++resets;}
    static bool IsTank(Player* bot){return bot->tank;}
    void EntryWindow();
};
struct BotMem {
    bool priorityControlsChecked=false,priorityProtectionChecked=false,mechanicPositionChecked=false;
    bool aoeLayerChecked=false;
    struct { bool ownsPosition=false,consumesTick=false,allowsSupport=false; } mechanicPosition;
    bool positionSlotAttempted=false,positionSlotOwned=false,positionSlotConsumed=false;
    bool castThisTick=false,holdThisTick=false,openingHoldThisTick=false,decisionThisTick=false;
    char const* holdIntent=nullptr;uint32 spreadAdjustAt=0,spreadLogAt=0;
} memory;
BotMem* Mem(uint32){return &memory;}
namespace ai::dpsfsm {
bool emergency=false;unsigned instantCalls=0;
bool HasPendingEmergencyHeal(PlayerbotAI*){return emergency;}
bool TickEmergencyInstants(PlayerbotAI*){++instantCalls;return false;}
uint32 TankThreatSequence(Player*){return 3;}
}
namespace dpsfsm=ai::dpsfsm;
namespace WorldTimer {uint32 getMSTime(){return 10000;}uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}}
struct Logger {template<class... T>void outError(T...){}template<class... T>void outDebug(T...){}}sLog;
namespace partypos {
struct Slot{uint32 guid=1;int role=0;float x=10,y=0,z=0;};
bool assigned=true,mechanic=true,mayInterrupt=false,tactical=false,wall=false,seated=false;
Slot goal;char const* reason="mechanic";
using MechanicActiveFn=bool(*)(Player*);using MechanicInterruptFn=bool(*)(Player*);using SeatActiveFn=bool(*)(Player*);
bool active(Player*){return mechanic;}bool may(Player*){return mayInterrupt;}bool seat(Player*){return seated;}
MechanicActiveFn MechanicActiveProvider(){return active;}MechanicInterruptFn MechanicInterruptProvider(){return may;}
SeatActiveFn SeatActiveProvider(){return seat;}
bool MechanicOwnsPosition(Player*){return mechanic;}bool TankWallAssigned(Player*){return wall;}
bool cover=false,cone=false;
bool CastCoverActive(Player*){return cover;}
Unit* TrackedConeEnemy(Player*){static Unit enemy;return cone?&enemy:nullptr;}
bool TacticalSpreadAssigned(Player*){return tactical;}
bool SlotFor(Player*,Slot& out,char const** why){out=goal;if(why)*why=reason;return assigned;}
std::list<Unit*> ScanHostiles(Player*,float){return {};}
bool PathSafeFromHazards(Player*,float,float,float,float,float,float){return env::hazard;}
bool SafeFromIdleHostiles(Player*,float,float,std::list<Unit*> const&){return env::idle;}
bool PathLooksWalkable(Map*,float,float,float,float,float,float){return env::path;}
}
namespace ai::spread {
using Point=G3D::Vector3;
enum class RouteEnd {Exact,Advance};
struct Profile {
    struct{bool slotFirst=false,liveMelee=false;}layout;
    struct{float arrivalTolerance=.5f;}geometry;
    uint32 mainTank=1;
} profile;
Unit* boss=nullptr;unsigned routeCalls=0;
Point At(Player* p){return{p->x,p->y,p->z};}float Distance(Point a,Point b){return(a-b).length();}
bool Slot(Player*,Point& p,Profile& out,void*,Unit** enemy){p={partypos::goal.x,partypos::goal.y,partypos::goal.z};out=profile;*enemy=boss;return partypos::assigned;}
bool Route(Player* p,Point const& target,Movement::PointsArray& path,float&,float,char const** = nullptr){
    ++routeCalls;if(!env::path)return false;path={At(p),target};return true;}
bool PreparedRoute(Player* p,Point const& target,Movement::PointsArray& path,float& cost,char const** why){return Route(p,target,path,cost,.5f,why);}
}
namespace ai::aurahazard {bool active=false;bool Active(Player*){return active;}}
namespace ai::pullback {
using Point=G3D::Vector3;
bool MoveAllowed(Player* bot,float x,float y,float z,std::vector<Point>* out=nullptr){
    if(!env::permit||!env::hazard)return false;
    if(out)*out={{bot->x,bot->y,bot->z},{x,y,z}};
    return true;
}
bool PathAllowed(Player*,Movement::PointsArray const&){return env::permit&&env::hazard;}
bool MoveFacingEnemy(Player* bot,Movement::PointsArray const& path,Unit*,bool,Movement::PathOrigin = Movement::PathOrigin::Navmesh,bool = false){
    bot->motion.MovePath(path,FORCED_MOVEMENT_RUN,false,false);return env::launch;
}
}
namespace ai::combatmovement {
struct State{unsigned bossCarry=0;bool bossCarryWasMoving=false;};State state;
State& StateOf(Player*){return state;}
}
namespace ai::tankcarry {
enum class Progress{Ready,Wait};Progress progress=Progress::Ready;
unsigned polls=0,launches=0,stops=0;Movement::PointsArray lastStep;
MovementOwner lastOwner=MovementOwner::Native;
void Stop(Player*,unsigned&,MovementOwner owner){++stops;lastOwner=owner;}
Progress Poll(Player*,unsigned&,MovementOwner owner,uint32 sequence){++polls;lastOwner=owner;return sequence==3?progress:Progress::Wait;}
bool Launch(Player*,Movement::PointsArray const& path,Unit*,MovementOwner owner,unsigned&,uint32 sequence,void*,bool,Movement::PathOrigin,bool){++launches;lastOwner=owner;lastStep=path;return sequence==3;}
Movement::PointsArray ShortPrefix(Movement::PointsArray const& path){return path;}
}
namespace ai::akilzon {
bool advance=false;
bool GauntletAdvanceSlot(Player*,partypos::Slot& out){out=partypos::goal;return advance;}
bool GauntletRangedPosition(Player*){return false;}
std::vector<Unit*> GauntletEnemies(Player*){return {};}
bool GauntletRouteAllowed(Player*,partypos::Slot const&,std::vector<pullback::Point>*){return false;}
// Eagle-road travel stays outside this seat/cast fixture; the extracted Update
// window only needs the symbols to exist, and they are never active here.
template<class...A> bool GauntletPositionActive(A...){return false;}
enum class GauntletRide { None, Riding, Arrived };
GauntletRide GauntletRideOf(Player*){return GauntletRide::None;}
template<class...A> void GauntletBeginFrame(A...){}
}
namespace ai::botmove { struct MoveOptions{float tolerance=1.0f;}; }
template<class...A> bool TickGauntletRide(A...){return false;}
struct PathFinder {
    Player* bot;G3D::Vector3 target;explicit PathFinder(Player* p):bot(p){}
    bool calculate(float x,float y,float z){target={x,y,z};return env::path;}
    int getPathType()const{return env::pathType;}
    Movement::PointsArray getPath()const{return{{bot->x,bot->y,bot->z},target};}
};
namespace ai::shareddamage {
struct Choice{partypos::Slot slot;};bool shared=false;
struct MotionState{G3D::Vector3 goal;};
std::map<uint32,MotionState>& Motions(){static std::map<uint32,MotionState> motions;return motions;}
std::mutex& MotionMutex(){static std::mutex mutex;return mutex;}
bool GetChoice(Player*,Choice& choice){choice.slot=partypos::goal;return shared;}float ArrivalTolerance(Player*){return .75f;}
bool RouteSafe(Player*,std::list<Unit*> const&){return env::hazard;}
}
namespace ai::encounterposition::mechanics {
bool raining=false;Creature* activeBoss=nullptr;
struct Instance{bool HasAkilzonRain()const{return raining;}}instance;
struct Fight{Creature* boss=nullptr;Instance* instance=nullptr;};
Fight FindZulAmanFight(Player*){return {activeBoss,&instance};}
Player* AkilzonStormTarget(Creature*){return nullptr;}
bool ZulAmanSlot(Player*,Fight const&,partypos::Slot& slot,char const**){slot=partypos::goal;return raining;}
bool MurmurActive(Player*){return false;}
bool MurmurMayShareAuraHazard(Player*){return false;}
constexpr float AkilzonStormArrival=1.0f;
Unit* PrinceTankWallTarget(Player*){return nullptr;}
bool MaidenBlocksBaseMovement(Player* bot){return bot->maiden;}
bool MoveToPoint(Player* bot,ai::spread::Point const& goal,Unit*,float,bool,char const**,ai::spread::RouteEnd){
    if(!env::path||!env::hazard||!env::permit||!env::reserve)return false;
    bot->motion.MovePath({{bot->x,bot->y,bot->z},goal},FORCED_MOVEMENT_RUN,false,false);
    return !bot->movespline->Finalized();
}
}
namespace ai::encounterposition {
// POSITION_RESULT
unsigned mechanicTicks=0,baseTicks=0;bool mechanicOwns=false,mechanicSupport=false,baseOwns=false;
bool dedicatedPosition=false;
Result TickMechanic(PlayerbotAI* ai){++mechanicTicks;Result result;bool nightbaneMoving=false;
    // DEDICATED_POSITION
    return {mechanicOwns,false,mechanicSupport};}
Result TickBase(PlayerbotAI*,uint32&,uint32&){++baseTicks;return {baseOwns,false,false};}
unsigned drives=0;
bool fixed=false,fixedPending=true;
struct FixedBossPoint{};
bool MechanicFixedBossPoint(Player*,partypos::Slot const&,FixedBossPoint&){return fixed;}
bool FixedBossPointPending(FixedBossPoint const&){return fixedPending;}
void DriveBossToPoint(PlayerbotAI*,Player* bot,Unit*,ai::spread::Point const&,ai::spread::Profile const&,MovementOwner owner,uint32&,uint32&,bool* reserved=nullptr){
    ++drives;if(reserved)*reserved=bot->GetMotionMaster()->ReserveBotMovement(owner);
}
void DriveBossToPoint(PlayerbotAI*,Player*,FixedBossPoint const&,MovementOwner,uint32&,uint32&){++drives;}
Movement::PointsArray BossCarryStep(Movement::PointsArray const& path){return path;}
}
namespace ai {
namespace gruul {bool owns=false;bool OwnsPosition(Player*){return owns;}}
namespace zuljin {bool Eagle(Player*){return false;}bool EagleReturnSafe(Player*,Movement::PointsArray const&){return true;}}
namespace castavoid {bool RemainingPathSafe(Player*,Movement::PointsArray const&,Unit*,std::list<Unit*> const*){return env::hazard;}}
namespace maulgarmovement {bool TickPreparation(PlayerbotAI*,bool&){return false;}}
namespace nightbane {bool Tick(PlayerbotAI*,bool&,bool* = nullptr);}
namespace dpsfsm {
bool TickMaulgarWhirlwind(PlayerbotAI*,BotMem*){return false;}
bool TickMaulgarFront(PlayerbotAI*,BotMem*){return false;}
bool TickMaulgarTankHealerPosition(PlayerbotAI*,BotMem*,encounterposition::Result&){return false;}
bool TickMaulgarMagePosition(PlayerbotAI*,BotMem*,encounterposition::Result&){return false;}
void ResetJanalaiAoeEntries(Player*,BotMem*){}
}
// RECEIPT_ENUM
void TraceMurmurMove(Player*,char const*){}
struct MoveToPartySlotAction {
    PlayerbotAI* ai;Player* bot;explicit MoveToPartySlotAction(PlayerbotAI* p):ai(p),bot(p->GetBot()){}
    bool positionReserved=false;
    bool isPossible();bool Execute(Event&);PartySlotMoveResult ExecuteForFsm(Event&,bool urgent=false);
    void SetReaction(bool){}
    bool MoveTo(int,float,float,float,bool,bool){return false;}bool IsReaction()const{return false;}
};
}
'''
fixture = fixture.replace('// RECEIPT_ENUM', extract(action_header, '    enum class PartySlotMoveResult') + ';')
fixture = fixture.replace('// MOVEMENT_OWNERSHIP', ownership)
fixture = fixture.replace('// MOVEMENT_SCOPE', extract(motion_header, '        class MovementScope') + ';')
fixture += '\nnamespace ai::shareddamage {\n' + extract(shared_damage, '    inline bool Maintain(') + '\n}\n'
fixture = fixture.replace('// POSITION_RESULT', extract(position, '        struct Result') + ';')
# Execute the real dedicated-boss receipt inside the controlled mechanic dispatcher.
dedicated = extract(position, '            if (nightbane::Tick(ai, nightbaneMoving, &result.consumesTick))')
fixture = fixture.replace('namespace ai::encounterposition {\n' + extract(position, '        struct Result'),
                          'namespace ai::nightbane {bool Tick(PlayerbotAI*,bool&,bool*);}\nnamespace ai::encounterposition {\n' + extract(position, '        struct Result'))
fixture = fixture.replace('// DEDICATED_POSITION', dedicated)
fixture += '\nnamespace ai::nightbane {bool Tick(PlayerbotAI*,bool& moving,bool* hold){moving=false;if(hold)*hold=false;return ai::encounterposition::dedicatedPosition;}}\n'
fixture += '\nnamespace ai::encounterposition {\n' + '\n'.join(extract(position, marker) for marker in (
    '        inline std::map<uint32, uint32>& SeatAdjustAt(',
    '        inline std::map<uint32, uint32>& SeatLogAt(',
    '        inline bool SlotMayInterruptCast(', '        inline void InterruptSlotCast(',
    '        inline MovementOwner MechanicMovementOwner(',
    '        inline bool ExecuteSeatMove(')) + '\n}\n'
fixture += '\nnamespace ai {\n' + extract(actions, 'bool MoveToPartySlotAction::isPossible(')
fixture += '\n' + extract(actions, 'bool MoveToPartySlotAction::Execute(')
fixture += '\n' + extract(actions, 'PartySlotMoveResult MoveToPartySlotAction::ExecuteForFsm(') + '\n}\n'
position_declaration = re.search(r'    static ai::encounterposition::Result TickPosition\(PlayerbotAI\*, BotMem\*, PositionPhase,\s*bool playerPull = false, bool skipSpread = false\);', dps).group(0)
fixture += '\nnamespace ai::dpsfsm {\n' + extract(dps, '    enum class PositionPhase') + ';\n' + position_declaration
fixture += '\n' + extract(dps, '    static ai::encounterposition::Result TickPosition(PlayerbotAI* ai, BotMem* m,')
fixture += '\n' + extract(dps, '    bool TickUrgentPosition(')
fixture += '\n' + extract(dps, '    void BeginFrame(') + '\n}\n'
fixture += '\nvoid PlayerbotAI::EntryWindow(){using namespace ai::dpsfsm;PlayerbotAI* ai=this;\n' + window + '\n}\n'
fixture += r'''
int checks=0,failures=0;
void check(char const* label,bool good){++checks;if(!good){++failures;std::cout<<"FAIL "<<label<<'\n';}}
struct Scene {
    Player bot,peer;Creature boss;PlayerbotAI ai;SpellEntry info{123};Spell cast{&info};
    GroupReference ref;Group group;
    Scene(){
        ai::gruul::owns=false;
        events.clear();env::launch=env::path=env::hazard=env::idle=env::permit=env::reserve=true;env::pathType=0;
        partypos::assigned=partypos::mechanic=true;partypos::mayInterrupt=partypos::tactical=partypos::wall=partypos::seated=false;
        partypos::cover=partypos::cone=ai::aurahazard::active=false;
        ai::shareddamage::Motions().clear();
        ai::shareddamage::shared=false;
        partypos::reason="mechanic";partypos::goal={};partypos::goal.x=10;
        ai.bot=&bot;bot.casts[0]=&cast;ref.p=&peer;group.first=&ref;bot.group=&group;
        ai::dpsfsm::emergency=false;ai::dpsfsm::instantCalls=0;
        ai::spread::profile={};ai::spread::boss=&boss;ai::spread::routeCalls=0;
        ai::tankcarry::progress=ai::tankcarry::Progress::Ready;
        ai::tankcarry::polls=ai::tankcarry::launches=ai::tankcarry::stops=0;ai::encounterposition::drives=0;
        ai::encounterposition::fixed=false;ai::encounterposition::fixedPending=true;ai::akilzon::advance=false;
        memory={};ai::encounterposition::mechanicTicks=ai::encounterposition::baseTicks=0;
        ai::encounterposition::mechanicOwns=ai::encounterposition::mechanicSupport=ai::encounterposition::baseOwns=false;
        ai::encounterposition::dedicatedPosition=false;
        ai::encounterposition::mechanics::raining=false;ai::encounterposition::mechanics::activeBoss=nullptr;
        ai::encounterposition::SeatAdjustAt().clear();ai::encounterposition::SeatLogAt().clear();
        boss.victim=&bot;bot.victim=&boss;
    }
    bool move(){ai::MoveToPartySlotAction action(&ai);Event event;return action.isPossible()&&action.Execute(event);}
    bool execute(){ai::MoveToPartySlotAction action(&ai);Event event;return action.Execute(event);}
    ai::PartySlotMoveResult fsm(){ai::MoveToPartySlotAction action(&ai);Event event;return action.ExecuteForFsm(event);}
    void seats(){partypos::mechanic=false;partypos::seated=true;partypos::reason="seats";}
    void storm(){boss.entry=NPC_AKILZON;ai::encounterposition::mechanics::activeBoss=&boss;ai::encounterposition::mechanics::raining=true;}
    bool ordered()const{return events.size()==3&&events[0]=="launch"&&events[1]=="interrupt"&&events[2]=="receipt";}
};
int main(){
    using namespace ai::encounterposition;
    using Result=ai::PartySlotMoveResult;
    {Scene s;ai::shareddamage::shared=true;ai::shareddamage::Choice choice;
        s.bot.motion.ownership.Commit(MovementOwner::BossMechanic);s.bot.spline.finalized=false;s.bot.spline.destination={10,0,0};
        check("shared damage maintains its running Boss route",ai::shareddamage::Maintain(&s.bot,choice)&&s.bot.motion.holds==0&&!s.bot.spline.finalized);
        s.bot.x=10;ai::shareddamage::Maintain(&s.bot,choice);
        check("shared damage arrival holds the same Boss intent",s.bot.motion.lastHold==MovementOwner::BossMechanic);}
    {Scene s;ai::shareddamage::shared=true;ai::shareddamage::Choice choice;
        s.bot.motion.ownership.Commit(MovementOwner::BossMechanic);s.bot.spline.finalized=false;s.bot.spline.destination={10,0,0};
        ai::shareddamage::Maintain(&s.bot,choice);ai::shareddamage::shared=false;
        check("shared damage expiration cancels its Boss route",!ai::shareddamage::Maintain(&s.bot,choice)&&s.bot.spline.finalized&&!s.bot.motion.OwnsBotMovement(MovementOwner::BossMechanic));}
    {Scene s;ai::shareddamage::shared=true;ai::shareddamage::Choice choice;
        s.bot.motion.ownership.Commit(MovementOwner::BossMechanic);s.bot.spline.finalized=false;s.bot.spline.destination={10,0,0};
        ai::shareddamage::Maintain(&s.bot,choice);ai::shareddamage::shared=false;s.bot.spline.destination={20,0,0};
        ai::shareddamage::Maintain(&s.bot,choice);
        check("expired shared damage leaves a later Boss destination running",!s.bot.spline.finalized&&s.bot.motion.OwnsBotMovement(MovementOwner::BossMechanic));}
    {Scene s;ai::shareddamage::shared=true;ai::shareddamage::Choice choice;
        s.bot.motion.ownership.Commit(MovementOwner::BossMechanic);s.bot.spline.finalized=false;s.bot.spline.destination={10,0,0};
        ai::shareddamage::Maintain(&s.bot,choice);ai::shareddamage::shared=false;s.bot.motion.ownership.Commit(MovementOwner::Escape);
        ai::shareddamage::Maintain(&s.bot,choice);
        check("expired shared damage leaves another owner's route running",!s.bot.spline.finalized&&s.bot.motion.OwnsBotMovement(MovementOwner::Escape));}
    {Scene s;s.seats();s.bot.casts[0]=nullptr;s.bot.motion.ownership.Commit(MovementOwner::Reaction);
        bool reserved=false;
        check("shared seat accepts the Boss intent over a prior reaction",ExecuteSeatMove(&s.ai,&s.bot,MovementOwner::BossMechanic,&reserved)&&reserved
            &&s.bot.motion.OwnsBotMovement(MovementOwner::BossMechanic)&&!s.bot.motion.ownership.MaySubmit(MovementOwner::Escape));
        s.bot.motion.ownership.BeginUpdate();
        check("shared seat continues the same Boss intent across updates",ExecuteSeatMove(&s.ai,&s.bot,MovementOwner::BossMechanic)
            &&s.bot.motion.OwnsBotMovement(MovementOwner::BossMechanic));
        s.bot.x=10;
        check("arrival stops and holds the caller's Boss intent",!ExecuteSeatMove(&s.ai,&s.bot,MovementOwner::BossMechanic)
            &&s.bot.motion.lastStop==MovementOwner::BossMechanic&&s.bot.motion.lastHold==MovementOwner::BossMechanic
            &&!s.bot.motion.ownership.MaySubmit(MovementOwner::Reaction));}
    {Scene s;s.seats();s.bot.casts[0]=nullptr;s.bot.motion.ownership.Commit(MovementOwner::Escape);s.bot.spline.finalized=false;
        check("ordinary seat cannot cancel an independent escape",!ExecuteSeatMove(&s.ai,&s.bot,MovementOwner::Seat)
            &&s.bot.motion.OwnsBotMovement(MovementOwner::Escape)&&!s.bot.spline.finalized);}
    {Scene s;s.seats();s.bot.tank=true;s.bot.casts[0]=nullptr;
        (void)ExecuteSeatMove(&s.ai,&s.bot,MovementOwner::BossMechanic);
        check("tank carry inherits the selected Boss intent",ai::tankcarry::launches==1&&ai::tankcarry::lastOwner==MovementOwner::BossMechanic);}
    {Scene s;partypos::cover=partypos::cone=ai::aurahazard::active=true;
        check("Boss provider selects the final position intent",MechanicMovementOwner(&s.bot)==MovementOwner::BossMechanic);
        partypos::mechanic=false;
        check("independent cast cover retains its cleanup identity",MechanicMovementOwner(&s.bot)==MovementOwner::CastAvoidance);
        partypos::cover=false;
        check("independent named aura retains its cleanup identity",MechanicMovementOwner(&s.bot)==MovementOwner::AuraSeparation);
        ai::aurahazard::active=false;
        check("tracked cone slot inherits its executor identity",MechanicMovementOwner(&s.bot)==MovementOwner::TrackedCone);}
    {Scene s;partypos::assigned=false;check("FSM missing slot does not claim movement",s.fsm()==Result::NotOwned);}
    {Scene s;env::reserve=false;check("FSM rejected reservation does not claim movement",s.fsm()==Result::NotOwned&&s.bot.motion.launches==0);}
    {Scene s;check("FSM routed mechanic holds rotation after launch",s.fsm()==Result::HoldRotation&&s.ai.interrupts==1&&s.ordered());}
    {Scene s;env::path=false;check("FSM reserved failed route keeps position and permits rotation",s.fsm()==Result::ContinueRotation&&s.bot.casts[0]&&s.bot.motion.launches==0);}
    {Scene s;s.bot.x=10;check("FSM already reached mechanic leaves provider ownership separate",s.fsm()==Result::NotOwned&&partypos::MechanicOwnsPosition(&s.bot)&&events.empty());}
    {Scene s;ai::dpsfsm::emergency=true;check("FSM keeps readiness gate for emergency cast",s.fsm()==Result::NotOwned&&s.bot.casts[0]&&s.bot.motion.launches==0);}
    {Scene s;s.seats();s.bot.x=10;check("FSM arrived seat claims position without consuming rotation",s.fsm()==Result::ContinueRotation&&s.bot.casts[0]&&s.bot.motion.launches==0);}
    {Scene s;s.seats();s.bot.maiden=true;check("FSM seat does not replace Maiden movement",s.fsm()==Result::ContinueRotation&&s.bot.motion.launches==0&&s.bot.casts[0]);}
    {Scene s;s.seats();s.bot.tank=true;s.bot.casts[0]=nullptr;
        check("FSM tank seat short step continues threat rotation",s.fsm()==Result::ContinueRotation&&ai::tankcarry::launches==1);}
    {Scene s;s.seats();s.bot.tank=true;s.bot.casts[0]=nullptr;ai::tankcarry::progress=ai::tankcarry::Progress::Wait;
        check("FSM tank threat wait retains position without holding rotation",s.fsm()==Result::ContinueRotation&&ai::tankcarry::polls==1&&ai::tankcarry::launches==0);}
    {Scene s;s.bot.tank=true;s.bot.casts[0]=nullptr;fixed=true;
        check("FSM Janalai fixed driver retains its normal threat tick",s.fsm()==Result::ContinueRotation&&drives==1);}
    {Scene s;s.bot.tank=true;s.bot.casts[0]=nullptr;ai::akilzon::advance=true;
        check("FSM gauntlet carry movement retains normal threat tick",s.fsm()==Result::ContinueRotation&&s.bot.motion.launches==1);}
    {Scene s;ai::MoveToPartySlotAction action(&s.ai);Event event;
        bool const first=action.ExecuteForFsm(event)==Result::HoldRotation;env::reserve=false;
        check("FSM action reuse cannot retain the previous successful reservation",first&&action.ExecuteForFsm(event)==Result::NotOwned);}
    {Scene s;check("ordinary mechanic cast yields to a routed slot",s.move()&&s.bot.motion.launches==1&&s.ai.interrupts==1&&s.ordered());}
    {Scene s;s.bot.x=10;check("arrived mechanic preserves cast",!s.move()&&s.bot.casts[0]&&events.empty());}
    for(int gate=0;gate<4;++gate){Scene s;
        if(gate==0)env::path=false;
        if(gate==1)env::hazard=false;
        if(gate==2)env::permit=false;
        if(gate==3)env::reserve=false;
        check("failed mechanic route/owner preserves cast",!s.move()&&s.bot.casts[0]&&s.ai.interrupts==0);
    }
    {Scene s;ai::dpsfsm::emergency=true;check("ordinary mechanic cannot take emergency cast",!s.move()&&s.bot.casts[0]&&s.bot.motion.launches==0);}
    {Scene s;ai::dpsfsm::emergency=true;partypos::mayInterrupt=true;
        check("dangerous mechanic overrides emergency protection",s.move()&&s.ai.interrupts==1&&s.ordered());}
    {Scene s;ai::dpsfsm::emergency=true;partypos::mayInterrupt=true;partypos::tactical=true;
        check("dangerous selected mechanic wins over a lower tactical assignment",s.move()&&s.ai.interrupts==1);}
    {Scene s;s.ai.resurrect=true;check("ordinary mechanic preserves resurrection",!s.move()&&s.bot.casts[0]&&s.bot.motion.launches==0);}
    {Scene s;s.bot.combat=false;s.peer.combat=false;check("OOC formation cannot enable ordinary interruption",!SlotMayInterruptCast(&s.ai)&&!s.move());}
    {Scene s;s.bot.combat=false;check("late party member may move in a live party fight",SlotMayInterruptCast(&s.ai)&&s.move());}
    {Scene s;s.bot.combat=false;s.peer.map=&other;check("cross-map combat does not enable interruption",!SlotMayInterruptCast(&s.ai));}
    {Scene s;s.bot.combat=false;s.peer.alive=false;check("dead peer combat does not enable interruption",!SlotMayInterruptCast(&s.ai));}
    {Scene s;s.bot.combat=false;s.peer.world=false;check("out-of-world peer combat does not enable interruption",!SlotMayInterruptCast(&s.ai));}
    {Scene s;s.cast.interruptible=false;check("native noninterruptible cast is not cancelled",s.move()&&s.ai.interrupts==0&&s.bot.casts[0]);}
    {Scene s;s.bot.casts[0]=nullptr;s.bot.casts[1]=&s.cast;check("ordinary channel uses the same interruption path",s.move()&&s.ai.interrupts==1&&s.ordered());}
    {Scene s;s.seats();check("ordinary seat cast yields after successful launch",s.move()&&s.ai.interrupts==1&&s.ordered());}
    {Scene s;s.seats();s.bot.x=10;check("arrived seat preserves cast",!s.move()&&s.bot.casts[0]&&events.empty());}
    for(int gate=0;gate<4;++gate){Scene s;s.seats();
        if(gate==0)env::path=false;
        if(gate==1)env::permit=false;
        if(gate==2)env::reserve=false;
        if(gate==3)env::launch=false;
        (void)s.move();check("failed seat route/owner/launch preserves cast",s.bot.casts[0]&&s.ai.interrupts==0);
    }
    {Scene s;s.seats();ai::dpsfsm::emergency=true;check("ordinary seat preserves emergency cast",!s.move()&&s.bot.casts[0]&&s.bot.motion.launches==0);}
    {Scene s;s.seats();s.ai.resurrect=true;check("ordinary seat preserves resurrection",!s.move()&&s.bot.casts[0]&&s.bot.motion.launches==0);}
    {Scene s;s.seats();s.bot.tank=true;check("tank casting retains its original pause",!s.move()&&s.bot.casts[0]&&ai::tankcarry::launches==0);}
    {Scene s;s.bot.tank=true;check("ordinary mechanic cannot cancel a tank collection cast",!s.move()&&s.bot.casts[0]&&s.ai.interrupts==0);}
    {Scene s;s.bot.tank=true;partypos::mayInterrupt=true;
        check("urgent danger still interrupts a tank collection cast",s.move()&&s.ai.interrupts==1&&s.ordered());}
    {Scene s;s.seats();s.bot.tank=true;s.bot.casts[0]=nullptr;
        check("tank still launches a short step without consuming threat tick",!s.move()&&ai::tankcarry::polls==1&&ai::tankcarry::launches==1
            &&ai::tankcarry::lastStep.back().length()<=1.501f&&s.ai.interrupts==0);}
    {Scene s;s.seats();s.bot.tank=true;s.bot.casts[0]=nullptr;ai::tankcarry::progress=ai::tankcarry::Progress::Wait;
        check("tank cannot skip renewed threat admission",!s.move()&&ai::tankcarry::polls==1&&ai::tankcarry::launches==0);}
    {Scene s;s.seats();s.bot.tank=true;s.bot.casts[0]=nullptr;ai::spread::profile.layout.slotFirst=true;
        check("slot-first tank retains boss-driving path and false return",!s.move()&&drives==1&&ai::tankcarry::launches==0);}
    {Scene s;partypos::mechanic=false;partypos::tactical=true;partypos::reason="formation";
        check("ordinary tactical cast yields after launch",s.move()&&s.ai.interrupts==1&&s.ordered());}
    {Scene s;partypos::mechanic=false;partypos::tactical=true;partypos::reason="formation";env::path=false;
        check("failed tactical route preserves cast",!s.move()&&s.bot.casts[0]&&s.ai.interrupts==0);}
    {Scene s;partypos::mechanic=false;partypos::tactical=true;partypos::reason="formation";ai::dpsfsm::emergency=true;
        check("ordinary tactical slot preserves emergency cast",!s.move()&&s.bot.casts[0]&&s.bot.motion.launches==0);}
    {Scene s;partypos::mechanic=false;partypos::tactical=true;partypos::reason="formation";ai::dpsfsm::emergency=true;
        check("direct tactical executor also preserves emergency cast",!s.execute()&&s.bot.casts[0]&&s.bot.motion.launches==0);}
    {Scene s;partypos::mechanic=false;partypos::wall=true;partypos::reason="formation";s.ai.resurrect=true;
        check("direct wall executor preserves resurrection",!s.execute()&&s.bot.casts[0]&&s.bot.motion.launches==0);}
    {Scene s;s.storm();s.ai.EntryWindow();check("urgent window reaches shared executor during active cast",s.ai.interrupts==1&&ai::dpsfsm::instantCalls==1);}
    {Scene s;s.seats();s.ai.EntryWindow();check("urgent window leaves ordinary seats to formation phase",s.ai.resets==0&&s.bot.motion.launches==0&&s.bot.casts[0]);}
    {Scene s;s.storm();ai::dpsfsm::emergency=true;s.ai.EntryWindow();check("native storm retains urgent emergency-cast preemption",s.ai.interrupts==1&&ai::dpsfsm::instantCalls==1);}
    {Scene s;partypos::mechanic=false;partypos::tactical=true;s.ai.EntryWindow();check("urgent window leaves tactical formation to its later phase",s.bot.motion.launches==0&&!memory.positionSlotAttempted);}
    {Scene s;s.storm();using namespace ai::dpsfsm;
        auto first=TickPosition(&s.ai,&memory,PositionPhase::Urgent);
        auto second=TickPosition(&s.ai,&memory,PositionPhase::Mechanic);
        auto third=TickPosition(&s.ai,&memory,PositionPhase::Formation);
        check("all position phases execute one slot per frame",first.consumesTick&&second.consumesTick&&third.consumesTick&&s.bot.motion.launches==1);}
    {Scene s;s.bot.tank=true;s.bot.casts[0]=nullptr;fixed=true;using namespace ai::dpsfsm;
        auto position=TickPosition(&s.ai,&memory,PositionPhase::Mechanic);
        check("shared fixed tank position permits rotation and support",position.ownsPosition&&position.allowsSupport&&!position.consumesTick&&drives==1);}
    {Scene s;s.bot.x=10;using namespace ai::dpsfsm;
        auto position=TickPosition(&s.ai,&memory,PositionPhase::Mechanic);
        check("shared arrived mechanic retains provider ownership",position.ownsPosition&&!position.consumesTick&&s.bot.motion.launches==0);}
    {Scene s;s.bot.casts[0]=nullptr;s.bot.combat=false;using namespace ai::dpsfsm;
        auto position=TickPosition(&s.ai,&memory,PositionPhase::Mechanic);
        check("party mechanic starts movement before the member combat flag",position.consumesTick&&memory.positionSlotAttempted&&s.bot.motion.launches==1);}
    {Scene s;s.bot.casts[0]=nullptr;partypos::seated=true;using namespace ai::dpsfsm;
        (void)TickPosition(&s.ai,&memory,PositionPhase::Formation);
        check("generic formation yields without claiming the mechanic attempt",!memory.positionSlotAttempted&&s.bot.motion.launches==0);
        (void)TickPosition(&s.ai,&memory,PositionPhase::Mechanic);
        check("mechanic still executes after generic formation yielded",memory.positionSlotAttempted&&s.bot.motion.launches==1);}
    for(auto phase:{ai::dpsfsm::PositionPhase::Urgent,ai::dpsfsm::PositionPhase::Mechanic,ai::dpsfsm::PositionPhase::Slot,ai::dpsfsm::PositionPhase::Formation}){
        Scene s;s.bot.casts[0]=nullptr;ai::gruul::owns=true;partypos::mayInterrupt=true;using namespace ai::dpsfsm;
        (void)TickPosition(&s.ai,&memory,phase);
        check("Gruul dedicated movement keeps shared slot execution disabled",!memory.positionSlotAttempted&&s.bot.motion.launches==0);}
    for(bool tactical:{false,true}){Scene s;partypos::mechanic=false;partypos::wall=!tactical;partypos::tactical=tactical;partypos::reason="formation";
        using namespace ai::dpsfsm;auto position=TickPosition(&s.ai,&memory,PositionPhase::Formation);
        check("wall or tactical formation reaches shared position executor",position.consumesTick&&s.bot.motion.launches==1&&s.ai.interrupts==1);}
    {Scene s;partypos::mechanic=false;partypos::wall=true;partypos::reason="formation";env::path=false;
        using namespace ai::dpsfsm;auto position=TickPosition(&s.ai,&memory,PositionPhase::Formation);
        check("reserved formation ownership survives a base result without assignment",position.ownsPosition&&position.allowsSupport&&!position.consumesTick&&baseTicks==1);}
    {Scene s;env::path=false;using namespace ai::dpsfsm;
        auto first=TickPosition(&s.ai,&memory,PositionPhase::Slot);auto reservations=s.bot.motion.reservations;
        env::path=true;auto second=TickPosition(&s.ai,&memory,PositionPhase::Formation);
        check("survival slot attempt cannot be repeated by formation in the same frame",first.ownsPosition&&second.ownsPosition&&!second.consumesTick&&s.bot.motion.reservations==reservations&&s.bot.motion.launches==0);}
    {Scene s;s.seats();using namespace ai::dpsfsm;
        auto first=TickPosition(&s.ai,&memory,PositionPhase::Seat);auto reservations=s.bot.motion.reservations;
        auto second=TickPosition(&s.ai,&memory,PositionPhase::Formation);
        check("preparation seat and formation share the same execution receipt",first.ownsPosition&&second.ownsPosition&&second.consumesTick&&s.bot.motion.launches==1&&s.bot.motion.reservations==reservations);}
    {Scene s;s.seats();s.bot.x=10;using namespace ai::dpsfsm;
        auto first=TickPosition(&s.ai,&memory,PositionPhase::Seat);auto reservations=s.bot.motion.reservations;
        auto second=TickPosition(&s.ai,&memory,PositionPhase::Formation);
        check("stationary seat reservation retains ownership and supports rotation",first.ownsPosition&&first.allowsSupport&&!first.consumesTick
            &&second.ownsPosition&&!second.consumesTick&&memory.positionSlotOwned&&s.bot.motion.launches==0&&s.bot.motion.reservations==reservations);}
    {Scene s;s.seats();env::reserve=false;using namespace ai::dpsfsm;
        auto position=TickPosition(&s.ai,&memory,PositionPhase::Seat);
        check("denied seat reservation does not invent ownership",!position.ownsPosition&&!position.consumesTick&&!memory.positionSlotOwned&&s.bot.motion.launches==0);}
    {Scene s;s.seats();s.bot.maiden=true;using namespace ai::dpsfsm;
        auto position=TickPosition(&s.ai,&memory,PositionPhase::Seat);
        check("Maiden seat rejection does not invent reservation",!position.ownsPosition&&!memory.positionSlotOwned&&s.bot.motion.reservations==0);}
    {Scene s;s.seats();s.bot.tank=true;s.bot.casts[0]=nullptr;ai::tankcarry::progress=ai::tankcarry::Progress::Wait;using namespace ai::dpsfsm;
        auto position=TickPosition(&s.ai,&memory,PositionPhase::Seat);
        check("tank threat wait returns seat ownership without consuming rotation",position.ownsPosition&&position.allowsSupport&&!position.consumesTick
            &&ai::tankcarry::polls==1&&ai::tankcarry::launches==0&&memory.positionSlotOwned);}
    {Scene s;s.seats();s.bot.tank=true;s.bot.casts[0]=nullptr;ai::spread::profile.layout.slotFirst=true;using namespace ai::dpsfsm;
        auto position=TickPosition(&s.ai,&memory,PositionPhase::Seat);
        check("boss driver seat receipt passes through without holding rotation",position.ownsPosition&&position.allowsSupport&&!position.consumesTick&&drives==1&&memory.positionSlotOwned);}
    {Scene s;mechanicOwns=true;mechanicSupport=false;using namespace ai::dpsfsm;
        auto position=TickPosition(&s.ai,&memory,PositionPhase::Mechanic);
        check("mechanic lifecycle owns its position without enabling unrelated support",position.ownsPosition&&!position.allowsSupport&&!memory.positionSlotAttempted&&mechanicTicks==1);}
    {Scene s;dedicatedPosition=true;using namespace ai::dpsfsm;
        auto position=TickPosition(&s.ai,&memory,PositionPhase::Mechanic);
        check("dedicated boss hold permits healing and skips shared movement",position.ownsPosition&&position.allowsSupport&&position.movementHandled
            &&!position.consumesTick&&s.bot.casts[0]&&s.bot.motion.launches==0&&s.ai.interrupts==0);
        check("dedicated boss receipt prevents a later slot from restarting movement",memory.positionSlotAttempted&&memory.positionSlotOwned);
        auto later=TickPosition(&s.ai,&memory,PositionPhase::Slot);
        check("later slot retains boss ownership and the healing cast",later.ownsPosition&&!later.consumesTick&&s.bot.casts[0]&&s.bot.motion.launches==0);}
    {Scene s;mechanicOwns=mechanicSupport=true;using namespace ai::dpsfsm;
        auto position=TickPosition(&s.ai,&memory,PositionPhase::Mechanic);
        check("slot-only boss provider still uses shared movement",position.ownsPosition&&position.consumesTick&&s.bot.motion.launches==1&&s.ai.interrupts==1);}
    {Scene s;using namespace ai::dpsfsm;auto position=TickPosition(&s.ai,&memory,PositionPhase::Slot,true);
        check("explicit player pull bypasses autonomous slot execution",!position.ownsPosition&&!position.consumesTick&&!memory.positionSlotAttempted&&s.bot.motion.launches==0);}
    {Scene s;s.storm();using namespace ai::dpsfsm;(void)TickUrgentPosition(&s.ai);
        BeginFrame(&s.ai);check("new frame clears all position receipts",!memory.positionSlotAttempted&&!memory.positionSlotOwned&&!memory.positionSlotConsumed);
        (void)TickUrgentPosition(&s.ai);
        check("next frame renews slot execution without stale consumption",memory.positionSlotAttempted&&memory.positionSlotOwned&&memory.positionSlotConsumed);}
    std::cout<<"checks="<<checks<<" failures="<<failures<<"; production slot executors and shared FSM position phases, explicit world/path/motion doubles\n";
    return failures?1:0;
}
'''
cpp = out / 'slot_cast_movement.cpp'
cpp.write_text(fixture)
binary = out / 'slot_cast_movement'
build = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-O0', '-g',
                        '-fsanitize=undefined', str(cpp), '-o', str(binary)],
                       capture_output=True, text=True, timeout=60)
(out / 'compile.log').write_text(build.stdout + build.stderr)
if build.returncode:
    print(build.stdout + build.stderr, end='')
build.check_returncode()
result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
(out / 'result.log').write_text(result.stdout + result.stderr)
if args.negative_controls and result.returncode == 0:
    handled = extract(fixture, '            if (result.movementHandled)')
    negative = out / 'old_dedicated_fallthrough.cpp'
    negative.write_text(fixture.replace(handled, ''))
    negative_binary = out / 'old_dedicated_fallthrough'
    subprocess.run(['g++', '-std=c++17', '-O0', str(negative), '-o', str(negative_binary)],
                   capture_output=True, text=True, timeout=60, check=True)
    control = subprocess.run([str(negative_binary)], capture_output=True, text=True, timeout=30)
    (out / 'old_dedicated_fallthrough.log').write_text(control.stdout + control.stderr)
    assert control.returncode != 0 and 'FAIL dedicated boss hold permits healing' in control.stdout
    print('negative control: dedicated boss fallthrough reproduced healing-cast interruption')
    guard = ('if (executeSlot && !gruul::OwnsPosition(bot)\n'
             '            && (phase != PositionPhase::Formation || !bossOwnsSeat) && !m->positionSlotAttempted)')
    assert fixture.count(guard) == 1
    negative = out / 'old_mechanic_guard.cpp'
    negative.write_text(fixture.replace(guard, 'if (executeSlot && !bossOwnsSeat && !m->positionSlotAttempted)'))
    negative_binary = out / 'old_mechanic_guard'
    subprocess.run(['g++', '-std=c++17', '-O0', str(negative), '-o', str(negative_binary)],
                   capture_output=True, text=True, timeout=60, check=True)
    control = subprocess.run([str(negative_binary)], capture_output=True, text=True, timeout=30)
    (out / 'old_mechanic_guard.log').write_text(control.stdout + control.stderr)
    assert control.returncode != 0 and 'FAIL party mechanic starts movement before the member combat flag' in control.stdout
    print('negative control: old mechanic guard reproduced the movement failure')
    maintain = extract(fixture, '    inline bool Maintain(')
    negative = out / 'old_shared_owner.cpp'
    negative.write_text(fixture.replace(maintain, maintain.replace('MovementOwner::BossMechanic', 'MovementOwner::Mechanic')))
    negative_binary = out / 'old_shared_owner'
    subprocess.run(['g++', '-std=c++17', '-O0', str(negative), '-o', str(negative_binary)],
                   capture_output=True, text=True, timeout=60, check=True)
    control = subprocess.run([str(negative_binary)], capture_output=True, text=True, timeout=30)
    (out / 'old_shared_owner.log').write_text(control.stdout + control.stderr)
    assert control.returncode != 0 and 'FAIL shared damage expiration cancels its Boss route' in control.stdout
    print('negative control: old shared damage owner reproduced hold/cancellation failure')
(out / 'scope.json').write_text(json.dumps({
    'production': ['MovementOwnership/MovementScope', 'SlotMayInterruptCast', 'InterruptSlotCast', 'ExecuteSeatMove',
                   'MechanicMovementOwner', 'shareddamage::Maintain',
                   'MoveToPartySlotAction::isPossible/Execute/ExecuteForFsm', 'TickPosition/TickUrgentPosition/BeginFrame',
                   'dpsfsm::Update actual urgent position call'],
    'source_bindings': ['Janalai survival before urgent position', 'Urgent position before generic survival/interrupts/cast-delay return',
                        'UpdateAI calls dpsfsm::Update once', 'Update and survival delegate slots to the shared position helper'],
    'limitations': 'Explicit world/spell/motion/path outcomes. Boss driving and tankcarry are call-recording stubs; '
                   'existing BossTankAssignment and CombatCarryMovement fixtures cover their real decisions. '
                   'No real navmesh, server, movement cancellation, or complete UpdateAI simulation.'
}, indent=2))
print(result.stdout, end='')
result.check_returncode()
