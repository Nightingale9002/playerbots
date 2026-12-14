#!/usr/bin/env python3
"""Check RouteHazards never turns an in-combat front cone into a route block.

FrontCone is a facing/positioning constraint (MeleeFrontUnsafe), not a route
hazard. A path may cross or briefly enter it while moving; the positioning
layer decides whether the final stance is safe. This fixture compiles the
production RouteHazards filter with explicit stubs and verifies that both
dynamic and provider-supplied FrontCone hazards are removed from route output.
"""
from pathlib import Path
import argparse
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--out', type=Path)
parser.add_argument('--negative', action='store_true')
args = parser.parse_args()
root = Path(__file__).resolve().parents[1]
out = args.out or Path(tempfile.mkdtemp(prefix='frontcone-route-'))
out.mkdir(parents=True, exist_ok=True)


def extract(source, marker):
    start = source.index(marker)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


hazards = (root / 'playerbot/strategy/values/HazardsValue.cpp').read_text(encoding='utf8')
route_hazards = extract(hazards, 'std::vector<hazard::Hazard> RouteHazards(')

fixture = r'''
#include <algorithm>
#include <cstdint>
#include <iostream>
#include <list>
#include <vector>

using uint8 = uint8_t;
using uint32 = uint32_t;
struct Player {};

namespace hazard {
    enum class HazardKind { PlayerAura, GroundAoe, CastAoe, IdleMobCircle, FrontCone };
    struct Hazard { HazardKind kind = HazardKind::GroundAoe; unsigned spell = 0; };
    constexpr uint8 HAZARD_KIND_ALL = 0xff;
    uint8 KindBit(HazardKind kind) { return uint8(1u << unsigned(kind)); }
    std::list<Hazard> current;
    uint32 BuildHazards(Player*, std::list<Hazard>& out, uint8 kinds)
    {
        for (Hazard const& zone : current)
            if (kinds & KindBit(zone.kind)) out.push_back(zone);
        return uint32(out.size());
    }
}
namespace nightbane { bool SoaksCharredEarth(Player*) { return false; } }

std::vector<hazard::Hazard> extra;
std::vector<hazard::Hazard> ExtraProvider(Player*) { return extra; }

namespace ai { namespace botmove {
    using ExtraHazardsFn = std::vector<hazard::Hazard> (*)(Player*);
    ExtraHazardsFn& ExtraRouteHazards() { static ExtraHazardsFn fn = nullptr; return fn; }
    using RequiredHazardFn = bool (*)(Player*, hazard::Hazard const&);
    RequiredHazardFn& RequiredRouteHazard() { static RequiredHazardFn fn = nullptr; return fn; }
    @ROUTE_HAZARDS@
}}

using ai::botmove::RouteHazards;
unsigned total = 0, failed = 0;
void Check(bool ok, char const* what)
{
    ++total;
    if (!ok) { ++failed; std::cout << "FAIL " << what << '\n'; }
}

hazard::Hazard Make(hazard::HazardKind kind)
{
    hazard::Hazard zone;
    zone.kind = kind;
    return zone;
}

int main()
{
    Player bot;
    hazard::current = {
        Make(hazard::HazardKind::FrontCone),
        Make(hazard::HazardKind::GroundAoe),
        Make(hazard::HazardKind::PlayerAura),
        Make(hazard::HazardKind::CastAoe),
        Make(hazard::HazardKind::IdleMobCircle),
    };
    auto routes = RouteHazards(&bot);
    bool hasFront = false, hasGround = false, hasAura = false, hasCast = false, hasIdle = false;
    for (hazard::Hazard const& zone : routes)
    {
        hasFront |= zone.kind == hazard::HazardKind::FrontCone;
        hasGround |= zone.kind == hazard::HazardKind::GroundAoe;
        hasAura |= zone.kind == hazard::HazardKind::PlayerAura;
        hasCast |= zone.kind == hazard::HazardKind::CastAoe;
        hasIdle |= zone.kind == hazard::HazardKind::IdleMobCircle;
    }
    Check(routes.size() == 3, "only non-route hazards are dropped");
    Check(!hasFront, "dynamic FrontCone is removed from route hazards");
    Check(hasGround && hasAura && hasCast, "damaging and aura hazards remain");
    Check(!hasIdle, "IdleMobCircle remains outside the route mask");

    hazard::current.clear();
    extra = {Make(hazard::HazardKind::FrontCone), Make(hazard::HazardKind::GroundAoe)};
    ai::botmove::ExtraRouteHazards() = &ExtraProvider;
    routes = RouteHazards(&bot);
    Check(routes.size() == 1 && routes.front().kind == hazard::HazardKind::GroundAoe,
        "provider-supplied FrontCone is removed while other extras remain");

    std::cout << "RESULT total=" << total << " passed=" << (total - failed)
              << " failed=" << failed << '\n';
    return failed ? 1 : 0;
}
'''
fixture = fixture.replace('@ROUTE_HAZARDS@', route_hazards)
if args.negative:
    branch = (
        "        // A front cone is a facing/positioning constraint, not a route\n"
        "        // obstacle: crossing or briefly entering it while moving must not\n"
        "        // reject the whole route. Keep it in the live hazard snapshot for\n"
        "        // MeleeFrontUnsafe, but never let it constrain a route endpoint.\n"
        "        result.erase(std::remove_if(result.begin(),result.end(),[](hazard::Hazard const& zone)\n"
        "            {return zone.kind==hazard::HazardKind::FrontCone;}),result.end());\n")
    assert branch in fixture
    fixture = fixture.replace(branch, '')

cpp, binary = out / 'FrontConeRouteHazardTest.cpp', out / 'FrontConeRouteHazardTest'
cpp.write_text(fixture, encoding='utf8')
subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-Wno-misleading-indentation',
                str(cpp), '-o', str(binary)], check=True, timeout=60)
result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=15)
print(result.stdout.strip())
if result.stderr:
    print(result.stderr.strip())
if args.negative:
    if result.returncode == 0:
        raise SystemExit('negative control unexpectedly passed')
else:
    if result.returncode != 0:
        raise SystemExit('production check failed')
