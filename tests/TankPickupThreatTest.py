#!/usr/bin/env python3
"""Production bear pickup, native focus adapter and Nightbane phase policy; spell/world APIs doubled."""
from pathlib import Path
import argparse,json,subprocess,tempfile
from TankPullOrdersTest import extract

ap=argparse.ArgumentParser(description=__doc__)
ap.add_argument('--output-dir',type=Path)
args=ap.parse_args()
root=Path(__file__).resolve().parents[1]
out=args.output_dir or Path(tempfile.mkdtemp(prefix='tank-pickup-threat-'))
out.mkdir(parents=True,exist_ok=True)
fsm=(root/'playerbot/strategy/DpsFsm.cpp').read_text()
nightbane=(root/'playerbot/encounters/nightbane/nightbane.cpp').read_text()
# Both common combat pickup and lost-aggro rescue must use this same helper.
pickup=fsm[fsm.index('case State::Pickup:',fsm.index('static bool TankFocusTarget(')):]
pickup=pickup[:pickup.index('case State::Maintain:')]
assert 'acted = BearPickupMelee(ai, m, s, pick)' in pickup
assert 'kind == TankKind::Bear && BearPickupMelee(ai,m,s,lost)' in pickup
assert pickup.index('!combatcontrol::IsImmuneToTaunt(pick)') < pickup.index('BearPickupMelee(ai, m, s, pick)')
assert 'else if (pick->IsInCombat())' in pickup
code=r'''
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <map>
#include <set>
#include <string>
#include <vector>
using uint32=unsigned;using int32=int;using ObjectGuid=unsigned;
enum {SPELL_AURA_PERIODIC_HEAL,POWER_RAGE,FORM_DEFENSIVESTANCE,UNIT_STAT_MELEE_ATTACKING};
struct Map {} map;
struct Unit {
 Unit* victim=nullptr;unsigned guid=1;bool alive=true,inWorld=true,combat=true;Map* mapPtr=&map;
 bool IsAlive(){return alive;}bool IsInWorld(){return inWorld;}bool IsInCombat(){return combat;}
 Map* GetMap(){return mapPtr;}Unit* GetVictim(){return victim;}
 float GetHealthPercent(){return 100;}unsigned GetObjectGuid(){return guid;}
 void _removeAttacker(Unit*){}
};
using Creature=Unit;
struct Holder {bool passive=false;bool IsPassive(){return passive;}};
struct Aura {unsigned id;bool positive=true;Holder holder;
 bool IsPositive(){return positive;}Holder* GetHolder(){return &holder;}unsigned GetId(){return id;}};
struct Player:Unit {
 bool tank=true,bear=true,melee=false,reachable=true,casting=false,mounted=false;
 unsigned stops=0,attacks=0,form=FORM_DEFENSIVESTANCE,selection=0;
 std::vector<Aura*> auras;std::vector<unsigned> cancelled;
 bool CanReachWithMeleeAttack(Unit*){return reachable;}
 bool IsNonMeleeSpellCasted(bool,bool,bool){return casting;}
 bool hasUnitState(unsigned){return melee;}bool IsMounted(){return mounted;}
 float GetDistance(Unit*){return 1;}unsigned GetShapeshiftForm(){return form;}
 unsigned GetPower(unsigned){return 300;}void SetSelectionGuid(unsigned value){selection=value;}
 bool Attack(Unit* target,bool swings){victim=target;melee=swings;++attacks;return true;}
 void MeleeAttackStop(Unit*){melee=false;}void AttackStop(){victim=nullptr;melee=false;++stops;}
 std::vector<Aura*> const& GetAurasByType(unsigned){return auras;}
 void RemoveAurasDueToSpellByCancel(unsigned spell){cancelled.push_back(spell);
  auras.erase(std::remove_if(auras.begin(),auras.end(),[&](Aura* a){return a->id==spell;}),auras.end());}
};
struct Context {std::map<std::string,unsigned> values;};
struct PlayerbotAI {bool issued=false;Context context;
 bool SkillIssuedThisTick(){return issued;}Context* GetAiObjectContext(){return &context;}
 static bool IsTank(Player* bot){return bot->tank;}};
template<class T>void AiSetValue(Context* c,char const* key,T value){c->values[key]=value;}
namespace WorldTimer {unsigned getMSTime(){return 10000;}}
unsigned published=0;void PublishGroupFocus(Map*,Unit* unit,unsigned){published=unit->guid;}
namespace tanksplit {bool PullOwner(Player*,Unit*){return false;}struct Decision{bool take=true;};Decision Decide(Player*,Unit*){return {};}}
namespace encountergroup {bool allowed=true;bool AllowsTarget(Player*,Unit*){return allowed;}}
namespace ai::kargath {bool AllowsTarget(Player*,Unit*){return true;}bool DeferRearPickup(Player*,Unit*){return false;}}
enum class Spec {Unknown,Known};enum class TankKind {Bear,WarriorProt,PaladinProt};
struct BotMem {bool holdThisTick=false,scanCacheValid=true;char const* holdIntent="";
 Spec spec=Spec::Known;unsigned scanCacheTarget=0,tankPickups=0;TankKind kind=TankKind::Bear;};
struct Snapshot {Player* bot=nullptr;Unit* target=nullptr;float targetHp=0,selfHp=0,dist=0;int rage=0;};
Spec DetectSpec(PlayerbotAI*){return Spec::Known;}TankKind TankKindOf(PlayerbotAI*,BotMem* m){return m->kind;}
bool TankIsBearForm(Player* bot){return bot->bear;}
std::vector<std::string> casts;Unit* spellTarget=nullptr;bool castReady=true;
bool CastFirst(PlayerbotAI*,BotMem*,Snapshot& s,std::initializer_list<char const*> names,Unit* target=nullptr){
 casts.emplace_back(*names.begin());spellTarget=target?target:s.target;return castReady;}
bool TryCastSelf(PlayerbotAI*,BotMem*,Snapshot&,char const* name){casts.emplace_back(name);return true;}
enum class Phase {Intro,Ground,Takeoff,Air,Landing};
struct Fight {Creature* boss=nullptr;Player* main=nullptr;Player* adds=nullptr;Phase phase=Phase::Ground;} fight;
Fight Find(Player*){return fight;}
namespace nightbane {
'''+extract(nightbane,'Creature* TankPickupBoss(')+r'''
}
'''+extract(fsm,'static bool TankFocusTarget(')+'\n'+extract(fsm,'static bool BearPickupMelee(')+'\n'+extract(fsm,'static bool TickNightbaneTankPickup(')+r'''
int main(){
 Player bot,other,healer;Creature boss;PlayerbotAI ai;BotMem m;Snapshot s;
 unsigned checks=0;auto check=[&](bool ok){++checks;assert(ok);};
 auto reset=[&](){bot=Player{};other=Player{};healer=Player{};boss=Creature{};boss.guid=17225;
  boss.victim=&healer;ai=PlayerbotAI{};m=BotMem{};s=Snapshot{};s.bot=&bot;
  fight={&boss,&bot,&other,Phase::Ground};casts.clear();castReady=true;spellTarget=nullptr;published=0;encountergroup::allowed=true;};
 reset();check(BearPickupMelee(&ai,&m,s,&boss));
 check(bot.victim==&boss&&bot.melee&&bot.attacks==1&&m.tankPickups==1);
 check(casts==std::vector<std::string>{"mangle (bear)"}&&spellTarget==&boss);
 check(ai.context.values["current target"]==boss.guid&&bot.selection==boss.guid&&published==boss.guid);
 reset();castReady=false;check(BearPickupMelee(&ai,&m,s,&boss));
 check(bot.melee&&bot.victim==&boss&&m.tankPickups==0); // Wait for Mangle; do not spend rage elsewhere.
 reset();ai.issued=true;check(BearPickupMelee(&ai,&m,s,&boss)&&casts.empty()&&bot.melee);
 reset();bot.casting=true;check(BearPickupMelee(&ai,&m,s,&boss)&&casts.empty());
 reset();bot.reachable=false;check(!BearPickupMelee(&ai,&m,s,&boss)&&casts.empty()&&bot.attacks==0);
 reset();encountergroup::allowed=false;check(!BearPickupMelee(&ai,&m,s,&boss)&&bot.attacks==0);
 reset();bot.bear=false;check(!BearPickupMelee(&ai,&m,s,&boss));
 reset();check(TickNightbaneTankPickup(&ai,&m,&bot)&&m.holdThisTick&&bot.melee);
 check(casts==std::vector<std::string>{"mangle (bear)"});
 reset();boss.victim=&bot;check(!TickNightbaneTankPickup(&ai,&m,&bot)&&casts.empty());
 reset();check(!TickNightbaneTankPickup(&ai,&m,&other));
 for(auto phase:{Phase::Intro,Phase::Takeoff,Phase::Air}){
  reset();fight.phase=phase;check(!TickNightbaneTankPickup(&ai,&m,&bot));
 }
 Aura hot{1},secondEffect{1},passive{2,true,{true}},debuff{3,false,{false}};
 for(bool collector:{false,true}){
  reset();fight.phase=Phase::Landing;Player* tank=collector?&other:&bot;
  tank->auras={&hot,&secondEffect,&passive,&debuff};tank->victim=&boss;
  if(collector){
   check(!TickNightbaneTankPickup(&ai,&m,tank)&&!m.holdThisTick);
   check(tank->cancelled.empty()&&tank->auras.size()==4&&tank->victim==&boss&&tank->stops==0);
   continue; // Surviving skeleton collection keeps its original action window.
  }
  check(TickNightbaneTankPickup(&ai,&m,tank)&&m.holdThisTick);
  check(tank->cancelled==std::vector<unsigned>{1});
  check(tank->auras.size()==2&&!tank->victim&&tank->stops==1);
  check(casts.empty()&&tank->attacks==0); // Reserve skills/CD/rage through landing.
 }
 reset();fight.phase=Phase::Landing;bot.tank=false;check(!TickNightbaneTankPickup(&ai,&m,&bot));
 reset();m.kind=TankKind::WarriorProt;check(TickNightbaneTankPickup(&ai,&m,&bot));
 check(bot.melee&&casts.front()=="shield slam"&&spellTarget==&boss);
 reset();m.kind=TankKind::PaladinProt;check(TickNightbaneTankPickup(&ai,&m,&bot));
 check(bot.melee&&casts.front()=="judgement"&&spellTarget==&boss);
 std::printf("PASS %u production common bear pickup/focus and Nightbane phase/HoT/CD checks; native spells/world APIs are doubles\n",checks);
}
'''
results={}
for name,body in {
    'production':code,
    'negative_no_hot_cancel':code.replace('bot->RemoveAurasDueToSpellByCancel(spell);','(void)spell;'),
    'negative_faerie_pickup':code.replace('CastFirst(ai,m,s,{"mangle (bear)"},target)','CastFirst(ai,m,s,{"faerie fire (feral)"},target)'),
    'negative_no_autoattack':code.replace('bot->Attack(tgt, true)','bot->Attack(tgt, false)'),
}.items():
    assert name=='production' or body!=code
    cpp,binary=out/(name+'.cpp'),out/name;cpp.write_text(body)
    build=subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-no-pie',str(cpp),'-o',str(binary)],capture_output=True,text=True)
    assert build.returncode==0,build.stderr
    run=subprocess.run([str(binary)],capture_output=True,text=True)
    results[name]=dict(returncode=run.returncode,output=run.stdout+run.stderr)
    assert (run.returncode==0)==(name=='production'),(name,results[name])
(out/'REGRESSION.json').write_text(json.dumps(dict(scope=__doc__,results=results),indent=2))
print(results['production']['output'],end='')
