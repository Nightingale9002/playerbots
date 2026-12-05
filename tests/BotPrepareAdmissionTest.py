#!/usr/bin/env python3
"""Compile the production prepare handler and verify missing targets never construct a factory."""
import argparse
from pathlib import Path
import subprocess


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--out',required=True,type=Path)
    args=parser.parse_args()
    root=Path(__file__).resolve().parents[1]
    source=(root/'playerbot/PlayerbotMgr.cpp').read_text(encoding='utf-8-sig')
    start=source.index('std::string PlayerbotHolder::HandleBotPrepare(')
    end=source.index('\n}',start)+2
    handler=source[start:end]
    args.out.mkdir(parents=True,exist_ok=True)
    fixture=r'''
#include <string>
#include <stdexcept>
#include <iostream>
using uint32=unsigned;
struct Player {unsigned level;unsigned GetLevel(){return level;}};
unsigned constructed=0,refreshed=0,selectedLevel=0;
Player* selectedBot=nullptr;
constexpr unsigned ITEM_QUALITY_NORMAL=1;
struct PlayerbotFactory {
    PlayerbotFactory(Player* p,unsigned level,unsigned){
        if(!p)throw std::runtime_error("null bot reached factory");
        ++constructed;selectedBot=p;selectedLevel=level;
    }
    void Refresh(){++refreshed;}
};
struct PlayerbotHolder {std::string HandleBotPrepare(Player*,Player*,std::string);};
// HANDLER
int main(){
    PlayerbotHolder holder;Player bot{60},master{70};
    auto check=[](bool condition){if(!condition)throw std::runtime_error("prepare admission failed");};
    check(holder.HandleBotPrepare(nullptr,&master,"")=="prepare requires an online bot");
    check(holder.HandleBotPrepare(nullptr,nullptr,"")=="prepare requires an online bot");
    check(constructed==0&&refreshed==0);
    check(holder.HandleBotPrepare(&bot,&master,"")=="consumes/regs added");
    check(constructed==1&&refreshed==1&&selectedLevel==70&&selectedBot==&bot);
    check(holder.HandleBotPrepare(&bot,nullptr,"")=="consumes/regs added");
    check(constructed==2&&refreshed==2&&selectedLevel==60);
    std::cout<<"7 checks passed\n";
}
'''
    results={}
    for name,body in [('production',handler),('negative_null_factory',handler.replace(
            '    if (!bot)\n        return "prepare requires an online bot";\n',''))]:
        cpp=args.out/(name+'.cpp');binary=args.out/name
        cpp.write_text(fixture.replace('// HANDLER',body))
        command=['g++','-std=c++17','-Wall','-Wextra','-Werror','-Wno-unused-parameter',
                 '-O1','-g','-fsanitize=address,undefined','-fno-pie','-no-pie',str(cpp),'-o',str(binary)]
        build=subprocess.run(command,capture_output=True,text=True)
        (args.out/(name+'.compile.log')).write_text(build.stdout+build.stderr)
        if build.returncode:raise RuntimeError(build.stderr)
        run=subprocess.run([str(binary)],capture_output=True,text=True)
        (args.out/(name+'.run.log')).write_text(run.stdout+run.stderr)
        expected=(run.returncode==0) if name=='production' else (run.returncode!=0 and 'null bot reached factory' in run.stderr)
        if not expected:raise RuntimeError(name+': '+run.stdout+run.stderr)
        results[name]=dict(returncode=run.returncode,passed=expected)
    print(results)


if __name__=='__main__':main()
