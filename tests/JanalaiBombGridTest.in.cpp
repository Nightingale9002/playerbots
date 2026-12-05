#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <list>
#include <map>
#include <mutex>
#include <set>
#include <vector>
using uint32=std::uint32_t;using uint8=std::uint8_t;using int32=std::int32_t;using ObjectGuid=unsigned;
unsigned clockNow=100,tickNow=1;
struct WorldTimer{static unsigned getMSTime(){return clockNow;}static unsigned tickTime(){return tickNow;}static unsigned getMSTimeDiff(unsigned a,unsigned b){return b-a;}};
constexpr unsigned NPC_JANALAI=23578,MAX_EFFECT_INDEX=3,MOVE_RUN=1;
struct SpellEntry {unsigned EffectRadiusIndex[3]{};};
struct SpellRadiusEntry {float radius=5;};
struct SpellStore{SpellEntry info;template<class T>T const* LookupEntry(unsigned id){info.EffectRadiusIndex[0]=id;return &info;}}sSpellTemplate;
struct RadiusStore{SpellRadiusEntry entry;SpellRadiusEntry const* LookupEntry(unsigned id){return id?&entry:nullptr;}}sSpellRadiusStore;
float GetSpellRadius(SpellRadiusEntry const* entry){return entry->radius;}
namespace G3D{struct Vector3{float x,y,z;Vector3(float x,float y,float z):x(x),y(y),z(z){}};}
namespace Movement{using PointsArray=std::vector<G3D::Vector3>;}
enum class MovementOwner{Native,BossMechanic};
struct Spline{unsigned id=1;bool done=true;Movement::PointsArray path;G3D::Vector3 position{0,0,0};
 unsigned GetId(){return id;}bool Finalized(){return done;}Spline const& _Spline(){return *this;}
 G3D::Vector3 ComputePosition(){return position;}int GetRawPathIndex(){return 0;}
 int last()const{return int(path.size())-1;}G3D::Vector3 getPoint(int i)const{return path[i];}};
struct MotionMaster{Spline* spline;MovementOwner requested=MovementOwner::Native,active=MovementOwner::Native,reserved=MovementOwner::Native;unsigned holds=0,stops=0;
 struct MovementScope{MotionMaster& mm;MovementOwner old;MovementScope(MotionMaster& mm,MovementOwner next):mm(mm),old(mm.requested){mm.requested=next;}~MovementScope(){mm.requested=old;}};
 bool CanChangeMovement(){return true;}bool HoldBotPosition(MovementOwner who){++holds;if(who==active){active=MovementOwner::Native;spline->done=true;}reserved=who;return true;}
 void StopOwnedBotMovement(MovementOwner who){++stops;if(who==active){active=MovementOwner::Native;spline->done=true;}if(who==reserved)reserved=MovementOwner::Native;}
 bool OwnsBotMovement(MovementOwner who){return who==active;}};
struct Map{unsigned paths=0,terrain=0,queryCost=0;bool blocked=false,failed=false;float detour=0;};
struct Group;
struct Player{Map* map;Group* group=nullptr;unsigned guid=1,instance=123;float x=-32,y=100,z=0,speed=7;Spline spline;Spline* movespline=&spline;MotionMaster mm{&spline};
 Group* GetGroup(){return group;}bool IsInMap(Player*){return true;}float GetObjectBoundingRadius(){return .5f;}
 Map* GetMap(){return map;}MotionMaster* GetMotionMaster(){return &mm;}unsigned GetInstanceId(){return instance;}unsigned GetObjectGuid(){return guid;}
 unsigned GetGUIDLow(){return guid;}float GetSpeed(unsigned){return speed;}
 float GetPositionX(){return x;}float GetPositionY(){return y;}float GetPositionZ(){return z;}void InterruptNonMeleeSpells(bool){}};
struct GroupReference{Player* player;GroupReference* nextRef=nullptr;Player* getSource(){return player;}GroupReference* next(){return nextRef;}};
struct Group{GroupReference ref;GroupReference* GetFirstMember(){return &ref;}};
struct NativeAI{bool active=true,charge=false;unsigned remaining=3500,started=0;
 bool GetSpellCastForecast(unsigned,unsigned& value){unsigned spent=charge?clockNow-started:0;value=remaining>spent?remaining-spent:0;return active;}};
using ScriptedAI=NativeAI;
struct Creature{unsigned entry=23920,guid=10,positionReads=0;float x=0,y=0;bool alive=true,throwing=true;NativeAI native;
 bool IsAlive(){return alive;}bool IsInWorld(){return true;}unsigned GetObjectGuid(){return guid;}
 float GetPositionX(){++positionReads;return x;}float GetPositionY(){++positionReads;return y;}bool HasAura(unsigned){return throwing;}NativeAI* AI(){return &native;}};
using CreatureList=std::list<Creature*>;std::vector<Creature*> objects;
void GetCreatureListWithEntryInGrid(CreatureList& found,Creature*,unsigned entry,float){for(auto* c:objects)if(c->entry==entry)found.push_back(c);}
struct Instance{Creature boss;Creature* GetSingleCreatureFromStorage(unsigned,bool){return &boss;}}instance;
struct PlayerbotAI{Player* bot;Player* GetBot(){return bot;}bool CanMove(){return true;}};
struct Logger{template<class... T>void outError(char const*,T...){}}sLog;
struct PathFinder{Player* bot;Movement::PointsArray path;PathFinder(Player* bot,bool):bot(bot){}
 bool calculate(G3D::Vector3 start,G3D::Vector3 end,bool){++bot->map->paths;clockNow+=bot->map->queryCost;path={start};
  if(bot->map->detour>0)path.push_back({start.x,start.y+bot->map->detour,start.z});path.push_back(end);return !bot->map->failed;}
 bool calculate(float x,float y,float z,bool){return calculate({bot->x,bot->y,bot->z},{x,y,z},false);}
 bool IsPathExecutable(){return !bot->map->failed;}bool IsPathComplete(){return !bot->map->failed;}Movement::PointsArray const& getPath(){return path;}};
namespace ai::partypos{bool TerrainOK(Map* map,float,float,float,float&){++map->terrain;return !map->blocked;}}
namespace ai::botmove{struct PathOptions{};unsigned launches=0;bool ExecutePath(Player* bot,Movement::PointsArray const& path,PathOptions){++launches;++bot->spline.id;
 bot->spline.path=path;bot->spline.position={bot->x,bot->y,bot->z};bot->spline.done=false;bot->mm.active=MovementOwner::BossMechanic;return true;}}
namespace ai::janalai{
 Instance* ActiveInstance(Player* bot){return bot?&instance:nullptr;}bool Center(Player*,float& x,float& y,float& z){x=-32;y=100;z=0;return true;}
 struct ArenaBounds{float left=-56,right=-9,bottom=70,top=130;};
 unsigned boundsQueries=0;
 ArenaBounds FirewallBounds(Player*,std::vector<Creature*> const&,float){++boundsQueries;return {};}
 bool Inside(ArenaBounds const& b,float x,float y){return x>=b.left&&x<=b.right&&y>=b.bottom&&y<=b.top;}}
@PRODUCTION@
unsigned checks=0;
#define CHECK(c) do{++checks;if(!(c)){std::cerr<<"FAIL "<<__LINE__<<": " #c "\n";return 1;}}while(0)
int main(){
 using namespace ai::janalai::bombgrid;
 Map map;Player bot{&map};Group group{{&bot}};bot.group=&group;State state;Begin(&bot,state);
 CHECK(!state.points.empty());for(auto const& p:state.points)CHECK(p.safe&&!p.checked);
 Update(&bot,&instance.boss,state,true);CHECK(map.paths<=4);CHECK(state.cursor<=4);unsigned paths=map.paths;
 Update(&bot,&instance.boss,state,true);CHECK(map.paths==paths);
 Creature bomb;bomb.x=state.points[20].x;bomb.y=state.points[20].y;objects={&bomb};++tickNow;clockNow+=100;
 Update(&bot,&instance.boss,state,true);CHECK(!state.points[20].safe);CHECK(map.paths-paths<=4);
 auto const seen=state.seen.size();++tickNow;clockNow+=100;Update(&bot,&instance.boss,state,true);CHECK(state.seen.size()==seen);
 while(state.cursor<state.points.size()){++tickNow;clockNow+=100;Update(&bot,&instance.boss,state,true);}
 std::set<size_t> rejected;auto first=Nearest(state.points,-32,100,rejected);CHECK(first<state.points.size());
 CHECK(first==Nearest(state.points,-32,100,rejected));rejected.insert(first);CHECK(Nearest(state.points,-32,100,rejected)!=first);
 CHECK(state.points[first].safe);CHECK(Nearest(state.points,-32,100,{})==first);
 // Stable waves do no old-source geometry or repeated firewall-grid work.
 unsigned const reads=bomb.positionReads,boundsQueries=ai::janalai::boundsQueries,preparedPaths=map.paths;
 auto const oldPoints=state.points;
 for(unsigned i=0;i<50;++i){++tickNow;clockNow+=100;Update(&bot,&instance.boss,state,true);}
 CHECK(bomb.positionReads==reads);CHECK(ai::janalai::boundsQueries==boundsQueries);CHECK(map.paths==preparedPaths);
 Creature fresh;fresh.guid=11;fresh.x=state.points[first].x;fresh.y=state.points[first].y;objects.push_back(&fresh);
 ++tickNow;Update(&bot,&instance.boss,state,true);CHECK(fresh.positionReads==2);CHECK(bomb.positionReads==reads);
 CHECK(!state.points[first].safe);
 for(size_t i=0;i<oldPoints.size();++i)CHECK(oldPoints[i].safe||!state.points[i].safe);
 Creature wall;wall.entry=21252;wall.guid=12;objects.push_back(&wall);
 ++tickNow;Update(&bot,&instance.boss,state,true);CHECK(ai::janalai::boundsQueries==boundsQueries+1);
 unsigned const wallReads=wall.positionReads;
 auto fixedMask=state.points;Begin(&bot,state);CHECK(state.firewallReady);
 ++tickNow;Update(&bot,&instance.boss,state,true);CHECK(ai::janalai::boundsQueries==boundsQueries+1);CHECK(wall.positionReads==wallReads);
 for(size_t i=0;i<fixedMask.size();++i)CHECK(fixedMask[i].arenaSafe||!state.points[i].safe);
 ++tickNow;Update(&bot,&instance.boss,state,true);CHECK(ai::janalai::boundsQueries==boundsQueries+1);
 objects.clear();Map blocked;blocked.blocked=true;Player stuck{&blocked};stuck.group=&group;State unreachable;Begin(&stuck,unreachable);
 ++tickNow;clockNow+=100;Update(&stuck,&instance.boss,unreachable,true);CHECK(!unreachable.points[0].safe);
 Begin(&stuck,unreachable);CHECK(!unreachable.points[0].safe);CHECK(unreachable.points[0].checked);
 Begin(&bot,state);CHECK(state.seen.empty());CHECK(state.members.empty());CHECK(state.points[20].safe);
 bot.x=-31;bot.y=101;PlayerbotAI ai{&bot};objects={&bomb};instance.boss.throwing=true;
 ++tickNow;clockNow+=100;CHECK(Tick(&ai));CHECK(bot.mm.holds>0);CHECK(ai::botmove::launches==0);
 for(unsigned i=0;i<90;++i){++tickNow;clockNow+=100;CHECK(Tick(&ai));}
 instance.boss.throwing=false;++tickNow;clockNow+=100;CHECK(Tick(&ai));CHECK(ai::botmove::launches==1);
 CHECK(Tick(&ai));CHECK(ai::botmove::launches==1);
 Player other{&map};other.guid=2;other.group=&group;other.x=bot.x;other.y=bot.y;PlayerbotAI second{&other};CHECK(Tick(&second));CHECK(ai::botmove::launches==2);
 instance.boss.native.active=false;++tickNow;clockNow+=100;CHECK(!Tick(&ai));CHECK(!Tick(&second));CHECK(bot.spline.done&&other.spline.done);
 Map warmMap;Player warm{&warmMap};warm.group=&group;warm.instance=124;PlayerbotAI warmAI{&warm};objects.clear();
 for(unsigned i=0;i<90;++i){++tickNow;clockNow+=100;CHECK(!Tick(&warmAI));}
 unsigned const prepared=warmMap.paths;CHECK(prepared==336);
 instance.boss.native.active=true;instance.boss.throwing=true;++tickNow;clockNow+=100;CHECK(Tick(&warmAI));
 CHECK(warmMap.paths==prepared);
 CHECK(CanArrive(14,7,2001));CHECK(!CanArrive(14,7,2000));
 CHECK(!CanArrive(14,3.5f,3500));CHECK(CanArrive(14,10,2000));
 CHECK(!CanArrive(1,0,3500));CHECK(!CanArrive(1,7,0));
 CHECK(PathLength({{0,0,0},{0,0,3},{0,4,3}})==7);
 CHECK(!CanArrive(PathLength({{0,0,0},{0,0,3},{0,4,3}}),3.5f,2000));
 // Full navigation cost must be charged before launch admission.
 Map expensive;Player late{&expensive};late.group=&group;late.instance=125;late.x=-31;late.y=101;PlayerbotAI lateAI{&late};
 instance.boss.native.active=false;
 for(unsigned i=0;i<90;++i){++tickNow;clockNow+=100;Tick(&lateAI);}
 instance.boss.native.active=true;instance.boss.throwing=true;++tickNow;clockNow+=100;Tick(&lateAI);
 instance.boss.throwing=false;instance.boss.native.charge=true;instance.boss.native.started=clockNow;
 instance.boss.native.remaining=1000;expensive.queryCost=1000;unsigned const prior=ai::botmove::launches;
 ++tickNow;CHECK(Tick(&lateAI));CHECK(ai::botmove::launches==prior);instance.boss.native.charge=false;
 // A short endpoint distance cannot admit a long detouring native path.
 Map detour;Player around{&detour};around.group=&group;around.instance=126;around.x=-31;around.y=101;PlayerbotAI aroundAI{&around};
 instance.boss.native.active=false;
 for(unsigned i=0;i<90;++i){++tickNow;clockNow+=100;Tick(&aroundAI);}
 instance.boss.native.active=true;instance.boss.throwing=true;++tickNow;Tick(&aroundAI);
 detour.detour=20;instance.boss.throwing=false;instance.boss.native.remaining=3500;
 unsigned const beforeDetour=ai::botmove::launches;++tickNow;CHECK(Tick(&aroundAI));CHECK(ai::botmove::launches==beforeDetour);
 // Recheck an in-flight route after slowing; clear only time rejections on speed recovery.
 instance.boss.native.remaining=3500;bot.speed=7;++tickNow;CHECK(Tick(&ai));CHECK(!bot.spline.done);
 bot.speed=.1f;instance.boss.native.remaining=100;++tickNow;CHECK(Tick(&ai));CHECK(bot.spline.done);
 bot.speed=7;instance.boss.native.remaining=3500;++tickNow;CHECK(Tick(&ai));CHECK(!bot.spline.done);
 // Actual spell radius + body + exactly one yard; equality is dangerous.
 State margin;Begin(&bot,margin);CHECK(margin.margin==1.5f);
 std::vector<Point> boundary{{6.5f,0,0,true,true},{6.51f,0,0,true,true}};
 Exclude(boundary,{0,0,Radius(42630)+margin.margin});CHECK(!boundary[0].safe);CHECK(boundary[1].safe);
 // Inactive bomb logic must leave ordinary BossMechanic positioning alone.
 Map ownershipMap;Player normal{&ownershipMap};normal.group=&group;normal.instance=130;PlayerbotAI normalAI{&normal};
 instance.boss.native.active=false;objects.clear();
 ai::botmove::ExecutePath(&normal,{{-32,100,0},{-20,100,0}},{});
 ++tickNow;CHECK(!Tick(&normalAI));CHECK(!normal.spline.done);CHECK(normal.mm.stops==0);
 // A throw-only hold is still grid control and must be released exactly once.
 instance.boss.native.active=true;instance.boss.throwing=true;++tickNow;CHECK(Tick(&normalAI));
 CHECK(normal.spline.done);CHECK(normal.mm.reserved==MovementOwner::BossMechanic);
 instance.boss.native.active=false;++tickNow;CHECK(!Tick(&normalAI));CHECK(normal.mm.stops==1);
 CHECK(normal.mm.reserved==MovementOwner::Native);
 ai::botmove::ExecutePath(&normal,{{-32,100,0},{-20,100,0}},{});
 ++tickNow;CHECK(!Tick(&normalAI));CHECK(!normal.spline.done);CHECK(normal.mm.stops==1);
 // Another mechanic may replace the grid spline before phase cleanup.
 instance.boss.native.active=true;++tickNow;CHECK(Tick(&normalAI));CHECK(normal.spline.done);
 ai::botmove::ExecutePath(&normal,{{-32,100,0},{-10,100,0}},{});
 instance.boss.native.active=false;++tickNow;CHECK(!Tick(&normalAI));CHECK(!normal.spline.done);CHECK(normal.mm.stops==1);
 std::cout<<checks<<" bomb grid checks passed\n";
}
