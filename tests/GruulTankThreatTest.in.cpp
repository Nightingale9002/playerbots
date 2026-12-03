// Native world, threat values and roles are explicit doubles. The role lookup,
// Gruul policy and auto-attack admission below are verbatim production functions.
#include <algorithm>
#include <array>
#include <iostream>
#include <map>
#include <mutex>
#include <set>
#include <stdexcept>
#include <utility>
using uint32=unsigned;
enum {HIGHGUID_PLAYER=1,CLASS_HUNTER=3};
struct ObjectGuid {
    unsigned value=0;
    ObjectGuid()=default;ObjectGuid(unsigned v):value(v){}ObjectGuid(int,unsigned v):value(v){}
    bool operator!=(ObjectGuid b)const{return value!=b.value;}
};
struct Player;struct Unit;struct PlayerbotAI;
struct Group {unsigned GetId(){return 1;}};
struct Map {std::map<unsigned,Player*> players;Player* GetPlayer(ObjectGuid g){return players[g.value];}};
struct ThreatManager {std::map<Unit*,float> values;float getThreat(Unit* u){return values[u];}};
struct HostileRefs {Unit* receiver=nullptr;Unit* GetThreatRedirectionTarget(){return receiver;}};
struct Unit {
    unsigned guid=0,entry=19044;Map* map=nullptr;bool alive=true,reach=true;Unit* victim=nullptr;
    Player* controller=nullptr;ThreatManager threat;
    virtual ~Unit()=default;
    unsigned GetGUIDLow(){return guid;}ObjectGuid GetObjectGuid(){return guid;}unsigned GetEntry(){return entry;}
    bool IsAlive(){return alive;}bool IsInMap(Unit* u){return map==u->map;}
    Unit* GetVictim(){return victim;}bool CanReachWithMeleeAttack(Unit* u){return u->reach;}
    ThreatManager& getThreatManager(){return threat;}
    Player const* GetControllingPlayer(){return controller;}
};
struct Player:Unit {
    unsigned klass=11;bool heal=false,world=true,teleported=false,md=false;Group* group=nullptr;
    PlayerbotAI* ai=nullptr;HostileRefs refs;
    bool IsInWorld(){return world;}bool IsBeingTeleported(){return teleported;}
    unsigned GetMapId(){return 565;}unsigned GetInstanceId(){return 6;}
    Map* GetMap(){return map;}Group* GetGroup(){return group;}PlayerbotAI* GetPlayerbotAI(){return ai;}
    unsigned getClass(){return klass;}bool HasAura(unsigned id){return id==34477&&md;}
    HostileRefs& getHostileRefManager(){return refs;}
};
struct PlayerbotAI {static bool IsHeal(Player* p){return p->heal;}};
struct PossibleAttackTargetsValue {static bool AllowsDamageTarget(Unit*,Player*){return true;}};
namespace ai {
namespace maulgaropening {bool AllowsAttack(Player*,Unit*,Unit*){return true;}}
namespace kaelthas {bool MayFocusPhoenix(Player*,Unit*){return true;}}
namespace wizardofoz {bool ReservedLion(Player*,Unit*){return false;}}
namespace operalovers {bool AllowsDamage(Player*,Unit*){return true;}}
namespace delrissa {bool AllowsDamage(Player*,Unit*){return true;}}
namespace malacrass {bool AllowsDamage(Player*,Unit*){return true;}}
namespace gruul {
using Key=std::pair<unsigned,unsigned>;
struct State {
    bool invalid=false;ObjectGuid boss;
    struct {std::array<unsigned,3> gruulTanks{};struct {std::map<unsigned,int> membership;}plan;}duties;
};
std::map<Key,State> states;
std::recursive_mutex mutex;
@ELIGIBLE@
@SCOPE@
@RESOLVE@
@FIND@
@MAIN@
@OFF@
bool ThreatHold(Player*,Unit*,bool&,bool* = nullptr);
@THREAT@
}
namespace targetadmission {
bool AllowsMaulgarTarget(Player*,Unit*,Unit*){return true;}
@CONTROLLER@
@ATTACK@
}
}
unsigned checks=0;
void Check(bool ok,char const* message){++checks;if(!ok)throw std::runtime_error(message);}
struct World {
    Map map;Group group;PlayerbotAI ai;Unit boss;std::array<Player,7> players;
    World(){
        ai::gruul::states.clear();boss.guid=900;boss.map=&map;
        auto& s=ai::gruul::states[{6,1}];s.boss=boss.GetObjectGuid();s.duties.gruulTanks={1,2,3};
        for(unsigned i=0;i<players.size();++i){auto& p=players[i];p.guid=i+1;p.map=&map;p.group=&group;
            p.ai=&ai;p.controller=&p;map.players[p.guid]=&p;s.duties.plan.membership[p.guid]=0;}
        players[3].klass=CLASS_HUNTER;players[4].heal=true;boss.victim=&players[0];
    }
    Player* Main(){return &players[0];}Player* Off(){return &players[1];}
    Player* Hunter(){return &players[3];}Player* Dps(){return &players[5];}
    void Threat(float mt,float ot){boss.threat.values[Main()]=mt;boss.threat.values[Off()]=ot;}
    bool Held(Player* p,bool* controlled=nullptr){bool held=false;
        Check(ai::gruul::ThreatHold(p,&boss,held,controlled),"bound Gruul policy applies");return held;}
    bool Attack(Player* p){return ai::targetadmission::AllowsAttack(p,&boss);}
};
int main(){try{
    World w;w.Threat(0,0);
    Check(w.Attack(w.Main()),"main can acquire without initial threat");
    Check(w.Held(w.Off())&&!w.Attack(w.Off()),"off-tank automatic attack waits for main lead");
    w.Threat(2000,1000);w.boss.victim=w.Off();
    Check(w.Held(w.Off())&&!w.Attack(w.Off()),"off-tank stops while native victim remains off-tank");
    w.boss.victim=w.Main();w.Threat(1280,1000);
    Check(w.Held(w.Off())&&!w.Attack(w.Off()),"off-tank holds at lead boundary");
    w.Threat(1281,1000);
    Check(!w.Held(w.Off())&&w.Attack(w.Off()),"off-tank resumes after main lead recovers");
    w.Threat(3000,2700);
    Check(!w.Attack(w.Off())&&!w.Attack(w.Off()),"both restart and existing swing admission keep off-tank held");
    w.Hunter()->md=true;w.Hunter()->refs.receiver=w.Off();w.boss.threat.values[w.Hunter()]=0;
    Check(w.Held(w.Hunter()),"MD to off-tank uses receiving tank threat despite zero hunter threat");
    w.Threat(5000,1000);w.boss.victim=w.Off();
    Check(w.Held(w.Hunter()),"MD to off-tank waits until main owns native victim");
    w.boss.victim=w.Main();Check(!w.Held(w.Hunter()),"MD to off-tank resumes with main lead");
    w.Hunter()->refs.receiver=w.Main();w.Threat(0,1000);
    bool controlled=true;Check(!w.Held(w.Hunter(),&controlled)&&!controlled,"MD to main remains unrestricted");
    Check(w.Attack(w.Hunter()),"main MD attack passes native admission");
    w.Hunter()->md=false;w.Threat(5000,2000);w.boss.threat.values[w.Dps()]=1900;
    Check(w.Held(w.Dps()),"melee DPS remains below Hurtful Strike tank");
    w.boss.threat.values[w.Dps()]=1000;Check(!w.Held(w.Dps()),"melee DPS resumes below both tanks");
    w.Dps()->reach=false;w.boss.threat.values[w.Dps()]=3000;
    Check(!w.Held(w.Dps()),"ranged DPS uses main threat ceiling");
    Check(!w.Held(&w.players[4]),"healers remain outside damage threat hold");
    w.Main()->alive=false;
    Check(w.Attack(&w.players[2]),"living reserve promoted to main remains unrestricted");
    w.players[2].alive=false;Check(w.Attack(w.Off()),"last living assigned tank can acquire boss");
    w.Main()->alive=true;w.players[2].alive=true;w.Threat(0,1000);
    w.Off()->ai=nullptr;Check(w.Attack(w.Off()),"player without bot AI remains unaffected");
    w.Off()->ai=&w.ai;w.boss.guid=901;bool held=false;
    Check(!ai::gruul::ThreatHold(w.Off(),&w.boss,held)&&w.Attack(w.Off()),"another native boss GUID unaffected");
    w.boss.guid=900;w.boss.entry=18831;Check(w.Attack(w.Off()),"council encounter unaffected");
    w.boss.entry=19044;Map other;w.boss.map=&other;Check(w.Attack(w.Off()),"another map unaffected");
    w.boss.map=&w.map;ai::gruul::states[{6,1}].invalid=true;
    Check(w.Attack(w.Off()),"invalidated ready plan does not retain threat ownership");
    std::cout<<"PASS "<<checks<<" Gruul threat assertions\n";return 0;
}catch(std::exception const& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
