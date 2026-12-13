#!/usr/bin/env python3
"""Compile production arcane upkeep/cast code against explicit clock and spell stubs."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--source', type=Path)
parser.add_argument('--output-dir', type=Path)
args = parser.parse_args()
module = Path(__file__).resolve().parents[1]
source = (args.source or module / 'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8')
out = args.output_dir or Path(tempfile.mkdtemp(prefix='arcane-tail-'))
out.mkdir(parents=True, exist_ok=True)

def block(start, end):
    begin = source.index(start)
    return source[begin:source.index(end, begin)]

cast = block('    bool CastChecked(', '    bool TryCast(')
maintain = block('    ai::dpsfsm::TickResult TickArcaneMaintain(',
                 '    ai::dpsfsm::TickResult TickArcaneFsm(')
budget = block('    int ArcaneFrostBudgetMs(', '    // [2026-10-31') if '    int ArcaneFrostBudgetMs(' in source else ''
cast = cast.replace('time(nullptr)', 'testClockMs / 1000')
stub = r'''
#include <algorithm>
#include <cstdint>
#include <ctime>
#include <initializer_list>
#include <iostream>
#include <map>
#include <string>
using uint32 = uint32_t; using uint8 = uint8_t; using int32 = int32_t;
namespace ai { namespace dpsfsm { enum class TickResult { Acted, Hold, Decline };
bool IsForbiddenRankOneHeal(uint32) { return false; }
template<class... T> void FaceForCombat(T...) {} } }
using ai::dpsfsm::TickResult;
namespace dpsfsm = ai::dpsfsm;
uint32 const kArcaneBlastDebuff=36032;
enum SpellCastResult { SPELL_CAST_OK, SPELL_FAILED_DONT_REPORT, SPELL_FAILED_TARGET_FRIENDLY,
 SPELL_FAILED_TARGET_ENEMY, SPELL_FAILED_IMMUNE, SPELL_FAILED_NO_POWER,
 SPELL_FAILED_OUT_OF_RANGE, SPELL_FAILED_LINE_OF_SIGHT, SPELL_FAILED_NOT_READY, SPELL_FAILED_SILENCED };
enum { CLASS_MAGE=8, SPELLMOD_GLOBAL_COOLDOWN=1, SPELL_DAMAGE_CLASS_MELEE=2,
 SPELL_DAMAGE_CLASS_RANGED=3, SPELL_ATTR_USES_RANGED_SLOT=1, SPELL_ATTR_IS_ABILITY=2,
 UNIT_MOD_CAST_SPEED=1, UNIT_STAT_CHASE=1, UNIT_STAT_FOLLOW=2, UNIT_STAT_CHASE_MOVE=4,
 UNIT_STAT_FOLLOW_MOVE=8, UNIT_STAND_STATE_STAND=0, TRIGGERED_NONE=0 };
int testClockMs=20100, frostMs=2500, blastMs=1500, issued=0, checked=0;
bool ready=true, skillIssued=false;
SpellCastResult preflight=SPELL_CAST_OK;
std::string selected;
struct Config { uint32 reactDelay=50; } sPlayerbotAIConfig;
struct World { uint32 diff=50; uint32 GetAverageDiff() { return diff; } } sWorld;
struct WorldTimer { static uint32 getMSTime() { return testClockMs; }
 static uint32 getMSTimeDiff(uint32 a,uint32 b) { return b-a; } };
struct Log { template<class... T> void outError(T...) {} } sLog;
struct SpellEntry {
 int32 StartRecoveryTime=1500; uint32 StartRecoveryCategory=133; int DmgClass=0;
 uint32 flags=0;
 bool HasAttribute(uint32 flag) const { return flags & flag; }
};
SpellEntry entry;
struct Facade { SpellEntry const* LookupSpellInfo(uint32 id) { return id ? &entry : nullptr; } } sServerFacade;
struct SpellAuraHolder { int remain=0; int GetAuraDuration() { return remain; } };
struct Unit { int GetObjectGuid() { return 42; } };
struct Motion { void Clear(bool) {} };
struct Player : Unit {
 int stacks=3; float haste=1; int32 gcdMod=0; SpellAuraHolder aura; Motion motion;
 SpellAuraHolder* GetSpellAuraHolder(uint32) { return stacks ? &aura : nullptr; }
 int GetAuraCount(uint32) { return stacks; }
 bool HasSpell(uint32) { return true; }
 char const* GetName() { return "fixture"; }
 int getClass() { return CLASS_MAGE; }
 float GetPositionX() { return 0; } float GetPositionY() { return 0; } float GetPositionZ() { return 0; }
 Motion* GetMotionMaster() { return &motion; }
 void clearUnitState(uint32) {} bool IsStandState() { return true; }
 void SetStandState(int) {} bool IsFalling() { return false; }
 float GetFloatValue(int) { return haste; }
 void ApplySpellMod(uint32,int,int32& value,bool) { value+=gcdMod; }
};
struct BotMem {
 int planId=2, planStep=0, planTarget=42; bool arc33Stacking=false; uint8 arc33FrostCount=2;
 char arcBranch='?'; char const* holdIntent=nullptr;
 std::map<uint32,time_t> failUntil, lastOk; uint32 curatorBurstLogAt=0;
 uint32 castCount=0,lastCastId=0,tankThreatSequence=0; bool castThisTick=false;
};
struct Snapshot { bool casting=false; Unit* target=nullptr; Player* bot=nullptr; float power=40; void* damageSpellFailures=nullptr; };
struct PlayerbotAI {
 bool SkillIssuedThisTick() { return skillIssued; }
 bool CanCastSpell(uint32,Unit*,int,bool,void*,bool,bool,bool,SpellCastResult* result) {
   ++checked; *result=preflight; return preflight==SPELL_CAST_OK;
 }
 bool CastSpell(uint32,Unit*) { return false; }
 void StopMoving() {} bool IsJumping() { return false; }
 static bool IsTank(Player*) { return false; }
 static void RecordSpellCast(int,uint32) {}
};
bool EncounterBurstHeld(BotMem*,Snapshot&,char const*) { return false; }
bool NoGcd(char const*) { return false; }
bool Ready(Player*,uint32) { return ready; }
bool MageAreaSafe(PlayerbotAI*,Player*,uint32,float,float,float) { return true; }
void RecordDamageSpellFailure(Snapshot&, Unit*, SpellEntry const*, SpellCastResult) {}
namespace ai { namespace bossburst { bool AllowCast(Player*,SpellEntry const*,void*,Unit*) { return true; } } }
namespace kaelthas { bool MovingForCast(Player*) { return false; } }
int GetSpellCastTime(SpellEntry const*,Player*) { return 2500; }
bool IsChanneledSpell(SpellEntry const*) { return false; }
bool IsPositiveSpell(uint32) { return false; }
bool IsNextMeleeSwingSpell(SpellEntry const*) { return false; }
uint32 SpellId(PlayerbotAI*,Player*,BotMem*,char const* name,bool=false) {
 return std::string(name)=="arcane blast" ? 1 : 2;
}
double TP(BotMem*,char const*,double fallback) { return fallback; }
SpellCastResult FsmCast(Player*,char const*,Unit*,uint32 id,uint32) {
 ++issued; selected=id==1 ? "arcane blast" : "frostbolt"; return SPELL_CAST_OK;
}
int CastMsWithMod(PlayerbotAI*,BotMem*,Snapshot&,char const* name,int) {
 return std::string(name)=="arcane blast" ? blastMs : frostMs;
}
TickResult FsmResult(bool ok) { return ok ? TickResult::Acted : TickResult::Decline; }
TickResult HoldWait(BotMem* m,char const* why) { m->holdIntent=why; return TickResult::Hold; }
bool GcdActive(Player*,uint32) { return false; }
'''
helpers = r'''
bool TryCast(PlayerbotAI* ai,BotMem* m,Snapshot& s,char const* name,Unit* target) {
 return CastChecked(ai,m,s,name,target);
}
bool CastFirst(PlayerbotAI* ai,BotMem* m,Snapshot& s,std::initializer_list<char const*> names) {
 for (char const* name:names) if (TryCast(ai,m,s,name,s.target)) return true;
 return false;
}
'''
tests = r'''
unsigned checks=0, failures=0;
void check(bool ok,char const* name) { ++checks; if (!ok) { ++failures; std::cout << "FAIL " << name << '\n'; } }
void reset() {
 testClockMs=20100; frostMs=2500; blastMs=1500; issued=checked=0;
 ready=true; skillIssued=false; preflight=SPELL_CAST_OK; selected.clear();
 sPlayerbotAIConfig.reactDelay=50; sWorld.diff=50; entry=SpellEntry{};
}
int main() {
 Player bot; Unit target; PlayerbotAI ai; Snapshot s{false,&target,&bot,40};
 for (int remain:{1,700,1499,1500}) {
   reset(); BotMem m; bot=Player{}; bot.aura.remain=remain;
   check(TickArcaneMaintain(&ai,&m,s)==TickResult::Acted && selected=="arcane blast","tail blast wins");
 }
 for (int remain:{2500,2600,2700}) {
   reset(); BotMem m; bot=Player{}; bot.aura.remain=remain;
   check(TickArcaneMaintain(&ai,&m,s)==TickResult::Hold && issued==0,"reserve filler decision margin");
   testClockMs+=remain-1400; bot.aura.remain=1400;
   check(TickArcaneMaintain(&ai,&m,s)==TickResult::Acted && selected=="arcane blast","reserved window stays usable");
 }
 {
   reset(); BotMem m; bot=Player{}; bot.aura.remain=2701;
   check(TickArcaneMaintain(&ai,&m,s)==TickResult::Acted && selected=="frostbolt","filler with spare margin remains usable");
 }
 {
   reset(); BotMem m; bot=Player{}; bot.aura.remain=2900; sWorld.diff=300; sPlayerbotAIConfig.reactDelay=100;
   check(TickArcaneMaintain(&ai,&m,s)==TickResult::Hold && issued==0,"include observed world/reaction delay");
 }
 {
   reset(); BotMem m; bot=Player{}; bot.aura.remain=1600; frostMs=0;
   check(TickArcaneMaintain(&ai,&m,s)==TickResult::Hold && issued==0,"instant filler still occupies GCD");
 }
 {
   reset(); BotMem m; bot=Player{}; bot.haste=.5f; frostMs=0; blastMs=750; bot.aura.remain=1200;
   check(TickArcaneMaintain(&ai,&m,s)==TickResult::Hold && issued==0,"haste GCD floor still reserves margin");
 }
 {
   reset(); BotMem m; bot=Player{}; bot.aura.remain=1201; bot.haste=.5f; frostMs=0; blastMs=750;
   check(TickArcaneMaintain(&ai,&m,s)==TickResult::Acted && selected=="frostbolt","hasted filler not over-reserved");
 }
 for (SpellCastResult failure:{SPELL_FAILED_OUT_OF_RANGE,SPELL_FAILED_LINE_OF_SIGHT,SPELL_FAILED_NO_POWER,SPELL_FAILED_NOT_READY}) {
   reset(); BotMem m; bot=Player{}; bot.aura.remain=700; preflight=failure;
   check(TickArcaneMaintain(&ai,&m,s)==TickResult::Hold && issued==0,"native rejection still wins in tail");
   testClockMs+=100; bot.aura.remain=600; preflight=SPELL_CAST_OK;
   check(TickArcaneMaintain(&ai,&m,s)==TickResult::Acted && issued==1,"retry recovered tail without whole-second backoff");
 }
 {
   reset(); BotMem m; bot=Player{}; bot.aura.remain=700; m.failUntil[1]=22;
   check(TickArcaneMaintain(&ai,&m,s)==TickResult::Acted && issued==1,"stale earlier backoff cannot eat tail");
 }
 for (bool nativeReady:{false,true}) {
   reset(); BotMem m; bot=Player{}; bot.aura.remain=700; ready=nativeReady;
   if (nativeReady) preflight=SPELL_FAILED_SILENCED;
   check(TickArcaneMaintain(&ai,&m,s)==TickResult::Hold && issued==0,"live cooldown/silence remains blocking");
 }
 for (int mode:{0,1}) {
   reset(); BotMem m; bot=Player{}; bot.aura.remain=mode ? 700 : 7800;
   bot.stacks=mode ? 3 : 2; s.power=mode ? 80 : 40; m.failUntil[1]=22;
   (void)TickArcaneMaintain(&ai,&m,s);
   check(issued==0 && checked==0,"ordinary stacking/burn retry cache preserved");
   s.power=40;
 }
 {
   reset(); BotMem m; bot=Player{}; bot.aura.remain=8000; m.arc33FrostCount=3;
   check(TickArcaneMaintain(&ai,&m,s)==TickResult::Hold && issued==0,"three-frostbolt limit preserved");
   bot.aura.remain=1400;
   check(TickArcaneMaintain(&ai,&m,s)==TickResult::Acted && selected=="arcane blast","limit never blocks tail");
 }
 std::cout << "checks=" << checks << " failures=" << failures << '\n';
 return failures ? 1 : 0;
}
'''
cpp = out / 'arcane_tail.cpp'
cpp.write_text(stub + cast + helpers + budget + maintain + tests)
exe = out / 'arcane_tail'
subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
                '-fsanitize=undefined', '-g', str(cpp), '-o', str(exe)], check=True)
result = subprocess.run([str(exe)], text=True, capture_output=True)
(out / 'result.log').write_text(result.stdout + result.stderr)
(out / 'result.json').write_text(json.dumps({'exit_code': result.returncode, 'source': str(args.source or module / 'playerbot/strategy/DpsFsm.cpp'), 'scope': 'production functions with fake units/spells/clock, not a full server or game test'}, indent=2))
print(result.stdout, end='')
print(result.stderr, end='')
raise SystemExit(result.returncode)
