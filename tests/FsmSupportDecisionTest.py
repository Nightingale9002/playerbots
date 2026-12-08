#!/usr/bin/env python3
"""Execute FSM support ordering, offensive/defensive dispels and public Rebirth policy.

Production selectors/executor wrappers are extracted verbatim. World, spell
emission, form execution and public target lookup are explicit test interfaces.
No game encounter or native spell transaction is simulated.
"""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile

from LegacyStrategyRetirementTest import end_brace


def extract(source, marker):
    begin = source.index(marker)
    return source[begin:end_brace(source, source.index('{', begin))]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='fsm-support-decision-'))
    out.mkdir(parents=True, exist_ok=True)
    source = (root / 'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8-sig')
    bodies = '\n'.join(extract(source, marker) for marker in (
        '    static bool TryOffensiveDispel(', '    static bool HealTryDispel(',
        '    static bool TryBossMechanicDecision('))
    rebirth = extract((root / 'playerbot/strategy/druid/DruidActions.h').read_text(encoding='utf-8-sig'),
                      'class CastRebirthAction :') + ';'
    racials_source = (root / 'playerbot/strategy/generic/RacialsStrategy.cpp').read_text(encoding='utf-8-sig')
    racials = '\n'.join(extract(racials_source, 'void RacialsStrategy::' + name + '(')
                        for name in ('InitTriggers', 'InitCombatTriggers', 'InitNonCombatTriggers'))
    code = r'''
#include <cstdarg>
#include <iostream>
#include <list>
#include <set>
#include <string>
#include <vector>
using uint32 = unsigned;
enum {CLASS_DRUID=11,CLASS_MAGE=8,DISPEL_MAGIC=1,DISPEL_CURSE,DISPEL_DISEASE,DISPEL_POISON};
enum SpellCastResult {SPELL_CAST_OK,SPELL_FAILED_NOT_SHAPESHIFT,SPELL_FAILED_NO_POWER};
enum class State {Start,Dispel};
struct Unit {
 bool world=true,alive=true,combat=true,casting=false,healer=false,tank=false;
 unsigned playerClass=CLASS_DRUID;std::set<unsigned> debuffs;bool paralysis=false;
 bool IsInWorld(){return world;}bool IsAlive(){return alive;}bool IsInCombat(){return combat;}
 unsigned getClass(){return playerClass;}bool IsNonMeleeSpellCasted(bool,bool,bool){return casting;}
 bool HasAura(unsigned){return paralysis;}
};
struct Player:Unit{Unit* GetVictim(){return nullptr;}};
struct Event {explicit Event(char const*){}};
struct BotMem {bool holdThisTick=false;State state=State::Start;};
struct Snapshot {Player* bot=nullptr;Unit* target=nullptr;};
struct HealTgt {Unit* u;};
struct HealCfg {char const *dispelMagic=nullptr,*cureDisease=nullptr,*curePoison=nullptr,*removeCurse=nullptr;};
struct PlayerbotAI {
 Player bot;SpellCastResult probe=SPELL_CAST_OK;unsigned forms=0;bool formResult=true;
 Player* GetBot(){return &bot;}
 static bool IsHeal(Player* p){return p->healer;}static bool IsTank(Player* p){return p->tank;}
 bool HasAuraToDispel(Unit* p,unsigned type){return p->debuffs.count(type);}
 bool CanCastSpell(unsigned,Unit*,int,bool,void*,bool,bool,bool,SpellCastResult* result){*result=probe;return probe==SPELL_CAST_OK;}
 bool DoSpecificAction(char const*,Event const&,bool){++forms;return formResult;}
};
bool emergency=false,inBoss=false,baseUseful=true;
bool HasPendingEmergencyHeal(PlayerbotAI*){return emergency;}
namespace ai {namespace dpsfsm {
 bool InBossFight(Player*){return inBoss;}
 bool HasPendingEmergencyHeal(PlayerbotAI*){return emergency;}
}}
unsigned picks=0,casts=0;bool nativeResult=true,requiredCastable=false;
Unit* enemy=nullptr;Unit* lastTarget=nullptr;std::string lastSpell;
namespace ai {
 Unit* FindDispelEnemy(PlayerbotAI*,std::string& name,bool castable){++picks;requiredCastable=castable;name="purge";return enemy;}
}
bool TryCast(PlayerbotAI*,BotMem*,Snapshot&,char const* name,Unit* target){
 ++casts;lastTarget=target;lastSpell=name;return nativeResult;
}
bool CastChecked(PlayerbotAI* ai,BotMem* mem,Snapshot& snapshot,char const* name,Unit* target){
 return TryCast(ai,mem,snapshot,name,target)&&ai->probe==SPELL_CAST_OK;
}
unsigned SpellId(PlayerbotAI*,Player*,BotMem*,char const*,bool){return 1;}
namespace zuljin {constexpr unsigned Paralysis=1;std::vector<int> paralysis;
 std::vector<int> ParalysisTargets(Player*){return paralysis;}}
bool massCasting=false,massDispeller=false;
bool ZuljinMassCasting(Player*){return massCasting;}
bool ZuljinMassDispeller(Player*,std::vector<int> const&){return massDispeller;}
bool controls=false,support=false,vexallus=false,wizard=false,preparation=false;
unsigned supportCalls=0;
bool TickPriorityControls(PlayerbotAI*,BotMem*){return controls;}
namespace malacrass {struct Plan {bool active;};bool active=false;Plan Current(Player*){return {active};}}
bool TryMalacrassPreparation(PlayerbotAI*,BotMem*){return preparation;}
bool TryVexallusEnergy(PlayerbotAI*,BotMem*){return vexallus;}
bool TryWizardOfOzSpells(PlayerbotAI*,BotMem*){return wizard;}
bool TickStrategyActions(PlayerbotAI*){++supportCalls;return support;}
struct CastSpellTargetAction {
 PlayerbotAI* ai;Player* bot;std::string name,targets;
 CastSpellTargetAction(PlayerbotAI* ai,char const* name,char const* targets):ai(ai),bot(ai->GetBot()),name(name),targets(targets){}
 virtual ~CastSpellTargetAction()=default;
 virtual std::string GetReachActionName(){return {};}
 virtual std::string GetTargetName(){return {};}
 virtual bool isUseful(){return baseUseful;}
};
struct NextAction {
 std::string name;NextAction(char const* name,float):name(name){}
 static NextAction** array(int count,...) {
  va_list args;va_start(args,count);
  std::vector<NextAction*> values;
  while(auto* next=va_arg(args,NextAction*))values.push_back(next);
  va_end(args);auto** result=new NextAction*[values.size()+1];
  unsigned i=0;for(auto* next:values)result[i++]=next;result[i]=nullptr;return result;
 }
};
struct TriggerNode {
 NextAction** actions;TriggerNode(char const*,NextAction** actions):actions(actions){}
 ~TriggerNode(){for(unsigned i=0;actions[i];++i)delete actions[i];delete[] actions;}
};
struct RacialsStrategy {
 static void InitTriggers(std::list<TriggerNode*>&,bool);
 static void InitCombatTriggers(std::list<TriggerNode*>&);
 static void InitNonCombatTriggers(std::list<TriggerNode*>&);
};
'''
    code += bodies + '\n' + rebirth + '\n' + racials
    code += r'''
unsigned checks=0;void require(bool result,char const* message){++checks;if(!result){std::cerr<<message<<std::endl;std::exit(1);}}
int main(){
 PlayerbotAI ai;BotMem mem;Snapshot snapshot{&ai.bot,nullptr};Unit foe,patient;
 enemy=&foe;
 require(TryBossMechanicDecision(&ai,&mem)&&picks==1&&casts==1&&lastTarget==&foe&&requiredCastable,
         "offensive dispel shares public castable selector and exact target");
 support=true;picks=casts=0;mem={};
 require(TryBossMechanicDecision(&ai,&mem)&&mem.holdThisTick&&picks==0,"support receipt consumes tick before offensive dispel");
 support=false;ai.bot.healer=true;picks=0;
 require(!TryBossMechanicDecision(&ai,&mem)&&picks==0,"healer defers ordinary dispel to healing rescue decision");
 ai.bot.healer=false;emergency=true;
 require(!TryOffensiveDispel(&ai,&mem,snapshot)&&picks==0,"offensive dispel cannot consume emergency heal GCD");
 emergency=false;ai.bot.casting=true;
 require(!TryOffensiveDispel(&ai,&mem,snapshot)&&picks==0,"ordinary dispel preserves existing cast");
 ai.bot.casting=false;enemy=nullptr;casts=0;
 require(!TryOffensiveDispel(&ai,&mem,snapshot)&&casts==0,"no eligible enemy causes no emission");
 enemy=&foe;nativeResult=false;
 require(!TryOffensiveDispel(&ai,&mem,snapshot),"native rejection is not an executed receipt");
 nativeResult=true;controls=true;picks=0;
 require(TryBossMechanicDecision(&ai,&mem)&&picks==0,"assigned control precedes ordinary support");
 controls=false;ai.bot.combat=false;supportCalls=0;
 require(!TryBossMechanicDecision(&ai,&mem)&&supportCalls==0,"noncombat lifecycle remains outside combat support");
 ai.bot.combat=true;
 HealCfg cfg;cfg.dispelMagic="dispel magic";cfg.cureDisease="cure disease";cfg.curePoison="cure poison";cfg.removeCurse="remove curse";
 for(auto type:{DISPEL_MAGIC,DISPEL_DISEASE,DISPEL_POISON,DISPEL_CURSE}){
   patient.debuffs={unsigned(type)};casts=0;mem={};
   require(HealTryDispel(&ai,&mem,snapshot,&cfg,{{&patient}})&&casts==1&&lastTarget==&patient&&mem.state==State::Dispel,
           "healing FSM handles every supported defensive dispel on its selected patient");
 }
 patient.debuffs={DISPEL_MAGIC};patient.paralysis=true;zuljin::paralysis={1};massCasting=true;casts=0;
 require(!HealTryDispel(&ai,&mem,snapshot,&cfg,{{&patient}})&&casts==0,"existing Zuljin mass-dispel ownership retained");
 patient.paralysis=false;zuljin::paralysis.clear();massCasting=false;
 patient.debuffs={DISPEL_CURSE};ai.probe=SPELL_FAILED_NOT_SHAPESHIFT;ai.forms=casts=0;mem={};
 require(HealTryDispel(&ai,&mem,snapshot,&cfg,{{&patient}})&&ai.forms==1&&casts==0&&mem.holdThisTick,
         "restoration curse dispel uses existing caster-form action and reserves this tick");
 ai.bot.tank=true;ai.forms=0;
 require(!HealTryDispel(&ai,&mem,snapshot,&cfg,{{&patient}})&&ai.forms==0,"support never drops tank form");
 ai.bot.tank=false;ai.probe=SPELL_FAILED_NO_POWER;ai.forms=0;
 require(!HealTryDispel(&ai,&mem,snapshot,&cfg,{{&patient}})&&ai.forms==0,"unrelated native rejection does not cause a form change");
 ai.probe=SPELL_CAST_OK;
 CastRebirthAction rebirth(&ai);
 require(rebirth.name=="rebirth"&&rebirth.targets=="revive targets"
         &&rebirth.GetTargetName()=="party member to resurrect"&&rebirth.GetReachActionName()=="reach party member to heal",
         "rebirth retains public assigned/dead-target lookup and existing reach executor");
 inBoss=false;require(!rebirth.isUseful(),"trash combat preserves battle-resurrection cooldown");
 inBoss=true;emergency=true;require(!rebirth.isUseful(),"urgent living patient precedes battle resurrection");
 emergency=false;require(rebirth.isUseful(),"eligible Boss battle resurrection remains available");
 baseUseful=false;require(!rebirth.isUseful(),"public spell usefulness remains authoritative");
 ai.bot.combat=false;inBoss=false;baseUseful=true;require(rebirth.isUseful(),"noncombat resurrection policy retained");
 std::list<TriggerNode*> combatRules,noncombatRules;
 RacialsStrategy::InitCombatTriggers(combatRules);RacialsStrategy::InitNonCombatTriggers(noncombatRules);
 auto collect=[](std::list<TriggerNode*>& rules){
  std::vector<std::string> names;
  for(auto* rule:rules){for(unsigned i=0;rule->actions[i];++i)names.push_back(rule->actions[i]->name);delete rule;}
  return names;
 };
 auto combat=collect(combatRules),noncombat=collect(noncombatRules);
 unsigned retired=0;std::vector<std::string> retained;
 for(auto const& name:noncombat)
  if(name=="war stomp"||name=="arcane torrent")++retired;else retained.push_back(name);
 require(retired==3&&combat==retained,"racial combat interrupt roots retire while noncombat and other racial registrations retain exact order");
 std::cout<<"checks="<<checks<<" failures=0; production FSM support selectors and Rebirth policy; explicit world/executor interfaces\n";
}
'''
    cpp, binary = out / 'actual.cpp', out / 'FsmSupportDecisionTest'
    cpp.write_text(code, encoding='utf-8')
    built = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
                            '-O0', '-g1', '-fsanitize=address,undefined', '-fno-pie', '-no-pie',
                            str(cpp), '-o', str(binary)], text=True, capture_output=True)
    (out / 'compile.log').write_text(built.stdout + built.stderr, encoding='utf-8')
    if built.returncode:
        print(built.stderr[-5000:])
        return built.returncode
    result = subprocess.run([str(binary)], text=True, capture_output=True)
    (out / 'results.txt').write_text(result.stdout + result.stderr, encoding='utf-8')
    (out / 'scope.json').write_text(json.dumps({'production': ['TryOffensiveDispel', 'HealTryDispel',
        'TryBossMechanicDecision', 'CastRebirthAction'], 'limits': __doc__}, indent=2), encoding='utf-8')
    print(result.stdout + result.stderr, end='')
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
