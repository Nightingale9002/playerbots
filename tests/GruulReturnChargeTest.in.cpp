#include "game/MotionGenerators/MovementOwnership.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <limits>
#include <string>
#include <utility>
using uint32=unsigned;
constexpr unsigned CLASS_DRUID=11,CLASS_WARRIOR=1,FORM_BEAR=5,FORM_DIREBEAR=8;
constexpr unsigned MAX_EFFECT_INDEX=3,SPELL_EFFECT_CHARGE=96,EFFECT_MASK_ALL=7;
constexpr float BASE_CHARGE_SPEED=42;
using SpellCastResult=int;constexpr int SPELL_CAST_OK=0;
struct Position {float x=8,y=3,z=2;};
struct Point {float x=0,y=0,z=0;};
struct Player;struct PlayerbotAI;
struct Unit {
    Unit* victim=nullptr;
    void GetFirstCollisionPosition(Position& p,float,float){p={8,3,2};}
    float GetCombatReach(){return 7;}float GetAngle(Player*){return 0;}
};
using Creature=Unit;
struct MotionMaster {
    bool allowed=true;bool CanChangeMovement(){return allowed;}
    struct MovementScope {MovementScope(MotionMaster&,MovementOwner){}};
};
struct Player:Unit {
    PlayerbotAI* ai=nullptr;MotionMaster motion;unsigned klass=CLASS_DRUID,form=FORM_DIREBEAR;
    bool tank=true,learned=true,ready=true,gcd=false;
    PlayerbotAI* GetPlayerbotAI(){return ai;}unsigned getClass(){return klass;}
    unsigned GetShapeshiftForm(){return form;}bool HasSpell(unsigned){return learned;}
    bool IsSpellReady(unsigned){return ready;}bool HasGCD(void*){return gcd;}
    MotionMaster* GetMotionMaster(){return &motion;}unsigned GetInstanceId(){return 15;}unsigned GetGUIDLow(){return 56;}
};
struct Value {unsigned Get(){return 16979;}};
struct Context {Value value;std::string last;
    template<class T>Value* GetValue(char const*,char const* name){last=name;return &value;}};
struct PlayerbotAI {
    Player* bot=nullptr;Context context;bool policy=true,range=true,rage=true,los=true,nativeSuccess=true;
    unsigned probes=0,casts=0;Player* GetBot(){return bot;}Context* GetAiObjectContext(){return &context;}
    static bool IsTank(Player* p){return p->tank;}
    template<class... T>bool CanCastSpell(unsigned,Unit*,T...){++probes;return policy&&range&&rage&&los;}
    bool CastSpell(unsigned,Unit*){++casts;return nativeSuccess;}
};
struct SpellEntry {std::array<unsigned,3> Effect{SPELL_EFFECT_CHARGE,0,0};float speed=0;};
struct Template {SpellEntry spell;template<class T>SpellEntry* LookupEntry(unsigned){return &spell;}}sSpellTemplate;
unsigned GetSpellCastTime(SpellEntry const*,Player*){return 0;}
struct Logger {template<class... T>void outString(char const*,T...){}}sLog;
namespace ai::combatmovement {struct State {int bossCarry=1;};State state;State& StateOf(Player*){return state;}}
namespace ai::tankcarry {void Stop(Player*,int& carry,MovementOwner){carry=0;}}
namespace ai::botmove {unsigned faces=0;void Face(Player*,Unit*){++faces;}
    void StopOwned(Player*,MovementOwner){}bool Reserve(Player* p,MovementOwner){return p->motion.allowed;}}
namespace ai::gruul {
struct Goal {Point point;bool valid=false;unsigned spell=0;};
struct State {bool repairPending=false;unsigned updated=20;};
struct Member {bool returnChargePending=true,knockbackSeen=true;unsigned skill=0;
    Goal goal;bool proposalMade=true,proposalValid=true;unsigned scatterCandidate=10;};
bool routeAllowed=true;unsigned routes=0;
bool Route(Player*,Point point,State&,float,Goal& goal,bool,bool){++routes;goal.point=point;goal.valid=routeAllowed;return routeAllowed;}
void Hazards(PlayerbotAI*,State&){}
@CAST@
@GOAL@
@SKILL@
@RETURN@
}
unsigned checks=0;
void Check(bool ok,char const* why){++checks;if(!ok){std::fprintf(stderr,"%s\n",why);std::abort();}}
struct World {
    Player bear;Creature boss;PlayerbotAI ai;ai::gruul::State state;ai::gruul::Member member;
    World(){bear.ai=&ai;ai.bot=&bear;boss.victim=&bear;ai::gruul::routeAllowed=true;ai::gruul::routes=0;}
    bool Return(){return ai::gruul::BearReturnCharge(&ai,&boss,state,member);}
};
int main(){
    {World w;ai::movementplanning::Frame deferred(false);
        Check(w.Return()&&w.ai.casts==1,"knockback charge remains immediate between movement planning frames");
        Check(!ai::movementplanning::Frame::Allowed(),"native skill restores the ordinary movement cadence");}
    for(unsigned form:{FORM_BEAR,FORM_DIREBEAR}){
        World w;w.bear.form=form;
        Check(w.Return(),"both bear forms return even when the boss still attacks this tank");
        Check(w.ai.casts==1&&w.ai.context.last=="feral charge","return uses one native learned Feral Charge");
        Check(w.member.skill==16979&&!w.member.returnChargePending,"successful return consumes this knockback intent");
        Check(w.state.repairPending&&!w.state.updated&&!w.member.goal.valid,"charge invalidates stale walking proposals");
        Check(!w.Return()&&w.ai.casts==1,"a successful charge is never repeated for the same knockback");
    }
    {World w;w.member.knockbackSeen=false;Check(!w.Return()&&!w.ai.casts,"ground slam launch alone does not charge before knockback");}
    {World w;w.member.returnChargePending=false;Check(!w.Return()&&!w.ai.casts,"ordinary combat has no forced return charge");}
    {World w;w.bear.form=1;Check(!w.Return()&&!w.ai.casts,"cat or caster form does not cast bear charge");}
    {World w;w.bear.tank=false;Check(!w.Return()&&!w.ai.casts,"a non-tank druid does not use the tank return");}
    {World w;w.bear.klass=CLASS_WARRIOR;Check(!w.Return()&&!w.ai.casts,"bear return does not change warrior policy");}
    {World w;w.bear.ready=false;Check(!w.Return()&&!w.ai.probes&&!w.ai.casts,"cooldown is rejected before spell admission or native cast");}
    {World w;w.bear.gcd=true;Check(!w.Return()&&!w.ai.probes&&!w.ai.casts,"GCD does not attempt a charge");}
    {World w;w.bear.learned=false;Check(!w.Return()&&!w.ai.casts,"unknown charge is not attempted");}
    {World w;w.ai.policy=false;Check(!w.Return()&&!w.ai.casts,"policy refusal never attempts the native cast");}
    {World w;w.ai.range=false;Check(!w.Return()&&!w.ai.casts,"native range refusal never casts");}
    {World w;w.ai.rage=false;Check(!w.Return()&&!w.ai.casts,"native rage refusal never casts");}
    {World w;w.ai.los=false;Check(!w.Return()&&!w.ai.casts,"native LOS refusal never casts");}
    {World w;ai::gruul::routeAllowed=false;Check(!w.Return()&&!w.ai.casts,"unsafe or missing navigation route never casts");}
    {World w;w.bear.motion.allowed=false;Check(!w.Return()&&!w.ai.casts,"higher movement owner prevents return");}
    {World w;w.ai.nativeSuccess=false;Check(!w.Return()&&w.ai.casts==1&&w.member.returnChargePending,"native failure retains knockback intent");
        w.bear.ready=false;Check(!w.Return()&&w.ai.casts==1,"retry never casts while cooldown is active");
        w.bear.ready=true;w.ai.policy=false;Check(!w.Return()&&w.ai.casts==1,"retry never casts after policy refusal");
        w.ai.policy=true;w.ai.nativeSuccess=true;Check(w.Return()&&w.ai.casts==2,"next eligible tick retries the native charge immediately");
        Check(!w.Return()&&w.ai.casts==2,"successful retry consumes this knockback intent");}
    std::printf("%u charge checks passed\n",checks);
}
