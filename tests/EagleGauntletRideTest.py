#!/usr/bin/env python3
"""Compile production ride/Consecration scheduling with explicit native/action doubles.

The separate stage fixture exercises the real shared ride state and public route
branch. This fixture checks ordering at the existing mount/spell/action boundaries.
It does not execute the server or claim native spell effects or navigation.
"""
from pathlib import Path
import argparse
import hashlib
import json
import subprocess
import tempfile


def extract(source, marker):
    start = source.index(marker)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--out', type=Path)
parser.add_argument('--negative', choices=['dismount-enroute', 'skip-camp-cast', 'cast-enroute'])
args = parser.parse_args()
root = Path(__file__).resolve().parents[1]
out = args.out or Path(tempfile.mkdtemp(prefix='eagle-ride-'))
out.mkdir(parents=True, exist_ok=True)
fsm = (root/'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf8')
mount = (root/'playerbot/strategy/actions/CheckMountStateAction.cpp').read_text(encoding='utf8')
pal = extract(fsm, 'bool PalConsecrate(')
ride = extract(fsm, 'static bool TickGauntletRide(')
start = mount.index('    if (akilzon::GauntletWantsMount(bot))')
end = mount.index('    bool hasEnemy', start)
mount_body = mount[start:end]
if args.negative == 'dismount-enroute':
    mount_body = mount_body.replace('return !bot->IsMounted() && !bot->IsInCombat() ? Mount(requester, true) : false;',
                                    'return bot->IsMounted() ? UnMount() : false;')
elif args.negative == 'skip-camp-cast':
    ride = ride.replace('if (PalConsecrate(ai, m, opening)) return true;',
                        'if (false && PalConsecrate(ai, m, opening)) return true;')
elif args.negative == 'cast-enroute':
    pal = pal.replace(' || akilzon::GauntletWantsMount(s.bot)', '')

fixture = r'''
#include <algorithm>
#include <cassert>
#include <iostream>
#include <string>
#include <vector>
using uint32=unsigned;
constexpr unsigned CLASS_PALADIN=2;
struct Event { explicit Event(char const* = ""){} };
struct Unit {virtual ~Unit()=default;};
struct Creature:Unit{};
struct Player:Unit {
 bool mounted=false,combat=false,casting=false,tank=true;
 bool IsMounted(){return mounted;} bool IsInCombat(){return combat;}
 bool IsNonMeleeSpellCasted(bool,bool,bool){return casting;}
 float GetPositionX(){return 0;}float GetPositionY(){return 0;}
 bool IsWithinDistInMap(Unit*,float){return true;}
};
struct BotMem {bool insideFsm=false,positionSlotAttempted=false,positionSlotOwned=false,positionSlotConsumed=false;};
struct Snapshot {Player* bot=nullptr;Unit* target=nullptr;bool casting=false;float power=100;};
bool nativeCast=true,nearby=true,safe=true,cover=false,aura=false,cone=false;
bool pending=true; unsigned checks=0,mounts=0,unmounts=0,moves=0,instants=0,casts=0;
std::vector<std::string> trace;
struct PlayerbotAI {
 Player* bot; explicit PlayerbotAI(Player* p):bot(p){}
 static bool IsTank(Player* p){return p->tank;}
 void Unmount(){++unmounts;bot->mounted=false;trace.push_back("unmount");}
 bool DoSpecificAction(char const*,Event,bool){++mounts;return true;}
};
namespace akilzon {
 enum class GauntletRide {None,Mounting,Riding,Arrived};
 GauntletRide phase=GauntletRide::None;
 GauntletRide GauntletRideOf(Player*){return phase;}
 bool GauntletWantsMount(Player*){return phase==GauntletRide::Mounting||phase==GauntletRide::Riding;}
 bool GauntletActive(Player*){return phase!=GauntletRide::None;}
 bool GauntletCampOpening(Player* p){return p->tank&&phase==GauntletRide::Arrived&&pending;}
 void GauntletCampConsecrated(Player*){pending=false;}
}
namespace partypos {
 bool SafeFromHazards(Player*,float,float){return safe;}
 bool CastCoverActive(Player*){return cover;}
 bool TrackedConeEnemy(Player*){return cone;}
}
namespace aurahazard {bool Active(Player*){return aura;}}
namespace nightbane {bool CollectorRecoveryBoss(Player*){return false;}}
namespace janalai {
 bool CollectingHatchlings(Player*){return false;}
 bool CollectorBossTarget(Player*,Unit*){return false;}
 std::vector<Creature*> Hatchlings(Player*){return {};}
}
enum class PartySlotMoveResult {NotOwned,ContinueRotation,HoldRotation};
struct MoveToPartySlotAction {
 explicit MoveToPartySlotAction(PlayerbotAI*){}
 PartySlotMoveResult ExecuteForFsm(Event&,bool){++moves;trace.push_back("move");return PartySlotMoveResult::HoldRotation;}
};
void BuildSnapshot(PlayerbotAI* ai,BotMem*,Snapshot& s){s.bot=ai->bot;s.casting=ai->bot->casting;}
bool TickTankMovingInstants(PlayerbotAI*,BotMem*,Player*){++instants;return false;}
bool JanalaiAoeReady(Player*){return true;}
double TP(BotMem*,char const*,double value){return value;}
uint32 SpellId(PlayerbotAI*,Player*,BotMem*,char const*,bool){return 27173;}
uint32 SpellIdAtRank(PlayerbotAI*,BotMem*,char const*,uint32,bool){return 26573;}
bool PalConsecrationWorth(PlayerbotAI*,Player*,Unit*,float){return nearby;}
bool CastSelfCenteredId(PlayerbotAI*,BotMem*,Snapshot&,uint32,char const*)
{++casts;trace.push_back("consecration");return nativeCast;}
// INSERT_PAL
// INSERT_RIDE
struct MountAction {
 Player* bot;bool Mount(Player*,bool){++mounts;return true;}
 bool UnMount(){++unmounts;bot->mounted=false;return true;}
 bool Execute(){Player* requester=bot;(void)requester;
 // INSERT_MOUNT
 return false;}
};
void Reset(BotMem& m){m={};mounts=unmounts=moves=instants=casts=0;trace.clear();safe=true;cover=aura=cone=false;nativeCast=nearby=pending=true;}
void Expect(bool value){++checks;assert(value);}
int main(){
 Player p;PlayerbotAI ai(&p);BotMem m;
 using akilzon::GauntletRide;
 akilzon::phase=GauntletRide::None;
 Expect(!TickGauntletRide(&ai,&m,&p)&&!mounts&&!moves&&!casts);
 akilzon::phase=GauntletRide::Mounting;
 Expect(TickGauntletRide(&ai,&m,&p)&&mounts==1&&!moves&&!m.insideFsm);
 Reset(m);p.casting=true;
 Expect(TickGauntletRide(&ai,&m,&p)&&!mounts&&!moves);
 p.casting=false;
 Reset(m);akilzon::phase=GauntletRide::Riding;p.mounted=p.combat=true;
 Expect(TickGauntletRide(&ai,&m,&p)&&moves==1&&!casts&&!unmounts&&!mounts&&p.mounted);
 Expect(!m.insideFsm&&m.positionSlotConsumed);
 Expect(TickGauntletRide(&ai,&m,&p)&&moves==1);
 Reset(m);p.mounted=false;
 Expect(TickGauntletRide(&ai,&m,&p)&&instants==1&&!mounts&&!casts);
 Reset(m);safe=false;
 Expect(!TickGauntletRide(&ai,&m,&p)&&!moves&&!casts&&!mounts);
 Reset(m);cover=true;
 Expect(!TickGauntletRide(&ai,&m,&p)&&!moves);
 Reset(m);p.mounted=true;akilzon::phase=GauntletRide::Arrived;nearby=false;
 Expect(TickGauntletRide(&ai,&m,&p)&&!p.mounted&&!pending&&casts==1&&!moves);
 Expect(trace==std::vector<std::string>({"unmount","consecration"})&&!m.insideFsm);
 Expect(!TickGauntletRide(&ai,&m,&p)&&casts==1);
 Reset(m);nativeCast=false;p.mounted=true;
 Expect(!TickGauntletRide(&ai,&m,&p)&&pending&&casts==1&&!p.mounted);
 Reset(m);p.tank=false;p.mounted=true;
 Expect(!TickGauntletRide(&ai,&m,&p)&&!p.mounted&&!casts);
 Reset(m);p.tank=true;akilzon::phase=GauntletRide::Riding;Snapshot s;s.bot=&p;
 Expect(!PalConsecrate(&ai,&m,s)&&!casts);
 MountAction action{&p};p.mounted=true;p.combat=true;
 Expect(!action.Execute()&&p.mounted&&!unmounts&&!mounts);
 p.mounted=false;Expect(!action.Execute()&&!mounts);
 p.combat=false;Expect(action.Execute()&&mounts==1);
 akilzon::phase=GauntletRide::Arrived;p.mounted=true;
 Expect(action.Execute()&&!p.mounted&&unmounts==1);
 std::cout<<checks<<" scheduling/native-boundary checks passed\n";
}
'''
generated = fixture.replace('// INSERT_PAL', pal).replace('// INSERT_RIDE', ride).replace('// INSERT_MOUNT', mount_body)
(out/'generated.cpp').write_text(generated, encoding='utf8')
(out/'source_hashes.json').write_text(json.dumps({
    'PalConsecrate':hashlib.sha256(pal.encode()).hexdigest(),
    'TickGauntletRide':hashlib.sha256(ride.encode()).hexdigest(),
    'mount_branch':hashlib.sha256(mount_body.encode()).hexdigest(),
    'negative':args.negative}, indent=2))
subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-O1','-g',
                '-fsanitize=address,undefined','-fno-pie','-no-pie',str(out/'generated.cpp'),
                '-o',str(out/'test')], check=True)
result = subprocess.run([str(out/'test')], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
(out/'results.txt').write_text(result.stdout)
print(result.stdout, end='')
raise SystemExit(result.returncode)
