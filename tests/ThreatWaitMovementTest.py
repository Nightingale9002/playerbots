#!/usr/bin/env python3
"""Compile production threat hold and DPS movement dispatch with explicit world stubs."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-root', type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--before-dir', type=Path, help='Optional pre-fix source snapshot for a negative control')
    args = parser.parse_args()
    root = args.source_root.resolve()
    source_root = args.before_dir.resolve() if args.before_dir else root
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='threat-movement-'))
    output.mkdir(parents=True, exist_ok=True)
    manifest = {}

    def read(name):
        data = (source_root / name).read_bytes()
        manifest[name] = hashlib.sha256(data).hexdigest()
        return data.decode('utf-8-sig')

    def extract(text, signature):
        start = text.index(signature)
        brace = text.index('{', start)
        depth = 1
        end = brace + 1
        while depth:
            depth += (text[end] == '{') - (text[end] == '}')
            end += 1
        return text[start:end]

    wait = read('playerbot/strategy/actions/WaitForAttackAction.cpp')
    hold_signature = 'void ai::threatwait::Hold(PlayerbotAI* ai'
    hold = extract(wait, hold_signature)
    legacy_signature = ', bool reservePosition' in hold[:hold.index('{')]
    fsm = read('playerbot/strategy/DpsFsm.cpp')
    attack = read('playerbot/strategy/actions/AttackAction.cpp')
    admission_start = attack.index('bool AttackAction::ShouldControlThreat(')
    admission_end = attack.index('    if ((!target || !target->IsIgnoringMisdirection())', admission_start)
    admission = attack[admission_start:admission_end] + '    return true;\n}'
    movement_start = fsm.index('            if (!', fsm.rindex('TickPlayerPullback(ai))'))
    movement_end = fsm.index('            // ==================================================================', movement_start)
    movement = fsm[movement_start:movement_end]
    if not args.before_dir:
        assert 'Hold(ai, false)' not in fsm
        seat = fsm[fsm.index('bool const waitingForThreat ='):movement_start]
        assert 'if (!waitingForThreat && !mechanic.ownsPosition' not in seat
        assert 'if (waitingForThreat && (bot->IsInCombat() || PartyInCombat(bot, false)))' in fsm
        assert 'AttackAction::WaitingForTankThreat(ai, bot, bot->GetVictim())' in fsm
    fixture = r'''
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include "MotionGenerators/MovementOwnership.h"
constexpr int CLASS_HUNTER=3;
struct Unit {
    bool alive=true,world=true,inMap=true,engaged=true;
    bool IsAlive()const{return alive;} bool IsInWorld()const{return world;}
    bool IsInMap(Unit*)const{return inMap;}
    int GetMapId()const{return 1;} int GetEntry()const{return 1;}
};
struct MotionMaster {
    MovementOwnership ownership;
    bool moving=false;
    bool HoldBotPosition(MovementOwner owner){
        if(!ownership.MaySubmit(owner))return false;
        moving=false;ownership.InvalidateMotion();return ownership.Reserve(owner);
    }
    void StopOwnedBotMovement(MovementOwner owner){
        if(ownership.Owns(owner))moving=false;ownership.Release(owner);
    }
};
struct Player:Unit {
    MotionMaster motion;
    bool combat=true,tank=false,healer=false,casting=false,rooted=false;
    bool outOfRange=true,hostileCast=true,petAttacking=true;
    int klass=7,interrupts=0;
    Unit* victim=nullptr;
    bool IsInCombat()const{return combat;} int getClass()const{return klass;}
    Unit* GetVictim(){return victim;} MotionMaster* GetMotionMaster(){return &motion;}
    void InterruptNonMeleeSpells(bool){++interrupts;}
};
struct ObjectGuid{};
struct Context {
    struct Value {ObjectGuid Get(){return {};}} value;
    template<class T> Value* GetValue(const char*){return &value;}
};
struct PlayerbotAI {
    Player* bot;Unit* selected=nullptr;Context context;
    Player* GetBot(){return bot;} Unit* GetUnit(ObjectGuid){return selected;}
    Context* GetAiObjectContext(){return &context;}
    static bool IsTank(Player* bot){return bot->tank;}
    static bool IsHeal(Player* bot){return bot->healer;}
};
struct BotMem{bool holdThisTick=false;};
namespace ai {
namespace dpsfsm {void SuspendOffense(Player* bot,bool=false){bot->hostileCast=false;bot->petAttacking=false;}}
namespace threatwait {void Hold(PlayerbotAI* ai, SIGNATURE);}
namespace akilzon {bool GauntletBurstTarget(Player*,Unit*){return false;}}
namespace nightbane {bool IgnoresThreat(Player*,Unit*){return false;}}
namespace gruul {bool ThreatHold(Player*,Unit*,bool&,bool* =nullptr){return false;}}
namespace encountergroup {
bool HasAssignedOwner(Player*,Unit*){return false;}
bool IsOwner(Player*,Unit*){return false;}
}
struct AttackAction{static bool ShouldControlThreat(PlayerbotAI*,Player*,Unit*,bool strictEliteArea=false);};
}
// HOLD
namespace encountertactics{bool IgnoresThreat(Unit*){return false;}}
using namespace ai;
// ADMISSION
namespace partypos {bool EngagedByParty(Player*,Unit* target){return target&&target->engaged;}}
Unit* focus=nullptr;
Unit* ActiveEncounterFocusTarget(Player*){return focus;}
int casterMoves=0,hunterMoves=0;
bool MoveRange(Player* bot){
    if(!bot->outOfRange||bot->casting||bot->rooted||!bot->motion.ownership.MaySubmit(MovementOwner::Combat))return false;
    bot->motion.ownership.Commit(MovementOwner::Combat);bot->motion.moving=true;return true;
}
bool CorrectOffensivePosition(PlayerbotAI*,BotMem*,Player* bot,Unit*){++casterMoves;return MoveRange(bot);}
bool HunterCorrectRange(PlayerbotAI*,BotMem*,Player* bot,Unit*){++hunterMoves;return MoveRange(bot);}
bool MovementTick(PlayerbotAI* ai,BotMem* m,Player* bot,bool waitingForThreat,bool spreadAssigned){
// MOVEMENT
    return false;
}
int main(){
    int checks=0,failures=0;
    auto check=[&](bool pass,char const* name){++checks;if(!pass){++failures;std::cout<<"FAIL "<<name<<'\n';}};
    Player bot;Unit target;PlayerbotAI ai{&bot,&target};BotMem mem;
    auto hold=[&](){ai::threatwait::Hold(&ai);};
    auto move=[&](bool wait=true,bool assigned=false){mem.holdThisTick=false;return MovementTick(&ai,&mem,&bot,wait,assigned);};
    hold();
    check(!bot.hostileCast&&!bot.petAttacking,"threat hold still suspends offense");
    check(move()&&bot.motion.moving&&mem.holdThisTick,"waiting caster approaches instead of entering rotation");
    hold();
    check(bot.motion.moving&&bot.motion.ownership.Owns(MovementOwner::Combat),"next threat tick preserves running approach");
    bot.motion.ownership.BeginUpdate();hold();
    check(bot.motion.ownership.MaySubmit(MovementOwner::Combat),"threat hold reserves no higher movement owner");
    bot.combat=false;
    check(move(),"distant DPS outside combat approaches party attacker");
    target.engaged=false;
    check(!move(),"idle bot does not approach unengaged target");target.engaged=true;
    bot.combat=true;bot.klass=CLASS_HUNTER;
    check(move()&&hunterMoves==1&&bot.interrupts==1,"waiting hunter uses its own shooting range correction");
    bot.klass=7;
    check(!move(true,true),"encounter assignment retains position authority");
    bot.tank=true;check(!move(),"tank movement remains with tank driver");bot.tank=false;
    bot.healer=true;check(!move(),"healer movement remains with healer driver");bot.healer=false;
    bot.outOfRange=false;check(!move(),"in-range waiting DPS does not move");bot.outOfRange=true;
    bot.casting=true;check(!move(),"existing casting gate remains authoritative");bot.casting=false;
    bot.rooted=true;check(!move(),"native root remains authoritative");bot.rooted=false;
    target.alive=false;check(!move(),"corpse cannot start range recovery");target.alive=true;
    target.world=false;check(!move(),"despawned target cannot start range recovery");target.world=true;
    target.inMap=false;check(!move(),"other-instance target cannot start range recovery");target.inMap=true;
    ai.selected=nullptr;bot.victim=&target;
    check(move(),"actual victim supplies approach when AI selection is missing");
    bot.victim=nullptr;check(!move(),"no target supplies no movement");ai.selected=&target;
    focus=&target;check(move(),"encounter focus supplies approach");focus=nullptr;
    for(auto owner:{MovementOwner::Seat,MovementOwner::Mechanic,MovementOwner::TrackedCone,MovementOwner::Escape}){
        bot.motion.ownership.Reset();bot.motion.ownership.Commit(owner);bot.motion.moving=true;
        hold();
        check(bot.motion.moving&&bot.motion.ownership.Owns(owner),"threat wait preserves existing priority movement");
        check(!move(),"range recovery yields to higher priority movement");
        bot.motion.ownership.Reset();bot.motion.ownership.Reserve(owner);hold();
        check(!move(),"range recovery yields to stationary priority reservation");
    }
    bot.motion.ownership.Reset();check(move(false),"normal DPS range recovery still runs");
    target.alive=false;
    check(!AttackAction::ShouldControlThreat(&ai,&bot,&target),"corpse selection cannot hold non-combat engine");target.alive=true;
    target.world=false;
    check(!AttackAction::ShouldControlThreat(&ai,&bot,&target),"despawned selection cannot hold engine");target.world=true;
    target.inMap=false;
    check(!AttackAction::ShouldControlThreat(&ai,&bot,&target),"other-instance selection cannot hold engine");target.inMap=true;
    check(AttackAction::ShouldControlThreat(&ai,&bot,&target),"live selection reaches remaining threat admission checks");
    std::cout<<"checks="<<checks<<" failures="<<failures<<"; production hold/dispatch, movement ownership; world/range execution stubs; not gameplay\n";
    return failures?1:0;
}
'''
    declaration = 'bool reservePosition = true' if legacy_signature else ''
    fixture = fixture.replace('SIGNATURE', declaration).replace('PlayerbotAI* ai, );', 'PlayerbotAI* ai);')
    fixture = fixture.replace('// HOLD', hold).replace('// MOVEMENT', movement).replace('// ADMISSION', admission)
    cpp = output / 'generated.cpp'
    cpp.write_text(fixture, encoding='utf-8')
    (output / 'source_manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
    binary = output / 'test'
    subprocess.run(['g++','-std=c++17','-O0','-g','-no-pie','-fsanitize=address,undefined',
                    '-I',str(root.parents[1] / 'game'),str(cpp),'-o',str(binary)],check=True,timeout=60)
    result = subprocess.run([str(binary)],stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True,timeout=30)
    (output / 'result.log').write_text(result.stdout, encoding='utf-8')
    print(result.stdout,end='')
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
