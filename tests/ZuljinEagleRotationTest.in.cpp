#include <algorithm>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <initializer_list>
#include <iostream>
#include <string>
#include <vector>
using uint32 = uint32_t;
enum {CLASS_HUNTER = 3, CLASS_SHAMAN = 7, CLASS_MAGE = 8, CLASS_WARLOCK = 9};
enum class Spec {Frost, Arcane, Fire, Survival, BeastMastery, Arms, Fury, Combat,
    Assassination, Subtlety, Retribution, Elemental, Enhancement, Shadow, Feral,
    Balance, Restoration, Destruction, Affliction, Demonology};
enum class State {Idle, Recover, Aoe, Burst, Approach, Maintain, Raid};
enum class ThreatLevel {Open};
namespace ai { namespace dpsfsm { enum class TickResult {Decline, Acted, Hold}; } }
using ai::dpsfsm::TickResult;
struct Unit {float GetPositionX() const{return 0;}float GetPositionY() const{return 0;}float GetPositionZ() const{return 0;}} target;
struct Player : Unit {
    int cls = CLASS_WARLOCK;
    bool casting = false, gcd = false;
    int getClass() const{return cls;}
    uint32 GetGUIDLow() const{return 1;}
    bool IsNonMeleeSpellCasted(bool,bool,bool) const{return casting;}
    bool HasGCD(void*) const{return gcd;}
} bot;
struct PlayerbotAI {
    bool issued = false, melee = false;
    Player* GetBot(){return &bot;}
    bool SkillIssuedThisTick(){return issued;}
    bool IsMelee(Player*){return melee;}
} testAI;
struct BotMem {Spec spec = Spec::Destruction; State state = State::Maintain;
    time_t lastBurst = time(nullptr), burstUntil = 0;
    bool castThisTick = false;};
struct Snapshot {Player* bot;Unit* target;float power = 100;bool moving = false,
    multiReady = false, killCommandReady = false;};
struct SpellEntry {uint32 Id;bool periodic, channel;char const* SpellName[1];};
SpellEntry dot{1,true,false,{"corruption"}}, missile{2,true,true,{"arcane missiles"}}, wand{3,false,false,{"shoot"}};
struct Spell {Spell(Player*,SpellEntry const*,bool){}};
bool eagle = true, potionReady = false, viper = false, resource = false, petAction = false;
unsigned autoChecks = 0;
std::vector<std::string> events;
namespace zuljin {
bool Eagle(Player*){return eagle;}
bool PeriodicOffense(SpellEntry const* s){return s->periodic;}
std::vector<SpellEntry const*> EagleDamageSpells(Player*,Unit*){return {&dot,&missile,&wand};}
bool EagleNeedsDirectHeal(float,float){return false;}
}
namespace WorldTimer {uint32 getMSTime(){return 10;}}
double TP(BotMem*,char const*,double value){return value;}
int AoeCount30(Snapshot&,BotMem*){return 1;}
int AoEPack(BotMem*){return 3;}
float RangedDistance(Snapshot const&){return 20;}
namespace partypos {float RangedRotationRange(Player*,float value){return value;}}
bool IsChanneledSpell(SpellEntry const* s){return s->channel;}
int GetSpellDuration(SpellEntry const*){return 5000;}
uint32 GetSpellCastTime(SpellEntry const*,Player*,Spell*){return 0;}
float FillExpectedDamage(Snapshot&,SpellEntry const* s){return s->Id==1 ? 1000 : 500;}
bool CastChecked(PlayerbotAI*,BotMem* m,Snapshot&,char const* name,Unit*,void*,bool,uint32){
    events.push_back(std::string("damage:")+name);m->castThisTick=true;return true;
}
struct HealTgt {};
void HealCollectTargets(PlayerbotAI*,BotMem*,Snapshot&,std::vector<HealTgt>&,bool){}
HealTgt const* HealLowestCurrent(std::vector<HealTgt> const&,float&){return nullptr;}
bool HealCastNamed(PlayerbotAI*,BotMem*,Snapshot&,char const*,HealTgt const&,State){return false;}
struct Logger {template<class...T>void outError(T...) {}}sLog;
bool HunterEnsureAutoShot(PlayerbotAI*,BotMem*,Snapshot&){++autoChecks;return true;}
uint32 SpellId(PlayerbotAI*,Player*,BotMem*,char const*){return 1;}
bool Ready(Player*,uint32){return false;}
namespace ai {Unit* FindDispelEnemy(PlayerbotAI*,std::string&,bool){return nullptr;}}
bool UseManaPotion(BotMem*,Snapshot&){if(!potionReady)return false;events.push_back("potion");potionReady=false;return true;}
bool HunterPetGuard(PlayerbotAI*,BotMem*,Snapshot&){return petAction;}
ThreatLevel EvalThreat(BotMem*,Snapshot&){return ThreatLevel::Open;}
int AuraStacks(PlayerbotAI*,Player*,BotMem*,char const*,Player*){return viper ? 1 : 0;}
bool TryCastSelf(PlayerbotAI*,BotMem* m,Snapshot&,char const* name){
    events.push_back(name);viper=std::string(name)=="aspect of the viper";m->castThisTick=true;return true;
}
bool TryCast(PlayerbotAI*,BotMem* m,Snapshot&,char const* name,Unit*){events.push_back(name);m->castThisTick=true;return true;}
void CommandPetAttack(Snapshot&){}
bool TryCastAt(PlayerbotAI*,BotMem*,Snapshot&,char const*,float,float,float,Unit*){return false;}
bool CastFirst(PlayerbotAI*,BotMem*,Snapshot&,std::initializer_list<char const*>){return false;}
bool PetPresent(Snapshot&){return true;}
bool UseTrinket(PlayerbotAI*,BotMem*,Snapshot&){return false;}
TickResult TickHunterMaintain(PlayerbotAI*,BotMem* m,Snapshot&){events.push_back("hunter-output");m->castThisTick=true;return TickResult::Acted;}
@EVAL_HUNTER@
@HUNTER@
@EAGLE_DAMAGE@
TickResult Ordinary(BotMem* m,char const* name){
    events.push_back(name);
    // Actions own their return contract even if an item/action does not set the
    // FSM's cast flag. A second offensive cast must not be injected afterward.
    return resource ? TickResult::Acted : TickResult::Decline;
}
#define CLASS_TICK(name) TickResult name(PlayerbotAI*,BotMem* m,Snapshot&){return Ordinary(m,#name);}
CLASS_TICK(TickFrostFsm) CLASS_TICK(TickArcaneFsm) CLASS_TICK(TickFireFsm)
CLASS_TICK(TickWarriorFsm) CLASS_TICK(TickRogueFsm) CLASS_TICK(TickRetFsm)
CLASS_TICK(TickShamanFsm) CLASS_TICK(TickShadowFsm) CLASS_TICK(TickDruidFsm)
CLASS_TICK(TickWarlockFsm) CLASS_TICK(TickWarlockDotsFsm)
bool IsHunterSpec(Spec spec){return spec==Spec::Survival || spec==Spec::BeastMastery;}
TickResult Dispatch(PlayerbotAI* ai,BotMem* m,Snapshot& s){
    bool warriorFsm=false,rogueFsm=false,retFsm=false,shamanFsm=m->spec==Spec::Elemental,
        priestFsm=m->spec==Spec::Shadow,druidFsm=m->spec==Spec::Balance;
    @DISPATCH@
    return fsmResult;
}
unsigned checks=0,failures=0;
void check(bool value,char const* why){++checks;if(!value){++failures;std::cerr<<why<<'\n';}}
void reset(BotMem& m){m=BotMem{};events.clear();autoChecks=0;potionReady=false;viper=false;resource=false;petAction=false;bot.casting=bot.gcd=false;testAI.issued=false;eagle=true;}
int main(){
    BotMem m;Snapshot s{&bot,&target};
    for(Spec spec:{Spec::Frost,Spec::Arcane,Spec::Fire,Spec::Destruction,Spec::Affliction,Spec::Demonology,Spec::Shadow,Spec::Balance,Spec::Elemental}){
        reset(m);m.spec=spec;resource=true;
        check(Dispatch(&testAI,&m,s)==TickResult::Acted,"ordinary utility/resource action succeeds");
        check(events.size()==1 && events[0].find("damage:")!=0,"Eagle damage cannot preempt or follow an action that consumed this tick");
        reset(m);m.spec=spec;
        check(Dispatch(&testAI,&m,s)==TickResult::Acted,"safe Eagle offense fills an otherwise unused opportunity");
        check(events.size()==2 && events[0].find("Tick")==0 && events[1]=="damage:corruption","ordinary rotation runs before Eagle safe spell candidates");
    }
    reset(m);bot.casting=true;
    check(!TryZuljinEagleDamage(&testAI,&m,s)&&events.empty(),"existing channel is preserved");
    bot.casting=false;bot.gcd=true;
    check(!TryZuljinEagleDamage(&testAI,&m,s)&&events.empty(),"GCD is preserved");
    bot.gcd=false;testAI.issued=true;
    check(!TryZuljinEagleDamage(&testAI,&m,s)&&events.empty(),"a native issued skill is preserved");
    testAI.issued=false;eagle=false;
    check(!TryZuljinEagleDamage(&testAI,&m,s)&&events.empty(),"other phases do not use Eagle replacement");
    reset(m);m.spec=Spec::BeastMastery;bot.cls=CLASS_HUNTER;s.power=4;potionReady=true;
    check(TickHunterFsm(&testAI,&m,s)==TickResult::Acted&&events==std::vector<std::string>{"potion"},"hunter uses available mana potion before resource starvation");
    check(autoChecks==2,"hunter restores auto shot after a potion");
    reset(m);m.spec=Spec::BeastMastery;s.power=9;
    check(TickHunterFsm(&testAI,&m,s)==TickResult::Acted&&events==std::vector<std::string>{"aspect of the viper"},"hunter enters Viper with potion unavailable");
    check(m.state==State::Recover&&autoChecks==2,"hunter recovery retains automatic shots");
    events.clear();m.castThisTick=false;s.power=20;
    check(TickHunterFsm(&testAI,&m,s)==TickResult::Acted&&viper&&events==std::vector<std::string>{"shoot"},"hunter stays in Viper until recovery exit");
    events.clear();m.castThisTick=false;s.power=35;
    check(TickHunterFsm(&testAI,&m,s)==TickResult::Acted&&!viper&&events==std::vector<std::string>{"aspect of the hawk"},"hunter returns to damage aspect after recovering mana");
    reset(m);m.spec=Spec::Survival;m.state=State::Recover;viper=true;s.power=35;
    check(TickHunterFsm(&testAI,&m,s)==TickResult::Acted&&events==std::vector<std::string>{"aspect of the monkey"},"Survival keeps the existing preferred aspect policy");
    std::cout<<"checks="<<checks<<" failures="<<failures<<'\n';return failures?1:0;
}
