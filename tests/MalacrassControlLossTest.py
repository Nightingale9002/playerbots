#!/usr/bin/env python3
"""Run actual control planning, reservation, damage protection and focus dispatch.

Party membership, matching and changed decisions are production code. Native
world/spells, known abilities and control eligibility are explicit doubles.
No live combat, threat execution or pathfinding is simulated.
"""
import argparse
from pathlib import Path
import subprocess
import sys
import tempfile
sys.dont_write_bytecode = True
from JanalaiBombHazardTest import block


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-dir', type=Path)
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    root = args.source_dir or Path(__file__).resolve().parents[1]/'playerbot'
    header = (root/'encounters/malacrass/malacrass.h').read_text(encoding='utf-8-sig')
    tactics = (root/'encounters/malacrass/malacrass.cpp').read_text(encoding='utf-8-sig')
    targets = (root/'strategy/values/PossibleAttackTargetsValue.cpp').read_text(encoding='utf-8-sig')
    fsm = (root/'encounters/malacrass/malacrass.cpp').read_text(encoding='utf-8-sig')
    delrissa = (root/'encounters/delrissa/delrissa.cpp').read_text(encoding='utf-8-sig')
    pieces = {
        '@MATCH@': 'namespace ai::delrissa { ' + block((root/'encounters/delrissa/delrissa.h').read_text(encoding='utf-8-sig'), '    struct ControlEdge') + ';\n' + block(delrissa, 'std::array<int, 4> MatchControls(') + '\n}',
        '@MEMBER@': block(delrissa, 'bool Member('),
        '@PLAN@': block(header, 'struct Plan')+';',
        '@ACTOR@': block(tactics, 'int GroupOf(')+'\n'+block(tactics, 'bool IsActor('),
        '@CURRENT@': block(tactics, 'Plan Current('),
        '@RESERVED@': block(tactics, 'bool Reserved(')+'\n'+block(tactics, 'bool AllowsDamage('),
        '@IGNORE@': block(targets, 'targetpolicy::IgnoreMode PossibleAttackTargetsValue::IgnoreModeOf('),
        '@PROTECT@': block(targets, 'bool PossibleAttackTargetsValue::ShouldProtectCrowdControl('),
        '@FOCUS@': block(fsm, '    bool UpdateFocus(').replace('bool UpdateFocus(', 'static bool MalacrassFocus(', 1),
    }
    fixture = r'''
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <map>
#include <mutex>
#include <string>
#include <tuple>
#include <vector>
#include "playerbot/TargetRulePolicy.h"
using uint32=uint32_t;using int32=int32_t;
enum {TYPEID_UNIT=1,TYPEID_PLAYER=2,CURRENT_CHANNELED_SPELL=0,SPELL_STATE_CHANNELING=1,
 NPC_GAZAKROTH=24244,REACT_PASSIVE=0};
struct ObjectGuid {uint32 counter=0,entry=0;bool IsCreature()const{return entry!=0;}
 uint32 GetEntry()const{return entry;}uint32 GetCounter()const{return counter;}
 explicit operator bool()const{return counter!=0;}
 bool operator==(ObjectGuid o)const{return counter==o.counter&&entry==o.entry;}
 bool operator!=(ObjectGuid o)const{return !(*this==o);}
 bool operator<(ObjectGuid o)const{return std::tie(counter,entry)<std::tie(o.counter,o.entry);}};
struct Unit;struct Player;struct Creature;struct PlayerbotAI;struct Group;
struct SpellEntry{uint32 Id=0;};struct Spell{SpellEntry* m_spellInfo=nullptr;
 int getState(){return 0;}uint32 GetCastedTime(){return 0;}};
struct UnitAI{bool HasReactState(uint32)const{return false;}};
struct Store {std::map<ObjectGuid,Creature*> objects;
 template<class T>auto begin(){return objects.begin();}template<class T>auto end(){return objects.end();}};
struct Map {Store store;std::map<ObjectGuid,Player*> players;Store& GetObjectsStore(){return store;}
 Unit* GetUnit(ObjectGuid);Player* GetPlayer(ObjectGuid g){auto i=players.find(g);return i==players.end()?nullptr:i->second;}};
struct Unit {ObjectGuid guid,spawner;Map* map=nullptr;Unit* victim=nullptr;bool alive=true,world=true,combat=true,player=false;
 uint32 health=100;bool ordered=false,immune=false,controlAura=false;ObjectGuid controlOwner;uint32 controlSpell=0;
 virtual ~Unit()=default;uint32 GetTypeId(){return player?TYPEID_PLAYER:TYPEID_UNIT;}
 uint32 GetMapId(){return 568;}uint32 GetEntry(){return guid.entry;}ObjectGuid GetObjectGuid(){return guid;}
 ObjectGuid GetSpawnerGuid(){return spawner;}uint32 GetGUIDLow(){return guid.counter;}
 uint32 GetHealth(){return health;}bool IsAlive(){return alive;}bool IsInWorld(){return world;}
 bool IsInCombat(){return combat;}Map* GetMap(){return map;}bool IsInMap(Unit* o){return map==o->map;}
 Unit* GetVictim(){return victim;}bool IsPlayer(){return player;}bool IsPlayerControlled(){return player;}
 bool HasCharmer(){return false;}UnitAI* AI(){return nullptr;}
 Spell* GetCurrentSpell(uint32){return nullptr;}void MeleeAttackStop(Unit*){victim=nullptr;}};
struct Creature:Unit{};
Unit* Map::GetUnit(ObjectGuid g){auto i=store.objects.find(g);return i==store.objects.end()?nullptr:i->second;}
struct GroupReference{Player* member=nullptr;GroupReference* following=nullptr;
 Player* getSource(){return member;}GroupReference* next(){return following;}};
struct Group{GroupReference* first=nullptr;GroupReference* GetFirstMember(){return first;}uint32 GetId(){return 1;}};
template<class T>struct Value{T value{};void Set(T v){value=v;}};
struct Context{std::map<std::string,Value<ObjectGuid>> values;
 template<class T>Value<T>* GetValue(char const* name){return &values[name];}};
struct Player:Unit {Group* group=nullptr;PlayerbotAI* ai=nullptr;bool tank=false,heal=false;
 std::map<std::string,uint32> known;ObjectGuid selection;
 Player(){player=true;}Group* GetGroup(){return group;}bool IsBeingTeleported(){return false;}
 bool IsInGroup(Player* p){return group==p->group;}PlayerbotAI* GetPlayerbotAI(){return ai;}
 bool CanAttack(Unit*){return true;}bool HasSpell(uint32 id){return id==710||id==18647;}
 uint32 GetInstanceId(){return 1;}void Attack(Unit* u,bool){victim=u;}void SetSelectionGuid(ObjectGuid g){selection=g;}};
struct PlayerbotAI{Player* bot;Context context;Player* GetBot(){return bot;}
 Context* GetAiObjectContext(){return &context;}static bool IsTank(Player* p){return p->tank;}
 static bool IsHeal(Player* p){return p->heal;}bool IsMelee(Player* p){return p->tank;}};
namespace WorldTimer{uint32 now=1000;uint32 getMSTime(){return now;}uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}}
struct {template<class... A>void outError(char const*,A...){}}sLog;
struct {SpellEntry entry{18647};template<class T>T const* LookupEntry(uint32){return &entry;}}sSpellTemplate;
struct SpellMgr{uint32 GetFirstSpellInChain(uint32 id){return id==18647?710:id;}};
[[maybe_unused]] SpellMgr sSpellMgr;
uint32 GetSpellCastTime(SpellEntry const*,Player*){return 1500;}
@MATCH@
namespace ai {namespace partycontrol{
struct ControlExecution{ObjectGuid owner;uint32 spell=0;explicit operator bool()const{return spell!=0;}};
ControlExecution ObserveLongControl(Player* observer,Unit* target,bool=false){
 Player* owner=target->map->GetPlayer(target->controlOwner);
 if(target->controlSpell && owner && owner->group==observer->group
   &&(target->controlAura||(owner->alive&&owner->world&&owner->map==observer->map)))
   return {target->controlOwner,target->controlSpell};
 return {};}
bool HasLongControl(Unit* u){return u->controlAura;}}
struct PossibleAttackTargetsValue{
 static targetpolicy::IgnoreMode IgnoreModeOf(Unit*);
 static bool ShouldProtectCrowdControl(Unit*,Player*);
 static bool IsOrderedFocus(Unit*,Player*);
 static bool AllowsDamageTarget(Unit*,Player*);
 static bool AllowsTarget(Unit*,Player*);
 static bool IsImmuneToDamage(Unit* u,Player*){return u->immune;}};
namespace delrissa {
 @MEMBER@
 struct Task{ObjectGuid owner,target;uint32 spell;char const* name;};
 struct Slot{Player* owner;uint32 spell;char const* name;int quality;};
 uint32 Known(Player* p,char const* name){auto i=p->known.find(name);return i==p->known.end()?0:i->second;}
}
namespace malacrass {constexpr uint32 MapId=568,Boss=24239,Bolts=43383,Siphon=43501;
 Creature* boss=nullptr;Creature* ActiveBoss(Player*){return boss&&boss->alive?boss:nullptr;}
 @PLAN@
 @ACTOR@
 bool IsSmallAdd(Creature*,Creature*){return false;}
 bool ControlEligible(delrissa::Slot const& slot,Creature* target){
   // Explicit native-type fixture: humanoid, beast, demon/elemental, undead.
   int group=GroupOf(target->GetEntry());std::string spell=slot.name;
   return (spell=="polymorph"&&(group==0||group==1))||(spell=="hibernate"&&group==1)
     ||(spell=="banish"&&group==2)||(spell=="shackle undead"&&group==3);}
 uint32 BanishRank(int,int,bool,bool){return 18647;}
 int AuraRemaining(Unit*,uint32){return 10000;}
 @CURRENT@
 @RESERVED@
}
std::mutex priorityMutex;std::map<uint32,targetpolicy::IgnoreMode>ignoreByEntry;
void LoadPriorityTargets(){}
bool PossibleAttackTargetsValue::IsOrderedFocus(Unit* u,Player*){return u->alive&&u->world&&u->ordered;}
bool PossibleAttackTargetsValue::AllowsDamageTarget(Unit* u,Player* p){return u->alive&&u->world&&!u->immune&&AllowsTarget(u,p);}
bool PossibleAttackTargetsValue::AllowsTarget(Unit* u,Player* p){return malacrass::AllowsDamage(p,u)
   &&targetpolicy::Allows(IgnoreModeOf(u),PlayerbotAI::IsTank(p));}
bool MechanicControlActor(Unit*){return true;}Unit* ControlKillTarget(Player*,Unit*){return nullptr;}
namespace partypos{bool EngagedByParty(Player*,Unit*){return true;}}
@IGNORE@
@PROTECT@
namespace dpsfsm {void SuspendOffense(Player*){}bool PartyInCombat(Player*,bool){return true;}
 @FOCUS@
}
}
int main(){using namespace ai;int checks=0,failures=0;auto check=[&](bool ok,char const* s){++checks;if(!ok){++failures;std::cerr<<"FAIL "<<s<<'\n';}};
 Map map;Group group;std::array<Player,6>players;std::array<PlayerbotAI,6>ais{{{&players[0]},{&players[1]},{&players[2]},{&players[3]},{&players[4]},{&players[5]}}};
 std::array<GroupReference,6>refs;
 for(unsigned i=0;i<6;++i){players[i].guid={i+1,0};players[i].map=&map;players[i].group=&group;players[i].ai=&ais[i];
 refs[i]={&players[i],i<5?&refs[i+1]:nullptr};map.players[players[i].guid]=&players[i];}group.first=&refs[0];players[0].tank=true;
 players[1].known["polymorph"]=12826;players[2].known["hibernate"]=18658;
 players[3].known["banish"]=18647;players[4].known["shackle undead"]=10955;
 players[5].known["banish"]=18647;players[5].alive=false;
 Creature boss;boss.guid={42,24239};boss.map=&map;malacrass::boss=&boss;map.store.objects[boss.guid]=&boss;
 std::array<Creature,4>helpers;uint32 entries[]={24240,24242,24245,24246};
 for(unsigned i=0;i<4;++i){helpers[i].guid={100+i,entries[i]};helpers[i].spawner=boss.guid;helpers[i].map=&map;map.store.objects[helpers[i].guid]=&helpers[i];}
 auto advance=[&](){WorldTimer::now+=250;return malacrass::Current(&players[0]);};
 auto plan=advance();
 check(plan.controls.size()==4,"bot assignments remain available before the first cast");
 check(plan.uncontrolled.size()==4&&plan.focus==helpers[0].guid,"unexecuted assignments stay in the kill queue");
 check(!malacrass::Reserved(&players[0],&helpers[2]),"assignment alone never grants damage protection");
 for(unsigned t=0;t<4;++t){helpers[t].controlOwner=players[t+1].guid;helpers[t].controlSpell=players[t+1].known.begin()->second;}
 plan=advance();check(plan.focus==boss.guid,"real executions remove helpers from the kill queue");
 players[1].ai=nullptr;helpers[0].controlSpell=0;plan=advance();
 check(plan.controls.size()==3&&plan.focus==helpers[0].guid,"human mage who has not cast does not reserve a helper");
 check(!malacrass::Reserved(&players[0],&helpers[0]),"human ability alone never grants protection");
 helpers[0].controlSpell=12826;
 check(malacrass::Reserved(&players[0],&helpers[0]),"human real cast protects immediately despite cached plan");
 plan=advance();
 check(plan.focus==boss.guid&&plan.uncontrolled.empty(),"human execution participates alongside bot controls");
 check(std::none_of(plan.controls.begin(),plan.controls.end(),[&](auto const& task){return task.target==helpers[0].guid;}),
   "bots do not steal a living human's executing control");
 players[1].alive=false;helpers[0].controlAura=true;plan=advance();
 check(malacrass::Reserved(&players[0],&helpers[0])&&plan.focus==boss.guid,"human death does not release an existing aura");
 helpers[0].controlAura=false;plan=advance();
 check(!malacrass::Reserved(&players[0],&helpers[0])&&plan.focus==helpers[0].guid,"dead human without aura or replacement releases target");
 players[1].alive=true;plan=advance();
 check(plan.focus==boss.guid,"human renewed execution restores shared boss focus");
 players[3].alive=false;plan=advance();
 check(plan.controls.size()==2&&plan.focus==helpers[2].guid,"controller death without replacement focuses orphan");
 check(!malacrass::Reserved(&players[0],&helpers[2])&&malacrass::AllowsDamage(&players[1],&helpers[2]),"orphan leaves damage reservation");
 check(!PossibleAttackTargetsValue::ShouldProtectCrowdControl(&helpers[2],&players[0]),"orphan no longer blocked by generic CC protection");
 check(PossibleAttackTargetsValue::ShouldProtectCrowdControl(&helpers[0],&players[0]),"remaining executions keep CC protection");
 dpsfsm::MalacrassFocus(&ais[2]);dpsfsm::MalacrassFocus(&ais[0]);
 check(players[2].victim==&helpers[2]&&players[0].victim==&helpers[2],"DPS and tank pick up orphaned melee helper");
 helpers[2].immune=true;plan=advance();check(plan.focus==boss.guid,"lingering banish immunity does not stall boss damage");
 helpers[2].immune=false;plan=advance();check(plan.focus==helpers[2].guid,"orphan enters focus when native immunity expires");
 players[5].alive=true;plan=advance();
 check(plan.controls.size()==3&&plan.focus==helpers[2].guid&&!malacrass::Reserved(&players[0],&helpers[2]),
   "replacement ability remains unexecuted until its first cast");
 check(std::any_of(plan.controls.begin(),plan.controls.end(),[&](auto const& t){return t.owner==players[5].guid&&t.target==helpers[2].guid;}),"replacement receives missing assignment");
 helpers[2].controlOwner=players[5].guid;plan=advance();
 check(plan.focus==boss.guid&&malacrass::Reserved(&players[0],&helpers[2]),"replacement real cast restores protection");
 players[3].alive=true;helpers[2].controlOwner=players[3].guid;
 players[2].alive=false;players[5].known.clear();players[5].known["polymorph"]=12826;plan=advance();
 check(plan.controls.size()==3&&plan.focus==helpers[1].guid,"compatible replacement is planned without inventing execution");
 check(std::any_of(plan.controls.begin(),plan.controls.end(),[&](auto const& t){return t.owner==players[5].guid&&t.target==helpers[1].guid&&std::string(t.name)=="polymorph";}),"spare mage covers beast after hibernate owner dies");
 helpers[1].controlOwner=players[5].guid;helpers[1].controlSpell=12826;plan=advance();
 check(plan.focus==boss.guid,"cross-class replacement protects after its real cast");
 players[2].alive=true;helpers[1].controlOwner=players[2].guid;helpers[1].controlSpell=18658;
 players[3].alive=false;players[5].known.clear();players[5].known["banish"]=18647;
 players[5].alive=false;map.store.objects.erase(helpers[2].guid);helpers[2].guid.entry=NPC_GAZAKROTH;map.store.objects[helpers[2].guid]=&helpers[2];
 // Characters DB ignore5 = tank exclusion plus independent threat exemption.
 ignoreByEntry[NPC_GAZAKROTH]=targetpolicy::FromStorage(5);plan=advance();
 check(plan.focus==helpers[2].guid&&!malacrass::Reserved(&players[1],&helpers[2]),"orphaned imp also enters kill queue");
 check(!targetpolicy::Allows(PossibleAttackTargetsValue::IgnoreModeOf(&helpers[2]),true),"imp excluded from ordinary tank pickup");
 dpsfsm::MalacrassFocus(&ais[2]);dpsfsm::MalacrassFocus(&ais[0]);
 check(players[2].victim==&helpers[2]&&players[0].victim==&boss,"DPS kills imp while tank keeps boss");
 players[2].alive=false;plan=advance();
 check(plan.focus==helpers[2].guid,"focus remains stable when another helper loses control");
 check(malacrass::AllowsDamage(&players[0],&helpers[1]),"tank can pick up other orphan while DPS finishes imp");
 helpers[2].alive=false;plan=advance();check(plan.focus==helpers[1].guid,"dead focus advances to remaining orphan");
 helpers[1].alive=false;plan=advance();check(plan.focus==boss.guid,"boss focus resumes after unmanaged helpers die");
 Creature totem;totem.guid={200,24320};totem.map=&map;totem.ordered=true;map.store.objects[totem.guid]=&totem;
 players[4].victim=&totem;dpsfsm::MalacrassFocus(&ais[4]);
 check(players[4].victim==&totem,"live ordered priority target survives encounter focus refresh");
 totem.alive=false;dpsfsm::MalacrassFocus(&ais[4]);
 check(players[4].victim==&boss,"dead ordered target releases DPS back to encounter queue");
 std::cout<<checks<<" checks, "<<failures<<" failures\n";return failures?1:0;}
'''
    for marker, code in pieces.items():
        fixture = fixture.replace(marker, code)
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='malacrass-control-loss-'))
    out.mkdir(parents=True, exist_ok=True)
    (out/'test.cpp').write_text(fixture)
    subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-Wno-missing-field-initializers',
                    '-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie',
                    '-I',str(root.parent),str(out/'test.cpp'),'-o',str(out/'test')],check=True)
    subprocess.run([str(out/'test')],check=True)


if __name__ == '__main__':
    main()
