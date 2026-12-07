#!/usr/bin/env python3
"""Run the production Tremor cast decision against explicit spell/totem doubles."""
import argparse
from pathlib import Path
import subprocess
import tempfile


def extract(source, marker):
    start = source.index(marker)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--source', type=Path)
parser.add_argument('--output-dir', type=Path)
args = parser.parse_args()
module = Path(__file__).resolve().parents[1]
source = (args.source or module / 'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8')
out = args.output_dir or Path(tempfile.mkdtemp(prefix='shaman-fear-'))
out.mkdir(parents=True, exist_ok=True)

stub = r'''
#include "playerbot/FearTotemTiming.h"
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <map>
#include <set>
#include <vector>
using uint32=uint32_t;
using int32=int32_t;
namespace feartotem=ai::feartotem;
enum { EFFECT_INDEX_0, TOTEM_SLOT_EARTH=1, CURRENT_GENERIC_SPELL=1, CURRENT_CHANNELED_SPELL=2,
       MECHANIC_FEAR=5, SPELL_AURA_MOD_FEAR=7, MAX_EFFECT_INDEX=3, TYPEID_UNIT=3 };
enum { UNIT_STAT_FLEEING=1, UNIT_STAT_STUNNED=2, UNIT_STAT_CONFUSED=4,
       UNIT_STAT_ROOT=8, UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL=7,
       UNIT_FIELD_FLAGS=1, UNIT_FLAG_SILENCED=2 };
using uint8=uint8_t;
struct ObjectGuid {
 uint32 value=0;
 uint32 GetCounter() const {return value;}
 bool operator==(ObjectGuid other) const {return value==other.value;}
};
struct SpellEntry {
 uint32 EffectAmplitude[1]={3000};bool positive=false;uint32 Mechanic=MECHANIC_FEAR;
 uint32 EffectApplyAuraName[3]={},EffectMechanic[3]={};
};
struct Spell {SpellEntry* m_spellInfo=nullptr;};
struct Unit {
 uint32 entry=18796;uint32 GetTypeId(){return TYPEID_UNIT;}uint32 GetEntry(){return entry;}
};
struct Map {
 std::map<uint32,Unit*> units;Unit* GetUnit(ObjectGuid guid){return units.at(guid.value);}
};
struct SpellAuraHolder {
 SpellEntry proto;ObjectGuid caster{1};
 bool IsDeleted() const {return false;}int32 GetAuraDuration() const {return 5000;}
 SpellEntry const* GetSpellProto() const {return &proto;}
 ObjectGuid GetCasterGuid() const {return caster;}
};
struct Aura {int32 next=2700;int32 GetPeriodicTimer(){return next;}};
struct Totem {
 bool alive=true,near=true;uint32 id=8143,duration=90000;Aura pulse;
 bool IsAlive(){return alive;}uint32 GetCreatedBySpellId(){return id;}
 Aura* GetAura(uint32,int){return &pulse;}uint32 GetTotemDuration(){return duration;}
 bool IsWithinDistInMap(void*,float){return near;}
};
struct Group;
struct Player {
 Totem* totem=nullptr;Spell* cast=nullptr;bool interrupted=false;
 bool alive=true,inWorld=true,inMap=true,fear=false;int subgroup=0;Group* group=nullptr;Map* map=nullptr;
 uint32 unitState=0;bool silenced=false;
 bool hasUnitState(uint32 mask){return unitState&mask;}bool HasFlag(int,int){return silenced;}
 std::map<int,SpellAuraHolder*> auras;
 bool IsInWorld(){return inWorld;}bool IsInMap(Player*){return inMap;}bool IsAlive(){return alive;}
 bool HasAuraType(int){return fear;}Group* GetGroup(){return group;}Map* GetMap(){return map;}
 uint32 GetMapId(){return 532;}auto const& GetSpellAuraHolderMap(){return auras;}
 uint32 GetGUIDLow(){return 1;}Totem* GetTotem(int){return totem;}
 bool IsNonMeleeSpellCasted(bool,bool,bool){return cast;}
 Spell* GetCurrentSpell(int slot){return slot==CURRENT_GENERIC_SPELL?cast:nullptr;}
 void InterruptNonMeleeSpells(bool){interrupted=true;cast=nullptr;}
};
struct GroupReference {
 Player* member;GroupReference* following=nullptr;
 Player* getSource(){return member;}GroupReference* next(){return following;}
};
struct Group {
 GroupReference* first;GroupReference* GetFirstMember(){return first;}
 bool SameSubGroup(Player* a,Player* b){return a->subgroup==b->subgroup;}
};
struct PlayerbotAI {};
struct BotMem {
 bool shFearCasting=false,shFearApplied=false,shFearFoe=false;
 ObjectGuid shFearCaster{7},shTremorCaster;
 uint32 shFearSpell=36922,shFearEnds=3500,shTremorSpell=0,shTremorEnds=0;
 uint32 shTremorHoldUntil=0,shTremorAuditAt=0;
};
struct Snapshot {Player* bot;};
struct Store {
 SpellEntry entry;
 template<class T>T const* LookupEntry(uint32){return &entry;}
} sSpellTemplate;
struct Log {template<class... T>void outError(char const*,T...) {}} sLog;
struct WorldTimer {static uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}};
bool ready=true,castSucceeds=true;int casts=0,threatUpdates=0,spellLookups=0;
struct FearData {std::map<uint32,std::pair<bool,bool>> creatures;};
std::set<uint32> learned;
void ShLearnFearSource(uint32,uint32 entry){learned.insert(entry);}
void ShUpdateTotemThreat(PlayerbotAI*,BotMem*,Snapshot&,uint32){++threatUpdates;}
uint32 SpellId(PlayerbotAI*,Player*,BotMem*,char const*,bool){++spellLookups;return 8143;}
bool Ready(Player*,uint32){return ready;}
bool IsPositiveSpell(SpellEntry const* entry){return entry->positive;}
bool ShCastTotem(PlayerbotAI*,BotMem*,Snapshot&,int,char const*,uint32){++casts;return castSucceeds;}
'''

tests = r'''
int checks=0,failures=0;
void check(bool ok,char const* message){++checks;if(!ok){++failures;std::cerr<<message<<'\n';}}
int main(){
 PlayerbotAI ai;Player bot;Snapshot s{&bot};BotMem m;
 Player same,other;other.subgroup=1;other.fear=true;
 GroupReference refs[]={{&bot},{&same},{&other}};refs[0].following=&refs[1];refs[1].following=&refs[2];
 Group group{refs};bot.group=&group;Map map;bot.map=&map;
 Unit ownSource,otherSource;otherSource.entry=17225;map.units={{1,&ownSource},{2,&otherSource}};
 SpellAuraHolder ownAura,otherAura;otherAura.caster.value=2;
 same.auras={{1,&ownAura}};other.auras={{1,&otherAura}};FearData data;
 UpdateAppliedFear(s,&m,data);
 check(!m.shFearApplied&&!m.shFearFoe&&!ShTickFearProtection(&ai,&m,s,1000)&&casts==0,
       "other subgroup fear cannot trigger applied-fear rescue");
 check(learned.empty(),"other subgroup aura cannot teach a fear source");
 same.fear=true;UpdateAppliedFear(s,&m,data);
 check(m.shFearApplied&&ShTickFearProtection(&ai,&m,s,1000)&&casts==1,
       "same subgroup applied fear retains immediate rescue");
 check(learned==std::set<uint32>{ownSource.entry},"learning also stays within the shaman subgroup");
 same.fear=false;m=BotMem{};UpdateAppliedFear(s,&m,data);
 check(!ShTickFearProtection(&ai,&m,s,2000)&&casts==1,
       "other subgroup remaining feared cannot cause another rescue cast");
 same.fear=true;same.alive=false;m=BotMem{};UpdateAppliedFear(s,&m,data);
 check(!m.shFearApplied,"dead same subgroup member is excluded");
 same.alive=true;same.inMap=false;m=BotMem{};UpdateAppliedFear(s,&m,data);
 check(!m.shFearApplied,"same subgroup member outside the map is excluded");
 bot.fear=true;bot.auras={{1,&ownAura}};m=BotMem{};UpdateAppliedFear(s,&m,data);
 check(m.shFearApplied,"shaman's own applied fear remains visible");
 bot.fear=false;casts=0;
 for(uint32 state:{UNIT_STAT_FLEEING,UNIT_STAT_STUNNED,UNIT_STAT_CONFUSED}){
  bot.unitState=state;m=BotMem{};m.shFearApplied=true;threatUpdates=spellLookups=0;
  check(!ShTickFearProtection(&ai,&m,s,1000)&&casts==0&&threatUpdates==0&&spellLookups==0,
        "control loss returns before scanning, resolving spells or attempting a totem");
 }
 bot.unitState=0;bot.silenced=true;threatUpdates=spellLookups=0;
 check(!ShTickFearProtection(&ai,&m,s,1000)&&casts==0&&threatUpdates==0&&spellLookups==0,
       "silence also returns before any cast preparation");
 bot.silenced=false;bot.unitState=UNIT_STAT_ROOT;
 check(ShTickFearProtection(&ai,&m,s,1000)&&casts==1,"root alone must still allow Tremor rescue");
 bot.unitState=0;casts=0;
 m=BotMem{};m.shFearCasting=true;
 Totem totem;bot.totem=&totem;
 check(!ShTickFearProtection(&ai,&m,s,1000)&&casts==0,"a pulse 200ms after fear keeps the live totem");
 check(m.shTremorHoldUntil==7000,"keeping Tremor reserves its earth slot through the pulse window");
 totem.pulse.next=2000;
 check(ShTickFearProtection(&ai,&m,s,1000)&&casts==1,"pulse before fear replaces with the faster pulse");
 check(!ShTickFearProtection(&ai,&m,s,1100)&&casts==1,"same enemy cast never restarts the clock twice");
 m.shFearEnds+=100;
 check(!ShTickFearProtection(&ai,&m,s,1200)&&casts==1,"one map-update deadline drift cannot cause another cast");
 m=BotMem{};m.shFearCasting=true;casts=0;totem.pulse.next=2700;totem.duration=5000;
 check(ShTickFearProtection(&ai,&m,s,1000)&&casts==1,"totem expiring before the protection window is replaced");
 m=BotMem{};m.shFearCasting=true;casts=0;totem.duration=90000;totem.near=false;
 check(ShTickFearProtection(&ai,&m,s,1000)&&casts==1,"out-of-range totem cannot cover the shaman");
 m=BotMem{};m.shFearCasting=true;casts=0;bot.totem=nullptr;
 check(ShTickFearProtection(&ai,&m,s,1000)&&casts==1,"missing Tremor is placed during the cast window");
 m=BotMem{};m.shFearCasting=true;m.shFearEnds=6000;casts=0;
 check(!ShTickFearProtection(&ai,&m,s,1000)&&casts==0,"long cast waits to align the first protection pulse");
 check(ShTickFearProtection(&ai,&m,s,3100)&&casts==1,"long cast places Tremor when the timing window opens");
 m=BotMem{};m.shFearCasting=true;casts=0;ready=false;
 check(!ShTickFearProtection(&ai,&m,s,1000)&&casts==0,"spell cooldown prevents a cast");
 ready=true;SpellEntry positive;positive.positive=true;Spell healing{&positive};bot.cast=&healing;
 check(!ShTickFearProtection(&ai,&m,s,1000)&&casts==0&&!bot.interrupted,"fear timing does not interrupt healing");
 SpellEntry negative;Spell damage{&negative};bot.cast=&damage;
 check(ShTickFearProtection(&ai,&m,s,1000)&&casts==1&&bot.interrupted,"offensive cast yields to fear protection");
 m=BotMem{};m.shFearCasting=true;casts=0;bot.cast=nullptr;castSucceeds=false;
 check(!ShTickFearProtection(&ai,&m,s,1000)&&m.shTremorEnds==0,"failed cast is not remembered as handled");
 castSucceeds=true;casts=0;m.shFearEnds=1000;
 check(!ShTickFearProtection(&ai,&m,s,1000)&&casts==0,"finished enemy casts do not trigger protection");
 m.shFearEnds=3500;sSpellTemplate.entry.EffectAmplitude[0]=0;
 check(!ShTickFearProtection(&ai,&m,s,1000)&&casts==0,"missing periodic data cannot trigger a replacement");
 std::cout<<"ShamanFearProtection: "<<checks<<" checks, "<<failures<<" failures\n";
 return failures?1:0;
}
'''

cpp = out / 'shaman_fear_protection.cpp'
start = source.index('        auto learnAppliedFear =')
end = source.index('        m->shFearFoe = m->shFearFoe || m->shFearCasting;', start)
applied = 'void UpdateAppliedFear(Snapshot& s,BotMem* m,FearData& data) {\n' + source[start:end] + '\n}\n'
cpp.write_text(stub + '\n' + applied + extract(source, 'bool ShTickFearProtection(') + '\n' + tests, encoding='utf-8')
binary = out / 'shaman_fear_protection'
subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-no-pie', '-fsanitize=address,undefined',
                '-fno-omit-frame-pointer', '-I', str(module), str(cpp), '-o', str(binary)], check=True)
subprocess.run([str(binary)], check=True, timeout=15)
