#!/usr/bin/env python3
"""Exercise actual Malacrass preparation dispatch and slot admission offline.

Actors, terrain and movement executors are explicit test doubles. The production
preparation branch, complete TickPosition, Malacrass slot branch and ground
validator are extracted unchanged. This does not run a world or native pathfinder.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from FsmDispatchTest import extract_function


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--source-dir', type=Path,
                        help='Alternate playerbot directory for negative controls')
    args = parser.parse_args()
    root = args.source_dir or Path(__file__).resolve().parents[1] / 'playerbot'
    paths = [root / 'strategy/DpsFsm.cpp', root / 'EncounterPositioning.h']
    fsm, positioning = [p.read_text(encoding='utf-8-sig') for p in paths]
    prep = extract_function(fsm,
        '        if (!bot->IsInCombat() && !PartyInCombat(bot, false) && malacrass::Current(bot).active)')
    tick = extract_function(fsm, '    static ai::encounterposition::Result TickPosition(PlayerbotAI* ai, BotMem* m,\n')
    ground = extract_function(positioning, '            inline bool ZulAmanGround(')
    slot = extract_function(positioning, '                if (boss->GetEntry() == NPC_MALACRASS)')
    fixture = r'''
#include <cmath>
#include <cstdint>
#include <iostream>
using uint32=std::uint32_t;
enum {NPC_AKILZON=23574,NPC_NALORAKK=23576,NPC_JANALAI=23578,NPC_HALAZZI=23577,NPC_MALACRASS=24239};
namespace env { bool active=true,partyCombat=false,pathClear=true,buffIssued=false;
int moves=0,seats=0,mechanics=0,attempts=0,buffs=0; }
struct Player { bool world=true,alive=true,combat=false,los=false;
float x=75,y=885,z=33.63879f,floor=30.5851784f;
bool IsInWorld()const{return world;} bool IsAlive()const{return alive;}
bool IsInCombat()const{return combat;} void* GetMap(){return this;}
uint32 GetMapId()const{return 568;} uint32 GetGUIDLow()const{return 185;}
void UpdateGroundPositionZ(float,float,float& v){v=floor;}
bool IsWithinLOS(float,float,float){return los;}};
struct Creature {uint32 entry=NPC_MALACRASS;bool combat=false;
uint32 GetEntry()const{return entry;}bool IsInCombat()const{return combat;}} bossActor;
struct Instance {bool HasAkilzonRain(){return false;}} instanceActor;
struct PlayerbotAI {Player* bot;Player* GetBot(){return bot;}};
namespace partypos {
struct Slot {uint32 guid=0;int role=0;float x=0,y=0,z=0;};
int RoleOf(Player*,Creature*){return 1;}
bool Active(Player*){return env::active;} bool Inactive(Player*){return false;}
auto MechanicActiveProvider(){return &Active;} auto MechanicInterruptProvider(){return &Inactive;}
auto SeatActiveProvider(){return &Inactive;} bool MechanicOwnsPosition(Player*){return env::active;}
bool TankWallAssigned(Player*){return false;} bool TacticalSpreadAssigned(Player*){return false;}}
namespace janalai {bool FirewallPointSafe(Player*,float,float){return true;}}
namespace malacrass {struct Plan{bool active;};Plan Current(Player*){return {env::active};}
bool Position(Player*,float& x,float& y,float& z){x=117.3631f;y=941.5686f;z=33.97257f;return env::active;}}
namespace ai::encounterposition {
struct Result {bool ownsPosition=false,allowsSupport=false,consumesTick=false;};
namespace mechanics {
struct Fight {Creature* boss;Instance* instance;};
Fight FindZulAmanFight(Player*){return {&bossActor,&instanceActor};}
Player* AkilzonStormTarget(Creature*){return nullptr;}
@GROUND@
bool Slot(Player* bot,partypos::Slot& out){Creature* boss=&bossActor;
@SLOT@
return false;}
}
Result TickMechanic(PlayerbotAI*){++env::mechanics;return {};}
bool ExecuteSeatMove(PlayerbotAI*,Player*,bool*){++env::seats;return false;}
Result TickBase(PlayerbotAI*,uint32&,uint32&){return {};}
}
enum class PartySlotMoveResult {NotOwned,ContinueRotation,HoldRotation};
struct Event {};
struct MoveToPartySlotAction {PlayerbotAI* ai;
explicit MoveToPartySlotAction(PlayerbotAI* a):ai(a){} void SetReaction(bool){}
PartySlotMoveResult ExecuteForFsm(Event&,bool){++env::attempts;partypos::Slot slot;
if(!ai::encounterposition::mechanics::Slot(ai->bot,slot))return PartySlotMoveResult::NotOwned;
if(!env::pathClear)return PartySlotMoveResult::ContinueRotation;
if(std::hypot(ai->bot->x-slot.x,ai->bot->y-slot.y)<.5f)return PartySlotMoveResult::ContinueRotation;
++env::moves;ai->bot->x=slot.x;ai->bot->y=slot.y;ai->bot->z=slot.z;
return PartySlotMoveResult::HoldRotation;}};
enum class PositionPhase {Urgent,Mechanic,Seat,Slot,Formation};
struct BotMem {bool positionSlotAttempted=false,positionSlotConsumed=false,positionSlotOwned=false;
bool holdThisTick=false,openingHoldThisTick=false;uint32 spreadAdjustAt=0,spreadLogAt=0;};
static ai::encounterposition::Result TickPosition(PlayerbotAI*,BotMem*,PositionPhase,bool=false,bool=false);
@TICK@
bool PartyInCombat(Player*,bool){return env::partyCombat;}
bool TryMalacrassPreparation(PlayerbotAI*,BotMem*){++env::buffs;return env::buffIssued;}
bool Preparation(PlayerbotAI* ai,BotMem* m){Player* bot=ai->GetBot();
@PREP@
return false;}
int main(){int checks=0,failed=0;auto check=[&](bool ok,char const* label){++checks;if(!ok){++failed;std::cout<<"FAIL "<<label<<'\n';}};
Player bot;PlayerbotAI ai{&bot};BotMem mem;
check(Preparation(&ai,&mem),"preparation advances around a wall without requiring destination LOS");
check(env::moves==1&&env::mechanics==1&&env::seats==0,"encounter provider drives movement instead of absent spread seats");
check(std::fabs(bot.z-30.5851784f)<.001f,"destination uses its own floor below boss spawn height");
check(mem.holdThisTick&&mem.openingHoldThisTick,"movement retains the preparation tick receipt");
Preparation(&ai,&mem);check(env::attempts==1,"a second phase in the same frame cannot issue another slot move");
check(env::buffs==2,"instant preparation remains available beside slot movement");
mem={};check(!Preparation(&ai,&mem),"arrived preparation does not hold ordinary work forever");
partypos::Slot slot;bossActor.combat=true;
check(!ai::encounterposition::mechanics::Slot(&bot,slot),"combat still requires direct slot LOS");
bot.los=true;check(ai::encounterposition::mechanics::Slot(&bot,slot),"visible combat slot remains admitted");
bot.los=false;check(!ai::encounterposition::mechanics::ZulAmanGround(&bot,&bossActor,117,941,33.97257f,slot,false),"generic ground validator retains its floor-difference bound");
env::pathClear=false;bossActor.combat=false;bot.x=75;bot.y=885;mem={};int before=env::moves;
Preparation(&ai,&mem);check(env::moves==before,"movement executor can reject an unavailable route");
env::active=false;mem={};before=env::attempts;Preparation(&ai,&mem);check(env::attempts==before,"unrelated encounters do not enter Malacrass preparation");
env::active=true;env::partyCombat=true;mem={};Preparation(&ai,&mem);check(env::attempts==before,"party combat exits the preparation branch");
env::partyCombat=false;bot.combat=true;Preparation(&ai,&mem);check(env::attempts==before,"personal combat exits the preparation branch");
std::cout<<checks<<" checks, "<<failed<<" failures\n";return failed?1:0;}
'''
    for marker, text in [('@GROUND@', ground), ('@SLOT@', slot),
                         ('@TICK@', tick), ('@PREP@', prep)]:
        fixture = fixture.replace(marker, text)
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='malacrass-preparation-'))
    out.mkdir(parents=True, exist_ok=True)
    cpp, binary = out / 'fixture.cpp', out / 'fixture'
    cpp.write_text(fixture, encoding='utf-8')
    build = subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-Wall', '-Wextra',
        '-Werror', '-fsanitize=address,undefined', '-fno-pie', '-no-pie',
        str(cpp), '-o', str(binary)], capture_output=True, text=True)
    (out / 'compile.log').write_text(build.stdout + build.stderr, encoding='utf-8')
    if build.returncode:
        print(build.stderr)
        return build.returncode
    run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=20)
    (out / 'result.log').write_text(run.stdout + run.stderr, encoding='utf-8')
    (out / 'manifest.json').write_text(json.dumps({
        'source_sha256': {str(p): hashlib.sha256(p.read_bytes()).hexdigest() for p in paths},
        'exit_code': run.returncode,
        'scope': __doc__,
    }, indent=2) + '\n', encoding='utf-8')
    print(run.stdout + run.stderr, end='')
    return run.returncode


if __name__ == '__main__':
    raise SystemExit(main())
