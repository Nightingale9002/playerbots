#!/usr/bin/env python3
"""Execute native Nightbane patient selection against controlled threat changes."""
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
code+='\n'+extract(source,'FullHealthPatient')[0]+'\n'+extract(source,'HealingActive')[0]+'\n'+extract(source,'GroundHealingTank')[0]
code+='\nHealTgt Classify(Player* bot, Unit* u, bool nightbaneHealing, Player* groundHealingTank, unsigned tankGuid=0, int opening=0){HealTgt h;BotMem mem;mem.healOpeningPatient=opening;BotMem* m=&mem;\n'
code+=extract_block(collect,'            if (nightbaneHealing && u->GetTypeId()==TYPEID_PLAYER)')+'\n'
code+=extract_block(collect,'            {\n                Player* mp = u->IsPlayer()')+'\nreturn h;}\n'
code+=r'''
int main(){
 Player healer,tank,other;Creature boss;fight.boss=&boss;fight.members={&healer,&tank};fight.main=&tank;boss.top=&tank;int checks=0;
 healer.guid=1;tank.guid=2;other.guid=3;tank.tankSpec=other.tankSpec=true;tank.healer=other.healer=false;
 auto check=[&](bool result){++checks;if(!result){std::cerr<<"failed "<<checks<<"\n";exit(1);}};
 for(auto phase:{Phase::Takeoff,Phase::Air,Phase::Landing}){fight.phase=phase;check(FullHealthPatient(&healer)==&tank);boss.top=&healer;check(FullHealthPatient(&healer)==&healer);boss.top=&tank;}
 fight.phase=Phase::Ground;check(!FullHealthPatient(&healer));check(HealingActive(&healer));
 check(GroundHealingTank(&healer)==&tank);
 for(auto phase:{Phase::Intro,Phase::Takeoff,Phase::Air,Phase::Landing}){fight.phase=phase;check(!GroundHealingTank(&healer));}
 fight.phase=Phase::Ground;
 auto main=Classify(&healer,&tank,true,GroundHealingTank(&healer));check(main.tank);check(main.emergencyHp==35);
 for(bool assigned:{false,true}){assignedTank=assigned;
  for(unsigned explicitTank:{0u,3u})for(int opening:{0,3}){
   auto off=Classify(&healer,&other,true,GroundHealingTank(&healer),explicitTank,opening);
   check(!off.tank);check(off.emergencyHp==50&&off.rescuePriority);
  }
 }
 assignedTank=false;
 check(Classify(&healer,&other,true,nullptr).tank); // Air retains collector tank treatment.
 check(Classify(&healer,&other,false,nullptr).tank); // Other encounters retain class tank treatment.
 check(Classify(&healer,&healer,true,&tank).emergencyHp==60);
 fight.phase=Phase::Air;boss.top=nullptr;check(!FullHealthPatient(&healer)); // takeoff threat reset
 boss.top=&other;check(!FullHealthPatient(&healer)); // never heal another raid
 boss.top=&tank;healer.healer=false;check(!FullHealthPatient(&healer));healer.healer=true;
 boss.combat=false;check(!FullHealthPatient(&healer));check(!HealingActive(&healer));check(!GroundHealingTank(&healer));boss.combat=true;
 tank.type=TYPEID_UNIT;check(!FullHealthPatient(&healer));tank.type=TYPEID_PLAYER;
 fight.boss=nullptr;check(!FullHealthPatient(&healer));check(!FullHealthPatient(nullptr));check(!GroundHealingTank(&healer));
 std::cout<<checks<<" Nightbane healing checks passed\n";
}
'''
with tempfile.TemporaryDirectory() as tmp:
 p=Path(tmp);(p/'test.cpp').write_text(code)
 subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror',str(p/'test.cpp'),'-o',str(p/'test')],check=True)
 subprocess.run([str(p/'test')],check=True)
