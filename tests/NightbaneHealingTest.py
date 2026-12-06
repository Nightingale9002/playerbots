#!/usr/bin/env python3
"""Execute native Nightbane patient selection against controlled threat changes."""
from pathlib import Path
import subprocess,tempfile
from HealerTargetPriorityTest import extract

module=Path(__file__).resolve().parents[1]
source=(module/'playerbot/encounters/nightbane/nightbane.cpp').read_text()
code=r'''
#include <algorithm>
#include <vector>
#include <iostream>
enum {TYPEID_PLAYER=1,TYPEID_UNIT=2,ATTACKING_TARGET_TOPAGGRO=3,SELECT_FLAG_PLAYER=4};
struct Unit {int type=TYPEID_PLAYER;int GetTypeId(){return type;}virtual ~Unit()=default;};
struct Player:Unit {bool healer=true;};
struct Creature {bool combat=true;Unit* top=nullptr;Unit* SelectAttackingTarget(int kind,int offset,void* spell,int flags){if(kind!=ATTACKING_TARGET_TOPAGGRO||offset||spell||flags!=SELECT_FLAG_PLAYER)throw 1;return top;}bool IsInCombat(){return combat;}};
struct PlayerbotAI {static bool IsHeal(Player* p){return p->healer;}};
enum class Phase {Intro,Ground,Air,Takeoff,Landing};
struct Fight {Creature* boss=nullptr;Phase phase=Phase::Air;std::vector<Player*> members;} fight;
Fight Find(Player*){return fight;}bool Air(Fight const& f){return f.phase==Phase::Air||f.phase==Phase::Takeoff;}
'''
code+='\n'+extract(source,'FullHealthPatient')[0]+'\n'+extract(source,'HealingActive')[0]
code+=r'''
int main(){
 Player healer,tank,other;Creature boss;fight.boss=&boss;fight.members={&healer,&tank};boss.top=&tank;int checks=0;
 auto check=[&](bool result){++checks;if(!result){std::cerr<<"failed "<<checks<<"\n";exit(1);}};
 for(auto phase:{Phase::Takeoff,Phase::Air,Phase::Landing}){fight.phase=phase;check(FullHealthPatient(&healer)==&tank);boss.top=&healer;check(FullHealthPatient(&healer)==&healer);boss.top=&tank;}
 fight.phase=Phase::Ground;check(!FullHealthPatient(&healer));check(HealingActive(&healer));
 fight.phase=Phase::Air;boss.top=nullptr;check(!FullHealthPatient(&healer)); // takeoff threat reset
 boss.top=&other;check(!FullHealthPatient(&healer)); // never heal another raid
 boss.top=&tank;healer.healer=false;check(!FullHealthPatient(&healer));healer.healer=true;
 boss.combat=false;check(!FullHealthPatient(&healer));check(!HealingActive(&healer));boss.combat=true;
 tank.type=TYPEID_UNIT;check(!FullHealthPatient(&healer));tank.type=TYPEID_PLAYER;
 fight.boss=nullptr;check(!FullHealthPatient(&healer));check(!FullHealthPatient(nullptr));
 std::cout<<checks<<" Nightbane healing checks passed\n";
}
'''
with tempfile.TemporaryDirectory() as tmp:
 p=Path(tmp);(p/'test.cpp').write_text(code)
 subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror',str(p/'test.cpp'),'-o',str(p/'test')],check=True)
 subprocess.run([str(p/'test')],check=True)
