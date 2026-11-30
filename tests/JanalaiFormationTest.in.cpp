// Explicit world/data fixtures. Production function bodies are inserted verbatim.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "playerbot/EscapePathSafety.h"
using uint8=std::uint8_t;using uint32=std::uint32_t;using ObjectGuid=std::uint64_t;
constexpr float Pi=3.14159265358979323846f;
enum { CLASS_WARRIOR=1,CLASS_PALADIN=2,CLASS_HUNTER=3,CLASS_ROGUE=4,CLASS_PRIEST=5,
    CLASS_SHAMAN=7,CLASS_MAGE=8,CLASS_WARLOCK=9,CLASS_DRUID=11,
    NPC_AKILZON=23574,NPC_NALORAKK=23576,NPC_JANALAI=23578,NPC_HALAZZI=23577,NPC_MALACRASS=24239,
    NPC_ZULJIN=23863,NPC_HATCHLING=23598,TYPE_JANALAI=2,IN_PROGRESS=1,DIST_CALC_NONE=0,
    MAX_EFFECT_INDEX=3,SPELL_EFFECT_SCHOOL_DAMAGE=2,SPELL_EFFECT_APPLY_AURA=6,SPELL_AURA_PERIODIC_DAMAGE=3 };
struct Player;struct Creature;struct Group;struct PlayerbotAI;
namespace G3D {struct Vector3 {float x=0,y=0,z=0;};}
struct InstanceData {virtual ~InstanceData()=default;};
struct Store {
    std::map<ObjectGuid,Creature*> creatures;
    template<class T>auto begin(){return creatures.begin();}
    template<class T>auto end(){return creatures.end();}
};
struct Map {InstanceData* instance=nullptr;Store store;
    Store& GetObjectsStore(){return store;}InstanceData* GetInstanceData(){return instance;}};
struct Unit {
    virtual ~Unit()=default;
    uint32 entry=0;ObjectGuid guid=0;Map* map=nullptr;Unit* victim=nullptr;
    float x=-34.316f,y=1149.64f,z=19.155f,reach=1.5f,orientation=0;
    bool alive=true,world=true,combat=true;
    uint32 GetEntry()const{return entry;}uint32 GetGUIDLow()const{return uint32(guid);}
    ObjectGuid GetObjectGuid()const{return guid;}Unit* GetVictim()const{return victim;}
    float GetPositionX()const{return x;}float GetPositionY()const{return y;}float GetPositionZ()const{return z;}
    float GetOrientation()const{return orientation;}float GetAngle(Unit const* u)const{return std::atan2(u->y-y,u->x-x);}
    bool IsAlive()const{return alive;}bool IsInWorld()const{return world;}bool IsInCombat()const{return combat;}
    bool IsInMap(Unit const* u)const{return map==u->map;}Map* GetMap()const{return map;}
    uint32 GetMapId()const{return 568;}float GetCombatReach()const{return reach;}
    float GetCombinedCombatReach(Unit const* u,bool)const{return reach+u->reach;}
    float GetDistance(float a,float b,float c,int)const{return (x-a)*(x-a)+(y-b)*(y-b)+(z-c)*(z-c);}
    float GetDistance(Unit const* u)const{return std::sqrt(GetDistance(u->x,u->y,u->z,0));}
};
struct Creature:Unit{};
struct Player:Unit {
    Group* group=nullptr;uint32 cls=CLASS_PRIEST;int role=3;bool tank=false,los=true,casting=false;
    float groundOffset=0;
    Group* GetGroup()const{return group;}uint32 getClass()const{return cls;}
    bool CanAttack(Unit*)const{return true;}bool IsWithinLOS(float,float,float)const{return los;}
    void UpdateGroundPositionZ(float,float,float& v)const{v+=groundOffset;}
    bool IsNonMeleeSpellCasted(bool,bool,bool)const{return casting;}
};
struct GroupReference {Player* player=nullptr;GroupReference* following=nullptr;
    Player* getSource(){return player;}GroupReference* next(){return following;}};
struct Group {ObjectGuid leader=1;GroupReference* first=nullptr;
    GroupReference* GetFirstMember(){return first;}bool IsLeader(ObjectGuid g)const{return leader==g;}};
struct instance_zulaman:InstanceData {
    struct BearCharge {std::vector<G3D::Vector3> path;ObjectGuid target=0;};
    uint32 state=IN_PROGRESS,waves=1,south=0,north=0;
    uint32 GetData(uint32)const{return state;}uint32 GetJanalaiHatcherWaves()const{return waves;}
    uint32 GetJanalaiHatchedEggs(bool n)const{return n?north:south;}
    BearCharge GetBearCharge()const{return {};}bool HasAkilzonRain()const{return false;}
};
struct SpellTargetPosition {uint32 target_mapId=568;float target_X=-34.316f,target_Y=1149.64f,target_Z=19.155f;};
struct SpellMgr {SpellTargetPosition point;bool present=true;
    SpellTargetPosition const* GetSpellTargetPosition(uint32)const{return present?&point:nullptr;}}sSpellMgr;
struct SpellEntry {uint32 Id=43114,Effect[3]={6,0,0},EffectApplyAuraName[3]={3,0,0},EffectRadiusIndex[3]={15,0,0};};
struct SpellStore {SpellEntry row;bool present=true;
    template<class T>SpellEntry const* LookupEntry(uint32 id)const{return present&&id==row.Id?&row:nullptr;}}sSpellTemplate;
struct SpellRadiusEntry {float radius=3;};
struct RadiusStore {SpellRadiusEntry row;bool present=true;
    SpellRadiusEntry const* LookupEntry(uint32 id)const{return present&&id==15?&row:nullptr;}}sSpellRadiusStore;
float GetSpellRadius(SpellRadiusEntry const* r){return r->radius;}
struct PlayerbotAI {Player* bot=nullptr;bool resurrecting=false;
    Player* GetBot()const{return bot;}bool IsResurrectingPartyMember()const{return resurrecting;}
    static bool IsTank(Player* p){return p->tank;}};
namespace ai::dpsfsm {bool emergency=false;bool HasPendingEmergencyHeal(PlayerbotAI*){return emergency;}}
namespace ai::janalai {constexpr uint32 HatcherRight=23818,HatcherLeft=24504;
// @TACTICS@
}
namespace partypos {
enum {ROLE_TANK=1,ROLE_MELEE=2,ROLE_RANGED=3,ROLE_HEALER=4};
struct Slot {uint32 guid=0;int role=0;float x=0,y=0,z=0;};
bool hazardSafe=true;bool SafeFromHazards(Player*,float,float){return hazardSafe;}
int RoleOf(Player* p,Creature*){return p->tank?ROLE_TANK:p->role;}
}
namespace ai::nalorakk {bool SurgeReturning(Creature*){return false;}}
namespace ai::malacrass {bool Position(Player*,float&,float&,float&){return false;}}
namespace ai::encounterposition::mechanics {
// @FIGHT@
bool HalazziLashSlot(Player*,Creature*,partypos::Slot&){return false;}
bool ZuljinEagleSlot(Player*,Creature*,partypos::Slot&){return false;}
Player* AkilzonStormTarget(Creature*){return nullptr;}
bool AkilzonStormSeat(Player*,ZulAmanFight const&,partypos::Slot&,char const** =nullptr){return false;}
bool ActiveBearCharge(instance_zulaman::BearCharge const&){return false;}
float BearChargeDistance(instance_zulaman::BearCharge const&,float,float,G3D::Vector3* =nullptr,G3D::Vector3* =nullptr){return 100;}
// @POSITIONING@
}
namespace ai::encounterposition {
// @CAST@
}
struct Fixture {
    Map map;instance_zulaman instance;Group group;std::array<Player,10> players;
    std::array<GroupReference,10> refs;Creature boss,add,hatcher;std::array<Creature,4>walls;
    Fixture(std::array<uint32,10> classes={CLASS_WARRIOR,CLASS_PALADIN,CLASS_HUNTER,CLASS_MAGE,CLASS_WARLOCK,
        CLASS_ROGUE,CLASS_PRIEST,CLASS_PRIEST,CLASS_SHAMAN,CLASS_SHAMAN}) {
        sSpellMgr={};sSpellTemplate={};sSpellRadiusStore={};partypos::hazardSafe=true;ai::dpsfsm::emergency=false;
        map.instance=&instance;group.first=&refs[0];
        for(size_t i=0;i<players.size();++i){auto& p=players[i];p.map=&map;p.group=&group;p.guid=i+1;p.cls=classes[i];
            p.tank=i<2;p.role=p.cls==CLASS_ROGUE?partypos::ROLE_MELEE:partypos::ROLE_RANGED;
            if(i>=6){p.role=partypos::ROLE_HEALER;}refs[i]={&p,i+1<refs.size()?&refs[i+1]:nullptr};}
        boss.map=&map;boss.guid=100;boss.entry=NPC_JANALAI;boss.reach=3;boss.victim=&players[0];
        add.map=&map;add.guid=200;add.entry=NPC_HATCHLING;
        hatcher.map=&map;hatcher.guid=201;hatcher.entry=23818;
        map.store.creatures={{100,&boss},{200,&add},{201,&hatcher}};
        std::array<G3D::Vector3,4> positions{{{-33.8969f,1122.81f,18.7948f},{-53.6238f,1150.03f,18.7886f},
            {-33.4373f,1177.73f,18.7947f},{-10.2896f,1149.98f,18.7947f}}};
        for(size_t i=0;i<walls.size();++i){walls[i].map=&map;walls[i].guid=300+i;walls[i].entry=21252;
            walls[i].x=positions[i].x;walls[i].y=positions[i].y;walls[i].z=positions[i].z;map.store.creatures[300+i]=&walls[i];}
    }
    ai::encounterposition::mechanics::ZulAmanFight fight(){
        ai::encounterposition::mechanics::ZulAmanFight result;result.boss=&boss;result.instance=&instance;return result;}
    bool slot(size_t i,partypos::Slot& out){return ai::encounterposition::mechanics::ZulAmanSlot(&players[i],fight(),out);}
    void firstClear(bool livingHatcher=false){instance.south=20;add.alive=false;hatcher.alive=livingHatcher;}
};
unsigned checks=0;std::vector<std::string>failures;
void check(std::string const& name,bool value){++checks;if(!value)failures.push_back(name);}
bool near(float a,float b,float tolerance=.002f){return std::abs(a-b)<=tolerance;}
float angle(partypos::Slot const& p){float a=std::atan2(p.y-sSpellMgr.point.target_Y,p.x-sSpellMgr.point.target_X)*180/Pi;return a<0?a+360:a;}
float angleGap(float a,float b){return std::abs(std::remainder(a-b,360.0f));}
std::array<partypos::Slot,10> formation(Fixture& f,std::string const& label){
    std::array<partypos::Slot,10> slots{};bool assigned=true;
    for(size_t i=0;i<slots.size();++i){assigned&=f.slot(i,slots[i]);}check(label+" all ten assigned",assigned);
    if(!assigned)return slots;
    for(size_t i=0;i<slots.size();++i){check(label+" firewall endpoint "+std::to_string(i),ai::janalai::FirewallPointSafe(&f.players[i],slots[i].x,slots[i].y));
        for(size_t j=i+1;j<slots.size();++j)check(label+" independent rays "+std::to_string(i)+"/"+std::to_string(j),angleGap(angle(slots[i]),angle(slots[j]))>30.01f);}
    // Independent oracle: every orientation of a full 30-degree cone. Checking
    // all rays' angular boundaries as well as a sweep covers the extrema.
    std::vector<float> facings;for(int d=0;d<3600;++d)facings.push_back(float(d)/10);
    for(auto const& p:slots)for(float shift:{-15.0001f,-15.0f,-14.9999f,14.9999f,15.0f,15.0001f})facings.push_back(angle(p)+shift);
    unsigned maximum=0;for(float facing:facings){unsigned hits=0;for(auto const& p:slots)if(angleGap(angle(p),facing)<=15.0f)++hits;maximum=std::max(maximum,hits);}
    check(label+" arbitrary cone max one",maximum<=1);return slots;
}
int main(){
    namespace j=ai::janalai;namespace p=ai::encounterposition::mechanics;
    std::vector<std::array<uint32,10>> rosters{
        {1,2,3,8,9,4,5,5,7,7},{1,2,3,8,8,9,9,5,5,7},
        {1,2,8,9,4,4,5,5,7,7},{1,2,3,3,8,9,5,5,7,4}};
    for(size_t r=0;r<rosters.size();++r){Fixture f(rosters[r]);auto start=formation(f,"roster"+std::to_string(r)+" south");
        check("main tank reserves west",near(angle(start[0]),180));
        auto before=start;f.boss.x+=12;f.boss.y-=7;f.boss.orientation=2;f.boss.victim=&f.players[1];
        auto moved=formation(f,"roster"+std::to_string(r)+" moved boss");
        for(size_t i=0;i<moved.size();++i)check("boss position and victim cannot move slot",near(before[i].x,moved[i].x)&&near(before[i].y,moved[i].y));
        f.boss.x=sSpellMgr.point.target_X;f.boss.y=sSpellMgr.point.target_Y;
        f.firstClear();check("first clear changes formation before native summon",j::SecondFormation(&f.players[0])&&f.instance.waves==1);
        auto clear=formation(f,"roster"+std::to_string(r)+" first clear");
        check("collector recovery retains north ray",near(angle(clear[1]),108));
        check("collector recovery enters boss melee reach",std::hypot(clear[1].x-sSpellMgr.point.target_X,
            clear[1].y-sSpellMgr.point.target_Y)<f.players[1].GetCombinedCombatReach(&f.boss,true));
        float x=0,y=0,z=0;j::PickupPoint(&f.players[1],x,y,z);
        check("native wave one pickup remains south",y<sSpellMgr.point.target_Y&&f.instance.waves==1);
        f.instance.waves=2;formation(f,"roster"+std::to_string(r)+" second summon");
        j::PickupPoint(&f.players[1],x,y,z);check("native second pickup north",y>sSpellMgr.point.target_Y);
    }
    {Fixture f;f.firstClear(true);auto slots=formation(f,"first clear live hatcher");
     check("living hatcher keeps collector on native receiving ray",near(angle(slots[1]),252));
     f.hatcher.combat=false;slots=formation(f,"first clear moving noncombat hatcher");
     check("moving noncombat hatcher still prevents collector recovery",!j::CollectorRecovering(&f.players[1])&&near(angle(slots[1]),252));
     f.hatcher.world=false;check("hatcher absent from world permits recovery",j::CollectorRecovering(&f.players[1]));}
    {Fixture f;f.instance.south=20;f.add.y=sSpellMgr.point.target_Y-40;
     f.players[6].y=sSpellMgr.point.target_Y+20;
     check("live hatchling is over55 from northern healer but within60 of center",
         f.players[6].GetDistance(&f.add)>55 && f.add.GetDistance(sSpellMgr.point.target_X,
             sSpellMgr.point.target_Y,sSpellMgr.point.target_Z,DIST_CALC_NONE)<60*60);
     for(auto& member:f.players)check("remote live hatchling keeps one shared first formation guid"+
         std::to_string(member.guid),!j::SecondFormation(&member));
     f.add.alive=false;
     for(auto& member:f.players)check("last remote hatchling death advances all members together guid"+
         std::to_string(member.guid),j::SecondFormation(&member));
     check("shared clearance cannot increment native hatcher waves",f.instance.waves==1);}
    {Fixture f;partypos::Slot hunter,collector;check("hunter slot independent trap cooldown",f.slot(2,hunter));f.slot(1,collector);
     check("collector hunter keep distinct south rays",near(angle(collector),252)&&near(angle(hunter),282.5f));
     f.firstClear();check("hunter moves before native second wave",f.slot(2,hunter)&&near(angle(hunter),77.5f));}
    for(bool north:{false,true}){Fixture f;f.instance.waves=north?2:1;partypos::Slot collector;
     check("collector receives at active entrance",f.slot(1,collector));
     Creature const& wall=f.walls[north?2:0];
     float const clearance=std::hypot(collector.x-wall.x,collector.y-wall.y)
         -sSpellRadiusStore.row.radius-f.players[1].reach;
     check("collector about five yards clear of firewall",clearance>=4.5f&&clearance<=6.75f);
     check("collector stays on inner side of firewall",north?collector.y<wall.y:collector.y>wall.y);
     // Native hatcher waypoints identify the egg-side entrance's travel lane.
     float const laneX=north?-35.6575f:-35.2489f;
     check("entrance lane crosses consecration",std::abs(collector.x-laneX)<8.0f);
     partypos::Slot hunter;check("hunter receives at active entrance",f.slot(2,hunter));
     check("hunter stays beside the active entrance",std::abs(hunter.y-collector.y)<3.0f);
     check("entrance lane inside trap slow radius",std::abs(hunter.x-laneX)<10.0f);}
    {Fixture f;auto& caster=f.players[3];partypos::Slot seat;f.slot(3,seat);caster.casting=true;
     check("unarrived caster may interrupt",p::ZulAmanMayInterrupt(&caster,f.fight()));
     caster.x=seat.x;caster.y=seat.y;caster.z=seat.z;
     check("arrived caster preserves cast",!p::ZulAmanMayInterrupt(&caster,f.fight()));
     f.players[0].casting=f.players[1].casting=true;
     check("main tank cast cannot mechanic interrupt",!p::ZulAmanMayInterrupt(&f.players[0],f.fight()));
     check("collector cast cannot mechanic interrupt",!p::ZulAmanMayInterrupt(&f.players[1],f.fight()));
     PlayerbotAI aiObject;aiObject.bot=&f.players[1];check("ordinary slot cannot cancel collection cast",!ai::encounterposition::SlotMayInterruptCast(&aiObject));
     aiObject.bot=&caster;check("ordinary combat caster slot admission",ai::encounterposition::SlotMayInterruptCast(&aiObject));
     aiObject.resurrecting=true;check("resurrection preserved",!ai::encounterposition::SlotMayInterruptCast(&aiObject));
     aiObject.resurrecting=false;ai::dpsfsm::emergency=true;check("pending emergency heal preserved",!ai::encounterposition::SlotMayInterruptCast(&aiObject));}
    {Fixture f;auto& bot=f.players[3];
     check("all four native sources found before aura",j::Firewalls(&bot).size()==4);
     check("periodic firewall radius includes player reach and margin",near(j::FirewallRadius(&bot),6.5f));
     sSpellRadiusStore.row.radius=4;check("loaded radius affects clearance",near(j::FirewallRadius(&bot),7.5f));sSpellRadiusStore.row.radius=3;
     check("old west entry rejected",!j::FirewallPointSafe(&bot,-50.316f,1149.64f));
     float x,y,z;check("new entry inside safe rectangle",j::EntryPoint(&bot,x,y,z)&&j::FirewallPointSafe(&bot,x,y));
     auto bounds=j::FirewallBounds(&bot,j::Firewalls(&bot),j::FirewallRadius(&bot));
     check("rectangle exact west inner boundary",near(bounds.left,-53.6238f+6.5f));
     check("rectangle exact east inner boundary",near(bounds.right,-10.2896f-6.5f));
     check("rectangle exact south inner boundary",near(bounds.bottom,1122.81f+6.5f));
     check("rectangle exact north inner boundary",near(bounds.top,1177.73f-6.5f));
     using Path=std::vector<G3D::Vector3>;float cx=sSpellMgr.point.target_X,cy=sSpellMgr.point.target_Y;
     check("interior route accepted",j::FirewallPathSafe(&bot,Path{{cx,cy,19},{cx+3,cy+4,19}}));
     check("interior route cannot leave rectangle and return",!j::FirewallPathSafe(&bot,Path{{cx,cy,19},{-54,cy,19},{cx,cy+1,19}}));
     bot.x=-60;bot.y=cy;check("outside route crossing west damage circle rejected",!j::FirewallPathSafe(&bot,Path{{bot.x,bot.y,19},{cx,cy,19}}));
     bot.x=-54;bot.y=cy+12;check("late arrival outside rectangle moves inward through gap",j::FirewallPathSafe(&bot,Path{{bot.x,bot.y,19},{-45,cy+12,19},{cx,cy,19}}));
     check("late arrival cannot first move farther outside",!j::FirewallPathSafe(&bot,Path{{bot.x,bot.y,19},{-55,cy+12,19},{cx,cy,19}}));
     bot.x=f.walls[1].x+2;bot.y=f.walls[1].y;check("inside damage circle monotone exit accepted",j::FirewallPathSafe(&bot,Path{{bot.x,bot.y,19},{cx,cy,19}}));
     check("inside damage circle inward step rejected",!j::FirewallPathSafe(&bot,Path{{bot.x,bot.y,19},{bot.x-1,bot.y,19},{cx,cy,19}}));
     check("active empty path rejected",!j::FirewallPathSafe(&bot,Path{}));
     f.instance.state=0;check("inactive encounter does not seize route",j::FirewallPathSafe(&bot,Path{}));}
    std::cout<<"{\"checks\":"<<checks<<",\"failed\":"<<failures.size()<<",\"failures\":[";
    for(size_t i=0;i<failures.size();++i){if(i)std::cout<<',';std::cout<<'\"'<<failures[i]<<'\"';}
    std::cout<<"],\"scope\":\"production formation, complete dispatcher, cast admission, periodic firewall and paths; explicit world data\"}\n";
    return failures.empty()?0:1;
}
