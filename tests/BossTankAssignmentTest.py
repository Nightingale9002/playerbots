#!/usr/bin/env python3
"""Exercise production boss seat allocation, tank transfers and Maiden trip ownership."""
from pathlib import Path
import argparse
import subprocess
import tempfile


def extract(source, marker):
    start = source.index(marker)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end] + (';' if marker.startswith('struct ') else '')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-root', type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    root = args.source_root.resolve()
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='boss-tank-assignment-'))
    out.mkdir(parents=True, exist_ok=True)
    spread = (root / 'playerbot/EncounterSpread.h').read_text(encoding='utf-8-sig')
    positioning = (root / 'playerbot/EncounterPositioning.h').read_text(encoding='utf-8-sig')
    initial = spread[spread.index('            Player* driver=nullptr;'):spread.index('            SeatAssignment const outer=')]
    mover = extract(positioning, 'inline bool ExecuteSeatMove(')
    drives = mover[mover.index('            bool const akilzon ='):mover.index('            if (PlayerbotAI::IsTank(bot)')]
    fixture = Path(__file__).with_name('BossTankAssignment.in.cpp').read_text(encoding='utf-8')
    generated = fixture.replace('// INSERT_INITIAL', initial)
    generated = generated.replace('// INSERT_REBIND', extract(spread, 'inline void UpdateSlotFirstTank('))
    generated = generated.replace('// INSERT_DRIVES', drives)
    generated = generated.replace('// INSERT_RETIRE', mover[mover.index('            if (PlayerbotAI::IsTank(bot)'):mover.index('            if (!assigned)')])
    generated = generated.replace('// INSERT_TRIP', extract(positioning, 'struct MaidenTrip') + '\n'
                                  + extract(positioning, 'inline bool OwnsMaidenTrip('))
    # Verify that the exercised production functions remain connected to their callers.
    slot = extract(spread, 'inline bool Slot(')
    assert slot.index('UpdateSlotFirstTank(plan,boss,movable);') < slot.index('auto found=plan.slots.find')
    assert slot.index('if(liveBoss)*liveBoss=boss;') < slot.index('auto found=plan.slots.find')
    assert mover.index('ai::tankcarry::Stop(bot, route.bossCarry, MovementOwner::Seat);') < mover.index('if (!assigned) return false;')
    assert 'if (!OwnsMaidenTrip(bot, maiden, trip)) return false;' in extract(positioning, 'inline bool TickMaidenWake(')
    cpp = out / 'generated.cpp'
    cpp.write_text(generated, encoding='utf-8')
    build = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-g', '-O1',
                            '-fsanitize=address,undefined', '-fno-pie', '-no-pie', '-I', str(root),
                            str(cpp), '-o', str(out / 'test')],
                           text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (out / 'compile.log').write_text(build.stdout, encoding='utf-8')
    if build.returncode:
        print(build.stdout)
        return build.returncode
    result = subprocess.run([str(out / 'test')], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (out / 'results.txt').write_text(result.stdout, encoding='utf-8')
    print(result.stdout, end='')
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
