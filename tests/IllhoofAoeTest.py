#!/usr/bin/env python3
"""Run extracted Illhoof cleave code against explicit world and cast-result stubs.

Run in local WSL Ubuntu-20.04. --source accepts an old DpsFsm.cpp for a negative
control. This checks scheduling/admission decisions, not live spell effects,
threat, navigation, or encounter behavior.
"""
import argparse
from pathlib import Path
import subprocess
import tempfile


def extract(source, marker, structure=False):
    """Extract one balanced production definition, preserving its body verbatim."""
    begin = source.index(marker)
    opening = source.index('{', begin)
    depth = 0
    for pos in range(opening, len(source)):
        if source[pos] == '{':
            depth += 1
        elif source[pos] == '}':
            depth -= 1
            if not depth:
                end = pos + 1
                if structure:
                    end = source.index(';', end) + 1
                return source[begin:end]
    raise ValueError('Unbalanced production definition: ' + marker)


STUBS = r'''
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <tuple>
#include <type_traits>
#include <vector>
#include "playerbot/TargetRulePolicy.h"
using uint32 = uint32_t;
using ObjectGuid = uint64_t;
namespace targetpolicy = ai::targetpolicy;
enum { CLASS_WARRIOR=1, CLASS_PALADIN=2, CLASS_HUNTER=3, CLASS_ROGUE=4,
       CLASS_PRIEST=5, CLASS_SHAMAN=7, CLASS_MAGE=8, CLASS_WARLOCK=9, CLASS_DRUID=11 };
enum class BotState { BOT_STATE_COMBAT };
struct Map;
struct Unit
{
    uint32 entry=0;
    ObjectGuid guid=0;
    Map* map=nullptr;
    Unit* anchor=nullptr;
    bool alive=true, world=true, combat=true, hostile=true, allowed=true, engaged=true;
    targetpolicy::IgnoreMode ignore=targetpolicy::IgnoreMode::None;
    float x=10, y=20, z=30;
    uint32 GetEntry() const { return entry; }
    ObjectGuid GetObjectGuid() const { return guid; }
    bool IsAlive() const { return alive; }
    bool IsInWorld() const { return world; }
    bool IsInCombat() const { return combat; }
    Map* GetMap() const { return map; }
    float GetPositionX() const { return x; }
    float GetPositionY() const { return y; }
    float GetPositionZ() const { return z; }
    bool IsWithinDistInMap(Unit* other, float radius) const
    {
        float const dx=x-other->x, dy=y-other->y, dz=z-other->z;
        return map==other->map && dx*dx+dy*dy+dz*dz<=radius*radius;
    }
};
struct Creature : Unit {};
struct ObjectStore
{
    std::map<ObjectGuid, Creature*> creatures;
    unsigned scans=0;
    template<class T> auto begin()
    {
        static_assert(std::is_same<T, Creature>::value, "Only creature scans are stubbed");
        ++scans;
        return creatures.begin();
    }
    template<class T> auto end()
    {
        static_assert(std::is_same<T, Creature>::value, "Only creature scans are stubbed");
        return creatures.end();
    }
};
struct Map
{
    uint32 id=532, instance=0;
    ObjectStore objects;
    ObjectStore& GetObjectsStore() { return objects; }
};
struct Group { uint32 id=0; uint32 GetId() const { return id; } };
struct Player : Unit
{
    uint32 playerClass=CLASS_WARLOCK;
    Group* group=nullptr;
    uint32 GetMapId() const { return map->id; }
    uint32 GetInstanceId() const { return map->instance; }
    uint32 getClass() const { return playerClass; }
    Group* GetGroup() const { return group; }
    bool CanAttack(Unit* unit) const { return unit->hostile; }
    bool CanReachWithMeleeAttack(Unit*) const { return true; }
};
struct PlayerbotAI
{
    bool aoe=true;
    bool HasStrategy(char const* name, BotState state) const
    { return aoe && std::string(name)=="aoe" && state==BotState::BOT_STATE_COMBAT; }
};
struct BotMem {};
struct Snapshot
{
    Player* bot=nullptr;
    Unit* target=nullptr;
    bool casting=false, gcd=false, moving=false;
};
namespace WorldTimer
{
    uint32 now=10000;
    uint32 getMSTime() { return now; }
    uint32 getMSTimeDiff(uint32 before, uint32 after) { return after-before; }
}
namespace encounteradds
{
    struct Context { Unit* anchor; };
    Context Inspect(Unit* unit) { return {unit->anchor}; }
}
namespace partypos
{
    bool EngagedByParty(Player*, Unit* unit) { return unit->engaged; }
}
struct PossibleAttackTargetsValue
{
    // World admission is supplied by the fixture; ignore bits use production policy.
    static bool AllowsTarget(Unit* unit, Player*)
    { return unit->allowed && targetpolicy::Allows(unit->ignore, false); }
};
struct Attempt
{
    ObjectGuid caster;
    std::string spell;
    Unit* target;
    bool ground;
    float x, y, z;
    bool succeeded;
};
std::vector<Attempt> attempts;
std::map<std::string, bool> castResults;
bool suppliedCastResult(char const* spell)
{
    auto const it=castResults.find(spell);
    return it==castResults.end() || it->second;
}
bool TryCast(PlayerbotAI*, BotMem*, Snapshot& s, char const* spell, Unit* target)
{
    bool const result=suppliedCastResult(spell);
    attempts.push_back({s.bot->guid, spell, target, false, 0, 0, 0, result});
    return result;
}
bool TryCastAt(PlayerbotAI*, BotMem*, Snapshot& s, char const* spell, float x, float y, float z)
{
    bool const result=suppliedCastResult(spell);
    attempts.push_back({s.bot->guid, spell, nullptr, true, x, y, z, result});
    return result;
}
bool TryCastSelf(PlayerbotAI* ai, BotMem* m, Snapshot& s, char const* spell)
{ return TryCast(ai, m, s, spell, s.bot); }
bool CastSelfCentered(PlayerbotAI* ai, BotMem* m, Snapshot& s, char const* spell)
{ return TryCastSelf(ai, m, s, spell); }
// This suite exercises Illhoof; Jan'alai's new shared-dispatch entry stays inactive.
constexpr uint32 NPC_HATCHLING=23598;
namespace janalai
{
    struct Tanks { Player* main=nullptr; Player* adds=nullptr; };
    void* ActiveInstance(Player*) { return nullptr; }
    Tanks AssignTanks(Player*) { return {}; }
    bool HeldBy(Player*, Creature*) { return false; }
}
struct AttackAction
{
    static bool WaitingForTankThreat(PlayerbotAI*, Player*, Unit*) { return false; }
};
bool TryJanalaiSeed(PlayerbotAI*, BotMem*, Snapshot&) { return false; }
namespace ai { namespace spread {
struct Point { float x,y,z; };
// INSERT_COMBAT_RULE
// INSERT_COMBAT_RULES
} }
namespace spread = ai::spread;
// INSERT_TRY_ENCOUNTER_ADD_AOE
'''


CASES = r'''
unsigned checks=0, failures=0;
void check(bool condition, std::string const& name)
{
    ++checks;
    if (!condition) { ++failures; std::cerr << "FAIL: " << name << '\n'; }
}
struct Fixture
{
    static uint32 serial;
    Map map;
    Group group;
    Creature boss, chains;
    Player mage, warlock, otherWarlock, hunter;
    PlayerbotAI ai;
    BotMem memory;
    std::vector<std::unique_ptr<Creature>> owned;
    Fixture(unsigned count=9)
    {
        uint32 const id=++serial;
        map.instance=id;
        group.id=id;
        boss.entry=15688; boss.guid=100000+id; boss.map=&map;
        chains.entry=17248; chains.guid=200000+id; chains.map=&map; chains.anchor=&boss;
        Player* players[]={&mage,&warlock,&otherWarlock,&hunter};
        uint32 const classes[]={CLASS_MAGE,CLASS_WARLOCK,CLASS_WARLOCK,CLASS_HUNTER};
        for (unsigned i=0;i<4;++i)
        {
            players[i]->guid=1000000+id*10+i;
            players[i]->map=&map; players[i]->group=&group;
            players[i]->playerClass=classes[i];
        }
        resize(count);
        attempts.clear(); castResults.clear(); WorldTimer::now=10000;
    }
    void resize(unsigned count)
    {
        map.objects.creatures.clear();
        owned.clear();
        for (unsigned i=0;i<count;++i) add();
    }
    Creature& add()
    {
        owned.emplace_back(new Creature);
        Creature& imp=*owned.back();
        imp.entry=17267; imp.guid=3000000+owned.size(); imp.map=&map;
        map.objects.creatures[imp.guid]=&imp;
        return imp;
    }
    bool run(Player& player, Unit* target, bool casting=false, bool gcd=false, bool moving=false)
    {
        Snapshot s{&player,target,casting,gcd,moving};
        return TryEncounterAddAoe(&ai,&memory,s);
    }
    bool run(Player& player) { return run(player,&boss); }
};
uint32 Fixture::serial=0;

void teammateWindows()
{
    Fixture f;
    check(f.run(f.mage),"mage starts blizzard");
    check(f.run(f.warlock),"mage does not consume warlock window at same time");
    check(f.run(f.otherWarlock),"one warlock does not consume another warlock window");
    check(f.run(f.hunter),"warlock does not consume hunter window");
    unsigned seeds=0;
    for (auto const& attempt:attempts)
        if (attempt.spell=="seed of corruption")
        {
            ++seeds;
            check(attempt.target==&f.boss && !attempt.ground,"seed targets boss explicitly");
        }
    check(seeds==2,"both warlocks attempted seed");
    check(!attempts.empty() && attempts.front().spell=="blizzard"
        && attempts.front().ground && attempts.front().x==f.boss.x
        && attempts.front().y==f.boss.y && attempts.front().z==f.boss.z,
        "ground cleave uses boss location");
}

void fallbackAndFailure()
{
    {
        Fixture f;
        check(f.run(f.mage),"fallback fixture mage starts blizzard");
        castResults["seed of corruption"]=false;
        check(f.run(f.warlock),"seed rejection falls back to rain despite teammate cast");
        check(attempts.size()==3 && attempts[1].spell=="seed of corruption"
            && !attempts[1].succeeded && attempts[2].spell=="rain of fire"
            && attempts[2].ground,"seed then rain attempt order");
        size_t const count=attempts.size();
        check(f.run(f.warlock) && attempts.size()==count+2,"successful rain adds no artificial cooldown");
    }
    {
        Fixture f;
        castResults["seed of corruption"]=false;
        castResults["rain of fire"]=false;
        check(!f.run(f.warlock),"both supplied cast rejections report failure");
        check(attempts.size()==2,"failed seed still attempts rain");
        castResults["rain of fire"]=true;
        check(f.run(f.warlock),"failed casts do not block retry at same time");
        check(attempts.size()==4,"same actor retried both spells after failure");
    }
}

void nativeCastTiming()
{
    Fixture f;
    check(f.run(f.warlock),"initial warlock cast");
    check(f.run(f.warlock) && attempts.size()==2,"same actor retries immediately when native interfaces are ready");
    WorldTimer::now+=1500;
    size_t const before=attempts.size();
    check(!f.run(f.warlock,&f.boss,true) && attempts.size()==before,"actual casting still blocks after success");
    check(!f.run(f.warlock,&f.boss,false,true) && attempts.size()==before,"actual GCD still blocks after success");
    check(f.run(f.warlock) && attempts.size()==before+1,"cleared native gates permit next cast before eight seconds");
}

void hysteresisAndSharedScan()
{
    {
        Fixture f(8);
        check(!f.run(f.warlock),"M=8 does not start at eight imps");
        f.resize(9);
        WorldTimer::now+=249;
        check(!f.run(f.warlock) && f.map.objects.scans==1,"count cache holds before 250ms");
        ++WorldTimer::now;
        check(f.run(f.warlock) && f.map.objects.scans==2,"M=8 starts at nine after 250ms");
        f.resize(5); WorldTimer::now+=8000;
        check(f.run(f.warlock),"N=5 remains active at five");
        f.resize(4); WorldTimer::now+=8000;
        check(!f.run(f.warlock),"below N stops at four");
        f.resize(5); WorldTimer::now+=8000;
        check(!f.run(f.warlock),"five does not restart stopped state");
        f.resize(8); WorldTimer::now+=8000;
        check(!f.run(f.warlock),"eight does not restart stopped state");
        f.resize(9); WorldTimer::now+=8000;
        check(f.run(f.warlock),"nine restarts stopped state");
    }
    {
        Fixture f;
        check(f.run(f.mage),"shared-cache first caster");
        f.resize(0); WorldTimer::now+=249;
        check(f.run(f.warlock) && f.map.objects.scans==1,"teammate reuses shared pack cache without a throttle");
        ++WorldTimer::now;
        check(!f.run(f.otherWarlock) && f.map.objects.scans==2,"shared pack refresh stops other caster");
    }
}

void chainAndAdmissionGates()
{
    {
        Fixture f;
        check(!f.run(f.warlock,&f.chains) && attempts.empty(),"chains keep priority over cleave");
        check(f.map.objects.scans==1,"pack still tracked while attacking chains");
        check(f.run(f.warlock),"return to boss can cleave immediately");
        f.chains.anchor=nullptr;
        check(!f.run(f.otherWarlock,&f.chains),"unrecognized add cannot cleave");
    }
    for (unsigned gate=0;gate<4;++gate)
    {
        Fixture f;
        f.ai.aoe=gate!=3;
        check(!f.run(f.warlock,&f.boss,gate==0,gate==1,gate==2)
            && attempts.empty(),"casting/gcd/moving/aoe gate "+std::to_string(gate));
        f.ai.aoe=true;
        check(f.run(f.warlock),"cleared native gate permits cast "+std::to_string(gate));
    }
    {
        Fixture f;
        f.boss.engaged=false;
        check(!f.run(f.warlock) && attempts.empty(),"boss not engaged by party");
        f.boss.engaged=true;
        f.warlock.group=nullptr;
        check(!f.run(f.warlock),"ungrouped bot does not cleave");
        f.warlock.group=&f.group;
        f.warlock.combat=false;
        check(!f.run(f.warlock),"out-of-combat bot does not cleave");
        f.warlock.combat=true;
        check(!f.run(f.warlock,nullptr),"missing target does not cleave");
        f.map.id=530;
        check(!f.run(f.warlock),"other map does not use Illhoof rule");
        f.map.id=532;
        check(f.run(f.warlock),"cleared world gates can cast immediately");
    }
}

void invalidImpCounting()
{
    for (unsigned invalid=0;invalid<10;++invalid)
    {
        Fixture f(8);
        Creature& imp=f.add();
        Map other;
        switch (invalid)
        {
            case 0: imp.entry=17248; break;
            case 1: imp.alive=false; break;
            case 2: imp.world=false; break;
            case 3: imp.combat=false; break;
            case 4: imp.x=f.boss.x+8.01f; break;
            case 5: imp.hostile=false; break;
            case 6: imp.allowed=false; break;
            case 7: imp.ignore=targetpolicy::IgnoreMode::Dps; break;
            case 8: imp.ignore=targetpolicy::IgnoreMode::All; break;
            case 9: imp.map=&other; break;
        }
        f.map.objects.creatures[0]=nullptr;
        check(!f.run(f.warlock) && attempts.empty(),"invalid ninth imp excluded "+std::to_string(invalid));
        f.resize(9); WorldTimer::now+=250;
        check(f.run(f.warlock),"valid ninth imp enables cleave "+std::to_string(invalid));
    }
    {
        Fixture f(8);
        Creature& imp=f.add();
        imp.ignore=targetpolicy::IgnoreMode::Tank;
        imp.x=f.boss.x+8;
        check(f.run(f.warlock),"ignore tank remains an AoE target for DPS at supplied 8yd boundary");
    }
}

void encounterIsolation()
{
    Fixture a;
    check(a.run(a.warlock),"first group casts");
    Fixture b(8);
    b.map.instance=a.map.instance;
    b.boss.guid=a.boss.guid;
    b.warlock.guid=a.warlock.guid;
    check(!b.run(b.warlock),"different group does not inherit active pack at eight imps");
    check(a.run(a.warlock),"first group retains active pack without cast throttle");
    b.resize(9); WorldTimer::now+=250;
    check(b.run(b.warlock),"different group independently activates at nine imps");
    Fixture c(8);
    c.group.id=a.group.id;
    c.boss.guid=a.boss.guid;
    c.warlock.guid=a.warlock.guid;
    check(!c.run(c.warlock),"different instance does not inherit active pack at eight imps");
    c.resize(9); WorldTimer::now+=250;
    check(c.run(c.warlock),"different instance independently activates at nine imps");
    Fixture d(8);
    d.map.instance=a.map.instance;
    d.group.id=a.group.id;
    d.warlock.guid=a.warlock.guid;
    check(!d.run(d.warlock),"different boss guid does not inherit active pack at eight imps");
    d.resize(9); WorldTimer::now+=250;
    check(d.run(d.warlock),"different boss independently activates at nine imps");
}

int main()
{
    teammateWindows(); fallbackAndFailure(); nativeCastTiming();
    hysteresisAndSharedScan(); chainAndAdmissionGates();
    invalidImpCounting(); encounterIsolation();
    std::cout << "{\"checks\":" << checks << ",\"failed\":" << failures
              << ",\"scope\":\"extracted production scheduling with world/cast stubs\"}\n";
    return failures ? 1 : 0;
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, help='DpsFsm.cpp override for negative controls')
    parser.add_argument('--output-dir', type=Path, help='Keep generated C++ and executable here')
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    source_path = args.source or module / 'playerbot/strategy/DpsFsm.cpp'
    source = source_path.read_text(encoding='utf-8-sig')
    policy = (module / 'playerbot/EncounterSpreadPolicy.h').read_text(encoding='utf-8-sig')
    generated = STUBS.replace('// INSERT_COMBAT_RULE',
        extract(policy, '    struct CombatRule', structure=True), 1)
    generated = generated.replace('// INSERT_COMBAT_RULES',
        extract(policy, '    inline CombatRule const* CombatRules('), 1)
    generated = generated.replace('// INSERT_TRY_ENCOUNTER_ADD_AOE',
        extract(source, '    static bool TryEncounterAddAoe('), 1) + CASES
    with tempfile.TemporaryDirectory(prefix='illhoof-aoe-') as temporary:
        output = args.output_dir or Path(temporary)
        output.mkdir(parents=True, exist_ok=True)
        cpp = output / 'IllhoofAoeTest.cpp'
        binary = output / 'IllhoofAoeTest'
        cpp.write_text(generated, encoding='utf-8')
        compiled = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
            '-Wno-missing-field-initializers', '-g', '-O1', '-fsanitize=address,undefined',
            '-fno-pie', '-no-pie', '-pthread', '-I', str(module), str(cpp), '-o', str(binary)],
            text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=60)
        if compiled.returncode:
            print(compiled.stdout, end='')
            return compiled.returncode
        result = subprocess.run([str(binary)], text=True, stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT, timeout=20)
        print(result.stdout, end='')
        return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
