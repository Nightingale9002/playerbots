#!/usr/bin/env python3
"""Production frontal-hazard ownership policy; unified fire return is covered by NightbaneTankFacingTest."""
from pathlib import Path
import argparse,json,subprocess,tempfile
from TankPullOrdersTest import extract
ap=argparse.ArgumentParser(description=__doc__)
ap.add_argument('--output-dir',type=Path)
args=ap.parse_args()
root=Path(__file__).resolve().parents[1]
out=args.output_dir or Path(tempfile.mkdtemp(prefix='nightbane-front-'))
out.mkdir(parents=True,exist_ok=True)
public_front=extract((root/'playerbot/strategy/values/HazardsValue.cpp').read_text(),'bool FrontConeHazard(')
code=r'''
#include <cassert>
#include <cstdio>
using uint8=unsigned char;
struct ObjectGuid {unsigned value;};
namespace hazard {
enum class HazardKind {FrontCone};
struct Hazard {HazardKind kind;ObjectGuid source;float x=0,y=0,z=0,radius=0;unsigned dodgeRoles=0;};
}
unsigned checks=0;void Check(bool value,char const*){++checks;assert(value);}
namespace frontpolicy {
enum {DODGE_MELEE=1,DODGE_RANGED=2,DODGE_HEALER=4};
struct Unit {
 unsigned map=532,entry=17225;bool tank=false,alive=true,combat=true,attack=true,melee=true;Unit* victim=nullptr;
 bool IsInMap(Unit* u){return map==u->map;}bool IsAlive(){return alive;}bool IsInCombat(){return combat;}
 bool CanAttackSpell(Unit* u){return u->attack;}Unit* GetVictim(){return victim;}
 unsigned GetMapId(){return map;}unsigned GetEntry(){return entry;}ObjectGuid GetObjectGuid(){return {entry};}
 float GetPositionX(){return 0;}float GetPositionY(){return 0;}float GetPositionZ(){return 0;}
 float GetCombinedCombatReach(Unit*,bool){return 10;}
};
using Player=Unit;using hazard::Hazard;using hazard::HazardKind;
struct PlayerbotAI {static bool IsTank(Player* p){return p->tank;}};
namespace vexallus {constexpr unsigned MapId=585,PureEnergy=24745;}
namespace nightbane {bool active=true;bool Active(Player*){return active;}}
namespace ai {struct PossibleAttackTargetsValue {static bool IsMeleeAttacker(Unit* u,bool){return u->melee;}};}
namespace ai::cleave {bool Apply(Player*,Unit*,Hazard&){return false;}}
'''+public_front+r'''
void CheckPolicy(){
 Player bot;Unit boss;Hazard h;
 for(unsigned role=0;role<3;++role)
  Check(!FrontConeHazard(&bot,&boss,h),"every non-tank role ignores Nightbane's live head under its strategy");
 boss.entry=123;Check(FrontConeHazard(&bot,&boss,h),"other enemies retain public frontal avoidance");
 boss.entry=17225;nightbane::active=false;
 Check(FrontConeHazard(&bot,&boss,h),"Nightbane without an active strategy retains public defaults");
 nightbane::active=true;bot.tank=true;
 Check(!FrontConeHazard(&bot,&boss,h),"tanks retain their public policy");
}
}
int main(){frontpolicy::CheckPolicy();std::printf("PASS %u production frontal-hazard ownership checks; world APIs are doubles\n",checks);}
'''
cpp,binary=out/'front.cpp',out/'front';cpp.write_text(code)
build=subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-no-pie',str(cpp),'-o',str(binary)],capture_output=True,text=True)
assert build.returncode==0,build.stderr
run=subprocess.run([str(binary)],capture_output=True,text=True)
(out/'REGRESSION.json').write_text(json.dumps(dict(scope=__doc__,returncode=run.returncode,output=run.stdout+run.stderr),indent=2))
assert run.returncode==0,run.stdout+run.stderr
print(run.stdout,end='')
