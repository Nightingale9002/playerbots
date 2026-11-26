#!/usr/bin/env python3
"""Run the production legacy health trigger with explicit value/role stubs."""
from pathlib import Path
import subprocess
import tempfile

module=Path(__file__).resolve().parents[1]
source=(module/'playerbot/strategy/triggers/HealthTriggers.cpp').read_text()
start=source.index('bool HealthInRangeTrigger::IsActive()')
end=source.index('\nbool PartyMemberDeadTrigger',start)
production=source[start:end]
party=(module/'playerbot/strategy/values/PartyMemberToHeal.cpp').read_text()
party=party[party.index('ObjectGuid PartyMemberToHeal::Calculate()'):party.index('bool PartyMemberToHeal::CanHealPet')]
assert 'getIncomingdamage(' not in party and 'HasStrategy("preheal"' not in party
fixture=r'''
#include <cstdint>
#include <iostream>
#include <string>
using uint32=uint32_t;
enum class BotState {BOT_STATE_COMBAT,BOT_STATE_NON_COMBAT};
struct Unit {bool heal=false,dead=false,tank=false;float hp=90;uint32 GetMaxHealth(){return 100;}bool IsPlayer(){return true;}};
using Player=Unit;
struct PlayerbotAI {
    bool preheal=true;bool HasStrategy(char const* name,BotState){return std::string(name)=="preheal"&&preheal;}
    static bool IsHeal(Player* p){return p->heal;}bool IsTank(Player* p,bool){return p->tank;}
    void TellPlayerNoFacing(Player*,std::string const&){}
};
uint32 incoming=40,queries=0;Unit* selected=nullptr;
template<class T> T Query(char const* key,std::string const&){
    if(std::string(key)=="dead")return selected->dead;
    ++queries;return T(incoming);
}
#define AI_VALUE2(type,key,name) Query<type>(key,name)
struct ValueInRangeTrigger {
    Unit* target=nullptr;float maxValue=85,minValue=0;
    bool IsActive(){return target&&target->hp<maxValue&&target->hp>=minValue;}
};
struct HealthInRangeTrigger:ValueInRangeTrigger {
    Player* bot;PlayerbotAI* ai;std::string name="party member to heal";bool isTankRequired=false;
    std::string GetTargetName(){return name;}Unit* GetTarget(){return target;}float GetValue(){return target->hp;}
    Player* GetMaster(){return bot;}bool IsActive();
};
'''+production+r'''
int main(){
    int checks=0,failed=0;
    auto check=[&](char const* name,bool ok){++checks;if(!ok){++failed;std::cout<<"FAIL "<<name<<'\n';}};
    Player bot,patient;PlayerbotAI ai;HealthInRangeTrigger t;t.bot=&bot;t.ai=&ai;t.target=&patient;selected=&patient;
    for(bool healer:{false,true}){
        bot.heal=healer;queries=0;patient.hp=90;
        check("party target ignores forecast even with preheal enabled",!t.IsActive()&&queries==0);
        patient.hp=60;incoming=1000;queries=0;
        check("actual wounded party target is admitted without incoming-damage query",t.IsActive()&&queries==0);
    }
    bot.heal=true;t.name="self target";patient.hp=90;queries=0;
    check("healer self-heal also uses current HP",!t.IsActive()&&queries==0);
    t.name="party member to heal";
    for(float hp:{84.99f,85.0f,85.01f}){patient.hp=hp;check("current-health threshold",t.IsActive()==(hp<85));}
    patient.hp=60;patient.dead=true;check("dead patient remains excluded",!t.IsActive());patient.dead=false;
    t.isTankRequired=true;check("tank requirement retained",!t.IsActive());patient.tank=true;
    check("actual wounded tank admitted",t.IsActive());t.isTankRequired=false;
    bot.heal=false;t.name="self target";patient.hp=90;incoming=40;queries=0;
    check("non-healing legacy self-defense retains its existing policy",t.IsActive()&&queries==1);
    std::cout<<"Legacy health trigger: checks="<<checks<<" failures="<<failed<<"; production trigger, explicit value stubs\n";
    return failed?1:0;
}
'''
with tempfile.TemporaryDirectory(prefix='legacy-heal-health-') as temporary:
    out=Path(temporary);cpp=out/'fixture.cpp';binary=out/'fixture';cpp.write_text(fixture)
    subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror',str(cpp),'-o',str(binary)],check=True,timeout=60)
    subprocess.run([str(binary)],check=True,timeout=20)
print('Legacy party target selection: no incoming-damage scoring or forecast subtraction')
