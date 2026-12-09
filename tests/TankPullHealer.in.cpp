#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <list>
#include <map>
#include <mutex>
#include <string>
#include <vector>
using uint32 = std::uint32_t;
using uint8 = std::uint8_t;
struct ObjectGuid
{
    uint32 value = 0;
    explicit operator bool() const { return value != 0; }
    bool operator==(ObjectGuid b) const { return value == b.value; }
    bool operator!=(ObjectGuid b) const { return value != b.value; }
    bool operator<(ObjectGuid b) const { return value < b.value; }
};
enum { CLASS_PRIEST = 5, CLASS_PALADIN = 2, CLASS_SHAMAN = 7, CLASS_DRUID = 11, FORCED_MOVEMENT_RUN = 1 };
enum class MovementOwner { Combat };
static uint32 now = 1000;
struct WorldTimer { static uint32 getMSTime() { return now; } static uint32 getMSTimeDiff(uint32 a, uint32 b) { return b-a; } };
class Player; class PlayerbotAI; struct Group; struct Map;
namespace G3D { struct Vector3 { float x, y, z; Vector3(float x=0,float y=0,float z=0):x(x),y(y),z(z){} }; }
struct Spline
{
    bool finalized = true; G3D::Vector3 end;
    bool Finalized() const { return finalized; } G3D::Vector3 FinalDestination() const { return end; }
};
struct Unit
{
    ObjectGuid guid; Map* map = nullptr; float x=0,y=0,z=0,reach=0,radius=0;
    bool alive=true,world=true; Unit* victim=nullptr;
    bool IsAlive() const { return alive; } bool IsInWorld() const { return world; }
    bool IsInMap(Unit const* u) const { return u && map && map == u->map; }
    float GetPositionX() const { return x; } float GetPositionY() const { return y; } float GetPositionZ() const { return z; }
    float GetDistance(Unit const* u) const { return std::sqrt((x-u->x)*(x-u->x)+(y-u->y)*(y-u->y)+(z-u->z)*(z-u->z)); }
    bool IsWithinDistInMap(Unit const* u,float r) const { return IsInMap(u) && GetDistance(u) <= r+radius+u->radius; }
    ObjectGuid GetObjectGuid() const { return guid; } uint32 GetGUIDLow() const { return guid.value; }
    Unit* GetVictim() const { return victim; }
};
struct MotionMaster
{
    Spline* spline=nullptr; bool canChange=true; int launches=0,stops=0; std::vector<G3D::Vector3> path;
    struct MovementScope { MovementScope(MotionMaster&,MovementOwner) {} };
    bool CanChangeMovement() const { return canChange; }
    void StopOwnedBotMovement(MovementOwner) { ++stops; spline->finalized=true; }
    void MovePath(std::vector<G3D::Vector3> const& p,int,bool,bool)
    { ++launches; path=p; spline->end=p.back(); spline->finalized=false; }
};
struct Player: Unit
{
    PlayerbotAI* ai=nullptr; Group* group=nullptr; bool healer=false,tank=false,teleport=false,charmed=false,casting=false,aura=false;
    int cls=CLASS_PRIEST; bool combat=true; Spline spline; Spline* movespline=&spline; MotionMaster motion;
    std::map<Unit const*,bool> los;
    Group* GetGroup() const { return group; } PlayerbotAI* GetPlayerbotAI() const { return ai; }
    bool IsBeingTeleported() const { return teleport; } bool HasCharmer() const { return charmed; }
    int getClass() const { return cls; } Map* GetMap() const { return map; } Map* FindMap() const { return map; }
    uint32 GetMapId() const { return 1; } uint32 GetInstanceId() const { return 1; }
    bool IsWithinLOSInMap(Unit const* u,bool) const { auto i=los.find(u);return i==los.end()||i->second; }
    MotionMaster* GetMotionMaster() { return &motion; } bool IsInCombat() const { return combat; }
    bool IsNonMeleeSpellCasted(bool,bool,bool) const { return casting; } bool HasAura(uint32) const { return aura; }
    bool IsMoving() const { return !spline.finalized; }
};
struct GroupReference { Player* p=nullptr; GroupReference* n=nullptr; Player* getSource() { return p; } GroupReference* next() { return n; } };
struct Group
{
    GroupReference refs[8]; unsigned size=0; uint32 GetId() const { return 1; }
    GroupReference* GetFirstMember() { return size ? refs : nullptr; }
    void add(Player* p) { refs[size].p=p;if(size)refs[size-1].n=&refs[size];++size;p->group=this; }
};
struct Map
{
    std::map<ObjectGuid,Player*> players; std::map<ObjectGuid,Unit*> units;
    Player* GetPlayer(ObjectGuid g) { auto i=players.find(g);return i==players.end()?nullptr:i->second; }
};
struct PlayerbotAI
{
    Player* bot=nullptr; bool movable=true,stay=false; std::map<std::string,float> ranges;
    bool CanMove() const { return movable; } bool HasStrategy(char const*,int) const { return stay; } int GetState() const { return 0; }
    bool GetSpellRange(std::string const& name,float* r,float*,Unit const* target)
    { auto i=ranges.find(name);if(i==ranges.end())return false;*r=i->second+bot->reach+target->reach;return true; }
    static bool IsHeal(Player* p) { return p && p->healer; } static bool IsTank(Player* p) { return p && p->tank; }
    Unit* GetUnit(ObjectGuid g) { auto i=bot->map->units.find(g);return i==bot->map->units.end()?nullptr:i->second; }
};
#include "playerbot/TankPullHealer.h"
namespace tanksplit
{
// INSERT_PLANS
}
static Player* lastAnchor=nullptr;
static Unit* slotLosBlocked=nullptr;
static bool mechanic=false,pathAllowed=true,routeAllowed=true,detour=false,partyCombat=true;
namespace partypos
{
    constexpr uint8 ROLE_HEALER=4;
    bool MechanicOwnsPosition(Player*) { return mechanic; }
    float UsableCombatRange(Player*,Unit*,uint8) { return 35; }
    bool MeleeFrontUnsafe(Player*,Unit*,float,float) { return false; }
    bool SlotHasLosTo(Unit* target,Map* map,float,float,float) { return target && target->map==map && target!=slotLosBlocked; }
    std::list<Unit*> ScanHostiles(Player*,float) { return {}; }
    template<class Allowed> bool FindNearestCombatPosition(Player* bot,Unit* target,float,float range,float& x,float& y,float& z,
        bool,bool,bool,bool,bool,Allowed allowed)
    {
        lastAnchor=static_cast<Player*>(target);
        float best=1e10f; bool found=false;
        for(float px=target->x-range;px<=target->x+range;px+=0.25f)
            if(allowed(px,target->y,target->z) && std::fabs(px-bot->x)<best)
            { best=std::fabs(px-bot->x);x=px;y=target->y;z=target->z;found=true; }
        return found;
    }
}
namespace ai::botmove
{
    struct MoveOptions { float tolerance = 1.0f; };
    // The extracted pull/mover code references these shared executors; this
    // fixture never executes a real path, so they are inert stubs.
    template<class...A> bool MovePathTo(A...) { return true; }
    template<class...A> bool MovePointTo(A...) { return true; }
    template<class...A> bool ExecutePath(A...) { return true; }
}
namespace ai::pullback
{
    struct Point { float x,y,z; };
    bool MoveAllowed(Player* p,float x,float y,float z,std::vector<Point>* points)
    { if(!pathAllowed)return false;points->push_back({p->x,p->y,p->z});if(detour)points->push_back({80,0,0});points->push_back({x,y,z});return true; }
}
namespace meleeescape
{
    bool ThreatensHealer(Player*,Unit*) { return false; }
    bool ClearAt(Player*,std::vector<Unit*> const&,G3D::Vector3) { return true; }
    bool RouteClear(Player*,std::vector<Unit*> const&,std::vector<G3D::Vector3> const&) { return routeAllowed; }
}
namespace ai::dpsfsm
{
    struct BotMem { uint32 hunterRangeMoveAt=0; };
    bool CombatPrepActive(Player*,BotMem*,uint32) { return false; }
    bool PartyInCombat(Player*,bool) { return partyCombat; }
// INSERT_HEALING
}
static Map world; static Group group; static Player puller,holder,h1,h2; static PlayerbotAI a1,a2;
static Unit enemy; static int checks=0,failures=0;
void check(bool good,char const* name) { ++checks;if(!good){++failures;std::cout<<"FAIL "<<name<<'\n';} }
void add(Player& p,uint32 guid)
{ p.guid={guid};p.map=&world;p.movespline=&p.spline;p.motion.spline=&p.spline;group.add(&p);world.players[p.guid]=&p;world.units[p.guid]=&p; }
void addHealer(Player& p,PlayerbotAI& a,uint32 guid,float x)
{ add(p,guid);p.healer=true;p.ai=&a;p.x=x;a.bot=&p;a.ranges["flash heal"]=40; }
void reset(bool second=false)
{
    world=Map();group=Group();puller=Player();holder=Player();h1=Player();h2=Player();a1=PlayerbotAI();a2=PlayerbotAI();enemy=Unit();
    add(puller,1);add(holder,2);puller.tank=holder.tank=true;puller.x=70;
    addHealer(h1,a1,3,0);if(second)addHealer(h2,a2,4,0);
    enemy.guid={9};enemy.map=&world;world.units[enemy.guid]=&enemy;
    tanksplit::PullPlans().clear();now=1000;lastAnchor=nullptr;slotLosBlocked=nullptr;mechanic=detour=false;pathAllowed=routeAllowed=partyCombat=true;
}
void plan(bool shared)
{
    tanksplit::PullPlan p;p.puller=puller.guid;p.holder=holder.guid;p.healer=h1.guid;p.target=enemy.guid;p.map=p.instance=1;p.at=now;p.sharedHealer=shared;
    tanksplit::SetPullPlan(&h1,p);
}
bool move(Player& p,PlayerbotAI& a) { ai::dpsfsm::BotMem memory;return ai::dpsfsm::CorrectHealerWorkingPosition(&a,&memory,&p); }
int main()
{
    using namespace ai;
    reset();auto selection=tankpullhealer::Select(&puller,&holder);
    check(selection.healer==&h1&&selection.sharedHealer,"single healer is shared");
    reset(true);h1.x=10;selection=tankpullhealer::Select(&puller,&holder);
    check(selection.healer==&h1&&!selection.sharedHealer,"one nearest escort leaves a healer on holder");
    reset(true);puller.x=100;h1.x=30;h2.x=180;selection=tankpullhealer::Select(&puller,&holder);
    check(selection.healer==&h2&&!selection.sharedHealer,"do not take the only healer covering holder");
    reset(true);h2.alive=false;selection=tankpullhealer::Select(&puller,&holder);
    check(selection.healer==&h1&&selection.sharedHealer,"dead healer cannot provide holder coverage");
    reset(true);h1.los[&holder]=h2.los[&holder]=false;selection=tankpullhealer::Select(&puller,&holder);
    check(selection.sharedHealer,"blocked healer LOS does not count as coverage");
    reset(true);a1.stay=true;selection=tankpullhealer::Select(&puller,&holder);
    check(selection.healer==&h2&&selection.sharedHealer,"stay healer is not assigned movement or counted as coverage");
    reset();a1.movable=false;check(!tankpullhealer::Select(&puller,&holder).healer,"rooted healer is unavailable");
    reset();h1.ai=nullptr;check(!tankpullhealer::Select(&puller,&holder).healer,"human healer is not commanded as a bot");
    reset();a1.ranges.clear();check(!tankpullhealer::Select(&puller,&holder).healer,"unlearned healing does not invent a range");
    for(auto const& entry:std::vector<std::pair<int,char const*>>{{CLASS_PALADIN,"holy light"},{CLASS_SHAMAN,"healing wave"},{CLASS_DRUID,"rejuvenation"}})
    { reset();h1.cls=entry.first;a1.ranges.clear();a1.ranges[entry.second]=40;check(tankpullhealer::Range(&h1,&puller)==40,"each healer class resolves a learned healing spell"); }
    reset();h1.reach=1;puller.reach=2;a1.ranges["flash heal"]=44;
    check(tankpullhealer::Range(&h1,&puller)==47,"actual target and range modifiers reach coverage helper");
    reset();puller.x=38;check(tankpullhealer::Covers(&h1,&puller),"healing beyond generic 35 yards remains usable");
    puller.x=41;h1.radius=puller.radius=2;check(!tankpullhealer::Covers(&h1,&puller),"center range does not add target size twice");
    reset(true);plan(false);auto context=dpsfsm::HealPullAssignment(&h1);
    check(context.escort&&!context.shared&&context.puller==&puller,"fixed escort resolves to puller");
    auto other=dpsfsm::HealPullAssignment(&h2);check(!other.escort&&other.holder==&holder,"remaining healer resolves to holder");
    h2.los[&holder]=false;check(dpsfsm::HealPullAssignment(&h1).shared,"lost holder LOS tightens escort to shared coverage");
    h2.los[&holder]=true;h2.alive=false;check(dpsfsm::HealPullAssignment(&h1).shared,"lost holder healer tightens escort to shared coverage");
    reset(true);plan(false);puller.x=38;context=dpsfsm::HealPullAssignment(&h1);float usedRange=0;
    check(dpsfsm::HealInWorkingRange(&h1,&puller,context,35,&usedRange)&&usedRange==40,"assigned tank is collected at true spell range");
    check(!dpsfsm::HealInWorkingRange(&h1,&puller,{},35),"ordinary patient range retains existing limit");
    puller.x=41;check(!dpsfsm::HealInWorkingRange(&h1,&puller,context,35),"assigned tank beyond actual healing range is excluded");
    reset(true);plan(false);check(move(h1,a1)&&lastAnchor==&puller,"escort moves with pulling tank");
    check(h1.spline.end.x>30&&h1.spline.end.x<40,"escort stops inside actual range with margin");
    h2.x=90;check(move(h2,a2)&&lastAnchor==&holder,"other healer recovers holder coverage instead of following puller");
    reset();puller.x=65;plan(true);check(move(h1,a1),"single healer finds overlap of two healing ranges");
    check(h1.spline.end.x>=25.75f&&h1.spline.end.x<=39.25f,"single healer endpoint covers both tanks");
    reset();puller.x=90;plan(true);check(!move(h1,a1)&&h1.motion.launches==0,"single healer cannot leave holder for disjoint ranges");
    reset();puller.x=65;plan(true);slotLosBlocked=&holder;check(!move(h1,a1),"geometric overlap without holder LOS is rejected");
    reset(true);puller.x=100;plan(false);h1.spline.finalized=false;h1.spline.end={70,0,0};h2.alive=false;
    check(!move(h1,a1)&&h1.motion.stops==1&&h1.spline.finalized,"lost second healer stops old outgoing spline");
    reset();puller.x=65;plan(true);detour=true;check(!move(h1,a1),"single-healer detour cannot abandon holder coverage");
    reset(true);plan(false);pathAllowed=false;check(!move(h1,a1),"path admission refusal stays enforced");
    reset(true);plan(false);routeAllowed=false;check(!move(h1,a1),"melee danger route refusal stays enforced");
    reset(true);plan(false);h1.casting=true;check(!move(h1,a1),"ordinary escort cannot interrupt healing cast");
    reset(true);plan(false);mechanic=true;check(!move(h1,a1),"boss mechanic position retains priority");
    reset(true);plan(false);now+=45000;check(!dpsfsm::HealPullAssignment(&h1).puller,"expired pull stops healer assignment");
    reset(true);plan(false);enemy.alive=false;check(!dpsfsm::HealPullAssignment(&h1).puller,"dead pull target stops healer assignment");
    reset(true);plan(false);holder.teleport=true;check(!dpsfsm::HealPullAssignment(&h1).puller,"teleporting tank invalidates healer assignment");
    std::cout<<"Tank pull healer: "<<checks<<" checks, "<<failures<<" failures\n";
    return failures?1:0;
}
