#!/usr/bin/env python3
"""Exercise real skull/priority selection and preemption with an explicit world.

Run in local WSL with g++. Production admission, skull identity, damage tier,
damage selection, CC release queue and the complete FSM preemption function are
extracted verbatim. Perception, encounter answers, threat and engine mutations
are fixtures. This is an offline regression, not gameplay or a whole FSM tick.
The pre-fix tier/CC rules, with independent skull precedence removed, form a
retained negative control. Gauntlet script order is a separate tier-5 sort key.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


def block(source, marker):
    """Extract a balanced block, ignoring braces inside comments and literals."""
    start = source.index(marker)
    brace = source.index('{', start)
    depth, pos, mode = 1, brace + 1, ''
    while depth:
        if pos >= len(source):
            raise ValueError('Unclosed block: ' + marker)
        char, pair = source[pos], source[pos:pos + 2]
        if mode == '//':
            if char == '\n':
                mode = ''
        elif mode == '/*':
            if pair == '*/':
                mode = ''
                pos += 1
        elif mode in ('"', "'"):
            if char == '\\':
                pos += 1
            elif char == mode:
                mode = ''
        elif pair in ('//', '/*'):
            mode = pair
            pos += 1
        elif char in ('"', "'"):
            mode = char
        elif char == '{':
            depth += 1
        elif char == '}':
            depth -= 1
        pos += 1
    return source[start:pos]


STUB = r'''
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <list>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "playerbot/TargetRulePolicy.h"
namespace targetpolicy=ai::targetpolicy;
using uint8=uint8_t;using uint32=uint32_t;using int32=int32_t;
struct ObjectGuid {
 uint32 value=0;ObjectGuid(uint32 v=0):value(v){}void Clear(){value=0;}
 bool operator==(ObjectGuid v)const{return value==v.value;}
 bool operator!=(ObjectGuid v)const{return value!=v.value;}
 bool operator<(ObjectGuid v)const{return value<v.value;}
 explicit operator bool()const{return value!=0;}
};
constexpr int TYPEID_UNIT=1,TYPEID_PLAYER=2,REACT_PASSIVE=0;
constexpr int CLASS_HUNTER=3,CLASS_WARLOCK=9,DIST_CALC_COMBAT_REACH=0,DIST_CALC_NONE=1;
constexpr int MECHANIC_BANISH=18,MECHANIC_INVULNERABILITY=25,MECHANIC_IMMUNE_SHIELD=29;
constexpr int UNIT_STAT_FOLLOW=1,UNIT_STAT_CHASE=2,NPC_AKILZON=23574,NPC_HATCHLING=23598;
constexpr uint32 SPELL_SCHOOL_NORMAL=0,MAX_SPELL_SCHOOL=7;
enum SpellSchoolMask {SPELL_SCHOOL_MASK_ALL=127};
enum class BotState {BOT_STATE_COMBAT};enum class DecisionMode {Fsm=5};
struct SpellEntry {uint32 Mechanic=0,mechanics=0;};
uint32 GetAllSpellMechanicMask(SpellEntry const* spell){return spell->mechanics;}
struct SpellAuraHolder {SpellEntry const* info=nullptr;bool positive=false;
 SpellEntry const* GetSpellProto()const{return info;}bool IsPositive()const{return positive;}};
struct UnitAI {int react=1;bool HasReactState(int state)const{return react==state;}};
struct CombatManager {bool evade=false;bool IsInEvadeMode(){return evade;}};
struct Player;struct PlayerbotAI;
struct Unit {
 virtual ~Unit()=default;
 uint32 guid=1,entry=1,map=1,immune=0;int type=TYPEID_UNIT,rank=0;unsigned ignore=0;
 bool alive=true,world=true,attackable=true,engaged=true,allowed=true,focusAllowed=true,
  charmed=false,team=false,melee=true,breakable=false,protectedControl=false,starProtected=false,
  pendingControl=false,longControl=false,threatHold=false,gauntletHeld=false,hatcher=false;
 int gauntletRank=-1,gauntletOrder=0;float distance=5,health=100;CombatManager combat;UnitAI unitAI;
 std::map<uint32,SpellAuraHolder*> auras;
 bool IsAlive(){return alive;}bool IsInWorld(){return world;}bool IsInCombat(){return engaged;}
 bool IsInMap(Unit* other){return map==other->map;}int GetTypeId(){return type;}
 bool IsPlayer(){return type==TYPEID_PLAYER;}bool IsCreature(){return type==TYPEID_UNIT;}
 bool IsInTeam(Player*,bool){return team;}uint32 GetEntry(){return entry;}
 uint32 GetMapId(){return map;}uint32 GetGUIDLow(){return guid;}uint32 GetInstanceId(){return 1;}
 ObjectGuid GetObjectGuid(){return guid;}UnitAI const* AI(){return &unitAI;}
 bool CanEnterCombat(){return true;}CombatManager& GetCombatManager(){return combat;}
 auto const& GetSpellAuraHolderMap(){return auras;}
 bool IsImmuneToDamage(SpellSchoolMask mask){return (immune&uint32(mask))!=0;}
 float GetHealth(){return health;}float GetMaxHealth(){return 100;}float GetHealthPercent(){return health;}
 char const* GetName(){return "fixture";}
};
struct CreatureInfo {uint32 SchoolImmuneMask=0;};
struct Creature:Unit {CreatureInfo info;CreatureInfo* GetCreatureInfo(){return &info;}
 bool IsCritter(){return false;}};
struct GroupReference {Player* player=nullptr;GroupReference* following=nullptr;
 Player* getSource(){return player;}GroupReference* next(){return following;}};
struct Group {ObjectGuid skull;bool playerSet=true;GroupReference* first=nullptr;
 ObjectGuid GetTargetIcon(int){return skull;}bool IsPlayerTargetIcon(int){return playerSet;}
 GroupReference* GetFirstMember(){return first;}};
struct Map {};
struct Player:Unit {
 Group* group=nullptr;PlayerbotAI* ai=nullptr;Unit* victim=nullptr;bool tank=false,mounted=false;
 ObjectGuid selected;int attacks=0;Map mapObject;
 std::set<Unit*> incoming;std::set<Unit*> const& getAttackers(){return incoming;}
 Player(){type=TYPEID_PLAYER;guid=101;}
 PlayerbotAI* GetPlayerbotAI(){return ai;}Group* GetGroup(){return group;}
 Unit* GetVictim(){return victim;}Map* GetMap(){return &mapObject;}
 bool CanAttack(Unit* u){return u&&u->attackable;}bool IsMounted(){return mounted;}
 void Unmount(){mounted=false;}int getClass(){return CLASS_WARLOCK;}
 bool IsWithinLOSInMap(Unit*,bool){return true;}
 float GetDistance(Unit* u,bool=false,int=0){return u->distance;}
 bool Attack(Unit* u,bool){++attacks;victim=u;return true;}
 void AttackStop(){victim=nullptr;}void InterruptNonMeleeSpells(bool){}
 void clearUnitState(int){}void SetSelectionGuid(ObjectGuid id){selected=id;}
};
struct Context {std::map<std::string,ObjectGuid> values;};
template<class T>void AiSetValue(Context* c,std::string const& name,T value){c->values[name]=value;}
struct PlayerbotAI {
 Player* bot=nullptr;bool aoe=false;ObjectGuid mark;Context context;std::vector<Unit*> attackers;
 Player* GetBot(){return bot;}Context* GetAiObjectContext(){return &context;}
 static bool IsTank(Player* p){return p->tank;}bool HasStrategy(char const*,BotState){return aoe;}
 Unit* GetUnit(ObjectGuid guid){for(Unit* u:attackers)if(u->GetObjectGuid()==guid)return u;return nullptr;}
 void StopMoving(){}
};
struct ThreatManager {float getThreat(Player*){return 20;}};
struct {bool IsCharmed(Unit* u){return u->charmed;}bool IsHostileTo(Player*,Unit*){return true;}}sServerFacade;
struct {float sightDistance=60;}sPlayerbotAIConfig;
struct {template<class...Args>void outError(char const*,Args...){}}sLog;
struct PullStrategy {static PullStrategy* Get(PlayerbotAI*){return nullptr;}
 bool IsManualPullTarget(Unit*){return false;}};
namespace kaelthas {
 bool MayFocusPhoenix(Player*,Unit* u){return !u||u->focusAllowed;}
 bool AllowsTarget(Player*,Unit* u){return u->allowed;}
}
namespace delrissa {bool AllowsDamage(Player*,Unit*){return true;}bool ReleasedFocus(Player*,Unit*){return false;}}
namespace malacrass {bool AllowsDamage(Player*,Unit*){return true;}}
namespace janalai {bool active=false;bool AllowsTarget(Player*,Unit*){return true;}
 bool IsHatcher(Unit* u){return u->hatcher;}bool ActiveInstance(Player*){return active;}}
namespace vexallus {bool AllowsTarget(Unit*,Player*){return true;}}
namespace akilzon {bool OpeningHeld(Player*,Unit*){return false;}
 bool GauntletDamageHeld(Player*,Unit* u){return u&&u->gauntletHeld;}
 int GauntletDamagePriority(Player*,Unit* u){return u?u->gauntletRank:-1;}
 int GauntletDamageOrder(Player*,Unit* u){return u?u->gauntletOrder:0;}
 bool GauntletMountedAdvance(Player*){return false;}}
namespace kargath {bool AllowsTarget(Player*,Unit*){return true;}}
namespace partypos {constexpr int ROLE_RANGED=1;
 float UsableCombatRange(Player*,Unit*,int){return 35;}float HunterMinimumShotCenterRange(Player*,Unit*){return 5;}
 bool EngagedByParty(Player*,Unit* u){return u->engaged;}}
namespace partycontrol {bool HasLongControl(Unit* u){return u->longControl;}
 bool PendingLongControl(Player*,Unit*,Unit* u){return u->pendingControl;}}
int PriorityTargetRank(Unit* u){return u?u->rank:0;}
struct PossibleAttackTargetsValue {
 Player* bot=nullptr;PlayerbotAI* ai=nullptr;
 void RankCandidates(std::list<ObjectGuid>&);
 static int PriorityRankOf(Unit* u){return u->rank;}
 static targetpolicy::IgnoreMode IgnoreModeOf(Unit* u){return targetpolicy::FromStorage(u->ignore);}
 static bool AllowsIdleTarget(Unit*,Player*);static bool IsFocusEligible(Unit*,Player*);
 static bool IsSkullMarked(Unit*,Player*);static bool IsPlayerSkullMarked(Unit*,Player*);
 static bool IsOrderedFocus(Unit*,Player*);static bool HasIgnoreCCRti(Unit*,Player*);
 static bool AllowsTargetWithoutControl(Unit*,Player*);static bool AllowsTarget(Unit*,Player*);
 static bool AllowsDamageTarget(Unit*,Player*);static bool IsImmuneToDamage(Unit*,Player*);
 static bool ProtectBreakableCC(Unit*,Player*);static int ThreatTier(Unit*,Player*);
 static int CompareFocusPriority(Unit*,Unit*,Player*);
 static bool HasBreakableCC(Unit* u,Player*){return u->breakable;}
 static bool ProtectStar(Unit* u,Player*){return u->starProtected;}
 static bool ShouldProtectCrowdControl(Unit* u,Player*){return u->protectedControl;}
 static bool IsMeleeAttacker(Unit* u){return u->melee;}
 static bool IsEngagedFocusSummon(Unit*,Player*){return false;}
};
struct FindNonCcTargetStrategy {PlayerbotAI* ai;Unit* result=nullptr;
 explicit FindNonCcTargetStrategy(PlayerbotAI* a):ai(a){}virtual ~FindNonCcTargetStrategy()=default;
 virtual void CheckAttacker(Unit*,ThreatManager*){}Unit* GetResult(){return result;}
 bool IsCcTarget(Unit* u){return u->starProtected;}
};
struct RtiTargetValue {PlayerbotAI* ai=nullptr;
 static int GetRtiIndex(std::string const&){return 7;}ObjectGuid Calculate(){return ai->mark;}};
// ACTUAL_ADMISSION
// ACTUAL_TIER
// ACTUAL_FOCUS_COMPARATOR
// ACTUAL_RANK_CANDIDATES
// ACTUAL_TANK_FOCUS
// ACTUAL_DPS_STRATEGY
struct TargetValue {static Unit* FindTarget(FindDpsThreatTargetStrategy* strategy){
 ThreatManager threat;for(Unit* u:strategy->ai->attackers)
  if(u->alive&&u->world&&u->attackable)strategy->CheckAttacker(u,&threat);
 return strategy->GetResult();}};
struct DpsTargetValue:RtiTargetValue {ObjectGuid Calculate();};
// ACTUAL_DPS_VALUE
// ACTUAL_TANK_COMPARATOR
using WorldObject=Unit;std::list<Unit*> nearby;
namespace MaNGOS {struct AnyUnfriendlyUnitInObjectRangeCheck {AnyUnfriendlyUnitInObjectRangeCheck(Player*,float){}};
 template<class T>struct UnitListSearcher {std::list<Unit*>& units;
  UnitListSearcher(std::list<Unit*>& u,T&):units(u){}};}
namespace Cell {template<class T>void VisitAllObjects(WorldObject const*,T& search,float){search.units=nearby;}}
// ACTUAL_CC_KILL
std::vector<Unit*> world;Unit* groupFocus=nullptr;
void CountHostilesNear(PlayerbotAI*,Player*,float,std::vector<Unit*>* out,bool,bool){*out=world;}
bool IsEngagedHostile(Unit* u){return u->engaged;}
struct AttackAction {static bool WaitingForTankThreat(PlayerbotAI*,Player*,Unit* u){return u->threatHold;}};
struct BotMem {int mode=5,spec=0;std::set<ObjectGuid> priorityPreempted;ObjectGuid priorityFocus;
 uint32 lastDecisionMs=100,prio5FailLogAt=0,prio5Preempts=0;};
struct Snapshot {};
namespace WorldTimer {uint32 getMSTime(){return 1000;}uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}}
bool SkipEngine(uint32){return false;}Unit* GetGroupFocus(Map*,uint32,uint32){return groupFocus;}
bool IsMeleeSpec(int){return true;}
namespace behavoraudit {enum class Kind {Target};void Note(Player*,Kind,char const*,char const*,char const*){}}
void BuildSnapshot(PlayerbotAI*,BotMem*,Snapshot&){}void CommandPetAttack(Snapshot&){}
// ACTUAL_PREEMPT
int checks=0,failures=0;
void check(bool result,char const* name){++checks;if(!result){++failures;std::cout<<"FAIL "<<name<<'\n';}}
struct Fixture {
 Player bot;PlayerbotAI ai;Group group;GroupReference ref;Creature skull,prio,other;BotMem mem;Snapshot snapshot;
 Fixture(){bot.ai=&ai;bot.group=&group;ai.bot=&bot;skull.guid=1;prio.guid=2;other.guid=3;
  skull.rank=0;prio.rank=5;other.rank=2;group.skull=skull.guid;
  ai.attackers={&skull,&prio,&other};world=ai.attackers;nearby={&skull,&prio,&other};
  ref.player=&bot;group.first=&ref;bot.incoming={&skull,&prio,&other};
  bot.victim=&skull;groupFocus=nullptr;janalai::active=false;}
 bool preempt(){return TryPriorityPreempt(&ai,&mem,snapshot);}
 Unit* value(){DpsTargetValue value;value.ai=&ai;return ai.GetUnit(value.Calculate());}
};
int main(){
 for(int rank=0;rank<=5;++rank){Fixture f;f.skull.rank=rank;
  check(PossibleAttackTargetsValue::ThreatTier(&f.skull,&f.bot)==5,"skull stays within legal 0..5 tier domain");
  check(PossibleAttackTargetsValue::CompareFocusPriority(&f.skull,&f.prio,&f.bot)>0,"independent skull condition outranks every legal DB rank");
  check(f.value()==&f.skull,"DPS value prefers skull over prio5");
  check(FindTankFocusTarget(&f.bot)==&f.skull,"published tank focus prefers skull over prio5");
  check(!f.preempt()&&f.bot.victim==&f.skull,"prio5 cannot preempt an admitted skull");
  f.bot.victim=&f.prio;check(f.preempt()&&f.bot.victim==&f.skull,"skull preempts prio5");
  check(ControlKillTarget(&f.bot,nullptr)==&f.skull,"CC kill queue follows skull before DB rank");
 }
 {Fixture f;f.bot.victim=&f.prio;
  for(int tick=0;tick<40;++tick){
   f.preempt();check(f.bot.victim==&f.skull,"multi-tick preemption retains skull");
   check(f.value()==&f.skull,"multi-tick DPS reselection agrees");
   std::reverse(f.ai.attackers.begin(),f.ai.attackers.end());world=f.ai.attackers;
  }
  check(f.mem.prio5Preempts==1&&f.bot.attacks==1,"stable tick loop switches once");
  check(f.ai.context.values["current target"]==f.skull.GetObjectGuid(),"preempt synchronizes current target");
 }
 {Fixture f;f.ai.attackers={&f.skull};
  // The value cache and live preemption scan can see different candidate sets.
  // Applying their selections in turn reproduces the former two-controller oscillation.
  for(int tick=0;tick<20;++tick){
   check(!f.preempt()&&f.bot.victim==&f.skull,"live scan cannot preempt cached skull focus");
   Unit* selected=f.value();if(f.bot.victim!=selected)f.bot.Attack(selected,true);
   check(f.bot.victim==&f.skull,"cached value and live scan keep the same focus");
  }
  check(f.bot.attacks==0,"different candidate sets cannot oscillate skull versus prio5");
 }
 {Fixture f;f.group.skull=f.other.guid;
  check(f.preempt()&&f.bot.victim==&f.other,"moved skull preempts old skull");
  check(f.value()==&f.other&&ControlKillTarget(&f.bot,nullptr)==&f.other,"moved skull agrees across selectors");
  f.group.skull.Clear();check(f.preempt()&&f.bot.victim==&f.prio,"cancelled skull restores prio5");
  check(f.value()==&f.prio&&ControlKillTarget(&f.bot,nullptr)==&f.prio,"cancelled skull restores normal ordering");
 }
 {Fixture f;f.group.playerSet=false;check(f.value()==&f.skull&&!f.preempt(),"bot-applied actual skull has same damage precedence");}
 {Fixture f;f.skull.alive=false;
  check(!PossibleAttackTargetsValue::IsSkullMarked(&f.skull,&f.bot),"dead skull loses focus eligibility");
  check(f.preempt()&&f.bot.victim==&f.prio,"dead skull allows next valid priority");
  check(ControlKillTarget(&f.bot,nullptr)==&f.prio,"CC queue excludes dead skull");}
 {Fixture f;f.skull.world=false;check(f.preempt()&&f.bot.victim==&f.prio,"unloaded skull is skipped");}
 {Fixture f;f.skull.attackable=false;check(f.preempt()&&f.bot.victim==&f.prio,"unattackable skull is skipped");}
 {Fixture f;f.skull.map=2;check(f.preempt()&&f.bot.victim==&f.prio,"other-map skull loses precedence");}
 {Fixture f;f.skull.combat.evade=true;check(f.preempt()&&f.bot.victim==&f.prio,"evading skull is skipped");}
 for(unsigned ignore:{2u,3u}){Fixture f;f.skull.ignore=ignore;
  check(PossibleAttackTargetsValue::ThreatTier(&f.skull,&f.bot)==-1,"DPS/all ignore rejects skull before tier promotion");
  check(f.preempt()&&f.bot.victim==&f.prio,"DPS/all ignore permits next admitted target");}
 {Fixture f;f.skull.ignore=1;check(!f.preempt(),"tank-only ignore does not reject DPS skull");}
 {Fixture f;f.skull.allowed=false;
  check(PossibleAttackTargetsValue::ThreatTier(&f.skull,&f.bot)==-1,"encounter hard gate precedes skull");
  check(f.preempt()&&f.bot.victim==&f.prio,"encounter-refused skull yields to admitted target");}
 {Fixture f;f.skull.gauntletHeld=true;
  check(PossibleAttackTargetsValue::ThreatTier(&f.skull,&f.bot)==-1,"gauntlet hard hold precedes skull");}
 {Fixture f;f.skull.focusAllowed=false;
  check(PossibleAttackTargetsValue::ThreatTier(&f.skull,&f.bot)==-1,"phoenix focus policy precedes skull");}
 {Fixture f;f.skull.gauntletRank=0;check(PossibleAttackTargetsValue::ThreatTier(&f.skull,&f.bot)==5,"skull does not create an extra gauntlet tier");}
 for(int order:{1,2,3}){Fixture f;f.prio.gauntletRank=5;f.prio.gauntletOrder=order;
  check(f.value()==&f.skull,"skull outranks unmarked automatic gauntlet rank");
  check(!f.preempt()&&f.bot.victim==&f.skull,"automatic gauntlet rank cannot preempt skull");
  f.bot.victim=&f.prio;check(f.preempt()&&f.bot.victim==&f.skull,"skull preempts automatic gauntlet rank");}
 {Fixture f;janalai::active=true;f.skull.entry=NPC_HATCHLING;f.ai.aoe=false;
  check(PossibleAttackTargetsValue::ThreatTier(&f.skull,&f.bot)==5,"skull does not create an extra hatchling tier");}
 {Fixture f;janalai::active=true;f.skull.hatcher=true;
  check(PossibleAttackTargetsValue::ThreatTier(&f.skull,&f.bot)==5,"skull does not create an extra hatcher tier");}
 {Fixture f;f.group.skull.Clear();f.skull.rank=f.prio.rank=f.other.rank=5;
  f.skull.gauntletRank=f.prio.gauntletRank=5;
  f.skull.gauntletOrder=1;f.prio.gauntletOrder=2;
  f.skull.distance=30;f.prio.distance=15;f.other.distance=1;
  auto cmp=[&](Unit* a,Unit* b){return PossibleAttackTargetsValue::CompareFocusPriority(a,b,&f.bot);};
  std::vector<Unit*> nodes{&f.skull,&f.prio,&f.other};
  for(Unit* a:nodes){check(cmp(a,a)==0,"focus comparator is irreflexive");
   for(Unit* b:nodes){check((cmp(a,b)>0)==(cmp(b,a)<0),"focus comparator is antisymmetric");
    for(Unit* c:nodes){
     check(!(cmp(a,b)>0&&cmp(b,c)>0)||cmp(a,c)>0,"focus comparator precedence is transitive across walker/walker/ordinary5");
     check(!(cmp(a,b)==0&&cmp(b,c)==0)||cmp(a,c)==0,"focus comparator equivalence is transitive across walker/walker/ordinary5");
    }
   }
  }
  PossibleAttackTargetsValue sorter;sorter.bot=&f.bot;sorter.ai=&f.ai;
  std::vector<ObjectGuid> permutation{1,2,3};
  do{std::list<ObjectGuid> selected(permutation.begin(),permutation.end());sorter.RankCandidates(selected);
   check(selected==std::list<ObjectGuid>({1,2,3}),"actual candidate sorting keeps walker order before ordinary5 across every permutation");
  }while(std::next_permutation(permutation.begin(),permutation.end()));
  f.bot.victim=&f.other;check(f.value()==&f.skull,"DPS selector follows same-tier script order before current-target stability");
  f.ai.mark=f.other.guid;check(f.value()==&f.skull,"RTI ordinary5 cannot override earlier same-tier walker");
  f.other.health=1;check(FindTankFocusTarget(&f.bot)==&f.skull,"published tank focus follows script order before low health");
  check(f.preempt()&&f.bot.victim==&f.skull,"FSM preemption follows same-tier script order");
  check(!f.preempt()&&f.bot.victim==&f.skull,"same-tier script order remains stable on later ticks");
 }
 {Fixture f;f.group.skull.Clear();f.skull.rank=f.prio.rank=f.other.rank=5;
  f.skull.health=80;f.prio.health=20;f.other.health=50;
  check(FindTankFocusTarget(&f.bot)==&f.prio,"published tank focus retains low-health fallback when focus priorities tie");}
 {Fixture f;f.skull.immune=SPELL_SCHOOL_MASK_ALL;
  check(PossibleAttackTargetsValue::ThreatTier(&f.skull,&f.bot)==-1,"total immunity rejects skull before tier promotion");
  check(f.value()==&f.prio&&f.preempt()&&f.bot.victim==&f.prio,"immune skull falls back consistently");}
 {Fixture f;f.skull.immune=4;
  check(!f.preempt()&&f.value()==&f.skull,"one-school immunity keeps skull damage eligible");}
 {Fixture f;SpellEntry banish;banish.mechanics=1u<<(MECHANIC_BANISH-1);SpellAuraHolder aura{&banish,false};
  f.skull.auras[18647]=&aura;
  check(PossibleAttackTargetsValue::ThreatTier(&f.skull,&f.bot)==-1,"banish immunity remains protected despite skull");
  check(f.preempt()&&f.bot.victim==&f.prio,"banished skull yields to prio5");
  f.skull.auras.clear();check(f.preempt()&&f.bot.victim==&f.skull,"expired banish restores skull focus");}
 {Fixture f;f.skull.starProtected=true;
  check(PossibleAttackTargetsValue::ThreatTier(&f.skull,&f.bot)==-1,"protected control gate precedes skull");
  check(f.preempt()&&f.bot.victim==&f.prio,"protected control yields to valid next target");}
 {Fixture f;f.skull.breakable=true;f.skull.protectedControl=true;
  check(PossibleAttackTargetsValue::HasIgnoreCCRti(&f.skull,&f.bot),"skull retains existing breakable-control release authorization");
  check(!f.preempt()&&f.value()==&f.skull,"breakable CC does not silently override skull release order");
  f.group.skull.Clear();
  check(!PossibleAttackTargetsValue::AllowsDamageTarget(&f.skull,&f.bot),"removing skull restores breakable-control protection");}
 {Fixture f;f.skull.pendingControl=true;
  check(ControlKillTarget(&f.bot,nullptr)==&f.prio,"pending long control stays out of kill queue");}
 {Fixture f;f.skull.longControl=true;
  check(ControlKillTarget(&f.bot,nullptr)==&f.prio,"uncontrolled prio5 precedes controlled skull release");
  f.prio.longControl=f.other.longControl=true;
  check(ControlKillTarget(&f.bot,nullptr)==&f.skull,"all controlled targets release skull first");}
 {Fixture f;f.bot.victim=&f.prio;f.skull.threatHold=true;
  check(!f.preempt()&&f.bot.victim==&f.prio,"skull promotion does not bypass tank threat gate");
  f.skull.threatHold=false;check(f.preempt()&&f.bot.victim==&f.skull,"tank threat opening admits skull");}
 {Fixture f;f.bot.victim=&f.skull;groupFocus=&f.prio;
  check(!f.preempt(),"published tank prio5 focus cannot displace admitted skull");}
 {Fixture f;f.bot.victim=&f.prio;world={&f.prio};groupFocus=&f.skull;
  check(f.preempt()&&f.bot.victim==&f.skull,"published skull focus outranks prio5 even without scan candidate");}
 {Fixture f;TankComparator c;c.result=&f.skull;c.resultDuty=0;
  c.resultTier=PossibleAttackTargetsValue::ThreatTier(&f.skull,&f.bot);
  check(c.IsBetter(2,5,true,5,20),"tank rescuing party member precedes skull");
  check(c.IsBetter(1,0,true,5,20),"tank establishing missing threat precedes skull");
  int const skullTier=c.resultTier;
  c.resultDuty=2;check(!c.IsBetter(0,skullTier,true,5,20),"skull cannot steal tank from rescue duty");
  c.resultDuty=0;c.resultTier=5;c.result=&f.prio;
  c.CheckAttacker(&f.bot,&f.skull,0,skullTier,true,30,20);
  check(c.result==&f.skull,"equal tank duty follows independent skull condition before distance");
  c.CheckAttacker(&f.bot,&f.prio,0,5,true,1,20);
  check(c.result==&f.skull,"equal tank duty cannot replace skull with nearer ordinary5");
  c.CheckAttacker(&f.bot,&f.other,2,2,true,1,20);
  check(c.result==&f.other,"actual tank choice keeps rescue duty before skull");}
 check(targetpolicy::ValidPriority(5)&&!targetpolicy::ValidPriority(6),"independent skull condition does not legalize DB prio6");
 std::cout<<"checks="<<checks<<" failures="<<failures<<'\n';return failures?1:0;
}
'''


def generate(module, possible, manifest):
    def actual(path, marker):
        source = possible if path.endswith('PossibleAttackTargetsValue.cpp') else (module / path).read_text(encoding='utf-8-sig')
        result = block(source, marker)
        manifest.append({'file': path, 'marker': marker,
                         'sha256': hashlib.sha256(result.encode()).hexdigest()})
        return result

    path = 'playerbot/strategy/values/PossibleAttackTargetsValue.cpp'
    admission = '\n'.join(actual(path, marker) for marker in [
        'bool PossibleAttackTargetsValue::IsFocusEligible(',
        'bool PossibleAttackTargetsValue::AllowsIdleTarget(',
        'bool PossibleAttackTargetsValue::IsSkullMarked(',
        'bool PossibleAttackTargetsValue::IsPlayerSkullMarked(',
        'bool PossibleAttackTargetsValue::IsOrderedFocus(',
        'bool PossibleAttackTargetsValue::HasIgnoreCCRti(',
        'bool PossibleAttackTargetsValue::AllowsTargetWithoutControl(',
        'bool PossibleAttackTargetsValue::ProtectBreakableCC(',
        'bool PossibleAttackTargetsValue::AllowsTarget(',
        'bool PossibleAttackTargetsValue::IsImmuneToDamage(',
        'bool PossibleAttackTargetsValue::AllowsDamageTarget(',
    ])
    tank_path = 'playerbot/strategy/values/TankTargetValue.cpp'
    comparator = actual(tank_path, '    bool IsBetter(int duty,')
    selection = actual(tank_path, '    virtual void CheckAttacker(')
    selection = selection[selection.index('        int const priority ='):selection.rfind('    }')]
    comparator = ('struct TankComparator {Unit* result=nullptr;int resultDuty=0,resultTier=0;'
                  'bool resultMelee=true;float resultDistance=5,minThreat=20;\n' + comparator
                  + '\nvoid CheckAttacker(Player* bot,Unit* creature,int duty,int tier,bool melee,float distance,float threat){\n'
                  + selection + '\n}\n};')
    return (STUB.replace('// ACTUAL_ADMISSION', admission)
            .replace('// ACTUAL_TIER', actual(path, 'int PossibleAttackTargetsValue::ThreatTier('))
            .replace('// ACTUAL_FOCUS_COMPARATOR', actual(path, 'int PossibleAttackTargetsValue::CompareFocusPriority('))
            .replace('// ACTUAL_RANK_CANDIDATES', actual(path, 'void PossibleAttackTargetsValue::RankCandidates('))
            .replace('// ACTUAL_TANK_FOCUS', actual('playerbot/DungeonRoute.h', '    inline Creature* FindTankFocusTarget('))
            .replace('// ACTUAL_DPS_STRATEGY', actual('playerbot/strategy/values/LeastHpTargetValue.h',
                                                     'class FindDpsThreatTargetStrategy :') + ';')
            .replace('// ACTUAL_DPS_VALUE', actual('playerbot/strategy/values/DpsTargetValue.cpp',
                                                  'ObjectGuid DpsTargetValue::Calculate('))
            .replace('// ACTUAL_TANK_COMPARATOR', comparator)
            .replace('// ACTUAL_CC_KILL', actual(path, '    Unit* ControlKillTarget('))
            .replace('// ACTUAL_PREEMPT', actual('playerbot/strategy/DpsFsm.cpp',
                                                '    static bool TryPriorityPreempt(')))


def run_fixture(module, output, source, name):
    directory = output / name
    directory.mkdir(parents=True, exist_ok=True)
    cpp, binary = directory / 'actual.cpp', directory / 'SkullPriorityTest'
    cpp.write_text(source, encoding='utf-8')
    built = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                            '-Wno-unused-variable', '-Wno-unused-but-set-variable', '-O1', '-g', '-fsanitize=address,undefined',
                            '-fno-pie', '-no-pie',
                            '-fno-sanitize-recover=all', '-I', str(module), str(cpp), '-o', str(binary)],
                           text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=60)
    (directory / 'compile.log').write_text(built.stdout, encoding='utf-8')
    if built.returncode:
        print(built.stdout, end='')
        raise RuntimeError(name + ' failed to compile')
    result = subprocess.run([str(binary)], text=True, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, timeout=20)
    (directory / 'results.txt').write_text(result.stdout, encoding='utf-8')
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--baseline-ref', default='e45311fb6da11ed6a3bfb484c322ef79dabc98ce',
                        help='original PlayerBots Git revision (immutable pre-fix default)')
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    with tempfile.TemporaryDirectory(prefix='skull-priority-') as temporary:
        output = args.output_dir or Path(temporary)
        output.mkdir(parents=True, exist_ok=True)
        path = 'playerbot/strategy/values/PossibleAttackTargetsValue.cpp'
        source = (module / path).read_text(encoding='utf-8-sig')
        manifest = []
        generated = generate(module, source, manifest)
        current = run_fixture(module, output, generated, 'current')
        print('current: ' + current.stdout.strip().splitlines()[-1], flush=True)
        if current.returncode:
            print(current.stdout, end='')
            return current.returncode
        baseline = subprocess.run(['git', '-C', str(module), 'show', args.baseline_ref + ':' + path],
                                  check=True, text=True, stdout=subprocess.PIPE).stdout
        old_tier = block(baseline, 'int PossibleAttackTargetsValue::ThreatTier(')
        old_cc = block(baseline, '    Unit* ControlKillTarget(')
        negative = generated.replace(block(source, 'int PossibleAttackTargetsValue::ThreatTier('), old_tier)
        negative = negative.replace(block(source, '    Unit* ControlKillTarget('), old_cc)
        negative = negative.replace('if (candidateSkull != currentSkull) return candidateSkull ? 1 : -1;', '')
        result = run_fixture(module, output, negative, 'baseline-negative')
        expected = ['FAIL independent skull condition outranks every legal DB rank',
                    'FAIL prio5 cannot preempt an admitted skull',
                    'FAIL multi-tick preemption retains skull',
                    'FAIL CC kill queue follows skull before DB rank']
        assert result.returncode != 0 and all(item in result.stdout for item in expected), \
            'baseline did not reproduce the skull/priority contradiction; see baseline-negative/results.txt'
        print('baseline tier/CC + disabled skull condition negative control: reproduced comparator/preempt/tick/CC failures; ' + result.stdout.strip().splitlines()[-1])
        identity = subprocess.run(['git', '-C', str(module), 'rev-parse', args.baseline_ref],
                                  check=True, text=True, stdout=subprocess.PIPE).stdout.strip()
        (output / 'baseline-comparators.cpp').write_text(old_tier + '\n\n' + old_cc, encoding='utf-8')
        (output / 'manifest.json').write_text(json.dumps({'baseline': identity,
                                                         'negative_mutation': 'baseline tier/CC rules + remove independent skull condition',
                                                         'production_blocks': manifest},
                                                         indent=2) + '\n', encoding='utf-8')
        return 0


if __name__ == '__main__':
    raise SystemExit(main())
