#!/usr/bin/env python3
"""Exercise production hazard storage/value dispatch and count payload copies.

Hazard payload identity and world/context lookup are explicit fixtures.
Native Hazard identity and lifecycle are covered by JanalaiBombHazardTest.py.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
from JanalaiBombHazardTest import block


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    root = Path(__file__).resolve().parents[1]
    parser.add_argument('--source-file', type=Path, default=root / 'playerbot/strategy/values/HazardsValue.cpp')
    parser.add_argument('--source-header', type=Path, default=root / 'playerbot/strategy/values/HazardsValue.h')
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='hazard-storage-'))
    output.mkdir(parents=True, exist_ok=True)
    source = args.source_file.read_text(encoding='utf-8-sig')
    header = args.source_header.read_text(encoding='utf-8-sig')
    values = (root / 'playerbot/strategy/Value.h').read_text(encoding='utf-8-sig')
    context = (root / 'playerbot/strategy/AiObjectContext.h').read_text(encoding='utf-8-sig')
    pieces = {
        'VALUE': 'template<class T>\n' + block(values, '    class Value\n') + ';',
        'MANUAL': 'template<class T>\n' + block(values, '    class ManualSetValue ') + ';',
        'STORED': block(header, '    class StoredHazardsValue ') + ';',
        'ADDER': block(header, '    class AddHazardValue ') + ';',
        'ADD': block(source, 'void StoredHazardsValue::Add(') if 'void StoredHazardsValue::Add(' in source else '',
        'SET': block(source, 'void AddHazardValue::Set('),
    }
    helpers = []
    for marker, templated in [
        ('inline ai::UntypedValue* AiAliveUntypedValue(', False),
        ('inline ai::Value<T>* AiAliveValue(', True),
        ('inline T& AiValueFallbackRef(', True),
        ('inline T& AiMissingValue(std::true_type)', True),
        ('inline T AiMissingValue(std::false_type)', True),
        ('inline T AiMissingValue()', True),
        ('inline decltype(auto) AiValueOr(', True),
        ('inline void AiSetValue(', True),
    ]:
        helpers.append(('template<class T>\n' if templated else '') + block(context, marker))
    pieces['HELPERS'] = '\n'.join(helpers)
    fixture = r'''
#include <algorithm>
#include <cstddef>
#include <iostream>
#include <list>
#include <string>
#include <type_traits>
#include <utility>
struct PlayerbotAI;
namespace ai {
struct Hazard {
    int id=0,payload=0;
    static std::size_t copies;
    Hazard(int key=0,int data=0):id(key),payload(data){}
    Hazard(Hazard const& other):id(other.id),payload(other.payload){++copies;}
    Hazard& operator=(Hazard const& other){id=other.id;payload=other.payload;++copies;return *this;}
    Hazard(Hazard&&)=default;Hazard& operator=(Hazard&&)=default;
    bool operator==(Hazard const& other)const{return id==other.id;}
};
std::size_t Hazard::copies=0;
class UntypedValue {
public:
    UntypedValue(PlayerbotAI* owner,std::string):ai(owner){}
    virtual ~UntypedValue()=default;
    virtual bool IsRegistered()const{return registered;}
    virtual void Register(){registered=true;}
    virtual void Unregister(){registered=false;}
protected:PlayerbotAI* ai;bool registered=false;
};
// INSERT_VALUE
// INSERT_MANUAL
// INSERT_STORED
// INSERT_ADDER
struct AiObjectContext {
    UntypedValue* stored=nullptr;
    UntypedValue* GetUntypedValue(std::string const& name){return name=="stored hazards"?stored:nullptr;}
};
}
struct PlayerbotAI {ai::AiObjectContext* context=nullptr;ai::AiObjectContext* GetAiObjectContext(){return context;}};
// INSERT_HELPERS
#define AI_VALUE(type,name) AiValueOr<type>(context,name)
#define SET_AI_VALUE(type,name,data) AiSetValue<type>(context,name,data)
namespace ai {
// INSERT_ADD
// INSERT_SET
}
int main(){
    unsigned checks=0,failures=0;
    auto check=[&](bool valid,char const* label){++checks;if(!valid){++failures;std::cerr<<"FAIL "<<label<<"\n";}};
    PlayerbotAI bot;ai::AiObjectContext context;bot.context=&context;
    ai::StoredHazardsValue stored(&bot);context.stored=&stored;stored.Register();
    ai::AddHazardValue adder(&bot);ai::Value<ai::Hazard>& input=adder;
    constexpr unsigned initial=64,updates=256;
    std::list<ai::Hazard> seed;
    for(unsigned n=0;n<initial;++n)seed.emplace_back(int(n),int(n));
    stored.Set(seed);
    auto original=stored.Get();
    ai::Hazard::copies=0;
    for(unsigned n=0;n<updates;++n)input.Set(ai::Hazard(int(n%initial),1000+int(n)));
    std::size_t const updateCopies=ai::Hazard::copies;
    auto current=stored.Get();
    check(current.size()==initial,"refresh does not duplicate existing sources");
    unsigned index=0;
    for(auto const& hazard:current){
        check(hazard.id==int(index),"refresh retains source ordering");
        check(hazard.payload==1000+int(updates-initial+index),"latest payload wins");
        ++index;
    }
    index=0;for(auto const& hazard:original)check(hazard.payload==int(index++),"earlier read remains an independent snapshot");
    check(updateCopies==0,"refresh avoids copying the stored hazard list");
    current.clear();check(stored.Get().size()==initial,"clearing a returned copy does not mutate storage");
    input.Set(ai::Hazard(100,7));
    current=stored.Get();check(current.size()==initial+1&&current.back().id==100&&current.back().payload==7,"new source appends once");
    input.Set(ai::Hazard(100,8));current=stored.Get();
    check(current.size()==initial+1&&current.back().payload==8,"newly appended source refreshes in place");
    stored.Unregister();input.Set(ai::Hazard(200,9));
    check(stored.Get().size()==initial+1,"unregistered storage rejects writes");
    stored.Register();context.stored=nullptr;input.Set(ai::Hazard(201,9));
    check(stored.Get().size()==initial+1,"missing storage rejects writes");
    bot.context=nullptr;input.Set(ai::Hazard(202,9));
    check(stored.Get().size()==initial+1,"missing context rejects writes");
    bot.context=&context;context.stored=&stored;stored.Reset();
    check(stored.Get().empty(),"reset restores the empty default");
    input.Set(ai::Hazard(300,11));current=stored.Get();
    check(current.size()==1&&current.front().id==300&&current.front().payload==11,"registration works after reset");
    std::cout<<"{\"checks\":"<<checks<<",\"failures\":"<<failures<<",\"stored_items\":"<<initial
             <<",\"refreshes\":"<<updates<<",\"hazard_payload_copies\":"<<updateCopies<<"}\n";
    return failures?1:0;
}
'''
    for name, value in pieces.items():
        fixture = fixture.replace('// INSERT_' + name, value)
    cpp = output / 'actual.cpp'
    cpp.write_text(fixture, encoding='utf-8')
    compiled = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1', '-g',
                               '-fsanitize=address,undefined', '-fno-pie', '-no-pie', str(cpp), '-o', str(output / 'test')],
                              text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (output / 'compile.log').write_text(compiled.stdout, encoding='utf-8')
    if compiled.returncode:
        print(compiled.stdout)
        return compiled.returncode
    result = subprocess.run([str(output / 'test')], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (output / 'results.txt').write_text(result.stdout, encoding='utf-8')
    (output / 'fragments.json').write_text(json.dumps({name: hashlib.sha256(value.encode()).hexdigest() for name, value in pieces.items()}, indent=2), encoding='utf-8')
    print(result.stdout, end='')
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
