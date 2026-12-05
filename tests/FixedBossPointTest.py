#!/usr/bin/env python3
"""Run extracted fixed-point admission and shared-driver adapter with explicit mocks."""
import argparse
import json
from pathlib import Path
import subprocess
import sys
sys.dont_write_bytecode = True
from IllhoofAoeTest import extract

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--output-dir', type=Path, required=True)
a = p.parse_args()
root = Path(__file__).resolve().parents[1]
h = (root/'playerbot/EncounterPositioning.h').read_text(encoding='utf-8-sig')
actions = (root/'playerbot/strategy/actions/PartyPositionActions.cpp').read_text(encoding='utf-8-sig')
parts = [extract(h, '        struct FixedBossPoint')+';\nbool TankCrowdControlPoint(Player*,FixedBossPoint&){return false;}',
         extract(h, '        inline bool FixedBossPointPending('),
         extract(h, '        inline bool DriveBossToPoint(PlayerbotAI* ai, Player* bot, FixedBossPoint const& point,'),
         extract(h, '        inline bool MechanicFixedBossPoint(')]
possible = extract(actions, 'bool MoveToPartySlotAction::isPossible(')
execute = extract(actions, 'bool MoveToPartySlotAction::Execute(')
assert 'encounterposition::DriveBossToPoint(ai, bot, fixed, owner,' in execute
assert execute.index('MechanicFixedBossPoint(bot, slot, fixed)') < execute.index('// Collection must')
fixture = r'''
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <map>
#include <stdexcept>
#include "playerbot/BossPullGeometry.h"
using uint32=std::uint32_t;
constexpr int NPC_JANALAI=23578,NPC_NALORAKK=23576,DIST_CALC_NONE=0;
struct Spline {bool done=true;bool Finalized()const{return done;}};
struct Unit {float x=0,y=0,z=0,ground=0;bool moving=false,channel=false,marked=false,alive=true,world=true;
 int entry=NPC_JANALAI;Spline spline;Spline* movespline=&spline;
 float GetPositionX()const{return x;}float GetPositionY()const{return y;}float GetPositionZ()const{return z;}
 bool IsMoving()const{return moving;}int GetEntry()const{return entry;}
 bool HasAura(int s)const{return s==42621?channel:s==42629&&marked;}
 bool IsAlive()const{return alive;}bool IsInWorld()const{return world;}
 void UpdateGroundPositionZ(float,float,float& value)const{value=ground;}
};
struct Creature:Unit{Unit* GetVictim(){return nullptr;}};
struct Store {std::map<int,Creature*> objects;template<class T>auto begin(){return objects.begin();}template<class T>auto end(){return objects.end();}};
struct Map {Store store;Store& GetObjectsStore(){return store;}};
struct Player:Unit {Map map;bool casting=false;
 Map* GetMap(){return &map;}bool IsNonMeleeSpellCasted(bool,bool,bool)const{return casting;}
 float GetDistance(float a,float b,float c,int=0)const{return (x-a)*(x-a)+(y-b)*(y-b)+(z-c)*(z-c);}};
struct PlayerbotAI{Player* bot;Player* GetBot()const{return bot;}static bool IsTank(Player*){return true;}};enum class MovementOwner{Mechanic};
namespace ai::spread {
 struct Profile {Point center;bool centerSet=false;float bossTolerance=2;struct{float arrivalTolerance=.5f;}geometry;};
 Point At(Unit* u){return {u->x,u->y,u->z};}}
namespace partypos {struct Slot{float x=0,y=0,z=0;};Slot slot;bool safe=true,assigned=true,active=true;
 bool SafeFromHazards(Player*,float,float){return safe;}
 using MechanicActiveFn=bool(*)(Player*);using MechanicInterruptFn=bool(*)(Player*);
 bool Active(Player*){return active;}bool Interrupt(Player*){return false;}
 MechanicActiveFn MechanicActiveProvider(){return Active;}MechanicInterruptFn MechanicInterruptProvider(){return Interrupt;}
 bool SlotFor(Player*,Slot& out,char const** why){out=slot;*why="mechanic";return assigned;}
 bool TankWallAssigned(Player*){return false;}bool TacticalSpreadAssigned(Player*){return false;}}
namespace ai::shareddamage {struct Choice{};bool GetChoice(Player*,Choice&){return false;}float ArrivalTolerance(Player*){return .5f;}}
namespace ai::janalai {Player* mainTank=nullptr;bool platform=true;struct Tanks{Player* main;};
 Tanks AssignTanks(Player*){return {mainTank};}bool OnPlatform(Player*){return platform;}
 bool Center(Player*,float& x,float& y,float& z){x=0;y=0;z=.36f;return true;}}
namespace ai::gruul {bool OwnsPosition(Player*){return false;}}
namespace ai::encounterposition {
 bool delegated=false;spread::Profile received;Unit* receivedBoss=nullptr;
 bool DriveBossToPoint(PlayerbotAI*,Player*,Unit* boss,spread::Point const&,spread::Profile const& profile,MovementOwner,uint32&,uint32&,bool*,bool,bool){delegated=true;received=profile;receivedBoss=boss;return true;}
 namespace mechanics {constexpr float NalorakkPlatformZ=40,NalorakkFightX=0,NalorakkFightY=0,NalorakkFightZ=0;struct Fight{Creature* boss;};Creature* boss=nullptr;
 Fight FindZulAmanFight(Player*){return {boss};}
 bool ZulAmanSlot(Player*,Fight const&,partypos::Slot& out){out=partypos::slot;return true;}}
 bool SlotMayInterruptCast(PlayerbotAI*){return false;}
// FUNCTIONS
}
using namespace ai;
void TraceMurmurMove(Player*,char const*){}
struct MoveToPartySlotAction {Player* bot;PlayerbotAI* ai;bool isPossible();};
// POSSIBLE
int main(){int checks=0;auto require=[&](bool v){++checks;if(!v)throw std::runtime_error("check "+std::to_string(checks));};
 Player tank,adds;PlayerbotAI ai{&tank};Creature boss,bomb;encounterposition::mechanics::boss=&boss;janalai::mainTank=&tank;
 partypos::slot={-3.7f,0,0};tank.x=-3.7f;boss.x=-2.338f;boss.ground=0;
 encounterposition::FixedBossPoint point;
 require(encounterposition::MechanicFixedBossPoint(&tank,partypos::slot,point));
 require(point.center.z==0&&point.tolerance==2.0f); // DBC Z .36 must be grounded
 require(encounterposition::FixedBossPointPending(point));
 MoveToPartySlotAction action{&tank,&ai};require(action.isPossible()); // tank seated, boss displaced
 boss.x=0;require(!encounterposition::FixedBossPointPending(point));require(!action.isPossible());
 boss.x=2.001f;require(action.isPossible());boss.x=1.999f;require(!action.isPossible());
 boss.moving=true;boss.spline.done=false;require(action.isPossible());boss.moving=false;boss.spline.done=true;
 tank.x=-3.4f;require(action.isPossible());tank.x=-3.7f;
 require(!encounterposition::MechanicFixedBossPoint(&adds,partypos::slot,point));
 janalai::mainTank=&adds;require(!encounterposition::MechanicFixedBossPoint(&tank,partypos::slot,point));janalai::mainTank=&tank;
 boss.channel=true;require(!encounterposition::MechanicFixedBossPoint(&tank,partypos::slot,point));boss.channel=false;
 bomb.entry=23920;bomb.marked=true;tank.map.store.objects[1]=&bomb;
 require(!encounterposition::MechanicFixedBossPoint(&tank,partypos::slot,point));bomb.marked=false;
 partypos::safe=false;require(!encounterposition::MechanicFixedBossPoint(&tank,partypos::slot,point));partypos::safe=true;
 partypos::Slot other=partypos::slot;other.y=1;require(!encounterposition::MechanicFixedBossPoint(&tank,other,point));
 janalai::platform=false;require(!encounterposition::MechanicFixedBossPoint(&tank,partypos::slot,point));janalai::platform=true;
 require(encounterposition::MechanicFixedBossPoint(&tank,partypos::slot,point));
 uint32 move=0,log=0;require(encounterposition::DriveBossToPoint(&ai,&tank,point,MovementOwner::Mechanic,move,log));
 require(encounterposition::delegated&&encounterposition::receivedBoss==&boss);
 require(encounterposition::received.bossTolerance==2.0f&&encounterposition::received.geometry.arrivalTolerance==.25f);
 point.tolerance=4;point.arrivalTolerance=2;
 require(encounterposition::DriveBossToPoint(&ai,&tank,point,MovementOwner::Mechanic,move,log));
 require(encounterposition::received.bossTolerance==4&&encounterposition::received.geometry.arrivalTolerance==2);
 require(!encounterposition::DriveBossToPoint(&ai,&adds,point,MovementOwner::Mechanic,move,log));
 boss.x=2.338f;tank.casting=true;require(!action.isPossible());tank.casting=false;
 partypos::assigned=false;require(!action.isPossible());
 std::cout<<"{\"checks\":"<<checks<<",\"failed\":0}\n";
}
'''
generated = fixture.replace('// FUNCTIONS', '\n'.join(parts)).replace('// POSSIBLE', possible)
a.output_dir.mkdir(parents=True, exist_ok=True)
cpp=a.output_dir/'FixedBossPointTest.cpp';binary=a.output_dir/'FixedBossPointTest'
cpp.write_text(generated)
build=subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-O1','-g','-fsanitize=address,undefined','-fno-pie','-no-pie','-I'+str(root),str(cpp),'-o',str(binary)],capture_output=True,text=True)
(a.output_dir/'compile.log').write_text(build.stdout+build.stderr)
if build.returncode: print(build.stderr);raise SystemExit(build.returncode)
run=subprocess.run([str(binary)],capture_output=True,text=True)
(a.output_dir/'run.stdout.log').write_text(run.stdout);(a.output_dir/'run.stderr.log').write_text(run.stderr)
print(run.stdout+run.stderr,end='')
summary={'compile_returncode':build.returncode,'run_returncode':run.returncode,'passed':run.returncode==0 and not run.stderr,'limits':'Extracted admission/isPossible and delegation with mocks; actual geometry is verified separately. No native encounter/path movement.'}
(a.output_dir/'summary.json').write_text(json.dumps(summary,indent=2)+'\n')
raise SystemExit(0 if summary['passed'] else 1)
