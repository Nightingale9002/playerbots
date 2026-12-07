#!/usr/bin/env python3
"""Run production NS activation/consumption for tank, player and pet patients."""
from pathlib import Path
import argparse
import subprocess
import tempfile
from HealerTargetPriorityTest import extract

parser=argparse.ArgumentParser()
parser.add_argument('--source',type=Path,default=Path(__file__).resolve().parents[1]/'playerbot/strategy/DpsFsm.cpp')
args=parser.parse_args()
source=args.source.read_text()
code=r'''
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>
using uint32=uint32_t;
enum {CLASS_PALADIN=2,CLASS_SHAMAN=7,CLASS_DRUID=11,POWER_MANA,
 SPELL_AURA_MOD_SHAPESHIFT,EFFECT_MASK_ALL};
enum CurrentSpellTypes {CURRENT_GENERIC_SPELL,CURRENT_CHANNELED_SPELL};
enum class State {Emergency};
struct Unit {uint32 GetGUIDLow(){return 24;}};
struct SpellEntry {int rangeIndex=0;};
struct Player:Unit {
 int cls=CLASS_DRUID,form=0;bool combat=true,buff=false;int stripped=0,interrupted=0;
 int getClass(){return cls;}bool HasAura(uint32){return buff;}bool HasGCD(SpellEntry const*){return false;}
 uint32 GetPower(int){return 10000;}bool IsWithinLOSInMap(Unit*,bool){return true;}
 bool IsWithinDistInMap(Unit*,float){return true;}int GetShapeshiftForm(){return form;}
 struct Spell* GetCurrentSpell(CurrentSpellTypes){return nullptr;}
 void InterruptNonMeleeSpells(bool){++interrupted;}
 void RemoveSpellsCausingAura(int){form=0;++stripped;}
};
struct PlayerbotAI {bool HasAura(char const*,Player*){return false;}};
struct BotMem {int hotNsUsed=0;uint32 hotTgt=0;bool castThisTick=false;State state=State::Emergency;
 struct {bool active=true,opening=true;} healPending;};
double TP(BotMem*,char const*,double value){return value;}
struct Snapshot {Player* bot=nullptr;};
struct HealCfg {char const *instantHeal=nullptr,*filler=nullptr,*bigHeal=nullptr,
 *bigCdInstant="nature's swiftness",*bigCdHeal="healing touch";bool hotModel=true;int formId=27;};
struct HealTgt {Unit* u=nullptr;bool tank=false;float hpPct=1;};
bool PartyInCombat(Player* bot,bool){return bot->combat;}
uint32 SpellId(PlayerbotAI*,Player*,BotMem*,char const* name,bool){return std::string(name)=="nature's swiftness"?1:2;}
bool Ready(Player*,uint32){return true;}bool IsForbiddenRankOneHeal(uint32){return false;}
bool EmergencySpellReady(PlayerbotAI*,Player*,uint32,Unit*,bool){return true;}
struct Spell {bool CanBeInterrupted(){return true;}static uint32 CalculatePowerCost(SpellEntry const*,Player*){return 1;}};
struct Facade {SpellEntry entry;SpellEntry const* LookupSpellInfo(uint32){return &entry;}} sServerFacade;
struct Ranges {int* LookupEntry(int){return nullptr;}} sSpellRangeStore;
float GetSpellMaxRange(int*){return 40;}
namespace ai {namespace bosshealing {bool Allows(Player*,Player*,Unit*,SpellEntry const*,int){return true;}}}
namespace healingpause {bool Active(PlayerbotAI*){return false;}}
int buffs=0,heals=0;
bool EmergencyCast(PlayerbotAI*,BotMem*,Snapshot&,char const*,Player*,bool){++buffs;return true;}
bool HealCastNamed(PlayerbotAI*,BotMem*,Snapshot&,char const*,HealTgt const&,State){++heals;return true;}
'''
code+='\n'+extract(source,'HealEmergencyCooldown')[0]+'\n'
code+=r'''
int main(){
 int checks=0;auto check=[&](bool ok,char const* label){++checks;if(!ok){std::cerr<<"failed: "<<label<<"\n";exit(1);}};
 for(int cls:{CLASS_SHAMAN,CLASS_DRUID})for(bool tank:{false,true})for(bool active:{false,true}) {
  Player bot;bot.cls=cls;bot.buff=active;PlayerbotAI ai;BotMem mem;Snapshot s;s.bot=&bot;
  HealCfg cfg;cfg.hotModel=cls==CLASS_DRUID;cfg.formId=cfg.hotModel?27:0;
  Unit target;HealTgt patient;patient.u=&target;patient.tank=tank;buffs=heals=0;
  bool result=HealEmergencyCooldown(&ai,&mem,s,&cfg,patient);
  check(result==tank,"only tank patients can use NS");
  check(buffs==(tank&&!active)&&heals==(tank&&active),"only tank consumes or activates buff");
 }
 for(bool tank:{false,true}) {
  Player bot;bot.form=27;PlayerbotAI ai;BotMem mem;Snapshot s;s.bot=&bot;HealCfg cfg;
  Unit target;HealTgt patient;patient.u=&target;patient.tank=tank;buffs=heals=0;
  check(HealEmergencyCooldown(&ai,&mem,s,&cfg,patient)==tank,"tree leaves form only to rescue a tank");
  check(bot.stripped==int(tank)&&buffs==0&&heals==0,"other patients preserve tree and cooldown");
 }
 Player bot;bot.combat=false;PlayerbotAI ai;BotMem mem;Snapshot s;s.bot=&bot;HealCfg cfg;
 Unit target;HealTgt patient;patient.u=&target;patient.tank=true;buffs=heals=0;
 check(!HealEmergencyCooldown(&ai,&mem,s,&cfg,patient)&&buffs==0&&heals==0,"recovery does not spend combat cooldown");
 std::cout<<checks<<" tank-only swiftness checks passed\n";
}
'''
with tempfile.TemporaryDirectory() as tmp:
    p=Path(tmp);(p/'test.cpp').write_text(code)
    subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror',str(p/'test.cpp'),'-o',str(p/'test')],check=True)
    subprocess.run([str(p/'test')],check=True)
