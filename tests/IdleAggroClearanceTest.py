#!/usr/bin/env python3
"""Compile the real idle-aggro admission against explicit unit/AI boundaries."""
from pathlib import Path
import argparse, hashlib, subprocess, tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--out', type=Path)
args = parser.parse_args()
root = Path(__file__).resolve().parents[1]
out = args.out or Path(tempfile.mkdtemp(prefix='idle-aggro-'))
out.mkdir(parents=True, exist_ok=True)
source = (root / 'playerbot/PullbackSafety.cpp').read_text(encoding='utf8')
start = source.index('    bool NeedsAggroClearance(')
end = source.index('{', start) + 1
depth = 1
while depth:
    depth += (source[end] == '{') - (source[end] == '}')
    end += 1
body = source[start:end]
fixture = '''#include <cassert>
#include "playerbot/TargetRulePolicy.h"
using namespace ai;
constexpr int TYPEID_UNIT=1,REACT_PASSIVE=0;
struct UnitAI {int react=1;bool melee=true,move=true;int GetReactState(){return react;}
 bool IsMeleeEnabled(){return melee;}bool IsCombatMovement(){return move;}};
struct Unit {int type=TYPEID_UNIT;bool combat=false;
 targetpolicy::IgnoreMode ignore=targetpolicy::IgnoreMode::None;UnitAI behavior;
 int GetTypeId(){return type;}bool IsInCombat(){return combat;}UnitAI* AI(){return &behavior;}};
using Creature=Unit;
struct PossibleAttackTargetsValue {static targetpolicy::IgnoreMode IgnoreModeOf(Unit* u){return u->ignore;}};
''' + body + '''
int main(){Unit u;assert(NeedsAggroClearance(&u));
u.ignore=targetpolicy::IgnoreMode::Add;assert(!NeedsAggroClearance(&u));
u.combat=true;assert(NeedsAggroClearance(&u));
u.combat=false;u.ignore=targetpolicy::IgnoreMode::Engage;assert(NeedsAggroClearance(&u));
u.ignore=targetpolicy::FromStorage(320);assert(NeedsAggroClearance(&u));
u.ignore=targetpolicy::FromStorage(832);assert(!NeedsAggroClearance(&u));
u.combat=true;assert(NeedsAggroClearance(&u));
u.combat=false;u.type=2;assert(NeedsAggroClearance(&u));
assert(!NeedsAggroClearance(nullptr));}
'''
(out / 'boundary.cpp').write_text(fixture, encoding='utf8')
subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-I'+str(root),
                str(out/'boundary.cpp'),'-o',str(out/'boundary')], check=True)
subprocess.run([str(out/'boundary')], check=True)
print('PASS: 9 idle/add/engage/active/CC/player/null boundary checks; body SHA256=' +
      hashlib.sha256(body.encode()).hexdigest())
