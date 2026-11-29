#!/usr/bin/env python3
"""Run production Malacrass preparation and normal pull-follow with explicit actors.

Exercises assigned controllers versus other party members, moving tank follow,
cast/cancel/combat release and the absence of encounter positioning. No world run.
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
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--source-dir', type=Path)
    args = parser.parse_args()
    root = args.source_dir or Path(__file__).resolve().parents[1] / 'playerbot'
    paths = [root/'strategy/DpsFsm.cpp', root/'MalacrassTactics.h',
             root/'PlayerbotAI.cpp', root/'EncounterPositioning.h']
    fsm, tactics, ai, positioning = [p.read_text(encoding='utf-8-sig') for p in paths]
    pieces = {
        '@PREP@': extract_function(fsm, '        if (!bot->IsInCombat() && !PartyInCombat(bot, false) && malacrass::Current(bot).active)'),
        '@READY@': extract_function(tactics, '    inline bool PreparationReady('),
        '@OWNER@': extract_function(tactics, '    inline bool OpeningControlOwner('),
        '@FOLLOW@': extract_function(ai, 'void PlayerbotAI::UpdatePlayerPullFollow('),
        '@ACTIVE@': extract_function(positioning, '            inline bool MechanicActive('),
    }
    fixture = r'''
#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>
using uint32=std::uint32_t;using uint64=std::uint64_t;
constexpr float M_PI_F=3.14159265f;
enum {NPC_AKILZON=23574,NPC_NALORAKK=23576,NPC_JANALAI=23578,NPC_HALAZZI=23577,NPC_MALACRASS=24239};
struct ObjectGuid {int id=0;bool operator==(ObjectGuid b)const{return id==b.id;}
bool operator!=(ObjectGuid b)const{return id!=b.id;}void Clear(){id=0;}};
enum class MovementOwner{Follow};
enum {FOLLOW_MOTION_TYPE=5};
struct Unit {int id=0,entry=24239;float x=0;uint32 GetMapId(){return 568;}
uint32 GetEntry(){return entry;}ObjectGuid GetObjectGuid(){return{id};}};
struct Player;struct PlayerbotAI;
struct MotionMaster {Player* target=nullptr;float distance=0;bool owned=false;int moves=0,stops=0;
void StopOwnedBotMovement(MovementOwner){owned=false;target=nullptr;++stops;}
bool OwnsBotMovement(MovementOwner){return owned;}
int GetCurrentMovementGeneratorType(){return FOLLOW_MOTION_TYPE;}
MotionMaster* GetCurrent(){return this;}Player* GetCurrentTarget(){return target;}
struct MovementScope{MovementScope(MotionMaster&,MovementOwner,bool){}};
void MoveFollow(Player* p,float d,float,bool,bool){target=p;distance=d;owned=true;++moves;}};
struct GroupReference{Player* p=nullptr;GroupReference* nextRef=nullptr;
Player* getSource(){return p;}GroupReference* next(){return nextRef;}};
struct Group{GroupReference* first=nullptr;GroupReference* GetFirstMember(){return first;}};
struct Player:Unit{bool alive=true,world=true,combat=false,real=false,teleport=false;
Group* group=nullptr;PlayerbotAI* ai=nullptr;MotionMaster motion;
bool IsAlive(){return alive;}bool IsInWorld(){return world;}bool IsBeingTeleported(){return teleport;}
bool IsInCombat(){return combat;}bool isRealPlayer(){return real;}bool IsInMap(Player* p){return p->group==group;}
Group* GetGroup(){return group;}PlayerbotAI* GetPlayerbotAI(){return ai;}
MotionMaster* GetMotionMaster(){return &motion;}float GetDistance(Player* p){return std::fabs(x-p->x);}};
struct PlayerbotAI{Player* bot;bool movable=true,castMovable=true,pickup=false;float closeRange=5;
ObjectGuid m_playerPullFollowTank,m_cancelledPlayerPullTank;uint64 m_cancelledPlayerPullCommandId=0;
Player* GetBot(){return bot;}bool IsRealPlayer(){return bot->real;}bool CanMove(){return movable;}
bool CanMoveDuringFsmCast(){return castMovable;}float GetRange(char const*){return closeRange;}
void UpdatePlayerPullFollow(bool cancel=false);};
struct PullStrategy{bool accepted=true,back=false;uint64 command=1;Unit* target=nullptr;
static PullStrategy* Get(PlayerbotAI*);
bool HasAcceptedPlayerPull(){return accepted;}bool IsPlayerPullback(){return back;}
uint64 GetPlayerPullCommandId(){return command;}Unit* GetTarget(){return target;}} opening;
PlayerbotAI* tankAI=nullptr;
PullStrategy* PullStrategy::Get(PlayerbotAI* a){return a==tankAI?&opening:nullptr;}
bool IsTankCombatPickup(PlayerbotAI* a){return a->pickup;}
struct{bool boostFollow=false;}sPlayerbotAIConfig;
namespace env{bool active=true,buffsReady=true,partyCombat=false,buffIssued=false,ccPull=false;
int prepCalls=0,positionCalls=0;}
namespace malacrass{
constexpr uint32 MapId=568,Boss=24239;
struct Task{ObjectGuid owner;};struct Plan{bool active=true;ObjectGuid boss{99};std::vector<Task> controls;}plan;
Plan Current(Player*){auto p=plan;p.active=env::active;return p;}
bool BuffsReady(Player*){return env::buffsReady;}
@READY@
@OWNER@
}
@FOLLOW@
struct BotMem{bool holdThisTick=false,openingHoldThisTick=false;};
bool PartyInCombat(Player*,bool){return env::partyCombat;}
bool TryMalacrassPreparation(PlayerbotAI*,BotMem*){++env::prepCalls;return env::buffIssued;}
struct PositionResult{bool consumesTick=true;};
enum class PositionPhase{Mechanic};
PositionResult TickPosition(PlayerbotAI*,BotMem*,PositionPhase){++env::positionCalls;return{};}
bool Preparation(PlayerbotAI* ai,BotMem* m){Player* bot=ai->GetBot();
@PREP@
return false;}
namespace partypos{struct Slot{};}
namespace akilzon{bool GauntletPositionActive(Player*){return false;}}
namespace ai::shareddamage{struct Choice{};bool GetChoice(Player*,Choice&){return false;}}
struct FixedBossPoint{};
bool TankCrowdControlPoint(Player*,FixedBossPoint&){return env::ccPull;}
struct Fight{Unit* boss;};Unit boss{99,NPC_MALACRASS};
Fight FindZulAmanFight(Player*){return {&boss};}
bool JanalaiRingActive(Player*,Unit*){return false;}
bool HalazziLashSlot(Player*,Unit*,partypos::Slot&){return false;}
Player* AkilzonStormTarget(Unit*){return nullptr;}
bool AkilzonStormSeat(Player*,Fight,partypos::Slot&){return false;}
bool DoorBacklineSlot(Player*,partypos::Slot&,bool=false){return false;}
bool MeleeGroundSlot(Player*,partypos::Slot&){return false;}bool MurmurActive(Player*){return false;}
@ACTIVE@
int main(){int checks=0,failed=0;auto check=[&](bool ok,char const* msg){++checks;if(!ok){++failed;std::cout<<"FAIL "<<msg<<'\n';}};
Player tank;tank.id=1;PlayerbotAI tai{&tank};tank.ai=&tai;tankAI=&tai;
GroupReference ref{&tank};Group group{&ref};tank.group=&group;opening.target=&boss;
std::vector<Player> members(9);std::vector<PlayerbotAI> ais;
ais.reserve(9);for(int i=0;i<9;++i){members[i].id=i+2;members[i].group=&group;ais.push_back({&members[i]});members[i].ai=&ais.back();}
for(int i=0;i<4;++i)malacrass::plan.controls.push_back({members[i].GetObjectGuid()});
check(malacrass::PreparationReady(&tank),"complete controls and buffs admit normal pull without raid coordinate gates");
malacrass::plan.controls.pop_back();check(!malacrass::PreparationReady(&tank),"missing fourth assignment still blocks pull");
malacrass::plan.controls.push_back({members[3].GetObjectGuid()});
env::buffsReady=false;check(!malacrass::PreparationReady(&tank),"missing preparation buff still blocks pull");env::buffsReady=true;
tank.x=20;
for(int i=0;i<9;++i){ais[i].UpdatePlayerPullFollow();check(i<4?members[i].motion.moves==1:members[i].motion.moves==0,"only four assigned controllers close the initial twenty-yard gap");}
tank.x=50;
for(int i=0;i<9;++i){ais[i].UpdatePlayerPullFollow();check(members[i].motion.target==&tank&&members[i].motion.distance==(i<4?5.0f:25.0f),"moving tank uses close controller follow or default far follow");}
Player& controller=members[0];PlayerbotAI& cai=ais[0];
controller.x=48;cai.UpdatePlayerPullFollow();check(!controller.motion.owned,"close controller releases follow on arrival");
tank.x=80;cai.castMovable=false;int before=controller.motion.moves;cai.UpdatePlayerPullFollow();check(controller.motion.moves==before,"follow does not interrupt an owned cast");cai.castMovable=true;
cai.UpdatePlayerPullFollow();check(controller.motion.owned,"controller resumes close follow when movement is allowed");
controller.combat=true;cai.UpdatePlayerPullFollow();check(!controller.motion.owned,"combat releases opening follow for control casting");
controller.combat=false;cai.UpdatePlayerPullFollow();check(!controller.motion.owned,"same old command does not restart follow after combat");
++opening.command;cai.UpdatePlayerPullFollow();check(controller.motion.owned,"fresh pull command permits following again");
cai.UpdatePlayerPullFollow(true);check(!controller.motion.owned,"explicit follow cancellation releases movement");
++opening.command;opening.back=true;cai.UpdatePlayerPullFollow();check(!controller.motion.owned,"pullback keeps the party in place");opening.back=false;
Unit otherBoss{100,NPC_NALORAKK};opening.target=&otherBoss;++opening.command;
cai.UpdatePlayerPullFollow();check(controller.motion.distance==25.0f,"unrelated boss retains default far follow");opening.target=&boss;
BotMem mem;env::buffIssued=false;check(!Preparation(&cai,&mem),"no pending buff leaves normal pull available");
check(env::positionCalls==0,"preparation does not move the raid to encounter slots");
env::buffIssued=true;check(Preparation(&cai,&mem)&&mem.holdThisTick&&mem.openingHoldThisTick,"actual preparation buff consumes its tick");
int prepBefore=env::prepCalls;env::partyCombat=true;Preparation(&cai,&mem);check(env::prepCalls==prepBefore,"party combat releases preparation");
env::partyCombat=false;env::active=false;check(!Preparation(&cai,&mem),"unrelated encounters bypass preparation");env::active=true;
check(!MechanicActive(&controller),"Malacrass has no standing mechanic formation");
env::ccPull=true;check(MechanicActive(&tank),"global tank separation from CC remains active");
std::cout<<checks<<" checks, "<<failed<<" failures\n";return failed?1:0;}
'''
    for marker, source in pieces.items():
        fixture = fixture.replace(marker, source)
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='malacrass-preparation-'))
    out.mkdir(parents=True, exist_ok=True)
    cpp, binary = out/'fixture.cpp', out/'fixture'
    cpp.write_text(fixture, encoding='utf-8')
    build = subprocess.run(['g++','-std=c++17','-O1','-g','-Wall','-Wextra',
        '-Wno-missing-field-initializers','-Werror','-fsanitize=address,undefined',
        '-fno-pie','-no-pie',str(cpp),'-o',str(binary)], capture_output=True,text=True)
    (out/'compile.log').write_text(build.stdout+build.stderr, encoding='utf-8')
    if build.returncode:
        print(build.stderr)
        return build.returncode
    run = subprocess.run([str(binary)],capture_output=True,text=True,timeout=20)
    (out/'result.log').write_text(run.stdout+run.stderr,encoding='utf-8')
    (out/'manifest.json').write_text(json.dumps({
        'source_sha256':{str(p):hashlib.sha256(p.read_bytes()).hexdigest() for p in paths},
        'exit_code':run.returncode,'scope':__doc__},indent=2)+'\n',encoding='utf-8')
    print(run.stdout+run.stderr,end='')
    return run.returncode
if __name__=='__main__':
    raise SystemExit(main())
