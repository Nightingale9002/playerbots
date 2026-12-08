#!/usr/bin/env python3
"""Exercise production combat-exit, FSM admission and priority CC with explicit stubs."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--before-dir', type=Path)
parser.add_argument('--output-dir', type=Path)
parser.add_argument('--resume-only', action='store_true', help='Run recovery checks independently of crowd-control policy checks.')
args = parser.parse_args()
module = Path(__file__).resolve().parents[1]
out = args.output_dir or Path(tempfile.mkdtemp(prefix='pullback-resume-cc-'))
out.mkdir(parents=True, exist_ok=True)


def source(relative):
    path = module / relative
    before = args.before_dir / (path.name + '.before') if args.before_dir else None
    return (before if before and before.exists() else path).read_text(encoding='utf-8-sig')


def block(text, marker):
    start = text.index(marker)
    opening = text.index('{', start)
    end, depth = opening + 1, 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


fsm = source('playerbot/strategy/DpsFsm.cpp')
cc = source('playerbot/strategy/values/CcTargetValue.cpp')
targets = source('playerbot/strategy/values/PossibleAttackTargetsValue.cpp')
common = r'''
#include <algorithm>
#include <any>
#include <cctype>
#include <cstdint>
#include <iostream>
#include <list>
#include <map>
#include <set>
#include <string>
#include <vector>
using uint8=uint8_t; using uint32=uint32_t; using int32=int32_t;
struct ObjectGuid { int id=0; ObjectGuid(int id=0):id(id){} bool IsEmpty()const{return !id;} void Clear(){id=0;}
 bool operator==(ObjectGuid o)const{return id==o.id;} bool operator!=(ObjectGuid o)const{return id!=o.id;} };
template<class T> struct Value { T value{}; T Get(){return value;} void Set(T v){value=v;} };
struct AiObjectContext { std::map<std::string,std::any> values;
 template<class T> Value<T>* GetValue(std::string key){
  if(!values.count(key))values[key]=Value<T>{}; return &std::any_cast<Value<T>&>(values.at(key)); }
};
struct Logger { template<class...T> void outError(T...){ } } sLog;
int checks=0, failures=0;
void check(bool ok,const char* what){++checks;if(!ok){++failures;std::cerr<<"FAIL "<<what<<'\n';}}
'''

cc_stub = r'''
enum { CLASS_WARRIOR=1, CLASS_PALADIN=2, CLASS_HUNTER=3, CLASS_ROGUE=4,
 CLASS_PRIEST=5, CLASS_SHAMAN=7, CLASS_MAGE=8, CLASS_WARLOCK=9, CLASS_DRUID=11,
 EFFECT_MASK_ALL=7, SPELL_AURA_PERIODIC_DAMAGE=1, CURRENT_GENERIC_SPELL=1, SPELL_STATE_CASTING=1 };
enum SpellCastResult { SPELL_CAST_OK, SPELL_FAILED_OUT_OF_RANGE, SPELL_FAILED_LINE_OF_SIGHT, SPELL_FAILED_IMMUNE };
enum class BotState { BOT_STATE_COMBAT };
struct Player; struct PlayerbotAI; struct Group;
struct Combat { bool evade=false; bool IsInEvadeMode(){return evade;} };
struct SpellEntry { uint32 Id=1; const char* SpellName[1]={"Polymorph"}; bool control=true; };
struct Unit {
 int guid=2,rank=4,ignore=0,level=70; float health=100,dist=10;
 bool alive=true,world=true,map=true,attackable=true,player=false,charmed=false,
  member=false,immune=false,typeAllowed=true,dot=false,controlled=false,breakable=false,marked=false,safe=true;
 Combat combat; virtual ~Unit()=default;
 bool IsAlive(){return alive;} bool IsInWorld(){return world;} bool IsInMap(Unit*){return map;}
 bool IsPlayer(){return player;} bool HasCharmer(){return charmed;} Combat& GetCombatManager(){return combat;}
 ObjectGuid GetObjectGuid(){return guid;} float GetHealthPercent(){return health;} bool HasAuraType(int){return dot;}
 int GetLevel(){return level;} bool IsImmuneToSpell(const SpellEntry*,bool,int,Player*){return immune;}
 bool IsCrowdControlled(){return controlled;} bool HasBreakableByDamageCrowdControlAura(){return breakable;}
 const char* GetName(){return "unit";} uint32 GetEntry(){return 123;}
};
struct CreatureInfo { int MeleeBaseAttackTime=2000,RangedBaseAttackTime=2000;
 float MinMeleeDmg=10,MaxMeleeDmg=20,MinRangedDmg=5,MaxRangedDmg=10; };
struct Creature : Unit { CreatureInfo info; CreatureInfo const* GetCreatureInfo(){return &info;} };
struct Spell { struct Targets { Unit* unit=nullptr; Unit* getUnitTarget(){return unit;} } m_targets;
 SpellEntry const* m_spellInfo=nullptr; int getState(){return SPELL_STATE_CASTING;} };
struct GroupReference { Player* p=nullptr; GroupReference* nextRef=nullptr;
 Player* getSource(){return p;} GroupReference* next(){return nextRef;} };
struct Group { GroupReference* first=nullptr; GroupReference* GetFirstMember(){return first;} };
struct Player : Unit {
 int cls=CLASS_MAGE; bool tank=false,heal=false,casting=false,gcd=false,los=true;
 Group* group=nullptr; Unit* victim=nullptr; Spell* cast=nullptr; int stops=0,suspends=0;
 Player(){player=true;guid=1;} bool CanAttack(Unit* u){return u->attackable;}
 bool IsInGroup(Player* p){return p->member;} int getClass(){return cls;} Group* GetGroup(){return group;}
 float GetDistance(Unit* u){return u->dist;} Unit* GetVictim(){return victim;}
 bool IsNonMeleeSpellCasted(bool,bool=false,bool=true){return casting;}
 bool HasGCD(void*){return gcd;} Spell* GetCurrentSpell(int){return cast;}
 bool IsWithinLOSInMap(Unit*,bool){return los;} void AttackStop(){++stops;victim=nullptr;}
};
struct ThreatManager {};
struct WorldLocation { float coord_x=0,coord_y=0; };
struct Facade {
 std::map<uint32,SpellEntry> spells;
 SpellEntry const* LookupSpellInfo(uint32 id){return spells.count(id)?&spells.at(id):nullptr;}
 ThreatManager& GetThreatManager(Unit*){static ThreatManager t;return t;}
 bool IsDistanceLessOrEqualThan(float a,float b){return a<=b;} float GetDistance2d(Unit*,float,float){return 0;}
} sServerFacade;
struct SpellCheck { static bool CheckTargetCreatureType(Unit* u,SpellEntry const*){return u->typeAllowed;} };
// Production uses Spell::CheckTargetCreatureType as a static helper.
'''
cc_stub = cc_stub.replace('struct Spell { struct Targets',
    'struct Spell { static bool CheckTargetCreatureType(Unit* u,SpellEntry const*){return u->typeAllowed;} struct Targets')
cc_stub += r'''
struct Config { float sightDistance=60,mediumHealth=50,aoeRadius=10,contactDistance=1.5f; } sPlayerbotAIConfig;
namespace dw { float Get(const char*){return 1;} }
namespace targetpolicy { bool IgnoresAll(int i){return i==1;}
 // This recovery fixture has no configured control opt-out; IgnoreCc tests use the real policy.
 bool IgnoresControl(int){return false;} }
// Native spell-state arbitration is covered by InterruptCoordinationTest.py.
namespace partycontrol {enum {StopsCast=1};
bool Pending(Player* bot,Unit* actor,Unit* target,uint32){
 if(target->controlled)return true;
 if(auto group=bot->GetGroup())for(auto ref=group->GetFirstMember();ref;ref=ref->next()){
  auto member=ref->getSource();if(!member||member==actor)continue;
  auto cast=member->GetCurrentSpell(CURRENT_GENERIC_SPELL);
  if(cast&&cast->m_spellInfo&&cast->m_spellInfo->control&&cast->m_targets.getUnitTarget()==target)return true;
 }return false;}}
struct PlayerbotAI {
 Player* bot; AiObjectContext context; bool strategy=false,castOK=true; Unit* castTarget=nullptr;
 int attempts=0; std::map<int,Unit*> units; std::map<std::string,uint32> known; std::set<std::pair<std::string,int>> myAuras;
 explicit PlayerbotAI(Player* p):bot(p){}
 Player* GetBot(){return bot;} AiObjectContext* GetAiObjectContext(){return &context;}
 Unit* GetUnit(ObjectGuid g){return units.count(g.id)?units[g.id]:nullptr;}
 bool HasStrategy(const char*,BotState){return strategy;} bool IsSafe(Unit* u){return u->safe;}
 bool HasMyAura(std::string name,Unit* u){return myAuras.count({name,u->guid});}
 bool CanCastSpell(std::string name,Unit*,bool,void*,bool,bool){return !name.empty();}
 bool CanCastSpell(uint32 id,Unit*,int,bool,void*,bool,bool,bool,SpellCastResult* reason){
  *reason=SPELL_CAST_OK;return sServerFacade.LookupSpellInfo(id)!=nullptr;}
 static bool IsTank(Player* p){return p->tank;} static bool IsHeal(Player* p){return p->heal;}
};
#define AI_VALUE(type,key) context->GetValue<type>(key)->Get()
struct PossibleAttackTargetsValue {
 static int PriorityRankOf(Unit* u){return u->rank;} static int IgnoreModeOf(Unit* u){return u->ignore;}
 static bool IsControlEligible(Unit*,Player*,bool=false); static bool IsCcMarked(Unit* u,Player*){return u->marked;}
};
struct FindTargetStrategy {
 PlayerbotAI* ai; Player* bot; Unit* result=nullptr;
 explicit FindTargetStrategy(PlayerbotAI* a):ai(a),bot(a->bot){} virtual ~FindTargetStrategy()=default;
 virtual void CheckAttacker(Unit*,ThreatManager*)=0; Unit* GetResult(){return result;}
};
struct CcTargetValue {
 PlayerbotAI* ai; std::string qualifier;
 explicit CcTargetValue(PlayerbotAI* a):ai(a){} void Qualify(std::string q){qualifier=q;}
 bool HasCurrentControl(); Unit* FindTarget(FindTargetStrategy* s){
  for(auto g:ai->context.GetValue<std::list<ObjectGuid>>("attackers")->Get())
   if(auto u=ai->GetUnit(g))s->CheckAttacker(u,&sServerFacade.GetThreatManager(u)); return s->GetResult(); }
 static Unit* SelectTarget(PlayerbotAI*,std::vector<uint32>&,Unit*,std::vector<Unit*> const* =nullptr);
};
struct BotMem { uint32 ccCastAt=0; };
struct WorldTimer { static uint32 getMSTime(){return 1000;} static uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;} };
struct Snapshot { Player* bot=nullptr; Unit* target=nullptr; };
uint32 SpellId(PlayerbotAI* ai,Player*,BotMem*,const char* name,bool=false){return ai->known.count(name)?ai->known[name]:0;}
bool CastChecked(PlayerbotAI* ai,BotMem*,Snapshot&,const char*,Unit* t){++ai->attempts;ai->castTarget=t;return ai->castOK;}
bool SuspendOffense(Player* p){++p->suspends;return true;}
bool IsNonDamagingControl(SpellEntry const* s){return s&&s->control;}
'''
cc_production = '\n'.join([
    block(targets, 'bool PossibleAttackTargetsValue::IsControlEligible('),
    block(cc, '    std::string ControlSpellName('),
    block(cc, 'class FindTargetForCcStrategy') + ';',
    block(cc, 'bool CcTargetValue::HasCurrentControl()').replace(
        '    std::list<ObjectGuid> possible =', '    AiObjectContext* context = ai->GetAiObjectContext();\n    std::list<ObjectGuid> possible ='),
    block(cc, 'Unit* CcTargetValue::SelectTarget('),
    block(fsm, '    std::vector<char const*> HardCcSpellNames('),
    block(fsm, '    static bool TickCrowdControl('),
])
cc_driver = r'''
int main(){
 Player bot; Group group; bot.group=&group; PlayerbotAI ai(&bot); BotMem m;
 Creature four,three,low; four.guid=4; three.guid=3; three.rank=3; low.guid=2;low.rank=2;
 ai.units={{4,&four},{3,&three},{2,&low}};
 ai.context.GetValue<std::list<ObjectGuid>>("attackers")->Set({2,3,4});
 ai.known["polymorph"]=1;sServerFacade.spells[1]={1,{"Polymorph"}};
 auto select=[&](std::vector<Unit*> c,Unit* mark=nullptr){std::vector<uint32> s{1};return CcTargetValue::SelectTarget(&ai,s,mark,&c);};
 for(int rank=0;rank<=5;++rank){low.rank=rank;check(PossibleAttackTargetsValue::IsControlEligible(&low,&bot)==(rank==3||rank==4),"only creature ranks 4 and 3 eligible");}
 low.rank=2;low.marked=true;check(select({&low})==nullptr,"mark cannot promote rank 2 into control");
 check(select({&three,&four})==&four,"rank 4 precedes rank 3");
 three.marked=true;check(select({&three,&four},&three)==&four,"rank 4 precedes marked rank 3");three.marked=false;
 four.immune=true;check(select({&four,&three})==&three,"immune rank 4 falls back to 3");four.immune=false;
 for(int state=0;state<7;++state){
  four.alive=state!=0;four.world=state!=1;four.map=state!=2;four.attackable=state!=3;
  four.combat.evade=state==4;four.ignore=state==5?1:0;four.typeAllowed=state!=6;
  check(select({&four})==nullptr,"invalid native control candidate rejected");
 }
 four=Creature{};four.guid=4;
 ai.context.GetValue<ObjectGuid>("current target")->Set(4);bot.victim=&four;four.health=10;
 ai.context.GetValue<uint8>("aoe count")->Set(4);
 check(select({&four})==&four,"rank 4 survives kill target low health and aoe count");
 four.health=100;four.dot=true;check(select({&four})==nullptr,"do not break damage-sensitive control with existing dot");four.dot=false;
 ai.context.GetValue<ObjectGuid>("current target")->Set(0);bot.victim=nullptr;
 ai.context.GetValue<std::list<ObjectGuid>>("possible targets no los")->Set({4});
 ai.myAuras.insert({"polymorph",4});check(select({&three})==nullptr,"own occupied spell slot not reassigned");ai.myAuras.clear();
 Player teammate;teammate.member=true;teammate.charmed=true;teammate.rank=0;
 check(PossibleAttackTargetsValue::IsControlEligible(&teammate,&bot),"charmed teammate remains control eligible");
 check(TickCrowdControl(&ai,&m)&&ai.castTarget==&four,"FSM passes a real learned spell into automatic selector");
 Player mage;GroupReference ref{&mage,nullptr};group.first=&ref;
 SpellEntry fireball{3,{"Fireball"},false};Spell mateCast;mateCast.m_spellInfo=&fireball;mateCast.m_targets.unit=&four;mage.cast=&mateCast;
 m.ccCastAt=0;check(TickCrowdControl(&ai,&m),"ordinary teammate damage cast does not block control");
 mateCast.m_spellInfo=&sServerFacade.spells[1];m.ccCastAt=0;
 check(TickCrowdControl(&ai,&m)&&ai.castTarget==&three,"teammate control cast skips reserved target for rank 3");group.first=nullptr;
 m.ccCastAt=0;four.controlled=true;ai.castTarget=nullptr;
 check(TickCrowdControl(&ai,&m)&&ai.castTarget==&three,"already controlled rank 4 does not starve rank 3");four.controlled=false;
 m.ccCastAt=0;bot.victim=&four;
 check(TickCrowdControl(&ai,&m)&&!bot.victim&&bot.stops==1&&bot.suspends==1,"control of last damage target stops offense");
 m.ccCastAt=0;bot.casting=true;check(!TickCrowdControl(&ai,&m),"do not overlap current cast");bot.casting=false;
 bot.gcd=true;check(!TickCrowdControl(&ai,&m),"honor gcd");bot.gcd=false;
 bot.tank=true;check(!TickCrowdControl(&ai,&m),"ordinary tank rotation not replaced by CC");bot.tank=false;
 bot.heal=true;check(!TickCrowdControl(&ai,&m),"ordinary healer rotation not replaced by CC");bot.heal=false;
 m.ccCastAt=900;check(!TickCrowdControl(&ai,&m),"CC retry throttle retained");m.ccCastAt=0;
 SpellEntry trap{2,{"Freezing Trap"}};sServerFacade.spells[2]=trap;ai.known.clear();ai.known["freezing trap"]=2;bot.cls=CLASS_HUNTER;
 check(!TickCrowdControl(&ai,&m),"do not drop remote trap as targeted control");
 four.dist=1;check(TickCrowdControl(&ai,&m)&&ai.castTarget==&bot,"nearby trap is cast at hunter feet");
 m.ccCastAt=0;ai.known.clear();check(!TickCrowdControl(&ai,&m),"unknown control spell not attempted");
 std::cout<<"CC: "<<checks<<" checks, "<<failures<<" failures\n";return failures?1:0;
}
'''

resume_stub = r'''
enum class BotState { BOT_STATE_COMBAT, BOT_STATE_NON_COMBAT };
enum class MovementOwner { Ordinary, Follow, Combat, Stay, Opening, Pullback, ManualPullback, Arena,
 Formation, Seat, Mechanic, Reaction, TrackedCone, CastAvoidance, AuraSeparation, Escape, ManualPull, MeleeEscape, Native };
enum {IDLE_MOTION_TYPE=0,POINT_MOTION_TYPE=11};struct MovementGenerator {};
struct MotionMaster { MovementOwner owner=MovementOwner::Ordinary; bool moving=false;
 MovementGenerator generator{};MovementGenerator const* GetCurrent(){return &generator;}
 int GetCurrentMovementGeneratorType(){return moving?POINT_MOTION_TYPE:IDLE_MOTION_TYPE;}
 bool OwnsBotMovement(MovementOwner o){return moving&&owner==o;}
 void StopOwnedBotMovement(MovementOwner o){if(moving&&owner==o){moving=false;owner=MovementOwner::Ordinary;}}
 void ResetBotMovement(){owner=MovementOwner::Native;} };
struct Unit { bool alive=true,world=true,sameMap=true; bool IsAlive(){return alive;} bool IsInWorld(){return world;}
 bool IsInMap(Unit*){return sameMap;} };
struct Player : Unit { bool combat=true,tank=false,heal=false,casting=false; Unit* victim=nullptr; MotionMaster motion;
 struct Spline {uint32 GetId(){return 1;}} spline;Spline* movespline=&spline;
 bool IsNonMeleeSpellCasted(bool,bool,bool){return casting;}
 bool IsInCombat(){return combat;} Unit* GetVictim(){return victim;} MotionMaster* GetMotionMaster(){return &motion;} };
struct PullStrategy;
struct RecoveryReaction { void Reset(){} };
struct PlayerbotAI {
 Player* bot; AiObjectContext store; AiObjectContext* aiObjectContext=&store; PullStrategy* pull=nullptr;
 bool noncombat=false,combatFollow=false,idleFollow=true,stay=false,partyInCombat=false,isWaiting=false;
 int cancels=0,resets=0,meleeEscapeMovement=0;ObjectGuid combatFollowTarget;
 MovementGenerator const* endedCombatMovement=nullptr;uint32 endedCombatSpline=0;
 RecoveryReaction reaction;RecoveryReaction* reactionEngine=&reaction;
 explicit PlayerbotAI(Player* p):bot(p){}
 bool IsStateActive(BotState){return noncombat;}
 bool HasStrategy(const char*,BotState s){return s==BotState::BOT_STATE_COMBAT?combatFollow:idleFollow;}
 void StopMoving(){bot->motion.moving=false;} void CancelPlayerPullFollow(){++cancels;}
 void ChangeEngine(BotState){noncombat=true;} void ResetAIInternalUpdateDelay(){++resets;}
 void ResetTrackedMovement(){}
 bool CanMove(){return true;}void ReleaseEndedCombatMovement();
 bool CanEndCombat();void OnCombatEnded(); static bool IsTank(Player* p){return p->tank;} static bool IsHeal(Player* p){return p->heal;}
};
struct PullStrategy { bool started=true,pending=false,target=true,playerPullback=true; int ends=0;
 static PullStrategy* Get(PlayerbotAI* ai){return ai->pull;}
 bool HasPullStarted(){return started;} bool IsPullPendingToStart(){return pending;}
 bool IsPlayerPullback(){return playerPullback;} Unit* GetTarget(){return nullptr;} const char* GetManualPullFailure(){return nullptr;}
};
struct Event { explicit Event(const char*){} };
struct PullEndAction { PlayerbotAI* ai; explicit PullEndAction(PlayerbotAI* a):ai(a){}
 bool Execute(Event&){auto p=ai->pull;++p->ends;p->target=false;p->started=false;p->playerPullback=false;return true;} };
namespace dpsfsm { bool PartyInCombat(Player* bot,bool){return bot->IsInCombat();} }
// Detailed target/path reset semantics use typed values in CombatStateRecoveryTest.py.
void AiResetValue(AiObjectContext*,std::string const&){}
#define RESET_AI_VALUE(type,key) ::AiResetValue(context,key)
enum class State { Idle, Combat }; enum class DecisionMode { Legacy, Fsm };
struct BotMem { bool emergencyVanished=false,emergencyFeignSpell=false,openingHoldThisTick=false;
 ObjectGuid emergencyBlindTarget;State state=State::Combat; };
void NoteBail(Player*,const char*){}
'''
resume_production = block(source('playerbot/PlayerbotAI.cpp'), 'bool PlayerbotAI::CanEndCombat()')
resume_production += '\n' + block(source('playerbot/PlayerbotAI.cpp'), 'void PlayerbotAI::ReleaseEndedCombatMovement()')
resume_production += '\n' + block(source('playerbot/PlayerbotAI.cpp'), 'void PlayerbotAI::OnCombatEnded()')
owner_start = fsm.index('        if (mode == DecisionMode::Fsm)', fsm.index('        bool const scenario = SkipEngine(guid);'))
owner_text = block(fsm[owner_start:], '        if (mode == DecisionMode::Fsm)')
resume_production += '\nbool Owns(Player* bot,BotMem* m,bool handled=false,bool scenario=false){\n'
resume_production += 'bool owns=false;bool const inCombat=bot->IsInCombat()||bot->GetVictim();DecisionMode mode=DecisionMode::Fsm;\n'
resume_production += owner_text + '\nreturn owns;\n}\n'
no_victim_start = fsm.rfind('\n            if (', 0, fsm.index('                NoteBail(bot, "no-victim");')) + 1
resume_production += '\nbool CanRotate(Player* bot,BotMem* m){\n' + block(fsm[no_victim_start:], '            if (') + '\nreturn true;\n}\n'
trigger = block(source('playerbot/strategy/triggers/PullTriggers.cpp'), 'bool PullEndTrigger::IsActive()')
# The new lifetime gate is tested before the existing special pullback hold.
lifetime = trigger[trigger.index('    if (strategy && strategy->GetManualPullFailure())'):]
lifetime = lifetime[:lifetime.index('    if (strategy && strategy->IsPullPendingToStart()')]
resume_production += '\nbool EndBeforePullbackHold(PullStrategy* strategy,Unit* target,Player* bot){\n' + lifetime + '\nreturn false;\n}\n'
resume_driver = r'''
int main(){
 for(MovementOwner owner:{MovementOwner::Combat,MovementOwner::Opening,MovementOwner::ManualPull,MovementOwner::Pullback,MovementOwner::ManualPullback}){
  Player bot;bot.combat=false;bot.motion={owner,true};PlayerbotAI ai(&bot);PullStrategy pull;ai.pull=&pull;ai.OnCombatEnded();
  check(!bot.motion.moving,"combat owner released before idle follow");
  check(!pull.target&&pull.ends==1,"completed pull target cleared through pull-end action");
  check(ai.noncombat&&ai.resets==1&&ai.cancels==1,"idle engine scheduled promptly without stale pull-follow");
 }
 for(MovementOwner owner:{MovementOwner::MeleeEscape,MovementOwner::Native}){
  // Escape/native movement remains intact while real combat is still ongoing.
  Player bot;bot.motion={owner,true};PlayerbotAI ai(&bot);ai.OnCombatEnded();
  check(bot.motion.moving&&bot.motion.owner==owner,"unrelated/native movement preserved");
 }
 Player bot;bot.combat=false;PlayerbotAI ai(&bot);PullStrategy pending;pending.pending=true;ai.pull=&pending;ai.stay=true;ai.OnCombatEnded();
 check(pending.target&&pending.ends==0,"new pending pull not erased by old combat exit");check(ai.stay,"explicit stay preserved");
 bot.combat=true;BotMem m;Unit enemy;
 check(!CanRotate(&bot,&m),"no-victim combat declines rotation for normal target acquisition");
 check(!Owns(&bot,&m),"party combat without victim releases engine");
 bot.victim=&enemy;check(CanRotate(&bot,&m)&&Owns(&bot,&m),"victim acquired returns ownership to FSM");bot.victim=nullptr;
 bot.tank=true;check(Owns(&bot,&m),"tank combat responsibility retained");bot.tank=false;
 bot.heal=true;check(Owns(&bot,&m),"healer combat responsibility retained");bot.heal=false;
 check(Owns(&bot,&m,true),"successful emergency/control action keeps its tick");
 bot.casting=true;check(Owns(&bot,&m),"pending control cast remains protected after victim cleared");bot.casting=false;
 m.openingHoldThisTick=true;check(Owns(&bot,&m),"explicit opening hold retained");m.openingHoldThisTick=false;
 m.emergencyVanished=true;check(Owns(&bot,&m),"vanish recovery ownership retained");m.emergencyVanished=false;
 m.emergencyBlindTarget=9;check(Owns(&bot,&m),"blind recovery ownership retained");m.emergencyBlindTarget=0;
 bot.alive=false;check(!Owns(&bot,&m),"dead bot releases FSM ownership");bot.alive=true;
 PullStrategy pull;enemy.alive=false;
 check(EndBeforePullbackHold(&pull,&enemy,&bot),"dead pullback target ends before special hold");
 enemy.alive=true;enemy.world=false;check(EndBeforePullbackHold(&pull,&enemy,&bot),"despawned pullback target ends");
 enemy.world=true;enemy.sameMap=false;check(EndBeforePullbackHold(&pull,&enemy,&bot),"off-map pullback target ends");
 check(EndBeforePullbackHold(&pull,nullptr,&bot),"lost pullback target ends");
 enemy.sameMap=true;check(!EndBeforePullbackHold(&pull,&enemy,&bot),"live pullback still waits for tank contact");
 pull.pending=true;check(!EndBeforePullbackHold(&pull,nullptr,&bot),"pending command not ended prematurely");
 std::cout<<"Resume: "<<checks<<" checks, "<<failures<<" failures\n";return failures?1:0;
}
'''

results = {}
fixtures = [('resume', common + resume_stub + resume_production + resume_driver)]
if not args.resume_only:
    fixtures.insert(0, ('cc', common + cc_stub + cc_production + cc_driver))
for name, fixture in fixtures:
    cpp, exe = out / (name + '.cpp'), out / name
    cpp.write_text(fixture, encoding='utf-8')
    compile_result = subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
        '-Wno-misleading-indentation', '-Wno-unused-parameter', '-fsanitize=address,undefined',
        '-fno-pie', '-no-pie', str(cpp), '-o', str(exe)], capture_output=True, text=True)
    (out / (name + '.compile.log')).write_text(compile_result.stdout + compile_result.stderr)
    if compile_result.returncode:
        print(compile_result.stderr)
        raise SystemExit(compile_result.returncode)
    run = subprocess.run([str(exe)], capture_output=True, text=True, timeout=20)
    (out / (name + '.log')).write_text(run.stdout + run.stderr)
    print(run.stdout + run.stderr, end='')
    results[name] = run.returncode
(out / 'result.json').write_text(json.dumps(results, indent=2))
raise SystemExit(any(results.values()))
