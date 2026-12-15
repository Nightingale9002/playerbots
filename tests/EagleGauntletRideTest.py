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
                                          'skip-travel-stop', 'cancel-mount', 'stop-for-minor-heal'])
args = parser.parse_args()
root = Path(__file__).resolve().parents[1]
out = args.out or Path(tempfile.mkdtemp(prefix='eagle-ride-'))
out.mkdir(parents=True, exist_ok=True)
fsm = (root/'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf8')
mount = (root/'playerbot/strategy/actions/CheckMountStateAction.cpp').read_text(encoding='utf8')
gauntlet = (root/'playerbot/encounters/akilzon/akilzon.cpp').read_text(encoding='utf8')
gauntlet_header = (root/'playerbot/encounters/akilzon/akilzon.h').read_text(encoding='utf8')
ride_policy = extract(gauntlet_header, 'struct GauntletProgress') + ';\n'
ride_policy += 'GauntletProgress progress;\nGauntletProgress& GauntletMemory(Player*) { return progress; }\n'
ride_policy += '\n'.join(extract(gauntlet, marker) for marker in [
    'bool GauntletOnFoot(', 'bool GauntletWantsMount(',
    'void GauntletMountResolved(', 'bool GauntletCampCombatReady(', 'bool GauntletTravelHeld('])
pal = extract(fsm, 'bool PalConsecrate(')
ride = extract(fsm, 'static bool TickGauntletRide(')
healing = extract(fsm, 'static void TickGauntletHealing(')
travel = extract(fsm, 'bool TickGauntletTravel(')
update = (root/'playerbot/PlayerbotAI.cpp').read_text(encoding='utf8')
update = extract(update, 'void ai::dpsfsm::Update(')
update_start = update[update.index('    BeginFrame(ai);'):update.index('    ai::encountergroup::Update(bot);')]
start = mount.index('    if (akilzon::GauntletWantsMount(bot)')
end = mount.index('    bool hasEnemy', start)
mount_body = mount[start:end]
if args.negative == 'dismount-enroute':
    travel = travel.replace('        bool const healing', '''        if (PartyInCombat(bot, false) && bot->IsMounted())
        {
            ai->Unmount();
            return false;
        }
        bool const healing''')
elif args.negative == 'skip-camp-cast':
    ride = ride.replace('if (PalConsecrate(ai, m, opening)) return true;',
                        'if (false && PalConsecrate(ai, m, opening)) return true;')
elif args.negative == 'cast-enroute':
    pal = pal.replace('\n            || (s.bot->IsMounted() && akilzon::GauntletWantsMount(s.bot))', '')
elif args.negative == 'skip-travel-stop':
    update_start = update_start.replace('if (TickGauntletTravel(ai))', 'if (false && TickGauntletTravel(ai))')
elif args.negative == 'cancel-mount':
    travel = travel.replace('allowed |= cast->m_spellInfo->EffectApplyAuraName[i] == SPELL_AURA_MOUNTED;',
                            'allowed |= false;')
elif args.negative == 'stop-for-minor-heal':
    healing = healing.replace('if (!critical) return;', '')

fixture = r'''
#include <algorithm>
#include <cassert>
#include <ctime>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <cstring>
using uint32=unsigned;
constexpr unsigned CLASS_WARRIOR=1,CLASS_PALADIN=2,CLASS_DRUID=11;
constexpr unsigned MAX_EFFECT_INDEX=3,SPELL_AURA_MOUNTED=78;
enum CurrentSpellTypes {CURRENT_MELEE_SPELL,CURRENT_GENERIC_SPELL,CURRENT_CHANNELED_SPELL,CURRENT_AUTOREPEAT_SPELL};
struct SpellEntry {unsigned EffectApplyAuraName[MAX_EFFECT_INDEX]={};bool heal=false,positive=false;};
struct Spell {SpellEntry* m_spellInfo;};
bool IsPositiveSpell(SpellEntry const* entry){return entry->positive;}
struct Event { explicit Event(char const* = ""){} };
struct Unit {
 virtual ~Unit()=default;
 Spell* current[4]={};unsigned interrupted=0;
 Spell* GetCurrentSpell(CurrentSpellTypes slot){return current[slot];}
 void InterruptSpell(CurrentSpellTypes slot,bool){current[slot]=nullptr;++interrupted;}
 virtual bool IsPlayer() const{return false;}
};
struct Creature:Unit{};
enum class MovementOwner {BossMechanic};
struct MotionMaster {
 bool moving=false,owned=false;
 unsigned holds=0;
 bool OwnsBotMovement(MovementOwner) const{return owned;}
 bool HoldBotPosition(MovementOwner){++holds;moving=false;return true;}
};
constexpr unsigned POWER_MANA=0;
struct Player:Unit {
 bool mounted=false,combat=false,casting=false,tank=true,real=false,healer=false;
 unsigned guid=83,classId=CLASS_PALADIN;
 MotionMaster motion;
 Unit* pet=nullptr;
 bool IsMounted(){return mounted;} bool IsInCombat(){return combat;}
 bool IsNonMeleeSpellCasted(bool,bool,bool){return casting||current[CURRENT_GENERIC_SPELL]||current[CURRENT_CHANNELED_SPELL];}
 bool IsAlive(){return true;}bool IsInWorld(){return true;}bool IsBeingTeleported(){return false;}
 bool isRealPlayer(){return real;}
 bool IsPlayer() const override{return true;}
 bool HasGCD(void*){return false;}
 bool HasCharmer(){return false;}
 float GetPowerPercent(unsigned){return 100;}
 MotionMaster* GetMotionMaster(){return &motion;}
 unsigned getClass(){return classId;}
 unsigned GetGUIDLow(){return guid;}Unit* GetPet(){return pet;}
 float GetPositionX(){return 0;}float GetPositionY(){return 0;}
 float distance=0;
 bool IsWithinDistInMap(Unit*,float range){return distance<=range;}
};
struct ObjectGuid {};
struct GuidPosition { GuidPosition()=default; explicit GuidPosition(Player*){} };
template<class T> struct StubValue { void Set(T){} void Reset(){} };
struct StubContext {
 template<class T> StubValue<T>* GetValue(char const*){ static StubValue<T> value; return &value; }
};
enum class Spec {Unknown,Heal};
struct BotMem {
 bool insideFsm=false,positionSlotAttempted=false,positionSlotOwned=false,positionSlotConsumed=false,castThisTick=false;
 Spec spec=Spec::Unknown;
 std::time_t specCheckedAt=0;
};
struct Snapshot {Player* bot=nullptr;Unit* target=nullptr;bool casting=false;float power=100;int healing=0;};
bool nativeCast=true,nearby=true,safe=true,cover=false,aura=false,cone=false;
bool pending=true; unsigned checks=0,mounts=0,unmounts=0,moves=0,instants=0,casts=0,healingTicks=0;
bool mountAvailable=true,mountSpeedLimited=true;unsigned suspended=0,urgentMoves=0,otherActions=0;
bool partyCombat=false,instantAvailable=false,castable=true;
float patientHp=100;
Player patient;
Player* leadTank=nullptr;
BotMem memory;BotMem* Mem(unsigned){return &memory;}
std::vector<std::string> trace;
struct PlayerbotAI {
 Player* bot; explicit PlayerbotAI(Player* p):bot(p){}
 Player* GetBot(){return bot;}void ResetAIInternalUpdateDelay(){}
 StubContext context;
 StubContext* GetAiObjectContext(){return &context;}
 static bool IsTank(Player* p){return p->tank;}
 static bool IsHeal(Player* p){return p->healer;}
 static bool IsHealSpell(SpellEntry const* entry){return entry->heal;}
 bool SkillIssuedThisTick(){return false;}
 bool HasAura(char const*,Unit*){return false;}
 bool CanCastSpell(uint32,Unit*,unsigned,bool){return castable;}
 void Unmount(){++unmounts;bot->mounted=false;trace.push_back("unmount");}
 bool DoSpecificAction(char const* name,Event,bool)
 {
  if (std::strcmp(name,"follow")==0) return true;
  ++mounts;bot->casting=mountAvailable;return mountAvailable;
 }
};
namespace akilzon {
 enum class GauntletRide {None,Riding,Arrived};
 GauntletRide phase=GauntletRide::None;
 GauntletRide GauntletRideOf(Player*){return phase;}
 Player* GauntletTank(Player* p){return leadTank ? leadTank : p;}
 bool GauntletCanRide(Player*){return true;}
 bool GauntletPreparingWithLeader(Player*){return false;}
 // INSERT_RIDE_POLICY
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
namespace ai::encounterposition::mechanics {void EnsureProviders(){}}
namespace encounterposition {MovementOwner MechanicMovementOwner(Player*){return MovementOwner::BossMechanic;}}
namespace kaelthas {bool MovingForCast(Player* bot){return bot->motion.moving;}}
namespace healingpause {bool Active(PlayerbotAI*){return false;}}
namespace nightbane {bool CollectorRecoveryBoss(Player*){return false;}}
namespace janalai {
 bool CollectingHatchlings(Player*){return false;}
 bool CollectorBossTarget(Player*,Unit*){return false;}
 std::vector<Creature*> Hatchlings(Player*){return {};}
}
enum class PartySlotMoveResult {NotOwned,ContinueRotation,HoldRotation};
struct MoveToPartySlotAction {
 Player* bot;
 explicit MoveToPartySlotAction(PlayerbotAI* ai):bot(ai->bot){}
 PartySlotMoveResult ExecuteForFsm(Event&,bool){
  ++moves;bot->motion.moving=bot->motion.owned=true;
  trace.push_back("move");return PartySlotMoveResult::HoldRotation;
 }
};
void BuildSnapshot(PlayerbotAI* ai,BotMem*,Snapshot& s){s.bot=ai->bot;s.casting=ai->bot->casting;}
bool TickTankMovingInstants(PlayerbotAI*,BotMem*,Player*){++instants;return false;}
bool SuspendOffense(Player*){++suspended;return true;}
namespace ai::dpsfsm {
 enum class TickResult {Decline,Acted,Hold};
 bool PartyInCombat(Player* player,bool){return player->IsInCombat()||partyCombat;}
}
using ai::dpsfsm::PartyInCombat;
namespace dpsfsm=ai::dpsfsm;
struct HealCfg {
 char const* instantHeal="holy shock", *finisher=nullptr, *flashHeal="flash of light",
  *shield=nullptr, *renew=nullptr, *tankHot=nullptr, *bigHeal="holy light";
};
struct HealTgt {Unit* u;float hpPct;bool tank;float emergencyHp=50;};
struct HealDuty {int role=1;};
Spec DetectSpec(PlayerbotAI*){return Spec::Heal;}
HealCfg const* RescueHealCfgFor(Player*,Spec){static const HealCfg cfg;return &cfg;}
uint32 HealSafeNow(){return 1;}
void HealFlushPending(PlayerbotAI*,BotMem*,Snapshot&,uint32){}
void HealCollectTargets(PlayerbotAI*,BotMem*,Snapshot&,std::vector<HealTgt>& targets)
{++healingTicks;targets.push_back({&patient,patientHp,true});}
HealDuty HealDutyFor(Player*,BotMem*,int){return {};}
double HealTankTargetPct(BotMem*,int,int){return 85;}
bool HealTankNeedsCare(PlayerbotAI*,BotMem*,Snapshot&,HealDuty const&,std::vector<HealTgt> const&)
{return patientHp<85;}
void HealPrioritizeTanks(PlayerbotAI*,BotMem*,Snapshot&,HealCfg const*,std::vector<HealTgt>&,bool){}
HealTgt const* HealLowestCurrent(std::vector<HealTgt> const& targets,float& hp)
{if(targets.empty())return nullptr;hp=targets.front().hpPct;return &targets.front();}
bool EmergencyCast(PlayerbotAI*,BotMem*,Snapshot& s,char const* name,Unit*,bool instantOnly=false)
{
 if (!castable) return false;
 if (std::string(name)=="holy shock") {
  if (!instantAvailable) return false;
  ++instants;trace.push_back("instant heal");return true;
 }
 if (instantOnly||s.bot->motion.moving) return false;
 ++casts;trace.push_back("heal cast");return true;
}
bool TickUrgentPosition(PlayerbotAI*){++urgentMoves;return true;}
void BeginFrame(PlayerbotAI*){memory={};}
bool JanalaiAoeReady(Player*){return true;}
double TP(BotMem*,char const*,double value){return value;}
uint32 SpellId(PlayerbotAI*,Player*,BotMem*,char const*,bool){return 27173;}
bool Ready(Player*,uint32){return true;}
uint32 SpellIdAtRank(PlayerbotAI*,BotMem*,char const*,uint32,bool){return 26573;}
bool PalConsecrationWorth(PlayerbotAI*,BotMem*,Player*,Unit*,float){return nearby;}
bool CastSelfCenteredId(PlayerbotAI*,BotMem*,Snapshot&,uint32,char const*)
{++casts;trace.push_back("consecration");return nativeCast;}
// INSERT_PAL
// INSERT_RIDE
// INSERT_HEALING
// INSERT_TRAVEL
void UpdateTravel(PlayerbotAI* ai){
// INSERT_UPDATE_START
 ++otherActions;
}
struct MountAction {
 Player* bot;bool Mount(Player*,bool limitSpeedToGroup){++mounts;mountSpeedLimited=limitSpeedToGroup;return true;}
 bool UnMount(){++unmounts;bot->mounted=false;return true;}
 bool Execute(){Player* requester=bot;(void)requester;
 // INSERT_MOUNT
 return false;}
};
void Reset(BotMem& m,Player& p,Player* lead=nullptr){
 m={};mounts=unmounts=moves=instants=casts=healingTicks=suspended=urgentMoves=otherActions=0;
 trace.clear();safe=true;cover=aura=cone=partyCombat=instantAvailable=false;mountSpeedLimited=true;
 nativeCast=nearby=pending=castable=mountAvailable=true;patientHp=100;
 akilzon::progress={};p.motion={};p.casting=false;leadTank=lead;
}
void Expect(bool value,char const* detail=""){
 ++checks;if(!value)std::cerr<<"failed check "<<checks<<" "<<detail<<std::endl;assert(value);
}
int main(){
 Player p;PlayerbotAI ai(&p);BotMem& m=memory;
 using akilzon::GauntletRide;
 akilzon::phase=GauntletRide::None;
 Expect(!TickGauntletRide(&ai,&m,&p)&&!mounts&&!moves&&!casts);
 akilzon::phase=GauntletRide::Riding;
 Expect(TickGauntletRide(&ai,&m,&p)&&mounts==1&&!moves&&!m.insideFsm);
 Reset(m,p);p.casting=true;
 Expect(TickGauntletRide(&ai,&m,&p)&&!mounts&&!moves);
 p.casting=false;
 mountAvailable=false;
 Expect(TickGauntletRide(&ai,&m,&p)&&mounts==1&&moves==1&&!p.mounted);
 mountAvailable=true;
 Reset(m,p);p.mounted=true;
 Expect(TickGauntletRide(&ai,&m,&p)&&moves==1&&!mounts&&!casts&&!m.insideFsm);
 Expect(m.positionSlotOwned&&m.positionSlotConsumed);
 Reset(m,p);p.combat=true;p.mounted=true;partyCombat=true;
 Expect(TickGauntletRide(&ai,&m,&p)&&moves==1&&!mounts&&!unmounts&&p.mounted);
 Player lead;lead.guid=84;lead.mounted=true;
 Reset(m,p,&lead);p.tank=false;p.healer=true;p.mounted=true;akilzon::phase=GauntletRide::Riding;
 patientHp=40;p.combat=false;partyCombat=true;
 Expect(TickGauntletTravel(&ai)&&p.mounted&&!unmounts&&!healingTicks,
     "a mounted healer stays mounted while the lead tank is still riding");
 lead.mounted=false;lead.combat=true;instantAvailable=true;p.distance=45;
 Expect(TickGauntletTravel(&ai)&&p.mounted&&!healingTicks,"distant healer rides into range");
 p.distance=35;
 Reset(m,p,&lead);patientHp=40;instantAvailable=true;partyCombat=true;
 Expect(TickGauntletTravel(&ai)&&!p.mounted&&unmounts==1&&moves==1&&instants==1,
     "a healer dismounts and heals while moving on the first in-range update");
 lead.mounted=true;lead.combat=false;p.distance=0;
 Reset(m,p,&lead);p.mounted=true;akilzon::phase=GauntletRide::Arrived;
 Expect(TickGauntletRide(&ai,&m,&p)&&p.mounted&&!unmounts,
     "an arrived healer stays mounted while the tank has not reached camp");
 lead.mounted=false;patientHp=40;instantAvailable=true;
 UpdateTravel(&ai);
 Expect(p.mounted&&!unmounts&&!otherActions,
   "an on-foot tank still does not release an arrived follower before reaching camp");
 akilzon::progress.rideArrived.insert(lead.guid);
 UpdateTravel(&ai);
 Expect(!p.mounted&&unmounts==1&&otherActions==1,
   "tank arrival releases the follower in the same update without waiting for the roster");
 lead.mounted=true;
 Reset(m,p,&lead);p.mounted=true;p.healer=true;akilzon::phase=GauntletRide::Arrived;
 Expect(!akilzon::GauntletOnFoot(&lead));
 Expect(TickGauntletTravel(&ai)&&p.mounted&&!unmounts&&!otherActions,
     "an arrived follower stays held while the lead tank is still mounted");
 lead.mounted=false;
 akilzon::progress.rideArrived.insert(lead.guid);
 Expect(!TickGauntletTravel(&ai)&&!p.mounted&&unmounts==1&&!moves&&!otherActions
     &&!casts&&!instants,
     "a follower dismounts only after the lead tank starts the on-foot mode");
 Reset(m,p);p.tank=true;p.healer=false;p.mounted=false;p.combat=false;
 mountAvailable=false;akilzon::phase=GauntletRide::Riding;
 Expect(!TickGauntletTravel(&ai)&&!p.mounted&&moves==1&&mounts==1,
     "an unmounted lead tank is released to begin threat actions while advancing");
 UpdateTravel(&ai);
 Expect(mounts==1&&otherActions==1&&moves==2,"a failed mount request is not repeated");
 Reset(m,p);p.combat=false;
 Expect(TickGauntletTravel(&ai)&&p.casting&&mounts==1&&!moves,
     "a successful mount request holds the route while mounting");
 p.casting=false;
 UpdateTravel(&ai);
 Expect(mounts==1&&otherActions==1&&moves==1,"an interrupted mount changes to walking");
 Reset(m,p,&lead);p.tank=false;p.healer=true;p.mounted=false;p.combat=false;lead.real=true;lead.mounted=false;
 patientHp=40;instantAvailable=true;akilzon::phase=GauntletRide::Riding;
 Expect(TickGauntletTravel(&ai)&&healingTicks==1&&instants==1,
     "followers keep their route and heal when a human lead tank is on foot");
 akilzon::phase=GauntletRide::Arrived;
 UpdateTravel(&ai);
 Expect(otherActions==1,"a human tank's on-foot opening releases each arrived follower independently");
 akilzon::phase=GauntletRide::Riding;
 Reset(m,p);p.tank=true;p.healer=false;p.combat=false;p.mounted=false;
 SpellEntry mountEntry;mountEntry.EffectApplyAuraName[0]=SPELL_AURA_MOUNTED;
 Spell mountCast{&mountEntry};p.current[CURRENT_GENERIC_SPELL]=&mountCast;
 Expect(TickGauntletTravel(&ai)&&p.current[CURRENT_GENERIC_SPELL]==&mountCast&&!moves&&!unmounts);
 p.current[CURRENT_GENERIC_SPELL]=nullptr;
 Reset(m,p);akilzon::phase=GauntletRide::Riding;
 MountAction mountAction{&p};
 Expect(mountAction.Execute()&&mounts==1&&!mountSpeedLimited,
     "the Eagle Road mount does not cap an individual rider to group speed");
 Reset(m,p);p.mounted=true;p.combat=true;
 Expect(TickGauntletTravel(&ai)&&suspended==1&&moves==1&&!unmounts&&p.mounted);
 m={};p.mounted=false;
 Expect(!TickGauntletTravel(&ai)&&suspended==1&&moves==2&&!mounts&&instants==1);
 Reset(m,p,&lead);p.tank=false;p.mounted=false;p.combat=true;partyCombat=true;
 Expect(TickGauntletTravel(&ai)&&suspended==1&&moves==1&&!healingTicks);
 SpellEntry buffEntry;buffEntry.positive=true;
 Spell buff{&buffEntry};Unit pet;p.pet=&pet;
 p.current[CURRENT_GENERIC_SPELL]=pet.current[CURRENT_CHANNELED_SPELL]=&buff;
 Reset(m,p,&lead);p.healer=true;patientHp=70;instantAvailable=true;
 Expect(TickGauntletTravel(&ai)&&suspended==1&&moves==1&&healingTicks==1&&instants==1);
 Expect(!p.current[CURRENT_GENERIC_SPELL]&&!pet.current[CURRENT_CHANNELED_SPELL]&&p.motion.moving);
 Reset(m,p,&lead);patientHp=70;
 Expect(TickGauntletTravel(&ai)&&moves==1&&!instants&&!casts&&!p.motion.holds);
 Reset(m,p,&lead);patientHp=40;castable=false;
 Expect(TickGauntletTravel(&ai)&&moves==1&&!casts&&p.motion.moving&&!p.motion.holds);
 Reset(m,p,&lead);patientHp=40;
 Expect(TickGauntletTravel(&ai)&&moves==1&&casts==1&&!p.motion.moving&&p.motion.holds==1);
 Expect(trace==std::vector<std::string>({"move","heal cast"})&&!m.insideFsm);
 Reset(m,p,&lead);patientHp=40;
 SpellEntry healEntry;healEntry.heal=healEntry.positive=true;
 Spell healCast{&healEntry};p.current[CURRENT_GENERIC_SPELL]=&healCast;
 Expect(TickGauntletTravel(&ai)&&!moves&&!healingTicks&&p.current[CURRENT_GENERIC_SPELL]==&healCast);
 p.current[CURRENT_GENERIC_SPELL]=nullptr;
 Reset(m,p,&lead);
 Expect(TickGauntletTravel(&ai)&&moves==1&&!casts&&p.motion.moving);
 Reset(m,p,&lead);cover=true;patientHp=40;
 Expect(TickGauntletTravel(&ai)&&urgentMoves==1&&!moves&&!casts);
 Reset(m,p,&lead);p.real=true;
 Expect(!TickGauntletTravel(&ai)&&!suspended&&!moves&&!healingTicks);
 p.real=false;p.tank=true;p.healer=false;p.casting=false;p.combat=false;p.mounted=false;partyCombat=false;
 Reset(m,p);p.combat=false;p.mounted=true;safe=false;
 Expect(!TickGauntletRide(&ai,&m,&p)&&!moves&&!casts&&!mounts);
 Reset(m,p);cover=true;
 Expect(!TickGauntletRide(&ai,&m,&p)&&!moves);
 Reset(m,p);p.combat=false;p.mounted=true;akilzon::phase=GauntletRide::Arrived;nearby=false;
 Expect(TickGauntletRide(&ai,&m,&p)&&!p.mounted&&!pending&&casts==1&&!moves);
 Expect(trace==std::vector<std::string>({"unmount","consecration"})&&!m.insideFsm);
 Expect(!TickGauntletRide(&ai,&m,&p)&&casts==1);
 Reset(m,p);nativeCast=false;p.mounted=true;
 Expect(!TickGauntletRide(&ai,&m,&p)&&pending&&casts==1&&!p.mounted);
 Reset(m,p,&lead);p.tank=false;p.mounted=true;
 Expect(!TickGauntletRide(&ai,&m,&p)&&!p.mounted&&!casts);
 Reset(m,p);p.tank=true;p.mounted=true;akilzon::phase=GauntletRide::Riding;Snapshot s;s.bot=&p;
 Expect(!PalConsecrate(&ai,&m,s)&&!casts);
 p.mounted=false;p.combat=true;
 Expect(PalConsecrate(&ai,&m,s)&&casts==1);
 MountAction action{&p};p.mounted=true;p.combat=false;
 Expect(!action.Execute()&&p.mounted&&!unmounts&&!mounts);
 partyCombat=true;
 Expect(action.Execute()&&!p.mounted&&unmounts==1&&!mounts);
 Expect(!action.Execute()&&!mounts);
 partyCombat=false;p.combat=true;Expect(!action.Execute()&&!mounts);
 p.combat=false;Expect(!action.Execute()&&!mounts);
 akilzon::phase=GauntletRide::Arrived;p.mounted=true;
 Expect(action.Execute()&&!p.mounted&&unmounts==2);
 Reset(m,p,&lead);akilzon::phase=GauntletRide::Riding;p.tank=false;p.healer=false;p.real=false;p.mounted=false;p.combat=true;partyCombat=true;
 UpdateTravel(&ai);
 Expect(otherActions==0&&moves==1&&suspended==1);
 p.real=true;
 UpdateTravel(&ai);
 Expect(otherActions==1);
 Reset(m,p);p.real=false;p.tank=true;p.mounted=true;p.combat=false;partyCombat=true;
 Expect(TickGauntletTravel(&ai)&&p.mounted&&!unmounts&&moves==1);
 Reset(m,p);akilzon::phase=GauntletRide::Arrived;p.mounted=true;p.combat=true;
 UpdateTravel(&ai);
 Expect(otherActions==1&&!p.mounted&&unmounts==1&&!moves);
 std::cout<<checks<<" scheduling/native-boundary checks passed\n";
}
'''
generated = fixture.replace('// INSERT_RIDE_POLICY', ride_policy).replace('// INSERT_PAL', pal)
generated = generated.replace('// INSERT_RIDE', ride).replace('// INSERT_HEALING', healing).replace('// INSERT_MOUNT', mount_body)
generated = generated.replace('// INSERT_TRAVEL', travel).replace('// INSERT_UPDATE_START', update_start)
(out/'generated.cpp').write_text(generated, encoding='utf8')
(out/'source_hashes.json').write_text(json.dumps({
    'PalConsecrate':hashlib.sha256(pal.encode()).hexdigest(),
    'TickGauntletRide':hashlib.sha256(ride.encode()).hexdigest(),
    'TickGauntletHealing':hashlib.sha256(healing.encode()).hexdigest(),
    'TickGauntletTravel':hashlib.sha256(travel.encode()).hexdigest(),
    'ride_policy':hashlib.sha256(ride_policy.encode()).hexdigest(),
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
