#!/usr/bin/env python3
"""Compare the production healing threat gate with native threat sharing in WSL.

World objects, healing estimates and encounter assignments are test doubles.
The native threatAssist body is extracted unchanged; threat modifiers are neutral.
This does not simulate native cooldowns, spell effects or a live encounter.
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
#include <vector>
using uint8 = uint8_t;
using uint32 = uint32_t;
enum { SPELL_ATTR_EX2_NO_INITIAL_THREAT=1, SPELL_ATTR_EX_NO_THREAT=2,
       SPELL_ATTR_EX4_NO_HELPFUL_THREAT=4 };
enum SpellSchoolMask { SPELL_SCHOOL_MASK_NORMAL=0 };
struct SpellEntry { uint32 Id=27136, attrs=0; bool HasAttribute(uint32 a) const { return attrs&a; } };
SpellSchoolMask GetSpellSchoolMask(SpellEntry const*) { return SPELL_SCHOOL_MASK_NORMAL; }
struct Player;
struct Unit;
struct ThreatManager {
    Unit* owner=nullptr;
    std::map<Unit*,float> values;
    Unit* getOwner() { return owner; }
    float getThreat(Unit* u) { return values[u]; }
    void addThreat(Unit* u,float amount,bool,uint32,SpellEntry const*,bool) { values[u]+=amount; }
};
struct HostileReference {
    ThreatManager* source=nullptr; HostileReference* following=nullptr;
    ThreatManager* getSource() { return source; }
    HostileReference* next() { return following; }
};
struct HostileRefs {
    Unit* owner=nullptr; HostileReference* first=nullptr;
    HostileReference* getFirst() { return first; }
    Unit* getOwner() { return owner; }
    void threatAssist(Unit*,float,SpellEntry const*,bool,bool);
};
struct CombatManager { void TriggerCombatTimer(Unit*) {} };
struct Unit {
    virtual ~Unit() = default;
    bool alive=true, world=true, combat=true;
    bool controlled=false, attack=true;
    uint32 hp=6000, maxhp=10000, map=565, instance=1, guid=0;
    HostileRefs refs;
    CombatManager combatManager;
    bool CanEnterCombat() const { return true; }
    bool IsCrowdControlled() const { return controlled; }
    bool CanAttack(Unit*) const { return attack; }
    CombatManager& GetCombatManager() { return combatManager; }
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
    bool boss=true, random=false, tauntImmune=false;
    Creature() { threats.owner=this; }
    uint32 GetEntry() const { return 18834; }
    ThreatManager& getThreatManager() { return threats; }
};
@THREAT_ASSIST@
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
namespace ai::combatcontrol { bool IsImmuneToTaunt(Creature* c) { return c->tauntImmune; } }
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
    boss.tauntImmune=true;
    boss.threats.values[&healer]=2600;
    expect(allows(),"taunt-immune boss admits safe healing above the retired seventy-percent margin");
    boss.threats.values[&healer]=4000;
    expect(allows(),"taunt-immune boss admits healing exactly at full tank threat");
    boss.threats.values[&healer]=4001;
    expect(!allows(),"one point above full tank threat is held");
    patient.hp=3500;
    expect(allows(),"taunt-immune threshold retains emergency healing"); patient.hp=6000;
    spell.attrs=SPELL_ATTR_EX_NO_THREAT;
    expect(allows(),"taunt-immune threshold retains threatless healing"); spell.attrs=0;
    boss.tauntImmune=false;
    boss.threats.values[&healer]=2600;
    expect(allows(),"tauntable boss retains its full ordinary threshold");
    boss.threats.values[&healer]=500;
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
    // Native healing threat is shared across all eligible hostile references,
    // including ordinary mobs, using the same recipient filter as the core.
    Creature council[5]; HostileReference councilRefs[5];
    for (unsigned i=0;i<5;++i) {
        council[i].threats.values={{&healer,500},{&tank,750}};
        councilRefs[i].source=&council[i].threats;
        councilRefs[i].following=i<4?&councilRefs[i+1]:nullptr;
    }
    patient.refs.owner=&patient; patient.refs.first=councilRefs;
    auto agreesWithNative=[&] {
        bool const admitted=allows();
        std::map<ThreatManager*,std::map<Unit*,float>> saved;
        for(auto* r=patient.refs.first;r;r=r->next()) saved[r->source]=r->source->values;
        patient.refs.threatAssist(&healer,bosshealing::projected,&spell,false,false);
        bool nativeSafe=true;
        for(auto const& item:saved) {
            auto* enemy=dynamic_cast<Creature*>(item.first->owner);
            if(enemy && enemy->boss && enemy->alive && enemy->combat && !enemy->controlled
                && enemy->attack && !enemy->random && enemy->IsInMap(&patient))
                nativeSafe=nativeSafe && item.first->getThreat(&healer)<=item.first->getThreat(&tank);
            item.first->values=item.second;
        }
        return admitted==nativeSafe;
    };
    expect(agreesWithNative() && allows(),"five council bosses share one heal instead of each receiving all threat");
    for(auto& c:council) c.threats.values[&tank]=700;
    expect(agreesWithNative() && allows(),"shared threat exactly at tank threat remains allowed");
    council[4].threats.values[&tank]=699;
    expect(agreesWithNative() && !allows(),"one unsafe boss still blocks after native sharing");
    councilRefs[1].following=nullptr; council[1].boss=false;
    council[0].threats.values[&tank]=1100;
    expect(agreesWithNative() && allows(),"ordinary hostile mobs also receive their native share");
    council[1].controlled=true;
    expect(agreesWithNative() && !allows(),"crowd controlled enemies cannot dilute healing threat");
    council[1].controlled=false; council[1].attack=false;
    expect(agreesWithNative() && !allows(),"enemies unable to attack caster cannot dilute healing threat");
    council[1].attack=true; council[1].boss=true;
    councilRefs[1].source->owner=&healer;
    expect(agreesWithNative() && !allows(),"caster is excluded from native threat recipients");
    councilRefs[1].source->owner=&council[1];
    councilRefs[0].following=nullptr;
    expect(agreesWithNative() && !allows(),"single boss retains the full healing threat hold");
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
    native = header.parents[3] / 'game/Combat/HostileRefManager.cpp'
    native_source = native.read_text(encoding='utf-8-sig')
    start = native_source.index('void HostileRefManager::threatAssist(')
    end = native_source.index('\n}', start) + 2
    threat_assist = native_source[start:end].replace('HostileRefManager::', 'HostileRefs::', 1)
    fixture = FIXTURE.replace('@THREAT_ASSIST@', threat_assist)
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='boss-healing-threat-'))
    output.mkdir(parents=True, exist_ok=True)
    results = []
    variants = [('production', production)]
    if args.negative_control:
        clause = ' && !encountergroup::IsOwner(tank, boss)'
        assert production.count(clause) == 1, 'Expected one role recognition fix'
        variants.append(('old_roles', production.replace(clause, '', 1)))
        clause = 'HealingThreat(caster, target, spell, mask) / recipients'
        assert production.count(clause) == 1, 'Expected native threat sharing'
        variants.append(('unshared_threat', production.replace(clause, 'HealingThreat(caster, target, spell, mask)', 1)))
        clause = 'float const limit = tankThreat;'
        assert production.count(clause) == 1
        variants.append(('old_taunt_margin', production.replace(clause, 'float const limit = tankThreat * (combatcontrol::IsImmuneToTaunt(boss) ? 0.70f : 1.0f);', 1)))
    for name, code in variants:
        cpp, binary = output / (name + '.cpp'), output / name
        cpp.write_text(fixture.replace('@ALLOWS@', code), encoding='utf-8')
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
        if name == 'unshared_threat' and (run.returncode != 1 or 'five council bosses' not in run.stdout):
            raise RuntimeError('Unshared threat must fail the native council sharing case')
        if name == 'old_taunt_margin' and (run.returncode != 1 or 'retired seventy-percent' not in run.stdout):
            raise RuntimeError('Retired margin must fail the full tank-threat contract')
    (output / 'result.json').write_text(json.dumps({
        'production_source_sha256': hashlib.sha256(production.encode()).hexdigest(),
        'native_threat_assist_sha256': hashlib.sha256(threat_assist.encode()).hexdigest(),
        'results': results, 'scope': 'Production Allows and native threatAssist; neutral threat modifiers; mocked world and roles; no gameplay',
    }, indent=2) + '\n')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
