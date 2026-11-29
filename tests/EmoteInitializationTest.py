#!/usr/bin/env python3
"""Run the production emote constructor with simultaneous first use.

Instrument only the initializer in this isolated fixture: count entries, widen
the initialization window, and serialize map writes so the old constructor
fails deterministically without corrupting the test's std::map.
"""
import argparse
from pathlib import Path
import re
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


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--baseline')
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    name = 'playerbot/strategy/actions/EmoteAction.cpp'
    if args.baseline:
        source = subprocess.check_output(['git', '-C', str(root), 'show',
                                          args.baseline + ':' + name], text=True)
    else:
        source = (root / name).read_text(encoding='utf-8-sig')
    constructor = extract(source, 'EmoteActionBase::EmoteActionBase(')
    initializer = extract(source, 'void EmoteActionBase::InitEmotes(')
    enum_names = sorted(set(re.findall(r'\b(?:EMOTE|TEXTEMOTE)_[A-Z0-9_]+\b', initializer)))
    values = {name: index + 1 for index, name in enumerate(enum_names)}
    expected = {}
    for table, key, value in re.findall(r'(emotes|textEmotes)\["([^"]+)"\]\s*=\s*(\w+);', initializer):
        expected[table, key] = int(value) if value.isdecimal() else values[value]
    initializer = initializer.replace('{', '''{
    ++initializerCalls;
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    std::lock_guard<std::mutex> writeLock(instrumentedWrites);
''', 1)
    fixture = r'''
#include <atomic>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
using uint32=std::uint32_t;
@ENUMS@
struct PlayerbotAI {};
struct Action { Action(PlayerbotAI*,std::string) {} };
struct EmoteActionBase : Action {
    EmoteActionBase(PlayerbotAI*,std::string);
    void InitEmotes();
    static std::map<std::string,uint32> emotes,textEmotes;
};
std::map<std::string,uint32> EmoteActionBase::emotes,EmoteActionBase::textEmotes;
std::atomic<unsigned> initializerCalls{0};
std::mutex instrumentedWrites;
@CONSTRUCTOR@
@INITIALIZER@
int main() {
    constexpr unsigned count=32;
    std::atomic<unsigned> ready{0};
    std::atomic<bool> go{false};
    std::vector<std::thread> workers;
    for(unsigned i=0;i<count;++i) workers.emplace_back([&] {
        ++ready;
        while(!go.load()) std::this_thread::yield();
        EmoteActionBase action(nullptr,"emote");
    });
    while(ready.load()!=count) std::this_thread::yield();
    go=true;
    for(auto& worker:workers) worker.join();
    bool complete=true;
@EXPECTED@
    for(unsigned i=0;i<count;++i) { EmoteActionBase action(nullptr,"talk"); }
    bool const pass=initializerCalls.load()==1&&complete;
    std::cout<<"threads="<<count<<" initializer_calls="<<initializerCalls.load()
             <<" tables_complete="<<complete<<" pass="<<pass<<"\n";
    return pass?0:1;
}
'''
    fixture = fixture.replace('@ENUMS@', '\n'.join('constexpr uint32 %s=%s;' % pair for pair in values.items()))
    fixture = fixture.replace('@CONSTRUCTOR@', constructor).replace('@INITIALIZER@', initializer)
    checks = ['complete=complete&&EmoteActionBase::%s.at("%s")==%s;' % (table, key, value)
              for (table, key), value in expected.items()]
    fixture = fixture.replace('@EXPECTED@', '\n'.join(checks))
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='emote-init-'))
    output.mkdir(parents=True, exist_ok=True)
    cpp = output / 'fixture.cpp'
    binary = output / 'fixture'
    cpp.write_text(fixture, encoding='utf-8')
    compile_run = subprocess.run(['g++-10', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                                  '-O0', '-pthread', str(cpp), '-o', str(binary)],
                                 capture_output=True, text=True)
    (output / 'compile.log').write_text(compile_run.stdout + compile_run.stderr)
    if compile_run.returncode:
        print(compile_run.stderr)
        return compile_run.returncode
    run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=10)
    (output / 'result.log').write_text(run.stdout + run.stderr)
    print(run.stdout + run.stderr, end='')
    return run.returncode


if __name__ == '__main__':
    raise SystemExit(main())
