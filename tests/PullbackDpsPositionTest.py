#!/usr/bin/env python3
"""Check production pullback DPS hold and native movement ownership with world doubles."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


def extract(source, signature):
    start = source.index(signature)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--disable-hold', action='store_true', help='Negative control: remove the production hold.')
    parser.add_argument('--disable-control-hold', action='store_true', help='Negative control: let return movement interrupt native control casts.')
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    core = module.parents[1] / 'game'
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='pullback-dps-'))
    output.mkdir(parents=True, exist_ok=True)
    sources = {
        'hold': module / 'playerbot/PullbackSafety.cpp',
        'dispatch': module / 'playerbot/PlayerbotAI.cpp',
        'fsm': module / 'playerbot/strategy/DpsFsm.cpp',
        'motion': core / 'MotionGenerators/MotionMaster.cpp',
        'ownership': core / 'MotionGenerators/MovementOwnership.h',
    }
    texts = {name: path.read_text(encoding='utf-8-sig') for name, path in sources.items()}
    hold = extract(texts['hold'], '    void HoldDpsPosition(PlayerbotAI* ai)')
    control_hold = extract(texts['hold'], '    static bool HoldControlCast(PlayerbotAI* ai)')
    if args.disable_control_hold:
        control_hold = 'static bool HoldControlCast(PlayerbotAI*) {return false;}'
    pullback = extract(texts['hold'], '    bool Tick(PlayerbotAI* ai)')
    assert pullback.index('HoldControlCast(ai)') < pullback.index('bot->InterruptNonMeleeSpells(false);')
    survival = extract(texts['fsm'], '    bool TickSurvival(PlayerbotAI* ai)')
    assert '!TickSurvivalInstants(ai, m, bot) && !TickControlLayer(ai, m)' in survival
    control_layer = extract(texts['fsm'], '    static bool TickControlLayer(PlayerbotAI* ai, BotMem* m)\n    {')
    assert 'MaintainStar(ai, false)' in control_layer and 'MovementOwner::Pullback' in control_layer
    assert 'MoveNear(' not in control_layer and 'return TickCrowdControl(ai, m);' in control_layer
    approach = extract(texts['hold'], '    Unit* AdmittedApproachTarget(Player* bot)')
    motion = extract(texts['motion'], 'bool MotionMaster::HoldBotPosition(MovementOwner owner)')
    update = extract(texts['dispatch'], 'void ai::dpsfsm::Update(PlayerbotAI* ai, uint32 elapsed, bool minimal)')
    assert update.index('ai::pullback::HoldDpsPosition(ai);') < update.index('ai::TickCombatPlayerPullback(ai)')
    for signature in ('bool GetBehind(', 'bool CloseToMelee(', 'bool CorrectOffensivePosition(', 'bool HunterCorrectRange('):
        function = extract(texts['fsm'], signature)
        assert 'MovementOwner::Combat' in function and 'CanChangeMovement()' in function, signature
    if args.disable_hold:
        hold = 'void HoldDpsPosition(PlayerbotAI*) {}'
    fixture = r'''
#include <cstdint>
#include <iostream>
#include "MotionGenerators/MovementOwnership.h"
using uint32=uint32_t; using int32=int32_t;
struct Player;
struct Unit {bool ignoreThreat=false,alive=true,world=true,sameMap=true,attackable=true;
 bool IsAlive(){return alive;}bool IsInWorld(){return world;}bool IsInMap(Player*){return sameMap;}};
struct SpellEntry {bool longControl=true;};
struct Spell {SpellEntry* m_spellInfo=nullptr;struct Targets {Unit* target=nullptr;Unit* getUnitTarget(){return target;}} m_targets;};
struct ObjectGuid {};
struct Context {
    struct Value {ObjectGuid Get(){return {};}} value;
    template<class T> Value* GetValue(const char*){return &value;}
};
struct MotionMaster {
    struct MovementScope {
        MotionMaster& motion; MovementOwner saved;
        MovementScope(MotionMaster& m, MovementOwner owner):motion(m),saved(m.requested){m.requested=owner;}
        ~MovementScope(){motion.requested=saved;}
    };
    Player* m_owner=nullptr;
    bool m_ownedGenerator=false, moving=false, movable=true;
    MovementOwner requested=MovementOwner::Ordinary;
    MovementOwnership m_movementOwnership;
    bool CanChangeMovement(){return movable && m_movementOwnership.MaySubmit(requested);}
    void Clear(bool,bool){m_ownedGenerator=false;m_movementOwnership.InvalidateMotion();}
    void MoveIdle(){moving=false;}
    bool HoldBotPosition(MovementOwner);
    bool Move(MovementOwner owner){
        MovementScope scope(*this,owner);
        if(!CanChangeMovement())return false;
        m_movementOwnership.Commit(owner);m_ownedGenerator=moving=true;return true;
    }
};
struct PlayerbotAI;
struct GroupReference {
    Player* member=nullptr;GroupReference* following=nullptr;
    Player* getSource(){return member;}GroupReference* next(){return following;}
};
struct Group {GroupReference* first=nullptr;GroupReference* GetFirstMember(){return first;}};
struct Player {
    bool world=true,alive=true,teleport=false,tank=false,heal=false;
    uint32 map=1,instance=2;Group* group=nullptr;PlayerbotAI* ai=nullptr;
    Unit* victim=nullptr;Spell* cast=nullptr;
    bool CanAttack(Unit* target){return target->attackable;}
    MotionMaster motion;
    Player(){motion.m_owner=this;}
    bool IsInWorld(){return world;}bool IsAlive(){return alive;}bool IsBeingTeleported(){return teleport;}
    bool IsInMap(Player* p){return map==p->map&&instance==p->instance;}
    uint32 GetMapId(){return map;}uint32 GetInstanceId(){return instance;}
    Group* GetGroup(){return group;}PlayerbotAI* GetPlayerbotAI(){return ai;}
    Unit* GetVictim(){return victim;}
    MotionMaster* GetMotionMaster(){return &motion;}
    void InterruptMoving(bool){motion.moving=false;}
};
struct PlayerbotAI {
    Player* bot;Player* GetBot(){return bot;}
    Context context;
    Context* GetAiObjectContext(){return &context;}Unit* GetUnit(ObjectGuid){return bot->victim;}
    static bool IsTank(Player* p){return p->tank;}static bool IsHeal(Player* p){return p->heal;}
};
namespace WorldTimer {uint32 now=1000;uint32 getMSTime(){return now;}}
namespace dungeonroute {
struct State {bool manualPullbackSet=false;uint32 manualPullbackUntil=0,manualPullbackMap=1,manualPullbackInstance=2;};
Player* owner=nullptr;State state,other;
State& StateOf(Player* p){return p==owner?state:other;}
}
namespace ai {
struct AttackAction {static bool ShouldControlThreat(PlayerbotAI*,Player*,Unit* target){return !target->ignoreThreat;}};
namespace dpsfsm {bool WaitingForPreparation(PlayerbotAI*,Unit*){return false;}}
}
namespace ai::partycontrol {Spell* ActiveCast(Player* p){return p->cast;}bool IsLongControl(SpellEntry* entry){return entry&&entry->longControl;}}
namespace ai::pullback {bool automatic=false;bool Active(Player*){return automatic;}
bool PermittedIdleHostile(Player*,Unit* target){return target!=nullptr;}
// PRODUCTION_APPROACH
// PRODUCTION_HOLD
// PRODUCTION_CONTROL_HOLD
}
// PRODUCTION_MOTION
int main(){
    int checks=0,failures=0;
    auto check=[&](bool value,char const* name){++checks;if(!value){++failures;std::cout<<"FAIL "<<name<<'\n';}};
    Player dps,tank;PlayerbotAI dpsAi{&dps},tankAi{&tank};
    Unit enemy;dps.victim=&enemy;
    GroupReference tail{&tank},head{&dps,&tail};Group group{&head};
    dps.group=tank.group=&group;dps.ai=&dpsAi;tank.ai=&tankAi;tank.tank=true;dungeonroute::owner=&tank;
    auto reset=[&](){
        dps.motion.m_movementOwnership.Reset();dps.motion.m_ownedGenerator=dps.motion.moving=false;
        ai::pullback::automatic=false;dungeonroute::state={};dungeonroute::other={};WorldTimer::now=1000;
    };
    auto manual=[&](){dungeonroute::state.manualPullbackSet=true;dungeonroute::state.manualPullbackUntil=2000;};
    auto hold=[&](){ai::pullback::HoldDpsPosition(&dpsAi);};
    for(bool automatic:{false,true})for(bool ignoreThreat:{false,true})
        for(auto owner:{MovementOwner::Ordinary,MovementOwner::Follow,MovementOwner::Combat}){
            reset();if(automatic)ai::pullback::automatic=true;else manual();
            enemy.ignoreThreat=ignoreThreat;
            check((ai::pullback::AdmittedApproachTarget(&dps)!=nullptr)==ignoreThreat,
                "production approach exemption remains independent of pullback hold");
            check(dps.motion.Move(owner),"existing ordinary approach starts");hold();
            check(!dps.motion.moving,"active pullback stops an existing approach");
            check(!dps.motion.Move(owner),"active pullback blocks a new ordinary approach");
        }
    for(auto owner:{MovementOwner::Pullback,MovementOwner::ManualPullback,MovementOwner::Formation,
        MovementOwner::Seat,MovementOwner::Mechanic,MovementOwner::TrackedCone,MovementOwner::Escape}){
        reset();manual();check(dps.motion.Move(owner),"priority movement starts");hold();
        check(dps.motion.moving&&dps.motion.m_movementOwnership.Owns(owner),"hold preserves priority movement");
        reset();manual();hold();check(dps.motion.Move(owner),"priority movement can preempt wait");
    }
    reset();hold();check(dps.motion.Move(MovementOwner::Combat),"no pullback allows normal combat approach");
    reset();manual();hold();dps.motion.m_movementOwnership.BeginUpdate();
    dungeonroute::state.manualPullbackUntil=0;hold();
    check(dps.motion.Move(MovementOwner::Combat),"cancel releases hold on next update");
    reset();manual();hold();dps.motion.m_movementOwnership.BeginUpdate();WorldTimer::now=2000;hold();
    check(dps.motion.Move(MovementOwner::Combat),"deadline equality releases hold");
    reset();manual();dungeonroute::state.manualPullbackSet=false;hold();
    check(dps.motion.Move(MovementOwner::Combat),"unset manual region does not hold");
    reset();manual();dungeonroute::state.manualPullbackUntil=0x20;WorldTimer::now=0xfffffff0;hold();
    check(!dps.motion.Move(MovementOwner::Combat),"deadline remains valid over millisecond wrap");
    for(bool* invalid:{&tank.teleport,&tank.heal}){
        reset();manual();bool original=*invalid;*invalid=true;
        if(invalid==&tank.heal)tank.tank=false;hold();
        check(dps.motion.Move(MovementOwner::Combat),"invalid return owner cannot hold DPS");
        *invalid=original;tank.tank=true;
    }
    reset();manual();tank.alive=false;hold();check(dps.motion.Move(MovementOwner::Combat),"dead tank cannot hold DPS");tank.alive=true;
    reset();manual();tank.world=false;hold();check(dps.motion.Move(MovementOwner::Combat),"removed tank cannot hold DPS");tank.world=true;
    reset();manual();tank.instance=3;hold();check(dps.motion.Move(MovementOwner::Combat),"other-instance tank cannot hold DPS");tank.instance=2;
    reset();manual();dungeonroute::state.manualPullbackMap=3;hold();check(dps.motion.Move(MovementOwner::Combat),"stale map state cannot hold DPS");
    reset();manual();dungeonroute::state.manualPullbackInstance=3;hold();check(dps.motion.Move(MovementOwner::Combat),"stale instance state cannot hold DPS");
    reset();manual();tank.ai=nullptr;hold();check(dps.motion.Move(MovementOwner::Combat),"non-bot owner is not an active bot return");tank.ai=&tankAi;
    for(bool* role:{&dps.tank,&dps.heal}){
        reset();manual();*role=true;hold();check(dps.motion.Move(MovementOwner::Combat),"tank and healer retain approach");*role=false;
    }
    reset();manual();dps.group=nullptr;hold();check(dps.motion.Move(MovementOwner::Combat),"ungrouped DPS is unaffected");dps.group=&group;
    reset();manual();dps.motion.movable=false;hold();check(!dps.motion.moving,"native movement lock is preserved");dps.motion.movable=true;
    SpellEntry controlInfo;Spell controlCast;controlCast.m_spellInfo=&controlInfo;controlCast.m_targets.target=&enemy;
    reset();dps.cast=&controlCast;dps.motion.Move(MovementOwner::Pullback);
    check(ai::pullback::HoldControlCast(&dpsAi)&&!dps.motion.moving,"native long control can stop an owned return at the current route point");
    check(!dps.motion.Move(MovementOwner::Combat),"control pause never authorizes offensive pursuit");
    dps.motion.m_movementOwnership.Reset();
    check(ai::pullback::HoldControlCast(&dpsAi)&&!dps.motion.moving,"next return update retains a native control cast");
    dps.cast=nullptr;dps.motion.m_movementOwnership.Reset();
    check(!ai::pullback::HoldControlCast(&dpsAi)&&dps.motion.Move(MovementOwner::Pullback),"return can resume after native control completes");
    reset();dps.cast=&controlCast;controlInfo.longControl=false;
    check(!ai::pullback::HoldControlCast(&dpsAi),"ordinary damage cast cannot hold the return");controlInfo.longControl=true;
    for(bool* role:{&dps.tank,&dps.heal}){reset();*role=true;
        check(!ai::pullback::HoldControlCast(&dpsAi),"tank and healer returns retain priority over this DPS control slice");*role=false;}
    for(bool* fact:{&enemy.alive,&enemy.world,&enemy.sameMap,&enemy.attackable}){reset();*fact=false;
        check(!ai::pullback::HoldControlCast(&dpsAi),"invalid native control target cannot hold a return");*fact=true;}
    for(auto owner:{MovementOwner::ManualPullback,MovementOwner::Escape,MovementOwner::Mechanic}){
        reset();dps.motion.Move(owner);
        check(!ai::pullback::HoldControlCast(&dpsAi)&&dps.motion.moving,"higher priority native movement keeps ownership over control pause");}
    dps.cast=nullptr;
    ai::pullback::HoldDpsPosition(nullptr);check(true,"null AI is safe");
    std::cout<<"checks="<<checks<<" failures="<<failures<<"; production hold/HoldBotPosition/MovementOwnership; world and movement-execution doubles; not gameplay\n";
    return failures?1:0;
}
'''
    fixture = fixture.replace('// PRODUCTION_HOLD', hold).replace('// PRODUCTION_MOTION', motion)
    fixture = fixture.replace('// PRODUCTION_APPROACH', approach).replace('// PRODUCTION_CONTROL_HOLD', control_hold)
    cpp = output / 'generated.cpp'
    cpp.write_text(fixture, encoding='utf-8')
    manifest = {str(path): hashlib.sha256(path.read_bytes()).hexdigest() for path in sources.values()}
    (output / 'source_manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
    binary = output / 'test'
    subprocess.run(['g++', '-std=c++17', '-O0', '-g', '-no-pie', '-fsanitize=address,undefined',
                    '-I', str(core), str(cpp), '-o', str(binary)], check=True, timeout=60)
    result = subprocess.run([str(binary)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=30)
    (output / 'result.log').write_text(result.stdout, encoding='utf-8')
    print(result.stdout, end='')
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
