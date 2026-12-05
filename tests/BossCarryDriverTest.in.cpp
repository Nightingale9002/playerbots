#include "game/MotionGenerators/MovementOwnership.h"
#include "playerbot/BossPullGeometry.h"
#include "playerbot/TankCarryPolicy.h"
#include <cassert>
#include <functional>
constexpr float M_PI_F=3.14159265358979323846f;
#include <cstdio>
#include <cstring>
#include <string>
using uint32=unsigned;
struct Unit; struct Player;
enum {IDLE_MOTION_TYPE,CHASE_MOTION_TYPE,EFFECT_MOTION_TYPE,FALL_MOTION_TYPE,TAXI_MOTION_TYPE,
    CONFUSED_MOTION_TYPE,FLEEING_MOTION_TYPE,TIMED_FLEEING_MOTION_TYPE};
enum {UNIT_STAT_CAN_NOT_MOVE=1,UNIT_STAT_PROPELLED=2};
struct MovementGenerator {virtual ~MovementGenerator()=default;int kind=IDLE_MOTION_TYPE;int GetMovementGeneratorType()const{return kind;}};
struct ChaseMovementGenerator:MovementGenerator {
    Unit* target=nullptr;float stop=7.0f,rechase=10.0f;
    ChaseMovementGenerator(){kind=CHASE_MOTION_TYPE;}
    Unit* GetCurrentTarget()const{return target;}float GetTargetDistance(Unit&,bool start)const{return start?rechase:stop;}
};
struct MotionMaster {
    Unit* m_owner;bool m_botMovementEnabled=true,locked=false;MovementOwner m_requestedOwner=MovementOwner::Ordinary;
    MovementOwnership m_movementOwnership;MovementGenerator* generator=nullptr;unsigned held=0,stopped=0;
    explicit MotionMaster(Unit* u):m_owner(u){}
    @SCOPE@
    bool CanChangeMovement();bool ReserveBotMovement(MovementOwner);
    bool IsBotMovementLocked(){return locked;}void RefreshBotMotion(){}
    bool empty(){return !generator;}MovementGenerator* top(){return generator;}
    MovementGenerator const* GetCurrent(){return generator;}
    bool OwnsBotMovement(MovementOwner o){return m_movementOwnership.Owns(o);}
    void StopOwnedBotMovement(MovementOwner o){++stopped;m_movementOwnership.Release(o);}
    bool HoldBotPosition(MovementOwner o){++held;return ReserveBotMovement(o);}
};
namespace G3D {struct Vector3 {
    float x=0,y=0,z=0;Vector3()=default;Vector3(float a,float b,float c):x(a),y(b),z(c){}
    Vector3 operator-(Vector3 b)const{return {x-b.x,y-b.y,z-b.z};}
    float squaredLength()const{return x*x+y*y+z*z;}
    float length()const{return std::sqrt(squaredLength());}
};}
struct Spline {bool finalized=true;unsigned id=1;G3D::Vector3 end;
    bool Finalized(){return finalized;}unsigned GetId(){return id;}G3D::Vector3 FinalDestination(){return end;}};
struct Unit {
    ai::spread::Point at;Unit* victim=nullptr;MotionMaster motion{this};Spline spline;Spline* movespline=&spline;
    bool player=false,world=true,teleport=false,moving=false,casting=false;unsigned state=0;
    virtual ~Unit()=default;bool IsPlayer(){return player;}bool IsInWorld(){return world;}bool hasUnitState(unsigned mask){return state&mask;}
    Unit* GetVictim(){return victim;}MotionMaster* GetMotionMaster(){return &motion;}
    bool IsMoving(){return moving;}bool IsNonMeleeSpellCasted(bool,bool,bool){return casting;}
    float GetPositionX(){return at.x;}float GetPositionY(){return at.y;}float GetPositionZ(){return at.z;}
    unsigned GetEntry(){return 19044;} struct Guid {unsigned value=900;};Guid GetObjectGuid(){return {};}
};
struct Player:Unit {
    Player(){player=true;}bool IsBeingTeleported(){return teleport;}unsigned GetGUIDLow(){return 206;}
    struct Guid {unsigned GetRawValue(){return 206;}};Guid GetObjectGuid(){return {};}unsigned GetMapId(){return 565;}
    unsigned GetInstanceId(){return 6;}float GetObjectBoundingRadius(){return .408f;}
    void UpdateGroundPositionZ(float,float,float&){}
};
@CHANGE@
@RESERVE@
struct PlayerbotAI {Player* bot=nullptr;bool movable=true;bool CanMove(){return movable;}};
struct WorldTimer {static unsigned getMSTime(){return 10000;}static unsigned getMSTimeDiff(unsigned a,unsigned b){return b-a;}};
struct Logger {template<class...T>void outError(char const*,T...){}}sLog;
namespace Movement {using PointsArray=std::vector<G3D::Vector3>;enum class PathOrigin {Unverified,Navmesh};}
namespace env {
    unsigned queries=0,launches=0,sequence=1;float lead=500;bool hazard=false,allBlocked=false,navFail=false;
    ai::spread::Point circle;float radius=10.5f;std::vector<ai::tankcarry::Point> launched;
    void Reset(){queries=launches=0;sequence=1;lead=500;hazard=allBlocked=navFail=false;launched.clear();}
}
namespace ai::pullback {
    using Point=ai::tankcarry::Point;
    bool MoveAllowed(Player*,float,float,float){return true;}
    bool PathAllowed(Player*,std::vector<Point> const& p){return p.size()>=2;}
}
namespace ai::spread {
    struct Profile {Point center;float bossTolerance=.5f;Rule geometry;};
    Point At(Unit* u){return u->at;}
    enum class RouteEnd{Exact,Advance};
    bool Route(Player* p,Point const& to,Movement::PointsArray& path,float& cost,float,char const** failure,
        RouteEnd end,bool*,bool exits)
    {
        ++env::queries;assert(end==RouteEnd::Advance && exits);
        if(env::navFail){*failure="navmesh";return false;}
        if(env::allBlocked){*failure="hazard-route";return false;}
        if(env::hazard){
            float dx=to.x-p->at.x,dy=to.y-p->at.y;
            float t=std::clamp(((env::circle.x-p->at.x)*dx+(env::circle.y-p->at.y)*dy)/(dx*dx+dy*dy),0.0f,1.0f);
            if(std::hypot(p->at.x+t*dx-env::circle.x,p->at.y+t*dy-env::circle.y)<env::radius)
            {*failure="hazard-route";return false;}
        }
        path={{p->at.x,p->at.y,p->at.z},{to.x,to.y,to.z}};cost=(path.back()-path.front()).length();return true;
    }
}
namespace ai::dpsfsm {unsigned TankThreatSequence(Player*){return env::sequence;}}
namespace ai::combatmovement {
    struct RouteState {tankcarry::State bossCarry;bool bossCarryWasMoving=false;Unit::Guid bossCarryTarget;ai::spread::Point bossCarryCenter;unsigned bossCarryUntil=0;};
    RouteState state;RouteState& StateOf(Player*){return state;}
}
namespace ai::tankcarry {
    Progress Poll(Player* bot,State& s,MovementOwner owner,uint32 seq,Unit* =nullptr,bool lead=true,bool continuous=false){
        MotionMaster::MovementScope scope(bot->motion,owner);
        bool secured=bot->victim && bot->victim->victim==bot && (continuous || !lead || env::lead>=1000);
        if(continuous && !secured){bot->motion.StopOwnedBotMovement(owner);s.spline=0;s.needsThreat=true;return Progress::Threat;}
        return Advance(s,{bot->spline.id,bot->spline.finalized,true,bot->motion.OwnsBotMovement(owner),bot->motion.CanChangeMovement()},seq,!continuous,secured);
    }
    void Stop(Player* p,State& s,MovementOwner owner){p->motion.StopOwnedBotMovement(owner);s=State();}
    void FinishEarlyForThreat(Player* p,State& s,MovementOwner owner,unsigned seq){
        p->spline.finalized=true;s.spline=0;s.needsThreat=true;s.threatSequence=seq;
    }
    bool Launch(Player* p,std::vector<ai::pullback::Point> const& step,Unit*,MovementOwner owner,State& s,
        unsigned seq,Unit*,bool lead,Movement::PathOrigin origin,bool,bool continuous=false){
        if(p->victim->victim!=p || (!continuous && lead && env::lead<1000))return false;
        assert(p->motion.CanChangeMovement() && origin==Movement::PathOrigin::Navmesh && step.size()>=2);
        ++env::launches;env::launched=step;p->spline.finalized=false;++p->spline.id;
        p->spline.end={step.back().x,step.back().y,step.back().z};p->motion.m_movementOwnership.Commit(owner);
        s.spline=p->spline.id;s.threatSequence=seq;return true;
    }
}
namespace ai::encounterposition {
    @STEP@
    @AWAY@
    @DRIVER@
}
unsigned checks=0;
void Check(bool ok,char const* reason){++checks;if(!ok){std::fprintf(stderr,"check %u: %s\n",checks,reason);std::abort();}}
struct World {
    Player tank,other;Unit boss;PlayerbotAI ai{&tank};ChaseMovementGenerator chase;
    ai::spread::Profile profile;unsigned moved=0,logged=0;
    World(){env::Reset();ai::combatmovement::state={};tank.at={196.722f,368.984f,-3.63f};
        boss.at={204.715f,364.470f,-5.516f};profile.center={237.403f,357.981f,-3.408f};profile.geometry.arrivalTolerance=.25f;
        tank.victim=&boss;boss.victim=&tank;chase.target=&tank;boss.motion.generator=&chase;}
    bool Drive(bool lead=false,bool steer=true,bool* reserved=nullptr){return ai::encounterposition::DriveBossToPoint(&ai,&tank,&boss,
        {230.403f,357.981f,-3.408f},profile,MovementOwner::BossMechanic,moved,logged,reserved,lead,steer);}
};
namespace nativecheck {
constexpr int DIST_CALC_NONE=0,IGNORE_M2=0;
struct Position {float x=0,y=0,z=0;float GetDistance(Position p)const{return (x-p.x)*(x-p.x)+(y-p.y)*(y-p.y)+(z-p.z)*(z-p.z);}};
struct Map {template<class...T>bool IsInLineOfSight(T...)const{return true;}};
struct Unit {Position at;Map map;
 Position GetPosition()const{return at;}void* GetTransport()const{return nullptr;}
 float GetPositionX()const{return at.x;}float GetPositionY()const{return at.y;}float GetPositionZ()const{return at.z;}
 float GetCollisionHeight()const{return 1;}Map* GetMap(){return &map;}
 bool IsWithinLOSInMap(Unit*,int){return true;}
 float GetDistance(float x,float y,float z,int,void*){return at.GetDistance({x,y,z});}
};
bool ProjectAirborneChasePoint(Unit&,Unit&,float&,float&,float&){return false;}
struct Link {Unit* unit;Unit* operator->()const{return unit;}Unit* getTarget()const{return unit;}};
struct ChaseMovementGenerator {Link i_target;bool m_moveFurther=false;float i_offset=0,distance=8;
 float GetDynamicTargetDistance(Unit&,bool)const{return distance;}
 bool RequiresNewPosition(Unit&,Position)const;
 @NATIVE_DISTANCE@
};
@NATIVE_RESTART@
}

int main(){
    for(bool further : {false,true}) {
        World w;nativecheck::Unit nativeBoss,nativeTank;
        nativecheck::ChaseMovementGenerator nativeChase{{&nativeTank}};nativeChase.m_moveFurther=further;
        float const restart=nativeChase.GetTargetDistance(nativeBoss,true);
        w.boss.at={0,0,0};w.tank.at={-restart,0,0};w.profile.center={1,0,0};w.chase.stop=4;w.chase.rechase=restart;
        nativeTank.at={-restart,0,0};
        Check(!nativeChase.RequiresNewPosition(nativeBoss,nativeBoss.at),"native chase is stationary on the strict outer boundary");
        w.Drive();Check(env::launches==1,"arrival tolerance no longer holds the tank on the chase boundary");
        nativeTank.at={env::launched.back().x+w.profile.geometry.arrivalTolerance,0,0};
        Check(nativeChase.RequiresNewPosition(nativeBoss,nativeBoss.at),"entire guide arrival disk restarts the actual native chase in either mode");
    }

    {
        World w;w.Drive();Check(env::launches==1,"ordinary caller launches under its reserved boss owner");
        Check(w.tank.motion.m_requestedOwner==MovementOwner::Ordinary,"scope restores caller identity");
        Check(w.tank.motion.OwnsBotMovement(MovementOwner::BossMechanic),"spline retains boss ownership");
        Check(!w.tank.motion.CanChangeMovement(),"ordinary movement cannot overwrite carry");
        Check(env::queries==1,"straight carry requires one admitted route");
        Check(ai::tankcarry::PathLength(env::launched)<=5.001f,"movement retains the short-step limit");
        w.Drive();Check(env::launches==1,"live step is not restarted");
        w.tank.spline.finalized=true;w.Drive();Check(env::launches==2,"secured arrival immediately admits the next step without a new spell");
        Check(w.tank.motion.OwnsBotMovement(MovementOwner::BossMechanic),"continuous carry retains its movement owner");
        w.Drive();Check(env::launches==2,"new running step is not restarted");
        env::lead=-100;w.tank.spline.finalized=true;w.Drive();
        Check(env::launches==3,"native holder continues even below the numeric threat lead");
        w.boss.victim=&w.other;w.Drive();Check(env::launches==3,"actual victim change stops carry");
        Check(!w.tank.motion.OwnsBotMovement(MovementOwner::BossMechanic),"victim change releases the carry owner");
    }
    {World w;w.boss.victim=&w.other;w.Drive();Check(!env::launches,"lost native aggro blocks carry");}
    {World w;w.tank.state=UNIT_STAT_CAN_NOT_MOVE;w.Drive();Check(!env::launches,"native root blocks carry");}
    {World w;MovementGenerator effect;effect.kind=EFFECT_MOTION_TYPE;w.tank.motion.generator=&effect;w.Drive();Check(!env::launches,"native effect cannot be overwritten");}
    {World w;bool reserved=false;env::lead=0;w.Drive(true,true,&reserved);Check(env::launches==1,"boss positioning ignores the caller's old numeric lead requirement");Check(reserved,"native holder retains its position reservation");}
    {
        World w;env::hazard=true;float dx=w.profile.center.x-w.tank.at.x,dy=w.profile.center.y-w.tank.at.y,d=std::hypot(dx,dy);
        env::circle={w.tank.at.x+11*dx/d,w.tank.at.y+11*dy/d,w.tank.at.z};
        w.Drive();Check(env::launches==1 && env::queries>1 && env::queries<=7,"floor obstruction uses bounded admitted waypoints");
        Check(ai::tankcarry::PathLength(env::launched)<=5.001f,"detour preserves the same short step");
    }
    {World w;env::allBlocked=true;w.Drive();Check(env::queries==7 && !env::launches,"all unsafe routes hold after seven attempts");}
    {World w;env::allBlocked=true;w.Drive(false,false);Check(env::queries==1 && !env::launches,"steering requires explicit opt in");}
    {World w;env::navFail=true;w.Drive();Check(env::queries==1 && !env::launches,"missing native route has no geometric fallback");}
    {World w;w.boss.at=w.profile.center;w.tank.at={230.403f,357.981f,-3.408f};Check(w.Drive(),"actual stopped boss position proves arrival");}
    {World w;w.tank.at={230.403f,357.981f,-3.408f};Check(!w.Drive(),"tank position alone never proves boss arrival");}
    std::printf("%u checks passed\n",checks);
}
