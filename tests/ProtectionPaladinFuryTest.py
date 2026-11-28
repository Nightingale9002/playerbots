#!/usr/bin/env python3
"""Run production prep admission and the fury branch with explicit spell doubles.

This checks selection, not real casting, GCDs, mana or live aura application.
"""
import argparse
from pathlib import Path
import subprocess
import tempfile


def block(source, marker):
    start = source.index(marker)
    opening = source.index("{", start)
    end, depth = opening + 1, 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


PREAMBLE = r'''
#include <cassert>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
using uint32 = uint32_t;
using int32 = int32_t;
struct SpellEntry { int32 duration; uint32 procCharges; };
// Spell.dbc 25780: DurationIndex=30, procCharges=0;
// SpellDuration.dbc 30: 1800000 ms. Other records are explicit test doubles.
SpellEntry fury{1800000, 0}, longBuff{1800000, 0},
    shortBuff{120000, 0}, chargedBuff{600000, 3}, stance{-1, 0};
struct Facade {
    SpellEntry const* LookupSpellInfo(uint32 id) {
        switch (id) { case 1: return &fury; case 2: return &longBuff;
        case 3: return &shortBuff; case 4: return &chargedBuff;
        case 5: return &stance; default: return nullptr; }
    }
} sServerFacade;
int32 GetSpellDuration(SpellEntry const* info) { return info->duration; }
uint32 SpellId(void*, void*, void*, char const* name, bool) {
    if (!strcmp(name, "righteous fury")) return 1;
    if (!strcmp(name, "blessing of kings")) return 2;
    if (!strcmp(name, "holy shield")) return 3;
    if (!strcmp(name, "lightning shield")) return 4;
    if (!strcmp(name, "devotion aura")) return 5;
    return 0;
}
bool Admitted(char const* name, bool inCombat, bool combatWindow) {
    void *ai=nullptr, *bot=nullptr, *m=nullptr;
    @ADMITTED@;
    return admitted(name);
}
enum class Spec { Protection, Holy };
enum class TickResult { Decline, Acted };
struct Mem { Spec spec; };
bool hasFury=false;
bool PalBuffUp(void*, void*, Mem*, char const*) { return hasFury; }
TickResult Prep(bool inCombat, bool combatWindow, bool aura, bool known,
    Spec spec, int& attempts) {
    hasFury=aura;
    Mem memory{spec}; Mem* m=&memory;
    void *ai=nullptr, *bot=nullptr;
    auto learned = [&](char const*) { return known; };
    auto prepLog = [](char const*, char const*) {};
    auto prepBuff = [](char const*) { return false; };
    // The casting boundary is a double: count admitted requests only.
    auto prepSelf = [&](char const* item) {
        if (!Admitted(item, inCombat, combatWindow)) return false;
        ++attempts; return true;
    };
    @PROTECTION@
    return TickResult::Decline;
}
int main() {
    unsigned cases=0;
    for (bool combat : {false, true}) for (bool window : {false, true}) {
        assert(Admitted("righteous fury", combat, window)); ++cases;
        int attempts=0;
        assert(Prep(combat,window,false,true,Spec::Protection,attempts)==TickResult::Acted);
        assert(attempts==1); ++cases;
        attempts=0;
        assert(Prep(combat,window,true,true,Spec::Protection,attempts)==TickResult::Decline);
        assert(attempts==0); ++cases;
        assert(Prep(combat,window,false,false,Spec::Protection,attempts)==TickResult::Decline);
        assert(attempts==0); ++cases;
        assert(Prep(combat,window,false,true,Spec::Holy,attempts)==TickResult::Decline);
        assert(attempts==0); ++cases;
        assert(Admitted("blessing of kings",combat,window)==!combat); ++cases;
        assert(Admitted("holy shield",combat,window)==(combat||window)); ++cases;
        assert(Admitted("lightning shield",combat,window)); ++cases;
        assert(Admitted("devotion aura",combat,window)); ++cases;
        assert(Admitted("ice barrier",combat,window)); ++cases;
    }
    std::cout << "PASS " << cases << " production admission/selection cases\n";
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", default="g++-10")
    parser.add_argument("--source", type=Path,
                        default=Path(__file__).resolve().parents[1] / "playerbot/strategy/DpsFsm.cpp")
    args = parser.parse_args()
    source = args.source.read_text(encoding="utf-8-sig")
    marker = "ai::dpsfsm::TickResult TickPrepCore("
    core = block(source[source.rindex(marker):], marker)
    admitted = block(core, "auto admitted =")
    paladin = core[core.index('// [2026-11-02 站长口径·防护骑]'):]
    protection = block(paladin, "if (m->spec == Spec::Protection)")
    fixture = PREAMBLE.replace("@ADMITTED@", admitted).replace("@PROTECTION@", protection)
    with tempfile.TemporaryDirectory(prefix="paladin-fury-") as temp:
        cpp, binary = Path(temp) / "fixture.cpp", Path(temp) / "fixture"
        cpp.write_text(fixture, encoding="utf-8")
        subprocess.run([args.compiler, "-std=c++17", "-Wall", "-Wextra", "-Werror",
                        str(cpp), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    main()
