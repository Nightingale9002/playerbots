#!/usr/bin/env python3
"""Execute Nightbane phase policy and dispatch against controlled threat changes."""
from pathlib import Path
import subprocess,tempfile
from HealerTargetPriorityTest import extract
from TankPullOrdersTest import extract as extract_block

module=Path(__file__).resolve().parents[1]
source=(module/'playerbot/encounters/nightbane/nightbane.cpp').read_text()
fsm=(module/'playerbot/strategy/DpsFsm.cpp').read_text()
collect=extract(fsm,'HealCollectTargets')[0]
code=r'''
#include <algorithm>
#include <vector>
#include <iostream>
#include "playerbot/HealingStrategy.h"
namespace healing=ai::healing;
namespace ai::dpsfsm {enum class TickResult {Decline,Acted,Waiting};}
namespace dpsfsm=ai::dpsfsm;
enum {TYPEID_PLAYER=1,TYPEID_UNIT=2,ATTACKING_TARGET_TOPAGGRO=3,SELECT_FLAG_PLAYER=4};
struct Unit {int type=TYPEID_PLAYER;int guid=0;int GetTypeId(){return type;}bool IsPlayer(){return type==TYPEID_PLAYER;}int GetObjectGuid(){return guid;}virtual ~Unit()=default;};
struct Player:Unit {bool healer=true,tankSpec=false;unsigned GetGUIDLow(){return guid;}};
struct Creature {bool combat=true;Unit* top=nullptr;Unit* SelectAttackingTarget(int kind,int offset,void* spell,int flags){if(kind!=ATTACKING_TARGET_TOPAGGRO||offset||spell||flags!=SELECT_FLAG_PLAYER)throw 1;return top;}bool IsInCombat(){return combat;}};
struct PlayerbotAI {static bool IsHeal(Player* p){return p->healer;}static bool IsTank(Player* p){return p->tankSpec;}};
enum class Phase {Intro,Ground,Air,Takeoff,Landing};
struct Fight {Creature* boss=nullptr;Phase phase=Phase::Air;std::vector<Player*> members;Player* main=nullptr;} fight;
Fight Find(Player*){return fight;}bool Air(Fight const& f){return f.phase==Phase::Air||f.phase==Phase::Takeoff;}
struct BotMem {int healOpeningPatient=0;};
struct HealTgt {bool tank=false,rescuePriority=false;float hpPct=45,emergencyHp=35;};
bool assignedTank=false;
namespace encountergroup {bool IsAssignedTank(Player*,Unit*){return assignedTank;}}
'''
code+='\n'+extract(source,'FullHealthPatient')[0]+'\n'+extract(source,'HealingStrategy')[0]+'\n'+extract(source,'Heal')[0]
code+='\nHealTgt Classify(Player* bot, Unit* u, bool, Player* strategyTank, unsigned tankGuid=0, int opening=0){HealTgt h;BotMem mem;mem.healOpeningPatient=opening;BotMem* m=&mem;\n'
code+=extract_block(collect,'            if (u->GetTypeId()==TYPEID_PLAYER)')+'\n'
code+=extract_block(collect,'            {\n                Player* mp = u->IsPlayer()')+'\nreturn h;}\n'
code+=r'''
int main(){
 Player healer,tank,other;Creature boss;fight.boss=&boss;fight.members={&healer,&tank};fight.main=&tank;boss.top=&tank;int checks=0;
 healer.guid=1;tank.guid=2;other.guid=3;tank.tankSpec=other.tankSpec=true;tank.healer=other.healer=false;
 auto check=[&](bool result){++checks;if(!result){std::cerr<<"failed "<<checks<<"\n";exit(1);}};
 for(auto phase:{Phase::Takeoff,Phase::Air,Phase::Landing}){
  fight.phase=phase;check(FullHealthPatient(&healer)==&tank);
  auto policy=HealingStrategy(&healer);
  check(policy.active&&policy.raidHealing&&policy.healthGoal==100&&policy.focus==&tank&&!policy.tank);
  boss.top=&healer;check(FullHealthPatient(&healer)==&healer);check(HealingStrategy(&healer).focus==&healer);boss.top=&tank;
 }
 fight.phase=Phase::Ground;check(!FullHealthPatient(&healer));check(HealingStrategy(&healer).active);
 auto ground=HealingStrategy(&healer);check(ground.tank==&tank&&!ground.raidHealing&&ground.healthGoal==0);
 for(auto phase:{Phase::Intro,Phase::Takeoff,Phase::Air,Phase::Landing}){fight.phase=phase;check(!HealingStrategy(&healer).tank);}
 fight.phase=Phase::Ground;
 auto main=Classify(&healer,&tank,true,HealingStrategy(&healer).tank);check(main.tank);check(main.emergencyHp==50);
 for(bool assigned:{false,true}){assignedTank=assigned;
  for(unsigned explicitTank:{0u,3u})for(int opening:{0,3}){
   auto off=Classify(&healer,&other,true,HealingStrategy(&healer).tank,explicitTank,opening);
   check(!off.tank);check(off.emergencyHp==50&&off.rescuePriority);
  }
 }
 assignedTank=false;
 check(Classify(&healer,&other,true,nullptr).tank); // Air retains collector tank treatment.
 check(Classify(&healer,&other,false,nullptr).tank); // Other encounters retain class tank treatment.
 check(Classify(&healer,&healer,true,&tank).emergencyHp==50);
 fight.phase=Phase::Air;boss.top=nullptr;check(!FullHealthPatient(&healer));check(HealingStrategy(&healer).healthGoal==100); // threat reset still heals the whole raid
 boss.top=&other;check(!FullHealthPatient(&healer));check(!HealingStrategy(&healer).focus); // never focus another raid
 boss.top=&tank;healer.healer=false;check(!FullHealthPatient(&healer));check(!HealingStrategy(&healer).active);healer.healer=true;
 int calls=0;dpsfsm::TickResult result=dpsfsm::TickResult::Decline;
 auto execute=[&](healing::Strategy const& policy){++calls;check(policy.healthGoal==100&&policy.raidHealing);return dpsfsm::TickResult::Waiting;};
 check(Heal(&healer,execute,result));check(calls==1&&result==dpsfsm::TickResult::Waiting);
 boss.combat=false;check(!FullHealthPatient(&healer));check(!HealingStrategy(&healer).active);
 check(!Heal(&healer,execute,result)&&calls==1);boss.combat=true;
 tank.type=TYPEID_UNIT;check(!FullHealthPatient(&healer));tank.type=TYPEID_PLAYER;
 fight.boss=nullptr;check(!FullHealthPatient(&healer));check(!FullHealthPatient(nullptr));check(!HealingStrategy(&healer).active);check(!HealingStrategy(nullptr).active);
 std::cout<<checks<<" Nightbane healing checks passed\n";
}
'''
with tempfile.TemporaryDirectory() as tmp:
 p=Path(tmp);(p/'test.cpp').write_text(code)
 subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-I',str(module),str(p/'test.cpp'),'-o',str(p/'test')],check=True)
 subprocess.run([str(p/'test')],check=True)
