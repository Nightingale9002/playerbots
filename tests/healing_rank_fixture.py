#!/usr/bin/env python3
"""Exercise the production rank picker/guard with explicit fake spell data (no server)."""
from pathlib import Path
import subprocess
import tempfile

module = Path(__file__).resolve().parents[1]
source = (module / 'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8')

def function(signature):
    start = source.index(signature)
    brace = source.index('{', start)
    depth = 1
    end = brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]

mock = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <map>
#include <algorithm>
using uint32=uint32_t; using int32=int32_t;
constexpr int POWER_MANA=0;
struct Unit { uint32 GetGUIDLow(){return 10;} float GetHealthPercent(){return 60;} };
struct Player:Unit {uint32 mana=1000; uint32 GetPower(int){return mana;}};
struct SpellEntry {uint32 id=0,cost=0; bool heal=true;};
struct SpellChainNode {uint32 rank=0;};
struct Spells {
    std::map<uint32,SpellEntry> entries;
    SpellEntry const* LookupSpellInfo(uint32 id){auto i=entries.find(id);return i==entries.end()?nullptr:&i->second;}
} sServerFacade;
struct Chains {
    std::map<uint32,SpellChainNode> nodes; std::map<uint32,uint32> next;
    SpellChainNode const* GetSpellChainNode(uint32 id){auto i=nodes.find(id);return i==nodes.end()?nullptr:&i->second;}
    uint32 GetNextSpellInChain(uint32 id){return next[id];}
    uint32 GetSpellRank(uint32 id){return nodes[id].rank;}
} sSpellMgr;
struct PlayerbotAI {Player bot;Player* GetBot(){return &bot;}static bool IsHealSpell(SpellEntry const* e){return e&&e->heal;}};
struct BotMem {uint32 healNoPowerLogAt=0;};
struct WorldTimer {static uint32 getMSTime(){return 1000;}static uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}};
struct Log {unsigned lines=0;template<class...T> void outError(char const*,T...){++lines;}} sLog;
struct Spell {static uint32 CalculatePowerCost(SpellEntry const* e,Player*){return e->cost;}};
uint32 topId=7;std::map<uint32,int32> amounts;
uint32 SpellId(PlayerbotAI*,Player*,BotMem*,char const*,bool){return topId;}
uint32 SpellIdAtRank(PlayerbotAI*,BotMem*,char const*,uint32 rank,bool){return rank<=topId?rank:0;}
int32 HealTheory(Player*,Unit*,uint32 id){return amounts[id];}
namespace ai { namespace dpsfsm {
'''
guard = function('        bool IsForbiddenRankOneHeal(')
picker = function('    static uint32 HealPickRank(')
logger = function('    static void HealLogNoPower(')
main = r'''
int main(){
    PlayerbotAI ai; BotMem mem; Unit target; int32 theory=0; unsigned checks=0;
    auto check=[&](bool b){assert(b);++checks;};
    for(uint32 i=1;i<=7;++i){sServerFacade.entries[i]={i,i*100,true};sSpellMgr.nodes[i]={i};amounts[i]=i*1000;}
    sSpellMgr.next[1]=2;
    check(ai::dpsfsm::IsForbiddenRankOneHeal(1));
    check(!ai::dpsfsm::IsForbiddenRankOneHeal(2));
    check(!ai::dpsfsm::IsForbiddenRankOneHeal(0));
    sServerFacade.entries[1].heal=false;check(!ai::dpsfsm::IsForbiddenRankOneHeal(1));sServerFacade.entries[1].heal=true;
    check(HealPickRank(&ai,&mem,&target,"heal",1,1,&theory)==2);check(theory==2000);
    check(HealPickRank(&ai,&mem,&target,"heal",3000,1,&theory)==3);
    check(HealPickRank(&ai,&mem,&target,"heal",3001,1,&theory)==4);
    check(HealPickRank(&ai,&mem,&target,"heal",3000,.5,&theory)==6);
    check(HealPickRank(&ai,&mem,&target,"heal",9000,1,&theory)==7);check(theory==7000);
    ai.bot.mana=300;
    check(HealPickRank(&ai,&mem,&target,"heal",9000,1,&theory,true)==3);check(theory==3000);
    check(HealPickRank(&ai,&mem,&target,"heal",1,1,&theory,true)==2);
    ai.bot.mana=199;
    check(HealPickRank(&ai,&mem,&target,"heal",9000,1,&theory,true)==0);check(sLog.lines==1);
    check(HealPickRank(&ai,&mem,&target,"heal",9000,1,&theory,true)==0);check(sLog.lines==1);
    topId=1;check(HealPickRank(&ai,&mem,&target,"heal",1,1,&theory)==0);
    // A spell with only one rank (e.g. Binding Heal) remains usable.
    sSpellMgr.next.clear();check(!ai::dpsfsm::IsForbiddenRankOneHeal(1));
    check(HealPickRank(&ai,&mem,&target,"heal",1,1,&theory)==1);
    ai.bot.mana=99;check(HealPickRank(&ai,&mem,&target,"heal",1,1,&theory,true)==0);
    check(HealPickRank(&ai,&mem,&target,"heal",0,1,&theory)==0);
    std::cout<<checks<<" production healing rank checks passed\n";
}
'''
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp)
    (path / 'test.cpp').write_text(mock + guard + '\n}}\nnamespace dpsfsm=ai::dpsfsm;\n' + logger + '\n' + picker + '\n' + main)
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-fsanitize=undefined', str(path/'test.cpp'), '-o', str(path/'test')], check=True)
    subprocess.run([str(path/'test')], check=True)
