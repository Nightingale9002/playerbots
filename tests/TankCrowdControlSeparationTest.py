#!/usr/bin/env python3
"""Exercise the production global CC pull planner with explicit world/path doubles.

Checks pack clearance, continued ownership after arrival, moving control,
aggro ownership and world/dungeon/raid applicability. This is not a live fight
or a native navmesh test.
"""
import argparse
from pathlib import Path
import subprocess
import tempfile
import sys

sys.dont_write_bytecode = True
from FsmDispatchTest import extract_function


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--baseline', help='PlayerBots Git revision for a negative control')
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    if args.baseline:
        source = subprocess.check_output(['git', '-C', str(root), 'show',
            args.baseline + ':playerbot/EncounterPositioning.h'], text=True)
    else:
        source = (root / 'playerbot/EncounterPositioning.h').read_text(encoding='utf-8-sig')
    planner = extract_function(source, '        inline bool TankCrowdControlPoint(')
    route = extract_function((root / 'playerbot/EncounterSpread.h').read_text(encoding='utf-8-sig'),
        '    inline bool Route(')
    protection_source = (root / 'playerbot/strategy/values/PossibleAttackTargetsValue.cpp').read_text(encoding='utf-8-sig')
    protection = extract_function(protection_source,
        'bool PossibleAttackTargetsValue::ShouldKeepCrowdControlDistance(')
    fixture = r'''
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <iostream>
#include <list>
#include <map>
#include <vector>
using uint32=std::uint32_t; using ObjectGuid=std::uint64_t;
enum { SPELL_AURA_MOD_ROOT=1 };
struct Creature; struct Player;
int controlQueries=0,factionQueries=0,storeQueries=0,spatialQueries=0,spatialReturned=0;
float lastSpatialRadius=0;
struct {float sightDistance=80;}sPlayerbotAIConfig;
struct GroupReference {Player* member=nullptr;Player* getSource(){return member;}GroupReference* next(){return nullptr;}} reference;
struct Group {GroupReference* GetFirstMember(){return &reference;}} party;
struct Aura {ObjectGuid caster=0;bool IsDeleted()const{return false;}int GetSpellProto()const{return 1;}
 ObjectGuid GetCasterGuid()const{return caster;}};
struct Store {
 std::map<int,Creature*> objects;
 template<class T> auto begin(){return objects.begin();}
 template<class T> auto end(){return objects.end();}
};
struct Map {uint32 id=1; Store store; Store& GetObjectsStore(){++storeQueries;return store;}} map;
struct Unit {
 ObjectGuid guid=0; float x=0,y=0,z=0,reach=1.5f; bool alive=true,world=true,rooted=false,stunned=false;
 float GetPositionX()const{return x;} float GetPositionY()const{return y;} float GetPositionZ()const{return z;}
 float GetCombatReach()const{return reach;} float GetCombinedCombatReach(Unit* u){return reach+u->reach;}
 float GetAngle(Unit* u){return std::atan2(u->y-y,u->x-x);}
 bool IsAlive(){return alive;} bool IsInWorld(){return world;}
 bool IsCrowdControlled(){return stunned;} bool HasAuraType(int aura){return aura==SPELL_AURA_MOD_ROOT&&rooted;}
 bool IsInMap(Unit*){return true;} bool IsInCombat(){return true;}
 Map* GetMap(){return &map;} uint32 GetMapId(){return map.id;} uint32 GetInstanceId(){return 1;}
 ObjectGuid GetObjectGuid(){return guid;} uint32 GetGUIDLow(){return uint32(guid);}
 void UpdateGroundPositionZ(float,float,float& zz){zz=0;}
};
struct Creature:Unit {Unit* victim=nullptr; bool engaged=true,controlled=false,reserved=false,protect=true,friendly=false;
 bool banished=false,feared=false,executingControl=false;
 std::vector<std::pair<int,Aura*>> auras;auto const& GetSpellAuraHolderMap(){return auras;}
 Unit* GetVictim(){return victim;}};
struct Player:Unit {bool tank=true,group=true;Unit* victim=nullptr;Unit* pet=nullptr;
 Unit* GetVictim(){return victim;} Group* GetGroup(){return group?&party:nullptr;}Unit* GetPet(){return pet;}
 bool IsFriend(Creature* c){++factionQueries;return c->friendly;}};
using WorldObject=Unit;
using CreatureList=std::list<Creature*>;
// The loaded map and the spatial cell are deliberately separate. Distant map
// residents are not candidates returned by the grid to the production planner.
std::vector<Creature*> spatialCell;
namespace MaNGOS {
struct AnyUnitInObjectRangeCheck {
 WorldObject const* origin;float radius;
 AnyUnitInObjectRangeCheck(WorldObject const* p,float r):origin(p),radius(r){}
 bool operator()(Creature* c)const{
  float dx=c->x-origin->x,dy=c->y-origin->y,dz=c->z-origin->z;
  return c->alive && dx*dx+dy*dy+dz*dz<=radius*radius;
 }
};
template<class Check>struct CreatureListSearcher {
 CreatureList& units;Check& check;
 CreatureListSearcher(CreatureList& u,Check& c):units(u),check(c){}
};
}
namespace Cell {
template<class Search>void VisitAllObjects(WorldObject const*,Search& search,float radius){
 ++spatialQueries;lastSpatialRadius=radius;
 for(Creature* c:spatialCell)if(search.check(c)){search.units.push_back(c);++spatialReturned;}
}
}
struct PlayerbotAI {static bool IsTank(Player* p){return p->tank;}};
struct PossibleAttackTargetsValue {
 static bool ShouldProtectCrowdControl(Unit* c,Player*){++controlQueries;return static_cast<Creature*>(c)->protect;}
 static bool IsCcTarget(Unit*,Player*){return false;}
 static bool ShouldKeepCrowdControlDistance(Unit*,Player*);};
namespace G3D {struct Vector3 {float x,y,z;Vector3(float a=0,float b=0,float c=0):x(a),y(b),z(c){}
 Vector3 operator-(Vector3 p)const{return {x-p.x,y-p.y,z-p.z};}
 float squaredLength()const{return x*x+y*y+z*z;}float length()const{return std::sqrt(squaredLength());}};}
namespace Movement {using PointsArray=std::vector<G3D::Vector3>;}
namespace Movement {
bool wall=false,returnOnly=false,prefixOnly=false;int collisionChecks=0,routes=0,prefixes=0;
bool ChecksMovementCollision(Player const&){return true;}
bool MovementPathClear(Player const&,PointsArray const&){
 ++collisionChecks;
 return false;} // Raw WMO stair faces must never veto a generated walkable route.
}
bool blocked=false;
struct PathFinder {Player* player;Movement::PointsArray path;bool complete=false;
 explicit PathFinder(Player* p):player(p){}
 bool calculate(float x,float y,float z){++Movement::routes;if(blocked)return false;
 complete=!Movement::prefixOnly && !(Movement::wall && x < -8)
  && !(Movement::returnOnly && (x < player->x+1 || std::abs(y)>.1f));
 if(!complete){++Movement::prefixes;x=player->x-1;y=player->y;z=player->z;}
 path={{player->x,player->y,player->z},{x,y,z}};return true;}
 bool IsPathExecutable()const{return !blocked;}bool IsPathComplete()const{return complete;}
 Movement::PointsArray const& getPath()const{return path;}};
namespace castavoid {bool RemainingPathSafe(Player*,Movement::PointsArray const&,char const**){return true;}}
namespace partypos {bool SafeFromHazards(Player*,float,float){return true;}}
namespace ai::pullback {
struct Point {float x,y,z;};
bool PlayerPullbackPathAllowed(Player*,std::vector<Point> const&){return true;}
}
struct Log {template<class... T> void outError(char const*,T...){}} sLog;
namespace ai::spread {
struct Point {float x=0,y=0,z=0;};
Point At(Unit* u){return {u->x,u->y,u->z};}
float Distance(Point a,Point b){return std::sqrt((a.x-b.x)*(a.x-b.x)+(a.y-b.y)*(a.y-b.y)+(a.z-b.z)*(a.z-b.z));}
enum class RouteEnd {Exact,Advance};
@ROUTE@
}
namespace ai::partycontrol {
bool HasLongControl(Unit* c){return static_cast<Creature*>(c)->controlled;}
bool HasTankSeparationControl(Unit* u){auto* c=static_cast<Creature*>(u);return c->controlled&&!c->banished&&!c->feared;}
bool IsLongControl(int p){return p==1;}
bool HasBanish(Unit* c){return static_cast<Creature*>(c)->banished;}
struct ControlExecution {uint32 spell=0;explicit operator bool()const{return spell!=0;}};
ControlExecution ObserveLongControl(Player*,Unit* u){auto* c=static_cast<Creature*>(u);
 return {c->executingControl?(c->banished?3u:c->feared?2u:1u):0u};}
bool IsTankSeparationControl(uint32 spell){return spell==1;}}
struct ServerFacade {uint32 LookupSpellInfo(uint32 spell){return spell;}}sServerFacade;
namespace ai::delrissa {bool Reserved(Player*,Unit*){return false;}}
namespace ai::malacrass {bool Reserved(Player*,Unit* c){return static_cast<Creature*>(c)->reserved;}}
using namespace ai;
@PROTECTION@
namespace partypos {bool EngagedByParty(Player*,Creature* c){return c->engaged;}}
namespace ai::encounterposition {
struct FixedBossPoint {Unit* boss=nullptr;ai::spread::Point center,seat;float tolerance=.5f;};
@PLANNER@
}
int main(){
 using namespace ai::encounterposition;
 int checks=0,failures=0;
 auto check=[&](bool ok,char const* what){++checks;if(!ok){++failures;std::cerr<<what<<"\n";}};
 Player tank,other;tank.guid=1;tank.x=2;other.guid=2;
 reference.member=&tank;
 Creature boss,cc,second,otherPack;boss.guid=10;boss.victim=&tank;tank.victim=&boss;
 cc.guid=11;cc.x=4;cc.controlled=true;
 map.store.objects={{10,&boss},{11,&cc}};
 spatialCell={&boss,&cc};
 FixedBossPoint point;
 cc.banished=true;
 check(!TankCrowdControlPoint(&tank,point),"active banish never owns a CC separation movement");
 cc.banished=false;cc.feared=true;
 check(!TankCrowdControlPoint(&tank,point),"active fear never owns a CC separation movement");
 cc.feared=false;cc.controlled=false;cc.reserved=true;
 check(!TankCrowdControlPoint(&tank,point),"assignment without a real cast never owns CC separation");
 cc.executingControl=true;
 check(PossibleAttackTargetsValue::ShouldKeepCrowdControlDistance(&cc,&tank),"breakable control cast protects approach");
 check(!TankCrowdControlPoint(&tank,point),"a cast without an applied aura does not move the held pack");
 cc.feared=true;
 check(!PossibleAttackTargetsValue::ShouldKeepCrowdControlDistance(&cc,&tank),"fear cast or recovery does not protect distance");
 cc.feared=false;cc.banished=true;
 check(!PossibleAttackTargetsValue::ShouldKeepCrowdControlDistance(&cc,&tank),"banish cast or recovery does not protect distance");
 cc.banished=false;
 cc.executingControl=false;cc.reserved=false;
 cc.rooted=true;
 check(!TankCrowdControlPoint(&tank,point),"incidental root cannot acquire a global control pull");
 cc.rooted=false;
 cc.stunned=true;
 check(!TankCrowdControlPoint(&tank,point),"ordinary short stun cannot acquire a global control pull");
 cc.stunned=false;
 TankCrowdControlPoint(&tank,point);cc.controlled=true;
 for(uint32 id:{1u,568u,532u}){
   map.id=id;
   check(TankCrowdControlPoint(&tank,point),"CC pull applies in world, dungeon and raid maps");
   check(point.boss==&boss,"only a mob held by this tank is driven");
   check(std::hypot(point.center.x-cc.x,point.center.y-cc.y)-boss.reach-cc.reach>=10.0f+point.tolerance,
     "mob bodies, not tank position, clear ten yards plus arrival tolerance");
   check(ai::spread::Distance(point.center,point.seat)>=boss.GetCombinedCombatReach(&tank)-.001f,
     "seat accounts for native melee chase stopping distance");
   cc.controlled=false;check(!TankCrowdControlPoint(&tank,point),"control expiration releases the slot");cc.controlled=true;
 }
 // A tank already outside the control does not prove its boss is outside.
 tank.x=30;
 check(TankCrowdControlPoint(&tank,point),"tank outside CC still pulls the nearby boss out");
 auto saved=point;
 boss.x=point.center.x;boss.y=point.center.y;tank.x=point.seat.x;tank.y=point.seat.y;
 check(TankCrowdControlPoint(&tank,point),"arrival keeps ownership while CC remains active");
 check(ai::spread::Distance(point.center,saved.center)<.001f,"arrival retains the safe destination");
 cc.x=point.center.x;cc.y=point.center.y;
 check(TankCrowdControlPoint(&tank,point),"moving controlled mob invalidates the old safe seat");
 check(std::hypot(point.center.x-cc.x,point.center.y-cc.y)-boss.reach-cc.reach>=10.0f,
   "replanned goal clears moved control");
 // Reach a safe actual distance before the old destination, then let the
 // assigned control repeatedly break and walk back toward the boss.
 float dx=cc.x-point.center.x,dy=cc.y-point.center.y,len=std::hypot(dx,dy);
 boss.x=point.center.x+.1f*dx/len;boss.y=point.center.y+.1f*dy/len;
 tank.x=point.seat.x;tank.y=point.seat.y;
 check(TankCrowdControlPoint(&tank,point),"safe actual pack retains the distance task");
 check(ai::spread::Distance(point.center,ai::spread::At(&boss))<.001f,
   "actual clearance ends retreat before an older farther destination");
 cc.controlled=false;cc.reserved=true;cc.executingControl=true;cc.victim=&tank;
 for(int approach=0;approach<8;++approach){
   cc.x=boss.x+2;cc.y=boss.y;
   check(!TankCrowdControlPoint(&tank,point),"broken control walking back does not move the held pack");
   cc.controlled=true;
   check(TankCrowdControlPoint(&tank,point),"reapplied breakable control moves the held pack");
   check(std::hypot(point.center.x-cc.x,point.center.y-cc.y)-boss.reach-cc.reach>=10.0f,
     "each renewed destination restores ten yards from the approaching control target");
   boss.x=point.center.x;boss.y=point.center.y;tank.x=point.seat.x;tank.y=point.seat.y;
   check(TankCrowdControlPoint(&tank,point),"repeated actual arrival keeps continuous clearance ownership");
   cc.controlled=false;
 }
 cc.reserved=false;cc.executingControl=false;cc.victim=nullptr;
 cc.controlled=false;TankCrowdControlPoint(&tank,point);cc.controlled=true;
 boss.x=0;boss.y=0;tank.x=2;tank.y=0;cc.x=4;cc.y=0;
 second.guid=12;second.x=-8;second.victim=&tank;
 otherPack.guid=13;otherPack.x=4;otherPack.y=3;otherPack.victim=&other;
 map.store.objects[12]=&second;map.store.objects[13]=&otherPack;
 spatialCell={&boss,&cc,&second,&otherPack};
 check(TankCrowdControlPoint(&tank,point),"held pack receives a common pull destination");
 for(Creature* mob:{&boss,&second})
   check(std::hypot(point.center.x+mob->x-boss.x-cc.x,point.center.y+mob->y-boss.y-cc.y)
     -mob->reach-cc.reach>=10.0f,"every mob held by this tank clears CC");
 cc.controlled=false;TankCrowdControlPoint(&tank,point);cc.controlled=true;
 map.store.objects.erase(12);spatialCell={&boss,&cc,&otherPack};boss.victim=&other;
 check(!TankCrowdControlPoint(&tank,point),"lost aggro never retreats while the mob attacks someone else");
 boss.victim=&tank;
 for(int mode=0;mode<6;++mode){
   if(mode==0)tank.tank=false;if(mode==1)tank.group=false;if(mode==2)cc.engaged=false;
   if(mode==3)cc.protect=false;if(mode==4)cc.alive=false;if(mode==5)cc.friendly=true;
   check(!TankCrowdControlPoint(&tank,point),"irrelevant or released control never owns movement");
   tank.tank=true;tank.group=true;cc.engaged=true;cc.protect=true;cc.alive=true;cc.friendly=false;
 }
 Aura aura;aura.caster=tank.guid;cc.auras={{1,&aura}};cc.engaged=false;
 check(TankCrowdControlPoint(&tank,point),"party control before combat, including sap, also receives clearance");
 cc.controlled=false;TankCrowdControlPoint(&tank,point);cc.controlled=true;
 Unit pet;pet.guid=90;tank.pet=&pet;aura.caster=pet.guid;
 check(TankCrowdControlPoint(&tank,point),"party pet control before combat also receives clearance");
 cc.controlled=false;TankCrowdControlPoint(&tank,point);cc.controlled=true;
 aura.caster=999;
 check(!TankCrowdControlPoint(&tank,point),"another party's idle control does not own this tank's movement");
 cc.auras.clear();cc.engaged=true;tank.pet=nullptr;
 // A destination can remain clear of CC while its route is blocked by a
 // door that closed after the plan. Change direction instead of retrying it.
 cc.controlled=false;TankCrowdControlPoint(&tank,point);cc.controlled=true;
 boss.x=0;boss.y=0;tank.x=2;tank.y=0;cc.x=4;cc.y=0;
 check(TankCrowdControlPoint(&tank,point),"open room admits the initial pull");
 saved=point;
 check(saved.seat.x < -8,"initial pull heads toward the later closed door");
 Movement::wall=true;
 check(TankCrowdControlPoint(&tank,point),"a closed door replans the cached destination");
 check(point.seat.x>=-8 && ai::spread::Distance(point.center,saved.center)>1,
   "blocked retreat turns to another available direction");
 check(std::hypot(point.center.x-cc.x,point.center.y-cc.y)-boss.reach-cc.reach>=10.0f,
   "turning still moves the boss ten yards clear of control");
 Movement::returnOnly=true;
 check(TankCrowdControlPoint(&tank,point),"a route back into the room is allowed");
 check(point.center.x>boss.x && std::abs(point.center.y)<.1f,
   "pull can reverse the original retreat direction");
 check(Movement::routes>0 && Movement::prefixes>0,"candidate choice rejects generated door prefixes before moving");
 check(Movement::collisionChecks==0,"walkable generated stairs never receive a duplicate raw body veto");
 Movement::wall=false;Movement::returnOnly=false;
 cc.controlled=false;TankCrowdControlPoint(&tank,point);cc.controlled=true;
 Movement::wall=true;
 check(TankCrowdControlPoint(&tank,point),"a door already closed is considered before the first movement");
 check(point.seat.x>=-8,"initial plan avoids the blocked direction without first approaching the door");
 Movement::wall=false;
 cc.controlled=false;TankCrowdControlPoint(&tank,point);cc.controlled=true;
 check(TankCrowdControlPoint(&tank,point),"unbounded old bearing can be established in an open room");
 saved=point;
 Creature farControl;farControl.guid=14;farControl.x=44;farControl.controlled=true;
 map.store.objects[14]=&farControl;
 spatialCell.push_back(&farControl);
 check(ai::spread::Distance(saved.center,ai::spread::At(&farControl))>50,
   "old retreat would exceed the new fifty yard boundary");
 check(TankCrowdControlPoint(&tank,point),"a farther control target invalidates an otherwise clear cached retreat");
 for(Creature* control:{&cc,&farControl}){
   check(ai::spread::Distance(point.center,ai::spread::At(control))<=50,
     "boss destination stays within fifty yards of every control target");
   check(std::hypot(point.center.x-control->x,point.center.y-control->y)-boss.reach-control->reach>=10,
     "maximum range also preserves the ten yard minimum");
 }
 map.store.objects.erase(14);
 spatialCell={&boss,&cc,&otherPack};
 cc.controlled=false;TankCrowdControlPoint(&tank,point);cc.controlled=true;
 boss.x=60;tank.x=62;cc.x=0;
 spatialReturned=0;
 check(TankCrowdControlPoint(&tank,point),"a boss already beyond fifty yards receives a return destination");
 check(lastSpatialRadius==80 && spatialReturned>=2,
   "the configured eighty-yard scope includes control sixty-two yards from the tank");
 check(point.center.x<boss.x && ai::spread::Distance(point.center,ai::spread::At(&cc))<=50,
   "pull turns back toward the adds before continuing farther away");
 for(int change=0;change<4;++change){
   boss.x=point.center.x;boss.y=point.center.y;tank.x=point.seat.x;tank.y=point.seat.y;
   cc.x=boss.x+45;cc.y=boss.y;cc.z=30;
   check(ai::spread::Distance(ai::spread::At(&boss),ai::spread::At(&cc))>50,
     "vertical separation contributes to the fifty yard maximum");
   check(TankCrowdControlPoint(&tank,point),"moving control repeatedly triggers return within the maximum");
   check(ai::spread::Distance(point.center,ai::spread::At(&cc))<=50
     && std::hypot(point.center.x-cc.x,point.center.y-cc.y)-boss.reach-cc.reach>=10,
     "continuous return preserves both three dimensional maximum and body clearance minimum");
 }
 cc.z=0;boss.y=tank.y=cc.y=0;
 cc.controlled=false;TankCrowdControlPoint(&tank,point);cc.controlled=true;
 boss.x=0;tank.x=2;cc.x=4;
 Movement::prefixOnly=true;
 check(!TankCrowdControlPoint(&tank,point),"only legal prefixes never fabricate a complete CC destination");
 Movement::prefixOnly=false;
 blocked=true;
 check(!TankCrowdControlPoint(&tank,point),"no native route never fabricates a movement destination");
 blocked=false;boss.x=-40;
 check(!TankCrowdControlPoint(&tank,point),"already separated pack does not acquire a needless pull");
 // Loaded outdoor creatures are not all members of this party's encounter.
 // Exercise the production planner with a large loaded map whose far residents
 // are absent from the spatial cell. Count returned candidates, not cheap
 // faction skips after enumerating the map.
 boss.x=0;tank.x=2;cc.x=4;
 map.store.objects={{10,&boss},{11,&cc}};
 spatialCell={&boss,&cc};
 std::vector<Creature> residents(8000);
 for(std::size_t i=0;i<residents.size();++i){
   Creature& c=residents[i];c.guid=1000+i;c.x=1000+i;c.engaged=false;
   c.controlled=(i%2==0);map.store.objects[int(c.guid)]=&c;
 }
 controlQueries=factionQueries=spatialReturned=0;
 check(TankCrowdControlPoint(&tank,point),"unrelated map residents preserve the party's CC destination");
 check(controlQueries==2,"only the two party encounter mobs enter control planning on an 8002-creature map");
 check(factionQueries==2,"unrelated map residents also skip faction planning");
 check(spatialReturned==2,"the bounded grid returns two candidates, excluding all eight thousand remote residents");
 std::cout<<"large_map_returned="<<spatialReturned<<" control_queries="<<controlQueries<<" faction_queries="<<factionQueries<<" creatures="<<map.store.objects.size()<<"\n";
 check(std::hypot(point.center.x-cc.x,point.center.y-cc.y)-boss.reach-cc.reach>=10,
   "large-map filtering keeps the ten-yard body clearance");
 cc.controlled=false;controlQueries=factionQueries=spatialReturned=0;
 check(!TankCrowdControlPoint(&tank,point),"other parties' control never creates our pull task");
 check(controlQueries==2 && factionQueries==2,"no own CC still avoids planning for all 8000 unrelated residents");
 check(spatialReturned==2,"no own control still uses the bounded candidate set");
 cc.controlled=true;cc.engaged=false;aura.caster=pet.guid;cc.auras={{1,&aura}};tank.pet=&pet;
 controlQueries=0;
 check(TankCrowdControlPoint(&tank,point),"large-map filter retains our pet's pre-pull control");
 check(controlQueries==2,"pre-pull ownership includes just our controlled creature and held boss");
 cc.auras.clear();cc.engaged=true;tank.pet=nullptr;cc.x=0;boss.x=60;tank.x=62;
 spatialReturned=0;
 check(TankCrowdControlPoint(&tank,point),"party control at sixty-two yards remains inside configured sight");
 check(spatialReturned==2,"return planning receives the held boss and the in-scope distant control");
 check(ai::spread::Distance(point.center,ai::spread::At(&cc))<=50,
   "distant owned control still pulls the boss back inside fifty yards");
 boss.engaged=false;boss.x=0;tank.x=2;cc.x=4;
 check(TankCrowdControlPoint(&tank,point),"a held mob remains eligible even without party engagement metadata");
 cc.x=tank.x+sPlayerbotAIConfig.sightDistance+0.5f;spatialReturned=controlQueries=0;
 check(!TankCrowdControlPoint(&tank,point),"control outside configured sight releases this local pull");
 check(spatialReturned==1 && controlQueries==1,"out-of-range control never enters the production planner");
 cc.x=tank.x+sPlayerbotAIConfig.sightDistance;spatialReturned=0;
 TankCrowdControlPoint(&tank,point);
 check(spatialReturned==2,"the exact configured radius remains included by the spatial query");
 cc.x=4;spatialReturned=0;
 check(TankCrowdControlPoint(&tank,point),"moving control back into scope is reconsidered on the next tick");
 check(spatialReturned==2 && spatialQueries>0 && storeQueries==0,
   "every pull uses spatial candidates and never enumerates the loaded map store");
 std::cout<<checks<<" checks, "<<failures<<" failures\n";return failures?1:0;
}
'''.replace('@PLANNER@', planner).replace('@PROTECTION@', protection).replace('@ROUTE@', route)
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='tank-cc-separation-'))
    out.mkdir(parents=True, exist_ok=True)
    cpp, binary = out / 'fixture.cpp', out / 'fixture'
    cpp.write_text(fixture, encoding='utf-8')
    build = subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-Wall', '-Wextra',
        '-fsanitize=address,undefined', '-fno-pie', '-no-pie', str(cpp), '-o', str(binary)], capture_output=True, text=True)
    (out / 'compile.log').write_text(build.stdout + build.stderr, encoding='utf-8')
    if build.returncode:
        print(build.stderr)
        return build.returncode
    run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=20)
    (out / 'result.log').write_text(run.stdout + run.stderr, encoding='utf-8')
    print(run.stdout + run.stderr, end='')
    return run.returncode


if __name__ == '__main__':
    raise SystemExit(main())
