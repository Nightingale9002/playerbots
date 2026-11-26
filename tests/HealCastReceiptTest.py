#!/usr/bin/env python3
"""Execute native cast-success forwarding and production pending-heal accounting.

World objects and CSV output are explicit stubs. This checks receipt/accounting
boundaries, not real spell effects, pathfinding, healing amounts or gameplay.
"""
import argparse
from pathlib import Path
import subprocess
import tempfile

module = Path(__file__).resolve().parents[1]
core = module.parents[2]
source = (module/'playerbot/strategy/DpsFsm.cpp').read_text()
recorder = (core/'src/game/Combat/CombatLogRecorder.cpp').read_text()


def extract(text, marker, structure=False):
    start = text.index(marker)
    brace = text.index('{', start)
    depth, end = 1, brace + 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end + int(structure)]


preamble = r'''
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
using uint32=uint32_t; using uint64=uint64_t; using int32=int32_t;
using ObjectGuid=uint64;
struct Map;
struct Unit {
    uint32 guid=1,hp=500,maxHp=1000; bool player=true; Map* map=nullptr;
    bool IsPlayer(){return player;} uint32 GetGUIDLow(){return guid;}
    uint32 GetHealth(){return hp;} uint32 GetMaxHealth(){return maxHp;}
    char const* GetName(){return "fixture";} Map* GetMap(){return map;}
};
using Player=Unit;
struct Map { Unit* patient=nullptr; Unit* GetUnit(ObjectGuid id){return patient&&patient->guid==id?patient:nullptr;} };
struct PlayerbotAI {};
struct Snapshot {Player* bot=nullptr;bool casting=false;};
struct SpellEntry {uint32 Id=42;};
namespace WorldTimer {uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}}
struct Log {
    std::string message;
    template<class...T> void outError(char const* format,T...args){char buf[1024];std::snprintf(buf,sizeof(buf),format,args...);message=buf;}
} sLog;
'''
pending = extract(source, '    struct HealPending', True)
memory = r'''
struct BotMem {
    HealPending healPending;std::map<uint32,uint64> healCastSuccesses;
    uint32 healCasts=0,healEff=0,healTheory=0,healOver=0;
    uint32 hpsWinCasts=0,hpsWinEff=0,hpsWinTheory=0,hpsWinOver=0,lastHealLog=0;
};
std::mutex s_memMutex;
std::unordered_map<uint32,std::unique_ptr<BotMem>> s_mem;
'''
observer = extract(source, '        void ObserveHealCastSuccess(')
flush = extract(source, '    static void HealFlushPending(')
native = extract(recorder, '    void OnCastSuccess(')
tests = r'''
int checks=0,failures=0;
void check(char const* name,bool ok){++checks;if(!ok){++failures;std::cout<<"FAIL "<<name<<'\n';}}
struct Scene {
    Player bot,patient;Map map;Snapshot s;BotMem* m;SpellEntry spell;
    Scene(){patient.guid=2;map.patient=&patient;bot.map=&map;s.bot=&bot;
        s_mem[bot.guid]=std::unique_ptr<BotMem>(new BotMem);m=s_mem[bot.guid].get();sLog.message.clear();}
    void arm(){auto& p=m->healPending;p.active=true;p.spellId=spell.Id;p.tgt=patient.guid;
        p.theory=700;p.preHp=500;p.hp0Pct=50;p.castEndAt=100;
        p.successesBefore=m->healCastSuccesses[spell.Id];std::strcpy(p.name,"flash heal");}
    void success(){combatlog::OnCastSuccess(&bot,&patient,&spell);}
    void finish(){HealFlushPending(nullptr,m,s,1000);}
};
int main(){
    {Scene c;c.arm();c.finish();check("interrupted attempt is not a successful cast",c.m->healCasts==0&&c.m->hpsWinCasts==0);
     check("interrupted attempt adds no estimated healing",c.m->healEff==0&&c.m->healTheory==0);
     check("interruption is explicit in diagnostic log",sLog.message.find("status=not-completed")!=std::string::npos);}
    {Scene c;c.arm();c.success();c.finish();check("native SPELL_GO permits successful cast count",c.m->healCasts==1&&c.m->hpsWinCasts==1);
     check("successful estimate respects observed room",c.m->healEff==500&&c.m->healTheory==700&&c.m->healOver==200);
     check("log labels estimated healing explicitly",sLog.message.find("status=cast-success estimate_heal=700 estimate_eff=500")!=std::string::npos);}
    {Scene c;c.arm();c.s.casting=true;c.patient.hp=800;c.success();c.finish();
     check("active cast defers settlement",c.m->healPending.active&&c.m->healCasts==0);
     c.s.casting=false;c.finish();check("latest pre-hit sample bounds estimate",c.m->healEff==200);}
    {Scene c;c.arm();c.m->healPending.active=false;c.success();c.m->healPending.active=true;c.finish();
     check("synchronous instant receipt before pending activation is retained",c.m->healCasts==1);}
    {Scene c;c.arm();c.success();c.arm();c.finish();check("old successful cast cannot validate a new interrupted attempt",c.m->healCasts==0);}
    {Scene c;c.arm();SpellEntry other;other.Id=99;combatlog::OnCastSuccess(&c.bot,&c.patient,&other);c.finish();
     check("different spell cannot validate pending attempt",c.m->healCasts==0&&c.m->healCastSuccesses.count(99)==0);}
    {Scene c;c.arm();Player other;other.guid=999;combatlog::OnCastSuccess(&other,&c.patient,&c.spell);c.finish();
     check("different caster cannot validate pending attempt",c.m->healCasts==0&&s_mem.count(999)==0);}
    {Scene c;c.arm();c.success();c.finish();c.finish();check("receipt settles pending at most once",c.m->healCasts==1&&!c.m->healPending.active);}
    std::cout<<"Heal cast receipt: checks="<<checks<<" failures="<<failures<<"; production native forwarding and accounting, explicit world stubs\n";
    return failures?1:0;
}
'''


def run(out):
    out.mkdir(parents=True, exist_ok=True)
    cpp, binary = out/'heal_cast_receipt.cpp', out/'heal_cast_receipt'
    cpp.write_text(preamble+pending+memory+'namespace ai::dpsfsm {\n'+observer+'\n}\n'
                   +'namespace combatlog {\nvoid WriteLine(char const*,Unit*,Unit*,uint32,int,int,int){}\n'
                   +native+'\n}\n'+flush+tests)
    subprocess.run(['g++','-std=c++17','-DENABLE_PLAYERBOTS','-Wall','-Wextra','-Werror',
                    '-fsanitize=address,undefined','-no-pie','-g',str(cpp),'-o',str(binary)],check=True,timeout=60)
    subprocess.run([str(binary)],check=True,timeout=30)


if __name__ == '__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir',type=Path)
    args=parser.parse_args()
    if args.output_dir:
        run(args.output_dir)
    else:
        with tempfile.TemporaryDirectory(prefix='heal-cast-receipt-') as temporary:
            run(Path(temporary))
