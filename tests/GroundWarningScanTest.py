#!/usr/bin/env python3
"""Execute production ground-warning registration fragments and count grid visits.

Spell/world/Hazard interfaces are stubs, not a native encounter or timing test.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
from JanalaiBombHazardTest import block


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    root = Path(__file__).resolve().parents[1]
    parser.add_argument('--source-file', type=Path, default=root / 'playerbot/strategy/values/AoeValues.cpp')
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='ground-warning-scan-'))
    output.mkdir(parents=True, exist_ok=True)
    source = args.source_file.read_text(encoding='utf-8-sig')
    registration = block(source, 'uint32 HostileAoeValue::RegisterHostileAoeHazards(')
    setup = registration[registration.index('    float const summonScanRange ='):registration.index('    // Flamestrike')]
    fragments = {
        'SETUP': setup,
        'PLATFORM': block(registration, '    if (summonBot->GetMapId() == 585)'),
        'JANALAI': block(registration, '    if (summonBot->GetMapId() == 568)'),
        'FORECAST': block(registration, '    // Sources expose their initial harmless phase'),
        'GRID_CHECK': block((root.parents[2] / 'src/game/Grids/GridNotifiers.h').read_text(encoding='utf-8-sig'),
                            '    class AnyUnitInObjectRangeCheck\n') + ';',
    }
    fixture = r'''
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <iostream>
#include <limits>
#include <map>
#include <vector>
#include <list>
using uint32=std::uint32_t;using uint8=std::uint8_t;
constexpr uint32 UNIT_CREATED_BY_SPELL=0,NPC_JANALAI=23578;
constexpr uint8 EFFECT_INDEX_1=1,SPELL_EFFECT_SCHOOL_DAMAGE=2,MAX_EFFECT_INDEX=3;
struct ObjectGuid {uint32 value=0;};
struct Unit;struct InstanceData {virtual ~InstanceData()=default;};
struct ScriptedInstance:InstanceData {Unit* boss=nullptr;Unit* GetSingleCreatureFromStorage(uint32,bool){return boss;}};
struct Map {uint32 id=585;std::vector<Unit*> units;InstanceData* instance=nullptr;InstanceData* GetInstanceData(){return instance;}};
struct WorldObject {
    Map* map=nullptr;float x=0,y=0,z=0;bool world=true;
    Map* GetMap()const{return map;}uint32 GetMapId()const{return map->id;}bool IsInWorld()const{return world;}
    bool IsWithinDistInMap(WorldObject const* other,float range)const{
        return map==other->map&&(x-other->x)*(x-other->x)+(y-other->y)*(y-other->y)+(z-other->z)*(z-other->z)<=range*range;
    }
};
struct UnitAI {virtual ~UnitAI()=default;};
struct CreatureAI:UnitAI {
    uint32 spell=17,remaining=100;float radius=6;bool warning=true;
    bool GetGroundDamageWarning(uint32& id,float& r){id=spell;r=radius;return warning;}
    bool GetSpellCastForecast(uint32 id,uint32& ms){ms=remaining;return id==spell;}
};
struct Unit:WorldObject {
    uint32 entry=0,createdBy=0,aura=0;ObjectGuid guid;bool alive=true,creature=true,hasAi=false;
    CreatureAI script;
    uint32 GetEntry()const{return entry;}bool IsAlive()const{return alive;}bool IsCreature()const{return creature;}
    bool IsInMap(Unit const* other)const{return map==other->map;}bool HasAura(uint32 id)const{return aura==id;}
    uint32 GetUInt32Value(uint32)const{return createdBy;}ObjectGuid GetObjectGuid()const{return guid;}
    UnitAI* AI(){return hasAi?&script:nullptr;}
};
using Creature=Unit;struct Player:Unit {};
struct SpellEntry {uint32 Effect[3]={},EffectRadiusIndex[3]={};};
struct SpellRadiusEntry {float radius;};
struct SpellStore {
    std::map<uint32,SpellEntry> entries;
    template<class T>T const* LookupEntry(uint32 id){auto it=entries.find(id);return it==entries.end()?nullptr:&it->second;}
}sSpellTemplate;
struct RadiusStore {
    std::map<uint32,SpellRadiusEntry> entries;
    SpellRadiusEntry const* LookupEntry(uint32 id){auto it=entries.find(id);return it==entries.end()?nullptr:&it->second;}
}sSpellRadiusStore;
float GetSpellRadius(SpellRadiusEntry const* r){return r?r->radius:0;}
namespace ai {
namespace hazard {
enum class HazardKind {GroundAoe};enum class WarningClock {None,AuraExpiry,ScriptForecast};
struct Warning {WarningClock clock=WarningClock::None;ObjectGuid owner;uint32 aura=0;};
}
struct Hazard {
    ObjectGuid source;uint32 ttl,aura,spell=0;float radius;hazard::Warning warning;
    Hazard(ObjectGuid id,uint32 seconds,float r,uint32 a=0):source(id),ttl(seconds),aura(a),radius(r){}
    void SetKind(hazard::HazardKind){}void SetSpell(uint32 id){spell=id;}void SetWarning(hazard::Warning value){warning=value;}
};
}
struct Context {std::vector<ai::Hazard> hazards;};
struct PlayerbotAI {Player* bot=nullptr;Context context;Player* GetBot(){return bot;}Context* GetAiObjectContext(){return &context;}};
template<class T>void AiSetValue(Context* context,char const*,T const& value){context->hazards.push_back(value);}
namespace MaNGOS {
// INSERT_GRID_CHECK
template<class Check>struct UnitListSearcher {
    std::list<Unit*>& result;Check& check;
    UnitListSearcher(std::list<Unit*>& out,Check& c):result(out),check(c){}
    void Visit(Unit* unit){if(check(unit))result.push_back(unit);}
};
}
namespace Cell {
unsigned visits=0;
template<class Searcher>void VisitAllObjects(Player* bot,Searcher& searcher,float){++visits;for(Unit* unit:bot->map->units)searcher.Visit(unit);}
}
namespace ai {
uint32 RegisterWarnings(PlayerbotAI* ai){
    if(!ai)return 0;
    uint32 registered=0;
// INSERT_SETUP
// INSERT_PLATFORM
// INSERT_JANALAI
// INSERT_FORECAST
    return registered;
}
}
struct Fixture {
    Map map,foreign;Player bot;PlayerbotAI ai;std::deque<Unit> units;
    Fixture(){
        bot.map=&map;ai.bot=&bot;
        sSpellTemplate.entries.clear();sSpellRadiusStore.entries.clear();
        sSpellTemplate.entries[44190].EffectRadiusIndex[1]=1;
        sSpellTemplate.entries[46163].EffectRadiusIndex[1]=2;
        sSpellTemplate.entries[42630].Effect[0]=SPELL_EFFECT_SCHOOL_DAMAGE;
        sSpellTemplate.entries[42630].EffectRadiusIndex[0]=3;
        // Synthetic radii exercise the data path, not DBC accuracy.
        sSpellRadiusStore.entries[1]={8};sSpellRadiusStore.entries[2]={10};sSpellRadiusStore.entries[3]={4};
    }
    Unit& add(uint32 entry=24666,uint32 spell=44192,float x=0){
        units.emplace_back();Unit& u=units.back();u.map=&map;u.guid={uint32(units.size())};u.entry=entry;u.createdBy=spell;u.x=x;map.units.push_back(&u);return u;
    }
    Unit& warning(){Unit& u=add(10001,0);u.hasAi=true;return u;}
    unsigned run(){Cell::visits=0;ai.context.hazards.clear();return ai::RegisterWarnings(&ai);}
};
int main(){
    unsigned checks=0,failures=0,platformVisits=0,janalaiVisits=0;
    auto check=[&](bool ok,char const* label){++checks;if(!ok){++failures;std::cerr<<"FAIL "<<label<<"\n";}};
    {
        Fixture f;f.add();f.add(24666,46162);f.add(24666,1);f.add().alive=false;
        f.add(24666,44192,40.01f);f.add().world=false;f.add().map=&f.foreign;
        Unit& generic=f.warning();
        f.warning().script.remaining=0;f.warning().script.radius=std::numeric_limits<float>::quiet_NaN();
        f.warning().world=false;f.warning().creature=false;
        check(f.run()==3,"platform retains both Flamestrike warnings and the scripted warning");platformVisits=Cell::visits;
        check(f.ai.context.hazards.size()==3,"exact platform hazard count");
        if(f.ai.context.hazards.size()==3){auto const& a=f.ai.context.hazards[0];auto const& b=f.ai.context.hazards[1];auto const& c=f.ai.context.hazards[2];
            check(a.source.value==1&&a.radius==8&&a.spell==44190&&a.aura==44191&&a.ttl==2,"normal Flamestrike metadata");
            check(b.source.value==2&&b.radius==10&&b.spell==46163&&b.aura==44191,"heroic Flamestrike metadata");
            check(a.warning.clock==ai::hazard::WarningClock::AuraExpiry&&a.warning.aura==44191,"Flamestrike warning clock");
            check(c.source.value==generic.guid.value&&c.spell==17&&c.radius==6&&c.ttl==2,"script warning metadata and registration order");
            check(c.warning.clock==ai::hazard::WarningClock::ScriptForecast,"script forecast clock retained");
        }
        check(platformVisits==1,"platform shares one identical range scan");
    }
    {
        Fixture f;f.map.id=568;Unit& bomb=f.add(23920,0);bomb.aura=42629;
        f.add(23920,0).aura=0;f.warning();
        ScriptedInstance instance;Unit boss;boss.guid={99};instance.boss=&boss;f.map.instance=&instance;
        check(f.run()==2,"Janalai bomb and script warning retained");janalaiVisits=Cell::visits;
        if(f.ai.context.hazards.size()==2){auto const& a=f.ai.context.hazards[0];
            check(a.source.value==bomb.guid.value&&a.radius==4&&a.spell==42630&&a.aura==42629,"bomb damage metadata retained");
            check(a.warning.owner.value==99&&a.warning.clock==ai::hazard::WarningClock::ScriptForecast,"bomb boss forecast owner retained");
        }
        check(janalaiVisits==1,"Janalai shares one identical range scan");
    }
    {
        Fixture f;f.map.id=1;f.add();f.warning();check(f.run()==1&&Cell::visits==1,"other maps retain one generic warning scan");
        f.bot.world=false;check(f.run()==0&&Cell::visits==0,"out-of-world bot does not scan");
        f.ai.bot=nullptr;check(f.run()==0&&Cell::visits==0,"missing bot does not scan");
        check(ai::RegisterWarnings(nullptr)==0,"null AI rejected");
    }
    std::cout<<"{\"checks\":"<<checks<<",\"failures\":"<<failures<<",\"platform_scans\":"<<platformVisits<<",\"janalai_scans\":"<<janalaiVisits<<"}\n";
    return failures?1:0;
}
'''
    for name, value in fragments.items():
        fixture = fixture.replace('// INSERT_' + name, value)
    cpp = output / 'actual.cpp'
    cpp.write_text(fixture, encoding='utf-8')
    build = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1', '-g',
                            '-fsanitize=address,undefined', '-fno-pie', '-no-pie', str(cpp), '-o', str(output / 'test')],
                           text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (output / 'compile.log').write_text(build.stdout, encoding='utf-8')
    if build.returncode:
        print(build.stdout)
        return build.returncode
    result = subprocess.run([str(output / 'test')], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (output / 'results.txt').write_text(result.stdout, encoding='utf-8')
    (output / 'fragments.json').write_text(json.dumps({k: hashlib.sha256(v.encode()).hexdigest() for k, v in fragments.items()}, indent=2), encoding='utf-8')
    print(result.stdout, end='')
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
