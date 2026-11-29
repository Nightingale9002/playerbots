#!/usr/bin/env python3
"""Exercise production defense recovery through the production form ownership gates.

World/spell execution is doubled; the defense function and both native preparation
admission functions are extracted unchanged. No encounter or navmesh simulation.
"""
import argparse
from pathlib import Path
import subprocess
import tempfile
from FsmDispatchTest import extract_function


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--baseline')
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    name = 'playerbot/strategy/DpsFsm.cpp'
    source = (subprocess.check_output(['git', '-C', str(root), 'show', args.baseline+':'+name], text=True)
              if args.baseline else (root/name).read_text(encoding='utf-8-sig'))
    pieces = {
        '@DEFENSE@': '    static bool TryMalacrassDefense(PlayerbotAI*, struct BotMem*, bool);\n'
                    + extract_function(source, '    static bool TryMalacrassDefense('),
        '@FORM_GATE@': extract_function(source, '    bool DeferEngineFormAction('),
        '@PREP_GATE@': extract_function(source, '    bool DeferEngineShortPreparation('),
    }
    fixture = r'''
#include <algorithm>
#include <cstdint>
#include <iostream>
#include <string>
using uint32=std::uint32_t;using int32=std::int32_t;
enum {CLASS_WARRIOR=1,CLASS_PALADIN=2,CLASS_MAGE=8,CLASS_DRUID=11,
 FORM_NONE=0,FORM_BEAR=5,FORM_DIREBEAR=8,POWER_MANA=0,
 CURRENT_CHANNELED_SPELL=1,CURRENT_GENERIC_SPELL=2,SPELL_AURA_MOD_SHAPESHIFT=36,SPELL_CAST_OK=0};
enum class MovementOwner{Mechanic};enum class TankKind{Bear};enum class DecisionMode{Fsm};
struct SpellEntry{uint32 Id=0,StartRecoveryTime=1500;};
struct Player;struct Spell{SpellEntry* m_spellInfo=nullptr;bool CanBeInterrupted(){return true;}
 static int CalculatePowerCost(SpellEntry const*,Player*){return 100;}};
struct GroupReference{Player* getSource(){return nullptr;}GroupReference* next(){return nullptr;}};
struct Group{GroupReference* GetFirstMember(){return nullptr;}bool SameSubGroup(Player*,Player*){return true;}};
struct Map{bool IsDungeon(){return true;}};
struct Motion{void HoldBotPosition(MovementOwner){}};
struct Player{
 int form=FORM_DIREBEAR,cls=CLASS_DRUID;bool alive=true,world=true,combat=true,bark=false;
 Map map;Motion motion;
 bool IsAlive(){return alive;}bool IsInWorld(){return world;}uint32 GetGUIDLow(){return 1;}
 int getClass(){return cls;}bool IsInCombat(){return combat;}Player* GetVictim(){return nullptr;}
 Map* GetMap(){return &map;}int GetShapeshiftForm(){return form;}
 Spell* GetCurrentSpell(int){return nullptr;}Motion* GetMotionMaster(){return &motion;}
 bool IsNonMeleeSpellCasted(bool,bool,bool){return false;}float GetHealthPercent(){return 100;}
 int GetPower(int){return 1000;}void RemoveSpellsCausingAura(int){form=FORM_NONE;}
 Group* GetGroup(){return nullptr;}bool IsInMap(Player*){return true;}
 bool CanAssistSpell(Player*,void*){return true;}bool IsWithinDistInMap(Player*,float){return true;}
 void InterruptSpell(int,bool){}
};
struct PlayerbotAI{Player* bot;Player* GetBot(){return bot;}
 static bool IsTank(Player*){return true;}static bool IsHeal(Player*){return false;}
 static bool IsHealSpell(SpellEntry const*){return false;}};
struct BotMem{bool insideFsm=false,holdThisTick=false,malacrassBarkPending=false;uint32 malacrassBearReturn=0;} memory;
BotMem* Mem(uint32){return &memory;}
struct Snapshot{Player* bot=nullptr;Player* target=nullptr;};
namespace env{bool gcd=false,adds=false,failForm=false;int formCasts=0,barkCasts=0,deferrals=0;}
namespace malacrass{struct Plan{bool active=true,bolts=true;uint32 boltsEnd=10000;}plan;
 Plan Current(Player*){return plan;}Player* ActiveBoss(Player*){return nullptr;}}
namespace WorldTimer{uint32 getMSTime(){return 100;}}
struct{SpellEntry bark{22812,1500},dire{9634,1500},bear{5487,1500};
 SpellEntry const* LookupSpellInfo(uint32 id){return id==22812?&bark:id==9634?&dire:id==5487?&bear:nullptr;}}sServerFacade;
struct{uint32 GetFirstSpellInChain(uint32 id){return id;}}sSpellMgr;
bool OwnsMaintenance(PlayerbotAI*){return true;}
TankKind TankKindOf(PlayerbotAI*,BotMem*){return TankKind::Bear;}
DecisionMode ResolveMode(BotMem*,bool&){return DecisionMode::Fsm;}
double TP(BotMem*,char const*,double fallback){return fallback;}
uint32 SpellId(PlayerbotAI*,Player*,BotMem*,char const* name,bool=false){
 std::string n=name;return n=="dire bear form"?9634:n=="bear form"?5487:n=="barkskin"?22812:0;}
@FORM_GATE@
@PREP_GATE@
bool TankIsBearForm(Player* p){return p->form==FORM_BEAR||p->form==FORM_DIREBEAR;}
bool MalacrassAddAttacking(Player*,Player*){return env::adds;}
bool GcdActive(Player*,uint32){return env::gcd;}
bool Ready(Player*,uint32){return true;}
int TargetAuraRemain(PlayerbotAI*,Player* p,BotMem*,char const*,Player*){return p->bark?1000:0;}
int GetErrorAtShapeshiftedCast(SpellEntry const*,int){return SPELL_CAST_OK;}
bool EmergencySpellReady(PlayerbotAI*,Player*,uint32,Player*,bool){return true;}
bool CastChecked(PlayerbotAI* ai,BotMem*,Snapshot&,char const*,Player*,Player* self,bool,uint32 id){
 if(env::gcd)return false;
 if(DeferEngineShortPreparation(ai,id)){++env::deferrals;return false;}
 if(id==9634||id==5487){if(env::failForm)return false;self->form=id==9634?FORM_DIREBEAR:FORM_BEAR;++env::formCasts;return true;}
 if(id==22812){self->bark=true;++env::barkCasts;return true;}
 return false;
}
@DEFENSE@
int main(){int checks=0,failures=0;auto check=[&](bool ok,char const* message){++checks;if(!ok){++failures;std::cout<<"FAIL "<<message<<'\n';}};
 Player bot;PlayerbotAI ai{&bot};
 auto reset=[&](){bot=Player{};memory=BotMem{};env::gcd=env::adds=env::failForm=false;
 env::formCasts=env::barkCasts=env::deferrals=0;malacrass::plan={};};
 check(DeferEngineShortPreparation(&ai,9634),"ordinary engine still defers its own bear-form request");
 for(int cycle=0;cycle<5;++cycle){reset();
  check(TryMalacrassDefense(&ai,&memory,false),"bolts defense starts from the survival entry");
  check(bot.form==FORM_NONE&&bot.bark&&memory.malacrassBearReturn==9634,"Barkskin keeps the required bear return");
  check(!memory.insideFsm,"recursive defense restores the external caller's origin");
  env::gcd=true;TryMalacrassDefense(&ai,&memory,true);
  check(bot.form==FORM_NONE&&memory.malacrassBearReturn==9634&&!memory.insideFsm,"native GCD delays but does not lose return ownership");
  env::gcd=false;TryMalacrassDefense(&ai,&memory,true);
  check(bot.form==FORM_DIREBEAR&&env::formCasts==1&&env::deferrals==0,"next legal decision restores bear through the real preparation gate");
  check(!memory.insideFsm,"successful self cast restores the caller's origin");
  check(!TryMalacrassDefense(&ai,&memory,true)&&!memory.malacrassBearReturn,"observed return releases survival so tank movement and rotation can resume");
 }
 reset();bot.form=FORM_NONE;memory.malacrassBearReturn=9634;env::failForm=true;
 check(TryMalacrassDefense(&ai,&memory,true)&&!memory.insideFsm&&memory.malacrassBearReturn==9634,"native cast failure preserves retry and restores origin");
 env::failForm=false;TryMalacrassDefense(&ai,&memory,true);
 check(bot.form==FORM_DIREBEAR,"a transient native failure recovers on the next legal decision");
 reset();bot.form=FORM_NONE;memory.malacrassBearReturn=5487;memory.malacrassBarkPending=true;env::adds=true;
 TryMalacrassDefense(&ai,&memory,true);
 check(bot.form==FORM_BEAR&&env::barkCasts==0,"new attacking add cancels optional Barkskin and restores the saved bear rank");
 reset();bot.form=FORM_NONE;memory.malacrassBearReturn=9634;malacrass::plan.active=malacrass::plan.bolts=false;
 TryMalacrassDefense(&ai,&memory,true);
 check(bot.form==FORM_DIREBEAR,"boss channel or plan ending does not cancel required bear recovery");
 reset();memory.insideFsm=true;malacrass::plan.active=false;
 check(!TryMalacrassDefense(&ai,&memory,true)&&memory.insideFsm,"already-owned FSM caller keeps its origin on early exit");
 memory.insideFsm=false;
 check(DeferEngineShortPreparation(&ai,9634),"survival never leaves permission behind for an engine form override");
 std::cout<<checks<<" checks, "<<failures<<" failures\n";return failures?1:0;}
'''
    for marker, piece in pieces.items():
        fixture = fixture.replace(marker, piece)
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='malacrass-defense-'))
    out.mkdir(parents=True, exist_ok=True)
    cpp, binary = out/'fixture.cpp', out/'fixture'
    cpp.write_text(fixture, encoding='utf-8')
    build = subprocess.run(['g++-10', '-std=c++17', '-O1', '-g', '-Wall', '-Wextra',
        '-Werror', '-fsanitize=address,undefined', '-fno-pie', '-no-pie', str(cpp), '-o', str(binary)],
        capture_output=True, text=True)
    (out/'compile.log').write_text(build.stdout+build.stderr, encoding='utf-8')
    if build.returncode:
        print(build.stderr)
        return build.returncode
    run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=20)
    (out/'result.log').write_text(run.stdout+run.stderr, encoding='utf-8')
    print(run.stdout+run.stderr, end='')
    return run.returncode


if __name__ == '__main__':
    raise SystemExit(main())
