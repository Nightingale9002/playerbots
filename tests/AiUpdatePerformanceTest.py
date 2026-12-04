#!/usr/bin/env python3
"""Check real slow-update scope, early returns and stage counters without a server."""
import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--output-dir', type=Path)
args = parser.parse_args()
module = Path(__file__).resolve().parents[1]
out = args.output_dir or Path(tempfile.mkdtemp(prefix='ai-update-perf-'))
out.mkdir(parents=True, exist_ok=True)
(out / 'Log').mkdir(exist_ok=True)
(out / 'Log/Log.h').write_text(r'''
#pragma once
#include <cstdarg>
#include <cstdio>
#include <string>
#include <vector>
struct Logger {
    std::vector<std::string> lines;
    void outError(char const* format, ...) {
        char line[2048]; va_list args; va_start(args,format);
        vsnprintf(line,sizeof(line),format,args); va_end(args); lines.emplace_back(line);
    }
};
inline Logger sLog;
''')
(out / 'fixture.cpp').write_text(r'''
#include "playerbot/AiUpdatePerformance.h"
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace ai::updateperf;
void early() {
    Scope update(888,565,8);
    Scope::Mark(Stage::Encounter);
    Scope::PositionRoute(); Scope::PositionRoute();
    std::this_thread::sleep_for(std::chrono::milliseconds(210));
    return;
}
unsigned long long field(std::string const& line,char const* key) {
    auto const at=line.find(key); if(at==std::string::npos) std::exit(2);
    return std::strtoull(line.c_str()+at+std::string(key).size(),nullptr,10);
}
int main() {
    {Scope fast(41,565,8); Scope::Mark(Stage::Fsm);}
    if(!sLog.lines.empty()) return 1;
    early();
    if(sLog.lines.size()!=1) return 1;
    auto const& line=sLog.lines.front();
    if(field(line,"total_us=")<200000 || field(line,"encounter_us=")<200000
        || field(line,"position_route_attempts=")!=2 || field(line,"guid=")!=888) return 1;
    auto const total=field(line,"total_us="); unsigned long long sum=0;
    for(char const* key:{"prefix_us=","encounter_us=","mechanics_us=","survival_us=","decision_us=","fsm_us=","tail_us="})
        sum+=field(line,key);
    if(sum>total || total-sum>10) return 1;
    {Scope fast(41,565,8); Scope::PositionRoute();}
    if(sLog.lines.size()!=1) return 1;
    std::cout<<"PASS fast updates stay silent; early return emits one complete stage record; route attempts and stage sum preserved\n";
}
''')
command = ['g++', '-std=c++17', '-O1', '-Wall', '-Wextra', '-Werror',
           '-fsanitize=address,undefined', '-fno-pie', '-no-pie', '-pthread',
           '-I'+str(out), '-I'+str(module), str(out / 'fixture.cpp'), '-o', str(out / 'fixture')]
build = subprocess.run(command, capture_output=True, text=True)
(out / 'compile.log').write_text(build.stdout + build.stderr)
if build.returncode:
    print(build.stdout + build.stderr)
    raise SystemExit(build.returncode)
result = subprocess.run([str(out / 'fixture')], capture_output=True, text=True, timeout=10)
(out / 'result.log').write_text(result.stdout + result.stderr)
print(result.stdout + result.stderr, end='')
raise SystemExit(result.returncode)
