#!/usr/bin/env python3
"""Production Eagle clearance + native ballistic wheel; spell/map interfaces are doubles."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
from KaelthasPhoenixPolicyTest import block

parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--output-dir',type=Path)
parser.add_argument('--negative-control',action='store_true')
args=parser.parse_args()
module=Path(__file__).resolve().parents[1]
root=module.parents[2]
out=args.output_dir or Path(tempfile.mkdtemp(prefix='zuljin-eagle-room-'))
out.mkdir(parents=True,exist_ok=True)
source=(module/'playerbot/EncounterPositioning.h').read_text(encoding='utf-8-sig')
functions='\n'.join(block(source,'            inline '+signature+'(') for signature in
                    ('float ZuljinEagleKnockbackRoom','bool ZuljinEagleRoom'))
if args.negative_control:
    functions=functions.replace('room = std::max(room, std::hypot(landing.x, landing.y));','room = 7.0f;')
fixture=r'''
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include "Movement/BotKnockbackCollision.h"
using uint32=unsigned;using SpellEffectIndex=unsigned;
constexpr unsigned MAX_EFFECT_INDEX=3,SPELL_EFFECT_KNOCK_BACK=98;
struct SpellEntry {unsigned Effect[3]={2,98,0};int EffectMiscValue[3]={0,200,0};} spell;
struct Store {bool present=true;template<class T>T const* LookupEntry(unsigned){return present?&spell:nullptr;}} sSpellTemplate;
namespace zuljin {constexpr unsigned VortexDamage=43121;}
struct Point {float x,y,z;};struct Sweep {Point a,b,delta;float radius;};
struct Map {float wallX=30,wallY=30;bool floor=true;
 bool GetHitPosition(float,float,float z,float&,float&,float& endZ,float) {
  if(endZ<z&&floor){endZ=45;return true;}return false;
 }
 float SweepCapsule(Sweep const& s) {
  return std::abs(s.a.x+s.delta.x)+s.radius>wallX||std::abs(s.a.y+s.delta.y)+s.radius>wallY?0.5f:1.0f;
 }
} map;
struct Player {Map* GetMap(){return &map;}} member;
struct Creature {int CalculateSpellEffectValue(Player*,SpellEntry const*,unsigned i,void const*,bool maximum){
 if(i!=1||!maximum)std::abort();return 62;
}} boss;
namespace Movement {struct Body {float width,height;};Body GetMovementBodySize(Player&){return {0.6f,2};}}
namespace partypos {struct Slot {float x,y,z;};}
@FUNCTIONS@
unsigned checks=0;void Check(bool ok){++checks;if(!ok)std::abort();}
int main(){
 auto room=ZuljinEagleKnockbackRoom(&member,&boss);
 Check(room>13.8f&&room<13.9f);
 partypos::Slot seat{0,0,45};
 Check(ZuljinEagleRoom(&member,seat,room));
 map.wallX=10;Check(!ZuljinEagleRoom(&member,seat,room));
 map.wallX=30;map.wallY=10;Check(!ZuljinEagleRoom(&member,seat,room));
 map.wallY=14.2f;Check(ZuljinEagleRoom(&member,seat,room));
 Check(!ZuljinEagleRoom(&member,seat,0));
 Check(!ZuljinEagleRoom(&member,seat,std::numeric_limits<float>::infinity()));
 sSpellTemplate.present=false;Check(ZuljinEagleKnockbackRoom(&member,&boss)==0);
 std::printf("%u checks passed; production clearance and native ballistic wheel, map/spell doubles\n",checks);
}
'''.replace('@FUNCTIONS@',functions)
(out/'fixture.cpp').write_text(fixture)
subprocess.run(['g++','-std=c++17','-O1','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie',
               '-I'+str(root/'src/game'),str(out/'fixture.cpp'),'-o',str(out/'fixture')],check=True)
run=subprocess.run([str(out/'fixture')],text=True,capture_output=True)
(out/'result.json').write_text(json.dumps(dict(exit_code=run.returncode,output=run.stdout+run.stderr,
                                             scope=__doc__,negative_control=args.negative_control),indent=2))
print(run.stdout+run.stderr)
raise SystemExit(run.returncode)
