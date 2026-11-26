#!/usr/bin/env python3
"""Compile the production fixed two-rank picker against explicit fake spell data.

Run under WSL Ubuntu-20.04 with Python and g++. Core healing formulas and live
combat are outside this fixture; the fixed-rank table has separate local DB proof.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile

MODULE = Path(__file__).resolve().parents[1]
SOURCE_PATH = MODULE / 'playerbot/strategy/DpsFsm.cpp'


def function(source, signature):
    start = source.index(signature)
    brace = source.index('{', start)
    depth, end = 1, brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


MOCK = r'''
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <utility>
using uint32=uint32_t;using int32=int32_t;
constexpr int POWER_MANA=0,TRIGGERED_NONE=0;
struct Unit {uint32 GetGUIDLow(){return 10;}float GetHealthPercent(){return 60;}};
struct Player:Unit {
    uint32 mana=5000,charges=7;std::set<uint32> learned;
    uint32 GetPower(int){return mana;}bool HasSpell(uint32 id){return learned.count(id)!=0;}
};
struct SpellEntry {uint32 id=0,cost=0;bool heal=true;uint32 castMs=3000;bool channel=false;};
uint32 GetSpellCastTime(SpellEntry const* e,Player*){return e->castMs;}
bool IsChanneledSpell(SpellEntry const* e){return e->channel;}
struct SpellChainNode {uint32 rank=0;};
struct Spells {
    std::map<uint32,SpellEntry> entries;
    SpellEntry const* LookupSpellInfo(uint32 id){auto i=entries.find(id);return i==entries.end()?nullptr:&i->second;}
} sServerFacade;
struct Chains {
    std::map<uint32,SpellChainNode> nodes;std::map<uint32,uint32> next;
    SpellChainNode const* GetSpellChainNode(uint32 id){auto i=nodes.find(id);return i==nodes.end()?nullptr:&i->second;}
    uint32 GetNextSpellInChain(uint32 id){auto i=next.find(id);return i==next.end()?0:i->second;}
    uint32 GetSpellRank(uint32 id){auto i=nodes.find(id);return i==nodes.end()?0:i->second.rank;}
} sSpellMgr;
struct PlayerbotAI {Player bot;Player* GetBot(){return &bot;}static bool IsHealSpell(SpellEntry const* e){return e&&e->heal;}};
struct BotMem {uint32 healNoPowerLogAt=0;};
struct WorldTimer {
    static uint32 now;static uint32 getMSTime(){return now;}
    static uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}
};
uint32 WorldTimer::now=1000;
struct Log {
    unsigned lines=0;std::string last;
    template<class...T> void outError(char const* fmt,T... args){
        char buffer[512];std::snprintf(buffer,sizeof(buffer),fmt,args...);last=buffer;++lines;
    }
} sLog;
unsigned consumingPreviews=0,costPreviews=0;
struct Spell {
    Spell(Player*,SpellEntry const*,int){}
    static uint32 CalculatePowerCost(SpellEntry const* e,Player* b,Spell* =nullptr,void* =nullptr,bool consume=true){
        ++costPreviews;if(consume){++consumingPreviews;if(b->charges)--b->charges;}return e->cost;
    }
};
uint32 topId=0,rankResultOverride=0;bool missingLow=false;std::map<uint32,int32> amounts;
uint32 SpellId(PlayerbotAI*,Player*,BotMem*,char const*,bool){return topId;}
uint32 SpellIdAtRank(PlayerbotAI*,BotMem*,char const*,uint32 rank,bool){
    if(missingLow)return 0;
    if(rankResultOverride)return rankResultOverride;
    return 100+std::min(rank,sSpellMgr.GetSpellRank(topId));
}
int32 HealTheory(Player*,Unit* target,uint32 id){return target?amounts[id]:0;}
namespace ai {namespace dpsfsm {
'''

MAIN = r'''
void reset(PlayerbotAI& ai,BotMem& mem,uint32 top=7){
    ai.bot=Player{};mem=BotMem{};sLog=Log{};WorldTimer::now=1000;
    sServerFacade.entries.clear();sSpellMgr.nodes.clear();sSpellMgr.next.clear();amounts.clear();
    consumingPreviews=0;costPreviews=0;missingLow=false;rankResultOverride=0;topId=100+top;
    for(uint32 rank=1;rank<=top;++rank){
        uint32 id=100+rank;sServerFacade.entries[id]={id,rank*100,true};
        sSpellMgr.nodes[id]={rank};amounts[id]=rank*1000;ai.bot.learned.insert(id);
        if(rank>1)sSpellMgr.next[id-1]=id;
    }
}
int main(){
    PlayerbotAI ai;BotMem mem;Unit target;int32 theory=0;unsigned checks=0;
    auto check=[&](bool condition,char const* label){
        ++checks;if(!condition){std::cerr<<"FAIL #"<<checks<<": "<<label<<"\n";std::exit(1);}
    };
    auto pick=[&](int32 deficit,double safety=1.0,bool affordable=false,char const* name="greater heal"){
        return HealPickRank(&ai,&mem,&target,name,deficit,safety,&theory,affordable);
    };
    struct Case {char const* name;uint32 low,top;};
    Case cases[]={{"greater heal",5,7},{"holy light",9,11},{"healing wave",10,12},
        {"healing touch",11,13},{"regrowth",9,10},{"chain heal",4,5},{"prayer of healing",4,6}};
    for(auto const& row:cases){
        reset(ai,mem,row.top);
        check(HealEfficientRank(&ai,&mem,row.name)==100+row.low,"fixed full-coefficient low rank");
        check(pick(1,1,false,row.name)==100+row.low,"small deficit uses fixed low rank");
        check(pick(int32(row.low*1000),1,false,row.name)==100+row.low,"exact low coverage");
        check(pick(int32(row.low*1000+1),1,false,row.name)==100+row.top,"large deficit uses highest learned rank");
    }
    for(char const* name:{"flash heal","flash of light","lesser healing wave","renew","rejuvenation","lifebloom","holy shock","binding heal","tranquility","unknown heal"}){
        reset(ai,mem);
        check(HealEfficientRank(&ai,&mem,name)==107,"fast/instant/channel/other skills use top only");
        check(pick(1,1,false,name)==107,"small deficit cannot downrank a top-only skill");
        ai.bot.mana=699;
        check(pick(1,1,true,name)==0&&theory==0,"top-only skill OOM cannot use cheaper lower ranks");
    }
    for(uint32 castMs:{0u,1000u,1500u}){
        reset(ai,mem);sServerFacade.entries[107].castMs=castMs;
        check(HealEfficientRank(&ai,&mem,"greater heal")==107&&pick(1)==107,"instant/fast cast blocks preset downranking");
    }
    reset(ai,mem);sServerFacade.entries[107].castMs=1501;
    check(HealEfficientRank(&ai,&mem,"greater heal")==105,"cast time above fast cutoff allows preset");
    sServerFacade.entries[107].channel=true;
    check(HealEfficientRank(&ai,&mem,"greater heal")==107&&pick(1)==107,"channel blocks preset downranking");
    reset(ai,mem);
    check(pick(5000)==105&&theory==5000,"low-rank theory output");
    check(pick(5001)==107&&theory==7000,"top-rank theory output");
    check(pick(2500,0.5)==105,"safety equality");
    check(pick(2501,0.5)==107,"safety boundary above");
    check(pick(251,0.05)==105,"excluded safety lower bound defaults to one");
    check(pick(251,0.050001)==107,"safety immediately above lower bound applies");
    for(double safety:{0.0,-1.0,1.000001,std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()})
        check(pick(5000,safety)==105,"invalid safety defaults to one");
    check(HealPickRank(&ai,&mem,&target,"greater heal",5001,1,nullptr)==107,"optional theory output");
    ai.bot.mana=700;check(pick(9000,1,true)==107,"top exact mana");
    ai.bot.mana=699;check(pick(9000,1,true)==105,"OOM may fall back to the paired low rank");
    ai.bot.mana=500;check(pick(1,1,true)==105,"low exact mana");
    ai.bot.mana=499;
    check(ai.bot.HasSpell(104)&&sServerFacade.entries[104].cost<=ai.bot.mana,"third rank really is learned and affordable");
    check(pick(9000,1,true)==0&&theory==0,"both pair ranks OOM never selects third rank");
    check(sLog.lines==1&&sLog.last.find("required=500")!=std::string::npos,"OOM reports pair's cheaper rank");
    check(pick(1,1,true)==0&&sLog.lines==1,"OOM log throttle");
    WorldTimer::now+=10000;
    check(pick(1,1,true)==0&&sLog.lines==2,"OOM throttle expiry");
    check(pick(9000)==107,"non-affordable preview still returns intended rank");
    sServerFacade.entries[105].cost=800;ai.bot.mana=700;
    check(pick(1,1,true)==107&&theory==7000,"unaffordable preferred low can fall back to paired top");
    reset(ai,mem);sServerFacade.entries[105].cost=0;ai.bot.mana=0;
    check(pick(1,1,true)==105&&pick(9000,1,true)==105,"zero-cost pair member works with zero mana");

    reset(ai,mem);ai.bot.learned.erase(105);
    check(HealEfficientRank(&ai,&mem,"greater heal")==107,"unlearned fixed low falls back to top");
    check(pick(1)==107,"unlearned fixed low never selected");
    reset(ai,mem);missingLow=true;
    check(HealEfficientRank(&ai,&mem,"greater heal")==107&&pick(1)==107,"missing fixed low falls back to top");
    reset(ai,mem);rankResultOverride=101;
    check(HealEfficientRank(&ai,&mem,"greater heal")==107&&pick(1)==107,"forbidden rank-one result falls back to top");
    reset(ai,mem);
    check(HealEfficientRank(&ai,&mem,"greater heal")==105
        &&HealEfficientRank(&ai,&mem,"chain heal")==104
        &&HealEfficientRank(&ai,&mem,"flash heal")==107
        &&HealEfficientRank(&ai,&mem,"greater heal")==105,"changing spell name cannot reuse a different preset");
    ai.bot.learned.erase(105);
    check(HealEfficientRank(&ai,&mem,"greater heal")==107,"learning state changes are not cached");
    ai.bot.learned.insert(105);
    check(HealEfficientRank(&ai,&mem,"greater heal")==105,"newly learned preset becomes available immediately");
    topId=103;
    check(HealEfficientRank(&ai,&mem,"greater heal")==103,"highest learned spell changes are not cached");
    reset(ai,mem,3);
    check(HealEfficientRank(&ai,&mem,"greater heal")==103&&pick(1)==103,"learned top below fixed low stays top");
    ai.bot.mana=299;check(pick(1,1,true)==0,"collapsed pair cannot admit a lower third rank");
    reset(ai,mem,1);
    check(!dpsfsm::IsForbiddenRankOneHeal(101)&&pick(1)==101,"genuinely single-rank heal allowed");
    ai.bot.mana=99;check(pick(1,1,true)==0&&theory==0,"single rank OOM clears output");
    ai.bot.mana=100;check(pick(1,1,true)==101,"single rank exact mana");
    sSpellMgr.next[101]=102;
    check(dpsfsm::IsForbiddenRankOneHeal(101)&&pick(1)==0&&theory==0,"first rank of multi-rank heal remains forbidden");
    sServerFacade.entries[101].heal=false;
    check(!dpsfsm::IsForbiddenRankOneHeal(101),"rank-one guard ignores non-heals");
    check(!dpsfsm::IsForbiddenRankOneHeal(0),"rank-one guard handles missing spell");
    reset(ai,mem);theory=123;
    check(pick(0)==0&&theory==0,"zero deficit clears prior theory");
    theory=123;check(pick(-1)==0&&theory==0,"negative deficit clears prior theory");
    topId=0;theory=123;
    check(pick(1)==0&&theory==0,"missing top clears prior theory");
    reset(ai,mem);
    for(unsigned i=0;i<10;++i)check(pick(9000,1,true)==107,"repeated fixed-pair preview is stable");
    check(costPreviews>0&&consumingPreviews==0&&ai.bot.charges==7,"power-cost preview false preserves buff charges");
    check(ai.bot.mana==5000,"preview never spends mana");
    std::cout<<checks<<" production fixed healing rank checks passed\n";
}
'''


def run(path, source):
    guard = function(source, '        bool IsForbiddenRankOneHeal(')
    signatures = ['    static void HealLogNoPower(', '    static uint32 HealEfficientRank(',
                  '    static uint32 HealPickRank(']
    functions = '\n'.join(function(source, signature) for signature in signatures)
    code = MOCK + guard + '\n}}\nnamespace dpsfsm=ai::dpsfsm;\n' + functions + '\n' + MAIN
    cpp, binary = path / 'fixture.cpp', path / 'fixture'
    cpp.write_text(code, encoding='utf8')
    flags = ['-std=c++17', '-Wall', '-Wextra', '-Werror', '-fsanitize=undefined', '-fno-sanitize-recover=all']
    built = subprocess.run(['g++', *flags, str(cpp), '-o', str(binary)], capture_output=True, text=True)
    (path / 'build.log').write_text(built.stdout + built.stderr, encoding='utf8')
    if built.returncode:
        raise RuntimeError(built.stderr)
    result = subprocess.run([str(binary)], capture_output=True, text=True)
    output = result.stdout + result.stderr
    (path / 'run.log').write_text(output, encoding='utf8')
    (path / 'summary.json').write_text(json.dumps({
        'source': str(SOURCE_PATH), 'source_sha256': hashlib.sha256(source.encode('utf8')).hexdigest(),
        'fixture_sha256': hashlib.sha256(code.encode('utf8')).hexdigest(),
        'flags': flags, 'exit_code': result.returncode, 'output': output.strip(),
    }, indent=2) + '\n', encoding='utf8')
    print(output, end='')
    if result.returncode:
        raise RuntimeError('Production fixed-rank assertion failed')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path, help='Keep generated C++, binary and logs.')
    args = parser.parse_args()
    source = SOURCE_PATH.read_text(encoding='utf8')
    if args.output_dir:
        args.output_dir.mkdir(parents=True, exist_ok=True)
        run(args.output_dir.resolve(), source)
    else:
        with tempfile.TemporaryDirectory() as tmp:
            run(Path(tmp), source)


if __name__ == '__main__':
    main()
