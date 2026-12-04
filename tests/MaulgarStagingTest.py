#!/usr/bin/env python3
"""Compile/run production staging geometry with explicit terrain/navmesh doubles.

This checks receiving-anchor feasibility, full route rejection and detours.
It does not run the server or establish that a real map path is executable.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


def block(source, marker):
    start = source.index(marker)
    opening = source.index('{', start)
    depth, end = 1, opening + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compile-only', action='store_true')
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='maulgar-staging-'))
    output.mkdir(parents=True, exist_ok=True)
    production = root / 'playerbot/MaulgarMovement.h'
    source = production.read_text(encoding='utf-8-sig')
    template = (root / 'tests/MaulgarStagingTest.in.cpp').read_text(encoding='utf-8')
    manifest = []
    # Hazard now comes from the shared HazardModel. The fixture keeps a minimal
    # circle stub and swaps the two shared entry points, so the production path
    # sampling / detour logic still runs verbatim.
    hazard_stub = '''struct Hazard
{
    float x=0,y=0,z=0,radius=0;
};
inline float TestReach(Hazard const& value){return value.radius;}
inline bool TestHazardBlocks(Player*,Hazard const& value,float x,float y,float)
{
    float const dx=x-value.x,dy=y-value.y;
    return dx*dx+dy*dy<=value.radius*value.radius;
}
'''
    for name, marker, suffix in [
            ('HAZARD', '    struct Hazard', ';'),
            ('SAFE', '    inline bool Safe(', ''),
            ('DETOUR', '    inline bool RouteAroundHazards(', ''),
            ('PREPARATION_ROUTE', '    inline bool PreparationRoute(', ''),
            ('RANGES', '    struct RangedStaging', ';'),
            ('STAGING', '    inline bool RangedStagingRoute(', '')]:
        if name == 'HAZARD':
            excerpt = hazard_stub
        else:
            excerpt = block(source, marker)
            if name in ('SAFE', 'DETOUR'):
                excerpt = excerpt.replace('hazard::HazardBlocks', 'TestHazardBlocks')
                excerpt = excerpt.replace('hazard::Reach', 'TestReach')
        manifest.append(dict(file=str(production), symbol=marker,
                             sha256=hashlib.sha256(excerpt.encode()).hexdigest()))
        token = '@' + name + '@'
        assert template.count(token) == 1, token
        template = template.replace(token, excerpt + suffix)
    # Both callers must use the tested planner, including the proposed receiver point.
    prepare = block(source, '    inline bool Prepare(')
    opening = (root / 'playerbot/MaulgarOpening.h').read_text(encoding='utf-8-sig')
    assert 'redirect.receiver,point,firingRoute' in prepare
    assert 'RangedStagingRoute(bot,target,ranges,receiver,tankPoint,step.path,stationary)' in opening
    (output / 'sources.json').write_text(json.dumps(manifest, indent=2))
    fixture = output / 'fixture.cpp'
    fixture.write_text(template)
    binary = output / 'maulgar-staging-test'
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                    '-O1', '-g', '-fsanitize=address,undefined', '-fno-pie', '-no-pie',
                    str(fixture), '-o', str(binary)], check=True)
    print('Compiled production staging fixture:', binary, flush=True)
    if not args.compile_only:
        subprocess.run([str(binary)], check=True)


if __name__ == '__main__':
    main()
