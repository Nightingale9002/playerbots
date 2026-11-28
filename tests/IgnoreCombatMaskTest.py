#!/usr/bin/env python3
"""Compile the production ignore policy and extracted idle-target admission in WSL."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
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
#include <cassert>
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
'''
checks = r'''
int main(){
 using namespace targetpolicy;
 assert(ParseIgnore("combat")==8 && ParseIgnore("flee")==16);
 assert(ParseIgnore("interrupt")==32 && ParseIgnore("decur")==64);
 assert(ParseIgnore("t")==1 && ParseIgnore("dps")==2 && ParseIgnore("all")==3 && ParseIgnore("threat")==4);
 for(unsigned mask=0;mask<128;++mask){
   auto mode=IgnoreMode(mask);
   assert(ValidIgnore(mask)); assert(ParseIgnore(std::to_string(mask))==int(mask));
   assert(unsigned(FromStorage(ToStorage(mode)))==mask);
   assert(Allows(mode,true)==((mask&1)==0));
   assert(Allows(mode,false)==((mask&2)==0));
   assert(IgnoresThreat(mode)==bool(mask&4));
   assert(IgnoresFlee(mode)==bool(mask&16));
   assert(IgnoresInterrupt(mode)==bool(mask&32));
   assert(IgnoresDecur(mode)==bool(mask&64));
   Unit target; Player bot; bot.combat=true; target.ignore=mode;
   assert(PossibleAttackTargetsValue::AllowsIdleTarget(&target,&bot)==bool(mask&8));
 }
 for(auto arg:{"128","999","-1","1x","","008","combatx","fleex","interruptx","decurx"}) assert(ParseIgnore(arg)==-1);
 assert(!ValidIgnore(128));
 Unit target; Player bot; bot.combat=true; target.ignore=IgnoreMode::Combat;
 auto allow=[&](){return PossibleAttackTargetsValue::AllowsIdleTarget(&target,&bot);};
 assert(allow()); bot.combat=false; assert(!allow()); bot.combat=true;
 target.combat=true; assert(!allow()); target.combat=false;
 target.alive=false; assert(!allow()); target.alive=true;
 target.world=false; assert(!allow()); target.world=true;
 target.map=false; assert(!allow()); target.map=true;
 target.attackable=false; assert(!allow()); target.attackable=true;
 target.state.evade=true; assert(!allow()); target.state.evade=false;
 target.type=2; assert(!allow()); target.type=TYPEID_UNIT;
 bot.alive=false; assert(!allow()); bot.alive=true;
 bot.world=false; assert(!allow()); bot.world=true;
 assert(!PossibleAttackTargetsValue::AllowsIdleTarget(nullptr,&bot));
 assert(!PossibleAttackTargetsValue::AllowsIdleTarget(&target,nullptr));
 std::cout<<"PASS: ignore 0..127 parsing/storage/role/threat/flee/interrupt/decur independence and idle admission guards\n";
}
'''
with tempfile.TemporaryDirectory(prefix='ignore_combat_') as directory:
    cpp = Path(directory) / 'test.cpp'
    exe = Path(directory) / 'test'
    cpp.write_text(fixture + body + checks, encoding='utf-8')
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-I', str(root), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
