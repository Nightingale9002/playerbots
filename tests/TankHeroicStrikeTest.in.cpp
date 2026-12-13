// Explicit doubles for world/DB, learned metadata and native admission only.
// A queued admission does not execute a swing, spend its rage, or generate damage/threat.
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <initializer_list>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>
using uint32 = uint32_t;
using uint8 = uint8_t;
constexpr unsigned EFFECT_MASK_ALL=7;
enum {CLASS_WARRIOR=1, CLASS_MAGE=8, CLASS_DRUID=11, TRIGGERED_NONE=0, UNIT_STAT_CHASE=1,
    UNIT_STAT_FOLLOW=2, UNIT_STAT_CHASE_MOVE=4, UNIT_STAT_FOLLOW_MOVE=8,
    UNIT_STAND_STATE_STAND=0, CURRENT_MELEE_SPELL=0, MAX_EFFECT_INDEX=3};
enum SpellCastResult {SPELL_CAST_OK, SPELL_FAILED_DONT_REPORT,
    SPELL_FAILED_TARGET_FRIENDLY, SPELL_FAILED_TARGET_ENEMY,
    SPELL_FAILED_NO_POWER, SPELL_FAILED_OUT_OF_RANGE,
    SPELL_FAILED_LINE_OF_SIGHT, SPELL_FAILED_NOT_READY,
    SPELL_FAILED_IMMUNE, SPELL_FAILED_BAD_TARGETS,
    SPELL_FAILED_CASTER_AURASTATE};
enum class TankKind {WarriorProt, PaladinProt, Bear};
struct SpellEntry {
    uint32 Id=0, first=0, category=133, castMs=0, cooldownMs=0, manaCost=0;
    uint32 EffectRadiusIndex[MAX_EFFECT_INDEX]={0,0,0};
    bool channel=false, nextSwing=false, needsProc=false;
};
std::map<uint32, SpellEntry> spells;
std::map<std::string, uint32> ids;
uint32 nowMs=100050;
time_t deterministicTime(time_t* result) {
    time_t value=nowMs/1000;
    if (result) *result=value;
    return value;
}
#define time deterministicTime
struct Unit {
    virtual ~Unit()=default;
    bool alive=true, combat=true, faerieFireDue=false;
    float distance=2.0f;
    int stacks=5, auraRemain=60000;
    bool IsAlive() const {return alive;}
    bool IsInCombat() const {return combat;}
};
struct Motion {void Clear(bool){}};
struct Player:Unit {
    int cls=CLASS_WARRIOR, rage=1000;
    bool tank=true, proc=false, issued=false, los=true, inRange=true;
    uint32 gcdUntil=0, queued=0;
    unsigned queueReplacements=0;
    std::set<uint32> learned;
    std::map<uint32, uint32> cooldownUntil;
    Motion motion;
    bool HasSpell(uint32 id) const {return learned.count(id);}
    bool IsSpellReady(uint32 id) const {
        auto it=cooldownUntil.find(id);
        return HasSpell(id) && (it==cooldownUntil.end() || nowMs>=it->second);
    }
    bool HasGCD(SpellEntry const* info) const {
        return (!info || info->category==133) && nowMs<gcdUntil;
    }
    SpellEntry const* GetCurrentSpell(int) const {return queued?&spells.at(queued):nullptr;}
    int getClass() const {return cls;}
    char const* GetName() const {return "heroic-fixture";}
    uint32 GetObjectGuid() const {return 1;}
    Motion* GetMotionMaster(){return &motion;}
    void clearUnitState(uint32){}
    bool IsStandState() const {return true;}
    void SetStandState(int){}
    bool IsFalling() const {return false;}
    float GetPositionX() const {return 0;}
    float GetPositionY() const {return 0;}
    float GetPositionZ() const {return 0;}
    bool CanReachWithMeleeAttack(Unit* target) const {return target&&target->distance<=5.0f;}
    float GetDistance(Unit* target) const {return target->distance;}
};
struct Event {uint32 at, id; std::string phase; SpellCastResult result;};
std::vector<Event> events;
std::map<uint32,SpellCastResult> forcedPreflight, forcedEmission;
unsigned recordedCasts=0;
SpellCastResult nativeGate(Player* bot,uint32 id) {
    auto const& entry=spells.at(id);
    if(!bot->IsSpellReady(id)||bot->HasGCD(&entry))return SPELL_FAILED_NOT_READY;
    if(entry.needsProc&&!bot->proc)return SPELL_FAILED_CASTER_AURASTATE;
    if(bot->rage<int(entry.manaCost))return SPELL_FAILED_NO_POWER;
    if(!bot->inRange)return SPELL_FAILED_OUT_OF_RANGE;
    if(!bot->los)return SPELL_FAILED_LINE_OF_SIGHT;
    return SPELL_CAST_OK;
}
struct PlayerbotAI {
    Player* bot;
    Player* GetBot() const {return bot;}
    bool SkillIssuedThisTick() const {return bot->issued;}
    bool CanCastSpell(uint32 id, Unit*, int, bool, void*, bool, bool, bool, SpellCastResult* result) {
        // Cooldown readiness and strict native GCD are distinct interfaces.
        *result=nativeGate(bot,id);
        if(*result==SPELL_CAST_OK&&forcedPreflight.count(id))*result=forcedPreflight.at(id);
        events.push_back({nowMs,id,"preflight",*result});
        return *result==SPELL_CAST_OK;
    }
    bool CastSpell(uint32, Unit*) {return false;}
    void StopMoving(){}
    bool IsJumping() const {return false;}
    static bool IsTank(Player* player){return player->tank;}
    static void RecordSpellCast(uint32,uint32){++recordedCasts;}
};
struct Snapshot {Player* bot; Unit* target; bool aoeLayer=false; int rage=1000, aoe10=1, aoe30=1; void* damageSpellFailures=nullptr;};
struct BotMem {
    uint32 curatorBurstLogAt=0, lastCastId=0;
    int castCount=0, tankThreatSequence=0;
    bool tankMovingInstants=false, castThisTick=false;
    time_t lastConsLog=0;
    std::map<uint32,time_t> failUntil,lastOk;
    std::map<std::string,double> parameters;
};
struct Facade {
    SpellEntry const* LookupSpellInfo(uint32 id) const {
        auto it=spells.find(id);return it==spells.end()?nullptr:&it->second;
    }
}sServerFacade;
struct SpellTemplate {
    template<class T> T const* LookupEntry(uint32 id) const {return sServerFacade.LookupSpellInfo(id);}
}sSpellTemplate;
struct SpellRadiusEntry {float radius=0;};
std::map<uint32,SpellRadiusEntry> radii;
struct RadiusStore {
    SpellRadiusEntry const* LookupEntry(uint32 id)const {
        auto it=radii.find(id);return it==radii.end()?nullptr:&it->second;
    }
}sSpellRadiusStore;
float GetSpellRadius(SpellRadiusEntry const* entry){return entry->radius;}
struct SpellMgr {uint32 GetFirstSpellInChain(uint32 id) const {return spells.at(id).first;}}sSpellMgr;
struct Log {template<class...T>void outError(char const*,T...){}}sLog;
struct WorldTimer {static uint32 getMSTime(){return nowMs;}
    static uint32 getMSTimeDiff(uint32 from,uint32 to){return to-from;}};
uint32 SpellId(PlayerbotAI*,Player* bot,BotMem*,char const* name,bool=true){
    // The synthetic learned-name/rank resolver returns only learned spells.
    auto it=ids.find(name);return it==ids.end()||!bot->HasSpell(it->second)?0:it->second;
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
    SpellCastResult result=nativeGate(bot,id);
    if(result==SPELL_CAST_OK&&forcedEmission.count(id))result=forcedEmission.at(id);
    events.push_back({nowMs,id,"emission",result});
    if(result==SPELL_CAST_OK) {
        bot->issued=true;
        auto const& entry=spells.at(id);
        if(entry.nextSwing) {
            if(bot->queued)++bot->queueReplacements;
            bot->queued=id;
        } else bot->rage-=entry.manaCost;
        if(entry.category==133)bot->gcdUntil=nowMs+1500;
        if(entry.cooldownMs)bot->cooldownUntil[id]=nowMs+entry.cooldownMs;
    }
    return result;
}
namespace ai {
namespace targetadmission {bool Allows(Player*,SpellEntry const*,Unit*,unsigned,bool){return true;}}
namespace partycontrol {bool IsLongControl(SpellEntry const*){return false;}}
namespace dpsfsm {bool IsForbiddenRankOneHeal(uint32){return false;}void FaceForCombat(Player*,Unit*){}}
namespace nalorakk {bool AllowsPainSuppression(Player*,Unit*){return true;}}
namespace bossburst {bool AllowCast(Player*,SpellEntry const*,void*,Unit*){return true;}}
}
namespace dpsfsm=ai::dpsfsm;
namespace kaelthas {bool MovingForCast(Player*){return false;}}
double TP(BotMem* m,char const* key,double fallback){
    auto it=m->parameters.find(key);return it==m->parameters.end()?fallback:it->second;
}
int AoeCount10(Snapshot& s,BotMem*){return s.aoe10;}
int AoeCount30(Snapshot& s,BotMem*){return s.aoe30;}
int TargetAuraRemain(PlayerbotAI*,Player*,BotMem*,char const*,Unit* target){return target->auraRemain;}
int AuraStacks(PlayerbotAI*,Player*,BotMem*,char const*,Unit* target){return target->stacks;}
void TankFocusTarget(PlayerbotAI*,BotMem*,Snapshot& s,Unit* target){s.target=target;}
bool PalMaintain(PlayerbotAI*,BotMem*,Snapshot&,bool){return false;}
static bool MaintainFaerieFire(PlayerbotAI*,BotMem*,Snapshot&,Unit*);
void RecordDamageSpellFailure(Snapshot&, Unit*, SpellEntry const*, SpellCastResult) {}
// INSERT_PRODUCTION

// World/aura upkeep is doubled; any admitted cast still uses the extracted
// TryCast/CastChecked and the same explicit native admission interfaces.
static bool MaintainFaerieFire(PlayerbotAI* ai,BotMem* m,Snapshot& s,Unit* target){
    return target&&target->IsAlive()&&target->IsInCombat()&&target->faerieFireDue
        &&TryCast(ai,m,s,"faerie fire (feral)",target);
}

int checks=0, failures=0;
void check(bool ok,char const* message){++checks;if(!ok){++failures;std::cerr<<"FAIL "<<message<<'\n';}}
constexpr uint32 HS=29707, CLEAVE=25231, SLAM=30356, REVENGE=30357,
    BLOCK=2565, DEVASTATE=30022, SUNDER=25225, THUNDER=25264, DEMO=25203;
// Synthetic IDs and metadata exercise branch/admission behavior; they do not
// identify actual game spells or claim to validate the live DBC.
constexpr uint32 BEAR_MANGLE=900001, BEAR_SWIPE=900002, BEAR_LACERATE=900003,
    BEAR_MAUL=900004, BEAR_FF=900005, BEAR_ROAR=900006, GENERIC_MANGLE=900007;
struct Fixture {
    Player bot; Unit target; PlayerbotAI ai{&bot}; BotMem mem; Snapshot snap{&bot,&target};
    Fixture(){nowMs=100050;spells.clear();ids.clear();events.clear();radii.clear();
        forcedPreflight.clear();forcedEmission.clear();recordedCasts=0;}
    void learn(char const* name,uint32 id,uint32 cost,uint32 first=0,bool swing=false){
        ids[name]=id;bot.learned.insert(id);SpellEntry entry;
        entry.Id=id;entry.first=first?first:id;entry.manaCost=cost;
        entry.nextSwing=swing;entry.category=swing?0:133;spells[id]=entry;
    }
    void rotation(){
        learn("heroic strike",HS,150,78,true);learn("cleave",CLEAVE,200,845,true);
        learn("shield slam",SLAM,200);learn("revenge",REVENGE,50,6572);
        spells[REVENGE].needsProc=true;learn("shield block",BLOCK,100);
        spells[BLOCK].category=0;
        learn("devastate",DEVASTATE,150);learn("sunder armor",SUNDER,150);
    }
    void queuePhase(){rotation();bot.gcdUntil=nowMs+1500;bot.cooldownUntil[BLOCK]=nowMs+5000;}
    void bearRotation(){
        bot.cls=CLASS_DRUID;
        learn("mangle (bear)",BEAR_MANGLE,150);spells[BEAR_MANGLE].cooldownMs=6000;
        learn("swipe (bear)",BEAR_SWIPE,100);learn("lacerate",BEAR_LACERATE,100);
        learn("maul",BEAR_MAUL,100,0,true);
    }
    void rage(int value){snap.rage=bot.rage=value;}
    void aoe(bool value){snap.aoe10=snap.aoe30=value?3:1;}
    bool maintain(Unit* low=nullptr){return TankMaintain(&ai,&mem,snap,TankKind::WarriorProt,{},low,false);}
    bool maintainBear(Unit* low=nullptr){return TankMaintain(&ai,&mem,snap,TankKind::Bear,{},low,false);}
    unsigned count(char const* phase,uint32 id=0) const {
        unsigned n=0;for(auto const& e:events)if(e.phase==phase&&(!id||e.id==id))++n;return n;
    }
    void noSuccess(char const* message) const {
        check(mem.castCount==0&&!mem.castThisTick&&!bot.issued&&recordedCasts==0,message);
        check(mem.tankThreatSequence==0,"rejected admission never increments threat sequence");
    }
};
void singleAndBoundaries(){
    {
        Fixture f;f.queuePhase();f.rage(1000);
        check(f.maintain()&&f.bot.queued==HS,"single target queues heroic during native GCD");
        check(f.count("preflight",HS)==1&&f.count("emission",HS)==1,"heroic uses real extracted CastChecked preflight and emission");
        check(f.mem.castCount==1&&f.mem.lastCastId==HS&&f.mem.castThisTick&&f.bot.issued,"successful queued admission claims one skill budget");
        check(f.mem.tankThreatSequence==0&&f.bot.rage==1000,"queued admission produces no immediate threat sequence or swing power spend");
        check(f.bot.gcdUntil==101550,"heroic admission does not restart ordinary GCD");
    }
    // These values are native stored rage: 10 units per rage point. Vary both
    // learned core metadata and dump metadata; 1 means one stored unit, not 1 rage.
    for(uint32 coreCost:{50u,200u,450u})for(uint32 dumpCost:{0u,50u,150u,250u})
        for(int delta:{-1,0,1}) {
            Fixture f;f.queuePhase();
            for(uint32 id:{SLAM,REVENGE,BLOCK,DEVASTATE,SUNDER})spells[id].manaCost=coreCost;
            spells[HS].manaCost=dumpCost;f.rage(int(coreCost+dumpCost)+delta);
            bool result=f.maintain();
            if(delta<0){
                check(!result&&!f.bot.queued,"stored rage below metadata reserve boundary does not queue");
                check(f.count("preflight",HS)==0,"insufficient reserve blocks before native queue probe");
            }else {
                check(result&&f.bot.queued==HS,"metadata reserve exact boundary and surplus admit heroic");
                check(f.count("emission",HS)==1,"metadata boundary admits exactly one queued emission");
            }
        }
    for(uint32 mostExpensive:{SLAM,REVENGE,BLOCK,DEVASTATE,SUNDER})for(int delta:{-1,0}) {
        Fixture f;f.queuePhase();
        for(uint32 id:{SLAM,REVENGE,BLOCK,DEVASTATE,SUNDER})spells[id].manaCost=20;
        spells[mostExpensive].manaCost=700;f.rage(850+delta);
        bool admitted=f.maintain();
        check(admitted==(delta==0),"reserve takes maximum of all five learned core metadata costs");
        check(f.bot.queued==(delta==0?HS:0),"heterogeneous metadata boundary preserves one full core action");
    }
    for(int delta:{-1,0,1}) {
        Fixture f;f.queuePhase();f.aoe(true);f.bot.learned.erase(HS);f.rage(400+delta);
        bool admitted=f.maintain();
        check(admitted==(delta>=0),"AoE cleave observes its own cost plus core reserve boundary");
        check(f.bot.queued==(delta>=0?CLEAVE:0),"unlearned heroic cannot hide low-rage cleave boundary");
    }
    {
        Fixture f;f.queuePhase();f.aoe(true);f.rage(399);
        check(f.maintain()&&f.bot.queued==HS,"costlier AoE cleave leaves cheaper heroic available above its own reserve");
        check(f.count("preflight",CLEAVE)==0&&f.count("emission",HS)==1,"unaffordable cleave does not spend native probe or budget");
    }
    {
        Fixture f;f.queuePhase();spells[SLAM].manaCost=800;f.bot.learned.erase(SLAM);f.rage(300);
        check(f.maintain()&&f.bot.queued==HS,"unlearned expensive metadata does not reserve unavailable skill");
        check(SpellCost(&f.ai,&f.mem,"shield slam")==0,"SpellCost uses learned spell resolver rather than unrelated DB entry");
    }
    {
        Fixture f;f.queuePhase();f.rage(35);
        check(!f.maintain()&&!f.bot.queued,"35 stored rage is not 35 displayed rage");
        f.noSuccess("low rage never claims skill budget");
    }
    {
        Fixture f;f.learn("heroic strike",HS,150,78,true);f.rage(150);f.bot.gcdUntil=101550;
        check(f.maintain()&&f.bot.queued==HS,"no learned core skill reserves zero without inventing fallback cost");
    }
}
void priority(){
    for(bool aoe:{false,true})for(uint32 ready:{SLAM,REVENGE,BLOCK,DEVASTATE,SUNDER}) {
        Fixture f;f.rotation();f.aoe(aoe);f.bot.proc=true;
        for(uint32 id:{SLAM,REVENGE,BLOCK,DEVASTATE,SUNDER})
            if(id!=ready)f.bot.cooldownUntil[id]=nowMs+5000;
        f.target.stacks=ready==SUNDER?0:5;
        check(f.maintain()&&f.mem.lastCastId==ready,"core action wins before queued swing");
        check(f.count("emission",ready)==1&&f.count("emission")==1,"ready core action is sole native emission");
        check(!f.bot.queued&&f.count("preflight",HS)==0&&f.count("preflight",CLEAVE)==0,"core success never probes either queued swing");
    }
    // Both debuff branches are live production code too; radius/world/aura are
    // explicit doubles and successful self-centered emission retains native gates.
    for(uint32 debuff:{THUNDER,DEMO}) {
        Fixture f;f.rotation();f.aoe(true);f.target.auraRemain=0;
        f.learn(debuff==THUNDER?"thunder clap":"demoralizing shout",debuff,200);
        spells[debuff].EffectRadiusIndex[0]=1;radii[1]={8.0f};
        check(f.maintain()&&f.count("emission",debuff)==1,"required mitigation precedes core rotation and queued swing");
        check(!f.bot.queued&&f.count("emission")==1,"mitigation claims tick before AoE cleave");
    }
    {
        Fixture f;f.queuePhase();f.aoe(true);f.rage(1000);
        check(f.maintain()&&f.bot.queued==CLEAVE,"AoE prefers cleave after core native GCD rejections");
        check(f.count("preflight",HS)==0&&f.count("emission")==1,"successful cleave short circuits heroic");
    }
    {
        Fixture f;f.rotation();f.bot.gcdUntil=101550;f.aoe(true);
        check(f.maintain()&&f.mem.lastCastId==BLOCK&&!f.bot.queued,"native off-GCD shield block still precedes rage dump");
    }
}
void existingQueue(){
    for(uint32 queued:{HS,CLEAVE})for(bool aoe:{false,true}) {
        Fixture f;f.queuePhase();f.aoe(aoe);f.bot.queued=queued;
        for(unsigned tick=0;tick<5;++tick){
            f.bot.issued=false;nowMs+=100;
            check(!f.maintain(),"existing next-swing queue admits no repeat on later decisions");
        }
        check(f.bot.queued==queued&&!f.bot.queueReplacements,"existing heroic or cleave is neither replaced nor cancelled");
        check(f.count("preflight",HS)==0&&f.count("preflight",CLEAVE)==0,"existing queue blocks before either native queued probe");
        f.noSuccess("existing queue never invents successful bookkeeping");
    }
    for(uint32 queued:{HS,CLEAVE}) {
        Fixture f;f.rotation();f.bot.queued=queued;
        check(f.maintain()&&f.mem.lastCastId==SLAM,"existing queue allows ready shield slam priority");
        check(f.bot.queued==queued&&!f.bot.queueReplacements,"ready core cast preserves pending queue");
    }
}
void nativeRejections(){
    for(bool atEmission:{false,true}) {
        Fixture f;f.queuePhase();f.aoe(true);
        (atEmission?forcedEmission:forcedPreflight)[CLEAVE]=SPELL_FAILED_BAD_TARGETS;
        check(f.maintain()&&f.bot.queued==HS,"cleave native rejection falls back to heroic in same decision");
        check(f.mem.castCount==1&&f.mem.lastCastId==HS&&recordedCasts==1,"failed cleave does not spend budget or successful-cast count");
        check(f.count("preflight",HS)==1&&f.count("emission",HS)==1,"fallback heroic retains native admission");
        check(f.mem.tankThreatSequence==0,"fallback queued admission creates no threat sequence");
    }
    for(bool atEmission:{false,true}) {
        Fixture f;f.queuePhase();(atEmission?forcedEmission:forcedPreflight)[HS]=SPELL_FAILED_BAD_TARGETS;
        check(!f.maintain()&&!f.bot.queued,"heroic native rejection does not pretend to queue");
        f.noSuccess("heroic native rejection leaves success bookkeeping empty");
        check(f.count("emission",HS)==unsigned(atEmission),"preflight rejection and emission rejection stay distinguishable");
    }
    {
        Fixture f;f.queuePhase();f.bot.learned.erase(HS);
        check(!f.maintain()&&!f.bot.queued,"unlearned heroic cannot queue");
        check(f.count("preflight",HS)==0&&f.count("emission",HS)==0,"unlearned heroic never reaches native interfaces");
        f.noSuccess("unlearned heroic never counts success");
    }
    for(SpellCastResult rejection:{SPELL_FAILED_NO_POWER,SPELL_FAILED_OUT_OF_RANGE,SPELL_FAILED_LINE_OF_SIGHT,
                                  SPELL_FAILED_NOT_READY,SPELL_FAILED_CASTER_AURASTATE}) {
        Fixture f;f.queuePhase();forcedPreflight[HS]=rejection;
        check(!f.maintain()&&!f.bot.queued,"heroic obeys native power range LOS readiness and proc rejection");
        f.noSuccess("native gate rejection never consumes budget");
    }
    {
        Fixture f;f.queuePhase();f.bot.rage=100;
        check(!f.maintain()&&f.count("preflight",HS)==1,"live native power rejects stale high-rage snapshot");
        f.noSuccess("stale snapshot cannot manufacture heroic success");
    }
    {
        Fixture f;f.queuePhase();f.bot.cooldownUntil[HS]=nowMs+1000;
        check(!f.maintain()&&f.count("preflight",HS)==0,"native spell cooldown skips queued-swing preflight");
        f.noSuccess("cooldown rejection cannot manufacture queued success");
    }
    {
        Fixture f;f.queuePhase();spells[HS].category=133;
        check(!f.maintain()&&f.count("emission",HS)==0,"NoGcd name list cannot bypass metadata native GCD");
        f.noSuccess("native GCD rejection retains empty successful bookkeeping");
    }
    {
        Fixture f;f.queuePhase();f.bot.issued=true;
        check(!f.maintain()&&events.empty(),"already issued skill budget prevents queued admission probe");
        check(!f.bot.queued&&f.mem.castCount==0,"used budget never queues another skill");
    }
}
void bearMangle(){
    for(bool aoe:{false,true}) {
        Fixture f;f.bearRotation();f.aoe(aoe);
        f.learn("faerie fire (feral)",BEAR_FF,0);f.target.faerieFireDue=true;
        f.learn("demoralizing roar",BEAR_ROAR,100);f.target.auraRemain=0;
        spells[BEAR_ROAR].EffectRadiusIndex[0]=1;radii[1]={8.0f};
        check(f.maintainBear(&f.target)&&f.mem.lastCastId==BEAR_MANGLE,
            "ready bear Mangle precedes simultaneous Faerie Fire roar and low-threat Swipe in single and AoE");
        check(f.count("emission")==1&&f.count("preflight",BEAR_FF)==0
            &&f.count("preflight",BEAR_ROAR)==0&&f.count("preflight",BEAR_SWIPE)==0,
            "ready bear Mangle alone consumes native admission and skill budget");
    }
    {
        Fixture f;f.bearRotation();f.bot.queued=BEAR_MAUL;
        check(f.maintainBear()&&f.mem.lastCastId==BEAR_MANGLE,
            "pending bear Maul does not block ready Mangle");
        check(f.bot.queued==BEAR_MAUL&&!f.bot.queueReplacements,
            "Mangle preserves pending bear next-swing queue");
    }
    for(bool aoe:{false,true}) {
        Fixture f;f.bearRotation();f.aoe(aoe);f.target.stacks=0;
        check(f.maintainBear()&&f.mem.lastCastId==BEAR_MANGLE,"bear cycle starts with Mangle");
        uint32 const readyAt=f.bot.cooldownUntil[BEAR_MANGLE];
        for(uint32 step=1;step<=3;++step) {
            nowMs=readyAt-6000+step*1500;f.bot.issued=false;f.mem.castThisTick=false;
            f.snap.rage=f.bot.rage;
            check(f.maintainBear(&f.target)&&f.mem.lastCastId==(aoe?BEAR_SWIPE:BEAR_LACERATE),
                "bear Mangle cooldown permits AoE Swipe or single-target Lacerate filler");
            check(f.count("emission",BEAR_MANGLE)==1&&!f.mem.failUntil.count(BEAR_MANGLE),
                "bear cooldown readiness never overcasts Mangle or creates failure backoff");
        }
        nowMs=readyAt-1;f.bot.issued=false;f.mem.castThisTick=false;
        check(!f.maintainBear(&f.target)&&f.count("emission",BEAR_MANGLE)==1,
            "bear Mangle stays unavailable one millisecond before native cooldown boundary");
        nowMs=readyAt;f.snap.rage=f.bot.rage;
        check(f.maintainBear(&f.target)&&f.mem.lastCastId==BEAR_MANGLE,
            "bear Mangle wins first decision at exact cooldown and GCD expiry");
        check(f.count("emission",BEAR_MANGLE)==2&&f.bot.cooldownUntil[BEAR_MANGLE]==readyAt+6000,
            "admitted bear Mangle restarts only its synthetic native cooldown");
    }
    for(SpellCastResult rejection:{SPELL_FAILED_NO_POWER,SPELL_FAILED_NOT_READY,
                                  SPELL_FAILED_LINE_OF_SIGHT,SPELL_FAILED_OUT_OF_RANGE}) {
        Fixture f;f.bearRotation();f.bot.learned={BEAR_MANGLE};
        if(rejection==SPELL_FAILED_NO_POWER)f.bot.rage=149; // Live resource rejects a stale high snapshot.
        if(rejection==SPELL_FAILED_NOT_READY)f.bot.gcdUntil=nowMs+1500;
        if(rejection==SPELL_FAILED_LINE_OF_SIGHT)f.bot.los=false;
        if(rejection==SPELL_FAILED_OUT_OF_RANGE)f.bot.inRange=false;
        check(!f.maintainBear()&&f.count("preflight",BEAR_MANGLE)==(rejection==SPELL_FAILED_NOT_READY?0u:1u)&&f.count("emission")==0,
            "bear Mangle obeys native resource GCD LOS and range rejection before emission");
        f.noSuccess("rejected bear Mangle never manufactures successful-cast bookkeeping");
        check(!f.bot.cooldownUntil.count(BEAR_MANGLE),"rejected bear Mangle never starts a cooldown");
        if(rejection==SPELL_FAILED_NOT_READY) {
            check(!f.mem.failUntil.count(BEAR_MANGLE),"bear GCD rejection creates no stale failure backoff");
            nowMs=f.bot.gcdUntil;
            check(f.maintainBear()&&f.mem.lastCastId==BEAR_MANGLE,
                "bear Mangle retries on first native GCD expiry decision");
        }
    }
    for(SpellCastResult rejection:{SPELL_FAILED_NO_POWER,SPELL_FAILED_NOT_READY,
                                  SPELL_FAILED_LINE_OF_SIGHT,SPELL_FAILED_OUT_OF_RANGE}) {
        Fixture f;f.bearRotation();f.bot.learned={BEAR_MANGLE};forcedEmission[BEAR_MANGLE]=rejection;
        check(!f.maintainBear()&&f.count("preflight",BEAR_MANGLE)==1&&f.count("emission",BEAR_MANGLE)==1,
            "bear native emission rejection remains distinct from successful preflight");
        f.noSuccess("bear emission rejection never manufactures successful bookkeeping");
        check(!f.bot.cooldownUntil.count(BEAR_MANGLE),"bear rejected emission never starts a cooldown");
    }
    for(bool aoe:{false,true}) {
        Fixture f;f.bearRotation();f.aoe(aoe);f.target.stacks=0;f.bot.learned.erase(BEAR_MANGLE);
        f.learn("mangle",GENERIC_MANGLE,0);spells[GENERIC_MANGLE].category=0;
        check(f.maintainBear()&&f.mem.lastCastId==(aoe?BEAR_SWIPE:BEAR_LACERATE),
            "unlearned bear Mangle permits appropriate single or AoE filler");
        check(f.count("preflight",BEAR_MANGLE)==0&&f.count("preflight",GENERIC_MANGLE)==0,
            "missing bear Mangle never falls back to learned generic Mangle");
    }
}
int main(){singleAndBoundaries();priority();existingQueue();nativeRejections();bearMangle();
    std::cout<<checks<<" tank maintenance checks, "<<failures
        <<" failures; explicit native admission doubles, no executed swing/damage/threat/TPS simulation\n";
    return failures?1:0;
}
