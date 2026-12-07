#!/usr/bin/env python3
"""Exercise production healer allocation and triage across Nightbane phases.

Native group membership and the encounter's current patient are controlled seams.
The allocator, tank priority and current-health selector are extracted unchanged.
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
struct Unit {virtual ~Unit()=default;};
struct Group;
struct PlayerbotAI;
struct Player:Unit {
 uint32 guid=0;int cls=0;bool healer=false,tank=false,alive=true;Group* group=nullptr;
 bool IsAlive(){return alive;}bool IsInWorld(){return true;}bool IsInMap(Player*){return true;}
 bool HasCharmer(){return false;}uint32 GetGUIDLow(){return guid;}uint32 GetObjectGuid(){return guid;}
 int getClass(){return cls;}Group* GetGroup(){return group;}
 PlayerbotAI* GetPlayerbotAI();
};
struct GroupReference {Player* player=nullptr;GroupReference* following=nullptr;
 Player* getSource(){return player;}GroupReference* next(){return following;}};
struct Group {GroupReference* first=nullptr;uint32 leader=24;
 GroupReference* GetFirstMember(){return first;}bool IsLeader(uint32 guid){return leader==guid;}};
struct Spec {enum {Unknown,Holy};};
struct BotMem {int role=0,spec=Spec::Unknown;};
std::map<uint32,BotMem> memories;
BotMem* Mem(uint32 guid){return &memories[guid];}
double TP(BotMem* mem,char const* key,double fallback){return !std::strcmp(key,"heal_role")?mem->role:fallback;}
struct PlayerbotAI {bool IsRealPlayer(){return false;}static bool IsHeal(Player* p){return p->healer;}static bool IsTank(Player* p){return p->tank;}};
PlayerbotAI* Player::GetPlayerbotAI(){static PlayerbotAI ai;return &ai;}
std::mutex s_disabledMutex;
std::map<uint32,std::set<uint32>> s_healTargets;
namespace gruul {Player* patient=nullptr;Player* FullHealthPatient(Player*){return patient;}}
namespace nightbane {
 Player* ground=nullptr;Player* full=nullptr;
 Player* GroundHealingTank(Player*){return ground;}Player* FullHealthPatient(Player*){return full;}
}
namespace encountergroup {
 bool active=false;Player* patient=nullptr;
 bool Active(Player*){return active;}Player* FullHealthPatient(Player*){return patient;}
}
struct Snapshot {Player* bot=nullptr;};
struct HealCfg {};
bool HealWithoutHealthThreshold(PlayerbotAI*,Player*){return false;}
'''
for name, is_struct in [('HealTgt', True), ('HealDuty', True), ('HealDutyFor', False),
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
 check(HealDutyFor(&shaman,Mem(57)).role==2,"ordinary raid allocation retained");
 check(HealDutyFor(&druid,Mem(73)).tank==&off,"ordinary off-tank allocation retained");
 nightbane::ground=&main;
 Unit pet;
 for(Player* healer:{&priest,&shaman,&druid}){
  auto duty=HealDutyFor(healer,Mem(healer->guid));
  check(duty.role==0,"ground automatic healer remains automatic");
  check(duty.tank==&main,"ground healer shares encounter main tank");
  Snapshot snapshot;snapshot.bot=healer;HealCfg cfg;
  HealTgt mt;mt.u=&main;mt.tank=true;mt.hpPct=43;
  HealTgt ot;ot.u=&off;ot.hpPct=72;
  HealTgt animal;animal.u=&pet;animal.hpPct=0.4f;
  std::vector<HealTgt> patients={animal,ot,mt};
  HealPrioritizeTanks(nullptr,Mem(healer->guid),snapshot,&cfg,patients);
  check(patients[2].priorityTank,"main tank priority survives allocator");
  check(!patients[1].priorityTank,"ground off-tank retains ordinary priority");
  float hp=0;auto selected=HealLowestCurrent(patients,hp);
  check(selected&&selected->u==&main&&hp==43,"pet does not displace injured ground main tank");
  patients[2].hpPct=30;patients[2].rescuePriority=true;
  patients[1].hpPct=41.9f;patients[1].rescuePriority=true;
  selected=HealLowestCurrent(patients,hp);
  check(selected&&selected->u==&main,"main tank wins simultaneous rescue against off-tank");
  patients[2].hpPct=100;patients[2].rescuePriority=false;
  patients[1].hpPct=72;patients[1].rescuePriority=false;
  patients[2].priorityTank=false;
  selected=HealLowestCurrent(patients,hp);
  check(selected&&selected->u==&pet,"pets remain healable when main tank is healthy");
 }
 Mem(57)->role=2;
 auto explicitRaid=HealDutyFor(&shaman,Mem(57));
 check(explicitRaid.role==2&&!explicitRaid.tank,"explicit raid role retained");
 Mem(57)->role=3;
 check(HealDutyFor(&shaman,Mem(57)).role==3,"explicit dispel role retained");
 Mem(57)->role=1;
 auto explicitTank=HealDutyFor(&shaman,Mem(57));
 check(explicitTank.role==1&&explicitTank.tank==&main,"explicit tank role follows ground main");
 Mem(57)->role=0;s_healTargets[57]={24};
 auto assigned=HealDutyFor(&shaman,Mem(57));
 check(assigned.role==0&&!assigned.tank,"explicit patient assignment bypass retained");
 s_healTargets.clear();
 check(!HealDutyFor(&main,Mem(24)).tank,"non-healer allocation unchanged");
 nightbane::ground=nullptr;nightbane::full=&off;
 for(Player* healer:{&priest,&shaman,&druid}){
  auto air=HealDutyFor(healer,Mem(healer->guid));
  check(air.role==1&&air.tank==&off,"air full-health patient unchanged");
 }
 nightbane::full=nullptr;
 check(HealDutyFor(&shaman,Mem(57)).role==2,"ordinary raid allocation restored after encounter");
 check(HealDutyFor(&druid,Mem(73)).tank==&off,"ordinary off-tank allocation restored after encounter");
 encountergroup::active=true;
 check(!HealDutyFor(&druid,Mem(73)).tank,"group triage still precedes raid allocator");
 std::cout<<checks<<" Nightbane healing duty checks passed\n";
}
'''
with tempfile.TemporaryDirectory() as tmp:
    p = Path(tmp)
    (p/'test.cpp').write_text(code, encoding='utf-8')
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                    str(p/'test.cpp'), '-o', str(p/'test')], check=True)
    subprocess.run([str(p/'test')], check=True)
