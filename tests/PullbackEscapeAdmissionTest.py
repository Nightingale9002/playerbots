#!/usr/bin/env python3
"""Production idle-route gate and geometry; controlled hazard predicate, no native navigation."""
import argparse, json, subprocess, tempfile
from pathlib import Path
from TankPullOrdersTest import extract

ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--output-dir',type=Path);args=ap.parse_args()
root=Path(__file__).resolve().parents[1];out=args.output_dir or Path(tempfile.mkdtemp(prefix='pullback-escape-'));out.mkdir(parents=True,exist_ok=True)
(out/'Common.h').write_text('#pragma once\n#include <cstdint>\nusing uint32=uint32_t;using uint64=uint64_t;\n')
source=(root/'playerbot/PullbackSafety.cpp').read_text()
code='#include "'+(root/'playerbot/TargetRulePolicy.h').as_posix()+'"\n'
code+=r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
struct Player{};
namespace partypos {bool danger=false;bool SafeFromHazards(Player*,float x,float){return !danger||x!=0;}}
namespace G3D {struct Vector3 {float x,y,z;Vector3 operator-(Vector3 b)const{return {x-b.x,y-b.y,z-b.z};}Vector3 operator+(Vector3 b)const{return {x+b.x,y+b.y,z+b.z};}Vector3 operator*(float n)const{return {x*n,y*n,z*n};}float length()const{return std::sqrt(x*x+y*y+z*z);}};}
namespace Movement {using PointsArray=std::vector<G3D::Vector3>;}

constexpr int TYPEID_UNIT = 3;
enum ReactStates { REACT_PASSIVE, REACT_AGGRESSIVE };
enum TotemType { TOTEM_PASSIVE, TOTEM_ACTIVE };

struct Unit
{
    int GetTypeId() const { return TYPEID_UNIT; }
    bool IsInCombat() const { return inCombat; }
    bool inCombat = false;
    ai::targetpolicy::IgnoreMode ignore = ai::targetpolicy::FromStorage(3);
};

struct UnitAI
{
    ReactStates GetReactState() const { return react; }
    bool IsMeleeEnabled() const { return true; }
    bool IsCombatMovement() const { return true; }
    ReactStates react = REACT_PASSIVE;
};

struct Creature : Unit
{
    UnitAI* AI() const { return ai; }
    bool IsTotem() const { return totem; }
    UnitAI* ai = nullptr;
    bool totem = false;
};

struct Totem : Creature
{
    TotemType GetTotemType() const { return type; }
    TotemType type = TOTEM_PASSIVE;
};

struct PossibleAttackTargetsValue
{
    static ai::targetpolicy::IgnoreMode IgnoreModeOf(Unit* unit) { return unit->ignore; }
};
'''
code+='\n#include "'+(root/'playerbot/PullbackSafety.h').as_posix()+'"\nnamespace ai::pullback {\n'
for signature in ('float Distance(Point a, Point b)', 'float ObstacleDistance(', 'bool RouteSafe(', 'bool NeedsAggroClearance('):code+='\n'+extract(source,signature)
code+=r'''
}

void CheckTotemEscape()
{
    using namespace ai::pullback;
    Player bot;
    UnitAI passiveAi;
    Totem nova;
    nova.ai = &passiveAi;
    nova.totem = true;

    Obstacle obstacle;
    obstacle.sourceEntry = 18179;
    obstacle.radius = 21.0f;
    obstacle.points = {{0, 0, 0}};
    Bound(obstacle);
    Movement::PointsArray const escape{{9.4f, 0, 0}, {18, 0, 0}};
    auto admitsEscape = [&](Creature& source)
    {
        std::vector<Obstacle> idle;
        if (!source.IsInCombat() && NeedsAggroClearance(&source))
            idle.push_back(obstacle);
        return Clear({18, 0, 0}, idle) && RouteSafe(&bot, escape, idle, false);
    };

    assert(admitsEscape(nova));

    Creature creature;
    creature.ai = &passiveAi;
    assert(!admitsEscape(creature));

    nova.type = TOTEM_ACTIVE;
    assert(!admitsEscape(nova));
    nova.type = TOTEM_PASSIVE;
    passiveAi.react = REACT_AGGRESSIVE;
    assert(!admitsEscape(nova));

    passiveAi.react = REACT_PASSIVE;
    nova.inCombat = true;
    assert(NeedsAggroClearance(&nova));
    creature.ignore = ai::targetpolicy::FromStorage(512);
    assert(!NeedsAggroClearance(&creature));
    std::puts("PASS 6 totem and ordinary hostile clearance checks");
}

int main(){using namespace ai::pullback;Player p;
Obstacle at;at.radius=1;at.points={{0,0,0}};Obstacle next;next.radius=1;next.points={{4,0,0}};
assert(RouteSafe(&p,{{0,0,0},{3,0,0},{0,0,0},{8,0,0}},{at,next}));
assert(!RouteSafe(&p,{{0,0,0},{4,0,0}},{at,next}));
assert(!RouteSafe(&p,{{-3,0,0},{8,0,0}},{at,next}));
assert(RouteSafe(&p,{{-3,3,0},{8,3,0}},{at,next}));
partypos::danger=true;assert(RouteSafe(&p,{{0,0,0},{8,0,0}},{next},false));
assert(!RouteSafe(&p,{{-3,0,0},{0,0,0}},{},true));
assert(!RouteSafe(&p,{},{}));std::puts("PASS 7 idle/hazard escape admission checks");
partypos::danger=false;CheckTotemEscape();}
'''
cpp=out/'production.cpp';binary=out/'production';cpp.write_text(code)
r=subprocess.run(['g++','-std=c++17','-O1','-g','-no-pie','-fsanitize=address,undefined','-I'+str(out),str(cpp),'-o',str(binary)],capture_output=True,text=True)
if r.returncode:raise RuntimeError(r.stderr)
r=subprocess.run([str(binary)],capture_output=True,text=True);assert r.returncode==0,r.stderr
(out/'REGRESSION.json').write_text(json.dumps(dict(passed=True,scope=__doc__,output=r.stdout),indent=2));print(r.stdout)
