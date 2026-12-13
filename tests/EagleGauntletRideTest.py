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
parser.add_argument('--negative', choices=['dismount-enroute', 'skip-camp-cast', 'cast-enroute',
                                          'skip-travel-stop', 'cancel-mount'])
args = parser.parse_args()
root = Path(__file__).resolve().parents[1]
out = args.out or Path(tempfile.mkdtemp(prefix='eagle-ride-'))
out.mkdir(parents=True, exist_ok=True)
fsm = (root/'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf8')
mount = (root/'playerbot/strategy/actions/CheckMountStateAction.cpp').read_text(encoding='utf8')
pal = extract(fsm, 'bool PalConsecrate(')
ride = extract(fsm, 'static bool TickGauntletRide(')
travel = extract(fsm, 'bool TickGauntletTravel(')
update = (root/'playerbot/PlayerbotAI.cpp').read_text(encoding='utf8')
update = extract(update, 'void ai::dpsfsm::Update(')
update_start = update[update.index('    BeginFrame(ai);'):update.index('    ai::encountergroup::Update(bot);')]
start = mount.index('    if (akilzon::GauntletWantsMount(bot)')
end = mount.index('    bool hasEnemy', start)
mount_body = mount[start:end]
if args.negative == 'dismount-enroute':
    mount_body = mount_body.replace('return !bot->IsMounted() && Mount(requester, true);',
                                    'return bot->IsMounted() ? UnMount() : false;')
elif args.negative == 'skip-camp-cast':
    ride = ride.replace('if (PalConsecrate(ai, m, opening)) return true;',
                        'if (false && PalConsecrate(ai, m, opening)) return true;')
elif args.negative == 'cast-enroute':
    pal = pal.replace('\n            || (s.bot->IsMounted() && akilzon::GauntletWantsMount(s.bot))', '')
elif args.negative == 'skip-travel-stop':
    update_start = update_start.replace('if (TickGauntletTravel(ai))', 'if (false && TickGauntletTravel(ai))')
elif args.negative == 'cancel-mount':
    travel = travel.replace('if (!mount) unit->InterruptSpell(slot, false);',
                            '(void)mount; unit->InterruptSpell(slot, false);')

fixture = r'''
#include <algorithm>
#include <cassert>
#include <iostream>
#include <string>
#include <vector>
using uint32=unsigned;
constexpr unsigned CLASS_PALADIN=2;
constexpr unsigned MAX_EFFECT_INDEX=3,SPELL_AURA_MOUNTED=78;
enum CurrentSpellTypes {CURRENT_MELEE_SPELL,CURRENT_GENERIC_SPELL,CURRENT_CHANNELED_SPELL,CURRENT_AUTOREPEAT_SPELL};
struct SpellEntry {unsigned EffectApplyAuraName[MAX_EFFECT_INDEX]={};};
struct Spell {SpellEntry* m_spellInfo;};
struct Event { explicit Event(char const* = ""){} };
struct Unit {
 virtual ~Unit()=default;
 Spell* current[4]={};unsigned interrupted=0;
 Spell* GetCurrentSpell(CurrentSpellTypes slot){return current[slot];}
 void InterruptSpell(CurrentSpellTypes slot,bool){current[slot]=nullptr;++interrupted;}
};
struct Creature:Unit{};
struct Player:Unit {
 bool mounted=false,combat=false,casting=false,tank=true;
 Unit* pet=nullptr;
 bool IsMounted(){return mounted;} bool IsInCombat(){return combat;}
 bool IsNonMeleeSpellCasted(bool,bool,bool){return casting||current[CURRENT_GENERIC_SPELL]||current[CURRENT_CHANNELED_SPELL];}
 bool IsAlive(){return true;}bool IsInWorld(){return true;}bool IsBeingTeleported(){return false;}
 unsigned GetGUIDLow(){return 83;}Unit* GetPet(){return pet;}
 float GetPositionX(){return 0;}float GetPositionY(){return 0;}
 bool IsWithinDistInMap(Unit*,float){return true;}
};
struct BotMem {bool insideFsm=false,positionSlotAttempted=false,positionSlotOwned=false,positionSlotConsumed=false;};
struct Snapshot {Player* bot=nullptr;Unit* target=nullptr;bool casting=false;float power=100;};
bool nativeCast=true,nearby=true,safe=true,cover=false,aura=false,cone=false;
bool pending=true; unsigned checks=0,mounts=0,unmounts=0,moves=0,instants=0,casts=0;
bool mountAvailable=true;unsigned suspended=0,urgentMoves=0,otherActions=0;
bool partyCombat=false;
BotMem memory;BotMem* Mem(unsigned){return &memory;}
std::vector<std::string> trace;
struct PlayerbotAI {
 Player* bot; explicit PlayerbotAI(Player* p):bot(p){}
 Player* GetBot(){return bot;}void ResetAIInternalUpdateDelay(){}
 static bool IsTank(Player* p){return p->tank;}
 void Unmount(){++unmounts;bot->mounted=false;trace.push_back("unmount");}
 bool DoSpecificAction(char const*,Event,bool){++mounts;return mountAvailable;}
};
namespace akilzon {
 enum class GauntletRide {None,Riding,Arrived};
 GauntletRide phase=GauntletRide::None;
 GauntletRide GauntletRideOf(Player*){return phase;}
 bool mountEligible=true;
 bool GauntletWantsMount(Player*){return mountEligible&&phase==GauntletRide::Riding;}
 bool GauntletActive(Player*){return phase!=GauntletRide::None;}
 bool GauntletTravelHeld(Player* p){return phase==GauntletRide::Riding||(phase==GauntletRide::Arrived&&p->mounted);}
 bool GauntletCampOpening(Player* p){return p->tank&&phase==GauntletRide::Arrived&&pending;}
 void GauntletCampConsecrated(Player*){pending=false;}
}
namespace partypos {
 bool SafeFromHazards(Player*,float,float){return safe;}
 bool CastCoverActive(Player*){return cover;}
 bool TrackedConeEnemy(Player*){return cone;}
}
namespace aurahazard {bool Active(Player*){return aura;}}
namespace ai::encounterposition::mechanics {void EnsureProviders(){}}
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
bool SuspendOffense(Player*){++suspended;return true;}
namespace ai::dpsfsm {
 bool PartyInCombat(Player* player,bool){return player->IsInCombat()||partyCombat;}
}
using ai::dpsfsm::PartyInCombat;
namespace dpsfsm=ai::dpsfsm;
bool TickUrgentPosition(PlayerbotAI*){++urgentMoves;return true;}
void BeginFrame(PlayerbotAI*){memory={};}
bool JanalaiAoeReady(Player*){return true;}
double TP(BotMem*,char const*,double value){return value;}
uint32 SpellId(PlayerbotAI*,Player*,BotMem*,char const*,bool){return 27173;}
uint32 SpellIdAtRank(PlayerbotAI*,BotMem*,char const*,uint32,bool){return 26573;}
bool PalConsecrationWorth(PlayerbotAI*,BotMem*,Player*,Unit*,float){return nearby;}
bool CastSelfCenteredId(PlayerbotAI*,BotMem*,Snapshot&,uint32,char const*)
{++casts;trace.push_back("consecration");return nativeCast;}
// INSERT_PAL
// INSERT_RIDE
// INSERT_TRAVEL
void UpdateTravel(PlayerbotAI* ai){
// INSERT_UPDATE_START
 ++otherActions;
}
struct MountAction {
 Player* bot;bool Mount(Player*,bool){++mounts;return true;}
 bool UnMount(){++unmounts;bot->mounted=false;return true;}
 bool Execute(){Player* requester=bot;(void)requester;
 // INSERT_MOUNT
 return false;}
};
void Reset(BotMem& m){m={};mounts=unmounts=moves=instants=casts=0;trace.clear();safe=true;cover=aura=cone=partyCombat=false;nativeCast=nearby=pending=true;}
void Expect(bool value){++checks;if(!value)std::cerr<<"failed check "<<checks<<std::endl;assert(value);}
int main(){
 Player p;PlayerbotAI ai(&p);BotMem m;
 using akilzon::GauntletRide;
 akilzon::phase=GauntletRide::None;
 Expect(!TickGauntletRide(&ai,&m,&p)&&!mounts&&!moves&&!casts);
 akilzon::phase=GauntletRide::Riding;
 Expect(TickGauntletRide(&ai,&m,&p)&&mounts==1&&!moves&&!m.insideFsm);
 Reset(m);p.casting=true;
 Expect(TickGauntletRide(&ai,&m,&p)&&!mounts&&!moves);
 p.casting=false;
 mountAvailable=false;
 Expect(TickGauntletRide(&ai,&m,&p)&&mounts==1&&moves==1&&!p.mounted);
 mountAvailable=true;
 Reset(m);p.mounted=true;
 Expect(TickGauntletRide(&ai,&m,&p)&&moves==1&&!mounts&&!casts&&!m.insideFsm);
 Expect(m.positionSlotOwned&&m.positionSlotConsumed);
 Reset(m);p.combat=true;
 Expect(!TickGauntletRide(&ai,&m,&p)&&!moves&&!casts&&!unmounts&&!mounts&&p.mounted);
 Expect(!m.insideFsm&&!m.positionSlotConsumed);
 Reset(m);p.combat=false;p.mounted=true;partyCombat=true;
 // The rider itself is out of combat, but a teammate needs the normal rotation.
 Expect(!TickGauntletTravel(&ai)&&!suspended&&!moves&&unmounts==1&&!p.mounted);
 Expect(!TickGauntletRide(&ai,&m,&p)&&!mounts&&!moves);
 Reset(m);p.combat=true;p.mounted=false;
 Expect(!TickGauntletRide(&ai,&m,&p)&&!instants&&!mounts&&!casts);
 Reset(m);p.combat=false;p.mounted=true;safe=false;
 Expect(!TickGauntletRide(&ai,&m,&p)&&!moves&&!casts&&!mounts);
 Reset(m);cover=true;
 Expect(!TickGauntletRide(&ai,&m,&p)&&!moves);
 Reset(m);p.combat=false;p.mounted=true;akilzon::phase=GauntletRide::Arrived;nearby=false;
 Expect(TickGauntletRide(&ai,&m,&p)&&!p.mounted&&!pending&&casts==1&&!moves);
 Expect(trace==std::vector<std::string>({"unmount","consecration"})&&!m.insideFsm);
 Expect(!TickGauntletRide(&ai,&m,&p)&&casts==1);
 Reset(m);nativeCast=false;p.mounted=true;
 Expect(!TickGauntletRide(&ai,&m,&p)&&pending&&casts==1&&!p.mounted);
 Reset(m);p.tank=false;p.mounted=true;
 Expect(!TickGauntletRide(&ai,&m,&p)&&!p.mounted&&!casts);
 Reset(m);p.tank=true;p.mounted=true;akilzon::phase=GauntletRide::Riding;Snapshot s;s.bot=&p;
 Expect(!PalConsecrate(&ai,&m,s)&&!casts);
 p.mounted=false;p.combat=true;
 Expect(PalConsecrate(&ai,&m,s)&&casts==1);
 MountAction action{&p};p.mounted=true;p.combat=false;
 Expect(!action.Execute()&&p.mounted&&!unmounts&&!mounts);
 partyCombat=true;
 Expect(action.Execute()&&!p.mounted&&unmounts==1&&!mounts);
 Expect(!action.Execute()&&!mounts);
 partyCombat=false;p.combat=true;Expect(!action.Execute()&&!mounts);
 p.combat=false;Expect(action.Execute()&&mounts==1);
 akilzon::phase=GauntletRide::Arrived;p.mounted=true;
 Expect(action.Execute()&&!p.mounted&&unmounts==2);
 Reset(m);akilzon::phase=GauntletRide::Riding;p.combat=true;p.mounted=true;
 SpellEntry ordinary,mountSpell;mountSpell.EffectApplyAuraName[0]=SPELL_AURA_MOUNTED;
 Spell heal{&ordinary},control{&ordinary},repeat{&ordinary},mountCast{&mountSpell};
 Unit pet;p.pet=&pet;
 p.current[CURRENT_GENERIC_SPELL]=&heal;p.current[CURRENT_CHANNELED_SPELL]=&control;
 p.current[CURRENT_AUTOREPEAT_SPELL]=&repeat;pet.current[CURRENT_GENERIC_SPELL]=&control;
 UpdateTravel(&ai);
 Expect(otherActions==1&&!p.mounted&&unmounts==1&&!suspended&&!p.interrupted&&!pet.interrupted&&!moves);
 p.combat=false;p.mounted=true;partyCombat=true;
 UpdateTravel(&ai);
 Expect(otherActions==2&&!p.mounted&&unmounts==2&&!suspended&&p.current[CURRENT_GENERIC_SPELL]==&heal);
 Expect(!TickGauntletRide(&ai,&m,&p)&&!mounts&&!moves);
 partyCombat=false;p.mounted=true;
 UpdateTravel(&ai);
 Expect(otherActions==2&&suspended==1&&moves==1&&p.interrupted==3&&pet.interrupted==1);
 p.current[CURRENT_GENERIC_SPELL]=&mountCast;
 unsigned const stopped=p.interrupted;
 UpdateTravel(&ai);
 Expect(p.current[CURRENT_GENERIC_SPELL]==&mountCast&&p.interrupted==stopped&&otherActions==2);
 p.current[CURRENT_GENERIC_SPELL]=nullptr;safe=false;UpdateTravel(&ai);
 Expect(urgentMoves==1&&otherActions==2&&!casts&&!instants);
 safe=true;p.mounted=true;akilzon::phase=GauntletRide::Arrived;
 UpdateTravel(&ai);Expect(otherActions==3&&pending&&!casts&&!p.mounted&&unmounts==3);
 UpdateTravel(&ai);Expect(otherActions==4&&pending&&!casts);
 akilzon::phase=GauntletRide::None;UpdateTravel(&ai);Expect(otherActions==5);
 Reset(m);akilzon::phase=GauntletRide::Riding;akilzon::mountEligible=false;p.mounted=true;
 Expect(TickGauntletTravel(&ai)&&!p.mounted&&unmounts==1&&!mounts&&moves==1);
 Reset(m);p.mounted=true;
 Expect(action.Execute()&&!p.mounted&&unmounts==1&&!mounts);
 Expect(!action.Execute()&&!mounts);
 std::cout<<checks<<" scheduling/native-boundary checks passed\n";
}
'''
generated = fixture.replace('// INSERT_PAL', pal).replace('// INSERT_RIDE', ride).replace('// INSERT_MOUNT', mount_body)
generated = generated.replace('// INSERT_TRAVEL', travel).replace('// INSERT_UPDATE_START', update_start)
(out/'generated.cpp').write_text(generated, encoding='utf8')
(out/'source_hashes.json').write_text(json.dumps({
    'PalConsecrate':hashlib.sha256(pal.encode()).hexdigest(),
    'TickGauntletRide':hashlib.sha256(ride.encode()).hexdigest(),
    'TickGauntletTravel':hashlib.sha256(travel.encode()).hexdigest(),
    'UpdateTravelEntry':hashlib.sha256(update_start.encode()).hexdigest(),
    'mount_branch':hashlib.sha256(mount_body.encode()).hexdigest(),
    'negative':args.negative}, indent=2))
subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-O1','-g',
                '-fsanitize=address,undefined','-fno-pie','-no-pie',str(out/'generated.cpp'),
                '-o',str(out/'test')], check=True)
result = subprocess.run([str(out/'test')], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
(out/'results.txt').write_text(result.stdout)
print(result.stdout, end='')
raise SystemExit(result.returncode)
