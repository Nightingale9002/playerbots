#!/usr/bin/env python3
"""Run real dungeon Frost Nova policy and both admission entry points.

Map types and Frost Nova ranks come from repository definitions/data. Spell
execution and other admission policies are fixtures, not a live game test.
"""
import argparse
import json
from pathlib import Path
import re
import subprocess
import tempfile

from IllhoofAoeTest import extract

FIXTURE = r'''
#include <cassert>
#include <cstdint>
#include <ctime>
#include <iostream>
#include <map>
#include <string>
using uint32=uint32_t;using uint8=uint8_t;using CurrentSpellTypes=int;using SpellCastResult=int;
constexpr int MAP_COMMON=0,MAP_INSTANCE=1,MAP_RAID=2,MAP_BATTLEGROUND=3,MAP_ARENA=4;
constexpr int CLASS_MAGE=8,MAX_EFFECT_INDEX=3,TARGET_UNIT_ENEMY=6,EFFECT_MASK_ALL=7;
constexpr int CURRENT_GENERIC_SPELL=0,CURRENT_CHANNELED_SPELL=1,TRIGGERED_NONE=0;
constexpr int SPELL_CAST_OK=0,SPELL_FAILED_SPELL_IN_PROGRESS=1;
struct Map {uint32 map_type=MAP_COMMON;bool heroic=false;/* MAP_METHOD */};
struct SpellEntry {uint32 Id=0,EffectChainTarget[3]{},EffectImplicitTargetA[3]{};};
struct Unit {float GetPositionX(){return 0;}float GetPositionY(){return 0;}float GetPositionZ(){return 0;}};
struct PlayerbotAI;struct Spell;
struct Player:Unit {
    Map* map=nullptr;PlayerbotAI* ai=nullptr;bool casting=false;int cancels=0;
    Map* GetMap(){return map;}int getClass(){return CLASS_MAGE;}
    PlayerbotAI* GetPlayerbotAI(){return ai;}uint32 GetGUIDLow(){return 1;}int GetObjectGuid(){return 1;}
    bool HasGCD(SpellEntry const*){return false;}
    Spell* GetCurrentSpell(int){return nullptr;}bool IsNonMeleeSpellCasted(bool,bool,bool){return casting;}
    void InterruptNonMeleeSpells(bool){++cancels;casting=false;}
    char const* GetName(){return "fixture";}
};
struct Event{};
struct Action {Unit* GetTarget(){return nullptr;}bool isUseful(){return true;}
    bool isPossible(){return true;}bool Execute(Event&){return true;}};
struct Context {Action* GetAction(char const*){return nullptr;}};
struct PlayerbotAI {Player* bot;bool issued=false;Context context;
    bool SkillIssuedThisTick(){return issued;}Context* GetAiObjectContext(){return &context;}
    bool CanCastSpell(uint32,Unit*,int,bool,void*,bool,bool,bool,int* result){*result=SPELL_CAST_OK;return true;}
    static void RecordSpellCast(int,uint32){}
};
struct Spell {struct Targets {void setUnitTarget(Unit*){}}m_targets;
    Spell(Player*,SpellEntry const*,bool){}bool CanBeInterrupted(){return true;}
    int CheckCast(bool){return SPELL_CAST_OK;}};
struct BotMem {struct Pending {bool active=true,opening=true;}healPending;
    int castCount=0;uint32 lastCastId=0;bool castThisTick=false;std::map<uint32,time_t> lastOk;};
struct Snapshot {Player* bot=nullptr;Unit* target=nullptr;};
struct SpellManager {std::map<uint32,uint32> first;
    uint32 GetFirstSpellInChain(uint32 id){auto it=first.find(id);return it==first.end()?id:it->second;}}sSpellMgr;
struct Facade {std::map<uint32,SpellEntry> book;
    SpellEntry const* LookupSpellInfo(uint32 id){auto it=book.find(id);return it==book.end()?nullptr:&it->second;}}sServerFacade;
bool manual=false,pressure=false,areaResult=true;int manualCalls=0,pressureCalls=0,areaCalls=0,nativeCasts=0;
uint32 selectedSpell=122;
namespace ai::targetadmission {bool IsManualOpening(Player*,Player*,SpellEntry const*,Unit*){++manualCalls;return manual;}}
namespace targetadmission=ai::targetadmission;
bool EmergencyNovaPressure(Player*,SpellEntry const*){++pressureCalls;return pressure;}
bool FsmAreaCanAffect(Player*,SpellEntry const*,float,float,float,bool=true,Unit*=nullptr,bool=false);
bool FsmAreaCanAffect(Player*,SpellEntry const*,float,float,float,bool,Unit*,bool){++areaCalls;return areaResult;}
BotMem memory;BotMem* Mem(uint32){return &memory;}
uint32 SpellId(PlayerbotAI*,Player*,BotMem*,char const*,bool){return selectedSpell;}
bool WarlockSeedThreatSafe(PlayerbotAI*,BotMem*,Snapshot&){return true;}
bool IsPositiveSpell(SpellEntry const*,Player*,Unit*){return false;}
namespace ai::nalorakk {bool AllowsPainSuppression(Player*,Unit*){return true;}}
namespace ai::bosshealing {bool Allows(Player*,Player*,Unit*,SpellEntry const*,int){return true;}}
namespace ai::dpsfsm {bool IsForbiddenRankOneHeal(uint32){return false;}}
bool Ready(Player*,uint32){return true;}bool IsChanneledSpell(SpellEntry const*){return false;}
uint32 GetSpellCastTime(SpellEntry const*,Player*,Spell*){return 0;}
namespace kaelthas {bool MovingForCast(Player*){return false;}}
namespace healingpause {bool RestoresHealth(SpellEntry const*){return false;}bool Active(PlayerbotAI*){return false;}}
int FsmCast(Player*,char const*,Unit*,uint32,uint32){++nativeCasts;return SPELL_CAST_OK;}
struct Log {template<class... T>void outError(char const*,T...){}}sLog;
'''

DRIVER = r'''
int main(){
    unsigned checks=0;auto expect=[&](bool ok){++checks;assert(ok);};
    for(uint32 rank:{RANKS})sSpellMgr.first[rank]=122;
    Map map;Player bot;bot.map=&map;PlayerbotAI actor{};actor.bot=&bot;bot.ai=&actor;Unit target;
    SpellEntry nova;SpellEntry slow;slow.Id=120;
    for(uint32 kind:{MAP_INSTANCE,MAP_RAID}){
        map.map_type=kind;
        for(bool heroic:{false,true}){
            map.heroic=heroic;
            for(uint32 rank:{RANKS}){
                nova.Id=rank;selectedSpell=rank;sServerFacade.book[rank]=nova;
                expect(!ai::dpsfsm::DungeonFrostNovaAllowed(&bot,&nova));
                manual=true;pressure=true;manualCalls=pressureCalls=areaCalls=0;
                expect(!ai::dpsfsm::CanStartDamageArea(&bot,&nova,&target));
                expect(!ai::dpsfsm::CanStartDamageArea(&bot,&nova,0,0,0));
                expect(manualCalls==0&&pressureCalls==0&&areaCalls==0);
                bot.casting=true;int cancels=bot.cancels,casts=nativeCasts;
                Snapshot state{&bot,&target};
                expect(!EmergencyCast(&actor,&memory,state,"frost nova",&bot,false,true));
                expect(bot.casting&&bot.cancels==cancels&&nativeCasts==casts);
            }
        }
        manual=false;pressure=false;
        expect(ai::dpsfsm::DungeonFrostNovaAllowed(&bot,&slow));
        expect(ai::dpsfsm::CanStartDamageArea(&bot,&slow,&target));
        expect(ai::dpsfsm::CanStartDamageArea(&bot,&slow,0,0,0));
    }
    for(uint32 kind:{MAP_COMMON,MAP_BATTLEGROUND,MAP_ARENA}){
        map.map_type=kind;
        for(uint32 rank:{RANKS}){
            nova.Id=rank;selectedSpell=rank;
            expect(ai::dpsfsm::DungeonFrostNovaAllowed(&bot,&nova));
            manual=true;expect(ai::dpsfsm::CanStartDamageArea(&bot,&nova,&target));
            manual=false;pressure=true;
            expect(ai::dpsfsm::CanStartDamageArea(&bot,&nova,&target));
            expect(ai::dpsfsm::CanStartDamageArea(&bot,&nova,0,0,0));
        }
    }
    expect(ai::dpsfsm::DungeonFrostNovaAllowed(nullptr,&nova));
    expect(ai::dpsfsm::DungeonFrostNovaAllowed(&bot,nullptr));
    bot.map=nullptr;expect(ai::dpsfsm::DungeonFrostNovaAllowed(&bot,&nova));
    std::cout<<"{\"checks\":"<<checks<<",\"failed\":0,\"scope\":\"real dungeon helper, both area entry points and emergency preemption\"}\n";
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    repo = module.parents[2]
    source = (module / 'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8-sig')
    ai_source = (module / 'playerbot/PlayerbotAI.cpp').read_text(encoding='utf-8-sig')
    dbc = (repo / 'src/game/Server/DBCStructure.h').read_text(encoding='utf-8-sig')
    ranks = set()
    for name in ('0.6/2875_spell_chain.sql', '0.8/4414_spell_chain.sql'):
        sql = (repo / 'sql/archive' / name).read_text(encoding='utf-8-sig')
        ranks.update(int(m[1]) for m in re.finditer(r"\(\s*'?(\d+)'?\s*,\s*'?\d+'?\s*,\s*'?122'?\s*,", sql))
    assert ranks == {122, 865, 6131, 10230, 27088}, ranks
    unit = extract(source, '    bool CanStartDamageArea(Player* bot, SpellEntry const* spell, Unit* target)')
    coord = extract(source, '    bool CanStartDamageArea(Player* bot, SpellEntry const* spell, float x')
    ready = extract(source, '    static bool EmergencySpellReady(')
    cast = extract(source, '    static bool EmergencyCast(')
    assert unit.index('DungeonFrostNovaAllowed(') < unit.index('IsManualOpening(') < unit.index('EmergencyNovaPressure(')
    assert cast.index('EmergencySpellReady(') < cast.index('InterruptNonMeleeSpells(')
    assert 'ai::dpsfsm::CanStartDamageArea(bot, entry, target)' in ready
    for marker in ('bool PlayerbotAI::CanCastSpell(uint32 spellid, Unit* target',
                   'bool PlayerbotAI::CanCastSpell(uint32 spellid, GameObject* goTarget',
                   'bool PlayerbotAI::CanCastSpell(uint32 spellid, float x'):
        body = extract(ai_source, marker)
        assert 'if (!IsRealPlayer() && !dpsfsm::DungeonFrostNovaAllowed(bot, spellInfo))' in body
        assert body.index('spellInfo =') < body.index('DungeonFrostNovaAllowed(')
    helper = extract(source, '    bool DungeonFrostNovaAllowed(')
    map_method = extract(dbc, '    bool IsDungeon() const')
    generated = FIXTURE.replace('/* MAP_METHOD */', map_method)
    generated = generated.replace('bool=true,Unit*=nullptr,bool=false', 'bool=true,Unit* = nullptr,bool=false')
    generated += '\nnamespace ai::dpsfsm {\n' + helper + '\n' + unit + '\n' + coord + '\n}\n'
    generated += ready + '\n' + cast + '\n' + DRIVER.replace('RANKS', ','.join(map(str, sorted(ranks))))
    with tempfile.TemporaryDirectory(prefix='dungeon-frost-nova-') as temporary:
        output = args.output_dir or Path(temporary)
        output.mkdir(parents=True, exist_ok=True)
        cpp, binary = output / 'DungeonFrostNovaPolicyTest.cpp', output / 'DungeonFrostNovaPolicyTest'
        cpp.write_text(generated)
        built = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1', '-g',
                                '-fsanitize=address,undefined', '-fno-pie', '-no-pie', str(cpp),
                                '-o', str(binary)], text=True, stdout=subprocess.PIPE,
                               stderr=subprocess.STDOUT, timeout=60)
        if built.returncode:
            print(built.stdout, end='')
            return built.returncode
        status = subprocess.run([str(binary)], timeout=20).returncode
        if not status:
            print(json.dumps({'wiring': 'passed', 'legacy_CanCastSpell_overloads': 3,
                              'native_ranks': sorted(ranks), 'preemption_order': 'admit before interrupt'}))
        return status


if __name__ == '__main__':
    raise SystemExit(main())
