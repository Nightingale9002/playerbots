// Native interfaces are explicit doubles. Successful admission is not a hit,
// damage, threat gain, aura application, or an executed melee swing.
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>
using uint32 = uint32_t;
enum {CLASS_WARRIOR=1, CLASS_MAGE=8, TRIGGERED_NONE=0, UNIT_STAT_CHASE=1,
    UNIT_STAT_FOLLOW=2, UNIT_STAT_CHASE_MOVE=4, UNIT_STAT_FOLLOW_MOVE=8,
    UNIT_STAND_STATE_STAND=0};
enum SpellCastResult {SPELL_CAST_OK, SPELL_FAILED_DONT_REPORT,
    SPELL_FAILED_TARGET_FRIENDLY, SPELL_FAILED_TARGET_ENEMY,
    SPELL_FAILED_NO_POWER, SPELL_FAILED_OUT_OF_RANGE,
    SPELL_FAILED_LINE_OF_SIGHT, SPELL_FAILED_NOT_READY,
    SPELL_FAILED_IMMUNE, SPELL_FAILED_BAD_TARGETS,
    SPELL_FAILED_CASTER_AURASTATE};
struct SpellEntry {
    uint32 Id=0, first=0, category=133, castMs=0, cooldownMs=0;
    int cost=100;
    bool channel=false, nextSwing=false, needsProc=false;
};
std::map<uint32, SpellEntry> spells;
std::map<std::string, uint32> ids;
std::set<uint32> strategyDenied;
constexpr unsigned EFFECT_MASK_ALL=7;
uint32 nowMs=100050;
time_t deterministicTime(time_t* result) {
    time_t value=nowMs/1000;
    if (result) *result=value;
    return value;
}
#define time deterministicTime
struct Unit {virtual ~Unit()=default;};
struct Motion {void Clear(bool){}};
struct Player:Unit {
    int cls=CLASS_WARRIOR, rage=1000;
    bool tank=true, proc=false, issued=false;
    uint32 gcdUntil=0;
    std::map<uint32, uint32> cooldownUntil;
    Motion motion;
    bool HasSpell(uint32 id) const {return spells.count(id);}
    bool IsSpellReady(uint32 id) const {
        auto it=cooldownUntil.find(id);
        return HasSpell(id) && (it==cooldownUntil.end() || nowMs>=it->second);
    }
    bool HasGCD(SpellEntry const* info) const {
        return (!info || info->category==133) && nowMs<gcdUntil;
    }
    int getClass() const {return cls;}
    char const* GetName() const {return "fixture";}
    uint32 GetObjectGuid() const {return 1;}
    Motion* GetMotionMaster(){return &motion;}
    void clearUnitState(uint32){}
    bool IsStandState() const {return true;}
    void SetStandState(int){}
    bool IsFalling() const {return false;}
    float GetPositionX() const {return 0;}
    float GetPositionY() const {return 0;}
    float GetPositionZ() const {return 0;}
};
struct Event {uint32 at, id; std::string phase; SpellCastResult result;};
std::vector<Event> events;
SpellCastResult forcedPreflight=SPELL_CAST_OK, forcedEmission=SPELL_CAST_OK;
struct PlayerbotAI {
    Player* bot;
    bool SkillIssuedThisTick() const {return bot->issued;}
    bool CanCastSpell(uint32 id, Unit*, int, bool, void*, bool, bool, bool, SpellCastResult* result) {
        auto const& entry=spells.at(id);
        // Same native boundary split: IsSpellReady does not query the ordinary
        // StartRecoveryCategory GCD; strict CheckCast queries HasGCD separately.
        *result=!bot->IsSpellReady(id) || bot->HasGCD(&entry) ? SPELL_FAILED_NOT_READY
            : entry.needsProc && !bot->proc ? SPELL_FAILED_CASTER_AURASTATE
            : bot->rage<entry.cost ? SPELL_FAILED_NO_POWER : forcedPreflight;
        events.push_back({nowMs,id,"preflight",*result});
        return *result==SPELL_CAST_OK;
    }
    bool CastSpell(uint32, Unit*) {return false;}
    void StopMoving(){}
    bool IsJumping() const {return false;}
    static bool IsTank(Player* player){return player->tank;}
    static void RecordSpellCast(uint32,uint32){}
};
struct Snapshot {Player* bot; Unit* target; bool aoeLayer=false; void* damageSpellFailures=nullptr;};
struct BotMem {
    uint32 curatorBurstLogAt=0, lastCastId=0;
    int castCount=0, tankThreatSequence=0;
    bool tankMovingInstants=false, castThisTick=false;
    std::map<uint32,time_t> failUntil,lastOk;
};
struct Facade {
    SpellEntry const* LookupSpellInfo(uint32 id) const {
        auto it=spells.find(id);return it==spells.end()?nullptr:&it->second;
    }
}sServerFacade;
struct SpellMgr {uint32 GetFirstSpellInChain(uint32 id) const {return spells.at(id).first;}}sSpellMgr;
struct Log {template<class...T>void outError(char const*,T...){}}sLog;
struct WorldTimer {static uint32 getMSTime(){return nowMs;}
    static uint32 getMSTimeDiff(uint32 from,uint32 to){return to-from;}};
uint32 SpellId(PlayerbotAI*,Player*,BotMem*,char const* name,bool=true){
    auto it=ids.find(name);return it==ids.end()?0:it->second;
}
bool EncounterBurstHeld(BotMem*,Snapshot&,char const*){return false;}
bool TankMovingSpellAllowed(Player*,SpellEntry const*){return true;}
bool PrepareHealingChannel(PlayerbotAI*,BotMem*,Snapshot&,uint32,bool& acted){acted=false;return true;}
bool MageAreaSafe(PlayerbotAI*,Player*,uint32,float,float,float){return true;}
bool IsPositiveSpell(uint32){return false;}
bool IsChanneledSpell(SpellEntry const* entry){return entry->channel;}
bool IsNextMeleeSwingSpell(SpellEntry const* entry){return entry->nextSwing;}
int GetSpellCastTime(SpellEntry const* entry,Player*){return entry->castMs;}
SpellCastResult FsmCast(Player* bot,char const*,Unit*,uint32 id,uint32){
    events.push_back({nowMs,id,"emission",forcedEmission});
    if (forcedEmission==SPELL_CAST_OK) {
        bot->issued=true;
        auto const& entry=spells.at(id);
        if(entry.category==133)bot->gcdUntil=nowMs+1500;
        if(entry.cooldownMs)bot->cooldownUntil[id]=nowMs+entry.cooldownMs;
    }
    return forcedEmission;
}
namespace ai {
namespace targetadmission {bool Allows(Player*,SpellEntry const* spell,Unit*,unsigned,bool){return !strategyDenied.count(spell->Id);}}
namespace partycontrol {bool IsLongControl(SpellEntry const*){return false;}}
namespace dpsfsm {bool IsForbiddenRankOneHeal(uint32){return false;}void FaceForCombat(Player*,Unit*){}}
namespace nalorakk {bool AllowsPainSuppression(Player*,Unit*){return true;}}
namespace bossburst {bool AllowCast(Player*,SpellEntry const*,void*,Unit*){return true;}}
}
namespace dpsfsm=ai::dpsfsm;
namespace kaelthas {bool MovingForCast(Player*){return false;}}
void RecordDamageSpellFailure(Snapshot&, Unit*, SpellEntry const*, SpellCastResult) {}
// INSERT_PRODUCTION

int checks=0, failures=0;
void check(bool ok,char const* message){++checks;if(!ok){++failures;std::cerr<<"FAIL "<<message<<'\n';}}
struct Fixture {
    Player bot; Unit target; PlayerbotAI ai{&bot}; BotMem mem; Snapshot snap{&bot,&target};
    Fixture(){nowMs=100050;spells.clear();ids.clear();events.clear();
        forcedPreflight=forcedEmission=SPELL_CAST_OK;strategyDenied.clear();}
    uint32 learn(char const* name,uint32 id,uint32 first=0){
        ids[name]=id;spells[id]={id,first?first:id};return id;
    }
    bool cast(char const* name,uint32 at){nowMs=at;bot.issued=false;return TryCast(&ai,&mem,snap,name,&target);}
    unsigned count(char const* phase)const{unsigned n=0;for(auto const& e:events)if(e.phase==phase)++n;return n;}
};
void gcdTimeline(){
    Fixture f;uint32 const id=f.learn("devastate",30022);
    check(f.cast("devastate",100050),"first filler admitted at .05");
    for(uint32 at=100150;at<=101450;at+=100)
        check(!f.cast("devastate",at),"native GCD keeps filler unavailable");
    check(f.count("preflight")==1,"active GCD skips native preflight");
    check(f.mem.failUntil.empty(),"ordinary GCD never leaves failure cache");
    bool const admitted=f.cast("devastate",101550);
    check(admitted,"GCD retry admits filler at 1.55 without integer-second wait");
    check(f.count("emission")==2,"only two native emissions across GCD timeline");
    check(f.mem.castCount==2&&f.mem.lastCastId==id,"success bookkeeping tracks admitted casts only");
    if(!admitted) {
        for(uint32 at=101650;at<=102050;at+=100)
            if(f.cast("devastate",at)){std::cout<<"old-cache next admission at "<<at<<" ms\n";break;}
    }
    std::cout<<"filler emissions:";
    for(auto const& e:events)if(e.phase=="emission")std::cout<<' '<<e.at;
    std::cout<<'\n';
}
void revengeTimeline(){
    for(uint32 id:{6572u,30357u}) {
        Fixture f;f.learn("revenge",id,6572);spells[id].needsProc=true;
        check(!f.cast("revenge",100150),"revenge rejects without native reactive state");
        check(f.mem.failUntil.empty(),"missing revenge proc never leaves failure cache");
        f.bot.proc=true;
        check(f.cast("revenge",100250),"revenge retries immediately when native reactive state appears");
        check(f.count("emission")==1,"only admitted revenge reaches emission interface");
    }
}
void nativeBoundaries(){
    {
        Fixture f;uint32 const id=f.learn("growl",6795);f.learn("mangle (bear)",33987);
        strategyDenied.insert(id);
        for(uint32 at:{100150u,100250u,100350u})
            check(!f.cast("growl",at)&&f.count("preflight")==0&&f.count("emission")==0,
                  "strategy rejection skips preflight and native emission");
        check(!f.bot.issued&&f.mem.failUntil.empty(),"strategy rejection consumes no skill budget or failure cache");
        check(f.cast("mangle (bear)",100350),"strategy-rejected candidate allows a different threat skill immediately");
    }
    for(char const* name:{"shield slam","revenge","devastate","sunder armor","maul","growl","taunt","arcane power"}) {
        Fixture f;uint32 const id=f.learn(name,9000);spells[id].first=std::strcmp(name,"revenge")==0?6572:9000;
        f.bot.cooldownUntil[id]=100550;
        check(!f.cast(name,100150)&&f.count("preflight")==0&&f.mem.failUntil.empty(),"real spell cooldown blocks before transient handling");
        f.bot.gcdUntil=101550;
        check(!f.cast(name,100650)&&f.mem.failUntil.empty(),"spell becoming ready inside GCD retains native gate");
        check(f.cast(name,101550),"all tank core attacks retry on native GCD boundary");
    }
    {
        Fixture f;uint32 const id=f.learn("heroic strike",29707);
        spells[id].category=0;spells[id].nextSwing=true;f.bot.gcdUntil=101550;
        check(f.cast("heroic strike",100150),"no-GCD next swing is admitted during ordinary GCD");
        check(f.count("preflight")==1&&f.count("emission")==1,"next swing still uses native preflight and emission");
        check(f.mem.tankThreatSequence==0,"queue admission never records immediate tank threat sequence");
    }
    {
        Fixture f;f.learn("thunder clap",25264);f.bot.gcdUntil=101550;
        check(!f.cast("thunder clap",100150)&&f.count("preflight")==0,"spell metadata skips thunder clap during native GCD");
        check(f.mem.failUntil.empty(),"whitelisted name GCD rejection remains transient");
    }
    {
        Fixture f;f.learn("devastate",30022);f.bot.rage=0;
        check(!f.cast("devastate",100150)&&f.mem.failUntil.at(30022)==101,"NO_POWER preserves old one-second cache");
        f.bot.rage=1000;
        check(!f.cast("devastate",100250)&&f.count("preflight")==1,"new rage does not alter existing resource backoff policy");
        check(f.cast("devastate",101050),"resource cache releases on old deadline");
    }
    for(auto result:{SPELL_FAILED_OUT_OF_RANGE,SPELL_FAILED_LINE_OF_SIGHT,SPELL_FAILED_NOT_READY,SPELL_FAILED_BAD_TARGETS,SPELL_FAILED_CASTER_AURASTATE}) {
        Fixture f;f.learn("devastate",30022);forcedPreflight=result;
        check(!f.cast("devastate",100150),"non-GCD native rejection is retained");
        time_t until=result==SPELL_FAILED_BAD_TARGETS||result==SPELL_FAILED_CASTER_AURASTATE?102:101;
        check(f.mem.failUntil.at(30022)==until,"non-GCD failure retains original deadline");
        forcedPreflight=SPELL_CAST_OK;
        check(!f.cast("devastate",100250)&&f.count("preflight")==1,"cached rejection blocks repeated native work");
        check(f.cast("devastate",uint32(until*1000+50)),"non-GCD cache expires at original deadline");
    }
    for(bool warrior:{false,true}) {
        Fixture f;uint32 const id=f.learn("other reactive",9001,warrior?9001:6572);
        f.bot.cls=warrior?CLASS_WARRIOR:CLASS_MAGE;spells[id].needsProc=true;
        check(!f.cast("other reactive",100150)&&f.mem.failUntil.at(id)==102,"revenge exemption excludes non-warrior or different spell chain");
        f.bot.proc=true;
        check(!f.cast("other reactive",100250)&&f.count("preflight")==1,"unrelated aura-state rejection keeps existing backoff");
    }
    {
        Fixture f;uint32 const id=f.learn("revenge",30357,6572);spells[id].needsProc=true;
        f.bot.proc=true;forcedEmission=SPELL_FAILED_BAD_TARGETS;
        check(!f.cast("revenge",100150)&&f.mem.castCount==0&&!f.mem.castThisTick,"native emission failure never becomes a successful proc cast");
        check(f.count("emission")==1&&!f.bot.issued,"native failure keeps skill budget unclaimed");
    }
    {
        Fixture f;f.learn("devastate",30022);f.bot.issued=true;
        check(!CastChecked(&f.ai,&f.mem,f.snap,"devastate",&f.target)&&f.count("preflight")==0,"already issued skill budget prevents another probe");
    }
}
int main(){gcdTimeline();revengeTimeline();nativeBoundaries();
    std::cout<<checks<<" tank retry checks, "<<failures<<" failures; native admission doubles, no hit/threat simulation\n";
    return failures?1:0;
}
