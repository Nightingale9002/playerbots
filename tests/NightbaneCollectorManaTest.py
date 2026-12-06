#!/usr/bin/env python3
"""Exercise production collector gating and shared recovery with explicit unit/spell doubles."""
from pathlib import Path
import argparse, json, subprocess, tempfile
from TankPullOrdersTest import extract

ap=argparse.ArgumentParser(description=__doc__)
ap.add_argument('--output-dir',type=Path)
args=ap.parse_args()
root=Path(__file__).resolve().parents[1]
out=args.output_dir or Path(tempfile.mkdtemp(prefix='nightbane-mana-'))
out.mkdir(parents=True,exist_ok=True)
night=(root/'playerbot/encounters/nightbane/nightbane.cpp').read_text()
fsm=(root/'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8-sig')
code=r'''
#include <cassert>
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>
#include <map>
using uint32=unsigned;
constexpr unsigned CLASS_PALADIN=2;
constexpr unsigned POWER_MANA=0,SPELL_ATTR_EX_USE_ALL_MANA=1;
struct SpellEntry {unsigned Id,powerType=POWER_MANA,cost=100;bool all=false;bool HasAttribute(unsigned)const{return all;}};
struct Player {unsigned cls=CLASS_PALADIN,mana=100;bool casting=false,wisdom=false,righteous=false;
std::map<unsigned,int> auras;auto const& GetSpellAuraHolderMap()const{return auras;}
bool HasAura(unsigned id)const{return auras.count(id);}
unsigned getClass()const{return cls;}bool CanAttack(Player*){return true;}
bool IsWithinDistInMap(Player*,float){return true;}
bool IsNonMeleeSpellCasted(bool,bool,bool){return casting;}};
struct Creature:Player {bool combat=true,alive=true,world=true,map=true;
bool IsInCombat(){return combat;}bool IsAlive(){return alive;}bool IsInWorld(){return world;}bool IsInMap(Player*){return map;}};
enum class Phase {Intro,Ground,Air,Takeoff,Landing};
struct Fight {Creature* boss=nullptr;Player* main=nullptr;Player* adds=nullptr;Phase phase=Phase::Ground;} fight;
bool adds=false;Fight Find(Player*){return fight;}bool AddsPresent(Player*){return adds;}
struct Spell {static unsigned CalculatePowerCost(SpellEntry const* s,Player* p){return s->all?p->mana:s->cost;}};
struct SpellMgr {unsigned GetFirstSpellInChain(unsigned id){return id==27166?20166:id==27155?20154:id;}}sSpellMgr;
enum class State{Idle,Recover};
struct BotMem {bool holdThisTick=false;char const* holdIntent="";State state=State::Idle;};
struct Snapshot {bool casting=false;Player* target=nullptr;Player* bot=nullptr;float power=100;};
struct PlayerbotAI {bool issued=false;bool SkillIssuedThisTick(){return issued;}};
bool focused=true,potion=false,judgement=false,applySeal=false;std::string lastSeal;unsigned potions=0,seals=0,judges=0,focuses=0;
void BuildSnapshot(PlayerbotAI*,BotMem*,Snapshot& s,Creature* boss){s.target=boss;s.bot=fight.adds;}
bool TankFocusTarget(PlayerbotAI*,BotMem*,Snapshot&,Creature*){++focuses;return focused;}
double manaGoal=0;bool UseManaPotion(BotMem*,Snapshot&,double goal=-1){manaGoal=goal;++potions;return potion;}
bool PalKeepBuff(PlayerbotAI*,BotMem*,Snapshot& s,char const* name){++seals;lastSeal=name;
 if(!applySeal)return false;
 bool wisdom=lastSeal=="seal of wisdom";if(wisdom?s.bot->wisdom:s.bot->righteous)return false;
 s.bot->wisdom=wisdom;s.bot->righteous=!wisdom;return true;}
bool PalProtJudgementUp(Creature*,bool){return judgement;}
bool PalBuffUp(PlayerbotAI*,Player* bot,BotMem*,char const* name){return std::string(name)=="seal of wisdom"?bot->wisdom:bot->righteous;}
bool TryCast(PlayerbotAI*,BotMem*,Snapshot&,char const*,Creature*){++judges;return true;}
bool JanalaiAoeReady(Player*){return true;}
namespace janalai {
bool CollectingHatchlings(Player*){return false;}
bool CollectorBossTarget(Player*,Player*){return false;}
std::vector<Creature*> Hatchlings(Player*){return {};}
}
double TP(BotMem*,char const*,double fallback){return fallback;}
bool PalConsecrationWorth(PlayerbotAI*,Player*,Player*,float){return true;}
unsigned consecrations=0;
uint32 SpellId(PlayerbotAI*,Player*,BotMem*,char const*,bool){return 27173;}
uint32 SpellIdAtRank(PlayerbotAI*,BotMem*,char const*,uint32,bool){return 26573;}
bool CastSelfCenteredId(PlayerbotAI*,BotMem*,Snapshot&,uint32,char const*){++consecrations;return true;}
'''
code+=extract(night,'Creature* CollectorRecoveryBoss(')
code+='\n'+extract(night,'Creature* GroundTankBoss(')
code+='\n'+extract(night,'bool AllowsSpell(')
code+='\nnamespace nightbane {Creature* CollectorRecoveryBoss(Player* bot){return ::CollectorRecoveryBoss(bot);}}\n'
code+=extract(fsm,'static bool TickCollectorManaRecovery(')+'\n'+extract(fsm,'static bool TickNightbaneCollectorRecovery(')
code+='\n'+extract(fsm,'bool PalConsecrate(')
code+=r'''
int main(){
Player tank,collector;Creature boss;fight={&boss,&tank,&collector,Phase::Ground};
unsigned checks=0;auto check=[&](bool ok){++checks;assert(ok);};
check(GroundTankBoss(&tank)==&boss);check(!GroundTankBoss(&collector));
for(auto phase:{Phase::Intro,Phase::Takeoff,Phase::Air,Phase::Landing}){
 fight.phase=phase;check(!GroundTankBoss(&tank));}
fight.phase=Phase::Ground;boss.combat=false;check(!GroundTankBoss(&tank));boss.combat=true;
// Support and emergency branches must obey recovery too, even at full mana.
for(unsigned mana:{0u,69u,70u,100u}){collector.mana=mana;
 for(unsigned id:{4987u,27154u,27173u,25895u,10278u,27142u}){
  SpellEntry spell{id};spell.all=id==27154;check(!AllowsSpell(&collector,&spell));
  fight.phase=Phase::Air;check(AllowsSpell(&collector,&spell)==(id!=4987));fight.phase=Phase::Ground;
  check(AllowsSpell(&tank,&spell)==(id!=4987));}}
// Cleanse stays forbidden through every transition, temporary main-tank duty
// and even a zero-cost proc; a healer and an unrelated encounter remain legal.
Player healer;SpellEntry cleanse{4987},freeCleanse{4987,POWER_MANA,0};
for(auto phase:{Phase::Intro,Phase::Ground,Phase::Takeoff,Phase::Air,Phase::Landing}){
 fight.phase=phase;check(!AllowsSpell(&collector,&cleanse));check(!AllowsSpell(&collector,&freeCleanse));
 check(!AllowsSpell(&tank,&cleanse));check(AllowsSpell(&healer,&cleanse));}
fight.main=&collector;check(!AllowsSpell(&collector,&cleanse));fight.main=&tank;
collector.cls=1;check(AllowsSpell(&collector,&cleanse));collector.cls=CLASS_PALADIN;
fight.boss=nullptr;check(AllowsSpell(&collector,&cleanse));fight.boss=&boss;
boss.combat=false;check(!AllowsSpell(&collector,&cleanse));boss.combat=true;fight.phase=Phase::Ground;
SpellEntry wisdom{27166},judge{20271},free{100,POWER_MANA,0};
check(AllowsSpell(&collector,&wisdom)&&AllowsSpell(&collector,&free));
check(!AllowsSpell(&collector,&judge));collector.auras[27166]=1;check(AllowsSpell(&collector,&judge));
collector.auras.clear();collector.auras[20154]=1;check(!AllowsSpell(&collector,&judge));
SpellEntry righteous{27155};check(AllowsSpell(&collector,&righteous));
collector.auras.clear();collector.auras[27166]=1;
for(unsigned id:{20186u,20354u,20355u,27164u}){
 boss.auras[id]=1;check(!AllowsSpell(&collector,&judge));check(!AllowsSpell(&collector,&wisdom));
 check(AllowsSpell(&collector,&righteous));boss.auras.clear();}
check(CollectorRecoveryBoss(&collector)==&boss);
check(!CollectorRecoveryBoss(&tank));
for(auto phase:{Phase::Air,Phase::Takeoff,Phase::Landing,Phase::Intro}){fight.phase=phase;check(!CollectorRecoveryBoss(&collector));}
fight.phase=Phase::Ground;adds=true;check(CollectorRecoveryBoss(&collector)==&boss);adds=false;
fight.main=&collector;check(!CollectorRecoveryBoss(&collector));fight.main=&tank;
collector.cls=1;check(!CollectorRecoveryBoss(&collector));collector.cls=CLASS_PALADIN;
boss.combat=false;check(!CollectorRecoveryBoss(&collector));boss.combat=true;
PlayerbotAI ai;BotMem mem;unsigned before=collector.mana;
check(TickNightbaneCollectorRecovery(&ai,&mem,&collector));
check(mem.holdThisTick&&mem.state==State::Recover&&std::string(mem.holdIntent)=="nightbane-collector-recovery");
check(collector.mana==before&&potions==1&&seals==1&&judges==0&&manaGoal==70);
collector.wisdom=true;check(TickNightbaneCollectorRecovery(&ai,&mem,&collector)&&judges==1);
judgement=true;check(TickNightbaneCollectorRecovery(&ai,&mem,&collector)&&judges==1);
potion=true;unsigned sealsBefore=seals;check(TickNightbaneCollectorRecovery(&ai,&mem,&collector)&&seals==sealsBefore);
potion=false;ai.issued=true;unsigned potionBefore=potions;check(TickNightbaneCollectorRecovery(&ai,&mem,&collector)&&potions==potionBefore);ai.issued=false;
adds=true;check(TickNightbaneCollectorRecovery(&ai,&mem,&collector));
// The outer survival hook calls this shared entry before recovery dispatch.
Snapshot attack;attack.bot=&collector;attack.target=&boss;
adds=false;check(!PalConsecrate(&ai,&mem,attack)&&consecrations==0);
adds=true;check(!PalConsecrate(&ai,&mem,attack)&&consecrations==0);
adds=false;fight.phase=Phase::Air;check(PalConsecrate(&ai,&mem,attack)&&consecrations==1);
fight.phase=Phase::Ground;fight.main=&collector;check(PalConsecrate(&ai,&mem,attack)&&consecrations==2);
attack.casting=true;check(!PalConsecrate(&ai,&mem,attack)&&consecrations==2);
// A real action sequence stages Wisdom once, judges only while absent, then
// keeps Righteousness while melee refreshes the existing judgement.
fight.main=&tank;fight.phase=Phase::Ground;attack.casting=false;applySeal=true;
collector.wisdom=false;collector.righteous=false;judgement=false;potion=false;
unsigned initialJudges=judges;check(TickNightbaneCollectorRecovery(&ai,&mem,&collector));
check(collector.wisdom&&!collector.righteous&&judges==initialJudges);
check(TickNightbaneCollectorRecovery(&ai,&mem,&collector)&&judges==initialJudges+1);
judgement=true;check(TickNightbaneCollectorRecovery(&ai,&mem,&collector));
check(collector.righteous&&!collector.wisdom&&lastSeal=="seal of righteousness");
for(unsigned i=0;i<5;++i)check(TickNightbaneCollectorRecovery(&ai,&mem,&collector)&&judges==initialJudges+1);
check(TickCollectorManaRecovery(&ai,&mem,&collector,&boss,"janalai-collector-recovery"));
check(collector.wisdom&&!collector.righteous&&lastSeal=="seal of wisdom");
std::printf("PASS %u collector phase/ownership and shared mana recovery checks; native effects are doubles\n",checks);
}
'''
cpp=out/'collector.cpp';cpp.write_text(code)
binary=out/'collector'
build=subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie',str(cpp),'-o',str(binary)],capture_output=True,text=True)
assert not build.returncode,build.stderr
run=subprocess.run([str(binary)],capture_output=True,text=True)
(out/'REGRESSION.json').write_text(json.dumps({'returncode':run.returncode,'output':run.stdout+run.stderr,'scope':__doc__},indent=2))
assert not run.returncode,run.stdout+run.stderr
print(run.stdout,end='')
