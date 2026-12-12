#!/usr/bin/env python3
"""Compile the production cooldown adapter against explicit world/DBC stubs.

This is offline validation. Native reset predicates are extracted from core;
fixture spell magnitudes/durations and world state are not a running game.
"""
from pathlib import Path
import argparse
import hashlib
import json
import subprocess

parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--output-dir',type=Path,required=True)
args=parser.parse_args()
module=Path(__file__).resolve().parents[1]
repo=module.parents[2]
source=module/'playerbot/CombatCooldowns.cpp'
core=repo/'src/game/Spells/SpellEffects.cpp'
rogue=repo/'src/game/Spells/Scripts/Scripting/ClassScripts/Rogue.cpp'

def block(text,marker):
    start=text.index(marker)
    opening=text.index('{',start)
    end=opening+1;depth=1
    while depth:
        depth+=(text[end]=='{')-(text[end]=='}');end+=1
    return text[start:end]

def predicate(text,marker):
    return block(text[text.index(marker):],'auto cdCheck =')+';'

stubs=r'''
#include "playerbot/CombatCooldownPolicy.h"
#include <cassert>
#include <iostream>
#include <list>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <type_traits>
#include <mutex>
#include <tuple>
#include <cctype>
using uint32=uint32_t;using uint64=uint64_t;using int32=int32_t;
enum {TYPEID_UNIT,TYPEID_PLAYER,CLASS_MAGE,CLASS_HUNTER,CLASS_WARRIOR,CLASS_ROGUE,
    CLASS_PALADIN,CLASS_SHAMAN,CLASS_DRUID,CLASS_PRIEST,CLASS_WARLOCK,
    SPELLFAMILY_MAGE,SPELLFAMILY_HUNTER,SPELLFAMILY_ROGUE,
    SPELL_AURA_MOD_DAMAGE_PERCENT_DONE,SPELL_AURA_MOD_MELEE_HASTE,SPELL_AURA_MOD_RANGED_HASTE,
    SPELL_AURA_MOD_CASTING_SPEED_NOT_STACK,SPELL_EFFECT_THREAT_ALL,ITEM_SPELLTRIGGER_ON_USE};
constexpr uint32 SPELL_SCHOOL_MASK_FROST=16;
constexpr int MAX_EFFECT_INDEX=3;
using SpellEffectIndex=int;
struct SpellEntry {
    uint32 Id=0,SpellFamilyName=0,StartRecoveryTime=0,RecoveryTime=120000,school=0;
    uint64 SpellFamilyFlags=0;int duration=20000;uint32 castTime=0;double nextThreat=0;
    char const* SpellName[1]={""};
    uint32 Effect[3]={},EffectApplyAuraName[3]={};int amount[3]={};
    int CalculateSimpleValue(int i)const{return amount[i];}
};
struct Store {std::map<uint32,SpellEntry> entries;
    template<class T>T const* LookupEntry(uint32 id){auto i=entries.find(id);return i==entries.end()?nullptr:&i->second;}
}sSpellTemplate;
uint32 GetSpellSchoolMask(SpellEntry const* s){return s->school;}
uint32 GetSpellRecoveryTime(SpellEntry const* s){return s->RecoveryTime;}
int GetSpellDuration(SpellEntry const* s){return s->duration;}
struct ObjectGuid {
    uint64 value=0;ObjectGuid()=default;explicit ObjectGuid(uint64 v):value(v){}
    uint64 GetRawValue()const{return value;}
};
class Player;class PlayerbotAI;class Unit;
struct Map {std::map<uint64,Unit*> units;Unit* GetUnit(ObjectGuid id){auto i=units.find(id.value);return i==units.end()?nullptr:i->second;}}world;
struct Threat {std::map<Unit*,double> values;double getThreat(Player* p);};
class Unit {
public:
    uint32 kind=TYPEID_UNIT,map=1,instance=1;ObjectGuid guid;bool alive=true,combat=true,los=true;
    uint32 health=3000000;float hp=100,dist=0;Unit* victim=nullptr;Threat threat;
    explicit Unit(uint64 id):guid(id){world.units[id]=this;}
    virtual ~Unit()=default;
    uint32 GetTypeId()const{return kind;}uint32 GetMapId()const{return map;}
    uint32 GetInstanceId()const{return instance;}ObjectGuid GetObjectGuid()const{return guid;}
    uint32 GetHealth()const{return health;}float GetHealthPercent()const{return hp;}
    bool IsAlive()const{return alive;}bool IsInCombat()const{return combat;}
    bool IsInMap(Unit* u)const{return map==u->map && instance==u->instance;}
    bool IsFriend(Unit* u)const{return this==u || (kind==TYPEID_PLAYER && u->kind==TYPEID_PLAYER);}
    Unit* GetVictim(){return victim;}Threat& getThreatManager(){return threat;}
    bool CanReachWithMeleeAttack(Unit*){return dist<=5;}
    bool IsWithinLOSInMap(Unit* u){return u->los;}
    float GetDistance(Unit* u){return u->dist;}Map* GetMap(){return &world;}
};
struct ItemPrototype {struct Effect{int SpellId=0;uint32 SpellTrigger=ITEM_SPELLTRIGGER_ON_USE;};Effect Spells[3];};
struct Item {ItemPrototype proto;bool IsEquipped(){return true;}ItemPrototype const* GetProto(){return &proto;}};
struct GroupReference {Player* player=nullptr;GroupReference* following=nullptr;
    GroupReference* next(){return following;}Player* getSource(){return player;}};
struct Group {GroupReference* first=nullptr;GroupReference* GetFirstMember(){return first;}};
class Player:public Unit {
public:
    int cls=CLASS_MAGE;bool tank=false,ranged=true,casting=false;PlayerbotAI* ai=nullptr;Group* group=nullptr;Unit* pet=nullptr;
    std::map<std::string,uint32> learned;std::set<uint32> auras;std::map<uint32,uint32> cooldowns;
    explicit Player(uint64 id):Unit(id){kind=TYPEID_PLAYER;}
    int getClass(){return cls;}Group* GetGroup(){return group;}Unit* GetPet(){return pet;}
    PlayerbotAI* GetPlayerbotAI(){return ai;}
    bool IsNonMeleeSpellCasted(bool,bool,bool){return casting;}
    bool HasSpell(uint32 id){for(auto p:learned)if(p.second==id)return true;return false;}
    bool HasAura(uint32 id){return auras.count(id);}
    void RemoveAurasDueToSpellByCancel(uint32 id){auras.erase(id);}
    bool IsSpellReady(uint32 id){return cooldowns[id]==0;}
    bool IsSpellReady(SpellEntry const& s,ItemPrototype const* =nullptr){return IsSpellReady(s.Id);}
    void GetCooldownRemainingMs(SpellEntry const& s,uint32& own,uint32& category,uint32& gcd,bool& permanent){
        own=cooldowns[s.Id];category=gcd=0;permanent=false;}
    char const* GetName(){return "fixture";}
    template<class F>void RemoveSomeCooldown(F f){for(auto& cd:cooldowns)if(f(sSpellTemplate.entries.at(cd.first)))cd.second=0;}
};
double Threat::getThreat(Player* p){return values[p];}
uint32 GetSpellCastTime(SpellEntry const* spell,Player*){return spell->castTime;}
template<class T>struct Value {T value;T Get(){return value;}};
struct Context {
    Player* bot=nullptr;std::list<Item*> items;std::list<ObjectGuid> targets;
    template<class T>Value<T>* GetValue(char const*,std::string const& name=""){
        static Value<T> value;
        if constexpr(std::is_same_v<T,uint32>)value.value=bot->learned[name];
        else if constexpr(std::is_same_v<T,std::list<Item*>>)value.value=items;
        else value.value=targets;
        return &value;
    }
};
class PlayerbotAI {
public:
    Player* bot;Context context;bool issued=false;
    explicit PlayerbotAI(Player& b):bot(&b){b.ai=this;context.bot=&b;}
    Player* GetBot(){return bot;}Context* GetAiObjectContext(){return &context;}
    bool IsMelee(Player* p){return !p->ranged;}bool IsRanged(Player* p){return p->ranged;}
    static bool IsTank(Player* p){return p->tank;}
    bool SkillIssuedThisTick(){return issued;}
    bool GetSpellRange(char const*,float* value){*value=40;return true;}
    Unit* GetUnit(ObjectGuid id){return world.GetUnit(id);}
};
struct Config {int waitForAttackThreatHoldPercent=100,globalCoolDown=1500;float lowHealth=30;}sPlayerbotAIConfig;
struct WorldTimer {static uint32 now;static uint32 getMSTime(){return now;}
    static uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}};uint32 WorldTimer::now=1000;
struct Log {unsigned lines=0;template<class...T>void outError(char const*,T...){++lines;}}sLog;
struct AttackAction {
    static double AreaDamageThreat(Player*,Unit*,SpellEntry const* s){return s->nextThreat;}
    static bool ShouldControlThreat(PlayerbotAI*,Player* b,Unit*){return b->group!=nullptr;}
    static bool UsesRankedTankCeiling(Unit*,Player*){return false;}
    static bool WaitingForTankThreat(PlayerbotAI*,Player* b,Unit* u){
        if(!b->group || b->tank)return false;auto* tank=b->group->first->player;
        return u->threat.getThreat(tank)<=u->threat.getThreat(b);}
};
struct ThreatValue {static double GetTankThreat(PlayerbotAI* ai,Unit* u,uint32){
    return ai->bot->group?u->threat.getThreat(ai->bot->group->first->player):0;}};
struct PossibleAttackTargetsValue {static bool AllowsTarget(Unit*,Player*){return true;}};
namespace ai::bossburst {bool OffensiveSpell(SpellEntry const* s,bool){return std::string(s->SpellName[0])=="fixture trinket";}}
'''

main=r'''
unsigned checks=0;void CheckImpl(bool ok,int line){++checks;if(!ok){std::cerr<<"failed check "<<checks<<" at "<<line<<"\n";std::abort();}}
#define Check(value) CheckImpl((value),__LINE__)
bool Near(double a,double b){return std::abs(a-b)<.001;}
using namespace ai::combatcooldowns;
using namespace ai::combatcooldowns::policy;
void Learn(Player& p,char const* name,uint32 id,uint32 family=SPELLFAMILY_MAGE,uint32 school=0,int duration=20000){
    SpellEntry e;e.Id=id;e.SpellName[0]=name;e.SpellFamilyName=family;e.school=school;e.duration=duration;
    sSpellTemplate.entries[id]=e;p.learned[name]=id;
}
void Step(Player& bot,Player& tank,Unit& mob,double seconds,bool paused=false){
    WorldTimer::now+=uint32(seconds*1000);
    mob.health-=uint32((paused?8500:10000)*seconds);
    mob.threat.values[&tank]+=1000*seconds;
    if(!paused){mob.threat.values[&bot]+=1500*seconds;ObserveDamage(&bot,&mob,uint32(1500*seconds),false);}
    BeginFrame(bot.ai);
}
int main(){
    Player tank(1),warlock(2);Unit mob(100),add(101);
    PlayerbotAI tankAi(tank),warlockAi(warlock);
    tank.tank=true;tank.ranged=false;warlock.cls=CLASS_WARLOCK;
    GroupReference first{&tank},second{&warlock};first.following=&second;Group group{&first};
    tank.group=warlock.group=&group;tank.victim=warlock.victim=&mob;mob.victim=&tank;
    mob.health=300000;mob.threat.values[&tank]=30000;mob.threat.values[&warlock]=20000;
    Learn(warlock,"shadow bolt",10);Learn(warlock,"soulshatter",11);
    SpellEntry reduction;reduction.Id=32835;reduction.Effect[0]=SPELL_EFFECT_THREAT_ALL;reduction.amount[0]=-50;
    sSpellTemplate.entries[32835]=reduction;
    BeginFrame(&warlockAi);Step(warlock,tank,mob,2);
    Check(Near(Remedy(&warlockAi).keep,.5));
    Check(PlanRelief(&warlockAi,&mob)==Action::None);
    ObserveDamage(&warlock,&add,999999,false); // A different target's damage never inflates this rate.
    Check(Near(Inspect(&warlockAi,&mob).ownDps,1500));
    Step(warlock,tank,mob,17);
    Check(PlanRelief(&warlockAi,&mob)==Action::Relief);
    Check(Remedy(&warlockAi).available); // A failed attempt has no receipt/budget charge.
    ObserveCast(&warlock,&sSpellTemplate.entries[11]);
    mob.threat.values[&warlock]*=.5;
    Check(!Remedy(&warlockAi).available);
    Check(PlanRelief(&warlockAi,&mob)==Action::None);
    mob.health=1000;Check(!AllowCast(&warlock,&sSpellTemplate.entries[11],false,&warlock));
    tank.combat=warlock.combat=false;BeginFrame(&warlockAi);tank.combat=warlock.combat=true;
    Check(Remedy(&warlockAi).available);

    Player mage(3);PlayerbotAI mageAi(mage);mage.group=&group;mage.victim=&mob;mage.cls=CLASS_MAGE;
    Learn(mage,"frostbolt",20,SPELLFAMILY_MAGE,SPELL_SCHOOL_MASK_FROST);
    Learn(mage,"icy veins",21,SPELLFAMILY_MAGE,SPELL_SCHOOL_MASK_FROST);
    Learn(mage,"ice block",22,SPELLFAMILY_MAGE,SPELL_SCHOOL_MASK_FROST,10000);
    Learn(mage,"invisibility",23,SPELLFAMILY_MAGE,0,5000);
    Learn(mage,"cold snap",11958,SPELLFAMILY_MAGE,SPELL_SCHOOL_MASK_FROST,0);
    mob.health=3000000;mob.threat.values[&mage]=100000;mob.threat.values[&tank]=110000;
    BeginFrame(&mageAi);Step(mage,tank,mob,2);mob.victim=&mage;
    mob.threat.values[&mage]=mob.threat.values[&tank]+1000;
    Check(PlanRelief(&mageAi,&mob)==Action::IceBlock);
    SelectReliefTarget(&mageAi,&mob);mage.auras.insert(22);mage.auras.insert(41425);
    mage.cooldowns[22]=300000;ObserveCast(&mage,&sSpellTemplate.entries[22]);
    double const oldThreat=mob.threat.getThreat(&mage);
    Check(Recover(&mageAi));Check(mage.HasAura(22));
    mob.victim=&tank;Step(mage,tank,mob,8.5,true);
    Check(Recover(&mageAi));Check(!mage.HasAura(22));
    Check(Near(mob.threat.getThreat(&mage),oldThreat));
    Check(Near(Inspect(&mageAi,&mob).ownTps,1500));
    mage.cooldowns[21]=180000;mage.cooldowns[11958]=480000;
    unsigned cleared=0;
    for(auto& cd:mage.cooldowns)if(NativeCold(sSpellTemplate.entries.at(cd.first)) && cd.second){cd.second=0;++cleared;}
    Check(cleared==2);Check(mage.cooldowns[21]==0 && mage.cooldowns[22]==0);
    Check(mage.cooldowns[11958]>0 && mage.HasAura(41425)); // Reset does not remove Hypothermia.
    mob.victim=&mage;mob.threat.values[&mage]=mob.threat.values[&tank]+5000;
    Check(PlanRelief(&mageAi,&mob)!=Action::IceBlock);
    mage.auras.erase(41425);Check(PlanRelief(&mageAi,&mob)==Action::IceBlock);
    mage.auras.insert(22);ObserveCast(&mage,&sSpellTemplate.entries[22]);mage.cooldowns[22]=300000;
    mage.auras.erase(22);mage.auras.erase(41425);
    Check(PlanRelief(&mageAi,&mob)!=Action::IceBlock); // No third block invented from the same reset.
    mage.auras.insert(23);ObserveCast(&mage,&sSpellTemplate.entries[23]);
    Check(Recover(&mageAi));mage.auras.erase(23);Check(!Recover(&mageAi));

    // Admission and emission use the same native reset eligibility for every family/mask.
    for(unsigned family:{unsigned(SPELLFAMILY_MAGE),unsigned(SPELLFAMILY_HUNTER),unsigned(SPELLFAMILY_ROGUE),999u})
        for(uint64 flags:{uint64(0),uint64(0x20),uint64(0x200000000),uint64(0xffffffffffffffff)})
            for(uint32 school:{0u,SPELL_SCHOOL_MASK_FROST})
                for(uint32 cd:{0u,10000u}){
                    SpellEntry s;s.Id=77;s.SpellFamilyName=family;s.SpellFamilyFlags=flags;s.school=school;s.RecoveryTime=cd;
                    Check(ResetAffects("cold snap",&s)==NativeCold(s));
                    Check(ResetAffects("readiness",&s)==NativeReadiness(s));
                    Check(ResetAffects("preparation",&s)==NativePreparation(s));
                }
    // Real specialization enums and learned spells; tank/heal dispatch does not
    // invoke the DPS emitter. Their ordinary/resource/survival casts stay usable.
    struct Case{int cls;Spec spec;char const* filler;char const* burst;bool tank=false,heal=false;};
    std::vector<Case> cases={
        {CLASS_MAGE,Spec::Arcane,"arcane blast","arcane power"},{CLASS_MAGE,Spec::Fire,"fireball","combustion"},{CLASS_MAGE,Spec::Frost,"frostbolt","icy veins"},
        {CLASS_HUNTER,Spec::BeastMastery,"steady shot","bestial wrath"},{CLASS_HUNTER,Spec::Marksmanship,"steady shot","rapid fire"},{CLASS_HUNTER,Spec::Survival,"steady shot","rapid fire"},
        {CLASS_WARRIOR,Spec::Arms,"","death wish"},{CLASS_WARRIOR,Spec::Fury,"","recklessness"},{CLASS_WARRIOR,Spec::Protection,"","",true},
        {CLASS_ROGUE,Spec::Assassination,"","cold blood"},{CLASS_ROGUE,Spec::Combat,"","adrenaline rush"},{CLASS_ROGUE,Spec::Subtlety,"",""},
        {CLASS_PALADIN,Spec::Holy,"","",false,true},{CLASS_PALADIN,Spec::Protection,"","avenging wrath",true},{CLASS_PALADIN,Spec::Retribution,"","avenging wrath"},
        {CLASS_SHAMAN,Spec::Elemental,"lightning bolt","elemental mastery"},{CLASS_SHAMAN,Spec::Enhancement,"",""},{CLASS_SHAMAN,Spec::Restoration,"lightning bolt","",false,true},
        {CLASS_DRUID,Spec::Balance,"starfire","force of nature"},{CLASS_DRUID,Spec::Feral,"",""},{CLASS_DRUID,Spec::Restoration,"wrath","",false,true},
        {CLASS_PRIEST,Spec::Discipline,"smite","",false,true},{CLASS_PRIEST,Spec::Holy,"smite","",false,true},{CLASS_PRIEST,Spec::Shadow,"mind blast",""},
        {CLASS_WARLOCK,Spec::Affliction,"shadow bolt",""},{CLASS_WARLOCK,Spec::Demonology,"shadow bolt",""},{CLASS_WARLOCK,Spec::Destruction,"incinerate",""},
        {CLASS_DRUID,Spec::Feral,"","",true}};
    unsigned caseId=0;
    for(auto c:cases){
            Player bot(1000+caseId++);PlayerbotAI ai(bot);bot.cls=c.cls;bot.tank=c.tank;bot.group=&group;bot.victim=&mob;
            bot.ranged=*c.filler;
            if(*c.filler)Learn(bot,c.filler,10000);
            Learn(bot,"fixture trinket",20000);Item trinket;trinket.proto.Spells[0].SpellId=20000;ai.context.items.push_back(&trinket);
            if(*c.burst)Learn(bot,c.burst,20002);
            mob.dist=0;mob.victim=&tank;mob.health=3000000;
            mob.threat.values[&bot]=10000;mob.threat.values[&tank]=300000;
            BeginFrame(&ai);Step(bot,tank,mob,2);
            Check(AllowCast(&bot,&sSpellTemplate.entries[20000],true,&bot));
            BotMem mem{c.spec};Snapshot snap{&bot,&mob};
            if(!c.tank && !c.heal){
                Check(TickPlannedBurst(&ai,&mem,snap));
                ai.issued=false;ai.context.items.clear();
                if(*c.burst)Check(TickPlannedBurst(&ai,&mem,snap));
                ai.issued=false;
                if(*c.filler){
                    auto& filler=sSpellTemplate.entries[10000];filler.nextThreat=500000;
                    Check(!AllowCast(&bot,&sSpellTemplate.entries[20000],true,&bot));
                    filler.nextThreat=0;
                }
            }
            mob.health=1000;Check(!AllowCast(&bot,&sSpellTemplate.entries[20000],true,&bot));
            Learn(bot,"innervate",20001);Check(AllowCast(&bot,&sSpellTemplate.entries[20001],false,&bot));
            Learn(bot,"shield wall",20003);Check(AllowCast(&bot,&sSpellTemplate.entries[20003],false,&bot));
        }
    // Actual relief target can be an add rather than the normal DPS target.
    mob.health=3000000;mob.threat.values[&warlock]=10000;mob.threat.values[&tank]=1000000;
    add.health=3000000;add.threat.values[&warlock]=90000;add.threat.values[&tank]=100000;add.victim=&tank;
    Inspect(&warlockAi,&add);WorldTimer::now+=2000;add.health-=20000;
    add.threat.values[&warlock]+=3000;add.threat.values[&tank]+=2000;ObserveDamage(&warlock,&add,3000,false);
    Inspect(&warlockAi,&add);add.threat.values[&warlock]=add.threat.values[&tank]+1000;
    Check(PlanRelief(&warlockAi,&add)==Action::Relief);
    SelectReliefTarget(&warlockAi,&add);Check(AllowCast(&warlock,&sSpellTemplate.entries[11],false,&warlock));
    // Target cache remains bounded without a world-object traversal.
    for(unsigned i=0;i<80;++i){Unit fresh(50000+i);ObserveDamage(&warlock,&fresh,1,false);}
    Check(runtime[warlock.guid.value].targets.size()<=24);
    std::cout<<"CombatCooldownRuntime: "<<checks<<" checks passed\n";
}
'''

cpp=source.read_text(encoding='utf-8-sig')
body='\n'.join(line for line in cpp.splitlines() if not line.startswith('#include'))
declarations=(module/'playerbot/CombatCooldowns.h').read_text().split('namespace ai',1)[1]
declarations='namespace ai'+declarations
fsm=(module/'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8-sig')
spec=block((module/'playerbot/strategy/DpsFsm.h').read_text(encoding='utf-8-sig'),'enum class Spec')+';'
emitter=spec+r'''
struct BotMem{Spec spec=Spec::Unknown;};struct Snapshot{Player* bot;Unit* target;};
bool FireWantScorch(PlayerbotAI*,BotMem*,Snapshot&,int,int){return false;}
int FireScorchStacks(PlayerbotAI*,BotMem*,Snapshot&){return 5;}
double TP(BotMem*,char const*,double value){return value;}
uint32 SpellId(PlayerbotAI* ai,Player*,BotMem*,char const* name,bool){return ai::combatcooldowns::Learned(ai,name);}
bool CastChecked(PlayerbotAI* ai,BotMem*,Snapshot&,char const* name,Unit* target){
    auto* bot=ai->GetBot();auto* spell=ai::combatcooldowns::Entry(ai,name);
    if(!spell || ai->issued || !bot->IsSpellReady(spell->Id) || !ai::combatcooldowns::AllowCast(bot,spell,false,target))return false;
    ai->issued=true;ai::combatcooldowns::ObserveCast(bot,spell);return true;
}
bool UseTrinket(PlayerbotAI* ai,BotMem*,Snapshot& s){
    for(auto* item:ai->context.items)for(auto effect:item->proto.Spells){
        auto* spell=sSpellTemplate.LookupEntry<SpellEntry>(effect.SpellId);
        if(spell && ai::combatcooldowns::AllowCast(ai->bot,spell,true,s.target)){ai->issued=true;return true;}
    }return false;
}
'''+block(fsm,'    static bool TickPlannedBurst(')+'\n'
native='bool NativeCold(SpellEntry const& entry){'+predicate(core.read_text(), 'case 11958:')+'return cdCheck(entry);}\n'
native+='bool NativeReadiness(SpellEntry const& entry){'+predicate(core.read_text(), 'case 23989:')+'return cdCheck(entry);}\n'
native+='bool NativePreparation(SpellEntry const& entry){'+predicate(rogue.read_text(), 'struct Preparation')+'return cdCheck(entry);}\n'
out=args.output_dir;out.mkdir(parents=True,exist_ok=True)
test=out/'runtime.cpp';test.write_text(stubs+declarations+body+emitter+native+main)
exe=out/'runtime'
subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-fno-pie','-no-pie','-I'+str(module),str(test),'-o',str(exe)],check=True)
result=subprocess.run([str(exe)],text=True,capture_output=True)
if result.returncode:
    print(result.stdout+result.stderr)
    result.check_returncode()
print(result.stdout.strip())
evidence={'production_sha256':hashlib.sha256(source.read_bytes()).hexdigest(),
          'core_sha256':hashlib.sha256(core.read_bytes()).hexdigest(),
          'fixture':str(test),'result':result.stdout.strip(),'verification':'offline world/DBC stubs, ASan/UBSan'}
(out/'result.json').write_text(json.dumps(evidence,indent=2)+'\n')
