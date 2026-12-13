#!/usr/bin/env python3
"""Run production hatcher selection/control/early-update bodies with explicit
world, spell-readiness and movement seams. No native effects or encounter run.
"""
import argparse, hashlib, json, subprocess, sys
from pathlib import Path
sys.dont_write_bytecode = True
from IllhoofAoeTest import extract

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--output-dir',type=Path,required=True)
    p.add_argument('--negative',choices=['skip-los-rescore'])
    a=p.parse_args();a.output_dir.mkdir(parents=True,exist_ok=True)
    module=Path(__file__).resolve().parents[1]
    path=module/'playerbot/strategy/DpsFsm.cpp';source=path.read_text()
    markers=['    static bool TryEncounterAddFocus(', '    static bool JanalaiHatcherDuty(',
             '    static bool TryJanalaiHatcherControl(', '    bool TickEncounterAddPriority(']
    code='\n\n'.join(extract(source,m) for m in ['    static void InterruptForRetarget(', *markers])
    if a.negative=='skip-los-rescore':
        old='if (rescoreAdds || dragonhawks || !oldReachable)'
        assert code.count(old)==1, 'expected exactly one Janalai rescore gate'
        code=code.replace(old,'if (rescoreAdds || !oldReachable)')
    tactics=(module/'playerbot/encounters/janalai/janalai.cpp').read_text()
    shared='\n'.join(extract(tactics,m) for m in ['bool IsHatcher(Unit const* unit)', 'bool IsPackCaster(Player const* bot)'])
    generated=Path(__file__).with_suffix('.in.cpp').read_text().replace('// @SHARED@',shared).replace('// @PRODUCTION@',code)
    cpp=a.output_dir/'actual.cpp';cpp.write_text(generated)
    binary=a.output_dir/'JanalaiHatcherPriorityTest'
    cmd=['g++','-std=c++17','-Wall','-Wextra','-Werror','-O0','-g1','-fsanitize=address,undefined','-fno-pie','-no-pie',str(cpp),'-o',str(binary)]
    build=subprocess.run(cmd,capture_output=True,text=True,timeout=120)
    (a.output_dir/'compile.log').write_text(build.stdout+build.stderr)
    if build.returncode:print(build.stderr);return build.returncode
    run=subprocess.run([str(binary)],capture_output=True,text=True,timeout=20)
    (a.output_dir/'results.txt').write_text(run.stdout+run.stderr)
    update=(module/'playerbot/PlayerbotAI.cpp').read_text()
    jan=update.index('if (zulaman.boss && zulaman.boss->GetEntry() == NPC_JANALAI)')
    early=update.index('dpsfsm::TickEncounterAddPriority(ai)',jan)
    checks={
        'survival_before_early_focus': update.index('dpsfsm::TickSurvival(ai)',jan)<early,
        'retarget_releases_wait_in_owner': 'if (addAction || bot->GetVictim() != previous) ai->ResetAIInternalUpdateDelay();' in update,
        'early_focus_before_position': early<update.index('TickUrgentPosition(ai)',jan),
        'early_focus_before_cast_reaction_sleep':early<update.index('ai->CanUpdateAIInternal()',jan),
        'hatcher_preempts_boss_upkeep': source.index('if (JanalaiHatcherDuty(bot) && bot->GetVictim()\n            && janalai::IsHatcher(bot->GetVictim())) return false;')<source.index('if (!TickBossStrategyActions(ai)) return false;'),
        'native_control_admission_retained':'CastChecked(ai, m, s, name, target, nullptr, true)' in extract(source,markers[2]),
    }
    receipt={'returncode':run.returncode,'result':run.stdout.strip(),'integration_checks':checks,
             'source_sha256':hashlib.sha256(source.encode()).hexdigest(),'source_unchanged':source==path.read_text(),
             'negative':a.negative}
    (a.output_dir/'results.json').write_text(json.dumps(receipt,indent=2));print(json.dumps(receipt))
    if run.stderr:print(run.stderr)
    return run.returncode or (0 if all(checks.values()) and receipt['source_unchanged'] else 1)
if __name__=='__main__':raise SystemExit(main())
