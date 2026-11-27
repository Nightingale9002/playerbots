#!/usr/bin/env python3
"""Check extracted Jan'alai receiving-area movement decisions with world fixtures.

Run in local WSL Ubuntu-20.04. This checks point selection and hazard admission,
not navmesh paths, movement ownership, native AI updates or a server encounter.
"""
import argparse
from pathlib import Path
import subprocess
import tempfile

from IllhoofAoeTest import extract


STUBS = r'''
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <vector>
enum { DIST_CALC_COMBAT_REACH };
struct Unit
{
    float x=0,y=0,z=19,reach=1.5f;
    Unit* victim=nullptr;
    float GetPositionX()const{return x;} float GetPositionY()const{return y;} float GetPositionZ()const{return z;}
    Unit* GetVictim()const{return victim;}
    float GetCombinedCombatReach(Unit const* other,bool)const{return reach+other->reach;}
    float GetDistance(Unit const* other,bool,int)const
    {return std::max(0.0f,std::hypot(x-other->x,y-other->y)-GetCombinedCombatReach(other,true));}
};
struct Player:Unit{};
struct Creature:Unit{};
namespace partypos
{
struct Slot{float x=0,y=0,z=0;};
struct Hazard{float x,y,radius;};
std::vector<Hazard> hazards;
bool rejectAll=false;
unsigned rejects=0;
bool SafeFromHazards(Player*,float x,float y)
{
    bool clear=!rejectAll;
    for(auto const& h:hazards)if(std::hypot(x-h.x,y-h.y)<h.radius)clear=false;
    if(!clear)++rejects;
    return clear;
}
}
namespace ai::janalai
{
struct Tanks{Player* main=nullptr;Player* adds=nullptr;} tanks;
std::vector<Creature*> hatchlings;
bool pickupAvailable=true;
std::vector<Creature*> Hatchlings(Player*){return hatchlings;}
Tanks AssignTanks(Player*){return tanks;}
bool PickupPoint(Player*,float& x,float& y,float& z){x=0;y=0;z=19;return pickupAvailable;}
}
namespace ai::encounterposition
{
bool groundAvailable=true;
bool ZulAmanGround(Player*,Creature*,float x,float y,float z,partypos::Slot& out)
{if(!groundAvailable)return false;out={x,y,z};return true;}
// PRODUCTION
}
'''


CASES = r'''
using namespace ai;
unsigned checks=0,failures=0;
void expect(bool value,char const* message)
{++checks;if(!value){++failures;std::cerr<<message<<"\n";}}
struct Fixture
{
    Player bot,tank,other;
    Creature boss,a,b,c;
    partypos::Slot out;
    Fixture()
    {
        janalai::tanks={&tank,&tank};janalai::hatchlings={&a};a.victim=&bot;
        partypos::hazards.clear();partypos::rejectAll=false;partypos::rejects=0;
        encounterposition::groundAvailable=true;janalai::pickupAvailable=true;
    }
    bool slot(){return encounterposition::JanalaiPickupSlot(&bot,&boss,out);}
    bool clear(Creature const& add)const
    {return std::hypot(out.x-add.x,out.y-add.y)+0.0001f>=add.GetCombinedCombatReach(&bot,true)+2.0f;}
};
int main()
{
    {Fixture f;f.a.x=10;
     expect(encounterposition::JanalaiPursued(&f.bot),"distant pursuer retained");
     expect(!encounterposition::JanalaiPursued(&f.bot,true),"distant pursuer is not melee pressure");
     f.a.x=4.5f;expect(encounterposition::JanalaiPursued(&f.bot,true),"actual combat reaches determine close pressure");
     f.a.victim=&f.tank;expect(!encounterposition::JanalaiPursued(&f.bot),"collector taunt releases pursued state");
     f.bot.x=8;expect(f.slot()&&f.out.x==8&&f.out.y==0,"safe current point is retained after pickup");}
    {Fixture f;f.bot.x=8;f.a.x=8.5f;
     expect(f.slot()&&f.clear(f.a),"step beyond pursuer combat reaches plus gap");
     expect(std::hypot(f.out.x,f.out.y)<=12.0001f,"sidestep stays in receiving area");}
    {Fixture f;f.bot.x=8;f.a.x=8.5f;f.b.x=4;f.b.y=2;f.b.victim=&f.bot;
     f.c.x=-3;f.c.y=-2;f.c.victim=&f.bot;janalai::hatchlings={&f.a,&f.b,&f.c};
     expect(f.slot()&&f.clear(f.a)&&f.clear(f.b)&&f.clear(f.c),"every simultaneous pursuer constrains destination");}
    {Fixture f;f.bot.x=7;
     bool bounded=true,clear=true;
     for(unsigned step=0;step<40;++step)
     {
         f.a.x=f.bot.x;f.a.y=f.bot.y;
         if(!f.slot()){bounded=false;break;}
         bounded&=std::hypot(f.out.x,f.out.y)<=12.0001f;
         clear&=f.clear(f.a);
         f.bot.x=f.out.x;f.bot.y=f.out.y;
     }
     expect(bounded,"repeated pursuit cannot push selected points outward without bound");
     expect(clear,"each repeated decision escapes its current pursuer reach");}
    {Fixture f;f.bot.x=20;f.a.victim=&f.tank;
     expect(f.slot()&&std::hypot(f.out.x,f.out.y)<=12.0001f,"remote seat returns to receiving area");}
    {Fixture f;f.bot.x=8;f.a.x=8.5f;
     partypos::hazards.push_back({0,0,3});
     expect(f.slot()&&partypos::rejects>0,"bomb hazard rejects a tempting candidate");
     expect(partypos::SafeFromHazards(&f.bot,f.out.x,f.out.y),"selected alternative passes production hazard gate");}
    {Fixture f;f.a.victim=&f.tank;partypos::rejectAll=true;
     expect(!f.slot(),"no safe hazard candidate returns false");}
    {Fixture f;f.a.victim=&f.tank;encounterposition::groundAvailable=false;
     expect(!f.slot(),"unavailable legal ground returns false");}
    {Fixture f;janalai::pickupAvailable=false;expect(!f.slot(),"missing native receiving point returns false");}
    {Fixture f;f.tank.x=7;f.bot.x=7;f.a.x=7.1f;
     expect(f.slot()&&std::hypot(f.out.x-f.tank.x,f.out.y-f.tank.y)<=12.0001f,"nearby collector anchors local receiving circle");
     f.tank.x=20;f.a.victim=&f.tank;f.bot.x=20;
     expect(f.slot()&&std::hypot(f.out.x,f.out.y)<=12.0001f,"collector outside pickup area cannot drag circle outward");}
    std::cout<<"{\"checks\":"<<checks<<",\"failed\":"<<failures
             <<",\"scope\":\"extracted production point selection, explicit reach and hazard fixtures\"}\n";
    return failures?1:0;
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path)
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    source = (args.source or module / 'playerbot/EncounterPositioning.h').read_text(encoding='utf-8-sig')
    generated = STUBS.replace('// PRODUCTION', '\n'.join(extract(source, name) for name in
        ('            inline bool JanalaiPursued(', '            inline bool JanalaiPickupSlot('))) + CASES
    with tempfile.TemporaryDirectory(prefix='janalai-position-') as temporary:
        output = args.output_dir or Path(temporary)
        output.mkdir(parents=True, exist_ok=True)
        cpp, binary = output / 'JanalaiPositionTest.cpp', output / 'JanalaiPositionTest'
        cpp.write_text(generated, encoding='utf-8')
        compile_result = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
            '-g', '-O1', '-fsanitize=address,undefined', '-fno-pie', '-no-pie', str(cpp), '-o', str(binary)],
            text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=60)
        if compile_result.returncode:
            print(compile_result.stdout, end='')
            return compile_result.returncode
        result = subprocess.run([str(binary)], text=True, stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT, timeout=20)
        print(result.stdout, end='')
        return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
