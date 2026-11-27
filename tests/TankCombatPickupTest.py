#!/usr/bin/env python3
"""Extract current repository predicates; build temporary sanitizer harness only."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

SCRIPT_DIR = Path(__file__).resolve().parent
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--repo-root', type=Path, help='PlayerBots, core repo, or workspace root')
parser.add_argument('--out', type=Path, help='Temporary build/report directory; default: tempfile')
options = parser.parse_args()

def find_playerbots(root):
    anchors = [root.resolve()] if root else list(SCRIPT_DIR.parents)
    if not root:
        anchors.insert(0, SCRIPT_DIR)
    for anchor in anchors:
        for candidate in (anchor, anchor/'src/modules/PlayerBots',
                          anchor/'Nmangos-tbc/src/modules/PlayerBots'):
            if (candidate/'playerbot/strategy/generic/PullStrategy.h').is_file():
                return candidate
    raise RuntimeError('Cannot locate PlayerBots source; pass --repo-root')

PB = find_playerbots(options.repo_root)
OUT = options.out.resolve() if options.out else Path(tempfile.mkdtemp(prefix='playerbot-pickup-regression-'))
OUT.mkdir(parents=True, exist_ok=True)

def sha(text):
    return hashlib.sha256(text.encode()).hexdigest()

def extract(text, signature):
    start = text.index(signature)
    opening = text.index('{', start)
    depth = 0
    # These three functions contain no brace characters in string literals.
    # Count on comment-stripped input, retaining verbatim offsets and text.
    stripped = re.sub(r'//[^\n]*|/\*[\s\S]*?\*/',
                      lambda m: re.sub(r'[^\n]', ' ', m.group()), text)
    for pos in range(opening, len(text)):
        if stripped[pos] == '{':
            depth += 1
        elif stripped[pos] == '}':
            depth -= 1
            if depth == 0:
                return text[start:pos+1]
    raise RuntimeError('Unclosed function: ' + signature)

header_path = PB/'playerbot/strategy/generic/PullStrategy.h'
actions_path = PB/'playerbot/strategy/actions/PullActions.cpp'
source_bytes = {path.name:path.read_bytes() for path in (header_path, actions_path)}
header = header_path.read_text(encoding='utf-8-sig')
actions = actions_path.read_text(encoding='utf-8-sig')
helper = extract(header, 'inline bool HasCombatEnemy(Unit* unit)')
cleanup = extract(header, 'inline void ClearStalePartyCombat(Player* bot)')
pickup = extract(actions, 'bool ai::IsTankCombatPickup(PlayerbotAI* ai)')
guard = '!unit || !unit->IsInCombat()'
if guard not in helper:
    sys.exit('SOURCE_NOT_READY: current HasCombatEnemy lacks expected IsInCombat guard')
old_helper = helper.replace(guard, '!unit', 1)
template = (SCRIPT_DIR/'TankCombatPickup.in.cpp').read_text(encoding='utf-8')
task_env = os.environ.copy()
task_env['ASAN_OPTIONS'] = 'detect_leaks=1:abort_on_error=1'
task_env['UBSAN_OPTIONS'] = 'halt_on_error=1:print_stacktrace=1'
result = {
    'scope': 'Extracted predicates plus interface stubs; pending is only a dispatch model.',
    'source_paths': [str(header_path), str(actions_path)],
    'source_sha256': {name:hashlib.sha256(data).hexdigest() for name,data in source_bytes.items()},
    'extracted_sha256': {'HasCombatEnemy':sha(helper), 'IsTankCombatPickup':sha(pickup),
                         'ClearStalePartyCombat':sha(cleanup)},
    'compiler': subprocess.check_output(['g++','--version'],text=True).splitlines()[0],
    'runs': {},
}
for name, predicate in [('fixed', helper), ('before_guard_negative_control', old_helper)]:
    cpp = OUT/(name+'.cpp')
    executable = OUT/(name+'.bin')
    cpp.write_text(template.replace('@@HELPERS@@',predicate+'\n'+cleanup)
                   .replace('@@PICKUP@@',pickup), encoding='utf-8')
    command = ['g++','-std=c++17','-O1','-g','-Wall','-Wextra','-Werror',
               '-fsanitize=address,undefined','-fno-omit-frame-pointer',str(cpp),'-o',str(executable)]
    build = subprocess.run(command,capture_output=True,text=True,timeout=60)
    (OUT/(name+'.build.log')).write_text(build.stdout+build.stderr,encoding='utf-8')
    if build.returncode:
        raise RuntimeError('Temporary harness compilation failed: '+name)
    run = subprocess.run([str(executable)],capture_output=True,text=True,env=task_env,timeout=10)
    (OUT/(name+'.run.log')).write_text(run.stdout+run.stderr,encoding='utf-8')
    failed_checks = [line[5:] for line in run.stderr.splitlines() if line.startswith('FAIL ')]
    sanitizer_error = any(term in run.stderr for term in
                          ('AddressSanitizer','runtime error:','UndefinedBehaviorSanitizer'))
    result['runs'][name] = {'returncode':run.returncode,'summary':run.stdout.strip(),
                           'failed_checks':failed_checks,'sanitizer_error':sanitizer_error,
                           'compile_command':command}

result['sources_unchanged_during_test'] = (
    hashlib.sha256(header_path.read_bytes()).hexdigest() == result['source_sha256']['PullStrategy.h']
    and hashlib.sha256(actions_path.read_bytes()).hexdigest() == result['source_sha256']['PullActions.cpp'])
fixed = result['runs']['fixed']
negative = result['runs']['before_guard_negative_control']
expected_failures = {f'{owner}-{relation}-combat0:{suffix}'
                     for owner in ('own','party') for relation in ('victim','attacker')
                     for suffix in ('predicate','pending-dispatch-model')}
result['passed'] = (fixed['returncode'] == 0 and not fixed['sanitizer_error']
                    and negative['returncode'] == 1 and not negative['sanitizer_error']
                    and set(negative['failed_checks']) == expected_failures
                    and result['sources_unchanged_during_test'])
(OUT/'PICKUP_REGRESSION.json').write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
print(json.dumps({'passed':result['passed'],'runs':{
    key:{k:v for k,v in value.items() if k in ('returncode','summary','sanitizer_error')}
    for key,value in result['runs'].items()},
    'sources_unchanged_during_test':result['sources_unchanged_during_test'],
    'output_directory':str(OUT)},ensure_ascii=False))
sys.exit(0 if result['passed'] else 1)
