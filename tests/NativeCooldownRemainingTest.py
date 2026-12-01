#!/usr/bin/env python3
"""Compile the actual core cooldown reader with explicit clock/container fixtures."""
import argparse
from pathlib import Path
import subprocess
import tempfile


def block(source, marker):
    start = source.index(marker)
    p = source.index('{', start)
    depth, end = 1, p + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    core = module.parents[2]
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='native-cooldown-'))
    output.mkdir(parents=True, exist_ok=True)
    source = (core / 'src/game/Entities/Object.cpp').read_text(encoding='utf-8-sig')
    actual = block(source, 'void WorldObject::GetCooldownRemainingMs(')
    # Control elapsed time explicitly; the separate core clock test exercises
    # wall-clock jumps against the production GCD storage and methods.
    actual = actual.replace('std::chrono::steady_clock::now()', 'TestSteadyClock::now()')
    fixture = r'''
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <map>
#include <memory>
using uint32=uint32_t;using int64=int64_t;
using Clock=std::chrono::steady_clock;using TimePoint=Clock::time_point;
TimePoint now=TimePoint(std::chrono::milliseconds(100000));
struct TestSteadyClock {static TimePoint now(){return ::now;}};
struct SpellEntry {uint32 Id,Category,StartRecoveryCategory;};
struct Cooldown {TimePoint own,category;bool permanent=false;
 bool IsPermanent()const{return permanent;}
 bool GetSpellCDExpireTime(TimePoint& expiry)const{if(permanent)return false;expiry=own;return true;}
 bool GetCatCDExpireTime(TimePoint& expiry)const{if(permanent)return false;expiry=category;return true;}};
// The indexes are explicit fixture inputs. In particular category may refer to
// another spell; the extracted production API decides which index to consult.
struct Cooldowns {std::map<uint32,std::shared_ptr<Cooldown>> spells;std::map<uint32,uint32> categories;
 auto FindBySpellId(uint32 id)const{return spells.find(id);}
 auto FindByCategory(uint32 category)const{auto i=categories.find(category);return i==categories.end()?spells.end():spells.find(i->second);}
 auto end()const{return spells.end();}};
struct Map {TimePoint GetCurrentClockTime()const{return now;}};
struct World {static TimePoint GetCurrentClockTime(){return now;}};
struct WorldObject {bool world=true;Map map;Cooldowns m_cooldownMap;std::map<uint32,TimePoint> m_GCDCatMap;
 bool IsInWorld()const{return world;}Map const* GetMap()const{return &map;}
 void GetCooldownRemainingMs(SpellEntry const&,uint32&,uint32&,uint32&,bool&)const;};
'''
    fixture += actual + r'''
int main(){
 int checks=0,failures=0;auto check=[&](bool ok,char const* label){++checks;if(!ok){++failures;std::cout<<"FAIL "<<label<<"\n";}};
 WorldObject actor;SpellEntry spell{27138,19,133};uint32 own=99,category=99,gcd=99;bool permanent=true;
 auto read=[&](){actor.GetCooldownRemainingMs(spell,own,category,gcd,permanent);};
 read();check(own==0&&category==0&&gcd==0&&!permanent,"missing cooldown clears all outputs");
 actor.m_cooldownMap.spells[27138]=std::make_shared<Cooldown>(Cooldown{now+std::chrono::milliseconds(1234),now-std::chrono::milliseconds(1)});
 read();check(own==1234&&category==0&&gcd==0&&!permanent,"own spell remaining");
 actor.m_cooldownMap.spells[879]=std::make_shared<Cooldown>(Cooldown{now+std::chrono::milliseconds(500),now+std::chrono::milliseconds(8765)});
 actor.m_cooldownMap.categories[19]=879;
 read();check(own==1234&&category==8765,"shared category belongs to different spell");
 actor.m_GCDCatMap[133]=now+std::chrono::milliseconds(987);
 read();check(own==1234&&category==8765&&gcd==987,"own category and GCD reported separately");
 actor.m_GCDCatMap[134]=now+std::chrono::milliseconds(9999);
 read();check(gcd==987,"unrelated GCD category excluded");
 now+=std::chrono::milliseconds(9000);read();
 check(own==0&&category==0&&gcd==0&&!permanent,"all expired values clamp to zero");
 actor.m_cooldownMap.spells[879]->permanent=true;read();
 check(permanent&&category==0,"permanent shared category reported without fake expiry");
 actor.m_cooldownMap.spells[879]->permanent=false;
 actor.m_cooldownMap.spells[27138]->permanent=true;read();check(permanent&&own==0,"permanent own spell reported");
 actor.m_cooldownMap.spells.clear();actor.m_cooldownMap.categories.clear();actor.world=false;
 actor.m_GCDCatMap[133]=now+std::chrono::milliseconds(123);read();
 check(!permanent&&own==0&&category==0&&gcd==123,"out of world uses world clock");
 std::cout<<"checks="<<checks<<" failures="<<failures<<"\n";return failures?1:0;
}
'''
    cpp = output / 'generated.cpp'
    cpp.write_text(fixture, encoding='utf-8')
    built = subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
                            '-fsanitize=undefined', '-fno-sanitize-recover=all',
                            str(cpp), '-o', str(output / 'test')], capture_output=True, text=True)
    (output / 'compile.log').write_text(built.stdout + built.stderr, encoding='utf-8')
    if built.returncode:
        print(built.stdout + built.stderr)
        return built.returncode
    ran = subprocess.run([str(output / 'test')], capture_output=True, text=True, timeout=20)
    (output / 'results.txt').write_text(ran.stdout + ran.stderr, encoding='utf-8')
    print(ran.stdout + ran.stderr, end='')
    return ran.returncode


if __name__ == '__main__':
    raise SystemExit(main())
