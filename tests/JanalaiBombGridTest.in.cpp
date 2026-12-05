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
using uint32=std::uint32_t;using uint8=std::uint8_t;using ObjectGuid=unsigned;
unsigned clockNow=100,tickNow=1;
struct WorldTimer{static unsigned getMSTime(){return clockNow;}static unsigned tickTime(){return tickNow;}static unsigned getMSTimeDiff(unsigned a,unsigned b){return b-a;}};
constexpr unsigned NPC_JANALAI=23578,MAX_EFFECT_INDEX=3;
struct SpellEntry {unsigned EffectRadiusIndex[3]{};};
struct SpellRadiusEntry {float radius=5;};
struct SpellStore{SpellEntry info;template<class T>T const* LookupEntry(unsigned id){info.EffectRadiusIndex[0]=id;return &info;}}sSpellTemplate;
struct RadiusStore{SpellRadiusEntry entry;SpellRadiusEntry const* LookupEntry(unsigned id){return id?&entry:nullptr;}}sSpellRadiusStore;
float GetSpellRadius(SpellRadiusEntry const* entry){return entry->radius;}
namespace G3D{struct Vector3{float x,y,z;Vector3(float x,float y,float z):x(x),y(y),z(z){}};}
namespace Movement{using PointsArray=std::vector<G3D::Vector3>;}
enum class MovementOwner{Native,BossMechanic};
struct Spline{unsigned id=1;bool done=true;unsigned GetId(){return id;}bool Finalized(){return done;}};
struct MotionMaster{Spline* spline;MovementOwner requested=MovementOwner::Native,active=MovementOwner::Native;unsigned holds=0;
 struct MovementScope{MotionMaster& mm;MovementOwner old;MovementScope(MotionMaster& mm,MovementOwner next):mm(mm),old(mm.requested){mm.requested=next;}~MovementScope(){mm.requested=old;}};
 bool CanChangeMovement(){return true;}void HoldBotPosition(MovementOwner){++holds;spline->done=true;}
 void StopOwnedBotMovement(MovementOwner who){if(who==active){active=MovementOwner::Native;spline->done=true;}}
 bool OwnsBotMovement(MovementOwner who){return who==active;}};
struct Map{unsigned paths=0,terrain=0;bool blocked=false,failed=false;};
struct Group;
struct Player{Map* map;Group* group=nullptr;unsigned guid=1,instance=123;float x=-32,y=100,z=0;Spline spline;Spline* movespline=&spline;MotionMaster mm{&spline};
 Group* GetGroup(){return group;}bool IsInMap(Player*){return true;}float GetObjectBoundingRadius(){return .5f;}
 Map* GetMap(){return map;}MotionMaster* GetMotionMaster(){return &mm;}unsigned GetInstanceId(){return instance;}unsigned GetObjectGuid(){return guid;}
 float GetPositionX(){return x;}float GetPositionY(){return y;}float GetPositionZ(){return z;}void InterruptNonMeleeSpells(bool){}};
struct GroupReference{Player* player;GroupReference* nextRef=nullptr;Player* getSource(){return player;}GroupReference* next(){return nextRef;}};
struct Group{GroupReference ref;GroupReference* GetFirstMember(){return &ref;}};
struct NativeAI{bool active=true;bool GetSpellCastForecast(unsigned,unsigned& remaining){remaining=3500;return active;}};
using ScriptedAI=NativeAI;
struct Creature{unsigned entry=23920,guid=10;float x=0,y=0;bool alive=true,throwing=true;NativeAI native;
 bool IsAlive(){return alive;}bool IsInWorld(){return true;}unsigned GetObjectGuid(){return guid;}
 float GetPositionX(){return x;}float GetPositionY(){return y;}bool HasAura(unsigned){return throwing;}NativeAI* AI(){return &native;}};
using CreatureList=std::list<Creature*>;std::vector<Creature*> objects;
void GetCreatureListWithEntryInGrid(CreatureList& found,Creature*,unsigned entry,float){for(auto* c:objects)if(c->entry==entry)found.push_back(c);}
struct Instance{Creature boss;Creature* GetSingleCreatureFromStorage(unsigned,bool){return &boss;}}instance;
struct PlayerbotAI{Player* bot;Player* GetBot(){return bot;}bool CanMove(){return true;}};
struct Logger{template<class... T>void outError(char const*,T...){}}sLog;
struct PathFinder{Player* bot;Movement::PointsArray path;PathFinder(Player* bot,bool):bot(bot){}
 bool calculate(G3D::Vector3 start,G3D::Vector3 end,bool){++bot->map->paths;path={start,end};return !bot->map->failed;}
 bool calculate(float x,float y,float z,bool){return calculate({bot->x,bot->y,bot->z},{x,y,z},false);}
 bool IsPathExecutable(){return !bot->map->failed;}bool IsPathComplete(){return !bot->map->failed;}Movement::PointsArray const& getPath(){return path;}};
namespace ai::partypos{bool TerrainOK(Map* map,float,float,float,float&){++map->terrain;return !map->blocked;}}
namespace ai::botmove{struct PathOptions{};unsigned launches=0;bool ExecutePath(Player* bot,Movement::PointsArray const&,PathOptions){++launches;++bot->spline.id;bot->spline.done=false;bot->mm.active=MovementOwner::BossMechanic;return true;}}
namespace ai::janalai{
 Instance* ActiveInstance(Player* bot){return bot?&instance:nullptr;}bool Center(Player*,float& x,float& y,float& z){x=-32;y=100;z=0;return true;}
 struct ArenaBounds{float left=-56,right=-9,bottom=70,top=130;};
 ArenaBounds FirewallBounds(Player*,std::vector<Creature*> const&,float){return {};}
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
 objects.clear();Map blocked;blocked.blocked=true;Player stuck{&blocked};stuck.group=&group;State unreachable;Begin(&stuck,unreachable);
 ++tickNow;clockNow+=100;Update(&stuck,&instance.boss,unreachable,true);CHECK(!unreachable.points[0].safe);
 Begin(&bot,state);CHECK(state.seen.empty());CHECK(state.members.empty());CHECK(state.points[20].safe);
 PlayerbotAI ai{&bot};objects={&bomb};instance.boss.throwing=true;
 ++tickNow;clockNow+=100;CHECK(Tick(&ai));CHECK(bot.mm.holds>0);CHECK(ai::botmove::launches==0);
 for(unsigned i=0;i<90;++i){++tickNow;clockNow+=100;CHECK(Tick(&ai));}
 instance.boss.throwing=false;++tickNow;clockNow+=100;CHECK(Tick(&ai));CHECK(ai::botmove::launches==1);
 CHECK(Tick(&ai));CHECK(ai::botmove::launches==1);
 Player other{&map};other.guid=2;other.group=&group;PlayerbotAI second{&other};CHECK(Tick(&second));CHECK(ai::botmove::launches==2);
 instance.boss.native.active=false;++tickNow;clockNow+=100;CHECK(!Tick(&ai));CHECK(!Tick(&second));CHECK(bot.spline.done&&other.spline.done);
 Map warmMap;Player warm{&warmMap};warm.group=&group;warm.instance=124;PlayerbotAI warmAI{&warm};objects.clear();
 for(unsigned i=0;i<90;++i){++tickNow;clockNow+=100;CHECK(!Tick(&warmAI));}
 unsigned const prepared=warmMap.paths;CHECK(prepared==336);
 instance.boss.native.active=true;instance.boss.throwing=true;++tickNow;clockNow+=100;CHECK(Tick(&warmAI));
 CHECK(warmMap.paths==prepared);
 std::cout<<checks<<" bomb grid checks passed\n";
}
