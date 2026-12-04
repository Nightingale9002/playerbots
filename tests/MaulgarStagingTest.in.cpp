#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iostream>
#include <limits>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>
using uint32 = std::uint32_t;
constexpr float M_PI_F = 3.14159265358979323846f;
constexpr float CONTACT_DISTANCE = 1.0f;
struct Point
{
    float x=0,y=0,z=0;
    Point()=default;
    Point(float x,float y,float z):x(x),y(y),z(z){}
    Point operator+(Point b) const{return {x+b.x,y+b.y,z+b.z};}
    Point operator-(Point b) const{return {x-b.x,y-b.y,z-b.z};}
    Point operator*(float k) const{return {x*k,y*k,z*k};}
    float squaredLength() const{return x*x+y*y+z*z;}
    float length() const{return std::sqrt(squaredLength());}
};
namespace Movement {using PointsArray=std::vector<Point>;}
struct Map
{
    bool los=true,terrain=true,route=true,complete=true;
    float snap=0;
    bool oneFiringPoint=false;
    Point firingPoint;
    unsigned paths=0;
    bool IsInLineOfSight(float x,float y,float,float,float,float,bool) const
    {return los && (!oneFiringPoint || std::hypot(x-firingPoint.x,y-firingPoint.y)<0.01f);}
};
struct Player
{
    Map* map;
    Point point;
    Map* GetMap() const{return map;}
    float GetPositionX() const{return point.x;}
    float GetPositionY() const{return point.y;}
    float GetPositionZ() const{return point.z;}
    float GetCollisionHeight() const{return 2;}
};
using Creature=Player;
namespace partypos
{
    bool TerrainOK(Map* map,float,float,float,float&){return map->terrain;}
}
struct PathFinder
{
    Player* bot;
    Movement::PointsArray points;
    PathFinder(Player* bot,bool):bot(bot){}
    bool calculate(Point start,Point end,bool)
    {
        ++bot->map->paths;
        end.x+=bot->map->snap;
        points={start,end};
        return bot->map->route;
    }
    bool IsPathExecutable() const{return bot->map->route;}
    bool IsPathComplete() const{return bot->map->complete;}
    Movement::PointsArray const& getPath() const{return points;}
};
@HAZARD@
@SAFE@
@DETOUR@
@PREPARATION_ROUTE@
@RANGES@
std::vector<Hazard> idle,combat;
std::vector<Hazard> IdleHazards(Player*){return idle;}
std::vector<Hazard> CombatHazards(Player*){return combat;}
@STAGING@
unsigned checks=0;
void Check(bool value,char const* message)
{++checks;if(!value)throw std::runtime_error(message);}
int main()
{
    Map map;
    Player hunter{&map,{100.405f,191.284f,-10.986f}};
    Player receiver{&map,{95.331f,144.816f,-10.724f}};
    Creature boss{&map,{143.049f,192.726f,-11.215f}};
    RangedStaging ranges;
    ranges.maximum=40;ranges.minimum=5;ranges.mdMaximum=100;
    Movement::PointsArray path;
    Check(!RangedStagingRoute(&hunter,&boss,ranges,&receiver,{71.331f,144.816f,-7.410f},path),
        "86-yard obsolete receiver anchor must be rejected");
    Check(map.paths==0,"impossible range must fail before navigation");
    Check(RangedStagingRoute(&hunter,&boss,ranges,&receiver,receiver.point,path),
        "verified 67-yard receiver anchor has a firing point");
    Point firing=path.back();
    Check((firing-boss.point).length()<=39 && (firing-receiver.point).length()<=39,
        "firing point covers both ends of all three misdirection shots");
    unsigned const previous=map.paths;
    hunter.point=firing;
    Check(RangedStagingRoute(&hunter,&boss,ranges,&receiver,receiver.point,path,true),
        "arrival is revalidated by the same geometry");
    Check(map.paths==previous && path.size()==1,"stationary revalidation does not create a route");
    hunter.point={100.405f,191.284f,-10.986f};
    map.los=false;
    Check(!RangedStagingRoute(&hunter,&boss,ranges,&receiver,receiver.point,path),"LOS failure blocks staging");
    map.los=true;map.complete=false;
    Check(!RangedStagingRoute(&hunter,&boss,ranges,&receiver,receiver.point,path),"partial paths cannot admit a pull");
    map.complete=true;map.snap=2;
    Check(!RangedStagingRoute(&hunter,&boss,ranges,&receiver,receiver.point,path),"snapped endpoints outside arrival tolerance fail");
    map.snap=0;map.route=false;
    Check(!RangedStagingRoute(&hunter,&boss,ranges,&receiver,receiver.point,path),"missing native routes fail");
    map.route=true;
    combat={Hazard{143.049f,192.726f,0,100}};
    Check(!RangedStagingRoute(&hunter,&boss,ranges,&receiver,receiver.point,path),"unsafe firing points cannot bypass hazards");
    combat.clear();
    // Force one geometrically valid firing point whose direct path crosses a hazard.
    hunter.point={0,20,0};boss.point={50,0,0};receiver.point={0,0,0};
    float const angle=std::atan2(20.0f,-50.0f);
    map.firingPoint=boss.point+Point(38*std::cos(angle),38*std::sin(angle),0);
    map.oneFiringPoint=true;
    Point const middle=(hunter.point+map.firingPoint)*0.5f;
    idle={Hazard{middle.x,middle.y,middle.z,3}};
    Check(!Safe(&hunter,idle,{hunter.point,map.firingPoint}),"direct opening route intersects aggro");
    Check(RangedStagingRoute(&hunter,&boss,ranges,&receiver,receiver.point,path),
        "shared native detour can reach a safe firing point");
    Check(path.size()>2 && Safe(&hunter,idle,path),"every detour segment avoids aggro");
    Check((path.back()-map.firingPoint).length()<0.01f,"detour retains the admitted firing point");
    std::cout<<"PASS "<<checks<<" staging assertions; terrain/navmesh are explicit doubles\n";
}
