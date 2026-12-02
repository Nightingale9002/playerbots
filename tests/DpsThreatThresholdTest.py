#!/usr/bin/env python3
"""Exercise production DPS threshold selection and continuous hold/release boundaries."""
import argparse
from pathlib import Path
import re
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-root', type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    root = args.source_root.resolve()
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='dps-threat-'))
    output.mkdir(parents=True, exist_ok=True)
    attack = (root / 'playerbot/strategy/actions/AttackAction.cpp').read_text(encoding='utf-8-sig')
    config = (root / 'playerbot/PlayerbotAIConfig.cpp').read_text(encoding='utf-8-sig')
    begin = attack.index('        uint32 absLead =', attack.index('bool AttackAction::WaitingForTankThreat('))
    end = attack.index('        // Ranged:', begin)
    selection = attack[begin:end]
    defaults = '\n'.join(re.findall(r'    waitForAttackThreatLead\w* = [^\n]+', config))
    assert defaults.count('GetIntDefault(') == 3
    trigger = (root / 'playerbot/strategy/triggers/DungeonRouteTriggers.cpp').read_text(encoding='utf-8-sig')
    assert 'return AttackAction::WaitingForTankThreat(ai, bot, tgt);' in trigger
    assert 'TankThreatHolds(true, tankThreat, selfThreat, pct, float(absLead))' in attack
    fixture = r'''
#include <algorithm>
#include <cstdint>
#include <iostream>
#include "playerbot/strategy/DpsFsmPolicy.h"
using uint32=std::uint32_t;
constexpr uint32 TYPEID_UNIT=1;
struct Config { uint32 GetIntDefault(char const*,uint32 value){return value;} }config;
struct BotConfig {
    uint32 waitForAttackThreatLead=0,waitForAttackThreatLeadBoss=0,waitForAttackThreatLeadImmune=0;
    void Initialize(){
// INSERT_DEFAULTS
    }
}sPlayerbotAIConfig;
struct Unit {
    bool elite=false,boss=false,immune=false,worldBoss=false;
    uint32 GetTypeId()const{return TYPEID_UNIT;}
    uint32 GetMapId()const{return 1;}
    uint32 GetGUIDLow()const{return boss?2:1;}
    bool IsElite()const{return elite;}
    bool IsWorldBoss()const{return worldBoss;}
};
using Creature=Unit;
namespace dungeonroute {
    bool IsRouteBoss(uint32,uint32 guid){return guid==2;}
    bool IsImmuneToTaunt(Creature* unit){return unit->immune;}
}
uint32 lead(Unit* target,bool hasThreatRule=false){
// INSERT_SELECTION
    return absLead;
}
int main(){
    using ai::dpsfsm::policy::TankThreatHolds;
    int checks=0,failures=0;
    auto check=[&](bool valid,char const* label){++checks;if(!valid){++failures;std::cout<<"FAIL "<<label<<"\n";}};
    sPlayerbotAIConfig.Initialize();
    check(sPlayerbotAIConfig.waitForAttackThreatLead==1500,"global config default");
    check(sPlayerbotAIConfig.waitForAttackThreatLeadBoss==1500,"boss config default");
    check(sPlayerbotAIConfig.waitForAttackThreatLeadImmune==3000,"taunt-immune config default");
    Unit normal,elite,boss,immune,unlistedBoss;
    elite.elite=true;boss.elite=true;boss.boss=true;immune=boss;immune.immune=true;
    unlistedBoss.elite=true;unlistedBoss.worldBoss=true;
    check(lead(&normal)==200,"normal mob uses 200 cap");
    check(lead(&elite)==500,"elite trash uses 500 cap");
    check(lead(&boss)==1500,"regular boss uses 1500");
    check(lead(&immune)==3000,"taunt-immune boss uses 3000");
    check(lead(&unlistedBoss)==1500,"world boss outside route retains 1500");
    check(lead(&normal,true)==1500,"explicit creature rule retains uncapped lead selection");
    check(lead(&elite,true)==1500,"explicit elite rule retains uncapped lead selection");
    sPlayerbotAIConfig.waitForAttackThreatLead=100;
    check(lead(&normal)==100&&lead(&elite)==100,"trash caps preserve smaller configured lead");
    check(lead(&boss)==1500&&lead(&immune)==3000,"trash tuning preserves separate boss and immune config");
    sPlayerbotAIConfig.Initialize();
    for(Unit* target:{&normal,&elite,&boss,&immune,&unlistedBoss})for(float pct:{100.0f,120.0f}){
        float const required=lead(target);
        check(TankThreatHolds(true,required-1,0,pct,required),"below opening boundary holds");
        check(TankThreatHolds(true,required,0,pct,required),"equal opening boundary holds");
        check(!TankThreatHolds(true,required+1,0,pct,required),"above opening boundary releases");
        check(TankThreatHolds(true,1000+required,1000,pct,required),"continuous output maintains absolute lead");
        check(!TankThreatHolds(true,1001+required,1000,pct,required),"continuous output resumes above required lead");
    }
    check(!TankThreatHolds(true,1000,0,100,lead(&elite)),"tank carry lead 1000 now releases elite DPS");
    check(TankThreatHolds(true,20000,17000,120,lead(&elite)),"ranged percent ceiling remains stricter when applicable");
    check(!TankThreatHolds(true,20000,17000,100,lead(&elite)),"melee percent remains unchanged");
    std::cout<<"checks="<<checks<<" failures="<<failures<<"\n";return failures?1:0;
}
'''
    generated = fixture.replace('// INSERT_SELECTION', selection).replace('// INSERT_DEFAULTS', defaults)
    cpp = output / 'generated.cpp'
    cpp.write_text(generated, encoding='utf-8')
    compiled = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O0', '-I', str(root), str(cpp), '-o', str(output / 'test')], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (output / 'compile.log').write_text(compiled.stdout, encoding='utf-8')
    if compiled.returncode:
        print(compiled.stdout)
        return compiled.returncode
    result = subprocess.run([str(output / 'test')], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (output / 'results.txt').write_text(result.stdout, encoding='utf-8')
    print(result.stdout, end='')
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
