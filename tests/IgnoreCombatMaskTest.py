#!/usr/bin/env python3
"""Compile the production ignore policy and extracted idle-target admission in WSL."""
from pathlib import Path
import argparse
import hashlib
import json
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--policy', type=Path, help='TargetRulePolicy.h override for negative controls')
parser.add_argument('--output-dir', type=Path, help='Keep generated source, binary and logs')
args = parser.parse_args()
root = Path(__file__).resolve().parents[1]
policy = (args.policy or root / 'playerbot/TargetRulePolicy.h').read_bytes()
source = (root / 'playerbot/strategy/values/PossibleAttackTargetsValue.cpp').read_text(encoding='utf-8-sig')
begin = source.index('bool PossibleAttackTargetsValue::AllowsIdleTarget(')
opening = source.index('{', begin)
depth = 1
end = opening + 1
while depth:
    depth += (source[end] == '{') - (source[end] == '}')
    end += 1
body = source[begin:end]
fixture = r'''
#include <cstdlib>
#include <iostream>
#include "playerbot/TargetRulePolicy.h"
using namespace ai;
constexpr int TYPEID_UNIT=1;
struct Combat {bool evade=false; bool IsInEvadeMode(){return evade;}};
struct Unit {
    int type=TYPEID_UNIT; bool combat=false,alive=true,world=true,map=true,attackable=true;
    Combat state; targetpolicy::IgnoreMode ignore=targetpolicy::IgnoreMode::None;
    int GetTypeId(){return type;} bool IsInCombat(){return combat;}
    bool IsAlive(){return alive;} bool IsInWorld(){return world;}
    bool IsInMap(Unit*){return map;} bool CanAttack(Unit* u){return u->attackable;}
    Combat& GetCombatManager(){return state;}
};
using Player=Unit;
struct PossibleAttackTargetsValue {
    static targetpolicy::IgnoreMode IgnoreModeOf(Unit* u){return u->ignore;}
    static bool AllowsIdleTarget(Unit*,Player*);
};
namespace akilzon {
 bool scheduled=false;
 bool GauntletPermitsPull(Player*,Unit*) { return scheduled; }
}
'''
checks = r'''
unsigned assertions=0;
void check(bool condition,char const* expression,int line){
 ++assertions;if(!condition){std::cerr<<"FAIL line="<<line<<" "<<expression<<'\n';std::exit(1);}
}
#define CHECK(condition) check((condition),#condition,__LINE__)
int main(){
 using namespace targetpolicy;
 CHECK(ParseIgnore("engage")==8 && ParseIgnore("flee")==16);
 CHECK(ParseIgnore("add")==512 && ParseIgnore("combat")==-1);
 CHECK(ParseIgnore("interrupt")==32 && ParseIgnore("decur")==64);
 CHECK(ParseIgnore("tank")==1 && ParseIgnore("t")==-1 && ParseIgnore("dps")==2 && ParseIgnore("all")==3 && ParseIgnore("threat")==4);
 CHECK(ParseIgnore("aoe")==128 && unsigned(IgnoreMode::Aoe)==128);
 CHECK(ParseIgnore("cc")==256 && unsigned(IgnoreMode::Control)==256);
 for(unsigned mask=0;mask<1024;++mask){
   auto mode=IgnoreMode(mask);
   CHECK(ValidIgnore(mask)); CHECK(ParseIgnore(std::to_string(mask))==int(mask));
   CHECK(unsigned(FromStorage(ToStorage(mode)))==mask);
   CHECK(ToStorage(FromStorage(mask))==mask);
   CHECK(ToStorage(mode)==(mask^((mask&2)?1U:0U)));
   CHECK((ToStorage(mode)&~3U)==(mask&~3U));
   CHECK(Allows(mode,true)==((mask&1)==0));
   CHECK(Allows(mode,false)==((mask&2)==0));
   CHECK(IgnoresAll(mode)==((mask&3)==3));
   CHECK(IgnoresThreat(mode)==bool(mask&4));
   CHECK(IgnoresEngage(mode)==bool(mask&8));
   CHECK(IgnoresFlee(mode)==bool(mask&16));
   CHECK(IgnoresInterrupt(mode)==bool(mask&32));
   CHECK(IgnoresDecur(mode)==bool(mask&64));
   CHECK(IgnoresAoe(mode)==bool(mask&128));
   CHECK(IgnoresControl(mode)==bool(mask&256));
   CHECK(IgnoresAdd(mode)==bool(mask&512));
   Unit target; Player bot; bot.combat=true; target.ignore=mode;
   CHECK(PossibleAttackTargetsValue::AllowsIdleTarget(&target,&bot)==bool(mask&8));
 }
 for(auto arg:{"1024","1999","-1","1x","","008","combatx","fleex","interruptx","decurx","aoex","ccx"}) CHECK(ParseIgnore(arg)==-1);
 CHECK(ValidIgnore(256)&&ValidIgnore(1023)&&!ValidIgnore(1024));
 CHECK(IgnoresControl(FromStorage(320))&&IgnoresDecur(FromStorage(320))
    &&!IgnoresInterrupt(FromStorage(320))&&!IgnoresAoe(FromStorage(320)));
 CHECK(ToStorage(FromStorage(320))==320);
 Unit target; Player bot; bot.combat=true; target.ignore=IgnoreMode::Add;
 CHECK(!PossibleAttackTargetsValue::AllowsIdleTarget(&target,&bot));
 target.ignore=IgnoreMode::Engage;
 auto allow=[&](){return PossibleAttackTargetsValue::AllowsIdleTarget(&target,&bot);};
 CHECK(allow()); bot.combat=false; CHECK(!allow()); bot.combat=true;
 target.combat=true; CHECK(!allow()); target.combat=false;
 target.alive=false; CHECK(!allow()); target.alive=true;
 target.world=false; CHECK(!allow()); target.world=true;
 target.map=false; CHECK(!allow()); target.map=true;
 target.attackable=false; CHECK(!allow()); target.attackable=true;
 target.state.evade=true; CHECK(!allow()); target.state.evade=false;
 target.type=2; CHECK(!allow()); target.type=TYPEID_UNIT;
 bot.alive=false; CHECK(!allow()); bot.alive=true;
 bot.world=false; CHECK(!allow()); bot.world=true;
 CHECK(!PossibleAttackTargetsValue::AllowsIdleTarget(nullptr,&bot));
 CHECK(!PossibleAttackTargetsValue::AllowsIdleTarget(&target,nullptr));
 std::cout<<"PASS: assertions="<<assertions<<" ignore 0..1023 parsing/storage/role/threat/engage/flee/interrupt/decur/aoe/cc/add independence and idle admission guards\n";
}
'''
with tempfile.TemporaryDirectory(prefix='ignore_combat_') as directory:
    output = args.output_dir or Path(directory)
    output.mkdir(parents=True, exist_ok=True)
    headers = output / 'headers'
    (headers / 'playerbot').mkdir(parents=True, exist_ok=True)
    (headers / 'playerbot/TargetRulePolicy.h').write_bytes(policy)
    cpp, exe = output / 'test.cpp', output / 'test'
    cpp.write_text(fixture + body + checks, encoding='utf-8')
    (output / 'source_manifest.json').write_text(json.dumps([
        {'file': 'playerbot/strategy/values/PossibleAttackTargetsValue.cpp', 'symbol': 'AllowsIdleTarget',
         'sha256': hashlib.sha256(body.encode()).hexdigest()},
        {'file': 'playerbot/TargetRulePolicy.h', 'symbol': 'whole included header',
         'sha256': hashlib.sha256(policy).hexdigest()}
    ], indent=2), encoding='utf-8')
    print('AllowsIdleTarget SHA256=' + hashlib.sha256(body.encode()).hexdigest(), flush=True)
    print('TargetRulePolicy.h SHA256=' + hashlib.sha256(policy).hexdigest(), flush=True)
    build = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
        '-I', str(headers), '-I', str(root), str(cpp), '-o', str(exe)], capture_output=True, text=True)
    (output / 'compile.log').write_text(build.stdout + build.stderr, encoding='utf-8')
    print(build.stdout + build.stderr, end='')
    build.check_returncode()
    result = subprocess.run([str(exe)], capture_output=True, text=True)
    (output / 'result.log').write_text(result.stdout + result.stderr, encoding='utf-8')
    print(result.stdout + result.stderr, end='')
    result.check_returncode()
