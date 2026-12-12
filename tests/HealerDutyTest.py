#!/usr/bin/env python3
"""Exercise production healer allocation, mana handoff and tank triage.

Group membership, mana and encounter patients are controlled native seams.
The allocator and patient selectors are extracted unchanged from DpsFsm.cpp.
"""
from pathlib import Path
import argparse
import subprocess
import tempfile
from HealerTargetPriorityTest import extract

module = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--source', type=Path, default=module/'playerbot/strategy/DpsFsm.cpp')
args = parser.parse_args()
source = args.source.read_text(encoding='utf-8')
code = r'''
#include "playerbot/HealingStrategy.h"
namespace healing=ai::healing;
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <mutex>
#include <set>
#include <vector>
using uint32=uint32_t;
enum {CLASS_SHAMAN=7,CLASS_PRIEST=5,CLASS_DRUID=11,CLASS_PALADIN=2};
struct Unit {virtual ~Unit()=default;virtual bool IsPlayer(){return false;}
 std::set<Unit*> attackers;std::set<Unit*> const& getAttackers()const{return attackers;}};
struct Group;
struct PlayerbotAI;
struct Player:Unit {
 uint32 guid=0;int cls=0,battle=1;float mana=100;float hp=100;
 bool healer=false,tank=false,alive=true,world=true,sameMap=true,charmed=false;Group* group=nullptr;
 bool IsPlayer() override{return true;}bool IsAlive(){return alive;}bool IsInWorld(){return world;}
 bool IsInMap(Player*){return sameMap;}bool HasCharmer(){return charmed;}
 uint32 GetGUIDLow(){return guid;}uint32 GetObjectGuid(){return guid;}float GetPowerPercent(){return mana;}float GetHealthPercent(){return hp;}
 int getClass(){return cls;}Group* GetGroup(){return group;}PlayerbotAI* GetPlayerbotAI();
};
struct GroupReference {Player* player=nullptr;GroupReference* following=nullptr;
 Player* getSource(){return player;}GroupReference* next(){return following;}};
struct Group {GroupReference* first=nullptr;uint32 leader=24;bool raid=false;uint32 count=5;
 GroupReference* GetFirstMember(){return first;}bool IsLeader(uint32 guid){return leader==guid;}
 bool IsRaidGroup()const{return raid;}uint32 GetMembersCount()const{return count;}};
struct Spec {enum {Unknown,Holy,Discipline};};
struct BotMem {int role=0,spec=Spec::Unknown;float recover=20;};
std::map<uint32,BotMem> memories;
BotMem* Mem(uint32 guid){return &memories[guid];}
double TP(BotMem* mem,char const* key,double fallback){
 if(!std::strcmp(key,"heal_role"))return mem->role;
 if(!std::strcmp(key,"recover_mana"))return mem->recover;
 return fallback;
}
struct PlayerbotAI {bool IsRealPlayer(){return false;}bool HasAura(char const*,Player*){return false;}static bool IsHeal(Player* p){return p->healer;}static bool IsTank(Player* p){return p->tank;}};
PlayerbotAI* Player::GetPlayerbotAI(){static PlayerbotAI ai;return &ai;}
std::mutex s_disabledMutex;
std::map<uint32,std::set<uint32>> s_healTargets;
namespace gruul {Player* patient=nullptr;Player* FullHealthPatient(Player*){return patient;}}
healing::Strategy encounter;
namespace ai::healing {Strategy For(Player*){return encounter;}}
namespace encountergroup {
 bool active=false;Player* patient=nullptr;
 bool Active(Player*){return active;}Player* FullHealthPatient(Player*){return patient;}
 bool AllowsHealing(Player* bot,Player* other){return !active||bot->battle==other->battle;}
 bool IsAssignedTank(Player* bot,Player* other){return AllowsHealing(bot,other)&&other->tank;}
}
struct Snapshot {Player* bot=nullptr;healing::Strategy healing;};
struct HealCfg {};
bool HealWithoutHealthThreshold(PlayerbotAI*,Player*){return false;}
'''
for name, is_struct in [('HealTgt', True), ('HealDuty', True), ('HealAssignedDutyFor', False),
                        ('HealDutyFor', False), ('HealTankTargetPct', False), ('HealTriagePriority', False),
                        ('HealPrioritizeTanks', False), ('HealLowestCurrent', False)]:
    code += '\n' + extract(source, name, struct=is_struct)[0] + '\n'
code += r'''
int main(){
 int checks=0;
 auto check=[&](bool ok,char const* label){++checks;if(!ok){std::cerr<<"failed "<<checks<<": "<<label<<"\n";std::exit(1);}};
 Player main,off,priest,shaman,druid;
 main.guid=24;main.tank=true;off.guid=107;off.tank=true;
 priest.guid=42;priest.cls=CLASS_PRIEST;priest.healer=true;
 shaman.guid=57;shaman.cls=CLASS_SHAMAN;shaman.healer=true;
 druid.guid=73;druid.cls=CLASS_DRUID;druid.healer=true;
 Group group;GroupReference refs[5];Player* members[]={&main,&off,&priest,&shaman,&druid};
 for(int i=0;i<5;++i){members[i]->group=&group;refs[i].player=members[i];refs[i].following=i<4?&refs[i+1]:nullptr;}
 group.first=refs;
 auto duty=[&](Player& p){return HealDutyFor(&p,Mem(p.guid),healing::For(&p));};
 auto primary=[&](Player& p,Player& t){auto d=duty(p);return d.role==1&&d.tank==&t;};
 check(duty(shaman).role==2,"ordinary raid healer retained");
 check(primary(priest,main),"ordinary main-tank primary");
 check(primary(druid,off),"ordinary off-tank primary");
 for(float mana:{19.99f,20.0f,20.01f}) {
  priest.mana=mana;
  check(primary(shaman,main)==(mana<20),"handoff at configured mana boundary");
  check(primary(priest,main)==(mana>=20),"nominal primary resumes when mana recovers");
  check(primary(druid,off),"different tank primary is not stolen");
 }
 priest.mana=25;Mem(42)->recover=30;
 check(primary(shaman,main),"owner-specific recovery threshold");
 Mem(57)->recover=40;shaman.mana=39;
 check(primary(priest,main)&&duty(shaman).role==2,"replacement must meet its own threshold");
 Mem(42)->recover=20;Mem(57)->recover=20;priest.mana=10;shaman.mana=100;
 shaman.alive=false;
 check(!primary(shaman,main)&&primary(druid,main),"dead healer cannot accept duty");shaman.alive=true;
 encountergroup::active=true;shaman.battle=2;
 check(duty(shaman).role!=1,"other combat group cannot accept duty");
 shaman.battle=1;
 check(primary(shaman,main)&&duty(priest).role==2,"same combat group accepts duty");
 encountergroup::active=false;
 priest.mana=100;encounter.active=true;encounter.tank=&main;
 check(primary(priest,main)&&primary(druid,main),"ground phase only has its existing main healing tank");
 check(duty(shaman).role==2,"ground raid healer uses generic triage");
 priest.mana=10;druid.mana=80;shaman.mana=90;
 check(primary(shaman,main)&&duty(priest).role==2,"highest-mana available healer accepts duty");
 shaman.mana=80;
 check(primary(shaman,main),"equal mana uses stable guid ordering");
 shaman.mana=10;
 check(primary(druid,main)&&duty(priest).role==2,"healthy primary on same tank can cover low-mana owner");
 priest.mana=100;shaman.mana=100;druid.mana=100;
 Unit pet;Snapshot snapshot;snapshot.bot=&shaman;snapshot.healing=encounter;HealCfg cfg;
 auto target=[](Unit& u,float hp,bool tank=false){HealTgt h;h.u=&u;h.hpPct=hp;h.tank=tank;return h;};
 for(float mainHp:{49.99f,50.0f,80.0f,90.0f}) {
  std::vector<HealTgt> patients={target(pet,0.1f),target(off,40),target(main,mainHp,true)};
  HealPrioritizeTanks(nullptr,Mem(57),snapshot,&cfg,patients);float hp=0;
  auto selected=HealLowestCurrent(patients,hp);
  check(selected&&selected->u==(mainHp<50?&main:&off),"tank rescue beats player rescue; player rescue beats tank regular");
 }
 snapshot.bot=&priest;
 std::vector<HealTgt> patients={target(off,1),target(main,100,true),target(pet,0.1f)};
 HealPrioritizeTanks(nullptr,Mem(42),snapshot,&cfg,patients);
 check(patients.size()==1&&patients[0].u==&main,"primary always watches its assigned tank");
 encounter.tank=nullptr;encounter.raidHealing=true;encounter.healthGoal=100;encounter.focus=&off;
 for(Player* healer:{&priest,&shaman,&druid})check(duty(*healer).role==2&&!duty(*healer).tank,"air strategy releases fixed tank assignments");
 encounter.fixedDuty=true;encounter.raidHealing=false;encounter.tank=&off;
 priest.mana=10;
 check(primary(priest,off),"explicit encounter assignment survives normal mana handoff");
 encounter.raidHealing=true;encounter.tank=nullptr;
 check(duty(druid).role==2&&!duty(druid).tank,"explicit encounter raid healer stays on raid");
 priest.mana=100;
 encounter={};
 check(primary(druid,off)&&duty(shaman).role==2,"ordinary allocation restored after encounter");
 Mem(57)->role=3;priest.mana=10;
 check(duty(shaman).role==3&&!duty(shaman).tank,"explicit dispel healer is not reassigned");
 Mem(57)->role=0;priest.mana=100;
 druid.cls=CLASS_PALADIN;
 check(primary(druid,main)&&primary(priest,off),"paladin primary preference survives guid order");
 druid.cls=CLASS_DRUID;main.sameMap=false;
 check(primary(priest,off)&&primary(druid,off),"tank in another map is excluded");main.sameMap=true;
 Mem(42)->role=2;
 check(duty(priest).role==2&&primary(shaman,main),"explicit raid duty retains allocation precedence");Mem(42)->role=0;
 s_healTargets[57]={107};
 check(duty(shaman).role==0&&!duty(shaman).tank,"explicit patient list remains authoritative");s_healTargets.clear();
 for(Player* p:{&priest,&shaman,&druid})Mem(p->guid)->role=1;
 check(primary(priest,main)&&primary(shaman,off)&&primary(druid,main),"all explicit primaries still get tank assignments");
 for(Player* p:{&priest,&shaman,&druid})Mem(p->guid)->role=0;
 check(!duty(main).tank,"non-healer allocation unchanged");
 // [2026-12-09 站长口径] 10 人团：至少 1 看t + 1 看团，第三名自动调整；看t 蓝量低正常交接。
 priest.mana=100;shaman.mana=100;druid.mana=100;
 for(Player* p:{&priest,&shaman,&druid})Mem(p->guid)->recover=20;
 main.hp=off.hp=100;
 group.raid=true;group.count=10;
 check(primary(priest,main),"10-man assigns exactly one tank healer (paladin-first then guid)");
 // [2026-12-09 站长口径] 看t 跟随正在承伤的坦克：低血坦克优先，而不是 owner 名单里满血的那个。
 off.hp=70;
 check(primary(priest,off),"10-man tank healer follows the tank actually taking damage");
 off.hp=100;
 // [2026-12-09 站长口径] 归属看**怪物目标**：被怪盯着但满血的坦克也优先。
 {
  Unit mob;
  off.attackers.insert(&mob);
  check(primary(priest,off),"10-man tank healer follows the mobs' current target");
  off.attackers.clear();
 }
 check(duty(shaman).role==2&&!duty(shaman).tank,"10-man assigns one raid healer");
 check(duty(druid).role==0&&!duty(druid).tank,"10-man third healer auto-adjusts instead of a second tank slot");
 priest.mana=10;
 check(primary(shaman,main)||primary(druid,main),"10-man tank duty hands off to a full-mana healer");
 priest.mana=100;
 druid.cls=CLASS_PALADIN;
 check(primary(druid,main),"10-man tank healer prefers paladin");
 druid.cls=CLASS_DRUID;
 Mem(42)->role=2;
 check(primary(shaman,main)&&duty(priest).role==2&&duty(druid).role==0,
    "explicit raid duty keeps exactly one 10-man tank healer and one auto healer");
 Mem(42)->role=0;group.raid=false;group.count=5;
 check(primary(priest,main)&&primary(druid,off),"5-man keeps the existing round-robin tank assignment");
 std::cout<<checks<<" healer duty and mana handoff checks passed\n";
}
'''
with tempfile.TemporaryDirectory() as tmp:
    p = Path(tmp)
    (p/'test.cpp').write_text(code, encoding='utf-8')
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                    '-I', str(module), str(p/'test.cpp'), '-o', str(p/'test')], check=True)
    subprocess.run([str(p/'test')], check=True)
