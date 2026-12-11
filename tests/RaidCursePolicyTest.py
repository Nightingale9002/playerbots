#!/usr/bin/env python3
"""Execute production curse assignment/observation with explicit world/spell stubs."""
from pathlib import Path
import argparse
import subprocess
import tempfile

MODULE = Path(__file__).resolve().parents[1]
ROOT = MODULE.parents[2]
parser = argparse.ArgumentParser()
parser.add_argument('--output', type=Path)
parser.add_argument('--negative-control', action='store_true')
args = parser.parse_args()
source = (MODULE / 'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8')

def function(signature, text=source):
    start = text.index(signature)
    brace = text.index('{', start)
    while ';' in text[start:brace]:
        start = text.index(signature, start + len(signature))
        brace = text.index('{', start)
    depth = 1
    pos = brace + 1
    while depth:
        depth += (text[pos] == '{') - (text[pos] == '}')
        pos += 1
    return text[start:pos]

curator = (MODULE / 'playerbot/encounters/curator/curator.cpp').read_text(encoding='utf-8')
maulgar = (MODULE / 'playerbot/encounters/maulgar/maulgar.cpp').read_text(encoding='utf-8')
production = '\n'.join(function(signature) for signature in [
    '    bool RaidDebuffTarget(Player*',
    '    std::vector<ai::raiddebuff::Curse> RaidCurseAuras(',
    '    std::vector<ai::raiddebuff::Warlock> RaidWarlocks(',
    '    bool CuratorDoomWindow(',
    '    int RaidWarlockCurse(',
    '    bool RaidCurseDue(',
    '    bool TryCuratorTimedDoom(',
    '    bool WarlockCurseTick(',
])
gate = function('    bool AllowsAutomaticCurse(')
zuljin = (MODULE / 'playerbot/encounters/zuljin/zuljin.cpp').read_text(encoding='utf-8')
eagle_curse = function('bool EagleCurseTarget(', zuljin)
assert 'spell->Dispel == DISPEL_CURSE\n                && !raiddebuff::AllowsAutomaticCurse' in zuljin
if args.negative_control:
    old_choice = ('        if (zuljin::EagleCurseTarget(ai->GetBot(), target))\n'
                  '            return SpellId(ai, ai->GetBot(), m, CurseName(Agony), false) ? Agony : -1;\n')
    assert production.count(old_choice) == 1
    production = production.replace(old_choice, '')
stub = r'''
#include "playerbot/strategy/RaidDebuffPolicy.h"
#include "AI/ScriptDevAI/scripts/eastern_kingdoms/karazhan/CuratorActions.h"
#include <cassert>
#include <cctype>
#include <iostream>
#include <map>
#include <memory>
#include <string>
using uint32=uint32_t; using uint64=uint64_t;
constexpr int TYPEID_UNIT=1, CLASS_WARLOCK=9, POWER_MANA=0;
struct ObjectGuid {
 uint64 id=0; uint64 GetRawValue()const{return id;}
 bool operator==(ObjectGuid o)const{return id==o.id;}
 bool operator!=(ObjectGuid o)const{return id!=o.id;}
};
class Creature; class Unit; class Player; class PlayerbotAI;
struct SpellEntry {uint32 Id=0; int duration=0; uint32 cost=0;};
struct SpellStore {
 std::map<uint32,SpellEntry> spells;
 SpellEntry const* LookupSpellInfo(uint32 id){auto i=spells.find(id);return i==spells.end()?nullptr:&i->second;}
} sServerFacade;
struct SpellMgr {uint32 GetFirstSpellInChain(uint32 id){return id>=1000&&id<2000?id-1000:id;}} sSpellMgr;
struct SpellAuraHolder {
 uint32 id; ObjectGuid caster; int duration;
 uint32 GetId()const{return id;} ObjectGuid GetCasterGuid()const{return caster;}
 int GetAuraDuration()const{return duration;}
};
struct Store {
 std::map<uint32,Creature*> objects;
 template<class T> auto begin(){return objects.begin();}
 template<class T> auto end(){return objects.end();}
};
struct Map {
 bool dungeon=false,raid=false; uint32 id=530,maxPlayers=10; Store store;
 bool IsDungeon(){return dungeon;} bool IsRaid(){return raid;}
 uint32 GetMaxPlayers()const{return maxPlayers;}
 Store& GetObjectsStore(){return store;}
};
class Unit {
public:
 virtual ~Unit()=default;
 bool alive=true,world=true,combat=true,evocation=false,enrage=false;
 int type=TYPEID_UNIT, level=73; uint32 entry=0,mana=100; Map* map=nullptr;
 ObjectGuid guid; std::multimap<uint32,SpellAuraHolder*> auras;
 Unit* victim=nullptr; bool nearby=true;
 struct Threat {float value=0;float getThreat(Player*){return value;}} threat;
 Threat& getThreatManager(){return threat;} Unit* GetVictim(){return victim;}
 bool IsWithinDistInMap(Unit* target,float){return nearby&&IsInMap(target);}
 int GetTypeId(){return type;} bool IsAlive(){return alive;} bool IsInWorld(){return world;}
 bool IsInCombat(){return combat;} bool IsInMap(Unit* o){return map==o->map;}
 int GetLevelForTarget(Player*){return level;} Map* GetMap(){return map;}
 uint32 GetMapId()const{return map->id;} uint32 GetEntry()const{return entry;}
 bool HasAura(uint32 id){return id==30403&&enrage;}
 uint32 GetPower(int){return mana;} ObjectGuid GetObjectGuid(){return guid;}
 std::multimap<uint32,SpellAuraHolder*>& GetSpellAuraHolderMap(){return auras;}
};
struct CreatureAI {virtual ~CreatureAI()=default;};
struct CombatAI:CreatureAI {
 uint32 remaining=11000; bool enabled=true;
 bool GetCombatActionRemaining(uint32 action,uint32& out){assert(action==2);out=remaining;return enabled;}
};
class Creature: public Unit {
public: bool boss=true; CreatureAI* ai=nullptr;
 bool IsWorldBoss(){return boss;} CreatureAI* AI(){return ai;}
};
struct GroupReference {
 Player* player=nullptr; GroupReference* following=nullptr;
 Player* getSource(){return player;} GroupReference* next(){return following;}
};
struct Group {GroupReference* first=nullptr;GroupReference* GetFirstMember(){return first;}};
class Player: public Unit {
public:
 bool teleport=false; unsigned known=31; PlayerbotAI* ai=nullptr; Group* group=nullptr;
 int cls=CLASS_WARLOCK;
 bool IsBeingTeleported(){return teleport;} int getClass(){return cls;}
 PlayerbotAI* GetPlayerbotAI(){return ai;} Group* GetGroup(){return group;}
 uint32 GetGUIDLow(){return uint32(guid.id);} char const* GetName(){return "fixture";}
};
class PlayerbotAI {public:Player* bot=nullptr;Player* GetBot(){return bot;}};
struct BotMem {
 uint32 wlCurseSkipUntil=0,wlCurseSpell=0; ObjectGuid wlCurseTarget;
 int wlCurseTries=0;
};
std::map<uint32,BotMem> memories;
BotMem* Mem(uint32 id){return &memories[id];}
uint32 SpellId(PlayerbotAI*,Player* player,BotMem*,char const* name,bool=false) {
 for(int i=0;i<ai::raiddebuff::CurseCount;++i)
  if(name==std::string(ai::raiddebuff::CurseName(i)))return player->known&(1u<<i)?101+i:0;
 return 0;
}
struct Spell {static uint32 CalculatePowerCost(SpellEntry const* spell,Unit*){return spell->cost;}};
int GetSpellDuration(SpellEntry const* spell){return spell->duration;}
struct Snapshot {Player* bot=nullptr; Unit* target=nullptr;};
uint32 currentTime=100000;
struct WorldTimer {static uint32 getMSTime(){return currentTime;}};
struct Config {float sightDistance=90;} sPlayerbotAIConfig;
struct Log {template<class... T> void outError(char const*,T...){} template<class... T> void outString(char const*,T...){}} sLog;
std::string cast; Unit* castTarget=nullptr; bool castResult=true;
bool TryCast(PlayerbotAI*,BotMem*,Snapshot& s,char const* name,Unit* target) {
 cast=name;castTarget=target?target:s.target;return castResult;
}
int TargetAuraRemain(PlayerbotAI* ai,Player* bot,BotMem* m,char const* name,Unit* target) {
 uint32 id=SpellId(ai,bot,m,name);int duration=0;
 for(auto const& entry:target->auras)
  if(sSpellMgr.GetFirstSpellInChain(entry.first)==id)duration=std::max(duration,entry.second->duration);
 return duration;
}
namespace ai::curator {
constexpr uint32 Boss=15691;
bool Evocation(Unit* target){return target->evocation;}
bool IsBoss(Unit* target){return target&&target->GetMapId()==532&&target->GetEntry()==15691;}
Creature* ActiveBoss(Player* bot){for(auto const& row:bot->GetMap()->store.objects)if(IsBoss(row.second))return row.second;return nullptr;}
// CURATOR_DOOM_WINDOW
}
namespace encountergroup {bool Active(Player*){return true;} bool AllowsTarget(Player*,Unit*){return true;}}
namespace maulgarmovement {
// MAULGAR_CURSE_DUTY
}
namespace partypos {bool EngagedByParty(Player*,Unit*){return true;}}
'''
stub = stub.replace('// CURATOR_DOOM_WINDOW', function('    bool DoomWindow(', curator)).replace('// MAULGAR_CURSE_DUTY', function('    bool Blindeye(', maulgar) + '\n' + function('    bool CurseDuty(', maulgar))
stub += '\nnamespace ai { namespace zuljin {\nconstexpr uint32 Boss=23863;\n' \
        'bool eagle=false; bool Eagle(Player*){return eagle;}\n' + eagle_curse + '\n} }\n'
cases = r'''
int checks=0;
void check(bool result,char const* name){++checks;if(!result){std::cerr<<name<<"\n";std::abort();}}
int slotFor(std::vector<ai::raiddebuff::Assignment> const& plan,uint64 id){for(auto a:plan)if(a.guid==id)return a.slot;return -1;}
int main(){
 using namespace ai::raiddebuff;
 // Pure production assignment: priority, stable existing owners, external
 // reservations, removal/new arrival and absent skills.
 for(unsigned n=1;n<=8;++n){std::vector<Warlock> ws;for(unsigned i=n;i;--i)ws.push_back({i,31});
  auto p=Assign(ws,{});for(unsigned i=1;i<=n;++i)check(slotFor(p,i)==(i<=5?int(i-1):-1),"priority and overflow");}
 auto p=Assign({{1,31},{2,31},{3,31}},{{Elements,2,10000},{Recklessness,1,10000},{Weakness,3,10000}});
 check(slotFor(p,2)==Elements&&slotFor(p,1)==Recklessness&&slotFor(p,3)==Doom,"preserve required owners and upgrade low slot");
 p=Assign({{1,31},{3,31}},{{Elements,2,10000},{Agony,3,10000}});
 check(slotFor(p,1)==Recklessness&&slotFor(p,3)==Doom,"dead owner reserves aura until expiry; upgrade lower duty");
 p=Assign({{1,31},{3,31}},{{Agony,3,10000}});
 check(slotFor(p,1)==Elements&&slotFor(p,3)==Recklessness,"expired missing elements is filled first");
 p=Assign({{1,31}},{{Elements,999,10000},{Agony,888,10000}});
 check(slotFor(p,1)==Recklessness,"human elements and agony preserved");
 check(slotFor(Assign({{1,2}},{}),1)==Recklessness,"missing known spell skipped");
 p=Assign({{1,3},{2,1}},{});
 check(slotFor(p,2)==Elements&&slotFor(p,1)==Recklessness,"augment skill matching fills both high priorities");
 for(uint32 until=0;until<=100000;until+=1000)
  check(DoomWindow(until,20000,60000)==(until>=42000&&until<=58000),"timed doom window boundaries");
 Map map; Creature boss; CombatAI combat; boss.map=&map;boss.guid.id=100;boss.ai=&combat;
 Player one,two,three,human; PlayerbotAI a,b,c;
 one.guid.id=1;two.guid.id=2;three.guid.id=3;human.guid.id=999;
 one.map=two.map=three.map=human.map=&map;a.bot=&one;b.bot=&two;c.bot=&three;one.ai=&a;two.ai=&b;three.ai=&c;
 Group group;GroupReference r1{&one,nullptr},r2{&two,nullptr},r3{&three,nullptr},rh{&human,nullptr};
 group.first=&r1;one.group=&group;
 check(RaidDebuffTarget(&one,&boss),"world boss rank and effective73 accepted");
 map.dungeon=true;check(!RaidDebuffTarget(&one,&boss),"five player dungeon excluded");
 map.raid=true;check(!RaidDebuffTarget(&one,&boss),"ten player raid keeps no expose duty");
 map.maxPlayers=25;check(RaidDebuffTarget(&one,&boss),"25 player raid boss included");
 boss.level=72;check(!RaidDebuffTarget(&one,&boss),"effective non73 excluded");boss.level=73;
 boss.boss=false;check(!RaidDebuffTarget(&one,&boss),"ordinary level73 elite excluded");boss.boss=true;
 map.dungeon=map.raid=false;
 BotMem memory;Snapshot snap{&one,&boss};
 check(RaidWarlockCurse(&a,&memory,&boss)==Elements,"single warlock keeps elements");
 r1.following=&r2;r2.following=&r3;r3.following=&rh;two.group=three.group=&group;
 check(RaidWarlockCurse(&b,Mem(2),&boss)==Recklessness,"second bot gets recklessness");
 check(RaidWarlockCurse(&c,Mem(3),&boss)==Doom,"third bot gets doom");
 one.nearby=false;one.combat=false;
 check(RaidWarlockCurse(&b,Mem(2),&boss)==Elements,"far same-map idle warlock does not reserve elements");
 one.nearby=true;one.combat=true;
 SpellAuraHolder humanElements{1101,{999},10000};boss.auras.emplace(1101,&humanElements);
 check(RaidWarlockCurse(&a,&memory,&boss)==Recklessness,"other rank human elements reserves first slot");
 boss.auras.clear();
 check(WarlockCurseTick(&a,&memory,snap)&&cast=="curse of the elements","FSM applies assigned curse");
 SpellAuraHolder elements{101,{1},10000};boss.auras.emplace(101,&elements);
 check(!WarlockCurseTick(&a,&memory,snap),"FSM preserves active own utility curse");
 elements.duration=1500;check(WarlockCurseTick(&a,&memory,snap),"utility refresh only near expiry");
 check(!AllowsAutomaticCurse(&one,&boss,"curse of agony"),"old engine cannot overwrite assigned utility");
 boss.auras.clear();SpellAuraHolder doomAura{103,{3},1};boss.auras.emplace(103,&doomAura);
 check(!RaidCurseDue(&c,Mem(3),&boss,Doom),"doom never clips last millisecond");
 boss.auras.clear();SpellAuraHolder agonyAura{104,{3},1};boss.auras.emplace(104,&agonyAura);
 check(!RaidCurseDue(&c,Mem(3),&boss,Agony),"agony never clips last millisecond");boss.auras.clear();
 map.dungeon=true;map.raid=false;
 check(AllowsAutomaticCurse(&one,&boss,"curse of agony"),"five player old engine behavior preserved");
 map.dungeon=false;
 r1.following=nullptr;
 SpellAuraHolder externalE{101,{901},999999},externalR{102,{902},999999},externalD{103,{903},999999};
 boss.auras.emplace(101,&externalE);boss.auras.emplace(102,&externalR);boss.auras.emplace(103,&externalD);
 SpellAuraHolder ownAgony{104,{1},0};snap.target=&boss;
 for(int cycle=0;cycle<3;++cycle){
  check(WarlockCurseTick(&a,&memory,snap)&&cast=="curse of agony","agony renewal succeeds across three cycles");
  ownAgony.duration=24000;boss.auras.emplace(104,&ownAgony);currentTime+=1000;
  check(!WarlockCurseTick(&a,&memory,snap)&&memory.wlCurseTries==0&&memory.wlCurseSkipUntil==0,"observed successful curse resets failure backoff");
  ownAgony.duration=0;boss.auras.erase(104);currentTime+=23000;
 }
 boss.auras.clear();
 // The phase-specific damage scheduler and ordinary/legacy rotations must
 // agree across repeated ticks, including multiple independently cursed bots.
 boss.entry=23863;map.id=568;map.raid=true;ai::zuljin::eagle=true;
 r1.following=&r2;r2.following=nullptr;
 check(RaidWarlockCurse(&a,&memory,&boss)==Agony&&RaidWarlockCurse(&b,Mem(2),&boss)==Agony,
  "every Eagle warlock uses agony rather than utility assignment");
 elements.duration=10000;boss.auras.emplace(101,&elements);
 check(WarlockCurseTick(&a,&memory,snap)&&cast=="curse of agony","Eagle ordinary rotation replaces utility once");
 check(!AllowsAutomaticCurse(&one,&boss,"curse of the elements"),"legacy rotation cannot restore elements during Eagle");
 check(AllowsAutomaticCurse(&two,&boss,"curse of agony"),"second Eagle warlock can apply its own agony");
 check(AllowsAutomaticCurse(&two,&boss,"Curse of Agony"),"DBC spell names share the ordinary lowercase curse assignment");
 check(!AllowsAutomaticCurse(&two,&boss,"Curse of the Elements"),"DBC utility curse cannot overwrite Eagle agony");
 boss.auras.clear();ownAgony.duration=24000;boss.auras.emplace(104,&ownAgony);
 for(int tick=0;tick<4;++tick){
  check(!WarlockCurseTick(&a,&memory,snap),"Eagle repeated ticks preserve own agony");
  check(!AllowsAutomaticCurse(&one,&boss,"curse of the elements"),"Eagle repeated ticks never switch back to elements");
 }
 check(RaidCurseDue(&b,Mem(2),&boss,Agony),"another warlock agony does not reserve our Eagle curse");
 check(!RaidCurseDue(&a,&memory,&boss,Agony),"own Eagle agony never clipped");
 ownAgony.duration=0;
 check(WarlockCurseTick(&a,&memory,snap)&&cast=="curse of agony","expired own Eagle agony renews");
 one.known &= ~(1u<<Agony);
 check(RaidWarlockCurse(&a,&memory,&boss)<0,"unlearned Eagle agony does not fall back to elements");
 one.known=31;ai::zuljin::eagle=false;boss.auras.clear();
 check(RaidWarlockCurse(&a,&memory,&boss)==Elements,"Eagle end restores ordinary assignment");
 ai::zuljin::eagle=true;boss.entry=15691;
 check(RaidWarlockCurse(&a,&memory,&boss)==Elements,"Eagle override restricted to Zuljin target");
 ai::zuljin::eagle=false;
 map.id=532;map.raid=true;boss.entry=15691;map.store.objects.emplace(100,&boss);
 for(uint32 id:{30236u,30239u,30240u,30241u})sServerFacade.spells[id]={id,0,10};
 sServerFacade.spells[30254]={30254,20000,0};sServerFacade.spells[103]={103,60000,0};
 // Native ExecuteAction checks remaining mana AFTER each attempted summon.
 // Exhaustively compare the production floor formula against that loop.
 for(uint32 mana=0;mana<=1000;++mana){uint32 remaining=mana,count=0;
  do{++count;if(remaining>=10)remaining-=10;else break;}while(remaining>=10);
  check(std::max(1u,mana/10)==count,"native mana threshold matches flare count");}
 r1.following=nullptr;boss.mana=50;combat.remaining=11000;
 check(CuratorDoomWindow(&a,&memory,&boss),"55s until evocation enters cast window");
 check(RaidWarlockCurse(&a,&memory,&boss)==Doom,"solo temporarily overrides elements with timed doom");
 Creature flare;flare.map=&map;flare.guid.id=200;flare.entry=17096;snap.target=&flare;
 check(TryCuratorTimedDoom(&a,&memory,snap)&&castTarget==&boss&&snap.target==&flare,"current flare target retained while curse targets boss");
 boss.auras.emplace(103,&doomAura);doomAura.caster={1};doomAura.duration=60000;
 check(RaidWarlockCurse(&a,&memory,&boss)<0,"solo keeps scheduled doom through nonwindow");
 boss.mana=100;check(!TryCuratorTimedDoom(&a,&memory,snap),"active doom cannot be recast");
 boss.auras.clear();boss.mana=50;
 r1.following=&r2;r2.following=&r3;r3.following=nullptr;
 check(RaidWarlockCurse(&a,&memory,&boss)==Elements&&RaidWarlockCurse(&b,Mem(2),&boss)==Recklessness
  &&RaidWarlockCurse(&c,Mem(3),&boss)==Doom,"three warlocks use normal doom owner");
 r2.following=nullptr;
 check(RaidWarlockCurse(&a,&memory,&boss)==Elements&&RaidWarlockCurse(&b,Mem(2),&boss)==Doom,"two warlocks preserve elements while second casts doom");
 boss.mana=100;check(RaidWarlockCurse(&b,Mem(2),&boss)==Recklessness,"outside timing window restore normal priorities");
 boss.mana=50;boss.evocation=true;check(!CuratorDoomWindow(&a,&memory,&boss),"cannot start doom after evocation already began");
 boss.evocation=false;boss.enrage=true;check(!CuratorDoomWindow(&a,&memory,&boss),"enraged curator has no next evocation");
 boss.enrage=false;sServerFacade.spells[30239].cost=11;
 check(!CuratorDoomWindow(&a,&memory,&boss),"different native summon costs decline prediction");
 std::cout<<"PASS "<<checks<<" production curse checks\n";
}
'''
with tempfile.TemporaryDirectory(prefix='raid-curse-') as directory:
    fixture = Path(directory) / 'fixture.cpp'
    binary = Path(directory) / 'fixture'
    fixture.write_text(stub + '\nnamespace ai { namespace dpsfsm {\n' + production
                       + '\n} }\nusing namespace ai::dpsfsm;\nnamespace ai { namespace raiddebuff {\n' + gate + '\n} }\n'
                       + cases, encoding='utf-8')
    if args.output:
        args.output.mkdir(parents=True, exist_ok=True)
        (args.output / 'fixture.cpp').write_bytes(fixture.read_bytes())
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1', '-g',
                    '-fsanitize=address,undefined', '-fno-pie', '-no-pie', '-I', str(MODULE),
                    '-I', str(ROOT / 'src/game'),
                    str(fixture), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
