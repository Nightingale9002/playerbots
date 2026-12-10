#!/usr/bin/env python3
"""Exercise the production view target through a typed polymorphic value registry."""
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


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--previous-type', action='store_true')
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='flee-view-'))
    out.mkdir(parents=True, exist_ok=True)
    source = (module / 'playerbot/FleeTargetPolicy.h').read_text()
    viewed = extract(source, '    inline Unit* ViewedTarget(')
    if args.previous_type:
        viewed = viewed.replace('Value<ObjectGuid>* value = ctx->GetValue<ObjectGuid>("party member to heal")',
                                'Value<Unit*>* value = ctx->GetValue<Unit*>("party member to heal")')
        viewed = viewed.replace('viewed = ai->GetUnit(value->Get());', 'viewed = value->Get();', 1)
    context = (module / 'playerbot/strategy/AiObjectContext.h').read_text()
    get_value = extract(context, '        Value<T>* GetValue(const std::string& name)')
    cpp = r'''
#include <cmath>
#include <iostream>
#include <map>
#include <string>
struct ObjectGuid {unsigned id=0;};
struct UntypedValue {virtual ~UntypedValue()=default;};
template<class T> struct Value {virtual ~Value()=default;virtual T Get()=0;};
template<class T> struct StoredValue:UntypedValue,Value<T> {T data;explicit StoredValue(T v):data(v){} T Get()override{return data;}};
struct Unit {unsigned map=1;bool alive=true,world=true;Unit* victim=nullptr;
 bool IsAlive(){return alive;}bool IsInWorld(){return world;}bool IsInMap(Unit* p){return map==p->map;}
 Unit* GetVictim(){return victim;}};
struct Player:Unit {bool heal=false;};
struct AiObjectContext {std::map<std::string,UntypedValue*> registry;
 UntypedValue* GetUntypedValue(std::string const& name){auto it=registry.find(name);return it==registry.end()?nullptr:it->second;}
 template<class T>
'''+get_value+r'''
};
struct PlayerbotAI {Player* bot;AiObjectContext* context;std::map<unsigned,Unit*> units;
 Player* GetBot(){return bot;}AiObjectContext* GetAiObjectContext(){return context;}
 Unit* GetUnit(ObjectGuid g){auto i=units.find(g.id);return i==units.end()?nullptr:i->second;}
 static bool IsHeal(Player* p){return p->heal;}};
namespace ai::fleerules {
'''+viewed+r'''
}
int checks=0,failed=0;
void check(bool condition,char const* label){++checks;if(!condition){++failed;std::cout<<"FAIL "<<label<<'\n';}}
int main(){
 Player bot;bot.heal=true;Unit patient,enemy;AiObjectContext context;
 StoredValue<ObjectGuid> heal({1}),current({2});
 context.registry={{"party member to heal",&heal},{"current target",&current}};
 PlayerbotAI ai{&bot,&context,{{1,&patient},{2,&enemy}}};bot.victim=&enemy;
 using ai::fleerules::ViewedTarget;
 check(ViewedTarget(&ai)==&patient,"healer resolves registered ObjectGuid target");
 check(context.GetValue<Unit*>("party member to heal")==nullptr,"registry rejects mismatched pointer request");
 bot.heal=false;check(ViewedTarget(&ai)==&enemy,"damage role views current target");bot.heal=true;
 context.registry.erase("party member to heal");check(ViewedTarget(&ai)==&enemy,"missing heal value uses current target");
 context.registry["party member to heal"]=&heal;heal.data={9};
 check(ViewedTarget(&ai)==&enemy,"unresolved GUID uses current target");heal.data={1};
 patient.map=2;check(ViewedTarget(&ai)==nullptr,"cross-map target is rejected");patient.map=1;
 patient.alive=false;check(ViewedTarget(&ai)==nullptr,"dead target is rejected");patient.alive=true;
 patient.world=false;check(ViewedTarget(&ai)==nullptr,"removed target is rejected");patient.world=true;
 context.registry.clear();check(ViewedTarget(&ai)==&enemy,"native victim survives empty registry");
 ai.context=nullptr;check(ViewedTarget(&ai)==nullptr,"missing context is harmless");
 ai.bot=nullptr;check(ViewedTarget(&ai)==nullptr,"missing bot is harmless");
 check(ViewedTarget(nullptr)==nullptr,"missing AI is harmless");
 std::cout<<checks<<" checks, "<<failed<<" failures\n";return failed?1:0;
}
'''
    (out / 'test.cpp').write_text(cpp)
    result = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-g',
                             '-fsanitize=address,undefined', '-no-pie', str(out / 'test.cpp'),
                             '-o', str(out / 'test')], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (out / 'compile.log').write_text(result.stdout)
    if result.returncode:
        print(result.stdout)
        return result.returncode
    result = subprocess.run([str(out / 'test')], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (out / 'results.txt').write_text(result.stdout)
    print(result.stdout, end='')
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
