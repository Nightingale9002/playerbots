#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
using uint32 = std::uint32_t;
using ObjectGuid = unsigned;
enum ForcedMovement { FORCED_MOVEMENT_NONE, FORCED_MOVEMENT_RUN, FORCED_MOVEMENT_FLIGHT };
enum class MovementOwner { Escape, TrackedCone };
enum { UNIT_STAT_CHASE=1, UNIT_STAT_FOLLOW=2, UNIT_STAT_CHASE_MOVE=4, UNIT_STAT_FOLLOW_MOVE=8, MOVE_RUN_BACK=9 };
struct WorldObject {};
namespace G3D {
struct Vector3
{
    float x=0,y=0,z=0;
    Vector3 operator-(Vector3 b) const { return {x-b.x,y-b.y,z-b.z}; }
    float squaredLength() const { return x*x+y*y+z*z; }
};
}
struct Position { float x=0,y=0,z=0,o=0; };
namespace Movement { using PointsArray=std::vector<G3D::Vector3>; enum class PathOrigin { Navmesh, Direct }; }
struct Request { uint32 id=0; float speed=0; bool generatePath=true; ForcedMovement forced=FORCED_MOVEMENT_RUN; } request;
struct MotionMaster
{
    struct MovementScope { MovementScope(MotionMaster&,MovementOwner) {} };
    bool allowed=true, escape=false;
    unsigned clears=0, idles=0, adopts=0;
    @NATIVE_POSITION_DECL@
    @NATIVE_XYZ_DECL@
    bool CanChangeMovement() const { return allowed; }
    bool OwnsBotMovement(MovementOwner) const { return escape; }
    void Clear(bool,bool) { ++clears; }
    void MoveIdle() { ++idles; }
    void AdoptBotSpline() { ++adopts; }
    void MovePath(Movement::PointsArray&,ForcedMovement,bool,bool) {}
    bool MoveFall() { return true; }
    bool MoveBotKnockback(std::vector<G3D::Vector3> const&,float,bool) { return true; }
};
void MotionMaster::MovePoint(uint32 id,Position const&,ForcedMovement forced,float speed,bool generatePath,ObjectGuid,uint32)
{ request={id,speed,generatePath,forced}; }
void MotionMaster::MovePoint(uint32 id,float,float,float,ForcedMovement forced,bool generatePath)
{ request={id,0,generatePath,forced}; }
struct Spline
{
    bool finalized=true;
    G3D::Vector3 destination;
    bool Finalized() const { return finalized; }
    G3D::Vector3 FinalDestination() const { return destination; }
};
struct PlayerbotAI {unsigned stops=0;void StopMoving(){++stops;}};
struct Player : WorldObject
{
    MotionMaster motion;
    Spline spline;
    Spline* movespline=&spline;
    unsigned stateClears=0, faces=0;
    PlayerbotAI ai;
    PlayerbotAI* GetPlayerbotAI(){return &ai;}
    MotionMaster* GetMotionMaster() { return &motion; }
    void clearUnitState(unsigned) { ++stateClears; }
    float GetSpeed(unsigned) const { return 4.5f; }
    void SetFacingToObject(WorldObject*) { ++faces; }
};
namespace ai::pullback {
struct Point { float x,y,z; };
bool allowed=true;
unsigned checks=0;
bool PathAllowed(Player*,std::vector<Point> const&) { ++checks; return allowed; }
}
namespace Movement {
struct LaunchReceipt
{
    PointsArray path;
    PathOrigin origin=PathOrigin::Direct;
    bool complete=false, walk=false, accepted=true;
    float speed=0;
    WorldObject* face=nullptr;
    unsigned launches=0;
} receipt;
struct MoveSplineInit
{
    explicit MoveSplineInit(Player&) {}
    void MovebyPath(PointsArray const& path,PathOrigin origin,bool complete)
    { receipt.path=path; receipt.origin=origin; receipt.complete=complete; }
    void SetWalk(bool walk) { receipt.walk=walk; }
    void SetFacing(WorldObject* face) { receipt.face=face; }
    void SetVelocity(float speed) { receipt.speed=speed; }
    bool Launch() { ++receipt.launches; return receipt.accepted; }
};
}
@PRODUCTION_HEADER@
namespace ai::maulgarmovement {
using Hazard=int;
std::vector<Hazard> Hazards(Player*) { return {}; }
std::vector<Hazard> IdleHazards(Player*) { return {}; }
bool Safe(Player*,std::vector<Hazard> const&,Movement::PointsArray const& path)
{ return path.size()>2; } // The admitted detour is safe; its straight shortcut is blocked.
@MAULGAR_LAUNCH@
}
unsigned checks=0;
void Check(bool pass,char const* message)
{ ++checks; if(!pass)throw std::runtime_error(message); }
bool SamePath(Movement::PointsArray const& a,Movement::PointsArray const& b)
{
    if(a.size()!=b.size())return false;
    for(unsigned i=0;i<a.size();++i)if((a[i]-b[i]).squaredLength()>0.00001f)return false;
    return true;
}
int main()
{
    using namespace ai::botmove;
    Player bot;
    MovePointTo(&bot,Position{},FORCED_MOVEMENT_FLIGHT,false,7.25f,585);
    Check(request.id==585 && request.speed==7.25f && !request.generatePath && request.forced==FORCED_MOVEMENT_FLIGHT,
        "explicit flight speed, point id and no-path flag retain native semantics");
    MovePointTo(&bot,Position{});
    Check(request.speed==0 && request.generatePath,"default point request must not become speed 1");
    MovePointTo(&bot,Position{},FORCED_MOVEMENT_RUN,false);
    Check(request.speed==0 && !request.generatePath,"false path flag reaches the fifth native argument");
    Movement::PointsArray const detour={{0,0,0},{0,5,0},{5,5,0},{5,0,0}};
    PathOptions options;
    bool admitted=false;
    options.admits=[&](auto const& path){admitted=SamePath(path,detour);return admitted;};
    options.complete=false;
    Check(MoveAlongPath(&bot,detour,options),"admitted detour launches");
    Check(admitted && SamePath(Movement::receipt.path,detour),"every admitted detour vertex reaches spline execution");
    Check(!Movement::receipt.complete && Movement::receipt.origin==Movement::PathOrigin::Navmesh,
        "native prefix completeness and path origin survive execution");
    Check(bot.motion.adopts==1 && bot.motion.clears==1,"accepted execution adopts movement exactly once");
    Check(ai::maulgarmovement::LaunchStagingRoute(&bot,detour),"Maulgar staging executes its admitted detour");
    Check(SamePath(Movement::receipt.path,detour),"staging retains every planned route vertex");
    Check(!ai::maulgarmovement::LaunchStagingRoute(&bot,{detour.front(),detour.back()}),
        "staging rejects the unsafe shortcut before launch");
    unsigned const adopted=bot.motion.adopts;
    unsigned const launches=Movement::receipt.launches;
    unsigned const clears=bot.motion.clears;
    char const* failure=nullptr;
    options.failure=&failure;
    bot.motion.allowed=false;
    Check(!MoveAlongPath(&bot,detour,options) && std::string(failure)=="movement-owner","higher owner rejects execution");
    Check(Movement::receipt.launches==launches && bot.motion.clears==clears,"owner rejection preserves current movement");
    bot.motion.allowed=true; ai::pullback::allowed=false;
    Check(!MoveAlongPath(&bot,detour,options) && std::string(failure)=="pullback","pullback rejects full route");
    ai::pullback::allowed=true; options.admits=[](auto const&){return false;};
    Check(!MoveAlongPath(&bot,detour,options) && std::string(failure)=="encounter-path","encounter veto prevents execution");
    Check(Movement::receipt.launches==launches && bot.motion.clears==clears,"route veto does not stop the active path");
    options.admits={}; Movement::receipt.accepted=false;
    Check(!MoveAlongPath(&bot,detour,options) && std::string(failure)=="spline-launch","native rejection is returned");
    Check(bot.motion.adopts==adopted,"rejected launch is not adopted");
    Movement::receipt.accepted=true; options.continueEscape=true;
    bot.motion.escape=true; bot.spline.finalized=false; bot.spline.destination=detour.back();
    unsigned const before=Movement::receipt.launches;
    Check(MoveAlongPath(&bot,detour,options) && std::string(failure)=="continuing","safe active escape continues");
    Check(Movement::receipt.launches==before,"continuation does not replace a spline");
    options.continueEscape=false; options.backpedal=true; WorldObject face; options.face=&face;
    Check(MoveAlongPath(&bot,detour,options),"backpedal request launches");
    Check(Movement::receipt.walk && Movement::receipt.speed==4.5f && Movement::receipt.face==&face,
        "backpedal retains native speed and facing");
    Check(!MoveAlongPath(&bot,Movement::PointsArray{},options),"empty route rejected");
    Check(!MoveAlongPath(nullptr,detour,options),"missing actor rejected");
    std::cout<<"BotMovementContract: "<<checks<<" assertions passed; native execution is an explicit double\n";
}
