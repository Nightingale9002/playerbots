#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>
#include <vector>
using uint32=std::uint32_t;
enum SpellCastResult { SPELL_CAST_OK };
constexpr int EFFECT_MASK_ALL=7;
struct Aura {unsigned charges=3;unsigned GetAuraCharges(){return charges;}};
struct Unit {virtual ~Unit()=default;bool alive=true;bool IsAlive(){return alive;}};
struct Creature:Unit {bool combat=false;bool IsInCombat(){return combat;}};
struct Map {Creature* boss=nullptr;Creature* GetCreature(unsigned){return boss;}};
struct Player:Unit {
    unsigned guid=1;bool moving=false,casting=false,gcd=false,mdKnown=true,shotKnown=true;
    bool mdReady=true,shotReady=true,active=false;Aura aura;Unit* receiver=nullptr;Map map;
    uint32 GetGUIDLow(){return guid;}bool IsMoving(){return moving;}
    bool IsNonMeleeSpellCasted(bool){return casting;}bool HasGCD(void*){return gcd;}
    bool HasSpell(uint32 id){return id==34477?mdKnown:shotKnown;}
    bool IsSpellReady(uint32 id){return id==34477?mdReady:(id==3044?shotReady:true);}
    Aura* GetSpellAuraHolder(uint32){return active?&aura:nullptr;}
    Player& getHostileRefManager(){return *this;}Unit* GetThreatRedirectionTarget(){return receiver;}
    Map* GetMap(){return &map;}
    float GetPositionX()const{return 0;}
    float GetPositionY()const{return 0;}
};
struct Value {uint32 value;uint32 Get(){return value;}};
struct Context {Value arcane{3044},steady{34120};template<class T> Value* GetValue(char const*,char const* name){return std::string(name)=="arcane shot"?&arcane:&steady;}};
struct PlayerbotAI {
    Player bot;Context context;bool shotAllowed=true,mdAllowed=true,castOK=true;
    std::vector<std::pair<uint32,Unit*>> casts;
    Player* GetBot(){return &bot;}Context* GetAiObjectContext(){return &context;}
    bool CanCastSpell(uint32 id,Unit*,int,bool,void*,bool,bool,bool,SpellCastResult*){return id==34477?mdAllowed:shotAllowed;}
    bool CastSpell(uint32 id,Unit* target){if(!castOK)return false;casts.emplace_back(id,target);return true;}
};
struct Logger {template<class... T>void outString(char const*,T...){}} sLog;
namespace botmove {void Face(Player*,Unit*){}}
namespace partypos {bool SafeFromHazards(Player*,float,float){return true;}}
struct Duties {std::map<unsigned,unsigned> misdirection;};
struct State {unsigned boss=1;Duties duties;std::map<unsigned,unsigned> charges;bool started=false,invalid=false,scatter=false,stageEntrance=false;};
std::recursive_mutex mutex;State* bound=nullptr;std::map<unsigned,Player*> players;
bool nativeEncounterInProgress=false;
unsigned stagingUpdates=0;
State* Find(Player*){return bound;}
bool EncounterInProgress(Player*){return nativeEncounterInProgress;}
void StageEntrance(PlayerbotAI*,State&,Creature*){++stagingUpdates;}
void FinishOpening(PlayerbotAI*,Creature*){}
void RefreshTankRoles(Player*,State&){}
bool NormalPositionActive(Player*,State const&){return false;}
Player* Resolve(Player*,unsigned guid){auto i=players.find(guid);return i==players.end()?nullptr:i->second;}
void Report(State&,Player*,char const*){}
// INSERT_CAST
// INSERT_SUPPORT
// INSERT_OWNS
// INSERT_MD_OWNER
bool GenericMisdirection(Player* bot){
    // INSERT_GENERIC_GUARD
    return true;
}
bool EntersMovement(State* s,Creature* boss,Player* bot) {
    PlayerbotAI* ai=nullptr;
    // INSERT_GUARD
    return true;
}
unsigned checks=0;
void Check(bool passed){++checks;if(!passed){std::fprintf(stderr,"failed check %u\n",checks);std::abort();}}
int main(){
    State state;Creature boss;Player tank;tank.guid=2;PlayerbotAI ai;
    state.duties.misdirection[1]=2;players[2]=&tank;bound=&state;ai.bot.map.boss=&boss;
    Check(!OwnsPosition(&ai.bot));Check(!EntersMovement(&state,&boss,&ai.bot));
    state.stageEntrance=true;
    Check(!EntersMovement(&state,&boss,&ai.bot));Check(stagingUpdates==1);
    Check(OwnsMisdirection(&ai.bot));Check(!GenericMisdirection(&ai.bot));
    Check(!SupportThreat(&ai,state,&boss));Check(ai.casts.empty());
    boss.combat=true;Check(!OwnsPosition(&ai.bot));Check(EntersMovement(&state,&boss,&ai.bot));
    Check(stagingUpdates==1);state.stageEntrance=false;
    state.scatter=true;Check(OwnsPosition(&ai.bot));state.scatter=false;
    ai.bot.moving=true;Check(!SupportThreat(&ai,state,&boss));Check(ai.casts.empty());ai.bot.moving=false;
    ai.bot.casting=true;Check(!SupportThreat(&ai,state,&boss));Check(ai.casts.empty());ai.bot.casting=false;
    ai.shotAllowed=false;Check(!SupportThreat(&ai,state,&boss));Check(ai.casts.empty());ai.shotAllowed=true;
    ai.bot.shotReady=false;Check(!SupportThreat(&ai,state,&boss));Check(ai.casts.empty());ai.bot.shotReady=true;
    ai.bot.mdReady=false;Check(!SupportThreat(&ai,state,&boss));Check(ai.casts.empty());ai.bot.mdReady=true;
    ai.bot.gcd=true;Check(!SupportThreat(&ai,state,&boss));Check(ai.casts.empty());ai.bot.gcd=false;
    ai.mdAllowed=false;Check(!SupportThreat(&ai,state,&boss));Check(ai.casts.empty());ai.mdAllowed=true;
    tank.alive=false;Check(!SupportThreat(&ai,state,&boss));Check(ai.casts.empty());tank.alive=true;
    Check(SupportThreat(&ai,state,&boss));Check(ai.casts.size()==1);Check(ai.casts.back()==std::make_pair(uint32(34477),static_cast<Unit*>(&tank)));
    // The fixture delivers native aura/charge events; the strategy never edits them.
    ai.bot.active=true;ai.bot.receiver=&tank;
    for(unsigned charges:{3u,2u,1u}){
        ai.bot.aura.charges=charges;ai.bot.shotReady=charges==3;
        Check(SupportThreat(&ai,state,&boss));Check(state.charges.at(1)==charges);
        Check(ai.casts.back()==std::make_pair(uint32(charges==3?3044:34120),static_cast<Unit*>(&boss)));
        Check(ai.bot.aura.charges==charges);
    }
    auto count=ai.casts.size();ai.bot.gcd=true;Check(SupportThreat(&ai,state,&boss));Check(ai.casts.size()==count);ai.bot.gcd=false;
    ai.bot.active=false;ai.bot.mdReady=false;Check(!SupportThreat(&ai,state,&boss));Check(ai.casts.size()==count);
    ai.bot.active=true;ai.bot.receiver=nullptr;Check(!SupportThreat(&ai,state,&boss));Check(ai.casts.size()==count);
    state.duties.misdirection.clear();Check(!SupportThreat(&ai,state,&boss));Check(ai.casts.size()==count);
    boss.combat=false;state.started=true;nativeEncounterInProgress=true;
    Check(!EntersMovement(&state,&boss,&ai.bot));Check(!state.invalid);
    nativeEncounterInProgress=false;
    Check(!EntersMovement(&state,&boss,&ai.bot));Check(state.invalid);
    bound=nullptr;Check(!OwnsPosition(&ai.bot));Check(!OwnsMisdirection(&ai.bot));Check(GenericMisdirection(&ai.bot));
    std::printf("%u checks passed\n",checks);
}
