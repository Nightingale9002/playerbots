#!/usr/bin/env python3
"""Count planner calls through production Delrissa admission/cache functions.

Build and world interfaces are controlled stubs; this is not a game benchmark.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


def extract(source, marker, structure=False):
    start = source.index(marker)
    opening = source.index('{', start)
    depth = 1
    end = opening + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    if structure:
        assert source[end] == ';'
        end += 1
    return source[start:end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-file', type=Path, default=Path(__file__).resolve().parents[1] / 'playerbot/DelrissaTactics.h')
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='delrissa-admission-'))
    output.mkdir(parents=True, exist_ok=True)
    source = args.source_file.read_text(encoding='utf-8-sig')
    fixture = r'''
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <map>
#include <mutex>
#include <utility>
#include <vector>
using uint32=std::uint32_t;
constexpr uint32 TYPEID_UNIT=1;
struct ObjectGuid {
    uint32 value=0;
    bool operator==(ObjectGuid const& other)const{return value==other.value;}
    uint32 GetEntry()const{return value;}
    uint32 GetCounter()const{return value;}
};
struct Creature;
struct TestMap {
    std::map<uint32,Creature*> creatures;
    Creature* GetCreature(ObjectGuid guid){auto it=creatures.find(guid.value);return it==creatures.end()?nullptr:it->second;}
};
struct Unit {
    uint32 type=TYPEID_UNIT,mapId=585,entry=0;
    ObjectGuid guid,spawner;
    TestMap* map=nullptr;
    uint32 GetTypeId()const{return type;}
    uint32 GetMapId()const{return mapId;}
    uint32 GetEntry()const{return entry;}
    ObjectGuid GetObjectGuid()const{return guid;}
    ObjectGuid GetSpawnerGuid()const{return spawner;}
    TestMap* GetMap()const{return map;}
};
struct Creature:Unit {bool IsCrowdControlled()const{return false;}};
struct Group {uint32 id=1;uint32 GetId()const{return id;}};
struct Player:Unit {
    Group* group=nullptr;
    bool inWorld=true;
    Player(){type=4;}
    bool IsInWorld()const{return inWorld;}
    Group* GetGroup()const{return group;}
    uint32 GetInstanceId()const{return 13;}
};
struct SpellEntry {uint32 Id;}; // Synthetic fixture spell identifiers only.
namespace WorldTimer {
    uint32 now=1000;
    uint32 getMSTime(){return now;}
    uint32 getMSTimeDiff(uint32 before,uint32 after){return after-before;}
}
struct Logger {template<class... T> void outError(char const*,T...) {}}sLog;
namespace ai {namespace delrissa {
constexpr uint32 MapId=585,Boss=24560;
// INSERT_RANK
// INSERT_LEADER
// INSERT_TASK
// INSERT_PLAN
unsigned buildCalls=0;
Plan fixturePlan;
Plan Build(Player*,Plan const&){++buildCalls;return fixturePlan;}
// INSERT_CURRENT
// INSERT_ASSIGNED
}}
int main(){
    using namespace ai::delrissa;
    unsigned checks=0,failures=0;
    auto check=[&](bool valid,char const* label){++checks;if(!valid){++failures;std::cerr<<"FAIL "<<label<<"\n";}};
    TestMap map;Group group;
    Player bot,other;bot.map=&map;bot.group=&group;bot.guid={1};other.guid={9};
    Creature boss,companion,trash,otherBoss,foreign,orphan;
    boss.entry=Boss;boss.guid={2};boss.map=&map;map.creatures[2]=&boss;
    companion.entry=24553;companion.guid={3};companion.spawner=boss.guid;companion.map=&map;
    trash.entry=24687;trash.guid={4};trash.map=&map;
    otherBoss.entry=24744;otherBoss.guid={5};otherBoss.map=&map;
    foreign=companion;foreign.mapId=34;foreign.guid={6};
    orphan=companion;orphan.spawner={99};orphan.guid={7};
    SpellEntry spell{17},wrongSpell{18};
    constexpr unsigned iterations=10000;
    unsigned admitted=0;
    for(Unit* target:{static_cast<Unit*>(&trash),static_cast<Unit*>(&otherBoss),static_cast<Unit*>(&foreign)})
        for(unsigned i=0;i<iterations;++i)admitted+=AssignedControl(&bot,&bot,&spell,target);
    unsigned const unrelatedBuilds=buildCalls;
    check(admitted==0,"unrelated targets remain unassigned");
    check(unrelatedBuilds==0,"unrelated targets never enter the encounter planner");

    buildCalls=0;++group.id;
    fixturePlan.active=true;fixturePlan.boss=boss.guid;
    fixturePlan.controls.push_back({bot.guid,companion.guid,spell.Id,"fixture"});
    for(uint32 entry:{24553u,24557u,24559u,24558u,24561u,24555u,24556u,24554u}){
        companion.entry=entry;
        check(AssignedControl(&bot,&bot,&spell,&companion),"spawned companion keeps its assigned control");
    }
    check(buildCalls==1,"active plan retains its existing cache");
    check(!AssignedControl(&bot,&bot,&wrongSpell,&companion),"wrong spell rejected");
    check(!AssignedControl(&bot,&other,&spell,&companion),"other caster rejected");
    check(!AssignedControl(&bot,&bot,nullptr,&companion),"null spell rejected");
    check(!AssignedControl(&bot,&bot,&spell,nullptr),"null target rejected");
    check(!AssignedControl(nullptr,nullptr,&spell,&companion),"null bot rejected");
    check(!AssignedControl(&bot,&bot,&spell,&orphan),"companion without the encounter leader rejected");
    check(buildCalls==1,"invalid requests do not rebuild an active plan");
    WorldTimer::now+=249;
    check(AssignedControl(&bot,&bot,&spell,&companion)&&buildCalls==1,"cache still valid before 250ms");
    ++WorldTimer::now;
    check(AssignedControl(&bot,&bot,&spell,&companion)&&buildCalls==2,"active plan refreshes at 250ms");
    ++group.id;fixturePlan={};buildCalls=0;
    check(!AssignedControl(&bot,&bot,&spell,&companion)&&buildCalls==1,"inactive encounter remains unassigned");
    check(!AssignedControl(&bot,&bot,&spell,&companion)&&buildCalls==2,"actual encounter retains inactive refresh semantics");
    std::cout<<"{\"checks\":"<<checks<<",\"failures\":"<<failures
             <<",\"unrelated_admissions\":"<<3*iterations<<",\"unrelated_planner_builds\":"<<unrelatedBuilds<<"}\n";
    return failures?1:0;
}
'''
    for tag, marker, structure in [
        ('RANK', 'inline int Rank(', False), ('LEADER', 'inline Creature* Leader(', False),
        ('TASK', 'struct Task ', True), ('PLAN', 'struct Plan\n', True),
        ('CURRENT', 'inline Plan Current(', False), ('ASSIGNED', 'inline bool AssignedControl(', False),
    ]:
        fixture = fixture.replace('// INSERT_' + tag, extract(source, marker, structure))
    cpp = output / 'generated.cpp'
    cpp.write_text(fixture, encoding='utf-8')
    compiled = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1', '-g',
                               '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-fno-pie', '-no-pie',
                               str(cpp), '-o', str(output / 'test')], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (output / 'compile.log').write_text(compiled.stdout, encoding='utf-8')
    if compiled.returncode:
        print(compiled.stdout)
        return compiled.returncode
    result = subprocess.run([str(output / 'test')], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (output / 'results.txt').write_text(result.stdout, encoding='utf-8')
    (output / 'source.json').write_text(json.dumps({'source': str(args.source_file.resolve()),
        'sha256': hashlib.sha256(args.source_file.read_bytes()).hexdigest()}, indent=2), encoding='utf-8')
    print(result.stdout, end='')
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
