#!/usr/bin/env python3
"""Execute production raid recruitment and async continuation with explicit doubles.

Run in local WSL. Candidate SQL results, specialization transactions, native sessions and
the game world are doubles; roster matching, commands, cancellation, completion,
and recruitment/login reservation identities execute production code.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import tempfile


def block(source, marker):
    start = source.index(marker)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-root', type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument('--source', type=Path, help='alternate recruitment source for negative controls')
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--compile-only', action='store_true', help='prepare the fixture without executing a test')
    args = parser.parse_args()
    root = args.source_root.resolve()
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='raid-recruitment-'))
    out.mkdir(parents=True, exist_ok=True)
    source_path = args.source or root / 'playerbot/BotRecruitment.cpp'
    source = source_path.read_text(encoding='utf-8-sig')
    profiles = (root / 'playerbot/BotSpecialization.cpp').read_text(encoding='utf-8-sig')
    profile_types = (root / 'playerbot/BotSpecialization.h').read_text(encoding='utf-8-sig')
    group = (root.parents[1] / 'game/Groups/Group.h').read_text(encoding='utf-8-sig')
    role_types = (root / 'playerbot/ChatHelper.h').read_text(encoding='utf-8-sig')
    random_manager = (root / 'playerbot/RandomPlayerbotMgr.cpp').read_text(encoding='utf-8-sig')
    manifest = []

    def take(text, marker, path=source_path):
        extracted = block(text, marker)
        manifest.append({'file': str(path), 'symbol': marker,
                         'sha256': hashlib.sha256(extracted.encode()).hexdigest()})
        return extracted

    replacements = {
        'CONSTANTS': '\n'.join(re.findall(r'^#define MAX_(?:GROUP_SIZE|RAID_SIZE|RAID_SUBGROUPS) .+$', group, re.M)),
        'ROTATION_REMOVAL': take(random_manager, 'void RandomPlayerbotMgr::RemoveFromRotation(',
                                 root / 'playerbot/RandomPlayerbotMgr.cpp').replace('RandomPlayerbotMgr::', 'RandomManager::'),
        'PROFILE_TYPES': take(profile_types, 'enum BotRole', root / 'playerbot/BotSpecialization.h') + ';\n'
                         + take(profile_types, 'struct BotSpecialization', root / 'playerbot/BotSpecialization.h') + ';',
        'ROLE_TYPES': take(role_types, 'enum BotRoles', root / 'playerbot/ChatHelper.h') + ';',
        'PROFILE_INFERENCE': take(profiles, 'BotSpecialization const* PlayerSpecialization(', root / 'playerbot/BotSpecialization.cpp'),
        'PROFILE_DATA': '\n'.join([
            take(profiles, 'BotSpecialization const specs[] =', root / 'playerbot/BotSpecialization.cpp') + ';',
            take(profiles, 'struct Alias', root / 'playerbot/BotSpecialization.cpp') + ';',
            take(profiles, 'Alias const aliases[] =', root / 'playerbot/BotSpecialization.cpp') + ';',
            take(profiles, 'std::string Trim(', root / 'playerbot/BotSpecialization.cpp'),
            take(profiles, 'BotSpecialization const* FindBotSpecialization(', root / 'playerbot/BotSpecialization.cpp'),
            take(profiles, 'std::string BotSpecializationHelp(', root / 'playerbot/BotSpecialization.cpp'),
        ]),
        'GLOBALS': source[source.index('using Clock ='):source.index('bool TemporaryRecruit(')],
        'HELPERS': '\n'.join(take(source, marker) for marker in [
            'bool TemporaryRecruit(', 'void TrackRecruitedBot(',
            'ObjectGuid Guid(', 'void Tell(', 'std::string Trim(', 'bool Ready(',
            'bool PartyReady(', 'Player* CurrentMaster(', 'void Drop(', 'bool RetryRecruitment(',
        ]),
        'START': take(source, 'std::string StartRecruitment('),
        'RAID': '\n'.join(take(source, marker) + (';' if marker == 'struct FillMember' else '') for marker in [
            'template<std::size_t N>', 'std::string ContinuePreset(',
            'struct FillMember', 'FillMember DescribeFillMember(', 'bool FixedFillSeat(', 'bool FitsFillSeat(',
            'template<std::size_t N>\nstd::vector<int> PlanFillSeats(',
            'void AnnounceFill(', 'template<std::size_t N>\nstd::string ContinueFillRaid(',
            'std::string ContinueFill(',
        ]),
        'PUBLIC': '\n'.join(take(source, marker) for marker in [
            'bool HandleRaidFillCommand(', 'std::string RecruitBot(', 'int FinishBotRecruitment(',
            'void RestoreBotRecruitment(', 'void UpdateBotRecruitment(',
            'void CancelBotRecruitmentForMaster(', 'bool IsBotRecruitmentReserved(',
        ]),
    }
    fixture = Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf-8')
    for key, value in replacements.items():
        fixture = fixture.replace('// INSERT_' + key, value)
    assert '// INSERT_' not in fixture
    (out / 'sources.json').write_text(json.dumps(manifest, ensure_ascii=False, indent=2), encoding='utf-8')
    cpp = out / 'generated.cpp'
    cpp.write_text(fixture, encoding='utf-8')
    binary = out / 'test'
    build = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-g', '-O1',
                            '-fsanitize=address,undefined', '-fno-pie', '-no-pie', '-I', str(root),
                            str(cpp), '-o', str(binary)],
                           text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=120)
    (out / 'compile.log').write_text(build.stdout, encoding='utf-8')
    if build.returncode:
        print(build.stdout)
        return build.returncode
    if args.compile_only:
        print('Compiled fixture: ' + str(binary))
        return 0
    result = subprocess.run([str(binary)], text=True, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, timeout=60)
    (out / 'results.txt').write_text(result.stdout, encoding='utf-8')
    print(result.stdout, end='')
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
