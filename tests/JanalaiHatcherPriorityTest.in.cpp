#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <list>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <tuple>
#include <vector>
using uint32=uint32_t;
constexpr uint32 NPC_JANALAI=23578,NPC_HATCHLING=23598;
enum {CLASS_WARRIOR=1,CLASS_PALADIN=2,CLASS_HUNTER=3,CLASS_ROGUE=4,CLASS_PRIEST=5,CLASS_SHAMAN=7,CLASS_MAGE=8,CLASS_WARLOCK=9,CLASS_DRUID=11};
enum {DIST_CALC_NONE,DIST_CALC_COMBAT_REACH, SPELL_AURA_MOD_DECREASE_SPEED=10};
enum CurrentSpellTypes {CURRENT_AUTOREPEAT_SPELL,CURRENT_GENERIC_SPELL,CURRENT_CHANNELED_SPELL};
enum {CHASE_MOTION_TYPE=1,FOLLOW_MOTION_TYPE=2};
struct ObjectGuid {uint32 id=0;void Clear(){id=0;} explicit operator bool()const{return id!=0;}
 bool operator<(ObjectGuid b)const{return id<b.id;} bool operator==(ObjectGuid b)const{return id==b.id;} bool operator!=(ObjectGuid b)const{return id!=b.id;}};
struct SpellInfo{bool positive=false,control=false;};struct Spell{SpellInfo* m_spellInfo=nullptr;};
bool IsPositiveSpell(SpellInfo* s){return s->positive;}
bool IsNonDamagingControl(SpellInfo* s){return s->control;}
struct Group{uint32 GetId(){return 17;}};
struct Motion{int type=0,clears=0;int GetCurrentMovementGeneratorType(){return type;}void Clear(bool){++clears;type=0;}};
struct Map;struct Player;
struct Unit {
 uint32 id=0,entry=0;float x=0;Map*map=nullptr;bool alive=true,world=true,sameMap=true,attackable=true,immune=false,loose=false,unslowed=true,pickup=true,allowed=true,controlled=false;
 Unit*victim=nullptr;SpellInfo info;Spell spell{&info};bool casting=false,channeling=false;
 uint32 GetEntry()const{return entry;} bool IsAlive(){return alive;}bool IsInWorld(){return world;}
 bool IsInMap(Player*){return sameMap;} uint32 GetMapId(){return 568;} uint32 GetGUIDLow(){return id;}
 uint32 GetHealth(){return 100;} ObjectGuid GetObjectGuid(){return {id};}Map*GetMap(){return map;}
 float GetDistance(Unit*u,bool=true,int kind=DIST_CALC_COMBAT_REACH){float d=std::abs(x-u->x);return kind==DIST_CALC_NONE?d*d:d;}
 bool IsInCombat(){return true;}Unit*GetVictim(){return victim;}char const*GetName(){return "fixture";}
 bool IsCrowdControlled(){return controlled;}bool HasAuraType(int){return !unslowed;}
 Spell*GetCurrentSpell(CurrentSpellTypes t){return (t==CURRENT_GENERIC_SPELL&&casting)||(t==CURRENT_CHANNELED_SPELL&&channeling)?&spell:nullptr;}
 void InterruptSpell(CurrentSpellTypes t,bool=true){if(t==CURRENT_GENERIC_SPELL)casting=false;if(t==CURRENT_CHANNELED_SPELL)channeling=false;}
};
struct Creature:Unit{};
struct Store{std::vector<std::pair<uint32,Creature*>>items;template<class T>auto begin(){return items.begin();}template<class T>auto end(){return items.end();}};
struct Map{Store store;Store&GetObjectsStore(){return store;}Unit*GetUnit(ObjectGuid g){for(auto p:store.items)if(p.first==g.id)return p.second;return nullptr;}};
struct Player:Unit {
 int cls=CLASS_ROGUE;bool tank=false,heal=false,active=true,los=true,gcd=false,pull=false;float range=30,minimum=8;
 int attacks=0;Group group;Motion motion;ObjectGuid selection;std::set<Unit const*> blockedLos;
 int getClass()const{return cls;}Group*GetGroup(){return &group;}uint32 GetInstanceId(){return 8086;}
 bool CanAttack(Unit*u){return u&&u->attackable;}bool CanReachWithMeleeAttack(Unit*u){return GetDistance(u)<=5;}
 bool IsWithinLOSInMap(Unit* u,bool){return los&&!blockedLos.count(u);}bool IsNonMeleeSpellCasted(bool,bool,bool){return casting||channeling;}
 bool HasGCD(void*){return gcd;}Motion*GetMotionMaster(){return &motion;}
 bool Attack(Unit*u,bool){++attacks;victim=u;return true;}void AttackStop(){victim=nullptr;}
 void SetSelectionGuid(ObjectGuid g){selection=g;}
};
struct Context{};
struct PlayerbotAI {
 Player* bot=nullptr;bool issued=false;int resets=0,stops=0;Context context;
 Player*GetBot(){return bot;}bool SkillIssuedThisTick(){return issued;}void ResetAIInternalUpdateDelay(){++resets;}
 Context*GetAiObjectContext(){return &context;}void StopMoving(){++stops;}
 static bool IsTank(Player*p){return p->tank;}static bool IsHeal(Player*p){return p->heal;}
};
template<class T>void AiSetValue(Context*,char const*,T){}
enum class Spec{Unknown,Melee,Ranged};
struct BotMem{ObjectGuid encounterFocus;Spec spec=Spec::Melee;uint32 lastDecisionMs=200;};
BotMem memory;BotMem*Mem(uint32){return &memory;}Spec DetectSpec(PlayerbotAI*a){return a->bot->cls==CLASS_SHAMAN||a->bot->cls==CLASS_HUNTER?Spec::Ranged:Spec::Melee;}
bool IsMeleeSpec(Spec s){return s==Spec::Melee;}bool PlayerPullMovement(PlayerbotAI*a){return a->bot->pull;}
struct Instance{Creature*boss=nullptr;Creature*GetSingleCreatureFromStorage(uint32,bool){return boss;}} instance;
namespace janalai {
constexpr uint32 HatcherRight=23818,HatcherLeft=24504;
// @SHARED@
Instance*ActiveInstance(Player*b){return b&&b->active&&b->alive&&b->world?&instance:nullptr;}
std::vector<Creature*>Hatchlings(Player*b){std::vector<Creature*>v;for(auto p:b->map->store.items)if(p.second->entry==NPC_HATCHLING&&p.second->alive)v.push_back(p.second);return v;}
// Spatial query is doubled here; production query geometry is covered by FormationTest.
std::vector<Creature*>ArenaCreatures(Player*b)
{
 std::vector<Creature*>v;
 for(auto p:b->map->store.items)
  if(p.second&&p.second->GetDistance(instance.boss,true,DIST_CALC_NONE)<=60*60)v.push_back(p.second);
 return v;
}
bool LooseHatchling(Player*,Unit*u){return u->loose;}bool UnslowedHatchling(Unit*u){return u->unslowed;}
bool AtPickupPoint(Player*,Unit*u,float){return u->pickup;}bool AllowsTarget(Player*,Unit*u){return u->allowed;}
}
namespace encounteradds {struct Match{bool configured=false,urgent=false;Unit*anchor=nullptr;float distance=0;};Match Inspect(Unit*){return {};}Unit*PolicyBoss(Player*){return nullptr;}float SearchRadius(uint32,uint32){return 0;}}
namespace encountertactics {Unit*ManualFocus(Player*){return nullptr;}bool UsesDirectRangeRecovery(Player*,Unit*){return false;}}
namespace illhoof {bool IsBoss(Unit*){return false;}}
// The shared fallback spatial query is used by other encounters.
namespace MaNGOS {
struct AnyUnitInObjectRangeCheck {AnyUnitInObjectRangeCheck(Unit*,float){}};
template<class Check>struct CreatureListSearcher {CreatureListSearcher(std::list<Creature*>&,Check&){}};
}
namespace Cell {template<class Searcher>void VisitAllObjects(Unit*,Searcher&,float,bool){}}
namespace ai {namespace spread {struct Combat{uint32 mapId=0,entry=0,priorityAdd=0;bool rangedAddsInRange=false;};Combat const*CombatRules(size_t&n){n=0;return nullptr;}}}
namespace partypos {bool EngagedByParty(Player*,Creature*){return true;}float RangedRotationRange(Player*b,float){return b->range;}float HunterMinimumShotCenterRange(Player*b,Unit*){return b->minimum;}}
struct PossibleAttackTargetsValue{static bool AllowsTarget(Unit*u,Player*){return u->allowed;}static bool IsImmuneToDamage(Unit*u,Player*){return u->immune;}};
bool waitingForThreat=false;
struct AttackAction{static bool WaitingForTankThreat(PlayerbotAI*,Player*,Unit*){return waitingForThreat;}};
namespace behavoraudit {enum class Kind{Target};void Note(Player*,Kind,char const*,char const*,char const*){}}
struct Logger{template<class...T>void outError(char const*,T...){}}sLog;
bool keepSeed=false;bool KeepJanalaiSeedCast(Player*){return keepSeed;}
struct Snapshot{Player*bot=nullptr;Unit*target=nullptr;};
std::vector<std::string> attempts;std::set<std::string>ready;
bool CastChecked(PlayerbotAI*a,BotMem*,Snapshot&,char const*n,Unit*,Unit*,bool){attempts.push_back(n);if(!ready.count(n))return false;a->issued=true;return true;}
// @PRODUCTION@
int checks=0;void check(bool b){++checks;if(!b){std::cerr<<"failed check "<<checks<<"\n";std::exit(1);}}
struct Fixture {
 Map map;Player bot;Creature boss,hatcher,hawk;PlayerbotAI ai;
 Fixture(){memory={};ready.clear();attempts.clear();keepSeed=false;waitingForThreat=false;
  bot.id=100;boss.id=101;hatcher.id=102;hawk.id=103;boss.entry=NPC_JANALAI;hatcher.entry=23818;hawk.entry=NPC_HATCHLING;
  for(Unit*u:std::vector<Unit*>{&bot,&boss,&hatcher,&hawk})u->map=&map;
  map.store.items={{boss.id,&boss},{hatcher.id,&hatcher},{hawk.id,&hawk}};
  hatcher.x=12;hawk.x=3;hawk.unslowed=false;bot.victim=&boss;ai.bot=&bot;instance.boss=&boss;
 }
 bool tick(){return TickEncounterAddPriority(&ai);}
};
int main(){
 {Fixture f;f.bot.victim=nullptr;check(!TryJanalaiHatcherControl(&f.ai,&memory));check(attempts.empty());}
 {Fixture f;f.bot.victim=nullptr;waitingForThreat=true;check(!f.tick());check(!f.bot.victim);check(attempts.empty());}
 {Fixture f;f.bot.casting=true;check(!f.tick());check(f.bot.victim==&f.hatcher);check(!f.bot.casting);check(f.ai.resets==0);check(attempts.empty());check(memory.lastDecisionMs==0);}
 {Fixture f;f.hatcher.allowed=false;check(!f.tick());check(f.bot.victim==&f.hawk);check(attempts.empty());}
 {Fixture f;f.hatcher.allowed=false;f.hawk.alive=false;check(!f.tick());check(f.bot.victim==&f.boss);}
 {Fixture f;f.bot.los=false;check(!f.tick());check(f.bot.victim==&f.boss);}
 for(int c:{CLASS_MAGE,CLASS_WARLOCK}){Fixture f;f.bot.cls=c;memory.spec=Spec::Ranged;check(!f.tick());check(f.bot.victim==&f.boss);
  check(TryEncounterAddFocus(&f.ai,&memory));check(f.bot.victim==&f.hawk);
  f.hawk.alive=false;check(TryEncounterAddFocus(&f.ai,&memory));check(f.bot.victim==&f.hatcher);}
 for(int c:{CLASS_HUNTER,CLASS_SHAMAN}){Fixture f;f.bot.cls=c;memory.spec=Spec::Ranged;f.hatcher.x=30;
  check(!f.tick());check(f.bot.victim==&f.hatcher);check(!attempts.empty());
  f.hatcher.x=30.1f;attempts.clear();check(!f.tick());check(f.bot.victim!=&f.hatcher);check(attempts.empty());}
 {Fixture f;f.bot.cls=CLASS_HUNTER;memory.spec=Spec::Ranged;f.hatcher.x=7;check(!f.tick());check(f.bot.victim==&f.boss);check(attempts.empty());}
 {Fixture f;f.hatcher.x=5;ready={"kidney shot"};check(f.tick());check(f.bot.victim==&f.hatcher);check(attempts==std::vector<std::string>{"kidney shot"});}
 {Fixture f;f.hatcher.x=5;check(!f.tick());check(f.bot.victim==&f.hatcher);check(attempts.size()==1);check(!f.ai.issued);}
 {Fixture f;f.hatcher.x=5;f.hatcher.controlled=true;ready={"kidney shot"};check(!f.tick());check(attempts.empty());}
 {Fixture f;f.hatcher.x=5;f.bot.gcd=true;ready={"kidney shot"};check(!f.tick());check(attempts.empty());}
 {Fixture f;f.hatcher.x=5;f.ai.issued=true;check(!f.tick());check(attempts.empty());}
 {Fixture f;f.bot.cls=CLASS_HUNTER;memory.spec=Spec::Ranged;ready={"concussive shot"};check(f.tick());check(attempts==std::vector<std::string>{"concussive shot"});}
 {Fixture f;f.bot.cls=CLASS_HUNTER;memory.spec=Spec::Ranged;f.hatcher.unslowed=false;ready={"concussive shot"};check(!f.tick());check(attempts.empty());}
 {Fixture f;f.bot.cls=CLASS_SHAMAN;memory.spec=Spec::Ranged;ready={"frost shock"};check(f.tick());check(attempts==std::vector<std::string>{"frost shock"});}
 {Fixture f;f.bot.cls=CLASS_PALADIN;f.hatcher.x=4;ready={"hammer of justice"};check(f.tick());check(attempts==std::vector<std::string>{"hammer of justice"});}
 {Fixture f;f.bot.cls=CLASS_WARRIOR;f.hatcher.x=4;ready={"hamstring"};check(f.tick());check(attempts.size()==2);check(attempts.back()=="hamstring");}
 {Fixture f;f.bot.cls=CLASS_DRUID;f.hatcher.x=4;ready={"bash"};check(f.tick());check(attempts.size()==2);check(attempts.back()=="bash");}
 for(int mode=0;mode<5;++mode){Fixture f;f.hatcher.x=4;ready={"kidney shot"};
  if(mode==0)f.bot.tank=true;
  if(mode==1)f.bot.heal=true;
  if(mode==2)f.bot.active=false;
  if(mode==3)f.bot.pull=true;
  if(mode==4)f.bot.alive=false;
  check(!f.tick());check(attempts.empty());check(f.bot.victim==&f.boss);}
 {Fixture f;f.hatcher.entry=24504;f.bot.blockedLos.insert(&f.hatcher);ready={"kidney shot"};
  check(!f.tick());check(f.bot.victim==&f.hawk);check(attempts.empty());
  f.hatcher.x=5;f.bot.blockedLos.erase(&f.hatcher);
  check(f.tick());check(f.bot.victim==&f.hatcher);check(attempts==std::vector<std::string>{"kidney shot"});}
 check(!TickEncounterAddPriority(nullptr));
 std::cout<<"checks="<<checks<<" failures=0 scope=production focus/control/early entry; explicit world and native cast seams\n";
}
