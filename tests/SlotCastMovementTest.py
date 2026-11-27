#!/usr/bin/env python3
"""Exercise production slot/cast executors with explicit path, spell and motion doubles."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--output-dir', type=Path)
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
outer = (root / 'playerbot/PlayerbotAI.cpp').read_text(encoding='utf-8-sig')
window = extract(outer, '    if (bot->IsInWorld() && bot->IsAlive() && bot->GetMap()->IsDungeon()')
# A source binding checks real ordering, rather than inventing an UpdateAI model.
window_start = outer.index(window)
assert outer.index('if (!survivalChecked && dpsfsm::TickSurvival(this))') < window_start
assert outer.index('if (dpsfsm::TickInterrupt(this))') < window_start
assert outer.index('if (storm || (partypos::MechanicOwnsPosition(bot) && interrupt && interrupt(bot)))') < window_start
assert window_start < outer.index('SetAIInternalUpdateDelay(currentSpell->GetCastedTime()')
assert 'IsNonMeleeSpellCasted' not in window

fixture = r'''
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <list>
#include <map>
#include <string>
#include <vector>
using uint32=uint32_t;
enum { CURRENT_GENERIC_SPELL=0,CURRENT_CHANNELED_SPELL=1,DIST_CALC_NONE=7,
       NPC_AKILZON=23574,UNIT_STAT_PROPELLED=1,FORCED_MOVEMENT_RUN=1,
       PATHFIND_NOPATH=1,PATHFIND_INCOMPLETE=2 };
enum class MovementOwner { Seat,Mechanic,Formation,Escape };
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
namespace Movement {using PointsArray=std::vector<G3D::Vector3>;}
std::vector<std::string> events;
struct Player;struct PlayerbotAI;
struct Map {bool dungeon=true;bool IsDungeon()const{return dungeon;}} world,other;
struct SpellEntry {uint32 Id=1;};
struct Spell {SpellEntry const* m_spellInfo;bool interruptible=true;bool CanBeInterrupted()const{return interruptible;}};
struct Spline {
    bool finalized=true,falling=false;G3D::Vector3 destination;
    bool Finalized()const{return finalized;}bool IsFalling()const{return falling;}
    G3D::Vector3 FinalDestination()const{return destination;}
};
namespace env {bool launch=true,path=true,hazard=true,idle=true,permit=true,reserve=true;int pathType=0;}
struct MotionMaster {
    Spline* spline=nullptr;unsigned launches=0,holds=0,stops=0;
    struct MovementScope{MovementScope(MotionMaster&,MovementOwner){}};
    bool CanChangeMovement()const{return env::reserve;}bool ReserveBotMovement(MovementOwner){return env::reserve;}
    void MovePath(Movement::PointsArray const& path,int,bool,bool){
        ++launches;events.push_back("launch");
        if(env::launch){spline->destination=path.back();spline->finalized=false;}
    }
    void HoldBotPosition(MovementOwner){++holds;}
    void StopOwnedBotMovement(MovementOwner){++stops;spline->finalized=true;}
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
    Group* GetGroup()const{return group;}uint32 GetGUIDLow()const{return guid;}uint32 GetInstanceId()const{return 1;}
    MotionMaster* GetMotionMaster(){return &motion;}bool HasAura(int)const{return false;}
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
bool Route(Player* p,Point const& target,Movement::PointsArray& path,float&,float,char const**){
    ++routeCalls;if(!env::path)return false;path={At(p),target};return true;}
bool PreparedRoute(Player* p,Point const& target,Movement::PointsArray& path,float& cost,char const** why){return Route(p,target,path,cost,.5f,why);}
}
namespace ai::pullback {
bool MoveAllowed(Player*,float,float,float){return env::permit&&env::hazard;}
bool PathAllowed(Player*,Movement::PointsArray const&){return env::permit&&env::hazard;}
}
namespace dungeonroute {
struct State{unsigned bossCarry=0;bool bossCarryWasMoving=false;};State state;
State& StateOf(Player*){return state;}
}
namespace ai::tankcarry {
enum class Progress{Ready,Wait};Progress progress=Progress::Ready;
unsigned polls=0,launches=0,stops=0;Movement::PointsArray lastStep;
void Stop(Player*,unsigned&,MovementOwner){++stops;}
Progress Poll(Player*,unsigned&,MovementOwner,uint32 sequence){++polls;return sequence==3?progress:Progress::Wait;}
bool Launch(Player*,Movement::PointsArray const& path,Unit*,MovementOwner,unsigned&,uint32 sequence){++launches;lastStep=path;return sequence==3;}
}
struct PathFinder {
    Player* bot;G3D::Vector3 target;explicit PathFinder(Player* p):bot(p){}
    bool calculate(float x,float y,float z){target={x,y,z};return env::path;}
    int getPathType()const{return env::pathType;}
    Movement::PointsArray getPath()const{return{{bot->x,bot->y,bot->z},target};}
};
namespace ai::shareddamage {
struct Choice{};bool shared=false;
bool GetChoice(Player*,Choice&){return shared;}float ArrivalTolerance(Player*){return .75f;}
bool RouteSafe(Player*,std::list<Unit*> const&){return env::hazard;}
}
namespace ai::encounterposition::mechanics {
struct Instance{bool HasAkilzonRain()const{return false;}}instance;
struct Fight{Creature* boss=nullptr;Instance* instance=nullptr;};
Fight FindZulAmanFight(Player*){return {};}
Player* AkilzonStormTarget(Creature*){return nullptr;}
bool ZulAmanSlot(Player*,Fight const&,partypos::Slot&,char const**){return false;}
bool MurmurActive(Player*){return false;}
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
unsigned drives=0;
void DriveBossToPoint(PlayerbotAI*,Player*,Unit*,ai::spread::Point const&,ai::spread::Profile const&,MovementOwner,uint32&,uint32&){++drives;}
Movement::PointsArray BossCarryStep(Movement::PointsArray const& path){return path;}
}
namespace ai {
void TraceMurmurMove(Player*,char const*){}
struct MoveToPartySlotAction {
    PlayerbotAI* ai;Player* bot;explicit MoveToPartySlotAction(PlayerbotAI* p):ai(p),bot(p->GetBot()){}
    bool isPossible();bool Execute(Event&);
    bool MoveTo(int,float,float,float,bool,bool){return false;}bool IsReaction()const{return false;}
};
}
'''
fixture += '\nnamespace ai::encounterposition {\n' + '\n'.join(extract(position, marker) for marker in (
    '        inline std::map<uint32, uint32>& SeatAdjustAt(',
    '        inline std::map<uint32, uint32>& SeatLogAt(',
    '        inline bool SlotMayInterruptCast(', '        inline void InterruptSlotCast(',
    '        inline bool ExecuteSeatMove(')) + '\n}\n'
fixture += '\nnamespace ai {\n' + extract(actions, 'bool MoveToPartySlotAction::isPossible(')
fixture += '\n' + extract(actions, 'bool MoveToPartySlotAction::Execute(') + '\n}\n'
fixture += '\nvoid PlayerbotAI::EntryWindow(){Player* bot=GetBot();\n' + window + '\n}\n'
fixture += r'''
int checks=0,failures=0;
void check(char const* label,bool good){++checks;if(!good){++failures;std::cout<<"FAIL "<<label<<'\n';}}
struct Scene {
    Player bot,peer;Creature boss;PlayerbotAI ai;SpellEntry info{123};Spell cast{&info};
    GroupReference ref;Group group;
    Scene(){
        events.clear();env::launch=env::path=env::hazard=env::idle=env::permit=env::reserve=true;env::pathType=0;
        partypos::assigned=partypos::mechanic=true;partypos::mayInterrupt=partypos::tactical=partypos::wall=partypos::seated=false;
        partypos::reason="mechanic";partypos::goal={};partypos::goal.x=10;
        ai.bot=&bot;bot.casts[0]=&cast;ref.p=&peer;group.first=&ref;bot.group=&group;
        ai::dpsfsm::emergency=false;ai::dpsfsm::instantCalls=0;
        ai::spread::profile={};ai::spread::boss=&boss;ai::spread::routeCalls=0;
        ai::tankcarry::progress=ai::tankcarry::Progress::Ready;
        ai::tankcarry::polls=ai::tankcarry::launches=ai::tankcarry::stops=0;ai::encounterposition::drives=0;
        ai::encounterposition::SeatAdjustAt().clear();ai::encounterposition::SeatLogAt().clear();
        boss.victim=&bot;bot.victim=&boss;
    }
    bool move(){ai::MoveToPartySlotAction action(&ai);Event event;return action.isPossible()&&action.Execute(event);}
    bool execute(){ai::MoveToPartySlotAction action(&ai);Event event;return action.Execute(event);}
    void seats(){partypos::mechanic=false;partypos::seated=true;partypos::reason="seats";}
    bool ordered()const{return events.size()==3&&events[0]=="launch"&&events[1]=="interrupt"&&events[2]=="receipt";}
};
int main(){
    using namespace ai::encounterposition;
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
    {Scene s;s.ai.EntryWindow();check("outer window reaches executor during an active cast",s.ai.resets==1&&s.ai.interrupts==1&&ai::dpsfsm::instantCalls==1);}
    {Scene s;s.seats();s.ai.EntryWindow();check("outer window includes seats outside the ZA special case",s.ai.resets==1&&s.ai.interrupts==1);}
    {Scene s;ai::dpsfsm::emergency=true;s.ai.EntryWindow();check("outer window protects emergency healing",s.ai.resets==0&&s.bot.motion.launches==0&&s.bot.casts[0]);}
    {Scene s;s.bot.combat=false;s.peer.combat=false;s.ai.EntryWindow();check("outer window excludes OOC formations",s.ai.resets==0&&s.bot.motion.launches==0);}
    std::cout<<"checks="<<checks<<" failures="<<failures<<"; production slot executors and actual outer window, explicit world/path/motion doubles\n";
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
(out / 'scope.json').write_text(json.dumps({
    'production': ['SlotMayInterruptCast', 'InterruptSlotCast', 'ExecuteSeatMove',
                   'MoveToPartySlotAction::isPossible/Execute', 'UpdateAI actual early slot window'],
    'source_bindings': ['Survival and interrupts before ordinary slot window',
                        'Dangerous-mechanic window before ordinary slot window',
                        'Ordinary slot window before cast-delay return'],
    'limitations': 'Explicit world/spell/motion/path outcomes. Boss driving and tankcarry are call-recording stubs; '
                   'existing BossTankAssignment and CombatCarryMovement fixtures cover their real decisions. '
                   'No real navmesh, server, movement cancellation, or complete UpdateAI simulation.'
}, indent=2))
print(result.stdout, end='')
result.check_returncode()
