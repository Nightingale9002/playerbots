#!/usr/bin/env python3
"""Production bounded summon query and strict release; grid/world APIs are doubles."""
from pathlib import Path
import argparse, json, subprocess, tempfile
from TankPullOrdersTest import extract

ap = argparse.ArgumentParser(description=__doc__)
ap.add_argument('--output-dir', type=Path)
args = ap.parse_args()
source = (Path(__file__).resolve().parents[1]/'playerbot/encounters/nightbane/nightbane.cpp').read_text()
out = args.output_dir or Path(tempfile.mkdtemp(prefix='nightbane-collection-'))
out.mkdir(parents=True, exist_ok=True)
code = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <list>
#include <map>
#include <mutex>
#include <utility>
using uint32=unsigned;using uint64=unsigned long long;
constexpr unsigned Skeleton=17261,CURRENT_CHANNELED_SPELL=1;
struct ObjectGuid{unsigned value=0;bool operator==(ObjectGuid b)const{return value==b.value;}bool operator!=(ObjectGuid b)const{return value!=b.value;}};
struct Group{unsigned GetId(){return 1;}};
struct Native{unsigned wave=1;unsigned GetScriptData(){return wave<<8;}};
struct Map{} map;
struct Unit{unsigned guid=0,entry=17261,spawner=99,instance=12;float x=0,y=0,z=91;
 bool alive=true,combat=true,visible=true,attackable=true;Unit* victim=nullptr;Native native;
 bool IsAlive(){return alive;}bool IsInCombat(){return combat;}unsigned GetEntry(){return entry;}
 ObjectGuid GetObjectGuid(){return {guid};}ObjectGuid GetSpawnerGuid(){return {spawner};}
 float GetPositionX(){return x;}float GetPositionY(){return y;}float GetPositionZ(){return z;}
 unsigned GetGUIDLow(){return guid;}unsigned GetInstanceId(){return instance;}Map* GetMap(){return &map;}
 Group* GetGroup(){static Group g;return &g;}Native* AI(){return &native;}Unit* GetVictim(){return victim;}
 bool IsWithinDistInMap(Unit* p,float r){return instance==p->instance&&std::hypot(x-p->x,y-p->y)<=r;}
 bool IsWithinLOSInMap(Unit* p){return p->visible;}bool CanAttackSpell(Unit* p){return p->attackable;}
 bool CanReachWithMeleeAttack(Unit* p){return IsWithinDistInMap(p,11);}
 Unit* GetChannelObject(){return nullptr;}void* GetCurrentSpell(unsigned){return nullptr;}bool HasAura(unsigned){return false;}
};
using Player=Unit;using Creature=Unit;using CreatureList=std::list<Creature*>;
CreatureList loaded;unsigned visits=0,releaseLogs=0,memberLogs=0;
namespace MaNGOS{template<class C>struct CreatureListSearcher{CreatureList& out;C& check;
 CreatureListSearcher(CreatureList& out,C& check):out(out),check(check){}void Visit(Creature* p){if(check(p))out.push_back(p);}};}
namespace Cell{template<class S>void VisitAllObjects(float,float,Map*,S& s,float radius,bool noCreate){
 assert(radius==120&&noCreate);++visits;for(auto p:loaded)s.Visit(p);}}
struct Log{template<class... A>void outError(char const* fmt,A...){
 if(std::strstr(fmt,"COLLECT-RELEASE"))++releaseLogs;if(std::strstr(fmt,"COLLECT-MEMBER"))++memberLogs;}}sLog;
namespace WorldTimer{uint32 getMSTime(){return 1000;}}
enum class Phase{Intro,Ground,Air,Takeoff,Landing};
struct Fight{Unit* boss;Unit* main;Unit* adds;Phase phase=Phase::Air;uint64 generation=1;};
'''
for marker in ('bool NativeSkeleton(', 'CreatureList LivingSkeletons(', 'bool BonesFinished(', 'bool SkeletonsCollected('):
    code += '\n'+extract(source, marker)
code += r'''
int main(){setenv("BOT_KARA_AUDIT","1",1);Unit boss,tank,collector,healer,a,b,c,d,e,other,dead,remote,foreign;
 boss.guid=99;collector.guid=107;healer.guid=73;Fight f{&boss,&tank,&collector};
 unsigned checks=0;auto check=[&](bool b){++checks;assert(b);};
 unsigned guid=200;for(auto p:{&a,&b,&c,&d,&e}){p->guid=guid++;p->victim=&collector;}
 // Regression: four in melee; the fifth is alive behind LOS and not collected.
 e.x=15;e.visible=false;e.attackable=false;e.victim=&healer;
 other.guid=300;other.spawner=98;dead.guid=301;dead.alive=false;
 remote.guid=302;remote.x=121;foreign.guid=303;foreign.instance=13;
 loaded={&a,&b,&c,&d,&e,&other,&dead,&remote,&foreign};
 check(LivingSkeletons(f).size()==5);check(visits==1);
 check(!SkeletonsCollected(&healer,f));check(releaseLogs==0);
 e.x=0;check(!SkeletonsCollected(&healer,f)); // Being nearby is insufficient.
 e.victim=&collector;check(SkeletonsCollected(&healer,f));check(releaseLogs==1&&memberLogs==5);
 e.victim=&healer;++f.generation;check(SkeletonsCollected(&healer,f));check(releaseLogs==1);
 ++boss.native.wave;check(!SkeletonsCollected(&healer,f));
 e.alive=false;check(LivingSkeletons(f).size()==4);check(SkeletonsCollected(&healer,f));
 check(releaseLogs==2&&memberLogs==9);
 boss.combat=false;check(LivingSkeletons(f).empty());
 std::printf("PASS %u bounded whole-wave/hidden-summon collection checks; world APIs are doubles\n",checks);
}
'''
old = '&& anchor->IsWithinDistInMap(creature,120.0f);'
assert code.count(old) == 1
results = {}
for name, body in {
    'production': code,
    'negative_attack_target_filter': code.replace(old, old[:-1]+' && anchor->IsWithinLOSInMap(creature) && anchor->CanAttackSpell(creature);'),
}.items():
    cpp, binary = out/(name+'.cpp'), out/name
    cpp.write_text(body)
    build = subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined', '-no-pie', str(cpp), '-o', str(binary)], capture_output=True, text=True)
    assert build.returncode == 0, build.stderr
    run = subprocess.run([str(binary)], capture_output=True, text=True)
    results[name] = dict(returncode=run.returncode, output=run.stdout+run.stderr)
    assert (run.returncode == 0) == (name == 'production'), results[name]
(out/'REGRESSION.json').write_text(json.dumps(dict(scope=__doc__, results=results), indent=2))
print(results['production']['output'], end='')
