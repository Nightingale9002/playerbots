#!/usr/bin/env python3
"""Execute real generic reach and hostile chase without attack admission.

The hostile ChaseTo branch and entry guards, complete MoveTo(Unit*) and reach
range/usefulness/execution methods are extracted unchanged. Unused legacy chase
fallback is excluded. Navigation, spell results and world state are explicit
doubles; this does not run native meshes or a boss fight.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
sys.dont_write_bytecode = True
from FsmDispatchTest import extract_function

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir',type=Path)
    parser.add_argument('--baseline')
    args=parser.parse_args()
    root=Path(__file__).resolve().parents[1]
    def read(name):
        if args.baseline:
            return subprocess.check_output(['git','-C',str(root),'show',args.baseline+':'+name],text=True)
        return (root/name).read_text(encoding='utf-8-sig')
    names=['playerbot/strategy/actions/MovementActions.cpp','playerbot/strategy/actions/ReachTargetActions.h','playerbot/TargetCastAdmission.h']
    movement,reach,admission=[read(n) for n in names]
    chase=extract_function(movement,'bool MovementAction::ChaseTo(')
    chase=chase[:chase.index('    /* Disabled:')]+ '\n    return false;\n}'
    sources={
        '@CHASE@':chase,
        '@MOVETO@':extract_function(movement,'bool MovementAction::MoveTo(Unit*'),
        '@RANGE@':extract_function(reach,'        virtual float GetApproachRange('),
        '@USEFUL@':extract_function(reach,'        virtual bool isUseful()'),
        '@EXECUTE@':extract_function(reach,'        virtual bool Execute(Event& event)'),
        '@ATTACK@':extract_function(admission,'    inline bool AllowsAttack('),
        '@CONTROLLER@':extract_function(admission,'    inline Player* Controller('),
    }
    fixture=r'''
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <sstream>
#include <string>
using uint32=std::uint32_t;
enum{TYPEID_UNIT=1,TYPEID_PLAYER=2,CLASS_HUNTER=3,DIST_CALC_COMBAT_REACH=0,CAST_ANGLE_IN_FRONT=0};
int movementFlagsMask=0;
enum class MovementOwner{Combat};
namespace BotState{enum{BOT_STATE_COMBAT,BOT_STATE_NON_COMBAT};}
namespace env{bool damage=false,pullAttack=false,waitContact=true,nativeCast=false,route=true,moving=true,castMove=true;
bool movementLock=false,hazard=false,owned=false,stay=false,los=true;int moves=0,attacks=0,castChecks=0,rangeQueries=0;
float selectedMaximum=0,selectedMinimum=0;bool admitted=false;}
struct Unit;struct Player;struct PlayerbotAI;
struct MotionMaster{bool CanChangeMovement(){return !env::movementLock;}
void StopOwnedBotMovement(MovementOwner){}void HoldBotPosition(MovementOwner){}
void MoveChase(Unit*){++env::moves;}
struct MovementScope{MovementScope(MotionMaster&,MovementOwner,bool){}};};
struct Unit{Player* controller=nullptr;Player const* GetControllingPlayer(){return controller;}float x=80,y=0,z=0;bool friendly=false,world=true,combat=false;int entry=24244;
bool IsInCombat(){return combat;}
bool IsUnit(){return true;}bool IsInWorld(){return world;}int GetTypeId(){return TYPEID_UNIT;}
int GetEntry(){return entry;}uint32 GetMapId(){return 568;}
float GetPositionX(){return x;}float GetPositionY(){return y;}float GetPositionZ(){return z;}
float GetObjectBoundingRadius(){return 1.0f;}
struct{bool HasMovementFlag(int){return false;}}m_movementInfo;};
using WorldObject=Unit;using Creature=Unit;
struct Player:Unit{bool tank=false,heal=false,casting=false;MotionMaster motion;PlayerbotAI* ai=nullptr;Unit* victim=nullptr;
PlayerbotAI* GetPlayerbotAI(){return ai;}bool IsFriend(Unit* u){return u->friendly;}bool IsInCombat(){return true;}
MotionMaster* GetMotionMaster(){return &motion;}Unit* GetVictim(){return victim;}
void AttackStop(){victim=nullptr;}void Attack(Unit*,bool){++env::attacks;}
void SetTarget(Unit* t){victim=t;}bool CanReachWithMeleeAttack(Unit* t){return GetDistance(t)<=0;}
float GetCombinedCombatReach(Unit*,bool){return 3.0f;}bool HasAura(int){return false;}
int getClass(){return 9;}float GetDistance(float a,float b,float c){return std::sqrt((x-a)*(x-a)+(y-b)*(y-b)+(z-c)*(z-c));}
float GetDistance(Unit* u,bool=false,int=0){return std::max(0.0f,std::fabs(x-u->x)-3.0f);}
float GetAngle(Unit*){return 0;}bool IsWithinLOSInMap(Unit*,bool){return env::los;}
bool IsNonMeleeSpellCasted(bool,bool,bool){return casting;}
bool IsFlying(){return false;}bool IsFreeFlying(){return false;}};
struct Context{}context;
struct PlayerbotAI{Player* bot;
bool CanMove(){return env::moving;}bool CanMoveDuringFsmCast(){return env::castMove;}
bool IsRanged(Player*){return true;}static bool IsTank(Player* p){return p->tank;}static bool IsHeal(Player* p){return p->heal;}
bool HasStrategy(char const* s,int){return std::string(s)=="stay"?env::stay:std::string(s)=="ranged";}
int GetState(){return 0;}float GetRange(char const* s){return std::string(s)=="shoot"?35.0f:5.0f;}
Unit* GetUnit(int){return nullptr;}bool IsSafe(Unit*){return true;}
bool CanCastSpell(std::string const&,Unit*,bool,void*,bool,bool,bool){++env::castChecks;return env::nativeCast;}
void TellPlayerNoFacing(Player*,std::ostringstream const&){}};
struct{float contactDistance=1.5f,tooCloseDistance=5.0f,sightDistance=90,targetPosRecalcDistance=1;}sPlayerbotAIConfig;
struct{bool IsHostileTo(Player*,Unit* u){return !u->friendly;}
bool IsFriendlyTo(Player*,Unit* u){return u->friendly;}
bool IsInFront(Unit*,Player*,float,int){return true;}
bool IsDistanceGreaterThan(float a,float b){return a>b;}
float GetDistance(Player* p,float x,float y,float z){return p->GetDistance(x,y,z);}
float GetDistance2d(Player* p,float x,float y){return p->GetDistance(x,y,0);}
} sServerFacade;
struct PossibleAttackTargetsValue{
static bool AllowsTarget(Unit*,Player*){return env::damage;}
static bool AllowsDamageTarget(Unit*,Player*){return env::damage;}};
namespace ai{
namespace pullback{bool HoldDps(Player*,Unit*){return false;}}
namespace tanksplit{bool AllowsPullAttack(Player*,Unit*){return env::pullAttack;}}
namespace nalorakk{Creature* ActiveBoss(Player*){return nullptr;}bool SurgeReturning(Creature*){return false;}}
namespace dpsfsm{bool ShouldWaitForTankContact(Player*,Unit*){return env::waitContact;}}
namespace spread{bool OwnsPosition(Player*){return env::owned;}}
namespace gruul{bool ThreatHold(Player*,Unit*,bool&,bool* = nullptr){return false;}}
namespace maulgaropening{bool AllowsAttack(Player*,Unit*,Unit*){return true;}}
namespace targetadmission{
@CONTROLLER@
bool AllowsMaulgarTarget(Player*,Unit*,Unit*){return true;}
namespace kaelthas{bool MayFocusPhoenix(Player*,Unit*){return true;}}
namespace wizardofoz{bool ReservedLion(Player*,Unit*){return false;}}
namespace operalovers{bool AllowsDamage(Player*,Unit*){return true;}}
namespace delrissa{bool AllowsDamage(Player*,Unit*){return true;}}
namespace malacrass{bool AllowsDamage(Player*,Unit*){return env::damage;}}
@ATTACK@
}
}
using namespace ai;
namespace partypos{
bool EngagedByParty(Player*,Unit*){return true;}bool TankWallAssigned(Player*){return false;}
bool CastCoverActive(Player*){return false;}bool TcMayMoveTo(Player*,float,float,float){return !env::hazard;}
bool SafeFromHazards(Player*,float,float){return !env::hazard;}
float RangedRotationRange(Player*,float){++env::rangeQueries;return 35.0f;}
float HunterMinimumShotCenterRange(Player*,Unit*){return 8;}
bool AdmitApproachTarget(Player*,Unit*){return env::damage;}
bool FindNearestCombatPosition(Player* p,Unit* t,float minimum,float maximum,float& x,float& y,float& z,bool,bool,bool admitted){
env::selectedMaximum=maximum;env::selectedMinimum=minimum;env::admitted=admitted;
if(!env::route||env::hazard)return false;
x=std::max(p->x,t->x-maximum);y=0;z=0;return true;}}
void BotMoveTrace(Player*,char const*,Unit*,float){}
namespace behavoraudit{enum class Kind{Move};void Note(Player*,Kind,char const*,char const*,char const*){}}
struct Event{};
#define AI_VALUE(T,N) 0
struct MoveStyleValue{static bool WaitForEnemy(PlayerbotAI*){return false;}};
struct ChatHelper{static std::string formatWorldobject(Unit*){return "target";}};
struct MovementAction{virtual bool isUseful(){return true;}virtual bool Execute(Event&){return false;}PlayerbotAI* ai;Player* bot;explicit MovementAction(PlayerbotAI* a):ai(a),bot(a->bot){}
bool ChaseTo(WorldObject*,float=0,float=0);bool MoveTo(Unit*,float=0);
bool MoveTo(uint32,float x,float y,float z,bool=false,bool=false){++env::moves;bot->x=x;bot->y=y;bot->z=z;return true;}
bool MoveNear(Unit* t,float d){return MoveTo(t,d);}bool IsReaction(){return false;}
void UpdateMovementState(){}Player* GetMaster(){return nullptr;}};
@CHASE@
@MOVETO@
struct ReachTargetAction:MovementAction{float range=20;std::string spellName="banish";Unit* target;
ReachTargetAction(PlayerbotAI* a,Unit* t):MovementAction(a),target(t){}virtual Unit* GetTarget(){return target;}
@RANGE@
@USEFUL@
@EXECUTE@
};
int main(){int checks=0,failed=0;auto check=[&](bool ok,char const* msg){++checks;if(!ok){++failed;std::cout<<"FAIL "<<msg<<'\n';}};
Player bot;bot.x=0;PlayerbotAI ai{&bot};bot.ai=&ai;bot.controller=&bot;Unit target;MovementAction move(&ai);ReachTargetAction reach(&ai,&target);Event event;
check(reach.isUseful(),"reserved target remains reachable while casting is currently forbidden");
check(env::castChecks==0,"generic reach does not probe cast permission");
check(reach.GetApproachRange(&target)==20,"explicit control keeps twenty-yard range despite thirty-five-yard damage rotation");
check(reach.Execute(event)&&env::moves==1,"reserved control target enters the hostile movement executor");
check(std::fabs(env::selectedMaximum-21.5f)<.01f&&env::admitted,"solver receives control range and selected target admission");
check(env::attacks==0&&!targetadmission::AllowsAttack(&bot,&target),"movement does not attack and native attack admission still rejects damage");
Unit pet;pet.controller=&bot;check(!targetadmission::AllowsAttack(&pet,&target),"controlled pet damage uses the same unchanged attack gate");
bot.x=0;env::moves=0;check(move.MoveTo(&target,20)&&env::moves==1,"MoveTo unit does not reject a damage-protected target");
check(env::selectedMaximum==23.0f,"generic explicit range is not replaced by damage rotation range");
bot.x=0;env::moves=0;env::pullAttack=false;env::waitContact=true;
check(move.ChaseTo(&target,20)&&env::moves==1,"attack ownership and tank contact do not gate generic movement");
bot.x=0;env::moves=0;int queries=env::rangeQueries;
check(move.ChaseTo(&target)&&env::moves==1,"unqualified chase retains default ranged movement");
check(env::rangeQueries==queries+1&&env::selectedMaximum>35,"default range still comes from damage rotation");
bot.x=0;env::route=false;int before=env::moves;
check(!move.ChaseTo(&target,20)&&env::moves==before,"unavailable navigation still rejects movement");env::route=true;
env::hazard=true;check(!move.ChaseTo(&target,20)&&env::moves==before,"danger still blocks movement");env::hazard=false;
env::movementLock=true;check(!move.ChaseTo(&target,20),"higher movement owner still holds position");env::movementLock=false;
env::moving=false;check(!move.ChaseTo(&target,20),"native cannot-move state still holds");env::moving=true;
env::castMove=false;check(!move.ChaseTo(&target,20),"an active cast still owns its movement");env::castMove=true;
env::owned=true;check(!move.ChaseTo(&target,20),"mechanic movement ownership remains respected");env::owned=false;
env::stay=true;check(!reach.isUseful(),"explicit stay is respected");env::stay=false;
bot.casting=true;check(!reach.isUseful(),"reach does not interrupt a current cast");bot.casting=false;
bot.x=70;check(!reach.isUseful(),"in-range target requires no extra approach");
bot.x=0;reach.target=nullptr;check(!reach.isUseful()&&!reach.Execute(event),"missing target requires no approach");
check(!move.MoveTo(nullptr),"missing unit target is rejected");
env::damage=true;check(targetadmission::AllowsAttack(&bot,&target),"unprotected target retains normal attack permission");
std::cout<<checks<<" checks, "<<failed<<" failures\n";return failed?1:0;}
'''
    for marker,source in sources.items():
        fixture=fixture.replace(marker,source)
    out=args.output_dir or Path(tempfile.mkdtemp(prefix='generic-approach-'))
    out.mkdir(parents=True,exist_ok=True)
    cpp,binary=out/'fixture.cpp',out/'fixture'
    cpp.write_text(fixture,encoding='utf-8')
    p=subprocess.run(['g++','-std=c++17','-O1','-g','-Wall','-Wextra','-Werror',
        '-Wno-unused-parameter','-Wno-unused-variable','-fsanitize=address,undefined','-fno-pie','-no-pie',
        str(cpp),'-o',str(binary)],capture_output=True,text=True,timeout=60)
    (out/'compile.log').write_text(p.stdout+p.stderr,encoding='utf-8')
    if p.returncode:
        print(p.stdout+p.stderr,end='')
        return p.returncode
    p=subprocess.run([str(binary)],capture_output=True,text=True,timeout=20)
    (out/'result.log').write_text(p.stdout+p.stderr,encoding='utf-8')
    (out/'manifest.json').write_text(json.dumps({
        'source_sha256':{n:hashlib.sha256(read(n).encode()).hexdigest() for n in names},
        'baseline':args.baseline,'exit_code':p.returncode,'scope':__doc__},indent=2)+'\n',encoding='utf-8')
    print(p.stdout+p.stderr,end='')
    return p.returncode
if __name__=='__main__':
    raise SystemExit(main())
