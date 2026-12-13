#!/usr/bin/env python3
"""Compile the production autoattack scanner against controlled world APIs.

Run with Python 3 and g++ in local WSL. World perception, reachability and the
existing attack/threat admission APIs are fixtures; this is not gameplay.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    relative = 'playerbot/PlayerbotAI.cpp'
    source = (module / relative).read_text(encoding='utf-8-sig')
    signature = 'bool PlayerbotAI::TryAutoAttack()'
    start = source.index(signature)
    opening = source.index('{', start)
    depth, end = 1, opening + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    function = source[start:end]
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='autoattack-'))
    output.mkdir(parents=True, exist_ok=True)
    fixture = r'''
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <iostream>
#include <list>
#include <map>
#include <string>
#include <vector>
using uint32 = uint32_t;
using ObjectGuid = int;
constexpr int TYPEID_UNIT = 1, TYPEID_PLAYER = 2;
enum class BotState { BOT_STATE_NON_COMBAT, BOT_STATE_COMBAT };
struct Group { uint32 id = 7; uint32 GetId() const { return id; } } group;
struct Camera { void* GetBody() { return nullptr; } } camera;
struct Unit {
    virtual ~Unit() = default;
    int guid = 1, type = TYPEID_UNIT, map = 0;
    bool alive = true, world = true, safe = true, civilian = false;
    bool attackable = true, hostile = true, controlled = false, allowed = true;
    bool baseValid = true, formationAdmitted = true, visible = true, los = true;
    bool reachable = true, threatHold = false, immune = false, skipped = false;
    float distance = 5.f;
    int GetTypeId() const { return type; }
    bool IsAlive() const { return alive; }
    bool IsInWorld() const { return world; }
    bool IsInMap(Unit* other) const { return map == other->map; }
    bool IsCrowdControlled() const { return controlled; }
    bool IsVisibleForOrDetect(Unit*, void*, bool) const { return visible; }
};
struct Creature : Unit { bool IsCivilian() const { return civilian; } };
struct Player : Unit {
    Player() { type = TYPEID_PLAYER; }
    Group* group = &::group;
    Unit* victim = nullptr;
    bool mounted = false, combat = false, heal = false;
    float aggro = 18.f;
    Group* GetGroup() { return group; }
    Unit* GetVictim() { return victim; }
    bool IsMounted() const { return mounted; }
    bool IsInCombat() const { return combat; }
    bool CanAttack(Unit* target) const { return target->attackable; }
    bool CanAttackOnSight(Unit* target) const { return target->attackable && target->hostile; }
    bool IsWithinLOSInMap(Unit* target, bool) const { return target->los; }
    float GetDistance(Unit* target) const { return target->distance; }
    float GetAttackDistance(Unit*) const { return aggro; }
    Camera& GetCamera() { return camera; }
};
template<class T> struct Value { T value{}; T Get() { return value; } };
struct AiObjectContext {
    Value<ObjectGuid> current;
    template<class T> Value<T>* GetValue(const char*) { return &current; }
};
std::vector<Unit*> nearby;
std::map<int, Unit*> units;
int scans = 0, attacks = 0, validations = 0;
bool admissionBypassed = false, attackAccepted = true;
Unit* attacked = nullptr;
time_t now = 100;
time_t AutoAttackTime(time_t*) { return now; }
struct { float sightDistance = 60.f; } sPlayerbotAIConfig;
struct PlayerbotAI {
    Player* bot;
    AiObjectContext* aiObjectContext;
    std::atomic<uint32> autoAttackGroup{7};
    time_t nextAutoAttackScan = 0;
    bool movable = true, stay = false, offdps = false;
    bool pulling = false;
    BotState state = BotState::BOT_STATE_NON_COMBAT;
    bool TryAutoAttack();
    bool IsSafe(Unit* target) { return target->safe && target->map == bot->map; }
    bool CanMove() { return movable; }
    bool HasStrategy(const char* name, BotState) {
        return std::string(name) == "stay" ? stay : offdps;
    }
    bool IsStateActive(BotState other) { return state == other; }
    bool IsHeal(Player* player) { return player->heal; }
    Unit* GetUnit(ObjectGuid guid) { return units.count(guid) ? units[guid] : nullptr; }
    Player* GetMaster() { return nullptr; }
};
struct PullStrategy {
    static PullStrategy* Get(PlayerbotAI* ai) { return ai->pulling ? &pull : nullptr; }
    bool HasTarget() { return true; }
    static PullStrategy pull;
};
PullStrategy PullStrategy::pull;
struct PossibleTargetsValue {
    static bool IsValid(Unit* target, Player* bot, bool, bool ignoreCandidateAdmission) {
        ++validations;
        admissionBypassed = ignoreCandidateAdmission;
        return target->baseValid && target->world && target->alive && target->IsInMap(bot)
            && (ignoreCandidateAdmission || target->formationAdmitted);
    }
};
struct PossibleAttackTargetsValue {
    static bool AllowsTarget(Unit* target, Player*) { return target->allowed; }
    static bool AllowsDamageTarget(Unit* target, Player* bot) { return AllowsTarget(target, bot) && !target->immune; }
    static bool CanReachTarget(Unit* target, Player*) { return target->reachable; }
};
namespace dpsfsm {
    bool IsSkippedDamageTarget(Player*, Unit* target) { return target->skipped; }
}
struct AttackAction {
    AttackAction(PlayerbotAI*, const char*) {}
    static bool WaitingForTankThreat(PlayerbotAI*, Player*, Unit* target) { return target->threatHold; }
    bool AttackOrdered(Player*, Unit* target) { ++attacks; attacked = target; return attackAccepted; }
};
namespace MaNGOS {
    struct AnyUnitInObjectRangeCheck {
        Player* bot;
        float range;
        AnyUnitInObjectRangeCheck(Player* bot, float range) : bot(bot), range(range) {}
        bool operator()(Unit* unit) { return unit->IsInMap(bot) && unit->distance <= range; }
    };
    template<class T> struct UnitListSearcher {
        std::list<Unit*>& targets;
        T& check;
        UnitListSearcher(std::list<Unit*>& targets, T& check) : targets(targets), check(check) {}
    };
}
namespace Cell {
    template<class T> void VisitAllObjects(Player*, T& searcher, float) {
        ++scans;
        for (Unit* unit : nearby) if (unit && searcher.check(unit)) searcher.targets.push_back(unit);
    }
}
#define time AutoAttackTime
'''
    fixture += function + '\n#undef time\n'
    fixture += r'''
int main() {
    int checks = 0;
    auto check = [&](const char* name, bool result) {
        ++checks;
        if (!result) { std::cerr << "FAIL " << name << '\n'; std::exit(1); }
        std::cout << "PASS " << name << '\n';
    };
    Player bot;
    AiObjectContext context;
    PlayerbotAI ai{&bot, &context};
    Creature near, far, current;
    near.guid = 1; far.guid = 2; current.guid = 3;
    auto reset = [&] {
        bot = Player{}; near = Creature{}; far = Creature{}; current = Creature{};
        near.guid = 1; far.guid = 2; current.guid = 3;
        near.distance = 4; far.distance = 9; current.distance = 30;
        context.current.value = 0;
        ai.autoAttackGroup.store(7); group.id = 7; ai.nextAutoAttackScan = 0;
        ai.movable = true; ai.stay = ai.offdps = ai.pulling = false;
        ai.state = BotState::BOT_STATE_NON_COMBAT;
        nearby = {&far, &near}; units = {{1, &near}, {2, &far}, {3, &current}};
        scans = attacks = validations = 0; attacked = nullptr;
        attackAccepted = true; admissionBypassed = false; now = 100;
    };
    reset(); ai.autoAttackGroup.store(0);
    check("disabled mode performs no scan or attack", !ai.TryAutoAttack() && !scans && !attacks);
    reset(); bot.group = nullptr;
    check("leaving group disables mode", !ai.TryAutoAttack() && !ai.autoAttackGroup.load() && !scans);
    reset(); group.id = 8;
    check("changing group disables mode", !ai.TryAutoAttack() && !ai.autoAttackGroup.load() && !scans);
    reset();
    check("chooses nearest legal enemy from unsorted world scan", ai.TryAutoAttack() && attacked == &near);
    reset(); bot.combat = true; ai.state = BotState::BOT_STATE_COMBAT;
    check("combat without target reacquires nearby enemy", ai.TryAutoAttack() && attacked == &near);
    reset(); current.alive = false; bot.victim = &current; context.current.value = 3;
    bot.combat = true; ai.state = BotState::BOT_STATE_COMBAT;
    check("dead victim and current target allow combat reacquisition", ai.TryAutoAttack() && attacked == &near);
    reset(); bot.victim = &current;
    check("existing live victim is retained beyond acquisition radius", !ai.TryAutoAttack() && !scans);
    reset(); context.current.value = 3;
    check("existing admitted live current target is retained", !ai.TryAutoAttack() && !scans);
    reset(); current.controlled = true; bot.victim = &current; context.current.value = 3;
    check("controlled old target does not prevent reacquisition", ai.TryAutoAttack() && attacked == &near);
    reset(); current.allowed = false; bot.victim = &current; context.current.value = 3;
    check("forbidden old target does not prevent reacquisition", ai.TryAutoAttack() && attacked == &near);
    reset(); current.map = 1; bot.victim = &current; context.current.value = 3;
    check("old target in another instance is invalid", ai.TryAutoAttack() && attacked == &near);
    reset(); near.formationAdmitted = far.formationAdmitted = false;
    check("scan bypasses only candidate formation admission", ai.TryAutoAttack() && attacked == &near && admissionBypassed && validations);
    reset(); near.baseValid = false;
    check("base target admission still filters candidates", ai.TryAutoAttack() && attacked == &far);
    reset(); near.visible = false; bot.combat = true; ai.state = BotState::BOT_STATE_COMBAT;
    check("combat scan still requires detection", ai.TryAutoAttack() && attacked == &far);
    reset(); near.controlled = true;
    check("controlled enemy is skipped", ai.TryAutoAttack() && attacked == &far);
    reset(); near.immune = true;
    check("immune enemy is skipped", ai.TryAutoAttack() && attacked == &far);
    reset(); near.skipped = true;
    check("previously rejected damage target is skipped", ai.TryAutoAttack() && attacked == &far);
    reset(); near.allowed = false;
    check("forbidden enemy is skipped", ai.TryAutoAttack() && attacked == &far);
    reset(); near.civilian = true;
    check("civilian is skipped", ai.TryAutoAttack() && attacked == &far);
    reset(); near.type = TYPEID_PLAYER;
    check("enemy player is not proactively acquired", ai.TryAutoAttack() && attacked == &far);
    reset(); near.hostile = false;
    check("neutral target is skipped", ai.TryAutoAttack() && attacked == &far);
    reset(); near.attackable = false;
    check("unattackable target is skipped", ai.TryAutoAttack() && attacked == &far);
    reset(); near.alive = false;
    check("dead target is skipped", ai.TryAutoAttack() && attacked == &far);
    reset(); near.world = false;
    check("removed target is skipped", ai.TryAutoAttack() && attacked == &far);
    reset(); near.safe = false;
    check("unsafe world object is skipped", ai.TryAutoAttack() && attacked == &far);
    reset(); near.map = 1;
    check("other instance is not scanned", ai.TryAutoAttack() && attacked == &far);
    reset(); near.los = false;
    check("blocked line of sight is skipped", ai.TryAutoAttack() && attacked == &far);
    reset(); near.reachable = false;
    check("unreachable enemy is skipped", ai.TryAutoAttack() && attacked == &far);
    reset(); near.threatHold = true;
    check("tank threat gate still filters acquisition", ai.TryAutoAttack() && attacked == &far);
    reset(); near.threatHold = far.threatHold = true;
    check("all threat-held candidates leave attack admission untouched", !ai.TryAutoAttack() && !attacks);
    reset(); near.distance = 19; far.distance = 20;
    check("outside native aggro radius is not attacked", !ai.TryAutoAttack() && !attacks);
    reset(); near.distance = 18; nearby = {&near};
    check("native aggro radius boundary is accepted", ai.TryAutoAttack() && attacked == &near);
    reset(); near.distance = far.distance = 61; bot.aggro = 100;
    check("sight distance remains the scan cap", !ai.TryAutoAttack() && !attacks);
    reset(); nearby.clear();
    check("empty area returns no attack", !ai.TryAutoAttack() && !attacks);
    reset(); ai.pulling = true;
    check("pending pull is not replaced", !ai.TryAutoAttack() && !scans);
    reset(); bot.mounted = true;
    check("mounted bot stays idle", !ai.TryAutoAttack() && !scans);
    reset(); ai.stay = true;
    check("stay strategy stays idle", !ai.TryAutoAttack() && !scans);
    reset(); ai.movable = false;
    check("movement restriction stays idle", !ai.TryAutoAttack() && !scans);
    reset(); bot.alive = false;
    check("dead bot stays idle", !ai.TryAutoAttack() && !scans);
    reset(); bot.heal = true;
    check("healer without offdps stays idle", !ai.TryAutoAttack() && !scans);
    reset(); bot.heal = true; ai.offdps = true;
    check("offdps healer may acquire", ai.TryAutoAttack() && attacked == &near);
    reset(); ai.TryAutoAttack();
    check("scanner is throttled within the same second", !ai.TryAutoAttack() && scans == 1 && attacks == 1);
    ++now;
    check("scanner resumes on the next second", ai.TryAutoAttack() && scans == 2 && attacks == 2);
    reset(); attackAccepted = false;
    check("final attack admission failure propagates", !ai.TryAutoAttack() && attacks == 1);
    std::cout << "checks=" << checks << "; production TryAutoAttack; controlled world/admission APIs; not gameplay\n";
}
'''
    cpp = output / 'autoattack_fixture.cpp'
    cpp.write_text(fixture, encoding='utf-8')
    (output / 'source_manifest.json').write_text(json.dumps([{
        'file': relative, 'signature': signature,
        'sha256': hashlib.sha256(function.encode()).hexdigest()
    }], indent=2), encoding='utf-8')
    binary = output / 'autoattack_fixture'
    subprocess.run(['g++', '-std=c++17', '-O0', '-g', '-no-pie',
                    '-fsanitize=address,undefined', str(cpp), '-o', str(binary)],
                   check=True, timeout=60)
    result = subprocess.run([str(binary)], stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, text=True, timeout=30)
    (output / 'result.log').write_text(result.stdout, encoding='utf-8')
    print(result.stdout, end='')
    result.check_returncode()


if __name__ == '__main__':
    main()
