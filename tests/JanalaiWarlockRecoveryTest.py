#!/usr/bin/env python3
"""Exercise production Janalai refill execution; phase-world selection is covered
by JanalaiAoeProtectionTest. Cast admission and snapshot creation are explicit seams.
"""
import argparse,hashlib,json,subprocess,sys
from pathlib import Path
sys.dont_write_bytecode=True
from IllhoofAoeTest import extract
PRE=r'''#include <cstdint>
#include <iostream>
#include <string>
using uint32=uint32_t;
constexpr int POWER_MANA=0;
struct Player{float hp=100;uint32 mana=1000,maxMana=10000;bool casting=false;
 bool IsNonMeleeSpellCasted(bool,bool,bool){return casting;}
 float GetHealthPercent(){return hp;}uint32 GetMaxPower(int){return maxMana;}uint32 GetPower(int){return mana;}};
struct PlayerbotAI{bool ready=true;int attempts=0,casts=0;};
struct BotMem{bool holdThisTick=false;float wlManaGap=0;};
struct Snapshot{Player*bot=nullptr;};
namespace janalai {enum class WarlockPhase{None,Boss,Hatcher,Hatchlings};WarlockPhase phase=WarlockPhase::None;WarlockPhase WarlockWork(Player*){return phase;}}
void BuildSnapshot(PlayerbotAI*,BotMem*,Snapshot&s){static Player unused;s.bot=&unused;}
double TP(BotMem*,char const*,double fallback){return fallback;}
bool TryCastSelf(PlayerbotAI*ai,BotMem*,Snapshot&,char const*name){if(std::string(name)!="life tap")std::abort();++ai->attempts;if(!ai->ready)return false;++ai->casts;return true;}
'''
POST=r'''
int checks=0;void check(bool v){++checks;if(!v){std::cerr<<"failed check "<<checks<<"\n";std::exit(1);}}
int main(){
 for(auto phase:{janalai::WarlockPhase::None,janalai::WarlockPhase::Boss,janalai::WarlockPhase::Hatchlings}){
  PlayerbotAI a;BotMem m;Player b;janalai::phase=phase;check(!TickJanalaiWarlockRecovery(&a,&m,&b));check(!m.holdThisTick);check(a.attempts==0);}
 janalai::phase=janalai::WarlockPhase::Hatcher;
 {PlayerbotAI a;BotMem m;Player b;check(TickJanalaiWarlockRecovery(&a,&m,&b));check(m.holdThisTick);check(a.casts==1);check(m.wlManaGap==9000);}
 {PlayerbotAI a;BotMem m;Player b;b.casting=true;check(TickJanalaiWarlockRecovery(&a,&m,&b));check(a.attempts==0);check(b.casting);}
 for(float hp:{0.0f,54.9f,55.0f}){PlayerbotAI a;BotMem m;Player b;b.hp=hp;check(TickJanalaiWarlockRecovery(&a,&m,&b));check(a.attempts==0);}
 {PlayerbotAI a;BotMem m;Player b;b.hp=55.1f;check(TickJanalaiWarlockRecovery(&a,&m,&b));check(a.casts==1);}
 for(uint32 gap:{0u,1999u,2000u}){PlayerbotAI a;BotMem m;Player b;b.mana=b.maxMana-gap;check(TickJanalaiWarlockRecovery(&a,&m,&b));check(a.attempts==0);}
 {PlayerbotAI a;BotMem m;Player b;b.mana=b.maxMana-2001;check(TickJanalaiWarlockRecovery(&a,&m,&b));check(a.casts==1);}
 {PlayerbotAI a;BotMem m;Player b;a.ready=false;check(TickJanalaiWarlockRecovery(&a,&m,&b));check(a.attempts==1);check(a.casts==0);check(m.holdThisTick);}
 std::cout<<"checks="<<checks<<" failures=0 scope=production refill helper; explicit native cast interface\n";
}
'''
def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--output-dir',type=Path,required=True);a=p.parse_args();a.output_dir.mkdir(parents=True,exist_ok=True)
 path=Path(__file__).resolve().parents[1]/'playerbot/strategy/DpsFsm.cpp';source=path.read_text()
 body=extract(source,'    static bool TickJanalaiWarlockRecovery(')
 cpp=a.output_dir/'actual.cpp';cpp.write_text(PRE+body+POST);binary=a.output_dir/'JanalaiWarlockRecoveryTest'
 built=subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-O0','-g1','-fsanitize=address,undefined','-fno-pie','-no-pie',str(cpp),'-o',str(binary)],capture_output=True,text=True,timeout=90)
 (a.output_dir/'compile.log').write_text(built.stdout+built.stderr)
 if built.returncode:print(built.stderr);return built.returncode
 ran=subprocess.run([str(binary)],capture_output=True,text=True,timeout=20)
 core=extract(source,'    ai::dpsfsm::TickResult TickWarlockFsmCore(')
 dispatch=source.index('&& TickJanalaiWarlockRecovery(ai, m, bot)')
 checks={'quiet_window_before_state_eval':core.index('janalai::WarlockPhase::Boss')<core.index('ThreatLevel const threat'),
 'quiet_window_uses_single_target_table':'return dotSpec ? TickWarlockDotsMaintain(ai, m, s) : TickWarlockMaintain(ai, m, s);' in core,
 'recovery_after_position_decision':source.rfind('auto const mechanic = MechanicPosition(',0,dispatch)>0,
 'recovery_before_mechanic_casts':dispatch<source.index('TryBossMechanicDecision(ai, m)',dispatch),
 'recovery_before_damage_layers':dispatch<source.index('TryDamageLayers(ai, m, forcedFocus)',dispatch)}
 receipt={'returncode':ran.returncode,'runtime':ran.stdout.strip(),'static_checks':checks,'source_sha256':hashlib.sha256(source.encode()).hexdigest(),'unchanged':source==path.read_text()}
 (a.output_dir/'results.json').write_text(json.dumps(receipt,indent=2));(a.output_dir/'results.txt').write_text(ran.stdout+ran.stderr);print(json.dumps(receipt))
 return 0 if ran.returncode==0 and all(checks.values()) else 1
if __name__=='__main__':raise SystemExit(main())
