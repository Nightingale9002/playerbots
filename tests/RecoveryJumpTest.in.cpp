
#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>
#include <iostream>
#include <cassert>
using uint32=unsigned;
namespace G3D{struct Vector3{float x,y,z;Vector3(float x,float y,float z):x(x),y(y),z(z){}};}
namespace Movement{using PointsArray=std::vector<G3D::Vector3>;}
struct WorldPosition{unsigned map=565;float x=0,y=0,z=0;WorldPosition()=default;WorldPosition(unsigned m,float x,float y,float z):map(m),x(x),y(y),z(z){}
 template<class T>WorldPosition(T* p):x(p->x),y(p->y),z(p->z){}unsigned getMapId()const{return map;}float getX()const{return x;}float getY()const{return y;}float getZ()const{return z;}
 float fDist(WorldPosition const& b)const{return std::hypot(x-b.x,y-b.y);}float getAngleTo(WorldPosition const& b)const{return std::atan2(b.y-y,b.x-x);}explicit operator bool()const{return map!=0;}};
struct Unit{float x=0,y=0,z=0;float GetPositionX(){return x;}float GetPositionY(){return y;}float GetPositionZ(){return z;}char const* GetName(){return "fixture";}};
struct Spline{bool done=true;bool Finalized(){return done;}};
enum class MovementOwner{Escape};
struct Motion{struct MovementScope{MovementScope(Motion&,MovementOwner){}};bool change=true;bool CanChangeMovement(){return change;}};
struct PlayerbotAI;
constexpr unsigned MOVE_RUN=1;
struct Player:Unit{Spline spline;Spline* movespline=&spline;Motion motion;PlayerbotAI* ai=nullptr;bool alive=true,real=false,water=false,mounted=false;
 bool IsAlive(){return alive;}bool IsInWorld(){return true;}bool isRealPlayer(){return real;}bool IsInWater(){return water;}bool IsMounted(){return mounted;}unsigned GetGUIDLow(){return 1;}unsigned GetMapId(){return 565;}
 PlayerbotAI* GetPlayerbotAI(){return ai;}float GetSpeed(unsigned){return 7;}Motion* GetMotionMaster(){return &motion;}void UpdateAllowedPositionZ(float,float,float& z){z=0;}};
using MotionMaster=Motion;
struct PlayerbotAI{Player* bot;bool move=true,jumping=false;bool IsJumping(){return jumping;}Player* GetBot(){return bot;}bool CanMove(){return move;}};
struct Log{template<class...T>void outDebug(char const*,T...){}template<class...T>void outDetail(char const*,T...){}template<class...T>void outString(char const*,T...){}}sLog;
struct Config{float jumpVSpeed=7.96f,sightDistance=90;}sPlayerbotAIConfig;
bool calcGood=true,pathGood=true;unsigned calcs=0,executes=0,finders=0;
struct PathFinder{PathFinder(Player*,bool){}bool calculate(float,float,float,bool){++finders;return pathGood;}bool IsPathExecutable(){return pathGood;}bool IsPathComplete(){return pathGood;}};
namespace ai{
using ::WorldPosition;
class JumpAction{public:Player* bot;JumpAction(PlayerbotAI* ai):bot(ai->bot){}
 static WorldPosition CalculateJumpParameters(WorldPosition const&,Unit*,float angle,float,float,float&,float&,float&,bool& good,std::vector<WorldPosition>& path){++calcs;good=calcGood;WorldPosition p(565,5*std::cos(angle),5*std::sin(angle),0);path.push_back(p);return p;}
 bool DoJump(WorldPosition const&,WorldPosition const&,float,float,float,float,float,float,bool,bool,bool,bool){++executes;bot->ai->jumping=true;return true;}
 bool JumpTowards(WorldPosition const&,WorldPosition const&,Unit*,float,bool,bool,std::function<bool(WorldPosition const&,std::vector<WorldPosition> const&)> const&);
 bool JumpToPoint(WorldPosition const&,bool,std::function<bool(WorldPosition const&,std::vector<WorldPosition> const&)> const&);
};
@NATIVE_0@
@NATIVE_1@
namespace botmove { using HazardPathAdmission=std::function<bool(Movement::PointsArray const&)>;
@NATIVE_2@
@NATIVE_3@
}
}


namespace botmove=ai::botmove;
struct Goal{bool valid=true;};
struct Member{bool navigationFailed=false,jumpFailed=false,normalActive=true,normalArrived=true,proposalMade=true,proposalValid=true;unsigned jumpTryAt=0;Goal goal,normalGoal;};
struct State{unsigned paths=0;std::vector<int> hazards;};
using Creature=Unit;
unsigned pathCount=0;bool hazardAllowed=true,tankAllowed=true;
void ProbeFrame(){}
bool Safe(Player*,Movement::PointsArray const&,std::vector<int> const&){return hazardAllowed;}
bool TankMeleePath(Player*,State const&,Movement::PointsArray const&){return tankAllowed;}
@RECOVER_NAVIGATION@
int main(){Player bot;PlayerbotAI ai{&bot};bot.ai=&ai;Unit boss;boss.x=20;State state;Member member;
 assert(!RecoverNavigation(&ai,&boss,state,member,1000));assert(calcs==0&&finders==0);
 member.navigationFailed=true;pathGood=false;
 assert(RecoverNavigation(&ai,&boss,state,member,1000));assert(calcs==1&&executes==1&&finders==1&&member.navigationFailed);
 assert(RecoverNavigation(&ai,&boss,state,member,1100));assert(calcs==1&&finders==1);
 ai.jumping=false;pathCount=0;bot.x=5;
 assert(RecoverNavigation(&ai,&boss,state,member,2400));assert(calcs==2&&executes==2&&member.navigationFailed);
 ai.jumping=false;pathCount=0;pathGood=true;bot.x=10;
 assert(!RecoverNavigation(&ai,&boss,state,member,3800));assert(!member.navigationFailed&&calcs==2&&executes==2);
 member.navigationFailed=true;pathGood=false;hazardAllowed=false;pathCount=0;
 assert(!RecoverNavigation(&ai,&boss,state,member,5000));assert(calcs==3&&executes==2&&member.jumpFailed);
 assert(!RecoverNavigation(&ai,&boss,state,member,5100));assert(calcs==3);
 hazardAllowed=true;pathCount=0;
 assert(RecoverNavigation(&ai,&boss,state,member,6100));assert(calcs==4&&executes==3);
 ai.jumping=false;pathCount=0;member.jumpFailed=false;tankAllowed=false;
 assert(!RecoverNavigation(&ai,&boss,state,member,7500));assert(calcs==5&&executes==3);
 std::cout<<"existing JumpTo reuse, repeated bossward jumps, landing recheck, hazard/tank rejection and failed-attempt throttle passed\n";
}
