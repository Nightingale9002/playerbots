#include <algorithm>
#include <array>
#include <cstdint>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>
using uint32=std::uint32_t;
using uint8=std::uint8_t;
enum { HIGHGUID_PLAYER=1, TYPEID_UNIT=3, TYPEID_PLAYER=4,
       CLASS_WARRIOR=1,CLASS_PALADIN=2,CLASS_HUNTER=3,CLASS_ROGUE=4,
       CLASS_PRIEST=5,CLASS_SHAMAN=7,CLASS_MAGE=8,CLASS_WARLOCK=9,CLASS_DRUID=11,
       BOT_ROLE_NONE=0,BOT_ROLE_TANK=1,BOT_ROLE_HEALER=2,
       CHAT_MSG_RAID=1,LANG_UNIVERSAL=0,CHAT_TAG_NONE=0,
       MSG_RAID_READY_CHECK=1,MSG_RAID_READY_CHECK_CONFIRM=2 };
#include "playerbot/EncounterGroupRuntime.h"
#include "playerbot/EncounterReadyPlan.h"
#define main LegacyPlanMain
#include "EncounterGroupPlanTest.cpp"
#undef main
struct ObjectGuid
{
    unsigned value=0;
    ObjectGuid()=default;
    explicit ObjectGuid(unsigned v):value(v){}
    ObjectGuid(int,unsigned v):value(v){}
    bool operator==(ObjectGuid b)const{return value==b.value;}
    bool operator!=(ObjectGuid b)const{return !(*this==b);}
    bool operator<(ObjectGuid b)const{return value<b.value;}
};
struct WorldPacket
{
    std::vector<unsigned> values;
    std::string text;
    WorldPacket()=default;
    WorldPacket(int,int=0){}
    bool empty()const{return values.empty();}
    WorldPacket& operator<<(ObjectGuid v){values.push_back(v.value);return *this;}
    WorldPacket& operator<<(uint8 v){values.push_back(v);return *this;}
    WorldPacket& operator>>(uint8& v){v=values.front();return *this;}
};
struct Group;struct Map;struct Player;struct PlayerbotAI;struct WorldSession;
struct Unit
{
    Map* map=nullptr;
    unsigned guid=0,entry=0;
    bool alive=true,world=true,combat=false,boss=true,near=true;
    virtual ~Unit()=default;
    bool IsAlive()const{return alive;}
    bool IsInWorld()const{return world;}
    bool IsInCombat()const{return combat;}
    bool IsInMap(Unit const* p)const{return map==p->map;}
    unsigned GetEntry()const{return entry;}
    ObjectGuid GetObjectGuid()const{return ObjectGuid(guid);}
    virtual int GetTypeId()const{return TYPEID_UNIT;}
};
struct Creature:Unit
{
    std::string name="Boss";
    char const* GetName()const{return name.c_str();}
};
struct PlayerbotAI
{
    Player* player=nullptr;
    bool human=false;
    Unit* pending=nullptr;
    bool IsRealPlayer()const{return human;}
    static bool IsTank(Player*);
    static bool IsHeal(Player*);
};
enum Role {Damage,Tank};
struct SpecInfo {std::string key;unsigned classId=8;uint8 talentTab=2;Role role=Damage;};
using BotSpecialization=SpecInfo;
struct Player:Unit
{
    unsigned klass=1,subgroup=0,roles=0;
    bool teleported=false,online=true;
    Group* group=nullptr;
    PlayerbotAI* ai=nullptr;
    WorldSession* session=nullptr;
    ObjectGuid selected;
    std::array<int,3> talents{{0,0,61}};
    std::set<unsigned> spells;
    SpecInfo spec{"test"};
    unsigned gearCalls=0;uint8 gearTab=2;bool gearFailure=false;
    std::string name;
    bool IsBeingTeleported()const{return teleported;}
    bool IsGameMaster()const{return false;}
    PlayerbotAI* GetPlayerbotAI()const{return ai;}
    Group* GetGroup()const{return group;}
    Map* GetMap()const{return map;}
    unsigned GetMapId()const;
    unsigned GetInstanceId()const;
    unsigned GetGUIDLow()const{return guid;}
    unsigned getClass()const{return klass;}
    bool HasSpell(unsigned s)const{return spells.count(s);}
    WorldSession* GetSession()const{return online?session:nullptr;}
    char const* GetName()const{return name.c_str();}
    ObjectGuid GetSelectionGuid()const{return selected;}
    bool IsWithinDistInMap(Unit* target,float)const{return IsInMap(target)&&target->near;}
    int GetTypeId()const override{return TYPEID_PLAYER;}
};
bool PlayerbotAI::IsTank(Player* p){return p->roles&BOT_ROLE_TANK;}
bool PlayerbotAI::IsHeal(Player* p){return p->roles&BOT_ROLE_HEALER;}
struct GroupReference
{
    Player* player=nullptr;
    GroupReference* following=nullptr;
    Player* getSource(){return player;}
    GroupReference* next(){return following;}
};
struct Group
{
    struct Slot {ObjectGuid guid;};
    unsigned id=1,leader=0,assistant=0,confirms=0,offline=0;
    std::vector<Slot> slots;
    std::vector<GroupReference> refs;
    std::vector<std::string> messages;
    unsigned GetId()const{return id;}
    bool IsRaidGroup()const{return true;}
    bool IsLeader(ObjectGuid guid)const{return guid.value==leader;}
    bool IsAssistant(ObjectGuid guid)const{return guid.value==assistant;}
    unsigned GetMembersCount()const{return slots.size();}
    unsigned GetMemberGroup(ObjectGuid guid)const;
    std::vector<Slot> const& GetMemberSlots()const{return slots;}
    GroupReference* GetFirstMember(){return refs.empty()?nullptr:&refs.front();}
    void BroadcastPacket(WorldPacket const& p,bool,int=-1){if(!p.text.empty())messages.push_back(p.text);}
    void BroadcastReadyCheck(WorldPacket const&){++confirms;}
    void OfflineReadyCheck(){++offline;}
};
struct Map
{
    unsigned id=565,instance=1;
    std::map<unsigned,Player*> players;
    struct Objects
    {
        std::map<unsigned,Creature*> creatures;
        template<class T> auto begin(){return creatures.begin();}
        template<class T> auto end(){return creatures.end();}
    } store;
    Player* GetPlayer(ObjectGuid guid){auto p=players.find(guid.value);return p==players.end()?nullptr:p->second;}
    Creature* GetCreature(ObjectGuid guid){auto p=store.creatures.find(guid.value);return p==store.creatures.end()?nullptr:p->second;}
    Objects& GetObjectsStore(){return store;}
};
unsigned Player::GetMapId()const{return map->id;}
unsigned Player::GetInstanceId()const{return map->instance;}
unsigned Group::GetMemberGroup(ObjectGuid guid)const
{for(auto const& ref:refs)if(ref.player->guid==guid.value)return ref.player->subgroup;return 0;}
struct WorldSession
{
    Player* player=nullptr;
    Player* GetPlayer(){return player;}
    void HandleRaidReadyCheckOpcode(WorldPacket&);
};
struct WorldTimer
{
    static uint32 now;
    static uint32 getMSTime(){return now;}
    static uint32 getMSTimeDiff(uint32 old,uint32 current){return current-old;}
};
uint32 WorldTimer::now=100;
struct AiFactory
{
    static unsigned GetPlayerRoles(Player* p){return p->roles;}
    static std::map<unsigned,int> GetPlayerSpecTabs(Player* p)
    {return {{0,p->talents[0]},{1,p->talents[1]},{2,p->talents[2]}};}
    static int GetPlayerSpecTab(Player* p)
    {return int(std::distance(p->talents.begin(),std::max_element(p->talents.begin(),p->talents.end())));}
};
namespace playerbot
{
    SpecInfo* PlayerSpecialization(Player* p){return &p->spec;}
    SpecInfo* GearSpecialization(Player* p){return &p->spec;}
    uint8 FixedBotGearPhase(Player*){return 0;}
    bool UpdateFixedBotGear(Player*,std::string&);
}
struct ChatHandler
{
    static void BuildChatPacket(WorldPacket& p,int,char const* text,int,int,ObjectGuid,char const*){p.text=text;}
};
struct PullStrategy
{
    Unit* target;
    static PullStrategy* Get(PlayerbotAI* ai)
    {static PullStrategy out;if(!ai->pending)return nullptr;out.target=ai->pending;return &out;}
    bool IsPullPendingToStart()const{return target!=nullptr;}
    Unit* GetTarget()const{return target;}
};
namespace partypos
{
    enum {ROLE_TANK=0,ROLE_MELEE=1,ROLE_MID=2,ROLE_RANGED=3,ROLE_HEALER=4,ROLE_NONE=6};
    void EnsureRegisteredBosses(){}
    bool IsBossLike(Unit* u){return u->boss;}
    bool EngagedByParty(Player*,Unit* u){return u->combat&&u->alive;}
}
namespace ai::spread
{
    unsigned resets=0;
    void Profiles(){ReplaceEncounterGroups({{{565,18831},MaulgarSpecs()}});}
    void ResetPlan(Player*){++resets;}
}
namespace ai::gruul
{
    bool formationReady=true;
    bool FormationReady(Player*){return formationReady;}
    void Bind(Player*,Unit*,ai::encountergroup::ReadyDuties const&,
        std::vector<ai::encountergroup::ReadyMember> const&,std::uint64_t){}
}
namespace ai::encountergroup
{
    using Key=std::tuple<uint32,uint32,uint32>;
    std::mutex mutex;
    std::map<Key,int> states;
    @STATE@
    std::map<Key,ReadyState> readyStates;
    std::uint64_t readyGeneration=0;
    @READY@
}
namespace partypos { @ROLE@ }
namespace playerbot {
@EQUIPMENT@
// Inventory transactions are a double; select the actual production loadout
// from the ready snapshot and assert that no ready-state lock is held.
bool UpdateFixedBotGear(Player* p,std::string& error) {
    ++p->gearCalls;
    if(!ai::encountergroup::mutex.try_lock())throw std::runtime_error("gear refresh holds ready mutex");
    ai::encountergroup::mutex.unlock();
    if(p->gearFailure){error="test gear transaction rejected";return false;}
    auto profile=p->spec;profile.classId=p->klass;
    p->gearTab=FixedEquipmentTab(p,profile);return true;
}
}
@NATIVE@

namespace readytest
{
    using namespace ai::encountergroup;
    unsigned cases=0,assertions=0;
    void Need(bool condition,char const* message)
    {++assertions;if(!condition)throw std::runtime_error(message);}
    template<class F>void Run(char const* name,F f)
    {++cases;std::cout<<"RUN "<<name<<'\n';f();}
    std::vector<ReadyMember> Roster()
    {
        std::vector<ReadyMember> out;
        for(auto const& m:MaulgarRoster())
        {ReadyMember r;r.member=m;r.subgroup=(m.guid-1)/5;r.specialization="test";r.talents={0,0,61};
            if(m.classId==3)r.abilities|=ReadyMisdirection;
            if(m.classId==8)r.abilities|=ReadySpellsteal;
            out.push_back(r);}
        return out;
    }
    struct World
    {
        Map map;
        Group group;
        std::vector<std::unique_ptr<Player>> players;
        std::vector<std::unique_ptr<PlayerbotAI>> ais;
        std::vector<std::unique_ptr<WorldSession>> sessions;
        std::vector<std::unique_ptr<Creature>> bosses;
        explicit World(bool ten=false)
        {
            readyStates.clear();states.clear();ai::gruul::formationReady=true;
            map.id=ten?532:565;
            auto roster=Roster();
            if(ten)roster.resize(10);
            for(auto const& r:roster)
            {
                auto p=std::make_unique<Player>();p->guid=r.member.guid;p->klass=r.member.classId;
                p->map=&map;p->group=&group;p->subgroup=r.subgroup;p->name="Member"+std::to_string(p->guid);
                p->talents=r.talents;p->roles=(r.member.tank?BOT_ROLE_TANK:0)|(r.member.healer?BOT_ROLE_HEALER:0);
                if(r.abilities&ReadyMisdirection)p->spells.insert(34477);
                if(r.abilities&ReadySpellsteal)p->spells.insert(30449);
                auto a=std::make_unique<PlayerbotAI>();a->player=p.get();p->ai=a.get();
                auto s=std::make_unique<WorldSession>();s->player=p.get();p->session=s.get();
                map.players[p->guid]=p.get();group.slots.push_back({p->GetObjectGuid()});
                group.refs.push_back({p.get()});players.push_back(std::move(p));ais.push_back(std::move(a));sessions.push_back(std::move(s));
            }
            for(unsigned i=1;i<group.refs.size();++i)group.refs[i-1].following=&group.refs[i];
            group.leader=10;players[9]->ai->human=true;
            for(unsigned entry:ten?std::vector<unsigned>{15550}:std::vector<unsigned>{18831,18832,18834,18835,18836})
            {auto b=std::make_unique<Creature>();b->map=&map;b->entry=entry;b->guid=100000+entry;
                b->name="Boss"+std::to_string(entry);map.store.creatures[b->guid]=b.get();bosses.push_back(std::move(b));}
            Leader()->selected=bosses.front()->GetObjectGuid();
        }
        Player* Leader(){return players[9].get();}
        Creature* Boss(){return bosses.front().get();}
        void Request(){WorldPacket p;Leader()->session->HandleRaidReadyCheckOpcode(p);}
        void Answer(Player* p){WorldPacket a;a<<uint8(1);p->session->HandleRaidReadyCheckOpcode(a);}
        std::uint64_t Version(){return readyStates.at(Scope(Leader())).generation;}
        bool Locked(){Plan p;WorldTimer::now+=300;return ReadyPlan(Leader(),p);}
        bool Says(std::string const& text)
        {return std::any_of(group.messages.begin(),group.messages.end(),[&](auto const& s){return s.find(text)!=std::string::npos;});}
    };
}

int main()
{
    using namespace readytest;
    try
    {
        Run("existing tactical plan regression",[]{Need(LegacyPlanMain()==0,"existing production plan cases");});
        Run("25 bot roles and MD",[]{auto d=BuildReadyDuties(MaulgarSpecs(),Roster());
            Need(d.plan.valid&&d.plan.membership.size()==25&&d.misdirection.size()==3&&d.automatic,"complete 25 plan");
            Need(d.plan.owners.at(18836)==25&&d.plan.coOwners.at(18835).size()==2,"bear and two ranged tanks");});
        Run("arbitrary human count",[]{for(unsigned count=1;count<=25;++count){auto r=Roster();
            for(unsigned i=0;i<count;++i)r[i].human=true;
            auto d=BuildReadyDuties(MaulgarSpecs(),r);Need(d.plan.valid&&d.plan.membership.size()==25,"mixed human count");}});
        Run("bot fixed seats before humans",[]{auto r=Roster();r[3].human=true;r[7].human=true;
            auto d=BuildReadyDuties(MaulgarSpecs(),r);Need(d.plan.valid,"mixed plan");
            Need(d.plan.owners.at(18832)==21&&!d.plan.coOwners.at(18835).count(8),"reserve bots first");});
        Run("cat and optional ranged replacements",[]{auto r=Roster();r[14].member.classId=11;
            auto d=BuildReadyDuties(MaulgarSpecs(),r);Need(d.plan.valid,"cat accepted as damage");
            r[14].member.classId=8;Need(BuildReadyDuties(MaulgarSpecs(),r).plan.valid,"melee replaced by mage accepted");});
        Run("extra hunter",[]{auto r=Roster();r[14].member.classId=3;r[14].abilities=ReadyMisdirection;
            auto d=BuildReadyDuties(MaulgarSpecs(),r);Need(d.plan.valid&&d.misdirection.size()==3,"extra hunter does not reject");});
        Run("actual capability shortages",[]{for(unsigned ability:{unsigned(ReadyMisdirection),unsigned(ReadySpellsteal)}){
            auto r=Roster();for(auto& m:r)m.abilities&=~ability;auto d=BuildReadyDuties(MaulgarSpecs(),r);
            Need(!d.plan.valid&&!d.error.empty(),"missing native ability rejected");}
            auto r=Roster();r[24].member.tank=false;Need(!BuildReadyDuties(MaulgarSpecs(),r).plan.valid,"missing bear");});
        Run("human patients remain in plan",[]{auto r=Roster();r[0].human=true;
            auto d=BuildReadyDuties(MaulgarSpecs(),r);Need(d.plan.valid,"human tank");
            unsigned patient=1,g=d.plan.membership.at(patient);
            bool found=false;for(unsigned healer:d.plan.healers)if(d.plan.membership.at(healer)==g)
            {found=true;Need(ai::encountergroup::AllowsHealing(d.plan,healer,patient),"assigned human patient healable");}
            Need(found,"tank has healers");});
        Run("native request freezes once; answers do not reassign",[]{World w;w.Request();Need(w.Locked(),"ready request locks");
            auto v=w.Version();auto count=w.group.messages.size();for(auto const& p:w.players)w.Answer(p.get());
            Need(w.Version()==v&&w.group.messages.size()==count&&w.group.confirms==25,"answers only confirm");
            Need(w.Says("职责已锁定")&&w.Says("误导给")&&w.Says("法师坦时刻满血"),"raid duties published");});
        Run("unauthorized request ignored",[]{World w;WorldPacket p;w.players[0]->session->HandleRaidReadyCheckOpcode(p);
            Need(readyStates.empty()&&w.group.messages.empty(),"only native leader or assistant");});
        Run("assistant can freeze",[]{World w;w.group.assistant=10;w.group.leader=1;w.Request();Need(w.Locked(),"assistant request");});
        Run("offline member produces red readiness",[]{World w;w.players[2]->online=false;w.Request();
            Need(!w.Locked()&&!ReadyForCheck(w.players[0].get())&&w.Says("全体团员须在线"),"missing member is not green");});
        Run("roster edits expire and next ready regenerates",[]{World w;w.Request();auto v=w.Version();
            w.players[14]->klass=8;Need(!w.Locked(),"old composition rejected");w.Request();
            Need(w.Locked()&&w.Version()>v,"new roster assigned");});
        Run("subgroup and talent changes expire",[]{for(bool talent:{false,true}){World w;w.Request();
            if(talent)w.players[0]->talents={31,0,30};else w.players[0]->subgroup=4;
            Need(!w.Locked(),"structural edit invalidates");}});
        Run("stance and form changes retain duties",[]{World w;w.Request();Plan before;ReadyPlan(w.Leader(),before);
            w.players[24]->roles=0;Need(w.Locked(),"form does not invalidate");Plan after;ReadyPlan(w.Leader(),after);
            Need(before.owners==after.owners,"ownership stable");});
        Run("dead or replaced bound Boss invalidates",[]{for(bool dead:{false,true}){World w;w.Request();
            if(dead)w.Boss()->alive=false;else w.map.store.creatures.erase(w.Boss()->guid);
            Need(!w.Locked(),"bound actor cannot be inherited");}});
        Run("combat ready does not change current duties",[]{World w;w.Request();auto v=w.Version();
            auto calls=w.players[0]->gearCalls;
            w.players[0]->combat=true;w.Request();Need(w.Version()==v&&w.Says("战斗中保持"),"no combat reassignment");
            Need(w.players[0]->gearCalls==calls,"no combat equipment change");});
        Run("each ready request refreshes bot gear after locked duties",[]{World w;w.Request();
            Plan plan;Need(ReadyPlan(w.Leader(),plan),"new duties are available to gear selector");
            unsigned mage=plan.owners.at(18832);
            Need(w.map.players.at(mage)->gearTab==3,"Krosh tank uses locked stamina equipment");
            for(auto const& p:w.players)Need(p->gearCalls==(p.get()==w.Leader()?0u:1u),"all bots refreshed once and human skipped");
            w.Request();Need(w.map.players.at(mage)->gearCalls==2,"unchanged duties still refresh equipment");
            w.Answer(w.players[0].get());Need(w.map.players.at(mage)->gearCalls==2,"bot answers do not repeat refresh");});
        Run("next Boss ready restores prior mage tank equipment",[]{World w;w.Request();Plan plan;ReadyPlan(w.Leader(),plan);
            Player* mage=w.map.players.at(plan.owners.at(18832));Need(mage->gearTab==3,"starts with stamina set");
            for(auto& p:w.players)if(!(p->roles&(BOT_ROLE_TANK|BOT_ROLE_HEALER)))p->klass=8;
            w.Boss()->entry=19044;w.Request();Need(ReadyPlan(w.Leader(),plan)&&plan.owners.count(19044),"new Gruul duties locked");
            Need(mage->gearTab==2&&mage->gearCalls==2,"next ready restores normal set without changing talents");});
        Run("ordinary raid ready also refreshes gear",[]{World w;w.Request();Plan plan;ReadyPlan(w.Leader(),plan);
            Player* mage=w.map.players.at(plan.owners.at(18832));w.map.id=530;w.Request();
            Need(mage->gearCalls==2&&mage->gearTab==2,"raid without duty planner uses normal loadout");});
        Run("equipment rejection is reported and other bots still refresh",[]{World w;w.players[0]->gearFailure=true;w.Request();
            Need(w.Says("换装未完成")&&w.Says("test gear transaction rejected"),"transaction error is visible");
            Need(w.players[1]->gearCalls==1,"remaining bots still refresh");});
        Run("10 no ready retains dynamic roles",[]{World w(true);Need(ReadyPullAllowed(w.Leader(),w.Boss()),"legacy auto pull allowed");
            Need(partypos::RoleOf(w.players[0].get(),w.Boss())==partypos::ROLE_TANK,"existing role detection");
            Need(ReadyForCheck(w.Leader()),"unbound checks keep legacy checks");});
        Run("10 locks and publishes tank healer damage",[]{World w(true);w.Request();Need(w.Locked(),"ten locks");
            Plan p;ReadyPlan(w.Leader(),p);Need(p.membership.size()==10&&p.healers.size()==5,"all ten roles retained");
            Need(w.Says("治疗，主刷")&&w.Says("输出：")&&w.Says("Boss15550"),"ten raid announcement");});
        Run("10 bot tank preferred over human",[]{auto r=Roster();r.resize(10);r[0].human=true;
            r[9].member.tank=true;ai::spread::EncounterGroupSpec s;s.map=532;s.encounterEntry=15550;s.targets={15550};
            auto d=BuildTenReadyDuties(s,r);Need(d.plan.valid&&d.plan.owners.at(15550)==10,"bot main tank fixed first");});
        Run("10 frozen roles survive temporary form",[]{World w(true);w.Request();auto* tank=w.players[0].get();tank->roles=0;
            WorldTimer::now+=300;Need(partypos::RoleOf(tank,w.Boss())==partypos::ROLE_TANK,"ready role remains tank");});
        Run("10 precombat respec blocks pull",[]{World w(true);w.Request();w.players[0]->talents={61,0,0};WorldTimer::now+=300;
            Need(!ReadyPullAllowed(w.Leader(),w.Boss())&&!ReadyForCheck(w.Leader()),"stale ten pull not admitted");});
        Run("10 completed pull needs fresh ready",[]{World w(true);w.Request();w.Boss()->combat=true;Need(w.Locked(),"live pull valid");
            w.players[2]->alive=false;Need(w.Locked(),"combat death does not rearrange");
            w.Boss()->combat=false;Need(!w.Locked(),"wipe invalidates ready");w.players[2]->alive=true;w.Request();Need(w.Locked(),"next ready restores");});
        Run("10 unique nearby Boss recognized",[]{World w(true);w.Leader()->selected={};w.Request();Need(w.Locked(),"unique auto identification");});
        Run("10 ambiguous Boss must be selected",[]{World w(true);w.Leader()->selected={};Creature other;
            other.map=&w.map;other.guid=999;other.entry=16152;w.map.store.creatures[999]=&other;w.Request();
            Need(!w.Locked()&&!ReadyForCheck(w.Leader())&&!ReadyPullAllowed(w.Leader(),w.Boss()),"ambiguity blocks ready and pull");});
        Run("10 pending explicit pull target recognized",[]{World w(true);w.Leader()->selected={};w.Boss()->near=false;
            w.players[0]->ai->pending=w.Boss();w.Request();Need(w.Locked(),"reuse pending target");});
        Run("10 absent tank or healer reports gap",[]{for(bool tank:{false,true}){World w(true);
            for(auto const& p:w.players)p->roles&=~(tank?BOT_ROLE_TANK:BOT_ROLE_HEALER);
            w.Request();Need(!w.Locked()&&w.Says("缺少本次Boss的坦克或治疗"),"actual ten gap");}});
        Run("10 duplicate member rejected",[]{auto r=Roster();r.resize(10);r[9].member.guid=r[0].member.guid;
            ai::spread::EncounterGroupSpec s;s.map=532;s.encounterEntry=15550;s.targets={15550};
            Need(!BuildTenReadyDuties(s,r).plan.valid,"duplicate GUID rejected");});
        Run("10 another Boss retains automatic detection",[]{World w(true);w.Request();Creature other;
            other.map=&w.map;other.guid=999;other.entry=16152;Need(ReadyPullAllowed(w.Leader(),&other),"next unbound Boss auto path");});
        Run("scope does not leak to another instance",[]{World w(true);w.Request();w.map.instance=2;
            Need(!w.Locked()&&ReadyPullAllowed(w.Leader(),w.Boss()),"instance isolation");});
        Run("25 Gruul uses independent duties and binds native actor",[]{World w;
            for(auto& p:w.players)if(!(p->roles&(BOT_ROLE_TANK|BOT_ROLE_HEALER)))p->klass=8;
            w.Boss()->entry=19044;w.Leader()->selected=w.Boss()->GetObjectGuid();w.Request();
            Plan plan;Need(ReadyPlan(w.Leader(),plan),"Gruul ready snapshot");
            Need(plan.owners.count(19044)&&!plan.owners.count(18832),"no council duties");
            Need(plan.coOwners.at(19044).size()>=2,"two physical tanks");
            ai::gruul::formationReady=false;
            Need(!ReadyPullAllowed(w.Leader(),w.Boss()),"incomplete Gruul board blocks pull with valid duties");
            ai::gruul::formationReady=true;
            Need(ReadyPullAllowed(w.Leader(),w.Boss()),"complete Gruul board permits pull with valid duties");
            Need(w.Says("痛苦打击"),"published actual duties");});
        Run("25 Gruul prioritizes two bear bots and preserves published support",[]{auto roster=Roster();for(auto& m:roster)if(GruulInnerRole(m)&&!m.member.tank)m.member.classId=8;
            std::set<unsigned> bears;
            unsigned reserve=0;
            for(auto& m:roster)if(m.member.tank){
                if(m.member.classId==1)m.member.classId=11;
                if(m.member.classId==11)bears.insert(m.member.guid);
                if(m.member.classId==2)reserve=m.member.guid;
            }
            auto d=BuildGruulReadyDuties(roster);Need(d.plan.valid&&bears.size()==2,"dual bear roster accepted");
            Need(d.gruulTanks[0]==*bears.begin()&&d.gruulTanks[1]==*bears.rbegin(),"two bears own main and Hurtful Strike");
            Need(d.gruulTanks[2]==reserve&&d.plan.owners.at(19044)==d.gruulTanks[0],"paladin reserve and central carry owner");
            Need(d.gruulFormationSector.size()==25,"all 25 formation members frozen");
            std::array<unsigned,5> sectorPopulation{},sectorHealing{};
            unsigned occupied=0;for(unsigned guid:d.gruulInnerSlots)occupied+=guid!=0;
            Need(occupied==3,"three tanks occupy five-slot capacity");
            for(auto const& m:roster){unsigned sector=d.gruulFormationSector.at(m.member.guid);Need(sector<5,"valid sector");++sectorPopulation[sector];sectorHealing[sector]+=m.member.healer;}
            for(unsigned n:sectorPopulation)Need(n==5,"five members per combat party");
            for(unsigned n:sectorHealing)Need(n>0,"each combat party has healing");
            std::map<unsigned,unsigned> patients,receivers;
            for(auto const& p:d.gruulHealers)++patients[p.second];
            for(auto const& p:d.misdirection)++receivers[p.second];
            Need(patients[d.gruulTanks[0]]==2&&patients[d.gruulTanks[1]]==2,"two dedicated healers per bear");
            Need(receivers[d.gruulTanks[0]]&&receivers[d.gruulTanks[1]],"both bear receivers published");
            Need(BuildReadyDuties(MaulgarSpecs(),roster).plan.valid,"new preset still fills council duties");});
        Run("25 Gruul bear preference retains mixed tanks and bot fixed seats",[]{auto roster=Roster();for(auto& m:roster)if(GruulInnerRole(m)&&!m.member.tank)m.member.classId=8;
            auto d=BuildGruulReadyDuties(roster);Need(d.plan.valid,"mixed tanks remain supported");
            auto bear=std::find_if(roster.begin(),roster.end(),[](auto const& m){return m.member.tank&&m.member.classId==11;});
            Need(d.gruulTanks[0]==bear->member.guid,"existing bear becomes main");
            bear->human=true;d=BuildGruulReadyDuties(roster);
            Need(d.plan.valid&&d.gruulTanks[0]!=bear->member.guid&&d.gruulTanks[1]!=bear->member.guid,"bot tanks keep fixed seats before human bear");});
        Run("25 Gruul accepts optional DPS specs but rejects missing tanks",[]{auto roster=Roster();for(auto& m:roster)if(GruulInnerRole(m)&&!m.member.tank)m.member.classId=8;
            for(auto& m:roster)if(!m.member.tank&&!m.member.healer&&m.member.classId==8){m.member.classId=11;break;}
            auto plan=BuildGruulReadyDuties(roster);Need(plan.plan.valid,"cat/ranged substitutions accepted");
            for(auto& m:roster)m.member.tank=false;
            Need(!BuildGruulReadyDuties(roster).plan.valid,"missing both tanks rejected");});
        Run("25 Gruul rejects a sixth melee slot",[]{auto roster=Roster();
            for(auto& m:roster)if(!m.member.tank&&!m.member.healer)m.member.classId=1;
            auto d=BuildGruulReadyDuties(roster);Need(!d.plan.valid && !d.error.empty(),"five-slot capacity enforced before pull");});
        std::cout<<"PASS "<<cases<<" ready-check cases; "<<assertions<<" assertions\n";
        return 0;
    }
    catch(std::exception const& e){std::cerr<<"FAILED case "<<cases<<": "<<e.what()<<'\n';return 1;}
}
