#!/usr/bin/env python3
"""Exercise production shadow DoT ownership, collision and multidot scheduling.

Run in WSL. World objects, learned spell IDs, native cast answers and clock
values are explicit fixture facts; the tested selectors are extracted verbatim
from DpsFsm.cpp. No server, database or game process is started.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import tempfile
import sys

sys.dont_write_bytecode = True


def block(source, marker):
    start = source.index(marker)
    pos = source.index('{', start) + 1
    depth, mode = 1, ''
    while depth:
        if pos >= len(source):
            raise ValueError('Unclosed production block: ' + marker)
        char, pair = source[pos], source[pos:pos + 2]
        if mode == '//':
            if char == '\n':
                mode = ''
        elif mode == '/*':
            if pair == '*/':
                mode = ''
                pos += 1
        elif mode in ('"', "'"):
            if char == '\\':
                pos += 1
            elif char == mode:
                mode = ''
        elif pair in ('//', '/*'):
            mode = pair
            pos += 1
        elif char in ('"', "'"):
            mode = char
        elif char == '{':
            depth += 1
        elif char == '}':
            depth -= 1
        pos += 1
    return source[start:pos]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--sanitizers', default='address,undefined')
    parser.add_argument('--negative-controls', action='store_true')
    parser.add_argument('--source', type=Path, help='DpsFsm.cpp snapshot for regression comparison')
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    source_file = args.source or module / 'playerbot/strategy/DpsFsm.cpp'
    source = source_file.read_text(encoding='utf-8-sig')
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='shadow-dot-timing-'))
    output.mkdir(parents=True, exist_ok=True)
    manifest = []

    def take(marker, suffix=''):
        value = block(source, marker) + suffix
        manifest.append({'symbol': marker, 'sha256': hashlib.sha256(value.encode()).hexdigest()})
        return value

    sections = {
        'AURA': take('    int TargetAuraRemain('),
        'WHEEL': take('    struct ShadowWheel', ';'),
        'CLOCK': take('    void ShadowAdvanceBeat('),
        'MB_CD': take('    int ShadowMindBlastCdMs('),
        'PLAN': take('    void ShadowPlanBeat('),
        'PROFILE': block((module / 'playerbot/strategy/DpsProfiles.h').read_text(encoding='utf-8-sig'),
                         '            inline DotProfile const* DotProfileOf('),
        'SPREAD': take('    static bool MultiDotSpread('),
        'MULTI': take('    bool ShadowMultiDot('),
        'BEAT': take('    ai::dpsfsm::TickResult TickShadowBeat('),
        'CHANNEL_DUE': take('    bool ShadowChannelDotDue('),
        'CHANNEL_REEVAL': take('    static bool TickChannelReeval('),
    }
    template = Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf-8')

    def generate(values):
        result = template
        for name, value in values.items():
            result = result.replace('@' + name + '@', value)
        return result

    command = ['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
               '-Wno-unused-parameter', '-O0', '-g', '-fno-omit-frame-pointer', '-no-pie']
    if args.sanitizers:
        command += ['-fsanitize=' + args.sanitizers]

    def run(name, values):
        cpp, binary = output / (name + '.generated.cpp'), output / name
        cpp.write_text(generate(values), encoding='utf-8')
        compile_result = subprocess.run(command + [str(cpp), '-o', str(binary)],
                                        text=True, capture_output=True, timeout=60)
        (output / (name + '.compile.log')).write_text(
            compile_result.stdout + compile_result.stderr, encoding='utf-8')
        if compile_result.returncode:
            print(compile_result.stdout + compile_result.stderr, end='')
            raise RuntimeError(name + ': compilation failed')
        result = subprocess.run([str(binary)], text=True, capture_output=True, timeout=30)
        (output / (name + '.result.log')).write_text(result.stdout + result.stderr, encoding='utf-8')
        return result

    scope = {
        'source': str(source_file),
        'source_sha256': hashlib.sha256(source.encode()).hexdigest(),
        'extracted': manifest,
        'doubles': ['learned spell IDs and rank chains', 'native cast acceptance',
                    'target aura map and clock', 'snapshot nearby facts', 'cast-time fixture',
                    'SWD safety admission returns false for channel lifecycle assertions'],
        'limits': ['No full server build or real spell/aura update loop',
                   'Native channel damage/aura tick updates and global GCD dispatch are fixture facts'],
        'compiler': command,
    }
    (output / 'scope.json').write_text(json.dumps(scope, indent=2) + '\n', encoding='utf-8')
    result = run('ShadowDotTimingTest', sections)
    print(result.stdout + result.stderr, end='')
    if result.returncode:
        return result.returncode
    if args.negative_controls:
        # Replace the real corrected function body with the old selector behavior.
        # Mutants must compile and fail behavior assertions, not just a text check.
        controls = []
        old_aura = sections['AURA']
        start = old_aura.index('{')
        old_aura = old_aura[:start] + '''{
            if (!u) return 0;
            uint32 id = SpellId(ai, bot, m, name, false);
            if (!id) return 0;
            int best = 0;
            uint32 first = sSpellMgr.GetFirstSpellInChain(id);
            for (uint32 cur = first ? first : id; cur; cur = sSpellMgr.GetNextSpellInChain(cur)) {
                SpellAuraHolder* holder = u->GetSpellAuraHolder(cur);
                if (!holder) continue;
                int const dur = holder->GetAuraDuration();
                best = std::max(best, dur < 0 ? 999999 : dur);
            }
            return best;
        }'''
        controls.append(('ownerless', {**sections, 'AURA': old_aura}))
        old_plan = sections['PLAN'].replace('if (vtId && swpId && sameBeat(vtBeat, swpBeat))',
                                            'if (sameBeat(vtBeat, swpBeat))')
        if old_plan == sections['PLAN']:
            raise RuntimeError('Cannot construct missing-VT collision negative control')
        controls.append(('unlearned_collision', {**sections, 'PLAN': old_plan}))
        multi = sections['MULTI']
        old_multi = multi.replace('        int multi = 1;', '''        ShadowWheel due;
        ShadowPlanBeat(ai, m, s, due);
        if (due.swpDue || due.vtDue) return false;
        int multi = 1;''')
        if old_multi == multi:
            raise RuntimeError('Cannot construct current-target deadline blocking negative control')
        controls.append(('focus_deadline_blocks_spread', {**sections, 'MULTI': old_multi}))
        controls.append(('no_channel_yield', {**sections, 'CHANNEL_DUE':
            sections['CHANNEL_DUE'][:sections['CHANNEL_DUE'].index('{')] + '{ return false; }'}))
        old_beat, replaced = re.subn(r'm->spFlayTicks\s*=\s*0\s*;', '', sections['BEAT'])
        if replaced != 1:
            raise RuntimeError('Cannot construct channel-lifecycle negative control')
        controls.append(('stale_channel_ticks', {**sections, 'BEAT': old_beat}))
        for name, values in controls:
            negative = run('negative_' + name, values)
            if negative.returncode == 0 or 'FAIL ' not in negative.stdout + negative.stderr:
                raise RuntimeError(name + ': negative control did not detect the regression')
            print('PASS negative control: ' + name + ' rejected by behavior assertions')
    print('artifacts=' + str(output))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
