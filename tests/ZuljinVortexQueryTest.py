#!/usr/bin/env python3
"""Exercise the production arena query; spatial traversal/instance objects are doubles."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
from KaelthasPhoenixPolicyTest import block

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--output-dir', type=Path)
args = parser.parse_args()
out = args.output_dir or Path(tempfile.mkdtemp(prefix='zuljin-vortex-query-'))
out.mkdir(parents=True, exist_ok=True)
source = (Path(__file__).resolve().parents[1] / 'playerbot/ZuljinTactics.h').read_text()
query = block(source, '    inline std::vector<Creature*> Vortexes(')
assert 'GetObjectsStore' not in query
fixture = r'''
#include <cstdio>
#include <list>
#include <vector>
using uint32=unsigned;
constexpr uint32 Vortex=24136,VortexAura=43120,NPC_ZULJIN=23863;
constexpr bool DIST_CALC_NONE=false;
struct Creature {unsigned entry=Vortex;bool alive=true,world=true,aura=true;float x=0;
 unsigned GetEntry(){return entry;}bool IsAlive(){return alive;}bool IsInWorld(){return world;}
 bool HasAura(unsigned id){return aura&&id==VortexAura;}
 float GetDistance(Creature* other,bool,bool){return (x-other->x)*(x-other->x);}
};
struct Instance {virtual ~Instance()=default;};
struct ScriptedInstance:Instance {Creature* boss=nullptr;
 Creature* GetSingleCreatureFromStorage(unsigned id){return id==NPC_ZULJIN?boss:nullptr;}};
struct Map {Instance* instance=nullptr;std::vector<Creature*> loaded;unsigned visits=0;
 Instance* GetInstanceData(){return instance;}};
struct Player {bool world=true;unsigned mapId=568;Map* map=nullptr;
 bool IsInWorld(){return world;}unsigned GetMapId(){return mapId;}Map* GetMap(){return map;}};
using CreatureList=std::list<Creature*>;
namespace MaNGOS {template<class Check>struct CreatureListSearcher {
 CreatureList& out;Check check;CreatureListSearcher(CreatureList& o,Check c):out(o),check(c){}
};}
Map* arena=nullptr;
namespace Cell {template<class Search>void VisitAllObjects(Creature* center,Search& search,float radius,bool noCreate){
 if(!noCreate||radius!=60)std::abort();++arena->visits;
 for(auto* c:arena->loaded)if(c->GetDistance(center,true,false)<=radius*radius&&search.check(c))search.out.push_back(c);
}}
@QUERY@
unsigned checks=0;void Check(bool ok){++checks;if(!ok)std::abort();}
int main(){
 Map map;ScriptedInstance instance;Creature boss;instance.boss=&boss;map.instance=&instance;arena=&map;
 Player bot;bot.map=&map;
 Creature live,dead,missingAura,far,other,notWorld;
 dead.alive=false;missingAura.aura=false;far.x=61;other.entry=999;notWorld.world=false;
 map.loaded={&live,&dead,&missingAura,&far,&other,&notWorld};
 auto found=Vortexes(&bot);Check(found.size()==1&&found.front()==&live);Check(map.visits==1);
 live.x=61;far.x=10;found=Vortexes(&bot);Check(found.size()==1&&found.front()==&far);Check(map.visits==2);
 instance.boss=nullptr;Check(Vortexes(&bot).empty()&&map.visits==2);
 instance.boss=&boss;bot.mapId=530;Check(Vortexes(&bot).empty()&&map.visits==2);
 bot.mapId=568;bot.world=false;Check(Vortexes(&bot).empty()&&map.visits==2);
 Check(Vortexes(nullptr).empty());std::printf("%u checks passed\n",checks);
}
'''.replace('@QUERY@', query).replace('#include <cstdio>', '#include <cstdio>\n#include <cstdlib>')
cpp=out/'query.cpp';cpp.write_text(fixture)
subprocess.run(['g++','-std=c++17','-O1','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie',str(cpp),'-o',str(out/'query')],check=True)
run=subprocess.run([str(out/'query')],text=True,capture_output=True)
(out/'REGRESSION.json').write_text(json.dumps(dict(passed=run.returncode==0,output=run.stdout+run.stderr,scope=__doc__),indent=2))
print(run.stdout+run.stderr)
raise SystemExit(run.returncode)
