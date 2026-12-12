#!/usr/bin/env python3
"""Check real stationary-target admission and Omor ring geometry offline.

Unit status is a double; the predicate and ring policies are production code.
This does not execute navigation or a native Boss fight.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
from FsmDispatchTest import extract_function


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='ramparts-movement-'))
    output.mkdir(parents=True, exist_ok=True)
    predicate = extract_function((root/'playerbot/strategy/DpsFsm.cpp').read_text('utf-8-sig'),
                                 '    static bool TargetCannotMove(')
    code = r'''
#include <cassert>
#include <cstdint>
#include <iostream>
using uint8=std::uint8_t;
using uint32=std::uint32_t;
#include "playerbot/EncounterSpreadPolicy.h"
#include "playerbot/SlotDistribution.h"
enum {UNIT_STAT_ROOT=1,UNIT_STAT_STUNNED=2,UNIT_STAT_NO_COMBAT_MOVEMENT=4,MOVE_RUN=0};
struct Unit {
    bool root=false,stun=false,controlled=false;
    unsigned state=0;float speed=7;
    bool IsRooted(){return root;}bool IsStunned(){return stun;}
    bool IsCrowdControlled(){return controlled;}
    bool hasUnitState(unsigned mask){return state&mask;}
    float GetSpeed(int){return speed;}
};
@PREDICATE@
int main(){
    Unit ordinary;
    assert(!TargetCannotMove(nullptr));
    assert(!TargetCannotMove(&ordinary));
    Unit omor;omor.state=UNIT_STAT_NO_COMBAT_MOVEMENT;
    assert(TargetCannotMove(&omor)); // Script disables chase, but leaves normal speed.
    omor.state=0;assert(!TargetCannotMove(&omor));
    for(unsigned flag:{UNIT_STAT_ROOT,UNIT_STAT_STUNNED}){
        Unit unit;unit.state=flag;assert(TargetCannotMove(&unit));
    }
    Unit rooted;rooted.root=true;assert(TargetCannotMove(&rooted));
    Unit stunned;stunned.stun=true;assert(TargetCannotMove(&stunned));
    Unit controlled;controlled.controlled=true;assert(TargetCannotMove(&controlled));
    Unit slow;slow.speed=0;assert(TargetCannotMove(&slow));
    using namespace ai::spread;
    LayoutPolicy const policy=EncounterLayout(543,17308);
    assert(policy.slotFirst && policy.unified && policy.IsInner(0) && policy.IsInner(1));
    assert(!policy.IsInner(2) && !policy.IsInner(3) && !policy.IsInner(4));
    assert(policy.controlledRoleMask==31 && policy.maxOccupants==1);
    Point center{};
    auto const seats=RingSeats(center,policy.outerRadius,policy.outerSlots,policy.outerAnchorRad);
    assert(seats.size()>=4); // One tank and four backline members fit.
    for(unsigned i=0;i<seats.size();++i)
        for(unsigned j=i+1;j<seats.size();++j){
            float const gap=Distance(seats[i],seats[j]);
            assert(gap>15+1.5f+0.75f); // Aura radius, ally reach and shared margin.
            assert(gap+0.5f<40);       // One healer can cover every outer point.
        }
    std::vector<std::pair<unsigned,Point>> members;
    for(unsigned guid=1;guid<=seats.size();++guid)members.push_back({guid,center});
    auto full=AssignSeats(members,seats,policy.maxOccupants);
    assert(full.overflow==0 && full.seats.size()==members.size());
    members.push_back({100,center});
    assert(AssignSeats(members,seats,policy.maxOccupants).overflow==1);
    LayoutPolicy const maiden=EncounterLayout(532,16457);
    assert(maiden.innerCapacity==3 && maiden.outerSlots==8 && maiden.maxOccupants==2);
    std::cout<<"Stationary approach and Omor mixed-role ring checks passed\n";
}
'''.replace('@PREDICATE@', predicate)
    source = output/'fixture.cpp'
    source.write_text(code, 'utf-8')
    binary = output/'test'
    subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-Wno-missing-field-initializers','-O1','-g',
                    '-fsanitize=address,undefined','-fno-pie','-no-pie',
                    '-I',str(root),str(source),'-o',str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
    (output/'REGRESSION.json').write_text(json.dumps({
        'passed':True,'predicate_sha256':hashlib.sha256(predicate.encode()).hexdigest(),
        'scope':'Production stationary predicate and ring geometry; mocked Unit status, no navigation.'
    },indent=2),'utf-8')


if __name__ == '__main__':
    main()
