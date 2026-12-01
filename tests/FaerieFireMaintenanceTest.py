#!/usr/bin/env python3
"""Exercise the complete production Faerie Fire selector with native interface doubles."""
import argparse
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='faerie-fire-'))
    output.mkdir(parents=True, exist_ok=True)
    source = (Path(__file__).resolve().parents[1] / 'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8-sig')
    start = source.index('    static bool MaintainFaerieFire(')
    end = source.index('\n    // 自身增益', start)
    production = source[start:end]
    fixture = r'''
#include <iostream>
#include <map>
#include <string>
enum { SPELLFAMILY_DRUID=7, SPELL_ATTR_SS_PREVENT_INVIS=1 };
enum ShapeshiftForm { FORM_NONE, FORM_CAT, FORM_BEAR, FORM_DIREBEAR, FORM_MOONKIN };
struct SpellEntry {
    int SpellFamilyName=SPELLFAMILY_DRUID;
    bool faerie=true;
    bool HasAttribute(int) const {return faerie;}
};
struct SpellAuraHolder {
    SpellEntry info;
    int duration=40000;
    SpellEntry const* GetSpellProto() const {return &info;}
    int GetAuraDuration() const {return duration;}
};
struct Unit {
    bool alive=true, combat=true;
    std::map<int,SpellAuraHolder*> auras;
    bool IsAlive() const {return alive;}
    bool IsInCombat() const {return combat;}
    auto const& GetSpellAuraHolderMap() const {return auras;}
};
struct Player:Unit {
    ShapeshiftForm form=FORM_DIREBEAR;
    ShapeshiftForm GetShapeshiftForm() const {return form;}
};
struct PlayerbotAI {};
struct BotMem {};
struct Snapshot {Player* bot;};
int attempts=0;
bool admit=true;
std::string selected;
Unit* selectedTarget=nullptr;
bool TryCast(PlayerbotAI*,BotMem*,Snapshot&,char const* name,Unit* target) {
    ++attempts;selected=name;selectedTarget=target;return admit;
}
@PRODUCTION@
int main() {
    PlayerbotAI ai;BotMem mem;Player bot;Snapshot s{&bot};Unit target;
    int checks=0;
    auto check=[&](bool value,char const* name) {
        ++checks;if(!value){std::cerr<<"FAIL "<<name<<'\n';std::exit(1);}
    };
    check(MaintainFaerieFire(&ai,&mem,s,&target) && selected=="faerie fire (feral)" && selectedTarget==&target,"missing aura uses feral native cast");
    SpellAuraHolder ally;target.auras[1]=&ally;attempts=0;
    check(!MaintainFaerieFire(&ai,&mem,s,&target) && attempts==0,"ally normal or feral rank prevents redundant cast");
    ally.duration=3001;
    check(!MaintainFaerieFire(&ai,&mem,s,&target),"healthy remaining duration retained");
    ally.duration=3000;
    check(MaintainFaerieFire(&ai,&mem,s,&target),"refresh at three seconds");
    ally.duration=-1;
    check(!MaintainFaerieFire(&ai,&mem,s,&target),"permanent aura retained");
    ally.duration=1000;SpellAuraHolder other;target.auras[2]=&other;
    check(!MaintainFaerieFire(&ai,&mem,s,&target),"healthy ally aura wins over expiring rank");
    other.info.SpellFamilyName=0;
    check(MaintainFaerieFire(&ai,&mem,s,&target),"unrelated invisibility prevention is not faerie fire");
    other.info.SpellFamilyName=SPELLFAMILY_DRUID;other.info.faerie=false;
    check(MaintainFaerieFire(&ai,&mem,s,&target),"unrelated druid aura does not suppress maintenance");
    target.auras.clear();admit=false;
    check(!MaintainFaerieFire(&ai,&mem,s,&target),"native rejection never claims an action");
    admit=true;attempts=0;target.combat=false;
    check(!MaintainFaerieFire(&ai,&mem,s,&target) && !attempts,"idle enemy cannot be pulled");
    target.combat=true;target.alive=false;
    check(!MaintainFaerieFire(&ai,&mem,s,&target) && !attempts,"dead enemy skipped");
    check(!MaintainFaerieFire(&ai,&mem,s,nullptr) && !attempts,"null target skipped");
    target.alive=true;
    for(auto form:{FORM_BEAR,FORM_CAT,FORM_DIREBEAR,FORM_NONE,FORM_MOONKIN}) {
        bot.form=form;bool feral=form==FORM_BEAR || form==FORM_CAT || form==FORM_DIREBEAR;
        check(MaintainFaerieFire(&ai,&mem,s,&target) && selected==(feral?"faerie fire (feral)":"faerie fire"),"current form selects native variant");
    }
    std::cout<<"PASS "<<checks<<" Faerie Fire maintenance checks; admission/aura interfaces are doubles\n";
}
'''
    cpp = output / 'FaerieFireMaintenance.cpp'
    cpp.write_text(fixture.replace('@PRODUCTION@', production), encoding='utf-8')
    binary = output / 'FaerieFireMaintenance'
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O0', '-g',
                    '-no-pie', '-fsanitize=address,undefined', str(cpp), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)


if __name__ == '__main__':
    main()
