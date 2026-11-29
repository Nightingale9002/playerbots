#!/usr/bin/env python3
"""Execute the production three-healer assignment with explicit group/profile fixtures.
No server, navigation, spell execution or live healing is simulated.
"""
import argparse, hashlib, json, subprocess, sys
from pathlib import Path
sys.dont_write_bytecode = True
from IllhoofAoeTest import extract

HEADER = r'''#include <algorithm>
#include <cstdint>
#include <iostream>
#include <map>
#include <mutex>
#include <vector>
using uint32=uint32_t;
enum {CLASS_PALADIN=2, CLASS_PRIEST=5, CLASS_SHAMAN=7, CLASS_DRUID=11};
enum class Spec {Holy,Discipline,Restoration};
struct Player; struct Group;
struct BotMem {int role=0; Spec spec=Spec::Holy;};
struct PlayerbotAI {
    bool real=false; bool IsRealPlayer(){return real;}
    static bool IsHeal(Player*); static bool IsTank(Player*);
};
struct Player {
    uint32 id=0; int cls=CLASS_PRIEST; bool alive=true,world=true,sameMap=true,charmed=false,heal=false,tank=false;
    PlayerbotAI ai; Group* group=nullptr;
    uint32 GetGUIDLow(){return id;} uint32 GetObjectGuid(){return id;}
    int getClass(){return cls;} bool IsAlive(){return alive;} bool IsInWorld(){return world;}
    bool IsInMap(Player*){return sameMap;} bool HasCharmer(){return charmed;}
    Group* GetGroup(){return group;} PlayerbotAI* GetPlayerbotAI(){return &ai;}
};
struct GroupReference {Player* p=nullptr;GroupReference* n=nullptr;Player* getSource(){return p;}GroupReference* next(){return n;}};
struct Group {
    uint32 leader=185; std::vector<GroupReference> refs;
    void set(std::vector<Player*> ps){refs.clear();for(auto p:ps){refs.push_back({p,nullptr});if(p)p->group=this;}
        for(size_t i=1;i<refs.size();++i)refs[i-1].n=&refs[i];}
    GroupReference* GetFirstMember(){return refs.empty()?nullptr:&refs[0];}
    bool IsLeader(uint32 id){return leader==id;}
};
bool PlayerbotAI::IsHeal(Player*p){return p->heal;} bool PlayerbotAI::IsTank(Player*p){return p->tank;}
std::map<uint32,BotMem> memories; std::map<uint32,int> s_healTargets; std::mutex s_disabledMutex;
BotMem* Mem(uint32 id){return &memories[id];}
double TP(BotMem*m,char const*,double){return m->role;}
'''
TESTS = r'''
int checks=0;
void check(bool v){++checks;if(!v){std::cerr<<"failed check "<<checks<<"\n";std::exit(1);}}
struct Fixture {
    Group group; Player bear,pal,disc,druid,ot; Player dps[5];
    Fixture(){memories.clear();s_healTargets.clear();bear.id=185;bear.tank=true;
        pal.id=1078;pal.cls=CLASS_PALADIN;pal.heal=true;
        disc.id=1036;disc.heal=true;Mem(disc.id)->spec=Spec::Discipline;
        druid.id=844;druid.cls=CLASS_DRUID;druid.heal=true;Mem(druid.id)->spec=Spec::Restoration;
        ot.id=2138;ot.cls=CLASS_PALADIN;ot.tank=true;
        for(size_t i=0;i<5;++i)dps[i].id=3000+i;
        group.set({&bear,&druid,&disc,&pal,&ot,&dps[0],&dps[1],&dps[2],&dps[3],&dps[4]});}
    HealDuty duty(Player&p){return HealDutyFor(&p,Mem(p.id));}
};
int main(){
    {Fixture f;check(f.group.refs.size()==10);check(f.duty(f.druid).role==2);check(!f.duty(f.druid).tank);
      check(f.duty(f.pal).role==0);check(f.duty(f.pal).tank==&f.bear);check(f.duty(f.disc).tank==&f.ot);
      f.group.set({&f.ot,&f.pal,&f.disc,&f.druid,&f.bear});
      check(f.duty(f.druid).role==2);check(f.duty(f.pal).tank==&f.bear);check(f.duty(f.disc).tank==&f.ot);}
    {Fixture f;f.druid.cls=CLASS_SHAMAN;check(f.duty(f.druid).role==2);}
    {Fixture f;f.druid.cls=CLASS_PRIEST;Mem(f.druid.id)->spec=Spec::Holy;check(f.duty(f.druid).role==2);}
    {Fixture f;Mem(f.pal.id)->role=2;check(f.duty(f.pal).role==2);check(!f.duty(f.pal).tank);
      check(f.duty(f.druid).role==0);check(f.duty(f.druid).tank==&f.bear);check(f.duty(f.disc).tank==&f.ot);}
    {Fixture f;for(auto p:{&f.pal,&f.disc,&f.druid})Mem(p->id)->role=1;
      for(auto p:{&f.pal,&f.disc,&f.druid}){check(f.duty(*p).role==1);check(!f.duty(*p).tank);}}
    {Fixture f;f.group.set({&f.bear,&f.pal,&f.druid,&f.ot});check(f.duty(f.druid).role==0);check(!f.duty(f.pal).tank);}
    {Fixture f;f.disc.alive=false;check(f.duty(f.druid).role==0);check(!f.duty(f.pal).tank);}
    {Fixture f;f.disc.ai.real=true;check(f.duty(f.druid).role==0);}
    {Fixture f;Mem(f.disc.id)->role=3;check(f.duty(f.disc).role==3);check(f.duty(f.druid).role==0);}
    {Fixture f;f.ot.alive=false;check(f.duty(f.pal).tank==&f.bear);check(f.duty(f.disc).tank==&f.bear);}
    {Fixture f;f.bear.sameMap=false;check(f.duty(f.pal).tank==&f.ot);check(f.duty(f.disc).tank==&f.ot);}
    {Fixture f;f.bear.tank=f.ot.tank=false;check(f.duty(f.druid).role==2);check(!f.duty(f.pal).tank);}
    {Fixture f;f.druid.group=nullptr;check(f.duty(f.druid).role==0);}
    {Fixture f;s_healTargets[f.druid.id]=1;check(f.duty(f.druid).role==0);check(!f.duty(f.druid).tank);}
    {Fixture f;s_healTargets[f.druid.id]=1;check(f.duty(f.pal).role==0);check(!f.duty(f.pal).tank);}
    {Fixture f;check(f.duty(f.bear).role==0);check(!f.duty(f.bear).tank);}
    std::cout<<"checks="<<checks<<" failures=0 scope=production healer duty; explicit group/profile interfaces\n";
}
'''

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir',type=Path,required=True)
    args=parser.parse_args();out=args.output_dir;out.mkdir(parents=True,exist_ok=True)
    path=Path(__file__).resolve().parents[1]/'playerbot/strategy/DpsFsm.cpp'
    source=path.read_text();body=extract(source,'    struct HealDuty')+';\n'+extract(source,'    static HealDuty HealDutyFor(')
    cpp=out/'actual.cpp';cpp.write_text(HEADER+body+TESTS)
    binary=out/'HealerDutyTest'
    built=subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-O0','-g1','-fsanitize=address,undefined','-fno-pie','-no-pie',str(cpp),'-o',str(binary)],capture_output=True,text=True,timeout=120)
    (out/'compile.log').write_text(built.stdout+built.stderr)
    if built.returncode:print(built.stderr);return built.returncode
    ran=subprocess.run([str(binary)],capture_output=True,text=True,timeout=20)
    (out/'results.txt').write_text(ran.stdout+ran.stderr)
    receipt={'returncode':ran.returncode,'source_sha256':hashlib.sha256(source.encode()).hexdigest(),'result':ran.stdout.strip(),'unchanged':source==path.read_text()}
    (out/'results.json').write_text(json.dumps(receipt,indent=2));print(json.dumps(receipt))
    if ran.stderr:print(ran.stderr)
    return ran.returncode
if __name__=='__main__':raise SystemExit(main())
