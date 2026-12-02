#!/usr/bin/env python3
"""Execute extracted Jan'alai registration and production Hazard lifecycle code.

Run in WSL: python3 tests/JanalaiBombHazardTest.py [--output-dir PATH]
World/grid/spell stores are explicit fixtures. This is not a server, native
spell, pathfinding or encounter test. --source supports negative controls.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import tempfile


def block(source, marker):
    """Return one balanced C++ block, ignoring comments and string literals."""
    start = source.index(marker)
    brace = source.index('{', start)
    depth, pos, mode = 1, brace + 1, ''
    while depth:
        if pos >= len(source):
            raise ValueError('Unclosed C++ block: ' + marker)
        c, pair = source[pos], source[pos:pos + 2]
        if mode == '//':
            if c == '\n':
                mode = ''
        elif mode == '/*':
            if pair == '*/':
                mode = ''
                pos += 1
        elif mode in ('"', "'"):
            if c == '\\':
                pos += 1
            elif c == mode:
                mode = ''
        elif pair in ('//', '/*'):
            mode = pair
            pos += 1
        elif c in ('"', "'"):
            mode = c
        elif c == '{':
            depth += 1
        elif c == '}':
            depth -= 1
        pos += 1
    return source[start:pos]


STUBS = r'''
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <iostream>
#include <list>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>
using uint8=uint8_t; using uint32=uint32_t; using uint64=uint64_t;
time_t now=100;
time_t TestTime(time_t*) { return now; }
#define time TestTime
struct ObjectGuid {
    uint64 value=0;
    ObjectGuid()=default; ObjectGuid(uint64 v):value(v){}
    bool IsEmpty() const{return !value;} bool IsDynamicObject() const{return false;}
    bool IsGameObject() const{return false;} bool IsUnit() const{return value!=0;}
    uint32 GetEntry() const{return 23920;}
    bool operator==(ObjectGuid o) const{return value==o.value;}
    bool operator<(ObjectGuid o) const{return value<o.value;}
};
struct Unit; struct Player; struct PlayerbotAI; struct DynamicObject;
using Creature=Unit; constexpr uint32 NPC_JANALAI=23578;
struct InstanceData { virtual ~InstanceData()=default; };
struct ScriptedInstance:InstanceData { Creature* GetSingleCreatureFromStorage(uint32,bool){return nullptr;} };
struct Map {
    uint32 id=568, instance=1;
    std::map<ObjectGuid,Unit*> units;
    uint32 GetId() const{return id;} uint32 GetInstanceId() const{return instance;}
    DynamicObject* GetDynamicObject(ObjectGuid) const{return nullptr;}
    InstanceData* GetInstanceData() const{return nullptr;}
};
struct WorldObject {
    Map* map=nullptr; float x=0,y=0,z=0; bool world=true;
    bool IsInWorld() const{return world;} Map* GetMap() const{return map;}
    uint32 GetMapId() const{return map->id;}
    bool IsWithinDistInMap(WorldObject const* o,float r) const {
        return map==o->map && (x-o->x)*(x-o->x)+(y-o->y)*(y-o->y)+(z-o->z)*(z-o->z)<=r*r;
    }
};
struct Unit:WorldObject {
    uint32 entry=23920; ObjectGuid guid; bool alive=true;
    // Bombs are deliberately idle, unattackable and outside LOS in this fixture.
    bool attackable=false, combat=false, los=false;
    std::set<uint32> auras{42629};
    bool IsAlive() const{return alive;} uint32 GetEntry() const{return entry;}
    bool HasAura(uint32 id) const{return auras.count(id);}
    ObjectGuid GetObjectGuid() const{return guid;}
};
struct Player:Unit {
    PlayerbotAI* ai=nullptr; PlayerbotAI* GetPlayerbotAI() const{return ai;}
    Map* FindMap() const{return map;}
    float GetObjectBoundingRadius() const{return 0.5f;}
};
struct DynamicObject:WorldObject {uint32 GetSpellId() const{return 0;}};
struct WorldPosition {
    WorldObject const* object=nullptr;
    WorldPosition()=default;
    explicit WorldPosition(WorldObject const* o):object(o){}
    explicit operator bool() const{return object!=nullptr;}
    bool operator==(WorldPosition const& o) const{return object==o.object;}
    uint32 getMapId() const{return object?object->GetMapId():0;}
    float getX() const{return object->x;} float getY() const{return object->y;}
    float getZ() const{return object->z;}
};
namespace hazard {
// MODEL
}
namespace ai {
// HAZARD_CLASS
// HAZARD_POSITION
}
namespace ai {
// Storage interface only: the native value/liveness dispatch is tested separately.
struct StoredHazardsValue {
    std::list<Hazard>& value;
    explicit StoredHazardsValue(std::list<Hazard>& list):value(list){}
    void Add(Hazard);
};
}
struct AiObjectContext {std::list<ai::Hazard> stored;ai::StoredHazardsValue value{stored};};
struct PlayerbotAI {
    Player* bot=nullptr; AiObjectContext context; AiObjectContext* attachedContext=nullptr;
    Player* GetBot() const{return bot;} AiObjectContext* GetAiObjectContext(){return attachedContext?attachedContext:&context;}
    Unit* GetUnit(ObjectGuid guid) const {
        auto it=bot->map->units.find(guid);
        return it==bot->map->units.end()?nullptr:it->second;
    }
    WorldObject* GetGameObject(ObjectGuid) const{return nullptr;}
    static bool IsTank(Player*){return false;} bool IsMelee(Player*) const{return false;}
};
namespace enemyground {float TankRadius(Player*,WorldObject const*,float r){return r;}}
namespace ai {
namespace shareddamage {bool IsExclusionAura(uint32,uint32,uint32){return false;}}
struct AddHazardValue {PlayerbotAI* ai; void Set(Hazard);};
struct HazardsValue {PlayerbotAI* ai; Player* bot; std::list<HazardPosition> Calculate();};
}
template<class T> ai::StoredHazardsValue* AiAliveValue(AiObjectContext* context,std::string const&) {
    return context?&context->value:nullptr;
}
#define AI_VALUE(type,name) context->stored
#define SET_AI_VALUE(type,name,value) (context->stored=(value))
// HAZARD_METHODS
template<class T> void AiSetValue(AiObjectContext* context,char const* name,T value) {
    if(std::string(name)!="add hazard") throw std::string("unexpected value");
    PlayerbotAI adapter; adapter.attachedContext=context;
    ai::AddHazardValue{&adapter}.Set(std::move(value));
}
constexpr uint8 MAX_EFFECT_INDEX=3;
constexpr uint32 SPELL_EFFECT_SCHOOL_DAMAGE=2;
struct SpellEntry {uint32 Effect[3]={}; uint32 EffectRadiusIndex[3]={};};
struct SpellRadiusEntry {float Radius=0;};
struct SpellStore {
    std::map<uint32,SpellEntry> entries; std::vector<uint32> lookups;
    template<class T> T const* LookupEntry(uint32 id) {
        lookups.push_back(id); auto it=entries.find(id);
        return it==entries.end()?nullptr:&it->second;
    }
} sSpellTemplate;
struct RadiusStore {
    std::map<uint32,SpellRadiusEntry> entries; std::vector<uint32> lookups;
    SpellRadiusEntry const* LookupEntry(uint32 id) {
        lookups.push_back(id); auto it=entries.find(id);
        return it==entries.end()?nullptr:&it->second;
    }
} sSpellRadiusStore;
float GetSpellRadius(SpellRadiusEntry const* r){return r?r->Radius:0.0f;}
namespace MaNGOS {
// GRID_CHECK
template<class Check> struct UnitListSearcher {
    std::list<Unit*>& out; Check& check;
    UnitListSearcher(std::list<Unit*>& o,Check& c):out(o),check(c){}
    void Visit(Unit* unit){if(check(unit))out.push_back(unit);}
};
}
namespace Cell {
template<class Searcher> void VisitAllObjects(Player* player,Searcher& searcher,float) {
    for(auto const& entry:player->map->units)searcher.Visit(entry.second);
}
}
using ai::Hazard;
uint32 RegisterBombHazards(PlayerbotAI* ai) {
    if(!ai)return 0;
    uint32 registered=0;
// REGISTRATION_SETUP
// REGISTRATION
    return registered;
}
'''


CASES = r'''
unsigned checks=0, failures=0;
void check(bool condition,std::string const& name) {
    ++checks; if(!condition){++failures;std::cerr<<"FAIL: "<<name<<'\n';}
}
struct Fixture {
    Map map; Player bot; PlayerbotAI ai;
    std::list<Unit> units;
    Fixture() {
        now=100; bot.map=&map; bot.ai=&ai; ai.bot=&bot;
        sSpellTemplate={}; sSpellRadiusStore={};
        // DBC facts: 42630 effect0 SCHOOL_DAMAGE, radius index26 = 4yd.
        sSpellTemplate.entries[42630]={{2,0,0},{26,0,0}};
        // 42631 is the huge detonation selector, never the damage footprint.
        sSpellTemplate.entries[42631]={{3,0,0},{28,0,0}};
        sSpellRadiusStore.entries[26]={4.0f};
        sSpellRadiusStore.entries[28]={50000.0f};
    }
    Unit& add(float x=0) {
        units.emplace_back(); Unit& unit=units.back();
        unit.map=&map; unit.guid=ObjectGuid(units.size()); unit.x=x;
        map.units[unit.guid]=&unit; return unit;
    }
    uint32 run(){return RegisterBombHazards(&ai);}
    std::list<ai::HazardPosition> active(){return ai::HazardsValue{&ai,&bot}.Calculate();}
};
void admissionAndSources() {
    Fixture f; Unit& first=f.add(); Unit& second=f.add(2); f.add(35);
    f.add().entry=23921; f.add().auras.clear(); f.add().alive=false;
    f.add().world=false; f.add(41);
    Map other; f.add().map=&other;
    check(f.run()==3,"all nearby marked bombs, including remote route obstacles");
    check(f.ai.context.stored.size()==3,"overlapping bombs retain distinct source GUIDs");
    for(auto const& h:f.ai.context.stored) {
        check(h.GetKind()==hazard::HazardKind::GroundAoe && h.GetSpell()==42630,"ground damage identity");
        check(h.GetRadius()==4 && h.GetCenterRadius(&f.bot)==4.5f,"DBC radius plus body once");
        check(h.IsValid(&f.ai),"live marked unattackable idle bomb remains valid");
    }
    check(!first.attackable && !first.combat && !first.los,"fixture does not grant combat/attack/LOS admission");
    now+=1; check(f.run()==3 && f.ai.context.stored.size()==3,"rescan renews without duplicating");
    check(f.active().size()==3,"production hazards calculation publishes every bomb");
    second.auras.clear();
    check(f.active().size()==2 && f.ai.context.stored.size()==2,"aura removed at blast clears before despawn");
    check(f.run()==2 && f.ai.context.stored.size()==2,"remaining live model is not re-registered");
    first.alive=false;
    check(f.active().size()==1,"dead source immediately invalidates");
    for(auto& unit:f.units) unit.world=false;
    check(f.active().empty() && f.run()==0,"out-of-world sources clear and cannot renew");
    check(sSpellTemplate.lookups==std::vector<uint32>(4,42630),"every spell lookup selects damage 42630");
    check(sSpellRadiusStore.lookups==std::vector<uint32>(4,26),"radius never comes from 42631 selector");
}
void lifetime() {
    Fixture f; Unit& bomb=f.add(); check(f.run()==1,"warning starts hazard before blast");
    for(unsigned i=0;i<12;++i) {
        ++now; check(f.run()==1 && f.active().size()==1,"long warning renews short TTL");
    }
    now+=3;
    check(f.active().empty(),"missing rescans expire short TTL");
    check(f.run()==1 && f.active().size()==1,"still-active marker can be reacquired");
    f.map.units.erase(bomb.guid);
    check(f.active().empty(),"despawned source clears before TTL");
}
void radiusAndIsolation() {
    {
        Fixture f; f.add(); f.map.id=585;
        check(f.run()==0 && sSpellTemplate.lookups.empty(),"map568-only registration");
        f.map.id=568; f.bot.world=false;
        check(f.run()==0,"out-of-world observer");
        check(RegisterBombHazards(nullptr)==0,"null AI");
    }
    {
        Fixture f; f.add(); sSpellRadiusStore.entries[26]={6.75f};
        check(f.run()==1 && f.ai.context.stored.front().GetRadius()==6.75f,"current store radius overrides local 4yd fact");
        sSpellTemplate.entries[42630]={{0,2,2},{28,77,78}};
        sSpellRadiusStore.entries[77]={3.0f}; sSpellRadiusStore.entries[78]={7.5f};
        check(f.run()==1 && f.ai.context.stored.front().GetRadius()==7.5f,"all actual damage effects, ignores non-damage huge radius");
        check(sSpellRadiusStore.lookups==std::vector<uint32>({26,77,78}),"indices come from loaded damage effects");
    }
    for(unsigned invalid=0;invalid<5;++invalid) {
        Fixture f; f.add();
        if(invalid==0)sSpellTemplate.entries.erase(42630);
        if(invalid==1)sSpellRadiusStore.entries.erase(26);
        if(invalid==2)sSpellRadiusStore.entries[26]={0};
        if(invalid==3)sSpellRadiusStore.entries[26]={-1};
        if(invalid==4)sSpellTemplate.entries[42630].Effect[0]=0;
        check(f.run()==0 && f.ai.context.stored.empty(),"missing/non-positive damage radius has no guessed fallback "+std::to_string(invalid));
    }
}
int main() {
    admissionAndSources(); lifetime(); radiusAndIsolation();
    std::cout<<"{\"checks\":"<<checks<<",\"failed\":"<<failures
             <<",\"scope\":\"production registration fragment, grid check and Hazard lifecycle with world/spell stubs\"}\n";
    return failures?1:0;
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, help='AoeValues.cpp override for negative controls')
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--cxx', default='g++')
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    repo = module.parents[2]
    paths = {
        'registration': args.source or module / 'playerbot/strategy/values/AoeValues.cpp',
        'hazards': module / 'playerbot/strategy/values/HazardsValue.cpp',
        'header': module / 'playerbot/strategy/values/HazardsValue.h',
        'model': module / 'playerbot/HazardModel.h',
        'grid': repo / 'src/game/Grids/GridNotifiers.h',
    }
    sources = {key: path.read_text(encoding='utf-8-sig') for key, path in paths.items()}
    registration = block(sources['registration'], 'uint32 HostileAoeValue::RegisterHostileAoeHazards(')
    setup_start = registration.index('    float const summonScanRange =')
    setup_end = registration.index("    // Flamestrike", setup_start)
    extracted = {
        'REGISTRATION_SETUP': registration[setup_start:setup_end],
        'REGISTRATION': block(registration, '    if (summonBot->GetMapId() == 568)'),
        'HAZARD_CLASS': block(sources['header'], '    class Hazard\n') + ';',
        'HAZARD_POSITION': block(sources['header'], '    struct HazardPosition\n') + ';',
        'GRID_CHECK': block(sources['grid'], '    class AnyUnitInObjectRangeCheck\n') + ';',
    }
    extracted['MODEL'] = '\n'.join((
        block(sources['model'], '    enum class HazardKind') + ';',
        block(sources['model'], '    enum class WarningClock') + ';',
        block(sources['model'], '    struct Warning') + ';',
        block(sources['model'], '    struct Hazard\n') + ';',
        re.search(r'constexpr float HAZARD_MARGIN\s*=\s*[^;]+;', sources['model']).group(0),
    ))
    extracted['HAZARD_METHODS'] = '\n'.join(block(sources['hazards'], marker) for marker in (
        'Hazard::Hazard(const ObjectGuid&', 'bool Hazard::operator==(',
        'float Hazard::GetCenterRadius(', 'bool Hazard::GetPosition(',
        'bool Hazard::IsExpired(', 'bool Hazard::IsValid(',
        'const WorldObject* Hazard::GetObject(', 'void StoredHazardsValue::Add(', 'void AddHazardValue::Set(',
        'std::list<HazardPosition> HazardsValue::Calculate(',
    ))
    extracted['HAZARD_METHODS'] = 'namespace ai {\n' + extracted['HAZARD_METHODS'] + '\n}'
    generated = STUBS
    for key, value in extracted.items():
        generated = generated.replace('// ' + key + '\n', value + '\n', 1)
    generated += CASES
    with tempfile.TemporaryDirectory(prefix='janalai-bomb-hazard-') as temporary:
        out = args.output_dir or Path(temporary)
        out.mkdir(parents=True, exist_ok=True)
        cpp, binary = out / 'JanalaiBombHazardTest.cpp', out / 'JanalaiBombHazardTest'
        cpp.write_text(generated, encoding='utf-8')
        manifest = {key: hashlib.sha256(value.encode()).hexdigest() for key, value in extracted.items()}
        (out / 'extracted_sha256.json').write_text(json.dumps(manifest, indent=2) + '\n', encoding='utf-8')
        compiled = subprocess.run([
            args.cxx, '-std=c++17', '-Wall', '-Wextra', '-Werror', '-g', '-O1',
            '-fsanitize=address,undefined', '-fno-pie', '-no-pie', str(cpp), '-o', str(binary),
        ], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=60)
        if compiled.returncode:
            print(compiled.stdout, end='')
            return compiled.returncode
        result = subprocess.run([str(binary)], text=True, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, timeout=20)
        print(result.stdout, end='')
        return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
