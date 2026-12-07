#include "playerbot/SlotDistribution.h"
#include <cstdlib>
#include <iostream>
#include <set>
#include <cstdint>
using uint32=std::uint32_t;
constexpr int TYPEID_PLAYER=1,NPC_AKILZON=23574;
enum class MovementOwner {Seat,BossMechanic};
struct ObjectGuid
{
    unsigned value=0;
    bool operator==(ObjectGuid other)const{return value==other.value;}
    bool operator!=(ObjectGuid other)const{return !(*this==other);}
};
struct Motion
{
    bool mechanic=false;unsigned stops=0;
    bool OwnsBotMovement(MovementOwner owner)const{return owner==MovementOwner::BossMechanic && mechanic;}
    void StopOwnedBotMovement(MovementOwner){mechanic=false;++stops;}
};
struct Unit
{
    Unit* victim=nullptr;int type=0;unsigned map=532,entry=16457;
    Unit* GetVictim()const{return victim;}int GetTypeId()const{return type;}
    unsigned GetMapId()const{return map;}unsigned GetEntry()const{return entry;}
};
struct Player:Unit
{
    explicit Player(unsigned id,bool isTank=true):guid{id},tank(isTank){type=TYPEID_PLAYER;}
    ObjectGuid guid;bool tank;Motion motion;ai::spread::Point position;
    unsigned GetGUIDLow()const{return guid.value;}unsigned GetInstanceId()const{return 9;}
    ObjectGuid GetObjectGuid()const{return guid;}Motion* GetMotionMaster(){return &motion;}
};
struct PlayerbotAI {static bool IsTank(Player* player){return player->tank;}};
namespace ai::encountergroup {Player* planned=nullptr;Player* PlannedOwner(Player*,unsigned){return planned;}}
struct Logger {unsigned transfers=0;template<class... T>void outError(char const*,T...){++transfers;}}sLog;
namespace Movement {using PointsArray=std::vector<ai::spread::Point>;}
namespace ai::spread
{
    struct Profile {struct {bool slotFirst=true;}layout;Rule geometry;unsigned mainTank=0;};
    struct Plan {Profile profile;std::map<unsigned,Point>slots;std::map<unsigned,Movement::PointsArray>routes;};
    unsigned failedRoute=0;std::vector<unsigned> routed;
    bool Route(Player* player,Point const& end,Movement::PointsArray& path,float&,float)
    {routed.push_back(player->GetGUIDLow());if(failedRoute==player->GetGUIDLow())return false;path={player->position,end};return true;}
    bool slotAvailable=true;Point granted{12,13,14};
    bool Slot(Player*,Point& point,Profile&){point=granted;return slotAvailable;}
    // INSERT_REBIND
    SeatAssignment Initial(Player* bot,Unit* boss,std::vector<Player*> const& movable,
        std::vector<std::pair<unsigned,Point>> const& innerMembers,std::vector<Point> const& innerSeats,Plan& plan)
    {
        Profile const profile=plan.profile;
        // INSERT_INITIAL
        return inner;
    }
}
namespace ai::combatmovement
{
    struct RouteState {unsigned bossCarry=1;bool bossCarryWasMoving=true;};
    std::map<unsigned,RouteState> states;
    RouteState& StateOf(Player* player){return states[player->GetGUIDLow()];}
}
namespace ai::tankcarry {void Stop(Player*,unsigned& carry,MovementOwner){carry=0;}}
namespace mechanics
{
    // INSERT_TRIP
}
bool Drives(Player* bot,Unit* boss,ai::spread::Profile const& profile)
{
    // INSERT_DRIVES
    return drivesBoss;
}
void RetireSeat(Player* bot,ai::spread::Profile const& profile,bool drivesBoss,MovementOwner owner=MovementOwner::Seat)
{
    // INSERT_RETIRE
}
using namespace ai::spread;
static unsigned checks=0;
static void require(bool ok,char const* why)
{++checks;if(!ok){std::cerr<<"FAILED: "<<why<<"\n";std::exit(1);}}
static bool same(Point a,Point b){return Distance(a,b)<.0001f;}
int main()
{
    Player off(1),dps(2,false),melee(3,false),tank(900),outsider(901);
    Unit boss;boss.victim=&tank;
    std::vector<Player*> members{&off,&dps,&melee,&tank};
    std::vector<Point> const seats=RingSeats({0,0,0},7,3,0);
    std::vector<std::pair<unsigned,Point>> inner;
    for(Player* p:members)inner.push_back({p->GetGUIDLow(),p->position});
    // Negative control: the previous GUID-first allocation loses the live tank.
    auto old=AssignSeats(inner,seats,1);
    require(!old.seats.count(900),"old allocation reproduces missing live tank");
    for(unsigned current:{1u,900u})
    {
        boss.victim=current==1?&off:&tank;
        for(Player* requester:members)
        {
            Plan plan;auto assigned=Initial(requester,&boss,members,inner,seats,plan);
            require(plan.profile.mainTank==current,"live victim wins over requesting bot");
            require(assigned.seats.count(current),"live tank owns inner seat at capacity");
            require(assigned.overflow==1 && assigned.seats.size()==3,"capacity stays three");
        }
    }
    boss.victim=nullptr;
    Plan prepared;auto assigned=Initial(&off,&boss,members,inner,seats,prepared);
    require(prepared.profile.mainTank==1 && assigned.seats.count(1),"preparation reserves requesting tank");
    Plan plan;plan.profile.mainTank=1;plan.slots={{1,seats[0]},{2,seats[1]},{900,seats[2]}};
    plan.routes={{1,{seats[0]}},{2,{seats[1]}},{900,{seats[2]}}};
    boss.victim=&tank;routed.clear();
    UpdateSlotFirstTank(plan,&boss,members);
    require(plan.profile.mainTank==900,"aggro transfer changes driver");
    require(same(plan.slots.at(900),seats[0]) && same(plan.slots.at(1),seats[2]),"driver seat transfers intact");
    require(same(plan.slots.at(2),seats[1]) && plan.routes.at(2).size()==1,"other members remain frozen");
    require(routed==std::vector<unsigned>({1,900}),"only exchanged members reroute");
    require(same(plan.routes.at(1).back(),seats[2]),"outgoing tank route uses its new endpoint");
    auto calls=routed.size();UpdateSlotFirstTank(plan,&boss,members);
    require(calls==routed.size(),"stable driver does not reroute");
    boss.victim=&off;failedRoute=900;
    UpdateSlotFirstTank(plan,&boss,members);
    require(plan.profile.mainTank==1 && !plan.routes.count(900),"failed new route discards stale cache");
    failedRoute=0;
    plan.slots.erase(900);boss.victim=&tank;UpdateSlotFirstTank(plan,&boss,members);
    require(plan.profile.mainTank==900 && plan.slots.count(900) && !plan.slots.count(1),"unseated incoming tank inherits driver seat");
    auto const transferred=sLog.transfers;
    for(Unit* invalid:{static_cast<Unit*>(&dps),static_cast<Unit*>(&outsider),static_cast<Unit*>(nullptr),&boss})
    {
        boss.victim=invalid;UpdateSlotFirstTank(plan,&boss,members);
        require(plan.profile.mainTank==900 && sLog.transfers==transferred,"non-tank or foreign victim cannot take driver seat");
    }
    boss.victim=&off;plan.profile.layout.slotFirst=false;UpdateSlotFirstTank(plan,&boss,members);
    require(plan.profile.mainTank==900,"other formations retain existing ownership");
    Profile profile;boss.victim=&tank;
    require(Drives(&tank,&boss,profile) && !Drives(&off,&boss,profile),"only live tank drives fixed formation");
    require(!Drives(&dps,&boss,profile),"DPS never drives boss");
    ai::combatmovement::StateOf(&off).bossCarry=7;
    RetireSeat(&off,profile,false);
    require(!ai::combatmovement::StateOf(&off).bossCarry && !ai::combatmovement::StateOf(&off).bossCarryWasMoving,
        "outgoing tank retires carry even without a replacement seat");
    ai::combatmovement::StateOf(&tank).bossCarry=8;
    RetireSeat(&tank,profile,true);
    require(ai::combatmovement::StateOf(&tank).bossCarry==8,"active tank retains its threat cadence");
    boss.victim=&off;require(Drives(&off,&boss,profile) && !Drives(&tank,&boss,profile),"executor changes with victim");
    profile.layout.slotFirst=false;require(Drives(&tank,&boss,profile),"unrelated tank anchors unchanged");
    boss.map=568;boss.entry=NPC_AKILZON;
    require(!Drives(&tank,&boss,profile) && Drives(&off,&boss,profile),"Akilzon actual-victim gate retained");
    mechanics::MaidenTrip trip;trip.driver=off.guid;trip.home=seats[0];trip.moveAt=11;trip.pullLogAt=22;
    trip.returning=true;trip.healer={42};boss.victim=&tank;
    off.motion.mechanic=true;
    require(!mechanics::OwnsMaidenTrip(&off,&boss,trip),"old driver yields before incoming tick");
    require(!off.motion.mechanic && ai::combatmovement::StateOf(&off).bossCarry==0,"old return movement stops");
    require(mechanics::OwnsMaidenTrip(&tank,&boss,trip),"new actual tank inherits Maiden trip");
    require(trip.driver==tank.guid && same(trip.home,granted),"return uses transferred driver seat");
    require(trip.returning && trip.healer.value==42 && !trip.moveAt && !trip.pullLogAt,"phase and healer retained on transfer");
    // Reverse update order: outgoing movement must stop even after the shared driver changed.
    off.motion.mechanic=true;ai::combatmovement::StateOf(&off).bossCarry=3;
    require(!mechanics::OwnsMaidenTrip(&off,&boss,trip) && !off.motion.mechanic,"old driver yields after incoming tick");
    boss.victim=&off;slotAvailable=false;
    require(!mechanics::OwnsMaidenTrip(&off,&boss,trip) && trip.driver==tank.guid,"no fabricated return seat on failed assignment");
    slotAvailable=true;
    require(mechanics::OwnsMaidenTrip(&off,&boss,trip),"driver transfer resumes when seat is admitted");
    require(!RebindDriverSeat(plan.slots,0,900),"missing driver seat never fabricated");
    std::cout<<"Boss tank assignment: "<<checks<<" behavioral checks passed (ASan/UBSan)\n";
}
