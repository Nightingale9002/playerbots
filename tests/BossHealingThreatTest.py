#!/usr/bin/env python3
"""Execute the production healing threat gate against encounter role facts in WSL.

World objects, healing estimates and encounter assignments are test doubles.
This does not simulate native cooldowns, threat generation or a live encounter.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


FIXTURE = r'''
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
using uint8 = uint8_t;
using uint32 = uint32_t;
enum { SPELL_ATTR_EX2_NO_INITIAL_THREAT=1, SPELL_ATTR_EX_NO_THREAT=2,
       SPELL_ATTR_EX4_NO_HELPFUL_THREAT=4 };
struct SpellEntry { uint32 Id=27136, attrs=0; bool HasAttribute(uint32 a) const { return attrs&a; } };
struct Player;
struct Unit;
struct ThreatManager {
    Unit* owner=nullptr;
    std::map<Unit*,float> values;
    Unit* getOwner() { return owner; }
    float getThreat(Unit* u) { return values[u]; }
};
struct HostileReference {
    ThreatManager* source=nullptr; HostileReference* following=nullptr;
    ThreatManager* getSource() { return source; }
    HostileReference* next() { return following; }
};
struct HostileRefs { HostileReference* first=nullptr; HostileReference* getFirst() { return first; } };
struct Unit {
    virtual ~Unit() = default;
    bool alive=true, world=true, combat=true;
    uint32 hp=6000, maxhp=10000, map=565, instance=1, guid=0;
    HostileRefs refs;
    bool IsInWorld() const { return world; }
    bool IsInCombat() const { return combat; }
    bool IsAlive() const { return alive; }
    virtual bool IsPlayer() const { return false; }
    uint32 GetHealth() const { return hp; }
    uint32 GetMaxHealth() const { return maxhp; }
    float GetHealthPercent() const { return 100.f*hp/maxhp; }
    uint32 GetMapId() const { return map; }
    uint32 GetGUIDLow() const { return guid; }
    bool IsInMap(Unit const* u) const { return map==u->map && instance==u->instance; }
    HostileRefs& getHostileRefManager() { return refs; }
};
struct Creature: Unit {
    ThreatManager threats;
    bool boss=true, controlled=false, attack=true, random=false;
    Creature() { threats.owner=this; }
    bool IsCrowdControlled() const { return controlled; }
    bool CanAttack(Unit*) const { return attack; }
    uint32 GetEntry() const { return 18834; }
    ThreatManager& getThreatManager() { return threats; }
};
struct GroupReference {
    Player* player=nullptr; GroupReference* following=nullptr;
    Player* getSource() { return player; }
    GroupReference* next() { return following; }
};
struct Group { GroupReference* first=nullptr; GroupReference* GetFirstMember() { return first; } };
struct Player: Unit {
    bool tank=false;
    Group* group=nullptr;
    bool IsPlayer() const override { return true; }
    Group* GetGroup() { return group; }
};
struct PlayerbotAI { static bool IsTank(Player const* p) { return p->tank; } };
namespace WorldTimer { uint32 getMSTime() { return 1; } }
struct Logger { template<class... T> void outString(char const*,T...) {} } sLog;
namespace ai::bosshealpriority { bool NeedsHealing(Unit*) { return false; } }
namespace ai::delrissa { bool RandomThreat(Creature* c) { return c->random; } }
namespace ai::encountergroup {
    std::map<Unit*,std::set<Player*>> owners;
    bool IsOwner(Player* player, Unit* boss) { return owners[boss].count(player); }
    Player* Owner(Player*,Unit* boss) { return owners[boss].empty()?nullptr:*owners[boss].begin(); }
    Player* FullHealthPatient(Player*) { return nullptr; }
}
namespace ai::bosshealing {
    float projected=1000;
    float HealingThreat(Unit*,Unit*,SpellEntry const*,uint8) { return projected; }
    bool IsBoss(Creature const* c) { return c->boss; }
@ALLOWS@
}
unsigned checks=0, failures=0;
void expect(bool value, char const* name) {
    ++checks;
    if(!value) { ++failures; std::printf("FAIL %s\n",name); }
}
int main() {
    using namespace ai;
    unsetenv("BOT_KARA_AUDIT");
    Player healer, patient, tank, mage, warlock, second;
    tank.tank=true;
    GroupReference r4{&second}, r3{&warlock,&r4}, r2{&mage,&r3}, r1{&tank,&r2};
    Group group{&r1}; healer.group=&group;
    Creature boss; HostileReference ref{&boss.threats}; patient.refs.first=&ref;
    SpellEntry spell;
    boss.threats.values={{&healer,500},{&tank,100},{&mage,8000},{&warlock,9000},{&second,7000}};
    auto allows=[&]{return bosshealing::Allows(&healer,&healer,&patient,&spell,7);};
    encountergroup::owners[&boss]={&mage};
    expect(allows(),"assigned mage with established threat admits ordinary healing");
    encountergroup::owners[&boss]={&warlock};
    expect(allows(),"assigned warlock with established threat admits ordinary healing");
    encountergroup::owners[&boss]={&warlock,&second}; warlock.alive=false;
    expect(allows(),"living co-owner supplies threat when other holder is dead");
    warlock.alive=true; encountergroup::owners.clear();
    expect(!allows(),"unassigned damage dealers do not bypass real threat hold");
    boss.threats.values[&tank]=5000;
    expect(allows(),"ordinary tank still admits safe healing without assignments");
    boss.threats.values[&tank]=100; encountergroup::owners[&boss]={&mage};
    boss.threats.values[&mage]=1000;
    expect(!allows(),"assigned tank with insufficient threat still holds healing");
    boss.threats.values[&mage]=1500;
    expect(allows(),"exact threat boundary retains existing comparison");
    boss.threats.values[&mage]=8000; mage.alive=false;
    expect(!allows(),"dead assigned owner cannot lend threat"); mage.alive=true;
    mage.world=false; expect(!allows(),"offline assigned owner cannot lend threat"); mage.world=true;
    mage.instance=2; expect(!allows(),"another instance cannot lend threat"); mage.instance=1;
    boss.threats.values[&mage]=100; patient.hp=3500;
    expect(allows(),"existing emergency health exemption remains"); patient.hp=6000;
    spell.attrs=SPELL_ATTR_EX_NO_THREAT;
    expect(allows(),"threatless spell exemption remains"); spell.attrs=0;
    boss.controlled=true; expect(allows(),"crowd controlled boss remains excluded"); boss.controlled=false;
    Creature other; HostileReference otherRef{&other.threats}; ref.following=&otherRef;
    other.threats.values={{&healer,500},{&tank,100}}; boss.threats.values[&mage]=8000;
    expect(!allows(),"another unsafe boss still blocks healing despite safe assigned boss");
    ref.following=nullptr;
    std::printf("checks=%u failures=%u\n",checks,failures);
    return failures?1:0;
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--negative-control', action='store_true')
    args = parser.parse_args()
    header = Path(__file__).resolve().parents[1] / 'playerbot/BossHealingThreat.h'
    source = header.read_text(encoding='utf-8-sig')
    production = source[source.index('    inline bool Allows('):source.rfind('\n}')]
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='boss-healing-threat-'))
    output.mkdir(parents=True, exist_ok=True)
    results = []
    variants = [('production', production)]
    if args.negative_control:
        clause = ' && !encountergroup::IsOwner(tank, boss)'
        assert production.count(clause) == 1, 'Expected one role recognition fix'
        variants.append(('old_roles', production.replace(clause, '', 1)))
    for name, code in variants:
        cpp, binary = output / (name + '.cpp'), output / name
        cpp.write_text(FIXTURE.replace('@ALLOWS@', code), encoding='utf-8')
        compile_result = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                                         '-fsanitize=address,undefined', '-fno-pie', '-no-pie', '-g',
                                         str(cpp), '-o', str(binary)], capture_output=True, text=True)
        (output / (name + '.compile.log')).write_text(compile_result.stdout + compile_result.stderr)
        compile_result.check_returncode()
        run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
        (output / (name + '.log')).write_text(run.stdout + run.stderr)
        print(name + ': ' + run.stdout.strip())
        results.append({'variant': name, 'returncode': run.returncode, 'output': run.stdout})
        if name == 'production' and run.returncode:
            return run.returncode
        if name == 'old_roles' and (run.returncode != 1 or 'assigned mage' not in run.stdout
                                    or 'assigned warlock' not in run.stdout):
            raise RuntimeError('Old role selection must fail the assigned tank cases')
    (output / 'result.json').write_text(json.dumps({
        'production_source_sha256': hashlib.sha256(production.encode()).hexdigest(),
        'results': results, 'scope': 'Production Allows; mocked world, role and threat facts; no gameplay',
    }, indent=2) + '\n')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
