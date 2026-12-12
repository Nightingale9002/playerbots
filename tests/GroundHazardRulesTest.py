#!/usr/bin/env python3
"""Check real ground-hazard snapshots against explicit database failure/empty doubles."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile

p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--output-dir',type=Path)
a=p.parse_args()
root=Path(__file__).resolve().parents[1]
out=a.output_dir or Path(tempfile.mkdtemp(prefix='ground-hazard-rules-'))
out.mkdir(parents=True,exist_ok=True)
stubs=out/'stubs'
for name in ('playerbot/playerbot.h','Database/DatabaseEnv.h','Util/Timer.h'):
    f=stubs/name
    f.parent.mkdir(parents=True,exist_ok=True)
    f.write_text('// Explicit doubles declared in fixture.\n')
code=r'''
#include <array>
#include <cstdint>
#include <iostream>
#include <memory>
#include <string>
#include <vector>
using uint32=std::uint32_t;using uint8=std::uint8_t;
uint32 now=100;
struct WorldTimer {static uint32 getMSTime(){return now;}static uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}};
struct Field {double value=0;uint32 GetUInt32(){return uint32(value);}float GetFloat(){return value;}};
using Row=std::array<Field,11>;
struct Result {std::vector<Row> rows;size_t index=0;Field* Fetch(){return rows[index].data();}bool NextRow(){return ++index<rows.size();}};
struct Database {bool fail=false;int queries=0;std::vector<Row> rows;
    std::unique_ptr<Result> Query(char const* sql){++queries;if(fail)return {};
        auto r=std::make_unique<Result>();r->rows=rows;
        if(std::string(sql).find("UNION ALL SELECT")!=std::string::npos)r->rows.push_back({});
        if(r->rows.empty())return {};return r;}}CharacterDatabase;
#include "@HEADER@"
int main(){
    int checks=0;
    auto check=[&](bool ok){++checks;if(!ok){std::cerr<<"FAIL check "<<checks<<"\n";std::exit(1);}};
    Row rule{};rule[0].value=568;rule[1].value=23920;rule[3].value=5;rule[5].value=40;rule[7].value=1;rule[10].value=1;
    CharacterDatabase.rows={rule};std::vector<groundhazard::Rule> rules;groundhazard::Load(rules);
    check(rules.size()==1);check(rules[0].entry==23920);
    CharacterDatabase.fail=true;now+=5000;groundhazard::Load(rules);check(rules.size()==1);
    CharacterDatabase.fail=false;CharacterDatabase.rows.clear();now+=4999;groundhazard::Load(rules);check(rules.size()==1);
    ++now;groundhazard::Load(rules);check(rules.empty());check(CharacterDatabase.queries==3);
    CharacterDatabase.rows={rule};now+=5000;groundhazard::Load(rules);check(rules.size()==1);
    CharacterDatabase.rows[0][3].value=-1;now+=5000;groundhazard::Load(rules);check(rules.size()==1);check(rules[0].radius==5);
    CharacterDatabase.rows.clear();now+=5000;groundhazard::Load(rules);check(rules.empty());
    Row fire=rule;fire[0].value=543;fire[1].value=182533;fire[2].value=32492;fire[9].value=1;
    CharacterDatabase.rows={rule,fire};now+=5000;groundhazard::Load(rules);
    check(rules.size()==2);check(rules[0].sourceType==0);check(rules[1].sourceType==1);
    fire[7].value=0;CharacterDatabase.rows={fire};now+=5000;
    check(!groundhazard::Exempt(543,182533,32492)); // GO rule never exempts a same-entry creature.
    fire[9].value=0;CharacterDatabase.rows={fire};now+=5000;
    check(groundhazard::Exempt(543,182533,32492));
    fire[9].value=256;CharacterDatabase.rows={fire};now+=5000;groundhazard::Load(rules);
    check(rules.size()==1 && rules[0].sourceType==0); // Reject, do not truncate to creature.
    fire[9].value=1;fire[4].value=123;CharacterDatabase.rows={fire};now+=5000;groundhazard::Load(rules);
    check(rules.size()==1 && rules[0].sourceType==0); // GameObjects cannot satisfy an aura requirement.
    std::cout<<checks<<" ground hazard snapshot checks passed\n";
}
'''.replace('@HEADER@',(root/'playerbot/GroundHazardRules.h').as_posix())
cpp,binary=out/'fixture.cpp',out/'test'
cpp.write_text(code,encoding='utf8')
build=subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-pie','-no-pie','-I'+str(stubs),str(cpp),'-o',str(binary)],capture_output=True,text=True)
(out/'compile.log').write_text(build.stdout+build.stderr)
if build.returncode:raise RuntimeError(build.stderr)
run=subprocess.run([str(binary)],capture_output=True,text=True)
receipt=dict(passed=run.returncode==0,returncode=run.returncode,output=run.stdout+run.stderr,scope='Actual header, explicit DB doubles; no live database modification.')
(out/'REGRESSION.json').write_text(json.dumps(receipt,indent=2))
print(json.dumps(receipt))
raise SystemExit(run.returncode)
