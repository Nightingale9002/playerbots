#!/usr/bin/env python3
"""Run extracted priest group selection against local TBC DBC spell fixtures.

Ubuntu-20.04 Python/g++ with ASan/UBSan; no game server is started. The two
production selectors and their existing party helpers execute verbatim. Native
spell execution, actor state, LOS and immunity are explicit test seams. Full FSM
priority/role integration and area-heal rank admission are checked statically.
"""
from pathlib import Path
import argparse
import hashlib
import json
import struct
import subprocess


MODULE = Path(__file__).resolve().parents[1]
REPO = MODULE.parents[2]


def function(text, signature):
    begin = text.index(signature)
    opening = text.index("{", begin)
    depth, end = 1, opening + 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[begin:end]


def dbc(path):
    blob = path.read_bytes()
    magic, count, fields, size, _ = struct.unpack_from("<4sIIII", blob)
    assert magic == b"WDBC" and size == fields * 4
    return [struct.unpack_from(f"<{fields}I", blob, 20 + i * size) for i in range(count)]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--dbc", type=Path, default=REPO.parent / "x64_Debug/dbc")
    parser.add_argument("--source", type=Path, default=MODULE / "playerbot/strategy/DpsFsm.cpp")
    parser.add_argument("--build-dir", type=Path, default=Path("/root/nb-build/tests/priest-group-heal"))
    args = parser.parse_args()
    source = args.source.read_text(encoding="utf-8-sig")
    helpers_path = MODULE / "playerbot/HealCastEstimate.h"
    helpers = helpers_path.read_text(encoding="utf-8-sig")
    production = "\n".join(function(source, sig) for sig in (
        "static HealTgt const* HealPriestGroupTarget(", "static bool HealPriestGroup("))
    party_helpers = "\n".join(function(helpers, sig) for sig in (
        "inline float PartyRadius(", "inline void PartyTargets("))
    tick = function(source, "static ai::dpsfsm::TickResult ExecuteHealing(")
    group_call = tick.index("HealPriestGroup(ai, m, s, cfg, list)")
    assert tick.index('if (emergencyPending) return HoldWait(m, "heal emergency")') < group_call
    assert tick.index("if (role == 3) return TickResult::Decline") < group_call
    assert "role != 1 && !lowMana && " in tick[group_call - 40:group_call]
    assert group_call < tick.index("// ---- ③")
    assert "s.selfHp" not in production
    assert 's.bot->getClass() != CLASS_PRIEST && !lowMana && cfg->groupHeal' in tick
    disc = function(source, "static ai::dpsfsm::TickResult TickHealDiscLead(")
    assert disc.index("State::Emergency") < disc.index("HealPriestGroup(ai, m, s, cfg, list)")
    assert "if (!tankDying && HealPriestGroup" in disc
    named = function(source, "static bool HealCastNamed(")
    assert "!IsAreaOfEffectSpell(entry)" in named, "Group heals must retain their learned rank"
    spells = {r[0]: r for r in dbc(args.dbc / "Spell.dbc")}
    radii = {r[0]: r for r in dbc(args.dbc / "SpellRadius.dbc")}
    ranges = {r[0]: r for r in dbc(args.dbc / "SpellRange.dbc")}
    fixtures = []
    for sid, target, radius in [(596, 20, 30), (25316, 20, 30), (34861, 37, 15), (34866, 37, 15)]:
        row = spells[sid]
        assert row[65] == 10 and row[86] == target and not row[89]
        radius_id = row[92]
        actual = struct.unpack("<f", struct.pack("<I", radii[radius_id][1]))[0]
        assert actual == radius
        fixtures.append("{%d,{{%s},{%s},{%s},%d,%d}}" % (sid,
            ",".join(map(str, row[65:68])), ",".join(map(str, row[86:89])),
            ",".join(map(str, row[92:95])), row[0], row[40]))
    radius_data = ",".join("{%d,{%s}}" % (rid, struct.unpack("<f", struct.pack("<I", radii[rid][1]))[0])
                           for rid in {spells[s][92] for s in [596, 25316, 34861, 34866]})
    range_data = ",".join("{%d,{%s}}" % (rid, struct.unpack("<f", struct.pack("<I", ranges[rid][2]))[0])
                          for rid in {spells[s][40] for s in [596, 25316, 34861, 34866]})
    generated = PREFIX.replace("@SPELLS@", ",\n".join(fixtures)).replace("@RADII@", radius_data).replace("@RANGES@", range_data)
    generated += "\nnamespace ai { namespace healcast {\n" + party_helpers + "\n}}\n"
    generated += production + "\n" + TESTS
    args.build_dir.mkdir(parents=True, exist_ok=True)
    cpp = args.build_dir / "PriestGroupHealTest.cpp"
    binary = args.build_dir / "PriestGroupHealTest"
    cpp.write_text(generated, encoding="utf-8")
    subprocess.run(["g++", "-std=c++17", "-I", str(MODULE), "-Wall", "-Wextra", "-Werror", "-O1", "-g",
                    "-fsanitize=address,undefined", "-fno-pie", "-no-pie", str(cpp), "-o", str(binary)], check=True)
    result = subprocess.run([str(binary)], check=True, text=True, capture_output=True)
    print(result.stdout, end="")
    report = dict(source=str(args.source), source_sha256=hashlib.sha256(source.encode()).hexdigest(),
        helper_sha256=hashlib.sha256(helpers.encode()).hexdigest(),
        extracted_sha256=hashlib.sha256((production + party_helpers).encode()).hexdigest(),
        spell_ids=[596, 25316, 34861, 34866], sanitizer="address,undefined", checks=result.stdout.strip(),
        scope="Executed extracted selectors/party helpers; static full FSM priority/role/rank integration; no gameplay run")
    (args.build_dir / "results.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")


PREFIX = r'''
#include "playerbot/HealingStrategy.h"
namespace healing=ai::healing;
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <list>
#include <map>
#include <string>
#include <vector>
using uint8=uint8_t;using uint32=uint32_t;using SpellEffectIndex=unsigned;
constexpr uint32 MAX_EFFECT_INDEX=3,SPELL_EFFECT_HEAL=10,CLASS_PRIEST=5;
constexpr uint32 TARGET_ENUM_UNITS_PARTY_WITHIN_CASTER_RANGE=20,TARGET_UNIT_FRIEND_AND_PARTY=37;
constexpr unsigned EFFECT_MASK_ALL=7,SPELLMOD_RADIUS=0;constexpr float AOE_LEEWAY=2.0;
struct SpellEntry {uint32 Effect[3],EffectImplicitTargetA[3],EffectRadiusIndex[3],Id,rangeIndex;};
struct Player;struct Pet;struct Group;
struct Unit {
    float hp=100,x=0;bool alive=true,world=true,los=true,assist=true,immune=false,healable=true;int map=1;
    virtual ~Unit()=default;virtual Player const* GetControllingPlayer()const{return nullptr;}
    bool IsAlive()const{return alive;}bool IsInWorld()const{return world;}
    bool IsInMap(Unit const* other)const{return map==other->map;}
    float GetHealthPercent()const{return hp;}
    bool IsWithinDistInMap(Unit const* other,float radius)const{return IsInMap(other)&&std::abs(x-other->x)<radius;}
    bool IsWithinLOSInMap(Unit const* other,bool)const{return other->los;}
    bool CanAssistSpell(Unit const* other,SpellEntry const*)const{return other->assist;}
    bool IsImmuneToSpell(SpellEntry const*,bool,unsigned,Player*)const{return immune;}
};
struct Player:Unit {
    Group* group=nullptr;Pet* pet=nullptr;uint8 subgroup=0;uint32 cls=CLASS_PRIEST;bool moving=false,walking=false;float radiusMod=1;
    Player const* GetControllingPlayer()const override{return this;}
    Group* GetGroup()const{return group;}Pet* GetPet()const{return pet;}uint8 GetSubGroup()const{return subgroup;}
    uint32 getClass()const{return cls;}bool IsMoving()const{return moving;}bool IsWalking()const{return walking;}
    void ApplySpellMod(uint32,unsigned,float& value,bool){value*=radiusMod;}
};
struct Pet:Unit {Player* owner=nullptr;Player const* GetControllingPlayer()const override{return owner;}};
struct GroupReference {Player* member;GroupReference* following=nullptr;Player* getSource()const{return member;}GroupReference* next()const{return following;}};
struct Group {
    std::list<GroupReference> refs;
    void add(Player* p,uint8 subgroup=0){
        refs.push_back({p,nullptr});auto tail=std::prev(refs.end());if(tail!=refs.begin())std::prev(tail)->following=&*tail;
        p->group=this;p->subgroup=subgroup;
    }
    GroupReference* GetFirstMember(){return refs.empty()?nullptr:&refs.front();}
    GroupReference const* GetFirstMember()const{return refs.empty()?nullptr:&refs.front();}
};
using UnitList=std::list<Unit*>;
struct Radius {float value;};struct Range {float value;};
template<class T>struct Store {std::map<uint32,T> values;T const* LookupEntry(uint32 id){auto it=values.find(id);return it==values.end()?nullptr:&it->second;}};
Store<Radius> sSpellRadiusStore{{@RADII@}};Store<Range> sSpellRangeStore{{@RANGES@}};
float GetSpellRadius(Radius const* r){return r?r->value:0;}float GetSpellMaxRange(Range const* r){return r?r->value:0;}
struct ServerFacade {std::map<uint32,SpellEntry> spells={@SPELLS@};SpellEntry const* LookupSpellInfo(uint32 id){auto it=spells.find(id);return it==spells.end()?nullptr:&it->second;}}sServerFacade;
struct PlayerbotAI {std::map<std::string,uint32> learned;std::vector<std::string> attempted;std::map<std::string,bool> fail;};
struct BotMem {std::map<std::string,double> params;};struct Snapshot {Player* bot;healing::Strategy healing{};};
struct HealDuty {int role;};
HealDuty HealDutyFor(Player*,BotMem* m,healing::Strategy const&){auto it=m->params.find("heal_role");return {it==m->params.end()?0:int(it->second)};}
struct HealTgt {Unit* u;float hpPct;};struct HealCfg {char const* groupHeal2="circle of healing";char const* groupHeal="prayer of healing";};
enum class State{Raid};
uint32 SpellId(PlayerbotAI* ai,Player*,BotMem*,char const* name,bool){return ai->learned[name];}
double TP(BotMem* m,char const* key,double fallback){auto it=m->params.find(key);return it==m->params.end()?fallback:it->second;}
bool HealCastNamed(PlayerbotAI* ai,BotMem*,Snapshot&,char const* name,HealTgt const&,State){ai->attempted.push_back(name);return !ai->fail[name];}
namespace encountertactics {bool AllowsHealingTarget(Unit* unit){return unit->healable;}}
'''


TESTS = r'''
int checks=0;
void require(bool value,char const* label){++checks;if(!value){std::cerr<<"FAIL "<<label<<"\n";std::exit(1);}}
std::vector<HealTgt> patients(std::initializer_list<Unit*> units){std::vector<HealTgt> result;for(Unit* u:units)result.push_back({u,u?u->hp:0});return result;}
int main(){
    Player bot,a,b,c,d,e;Group group;Pet pet;pet.owner=&a;a.pet=&pet;
    group.add(&bot);group.add(&a);group.add(&b);group.add(&c);group.add(&d,1);group.add(&e,1);
    bot.hp=100;a.hp=b.hp=c.hp=70;d.hp=e.hp=100;pet.hp=100;
    a.x=1;b.x=2;c.x=3;d.x=20;e.x=21;pet.x=2;
    PlayerbotAI ai;ai.learned={{"prayer of healing",25316},{"circle of healing",34866}};
    BotMem mem;Snapshot snap{&bot};HealCfg cfg;
    auto target=[&](char const* name,std::vector<HealTgt> const& list)->Unit*{auto t=HealPriestGroupTarget(&ai,&mem,snap,name,list);return t?t->u:nullptr;};
    auto party=patients({&bot,&a,&b,&c,&d,&e,&pet});
    require(target("prayer of healing",party)==&bot,"full-health priest heals three injured allies");
    c.hp=100;require(!target("prayer of healing",party),"two injuries do not meet default threshold");
    bot.hp=70;require(target("prayer of healing",party)==&bot,"injured priest counts as recipient");bot.hp=100;
    d.hp=70;require(!target("prayer of healing",party),"other raid subgroup does not count for prayer");d.hp=100;
    pet.hp=70;require(target("prayer of healing",party)==&bot,"same-party injured pet counts");pet.hp=100;
    c.hp=70;c.x=30.1;require(!target("prayer of healing",party),"prayer rejects recipients beyond native thirty yards");
    c.x=29.9;require(target("prayer of healing",party)==&bot,"prayer includes recipients within native radius");
    bot.radiusMod=0.5;require(!target("prayer of healing",party),"radius spell modifier is used");bot.radiusMod=1;
    c.x=31;bot.moving=true;require(target("prayer of healing",party)==&bot,"moving radius includes native leeway");bot.walking=true;
    require(!target("prayer of healing",party),"walking does not gain leeway");bot.moving=bot.walking=false;c.x=3;
    for(int mode=0;mode<7;++mode){
        if(mode==0)c.alive=false;
        if(mode==1)c.world=false;
        if(mode==2)c.map=2;
        if(mode==3)c.los=false;
        if(mode==4)c.assist=false;
        if(mode==5)c.immune=true;
        if(mode==6)c.healable=false;
        require(!target("prayer of healing",party),"invalid or encounter-unhealable recipient does not count");
        c.alive=c.world=c.los=c.assist=c.healable=true;c.map=1;c.immune=false;
    }
    require(!target(nullptr,party),"null spell is absent");
    ai.learned["circle of healing"]=0;require(!target("circle of healing",party),"unlearned circle has no candidate");ai.learned["circle of healing"]=34866;
    a.hp=75;b.hp=70;c.hp=60;a.x=0;b.x=12;c.x=24;bot.x=50;
    party=patients({&bot,&a,&b,&c});
    require(target("circle of healing",party)==&b,"circle chooses anchor covering three rather than lowest hp");
    c.x=27.1;require(!target("circle of healing",party),"circle uses native fifteen-yard target radius");c.x=24;
    d.hp=e.hp=70;d.x=1;e.x=2;party=patients({&bot,&a,&d,&e});
    require(!target("circle of healing",party),"circle does not merge nearby raid subgroups");
    d.hp=e.hp=100;pet.hp=70;pet.x=10;party=patients({&bot,&a,&b,&c,&pet});
    require(target("circle of healing",party)==&b,"same-party pet uses party coverage");
    bot.x=0;a.x=1;b.x=2;c.x=3;pet.hp=100;party=patients({&bot,&a,&b,&c});
    ai.attempted.clear();require(HealPriestGroup(&ai,&mem,snap,&cfg,party),"group selector acts");
    require(ai.attempted==std::vector<std::string>{"circle of healing"},"circle is tried first");
    ai.fail["circle of healing"]=true;ai.attempted.clear();require(HealPriestGroup(&ai,&mem,snap,&cfg,party),"failed circle falls back to prayer");
    require(ai.attempted==std::vector<std::string>{"circle of healing","prayer of healing"},"fallback preserves spell order");
    ai.learned["circle of healing"]=0;ai.attempted.clear();require(HealPriestGroup(&ai,&mem,snap,&cfg,party),"unlearned circle falls back to prayer");
    require(ai.attempted==std::vector<std::string>{"prayer of healing"},"unlearned circle never attempts cast");
    ai.fail["prayer of healing"]=true;require(!HealPriestGroup(&ai,&mem,snap,&cfg,party),"both unavailable heals decline");
    bot.cls=7;ai.attempted.clear();require(!HealPriestGroup(&ai,&mem,snap,&cfg,party)&&ai.attempted.empty(),"other healer class declines");bot.cls=CLASS_PRIEST;
    ai.fail.clear();ai.learned["circle of healing"]=34866;
    for(int role:{1,3}){
        mem.params["heal_role"]=role;ai.attempted.clear();
        require(!HealPriestGroup(&ai,&mem,snap,&cfg,party)&&ai.attempted.empty(),"tank-only or dispel-only assignment never casts group heal");
    }
    for(int role:{0,2}){
        mem.params["heal_role"]=role;ai.attempted.clear();
        require(HealPriestGroup(&ai,&mem,snap,&cfg,party)&&!ai.attempted.empty(),"automatic or raid assignment may group heal");
    }
    mem.params["group_heal_count"]=4;require(!target("prayer of healing",party),"configured injury count is honored");
    std::cout<<"PASS "<<checks<<" executed priest group-heal boundary checks; static emergency/role/rank integration passed\n";
}
'''


if __name__ == "__main__":
    main()
