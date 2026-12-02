#!/usr/bin/env python3
"""Run the production hook and extracted native engagement/admission functions."""
import argparse
from pathlib import Path
import subprocess
import tempfile


def extract(source, marker):
    begin = source.index(marker)
    end = source.index('{', begin) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[begin:end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--source-root', type=Path, default=Path(__file__).resolve().parents[1])
    args = parser.parse_args()
    root = args.source_root.resolve()
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='boss-strategy-detection-'))
    out.mkdir(parents=True, exist_ok=True)
    coordinator = (root / 'playerbot/PartyPositionCoordinator.h').read_text(encoding='utf-8-sig')
    spread = (root / 'playerbot/EncounterSpread.h').read_text(encoding='utf-8-sig')
    fsm = (root / 'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8-sig')
    engagement = extract(coordinator, 'inline bool EngagedByParty(')
    boss = extract(spread, 'inline Creature* EngagedBoss(')
    dispatch = extract(fsm, 'bool TickBossStrategy(')
    # Exercise the exact native entry guard, stopping before its BotMem/engine work.
    admission = dispatch[:dispatch.index('        BotMem* m =')]
    admission = admission.replace('bool TickBossStrategy(', 'bool NativeBossAdmission(') + 'return true;\n}'
    functions = ('namespace ai { bool IsPartyEscort(Player*, Unit*) { return false; } }\n'
                 'bool PlayerPullMovement(PlayerbotAI*) { return false; }\n'
                 'namespace partypos {\n' + engagement + '\n}\n'
                 'namespace native_spread { struct Profile {};\n' + boss + '\n}\n' + admission)
    fixture = Path(__file__).with_suffix('.cpp').read_text(encoding='utf-8')
    native_checks = r'''
    std::map<std::pair<uint32, uint32>, native_spread::Profile> profiles = {{{local.id, 101}, {}}};
    native_spread::Profile profile;
    auto nativeBoss = [&] { return native_spread::EngagedBoss(&bot, profiles, nullptr, profile); };
    bot.combat = false; bot.victim = nullptr; bot.selection = 0;
    humanTank.victim = nullptr; humanTank.selection = 1;
    first.guid = 1; second.guid = 2; first.victim = nullptr; first.combat = false;
    require(!partypos::EngagedByParty(&bot, &first) && !nativeBoss(), "preselection is not native encounter engagement");
    require(!NativeBossAdmission(&ai), "preselection cannot enter native Boss action dispatch");
    first.combat = true;
    require(!partypos::EngagedByParty(&bot, &first), "unrelated group's combat is not our engagement");
    first.victim = &humanTank;
    require(group.leader != &humanTank && ai.master != &humanTank, "tank is neither leader nor master");
    require(partypos::EngagedByParty(&bot, &first), "native detector accepts incoming Boss on human tank without autoattack");
    require(nativeBoss() == &first, "native Boss/profile lookup finds human tank encounter");
    require(!NativeBossAdmission(&ai), "Boss action dispatch still waits for observer's native combat state");
    bot.combat = true;
    require(NativeBossAdmission(&ai), "native combat admits Boss action dispatch");
    first.victim = nullptr; first.threat.threat[&humanTank] = 1.0f;
    require(nativeBoss() == &first, "native lookup retains tank's threat without current victim");
    humanTank.map = &otherInstance;
    require(!nativeBoss(), "native lookup rejects other-instance party member"); humanTank.map = &local;
    first.map = &otherInstance;
    require(!nativeBoss(), "native lookup rejects other-instance Boss"); first.map = &local;
    humanTank.alive = false;
    require(!nativeBoss(), "native lookup rejects dead tank as only participant"); humanTank.alive = true;
    first.alive = false;
    require(!nativeBoss(), "native lookup rejects dead Boss"); first.alive = true;
    humanTank.teleport = true;
    require(!nativeBoss(), "native lookup rejects teleporting tank"); humanTank.teleport = false;
    first.threat.threat.clear();
    Pet pet; pet.map = &local; humanTank.pet = &pet; first.victim = &pet;
    require(nativeBoss() == &first, "native lookup preserves party pet participation");
    humanTank.pet = nullptr; first.victim = nullptr;
    require(!nativeBoss(), "native lookup releases ended party participation");
'''
    generated = fixture.replace('// INSERT_NATIVE_BOSS_FUNCTIONS', functions)
    generated = generated.replace('// INSERT_NATIVE_BOSS_CHECKS', native_checks)
    (out / 'generated.cpp').write_text(generated, encoding='utf-8')
    # These checks connect the exercised native detector to the real dispatch and
    # protect the separation between an explicit prepared pull and mere selection.
    slot = extract(spread, 'inline bool Slot(')
    assert '(!bot->IsInCombat() && !preparedBoss)' in slot
    assert 'EngagedBoss(bot,rules,preparedBoss,profile)' in slot
    assert 'MechanicPosition(ai, m, false)' in dispatch
    assert 'TickBossStrategyActions(ai)' in dispatch
    command = ['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-g', '-O1',
               '-fsanitize=address,undefined', '-fno-pie', '-no-pie', '-I', str(root),
               str(out / 'generated.cpp'), '-o', str(out / 'test')]
    build = subprocess.run(command, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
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
