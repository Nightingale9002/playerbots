#!/usr/bin/env python3
"""Execute production rogue debuff decisions; world/spell effects are explicit stubs."""
from pathlib import Path
import argparse
import subprocess

MODULE = Path(__file__).resolve().parents[1]


def function(text, signature):
    start = text.index(signature)
    opening = text.index("{", start)
    depth, end = 1, opening + 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--build-dir", type=Path, default=Path("/root/nb-build/tests/rogue-expose-armor"))
    parser.add_argument("--source", type=Path, default=MODULE / "playerbot/strategy/DpsFsm.cpp")
    args = parser.parse_args()
    source = args.source.read_text(encoding="utf-8-sig")
    selected = [function(source, signature) for signature in (
        "double TP(",
        "bool RaidDebuffTarget(Player* bot, Unit* target)\n",
        "int32 RogueFivePointExpose(", "int RogueExposeLeadMs(", "bool RogueExposeDue(", "bool RogueExposeDuty(",
        "ai::dpsfsm::TickResult TickRogueMaintain(")]
    args.build_dir.mkdir(parents=True, exist_ok=True)
    cpp = args.build_dir / "RogueExposeArmorTest.cpp"
    executable = args.build_dir / "RogueExposeArmorTest"
    cpp.write_text(PREFIX + "\n" + "\n".join(selected) + "\n" + TESTS, encoding="utf-8")
    subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-O1", "-g",
                    "-fsanitize=address,undefined", "-fno-pie", "-no-pie", str(cpp), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)


PREFIX = r'''
#include <algorithm>
#include <cstdint>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>
using uint32=uint32_t;
using int32=int32_t;
constexpr int CLASS_ROGUE=4,TYPEID_UNIT=1,EFFECT_INDEX_0=0,MAX_EFFECT_INDEX=3,SPELL_EFFECT_ADD_COMBO_POINTS=80,POWER_ENERGY=3;
using SpellEffectIndex=int;
enum class Spec { Assassination,Combat,Subtlety };
namespace ai::dpsfsm { enum class TickResult { Acted,Hold,Decline }; }
struct BotMem { Spec spec=Spec::Combat; std::string hold; uint64_t rogueExposeTarget=0; bool rogueExposeSaving=false; int rogueExposeRemain=0; };
struct Map { bool dungeon=false,raid=false; uint32 maxPlayers=25;
    bool IsDungeon() const{return dungeon;} bool IsRaid() const{return raid;}
    uint32 GetMaxPlayers() const{return maxPlayers;} };
struct SpellEntry {
    uint32 id=26866;
    float EffectPointsPerComboPoint[3]={-410,0,0};
    int Effect[3]={0,0,0}; int points=0;
    int32 CalculateSimpleValue(int) const{return points;}
};
struct Modifier { int32 m_amount=-3075; };
struct Aura { Modifier modifier; Modifier* GetModifier(){return &modifier;} };
struct SpellAuraHolder {
    uint32 id=26866; int duration=30000; Aura aura;
    uint32 GetId() const{return id;}
    int GetAuraDuration() const{return duration;}
    Aura* GetAuraByEffectIndex(int){return &aura;}
};
struct Unit {
    uint64_t guid=99; Map* map=nullptr; bool alive=true,inWorld=true; int type=TYPEID_UNIT,level=73;
    std::multimap<uint32,SpellAuraHolder*> auras;
    virtual ~Unit()=default;
    uint64_t GetObjectGuid() const{return guid;}
    Map* GetMap() const{return map;}
    bool IsInWorld() const{return inWorld;}
    bool IsAlive() const{return alive;}
    bool IsInMap(Unit const* other) const{return map==other->map;}
    int GetTypeId() const{return type;}
    int GetLevelForTarget(Unit const*) const{return level;}
    auto const& GetSpellAuraHolderMap() const{return auras;}
};
struct Creature:Unit { bool worldBoss=true; bool IsWorldBoss() const{return worldBoss;} };
struct PlayerbotAI;
struct Group;
struct Player:Unit {
    PlayerbotAI* ai=nullptr; Group* group=nullptr; Unit* victim=nullptr;
    uint64_t comboTarget=99; int combo=0,clz=CLASS_ROGUE; bool teleport=false,reachable=true;
    uint32 learned=26866; int energy=100; bool mutilate=false; float modifier=1.5f; int previews=0,consumed=0;
    uint64_t GetComboTargetGuid() const{return comboTarget;}
    int GetComboPoints() const{return combo;}
    int GetPower(int) const{return energy;}
    uint32 GetGUIDLow() const{return uint32(guid);}
    int getClass() const{return clz;}
    PlayerbotAI* GetPlayerbotAI(){return ai;}
    bool IsBeingTeleported() const{return teleport;}
    Unit* GetVictim() const{return victim;}
    bool CanReachWithMeleeAttack(Unit*) const{return reachable;}
    Group* GetGroup(){return group;}
    int32 CalculateSpellEffectValue(Unit* target,SpellEntry const* spell,int,int32 const* base,bool maximum,bool finalUse){
        if(!maximum) throw std::runtime_error("preview must request deterministic maximum");
        ++previews;if(finalUse)++consumed;
        return int32((*base+(comboTarget==target->guid ? spell->EffectPointsPerComboPoint[0]*combo : 0))*modifier);
    }
};
struct PlayerbotAI {Player* bot;Player* GetBot(){return bot;}};
struct GroupReference {
    Player* player=nullptr;GroupReference* following=nullptr;
    Player* getSource(){return player;}GroupReference* next(){return following;}
};
struct Group {GroupReference* first=nullptr;GroupReference* GetFirstMember(){return first;}};
std::map<uint32,BotMem> memories;
BotMem* Mem(uint32 id){return &memories[id];}
uint32 SpellId(PlayerbotAI*,Player* player,BotMem*,char const* name,bool){
    if(std::string(name)=="sinister strike")return 500;
    if(std::string(name)=="mutilate")return player->mutilate?501:0;
    return player->learned;
}
struct Facade {
    SpellEntry high,low{11198,{-340,0,0}},sinister{500,{0,0,0},{80,0,0},1},mutilate{501,{0,0,0},{80,0,0},2};
    SpellEntry const* LookupSpellInfo(uint32 id){return id==26866 ? &high : id==11198 ? &low : id==500 ? &sinister : id==501 ? &mutilate : nullptr;}
} sServerFacade;
struct SpellManager {
    uint32 GetFirstSpellInChain(uint32 id) const{return id==26866 || id==11198 || id==8647 ? 8647 : id;}
} sSpellMgr;
struct Snapshot {Player* bot;Unit* target;int combo=0,energy=100;float targetHp=100;};
struct Entry {char const* name;Unit* unit;char const* need;int refresh;char const* gone;int minCombo,extra;};
std::vector<std::string> casts;
bool spellWorks=true,builderWorks=true,wantSnd=true,simulateRotation=false;
int SpellCost(PlayerbotAI*,BotMem*,char const* name){return std::string(name)=="expose armor" ? 25 : 35;}
bool TryCast(PlayerbotAI*,BotMem*,Snapshot& snapshot,char const* name,Unit*){
    if(simulateRotation && snapshot.energy<25)return false;
    casts.emplace_back(name);return spellWorks;
}
bool CastFirst(PlayerbotAI*,BotMem*,Snapshot& snapshot,std::initializer_list<char const*> names){
    if(!builderWorks || (simulateRotation && snapshot.energy<35))return false;
    casts.emplace_back(*names.begin());return true;
}
bool TryTable(PlayerbotAI*,BotMem*,Snapshot& snapshot,std::initializer_list<Entry> table){
    for(auto const& entry:table)if(wantSnd && snapshot.combo>=entry.minCombo){casts.emplace_back(entry.name);return true;}
    return false;
}
ai::dpsfsm::TickResult HoldWait(BotMem* memory,char const* reason){memory->hold=reason;return ai::dpsfsm::TickResult::Hold;}
'''


TESTS = r'''
int checks=0;
void check(bool okay,char const* message){++checks;if(!okay)throw std::runtime_error(message);}
struct World {
    Map map;Creature boss;Player first,second;PlayerbotAI a{&first},b{&second};BotMem memory;
    GroupReference two{&second,nullptr},one{&first,&two};Group group{&one};
    Snapshot snapshot{&first,&boss};
    World(){
        first.guid=10;second.guid=20;first.map=second.map=boss.map=&map;
        first.victim=second.victim=&boss;first.ai=&a;second.ai=&b;
        casts.clear();spellWorks=builderWorks=wantSnd=true;simulateRotation=false;
    }
};
int main(){
    using ai::dpsfsm::TickResult;
    for(int combo=0;combo<=5;++combo)for(bool same:{false,true}){
        World w;w.first.combo=combo;w.first.comboTarget=same ? w.boss.guid : 987;
        check(RogueFivePointExpose(&w.first,&w.boss,&sServerFacade.high)==-3075,"preview must always calculate real five-point improved amount");
        check(w.first.combo==combo && w.first.comboTarget==(same ? w.boss.guid : 987) && w.first.consumed==0,"preview must preserve combo and modifier charges");
    }
    for(Spec spec:{Spec::Assassination,Spec::Combat,Spec::Subtlety})for(int combo=0;combo<=5;++combo)for(float hp:{100.0f,1.0f}){
        World w;w.memory.spec=spec;w.first.combo=w.snapshot.combo=combo;w.snapshot.targetHp=hp;
        check(TickRogueMaintain(&w.a,&w.memory,w.snapshot)==TickResult::Acted,"assigned rogue must build or expose");
        std::string const expected=combo==5 ? "expose armor" : spec==Spec::Assassination ? "mutilate" : "sinister strike";
        check(casts==std::vector<std::string>{expected},"all three specs must save points from slice/dump/finishers");
    }
    {
        World w;w.first.combo=w.snapshot.combo=5;w.snapshot.energy=24;
        check(TickRogueMaintain(&w.a,&w.memory,w.snapshot)==TickResult::Hold && casts.empty(),"insufficient energy must save all five points");
        w.snapshot.energy=25;spellWorks=false;
        check(TickRogueMaintain(&w.a,&w.memory,w.snapshot)==TickResult::Hold && casts==std::vector<std::string>{"expose armor"},"failed cast must not spend combo on another finisher");
    }
    {
        World w;w.first.combo=w.snapshot.combo=5;w.first.comboTarget=123;
        TickRogueMaintain(&w.a,&w.memory,w.snapshot);
        check(casts==std::vector<std::string>{"sinister strike"},"stale combo points from another target must not expose");
    }
    {
        World w;SpellAuraHolder holder;w.boss.auras.emplace(holder.id,&holder);
        for(int duration:{30000,-1}){holder.duration=duration;check(!RogueExposeDuty(&w.a,&w.memory,&w.boss),"healthy sufficient debuff from any caster must prevent a duplicate");}
        holder.duration=3001;check(!RogueExposeDue(&w.a,&w.memory,&w.boss),"full points must wait for the actual renewal window");
        check(RogueExposeDuty(&w.a,&w.memory,&w.boss),"advance reservation starts before three seconds");
        holder.duration=3000;check(RogueExposeDuty(&w.a,&w.memory,&w.boss),"expiring full debuff must renew");
        holder.duration=30000;holder.aura.modifier.m_amount=-2460;
        check(RogueExposeDuty(&w.a,&w.memory,&w.boss),"four-point improved debuff must be replaced with five points");
        holder.aura.modifier.m_amount=-4000;check(!RogueExposeDuty(&w.a,&w.memory,&w.boss),"stronger external debuff must stay");
        holder.id=11198;holder.aura.modifier.m_amount=-2550;check(RogueExposeDuty(&w.a,&w.memory,&w.boss),"weaker lower rank must not satisfy strongest known five-point debuff");
    }
    {
        World w;w.first.group=w.second.group=&w.group;
        check(RogueExposeDuty(&w.a,&w.memory,&w.boss) && !RogueExposeDuty(&w.b,Mem(w.second.guid),&w.boss),"equal rogues must elect exactly the lower guid");
        w.second.guid=1;check(!RogueExposeDuty(&w.a,&w.memory,&w.boss) && RogueExposeDuty(&w.b,Mem(w.second.guid),&w.boss),"group order must not change guid election");
        w.first.modifier=1.0;check(RogueExposeDuty(&w.b,Mem(w.second.guid),&w.boss),"stronger five-point talent must win");
        w.second.alive=false;check(RogueExposeDuty(&w.a,&w.memory,&w.boss),"dead assignee must hand duty to living rogue");
        w.second.alive=true;w.second.victim=nullptr;check(RogueExposeDuty(&w.a,&w.memory,&w.boss),"rogue attacking another target must not take duty");
        w.second.victim=&w.boss;w.second.reachable=false;check(RogueExposeDuty(&w.a,&w.memory,&w.boss),"out-of-range rogue must not block ready rogue");
    }
    for(int rejected=0;rejected<7;++rejected){
        World w;
        switch(rejected){
            case 0:w.map.dungeon=true;break;case 1:w.boss.worldBoss=false;break;
            case 2:w.boss.level=72;break;case 3:w.boss.alive=false;break;
            case 4:w.boss.inWorld=false;break;case 5:w.boss.map=nullptr;break;
            case 6:w.boss.type=2;break;
        }
        check(!RogueExposeDuty(&w.a,&w.memory,&w.boss),"five-player instances and non-boss/invalid targets must decline");
    }
    {
        World w;w.map.dungeon=w.map.raid=true;
        check(RogueExposeDuty(&w.a,&w.memory,&w.boss),"raid instance world boss must remain eligible");
        w.map.raid=false;w.boss.worldBoss=false;w.first.combo=w.snapshot.combo=5;w.snapshot.targetHp=1;
        wantSnd=false;
        TickRogueMaintain(&w.a,&w.memory,w.snapshot);
        check(casts==std::vector<std::string>{"eviscerate"},"five-player instance must retain ordinary finisher behavior");
    }
    {
        // [2026-12-10 站长口径] boss 打割裂、小怪打刺骨（5 人本没有强化破甲职责时同样成立）。
        World w;w.map.dungeon=true;w.map.raid=false;w.boss.worldBoss=true;wantSnd=false;
        w.first.combo=w.snapshot.combo=5;
        check(TickRogueMaintain(&w.a,&w.memory,w.snapshot)==TickResult::Acted,"boss five points must act");
        check(casts==std::vector<std::string>{"rupture"},"boss five points must use Rupture");
        casts.clear();w.boss.worldBoss=false;TickRogueMaintain(&w.a,&w.memory,w.snapshot);
        check(casts==std::vector<std::string>{"eviscerate"},"trash five points must use Eviscerate");
    }
    for(int combo=0;combo<=5;++combo)for(float hp:{100.0f,1.0f}){
        World w;w.boss.worldBoss=false;w.first.combo=w.snapshot.combo=combo;w.snapshot.targetHp=hp;
        check(TickRogueMaintain(&w.a,&w.memory,w.snapshot)==TickResult::Acted,"combat normal rotation must act");
        check(casts==std::vector<std::string>{combo>=3 ? "slice and dice" : "sinister strike"},"combat must use three points for Slice and Dice, never zero/one/two, including low target health");
    }
    for(int combo=0;combo<=5;++combo)for(float hp:{100.0f,1.0f}){
        World w;w.boss.worldBoss=false;w.first.combo=w.snapshot.combo=combo;w.snapshot.targetHp=hp;wantSnd=false;
        check(TickRogueMaintain(&w.a,&w.memory,w.snapshot)==TickResult::Acted,"combat normal builder/finisher must act");
        check(casts==std::vector<std::string>{combo==5 ? "eviscerate" : "sinister strike"},"combat damage finisher must require five points even on a dying target");
    }
    {
        World w;w.boss.worldBoss=false;w.first.combo=w.snapshot.combo=5;w.snapshot.energy=34;wantSnd=false;
        check(TickRogueMaintain(&w.a,&w.memory,w.snapshot)==TickResult::Hold && casts.empty(),"combat five points must wait for finisher energy without an extra builder");
    }
    for(Spec spec:{Spec::Assassination,Spec::Subtlety}){
        World w;w.memory.spec=spec;w.boss.worldBoss=false;w.first.combo=w.snapshot.combo=3;
        TickRogueMaintain(&w.a,&w.memory,w.snapshot);
        check(casts==std::vector<std::string>{spec==Spec::Assassination ? "mutilate" : "sinister strike"},"other specs retain their four-point Slice and Dice minimum");
        casts.clear();w.first.combo=w.snapshot.combo=4;TickRogueMaintain(&w.a,&w.memory,w.snapshot);
        check(casts==std::vector<std::string>{"slice and dice"},"other specs retain four-point Slice and Dice");
        casts.clear();w.first.combo=w.snapshot.combo=2;w.snapshot.targetHp=1;TickRogueMaintain(&w.a,&w.memory,w.snapshot);
        check(casts==std::vector<std::string>{spec==Spec::Assassination ? "envenom" : "eviscerate"},"other specs retain their existing low-health dump behavior");
    }
    {
        World w;SpellAuraHolder holder;holder.duration=60000;w.boss.auras.emplace(holder.id,&holder);
        w.first.combo=w.snapshot.combo=3;TickRogueMaintain(&w.a,&w.memory,w.snapshot);
        check(casts==std::vector<std::string>{"slice and dice"},"healthy existing Expose must allow normal three-point Slice and Dice");
        casts.clear();holder.duration=5000;TickRogueMaintain(&w.a,&w.memory,w.snapshot);
        check(w.memory.rogueExposeSaving && casts==std::vector<std::string>{"sinister strike"},"upcoming Expose renewal must reserve three points before Slice and Dice");
        casts.clear();w.first.combo=w.snapshot.combo=5;holder.duration=4000;
        check(TickRogueMaintain(&w.a,&w.memory,w.snapshot)==TickResult::Hold && casts.empty(),"reserved five points must wait for Expose renewal rather than use another finisher");
        holder.duration=3000;TickRogueMaintain(&w.a,&w.memory,w.snapshot);
        check(casts==std::vector<std::string>{"expose armor"},"due Expose must consume the reserved five points");
        casts.clear();holder.duration=30000;w.first.combo=w.snapshot.combo=3;TickRogueMaintain(&w.a,&w.memory,w.snapshot);
        check(casts==std::vector<std::string>{"slice and dice"},"after renewal normal three-point Slice and Dice must resume");
    }
    for(Spec spec:{Spec::Assassination,Spec::Combat,Spec::Subtlety}){
        World w;w.memory.spec=spec;w.first.energy=w.snapshot.energy=0;
        SpellAuraHolder holder;holder.duration=24000;w.boss.auras.emplace(holder.id,&holder);
        simulateRotation=true;bool renewed=false;int detonationAt=-1;
        for(int elapsed=0;elapsed<=30000;elapsed+=1000){
            if(elapsed && elapsed%2000==0)w.first.energy=std::min(100,w.first.energy+20);
            w.snapshot.energy=w.first.energy;w.snapshot.combo=w.first.combo;
            casts.clear();TickRogueMaintain(&w.a,&w.memory,w.snapshot);
            if(!casts.empty()){
                if(casts.front()=="expose armor"){
                    check(w.first.combo==5 && holder.duration>0 && holder.duration<=3000,"renewal must cast real five points before expiry and only in the final window");
                    renewed=true;detonationAt=elapsed;break;
                }
                check(casts.front()=="sinister strike" || casts.front()=="mutilate","saving rotation may not consume points on another finisher");
                w.first.energy-=35;w.first.combo=std::min(5,w.first.combo+1);
            }
            holder.duration-=1000;
            check(holder.duration>0,"low-energy zero-point renewal must never let the existing debuff expire");
        }
        check(renewed&&detonationAt>=21000&&detonationAt<24000,"all specs complete zero-point low-energy renewal inside the live window");
    }
    std::cout<<"PASS RogueExposeArmor: "<<checks<<" assertions; production target/amount/election/maintain functions; ASan/UBSan; explicit world/spell stubs\n";
}
'''


if __name__ == "__main__":
    main()
