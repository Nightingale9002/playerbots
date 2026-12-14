#!/usr/bin/env python3
"""Run production Murmur planning/admission fragments with navigation and actor doubles.

No server/database access. Native navigation, spell lifecycle and physics need game QA.
"""
import argparse
import json
from pathlib import Path
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--output-dir', type=Path)
parser.add_argument('--negative-controls', action='store_true')
args = parser.parse_args()
root = Path(__file__).resolve().parents[1]
out = args.output_dir or Path(tempfile.mkdtemp(prefix='murmur-evacuation-'))
out.mkdir(parents=True, exist_ok=True)


def extract(text, marker):
    start = text.index(marker)
    masked = re.sub(r'//[^\n]*|/\*[\s\S]*?\*/|"(?:\\.|[^"\\])*"',
                    lambda m: ' ' * len(m[0]), text)
    paren = masked.index('(', start)
    depth, close = 1, paren + 1
    while depth:
        depth += (masked[close] == '(') - (masked[close] == ')')
        close += 1
    brace = masked.index('{', close)
    depth, end = 1, brace + 1
    while depth:
        depth += (masked[end] == '{') - (masked[end] == '}')
        end += 1
    return text[start:end]


position = (root / 'playerbot/EncounterPositioning.h').read_text(encoding='utf-8-sig')
coordinator = (root / 'playerbot/PartyPositionCoordinator.h').read_text(encoding='utf-8-sig')
hazards = (root / 'playerbot/strategy/values/HazardsValue.cpp').read_text(encoding='utf-8-sig')
dps = (root / 'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8-sig')
survival = extract(dps, '    bool TickSurvival(PlayerbotAI* ai)')
urgent = extract(dps, '    static ai::encounterposition::Result TickPosition(PlayerbotAI* ai, BotMem* m,\n        PositionPhase phase, bool playerPull, bool skipSpread)')
election = 'if (ai::encounterposition::mechanics::MurmurMayShareAuraHazard(bot))'
assert survival.index(election) < survival.index('MoveAwayFromHazard escape(ai)')
assert survival.index(election) < survival.index('if (aurahazard::TickSeparation(ai, bot))')
assert 'MoveToPartySlotAction' not in survival and 'ExecuteSeatMove(' not in survival
assert urgent.index('MurmurMayShareAuraHazard(bot)') < urgent.index('if (maulgarmovement::TickWhirlwind(ai,')
assert 'executeSlot = urgent = true;' in urgent
assert urgent.count('MoveToPartySlotAction move(ai)') == 1
assert '!m->positionSlotAttempted' in urgent

fixture = r'''
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iostream>
#include <list>
#include <map>
#include <mutex>
#include <vector>
#include "MotionGenerators/MovementOwnership.h"
using uint8=uint8_t; using uint32=uint32_t;
constexpr int MOVE_RUN=0,DIST_CALC_NONE=0;
namespace G3D {struct Vector3 {float x=0,y=0,z=0;};}
namespace Movement {using PointsArray=std::vector<G3D::Vector3>;}
struct ObjectGuid {uint32 id=0;bool IsEmpty()const{return !id;}};
struct WorldObject {float x=0,y=0,z=0;float GetPositionX()const{return x;}
 float GetPositionY()const{return y;}float GetPositionZ()const{return z;}
 float GetDistance(float a,float b,float c,int)const{return (x-a)*(x-a)+(y-b)*(y-b)+(z-c)*(z-c);}};
struct Spell {uint32 remaining=6000;uint32 GetCastedTime()const{return remaining;}};
struct Unit:WorldObject {uint32 entry=0,guid=0;bool alive=true,inWorld=true,combat=true;
 uint32 GetEntry()const{return entry;}uint32 GetGUIDLow()const{return guid;}
 ObjectGuid GetObjectGuid()const{return{guid};}bool IsCreature()const{return entry!=0;}
 bool IsAlive()const{return alive;}bool IsInWorld()const{return inWorld;}bool IsInCombat()const{return combat;}};
struct Creature:Unit {bool boom=false;Spell cast;};
struct Map {Creature* boss=nullptr;Creature* GetCreature(ObjectGuid g){return boss&&g.id==boss->guid?boss:nullptr;}};
struct MotionMaster {MovementOwner requested=MovementOwner::BossMechanic;MovementOwnership ownership;
 bool HoldBotPosition(MovementOwner owner){return ownership.Reserve(owner);}
 MovementOwner RequestedBotMovementOwner()const{return requested;}};
struct Group;struct PlayerbotAI;
struct Player:Unit {uint32 mapId=555,instance=16;bool marked=false,heal=false,tank=false,melee=false,controlled=false;
 float reach=10;Map* map=nullptr;Group* group=nullptr;Unit* victim=nullptr;PlayerbotAI* ai=nullptr;MotionMaster motion;
 Map* GetMap(){return map;}uint32 GetMapId()const{return mapId;}uint32 GetInstanceId()const{return instance;}
 Group* GetGroup(){return group;}Unit* GetVictim(){return victim;}PlayerbotAI* GetPlayerbotAI(){return ai;}
 bool IsInMap(Player* p)const{return mapId==p->mapId&&instance==p->instance;}bool HasCharmer()const{return controlled;}
 MotionMaster* GetMotionMaster(){return &motion;}float GetCombatReach()const{return 1.5f;}
 float GetSpeed(int)const{return 7;}void UpdateGroundPositionZ(float,float,float& ground){ground=0;}
 bool CanReachWithMeleeAttack(Creature* boss)const{return std::hypot(x-boss->x,y-boss->y)<reach;}
 std::vector<Unit*> getAttackers(){return{};}};
struct GroupReference {Player* player=nullptr;GroupReference* link=nullptr;
 Player* getSource(){return player;}GroupReference* next(){return link;}};
struct Group {GroupReference refs[3];uint32 GetId()const{return 1;}GroupReference* GetFirstMember(){return refs;}
 void members(Player* a,Player* b){refs[0]={a,&refs[1]};refs[1]={b,nullptr};}};
struct PlayerbotAI {Player* bot;bool movable=true;Player* GetBot(){return bot;}bool CanMove(){return movable;}
 bool IsMelee(Player* p){return p->melee;}static bool IsHeal(Player* p){return p->heal;}
 static bool IsTank(Player* p){return p->tank;}};
namespace aurahazard {struct Rule {uint32 boss=18708,aura=33711;float radius=20,margin=.75f;};
 bool Active(Player* p,Rule* rule=nullptr){if(rule)*rule=Rule{};return p&&p->alive&&p->marked;}
 bool PartyActive(Player* p){for(auto* r=p->group?p->group->GetFirstMember():nullptr;r;r=r->next())if(Active(r->getSource()))return true;return false;}}
namespace hazard {
 enum class HazardKind {PlayerAura,GroundAoe,CastAoe,IdleMobCircle,FrontCone};
 struct Hazard {HazardKind kind=HazardKind::PlayerAura;uint32 spell=33711;};
 constexpr uint8 HAZARD_KIND_ALL=255;uint8 KindBit(HazardKind kind){return 1u<<unsigned(kind);}
 std::list<Hazard> current;
 uint32 BuildHazards(Player*,std::list<Hazard>& out,uint8){out=current;return out.size();}
 bool AuraSeparationSafe(Player* bot,uint32,float radius,float margin,float x,float y,float z){
  for(auto* r=bot->group->GetFirstMember();r;r=r->next()){auto* p=r->getSource();
   if(p&&p!=bot&&p->alive&&p->IsInMap(bot)&&std::hypot(std::hypot(x-p->x,y-p->y),z-p->z)<=radius+1.5f+margin)return false;}
  return true;}
}
namespace ai {namespace spread {
 struct Point {float x=0,y=0,z=0;};
 struct PositionRule {uint32 mapId=555,entry=18708;float innerRadius=25,innerMargin=1,boomMargin=3,hysteresis=2;};
 bool navBlocked=false,wallEast=false;float eastPenalty=0;
 bool Route(Player* bot,Point const& p,Movement::PointsArray& path,float& cost,float){
  if(navBlocked||(wallEast&&p.x>0))return false;
  path={{bot->x,bot->y,bot->z},{p.x,p.y,p.z}};
  cost=std::hypot(std::hypot(p.x-bot->x,p.y-bot->y),p.z-bot->z)+(p.x>36?eastPenalty:0);return true;}
} namespace botmove {
 using ExtraHazardsFn=std::vector<hazard::Hazard>(*)(Player*);
 ExtraHazardsFn& ExtraRouteHazards(){static ExtraHazardsFn fn=nullptr;return fn;}
 using RequiredHazardFn=bool(*)(Player*,hazard::Hazard const&);
 RequiredHazardFn& RequiredRouteHazard(){static RequiredHazardFn fn=nullptr;return fn;}
@ROUTE_HAZARDS@
}}
namespace nightbane {bool SoaksCharredEarth(Player*){return false;}}
struct WorldTimer {static uint32 getMSTime(){return 1;}static uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}};
struct Logger {template<class... A>void outError(char const*,A...){}} sLog;
namespace encounterstrategy {struct Snapshot {uint32 generation=1;};Snapshot* Acquire(){static Snapshot s;return &s;}}
namespace encounteradds {bool PolicyBoss(Player*){return false;}}
namespace partypos {
 enum {ROLE_MELEE,ROLE_RANGED,ROLE_HEALER,MODE_LOS_ALL,MODE_LOS_BACKLINE,MODE_LOS_BREAK};
 struct Slot {uint32 guid=0;uint8 role=0;float x=0,y=0,z=0;};
 using MechanicHazardFn=bool(*)(Player*);using MechanicActiveFn=bool(*)(Player*);
 using MechanicSlotFn=bool(*)(Player*,Slot&);using SeatActiveFn=bool(*)(Player*);using SeatSlotFn=bool(*)(Player*,Slot&);
 MechanicHazardFn& MechanicHazardProvider(){static MechanicHazardFn fn=nullptr;return fn;}
 MechanicActiveFn& MechanicActiveProvider(){static MechanicActiveFn fn=nullptr;return fn;}
 MechanicSlotFn& MechanicSlotProvider(){static MechanicSlotFn fn=nullptr;return fn;}
 SeatActiveFn SeatActiveProvider(){return nullptr;}SeatSlotFn SeatSlotProvider(){return nullptr;}
 bool EngagedByParty(Player*,Unit* u){return u&&u->alive&&u->combat;}
 bool SafeFromHazards(Player*,float,float){return true;}bool CastCoverActive(Player*){return false;}
 bool PolicyBoss(Player*){return false;}float UsableCombatCenterRange(Player* p,Creature*,uint8){return p->melee?p->reach:30;}
 std::vector<Unit*> ScanHostiles(Player* p,float){return p->map->boss?std::vector<Unit*>{p->map->boss}:std::vector<Unit*>{};}
 Spell* LiveMechanicCast(Unit* u,uint32 spell){auto* c=static_cast<Creature*>(u);return c&&c->boom&&spell==33923?&c->cast:nullptr;}
 struct Plan {uint32 strategyGeneration=1,mapId=555,instanceId=16,computedAt=0,bossEntry=18708;int mode=-1;std::vector<Slot> slots;};
 std::map<uint32,Plan>& Plans(){static std::map<uint32,Plan> m;return m;}
 std::mutex& PlanMutex(){static std::mutex m;return m;}
 std::map<uint32,std::vector<uint32>> const& BreakSpells(){static std::map<uint32,std::vector<uint32>> m;return m;}
}
namespace ai::encounterposition::mechanics {
@STATE@
std::map<uint32,MechanicState>& States(){static std::map<uint32,MechanicState> m;return m;}
std::mutex& Mutex(){static std::mutex m;return m;}
enum class BandAction {Stay,MoveIn,MoveOut};
@CENTER@
@BAND@
bool MurmurMayShareAuraHazard(Player*);
@DEFER@
@AURA@
@RADIAL@
constexpr uint32 MurmurSoundWaveCasts[]={33923,38796};constexpr uint32 MurmurLogThrottleMs=2000;
float MurmurBoomRadius(){return 34;}bool MaidenBlocksBaseMovement(Player*){return false;}
bool ThrottleLog(MechanicState&,uint32,uint32){return false;}
@CASTING@
@BOSS@
@TICK@
@MAY_SHARE@
@REQUIRED@
@ACTIVE@
@SLOT@
}
namespace partypos {
@SLOT_FOR@
}
using namespace ai::encounterposition::mechanics;
struct Fixture {Map map;Creature boss;Player bot,peer;Group group;PlayerbotAI ai{&bot};ai::spread::PositionRule rule;
 Fixture(){boss.entry=18708;boss.guid=5550138;map.boss=&boss;bot.guid=46;peer.guid=21;bot.x=24;peer.x=24;peer.y=0;
  bot.map=peer.map=&map;bot.group=peer.group=&group;bot.ai=&ai;bot.victim=peer.victim=&boss;group.members(&bot,&peer);
  States().clear();ai::spread::navBlocked=ai::spread::wallEast=false;ai::spread::eastPenalty=0;
  hazard::current={{hazard::HazardKind::PlayerAura,33711},{hazard::HazardKind::GroundAoe,99}};
  partypos::MechanicHazardProvider()=&MurmurMayShareAuraHazard;partypos::MechanicActiveProvider()=&MurmurActive;
  partypos::MechanicSlotProvider()=&MurmurSlot;ai::botmove::RequiredRouteHazard()=&RequiredMechanicRouteHazard;}
 MechanicState plan(bool boom=true){boss.boom=boom;TickMurmurBand(&ai,rule);return States()[bot.guid];}
};
unsigned total=0,failed=0;
void check(bool ok,char const* what){++total;if(!ok){++failed;std::cout<<"FAIL "<<what<<'\n';}}
float radius(ai::spread::Point const& p){return std::hypot(p.x,p.y);}
int main(){
 {Fixture f;f.bot.marked=true;f.plan(false);partypos::Slot s;char const* why=nullptr;
  check(!partypos::SlotFor(&f.bot,s,&why)&&std::string(why)=="hazard","ordinary slot yields to named aura");
  auto p=f.plan();check(p.boom&&radius(p.slot)>36.9f,"marked player has an evacuation goal");
  check(partypos::SlotFor(&f.bot,s,&why)&&std::string(why)=="mechanic","marked player enters emergency slot");
  check(!p.deferTouch,"available joint direction preserves separation");
  check(std::hypot(p.slot.x-f.peer.x,p.slot.y-f.peer.y)>22.25f,"joint direction avoids peer");}
 {Fixture f;f.peer.marked=true;auto p=f.plan();
  check(!p.deferTouch&&std::hypot(p.slot.x-f.peer.x,p.slot.y-f.peer.y)>22.25f,"unmarked peer also avoids aura holder");}
 {Fixture f;f.bot.marked=true;f.boss.cast.remaining=1000;auto p=f.plan();
  check(p.deferTouch&&radius(p.slot)>36.9f,"late boom defers separation instead of staying inside");
  check(std::fabs(p.slot.y)<.01f,"fallback takes shortest native exit");
  auto routes=ai::botmove::RouteHazards(&f.bot);
  check(routes.size()==1&&routes.front().kind==hazard::HazardKind::GroundAoe,"fallback relaxes only Touch");
  f.bot.motion.requested=MovementOwner::AuraSeparation;
  check(ai::botmove::RouteHazards(&f.bot).size()==2,"separation executor cannot borrow evacuation exception");
  f.bot.motion.requested=MovementOwner::BossMechanic;f.boss.boom=false;
  check(ai::botmove::RouteHazards(&f.bot).size()==2,"finished cast immediately revokes relaxed route");
  check(!MurmurMayShareAuraHazard(&f.bot),"stale boom state grants no admission");}
 {Fixture f;ai::spread::wallEast=true;auto p=f.plan();
  check(radius(p.slot)>36.9f&&p.slot.x<=0,"full circle finds other side when forward rays are blocked");}
 {Fixture f;ai::spread::eastPenalty=100;auto p=f.plan();
  check(radius(p.slot)>36.9f&&p.slot.x<36,"native path length chooses shorter direction");}
 {Fixture f;ai::spread::navBlocked=true;auto p=f.plan();
  check(radius(p.slot)<25&&!p.deferTouch,"no navmesh route is not turned into a forced spline");}
 {Fixture f;f.bot.marked=true;f.peer.x=24;auto p=f.plan();
  Movement::PointsArray path={{24,0,0},{p.slot.x,p.slot.y,p.slot.z}};
  check(MurmurAuraPathSafe(&f.bot,path),"selected joint route admitted");
  f.peer.x=p.slot.x;f.peer.y=p.slot.y;
  check(!MurmurAuraPathSafe(&f.bot,path),"changed peer position invalidates continuing route");}
 {Fixture f;f.plan();f.bot.instance=17;check(!MurmurActive(&f.bot),"old instance slot cannot survive teleport");}
 {Fixture f;f.boss.boom=true;check(MurmurMayShareAuraHazard(&f.bot),"live emergency detected before planner state exists");
  f.boss.combat=false;check(!MurmurMayShareAuraHazard(&f.bot),"noncombat boss grants no exception");}
 std::cout<<"RESULT total="<<total<<" passed="<<total-failed<<" failed="<<failed<<'\n';return failed?1:0;
}
'''

# Place this namespace before the production RouteHazards definition.
fixture = fixture.replace('namespace ai {namespace spread {',
                          'namespace nightbane {bool SoaksCharredEarth(Player*);}\nnamespace ai {namespace spread {', 1)
state = position[position.index('            struct MechanicState'):]
state = state[:state.index('            };') + len('            };')]
replacements = {
    '@STATE@': state,
    '@CENTER@': extract(position, 'inline float CenterDistance3d('),
    '@BAND@': extract(position, 'inline BandAction DistanceBandAction('),
    '@DEFER@': extract(position, 'inline bool MurmurDefersTouch('),
    '@AURA@': extract(position, 'inline bool MurmurAuraPathSafe('),
    '@RADIAL@': extract(position, 'inline bool RadialPoint('),
    '@CASTING@': extract(position, 'inline bool MurmurCastingBoom('),
    '@BOSS@': extract(position, 'inline Creature* MurmurBoss('),
    '@TICK@': extract(position, 'inline bool TickMurmurBand('),
    '@MAY_SHARE@': extract(position, 'inline bool MurmurMayShareAuraHazard(Player* bot)\n'),
    '@REQUIRED@': extract(position, 'inline bool RequiredMechanicRouteHazard('),
    '@ACTIVE@': extract(position, 'inline bool MurmurActive('),
    '@SLOT@': extract(position, 'inline bool MurmurSlot('),
    '@SLOT_FOR@': extract(coordinator, 'inline bool SlotFor(Player* bot, Slot& out, char const** reason)\n'),
    '@ROUTE_HAZARDS@': extract(hazards, 'std::vector<hazard::Hazard> RouteHazards('),
}
for marker, source in replacements.items():
    fixture = fixture.replace(marker, source)


def run(label, source, expect_failure=False):
    cpp, binary = out / (label + '.cpp'), out / label
    cpp.write_text(source, encoding='utf-8')
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                    '-Wno-misleading-indentation', '-I' + str(root.parents[1] / 'game'),
                    str(cpp), '-o', str(binary)], check=True, timeout=60)
    result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=15)
    (out / (label + '.log')).write_text(result.stdout + result.stderr, encoding='utf-8')
    print(label + ': ' + result.stdout.strip())
    assert (result.returncode != 0) == expect_failure
    return {'label': label, 'exit': result.returncode, 'negative': expect_failure}


reports = [run('production', fixture)]
if args.negative_controls:
    reports.append(run('old_personal_aura_gate', fixture.replace(
        'if (partyHazard && (!mayShareHazard || !mayShareHazard(bot)))',
        'if (partyHazard && (aurahazard::Active(bot) || !mayShareHazard || !mayShareHazard(bot)))'), True))
    reports.append(run('no_priority_fallback', fixture.replace(
        'if (boom && !slotReachable)', 'if (false && boom && !slotReachable)'), True))
    reports.append(run('no_route_constraint_handoff', fixture.replace(
        'if(auto required=RequiredRouteHazard())', 'if(auto required=RequiredRouteHazard(); false && required)'), True))
(out / 'summary.json').write_text(json.dumps(reports, indent=2), encoding='utf-8')
