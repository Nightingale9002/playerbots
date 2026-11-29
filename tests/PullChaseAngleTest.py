#!/usr/bin/env python3
"""Exercise the pull call and native chase destination with geometry doubles.

This covers angle semantics and native combat-mode reuse/target checks,
not real navigation, collision, movement updates or creature evade.
"""
import argparse
from pathlib import Path
import re
import subprocess
import tempfile


def extract(source, marker):
    start = source.index(marker)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--legacy-angle', action='store_true', help='Run the old call as a negative control.')
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    core = module.parents[2]
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='pull-chase-angle-'))
    out.mkdir(parents=True, exist_ok=True)
    actions = (module / 'playerbot/strategy/actions/PullActions.cpp').read_text(encoding='utf-8-sig')
    native = (core / 'src/game/MotionGenerators/TargetedMovementGenerator.cpp').read_text(encoding='utf-8-sig')
    reach = extract(actions, 'bool ReachPullAction::Execute(')
    call = re.search(r'motion\.MoveChase\(target, chaseGap, [^;]+;', reach).group()
    if args.legacy_angle:
        call = 'motion.MoveChase(target, chaseGap, bot->GetAngle(target));'
    location = extract(native, 'bool ChaseMovementGenerator::_getLocation(')
    motion_source = (core / 'src/game/MotionGenerators/MotionMaster.cpp').read_text(encoding='utf-8-sig')
    chase_header = (core / 'src/game/MotionGenerators/TargetedMovementGenerator.h').read_text(encoding='utf-8-sig')
    mode_getter = extract(chase_header, 'bool IsCombat() const')
    move_chase = extract(motion_source, 'void MotionMaster::MoveChase(')
    lost_target = extract(native, 'bool ChaseMovementGenerator::_lostTarget(')
    cpp = r'''
#include <cmath>
#include <iostream>
constexpr float pi=3.14159265358979323846f;
namespace CoreMode {
constexpr int CHASE_MOTION_TYPE=1;
struct Unit {Unit* victim=nullptr;Unit* GetVictim()const{return victim;}};
struct ChaseMovementGenerator {
    Unit* target;float distance,angle;bool m_combat;int delays=0;
    ChaseMovementGenerator(Unit& u,float d,float a,bool,bool,bool combat):target(&u),distance(d),angle(a),m_combat(combat){}
    // INSERT_MODE_GETTER
    Unit* GetCurrentTarget()const{return target;}
    void SetOffsetAndAngle(float d,float a,bool){distance=d;angle=a;}
    void SetNewTarget(Unit& u){target=&u;}void AddDelay(){++delays;}
    bool _lostTarget(Unit&)const;
};
struct MotionMaster {
    Unit* m_owner;ChaseMovementGenerator* current=nullptr;bool allowed=true;int mutations=0,adoptions=0;
    explicit MotionMaster(Unit* owner):m_owner(owner){}~MotionMaster(){delete current;}
    bool CanChangeMovement()const{return allowed;}
    int GetCurrentMovementGeneratorType()const{return current?CHASE_MOTION_TYPE:0;}
    ChaseMovementGenerator* top(){return current;}
    void AdoptBotSpline(){++adoptions;}
    void Mutate(ChaseMovementGenerator* next){delete current;current=next;++mutations;}
    void MoveChase(Unit*,float=0,float=0,bool=false,bool=false,bool=true,bool=false);
};
#define DEBUG_FILTER_LOG(...) ((void)0)
// INSERT_MOVE_CHASE
// INSERT_LOST_TARGET
#undef DEBUG_FILTER_LOG
template<class Check>void TestChaseMode(Check check) {
    Unit owner,target,other;MotionMaster motion(&owner);
    motion.MoveChase(&target,10,0,false,false,false);
    check(motion.mutations==1&&!motion.current->IsCombat()&&!motion.current->_lostTarget(owner),
        "noncombat opening retains its target without a native victim");
    motion.MoveChase(&other,8,1,false,false,false,true);
    check(motion.mutations==1&&motion.adoptions==1&&motion.current->GetCurrentTarget()==&other&&motion.current->delays==1,
        "same chase mode reuses the generator without restarting movement");
    motion.MoveChase(&other,8,1,false,false,true);
    check(motion.mutations==2&&motion.current->IsCombat()&&motion.current->_lostTarget(owner),
        "switch to combat mode replaces the noncombat generator and retains native victim checks");
    owner.victim=&other;check(!motion.current->_lostTarget(owner),"combat chase accepts its actual native victim");
    owner.victim=nullptr;motion.MoveChase(&other,8,1,false,false,false);
    check(motion.mutations==3&&!motion.current->IsCombat()&&!motion.current->_lostTarget(owner),
        "existing combat chase switches to an opening chase with no native victim");
    motion.MoveChase(&other,8,1,false,false,false);
    check(motion.mutations==3&&motion.adoptions==2,"repeated opening tick does not rebuild the replacement chase");
    motion.allowed=false;motion.MoveChase(&target,8,1,false,false,true);
    check(motion.mutations==3&&!motion.current->IsCombat(),"movement ownership gate still refuses chase mode changes");
}
}

struct Unit {
    float x=0,y=0,z=0,orientation=0;Unit* victim=nullptr;
    Unit* GetVictim()const{return victim;}
    float GetAngle(Unit const* other)const{return std::atan2(other->y-y,other->x-x);}
    float GetOrientation()const{return orientation;}
    void GetPosition(float& a,float& b,float& c)const{a=x;b=y;c=z;}
    float GetPositionX()const{return x;}float GetPositionY()const{return y;}float GetPositionZ()const{return z;}
    float GetObjectBoundingRadius()const{return 0;}
    void GetNearPoint(Unit*,float& a,float& b,float& c,float,float distance,float angle)const
    {a=x+distance*std::cos(angle);b=y+distance*std::sin(angle);c=z;}
};
struct TargetRef {
    Unit* unit=nullptr;bool isValid()const{return unit!=nullptr;}
    Unit* operator->()const{return unit;}Unit* getTarget()const{return unit;}
};
bool ProjectAirborneChasePoint(Unit const&,Unit const&,float,float,float&){return false;}
#define PFDBG_MSG(...) ((void)0)
struct ChaseMovementGenerator {
    TargetRef i_target;float i_angle=0,i_offset=0;
    float GetDynamicTargetDistance(Unit&,bool)const{return i_offset;}
    bool _getLocation(Unit&,float&,float&,float&)const;
};
// INSERT_LOCATION
struct Capture {
    float angle=0,gap=0;
    void MoveChase(Unit*,float distance,float relativeAngle,bool=false,bool=false,bool=true){gap=distance;angle=relativeAngle;}
};
bool pull(Unit* bot,Unit* target,float& x,float& y,float& z) {
    Capture motion;float const chaseGap=10;
    // INSERT_CALL
    ChaseMovementGenerator chase{{target},motion.angle,motion.gap};
    return chase._getLocation(*bot,x,y,z);
}
int main() {
    int checks=0,failures=0;
    auto check=[&](bool ok,char const* message){++checks;if(!ok){++failures;if(failures<=5)std::cout<<"FAIL "<<message<<'\n';}};
    CoreMode::TestChaseMode(check);
    for(int bearing=0;bearing<16;++bearing)for(int facing=0;facing<16;++facing) {
        float const direction=bearing*pi/8;
        Unit bot,target;bot.x=40*std::cos(direction);bot.y=40*std::sin(direction);
        target.orientation=facing*pi/8;float x=0,y=0,z=0;
        check(pull(&bot,&target,x,y,z),"valid target produces a destination");
        check(std::hypot(x-10*std::cos(direction),y-10*std::sin(direction))<0.0001f,
            "pull approaches on the bot's near side regardless of target facing");
        // A wall immediately behind the target leaves the near-side ring usable.
        check(x*std::cos(direction)+y*std::sin(direction)>9.999f,
            "near-side cast point stays on the reachable side of the target wall");
    }
    Unit bot,target;bot.x=40;target.orientation=pi/2;
    ChaseMovementGenerator explicitSide{{&target},pi/2,10};float x=0,y=0,z=0;
    explicitSide._getLocation(bot,x,y,z);
    check(std::fabs(x+10)<0.0001f&&std::fabs(y)<0.0001f,"native explicit angle remains relative to target orientation");
    target.victim=&bot;explicitSide._getLocation(bot,x,y,z);
    check(std::fabs(x-10)<0.0001f&&std::fabs(y)<0.0001f,"native current victim overrides an explicit flank angle");
    ChaseMovementGenerator invalid;check(!invalid._getLocation(bot,x,y,z),"invalid target rejected");
    std::cout<<"checks="<<checks<<" failures="<<failures<<'\n';return failures?1:0;
}
'''
    generated = cpp.replace('// INSERT_LOCATION', location).replace('// INSERT_CALL', call)
    generated = generated.replace('// INSERT_MODE_GETTER', mode_getter)
    generated = generated.replace('// INSERT_MOVE_CHASE', move_chase).replace('// INSERT_LOST_TARGET', lost_target)
    source = out / 'generated.cpp'
    source.write_text(generated, encoding='utf-8')
    build = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1',
                            '-fsanitize=address,undefined', '-fno-pie', '-no-pie', str(source), '-o', str(out / 'test')],
                           text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (out / 'compile.log').write_text(build.stdout, encoding='utf-8')
    if build.returncode:
        print(build.stdout)
        return build.returncode
    result = subprocess.run([str(out / 'test')], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (out / 'results.txt').write_text(result.stdout, encoding='utf-8')
    print(result.stdout, end='')
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
