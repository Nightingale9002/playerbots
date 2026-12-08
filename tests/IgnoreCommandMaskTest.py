#!/usr/bin/env python3
"""Compile the real HandleIgnore command with its real policy header in WSL.

Creature/player selection, ignore storage and the logger are mocks. This checks
command behavior only; it does not connect to a database or run the game server.
Run: python3 src/modules/PlayerBots/tests/IgnoreCommandMaskTest.py
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


def extract_function(source, marker):
    start = source.index(marker)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, help='PlayerbotMgr.cpp override for negative controls')
    parser.add_argument('--policy', type=Path, help='TargetRulePolicy.h override for negative controls')
    parser.add_argument('--output-dir', type=Path, help='Keep generated source, binary and logs')
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    source = (args.source or root / 'playerbot/PlayerbotMgr.cpp').read_text(encoding='utf-8-sig')
    body = extract_function(source, 'std::list<std::string> PlayerbotHolder::HandleIgnore(')
    policy = (args.policy or root / 'playerbot/TargetRulePolicy.h').read_bytes()
    fixture = r'''
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <list>
#include <string>
#include <vector>
#include "playerbot/TargetRulePolicy.h"
using uint32 = uint32_t;
enum AccountTypes : unsigned { SEC_ADMINISTRATOR = 3 };
struct Unit { virtual ~Unit() = default; };
struct CreatureInfo {};
struct Creature : Unit {
    bool validInfo = true;
    CreatureInfo info;
    CreatureInfo const* GetCreatureInfo() const { return validInfo ? &info : nullptr; }
    char const* GetName() const { return "Fixture creature"; }
    uint32 GetEntry() const { return 42; }
};
struct Player : Unit {
    Unit* target = nullptr;
    Unit* GetTarget() const { return target; }
    char const* GetName() const { return "Fixture GM"; }
};
struct PossibleAttackTargetsValue {
    inline static unsigned mode = 0;
    inline static bool writeSucceeds = true;
    inline static unsigned reads = 0;
    inline static int priority = 5;
    inline static std::vector<std::pair<uint32, unsigned>> writes;
    static ai::targetpolicy::IgnoreMode IgnoreModeOf(Creature*) {
        ++reads;
        return ai::targetpolicy::IgnoreMode(mode);
    }
    static bool SetIgnoreMode(uint32 entry, ai::targetpolicy::IgnoreMode value) {
        writes.emplace_back(entry, unsigned(value));
        if (!writeSucceeds) return false;
        mode = unsigned(value);
        return true;
    }
};
struct Logger {
    std::vector<std::string> messages;
    template<class... Args> void outError(char const* format, Args... args) {
        char line[1024];
        std::snprintf(line, sizeof(line), format, args...);
        messages.emplace_back(line);
    }
} sLog;
struct PlayerbotHolder {
    std::list<std::string> HandleIgnore(Player*, const std::string, AccountTypes);
};
'''
    checks = r'''
using Storage = PossibleAttackTargetsValue;
unsigned assertions = 0, commands = 0;
std::string context;
void check(bool condition, char const* description) {
    ++assertions;
    if (!condition) {
        std::cerr << "FAIL " << context << ": " << description << '\n';
        std::exit(1);
    }
}
void reset(unsigned oldMode, bool writeSucceeds = true) {
    Storage::mode = oldMode;
    Storage::writeSucceeds = writeSucceeds;
    Storage::reads = 0;
    Storage::writes.clear();
    sLog.messages.clear();
}
std::string const label = "ignore: Fixture creature (entry 42) ";
std::string const invalid = "ignore: 参数必须是 0–1023、t、dps、all、threat、engage、flee、interrupt、decur、aoe、cc 或 add";
std::string const dbFailure = "ignore: 设置失败，请检查角色库目标规则迁移";
std::string const missingTarget = "ignore: 先在游戏内选中一只怪物";
PlayerbotHolder holder;
Creature creature;
Player master;
std::list<std::string> invoke(Player* player, std::string const& arg) {
    ++commands;
    context = "old=" + std::to_string(Storage::mode) + " arg=[" + arg + "]";
    int const priority = Storage::priority;
    auto result = holder.HandleIgnore(player, arg, SEC_ADMINISTRATOR);
    check(Storage::priority == priority, "ignore never changes target priority");
    return result;
}
void expectSuccess(std::string const& arg, unsigned oldMode, unsigned newMode) {
    auto const writesBefore = Storage::writes.size();
    auto const logsBefore = sLog.messages.size();
    auto const readsBefore = Storage::reads;
    auto const messages = invoke(&master, arg);
    check(Storage::writes.size() == writesBefore + 1, "exactly one write");
    check(Storage::writes.back() == std::make_pair(uint32(42), newMode), "exact entry and mask written");
    check(Storage::mode == newMode, "successful storage state");
    std::string const response = newMode == 0
        ? label + "已恢复默认，当前档位 0"
        : label + std::to_string(oldMode) + " -> " + std::to_string(newMode);
    check(messages == std::list<std::string>{response}, "exact command response");
    check(Storage::reads == readsBefore + (newMode == 0 ? 2 : 1), "query current mode after reset only");
    check(sLog.messages.size() == logsBefore + 1, "one success log");
    std::string const log = "[BOTCMD] .bot ignore entry=42 name=Fixture creature "
        + std::to_string(oldMode) + " -> " + std::to_string(newMode)
        + " by Fixture GM (gmlevel=3)";
    check(sLog.messages.back() == log, "log records resulting mask");
}
struct Keyword { char const* text; unsigned mask; };
Keyword const keywords[] = {
    {"t", 1}, {"dps", 2}, {"all", 3}, {"threat", 4},
    {"engage", 8}, {"flee", 16}, {"interrupt", 32}, {"decur", 64}, {"aoe", 128}, {"cc", 256}, {"add", 512}
};
int main() {
    master.target = &creature;
    using namespace ai::targetpolicy;
    check(unsigned(IgnoreMode::Control) == 256, "cc owns a separate ninth bit");
    check(ValidIgnore(0) && ValidIgnore(255) && ValidIgnore(256) && ValidIgnore(511)
        && ValidIgnore(512) && ValidIgnore(1023) && !ValidIgnore(1024) && !ValidIgnore(~0U), "ignore numeric bounds 0..1023");
    unsigned const historicalLowBits[] = {0, 1, 3, 2};
    for (unsigned value = 0; value < 1024; ++value) {
        unsigned const decoded = (value & ~3U) | historicalLowBits[value & 3U];
        check(unsigned(FromStorage(value)) == decoded, "historical low-bit storage mapping and every high bit preserved");
        check(ToStorage(IgnoreMode(value)) == decoded, "write mapping remains historical and reversible");
        check(ToStorage(FromStorage(value)) == value, "all nine storage bits roundtrip");
        check(ParseIgnore(std::to_string(value)) == int(value), "all numeric masks parse unchanged");
        check(IgnoresAdd(IgnoreMode(value)) == bool(value & 512), "add independent bit");
        check(IgnoresControl(IgnoreMode(value)) == bool(value & 256), "control bit decoded independently");
        check(IgnoresDecur(IgnoreMode(value)) == bool(value & 64), "decur64 stays independent");
    }
    check(ToStorage(FromStorage(320)) == 320 && IgnoresControl(FromStorage(320))
        && IgnoresDecur(FromStorage(320)), "decur64 plus control256 roundtrip as 320");
    for (int priority = 0; priority <= 5; ++priority) {
        Storage::priority = priority;
        reset(64); expectSuccess("cc", 64, 320); expectSuccess("cc", 320, 64);
    }
    Storage::priority = 5;
    unsigned const numericStart = commands;
    for (unsigned oldMode = 0; oldMode < 1024; ++oldMode) {
        for (unsigned newMode = 0; newMode < 1024; ++newMode) {
            reset(oldMode);
            expectSuccess(std::to_string(newMode), oldMode, newMode);
        }
    }
    unsigned const numericCommands = commands - numericStart;

    unsigned const keywordStart = commands;
    for (unsigned oldMode = 0; oldMode < 1024; ++oldMode) {
        for (auto const& keyword : keywords) {
            std::string upper = keyword.text, mixed = keyword.text;
            std::transform(upper.begin(), upper.end(), upper.begin(),
                [](unsigned char c) { return char(std::toupper(c)); });
            for (size_t i = 0; i < mixed.size(); i += 2)
                mixed[i] = char(std::toupper(static_cast<unsigned char>(mixed[i])));
            for (auto const& arg : {std::string(keyword.text), upper, mixed}) {
                reset(oldMode);
                expectSuccess(arg, oldMode, oldMode ^ keyword.mask);
            }
        }
    }
    unsigned const keywordCommands = commands - keywordStart;

    unsigned const twiceStart = commands;
    for (unsigned oldMode = 0; oldMode < 1024; ++oldMode) {
        for (auto const& keyword : keywords) {
            reset(oldMode);
            unsigned const toggled = oldMode ^ keyword.mask;
            expectSuccess(keyword.text, oldMode, toggled);
            expectSuccess(keyword.text, toggled, oldMode);
        }
    }
    unsigned const twiceCommands = commands - twiceStart;

    unsigned const invalidStart = commands;
    for (unsigned oldMode = 0; oldMode < 1024; ++oldMode) {
        for (auto arg : {"1024", "9999", "-1", "+1", "1x", "00", "01", "007", "000", "0255", "0511",
                         " 1", "1 ", "t ", " all", "t dps", "0x1", "1.0", "none", "２",
                         "threatx", "combatx", "fleex", "interruptx", "decurx", "aoex", "ccx"}) {
            reset(oldMode);
            auto const messages = invoke(&master, arg);
            check(messages == std::list<std::string>{invalid}, "exact invalid response");
            check(Storage::writes.empty(), "invalid input never writes");
            check(Storage::mode == oldMode, "invalid input preserves state");
            check(Storage::reads == 1, "invalid input only reads existing mode");
            check(sLog.messages.empty(), "invalid input never logs success");
        }
    }
    unsigned const invalidCommands = commands - invalidStart;

    unsigned const queryStart = commands;
    for (unsigned oldMode = 0; oldMode < 1024; ++oldMode) {
        reset(oldMode);
        auto const messages = invoke(&master, "");
        check(messages.size() == 2, "query has value and help");
        check(messages.front() == label + std::to_string(oldMode), "query exact current mask");
        for (auto token : {".bot ignore", "0–1023", "t", "dps", "all", "threat", "engage", "flee", "interrupt", "decur", "128/aoe", "256/cc", "512/add",
                           "文字切换对应位，其他位保留", "数字覆盖整个掩码", "不计入AOE策略数量，允许作为施法中心和被波及", "不改变优先级", "320"})
            check(messages.back().find(token) != std::string::npos, "query help lists supported inputs");
        check(Storage::writes.empty(), "empty query never writes");
        check(Storage::mode == oldMode, "empty query preserves state");
        check(Storage::reads == 1, "empty query reads once");
        check(sLog.messages.empty(), "empty query never logs success");
    }
    unsigned const queryCommands = commands - queryStart;

    unsigned const missingStart = commands;
    Player otherPlayer;
    Creature invalidCreature;
    invalidCreature.validInfo = false;
    for (auto arg : {"", "0", "255", "256", "320", "511", "aoe", "cc", "bad"}) {
        for (Unit* target : {static_cast<Unit*>(nullptr), static_cast<Unit*>(&otherPlayer),
                             static_cast<Unit*>(&invalidCreature)}) {
            reset(224);
            master.target = target;
            auto const messages = invoke(&master, arg);
            check(messages == std::list<std::string>{missingTarget}, "exact missing target response");
            check(Storage::reads == 0 && Storage::writes.empty(), "missing target never reads or writes");
            check(Storage::mode == 224 && sLog.messages.empty(), "missing target preserves state and logs");
        }
        reset(224);
        auto const messages = invoke(nullptr, arg);
        check(messages == std::list<std::string>{missingTarget}, "null master response");
        check(Storage::reads == 0 && Storage::writes.empty(), "null master never reads or writes");
        check(Storage::mode == 224 && sLog.messages.empty(), "null master preserves state and logs");
    }
    master.target = &creature;
    unsigned const missingCommands = commands - missingStart;

    unsigned const failureStart = commands;
    for (unsigned oldMode = 0; oldMode < 1024; ++oldMode) {
        for (auto const& keyword : keywords) {
            reset(oldMode, false);
            auto const messages = invoke(&master, keyword.text);
            check(messages == std::list<std::string>{dbFailure}, "exact failed keyword write response");
            check(Storage::writes == std::vector<std::pair<uint32, unsigned>>{{42, oldMode ^ keyword.mask}},
                "failed keyword write attempted exact resulting mask");
            check(Storage::mode == oldMode && Storage::reads == 1, "failed keyword write preserves state");
            check(sLog.messages.empty(), "failed keyword write never logs success");
        }
        for (unsigned newMode : {0U, 128U, 255U, 256U, 320U, 511U}) {
            reset(oldMode, false);
            auto const messages = invoke(&master, std::to_string(newMode));
            check(messages == std::list<std::string>{dbFailure}, "exact failed numeric write response");
            check(Storage::writes == std::vector<std::pair<uint32, unsigned>>{{42, newMode}},
                "failed numeric write attempted exact replacement mask");
            check(Storage::mode == oldMode && Storage::reads == 1, "failed numeric write preserves state");
            check(sLog.messages.empty(), "failed numeric write never logs success");
        }
    }
    unsigned const failureCommands = commands - failureStart;
    std::cout << "PASS: commands=" << commands << " assertions=" << assertions
        << " numeric=" << numericCommands << " keywords=" << keywordCommands
        << " double_toggle=" << twiceCommands << " invalid=" << invalidCommands
        << " query=" << queryCommands << " missing_target=" << missingCommands
        << " write_failure=" << failureCommands << '\n';
}
'''
    print('HandleIgnore SHA256=' + hashlib.sha256(body.encode()).hexdigest(), flush=True)
    print('TargetRulePolicy.h SHA256=' + hashlib.sha256(policy).hexdigest(), flush=True)
    with tempfile.TemporaryDirectory(prefix='ignore-command-mask-') as directory:
        output = args.output_dir or Path(directory)
        output.mkdir(parents=True, exist_ok=True)
        headers = output / 'headers'
        (headers / 'playerbot').mkdir(parents=True, exist_ok=True)
        (headers / 'playerbot/TargetRulePolicy.h').write_bytes(policy)
        (output / 'source_manifest.json').write_text(json.dumps([
            {'file': str(args.source or root / 'playerbot/PlayerbotMgr.cpp'),
             'symbol': 'PlayerbotHolder::HandleIgnore', 'sha256': hashlib.sha256(body.encode()).hexdigest()},
            {'file': str(args.policy or root / 'playerbot/TargetRulePolicy.h'),
             'symbol': 'whole included header', 'sha256': hashlib.sha256(policy).hexdigest()}
        ], indent=2), encoding='utf-8')
        cpp, exe = output / 'test.cpp', output / 'test'
        cpp.write_text(fixture + body + checks, encoding='utf-8')
        build = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
            '-I', str(headers), '-I', str(root), str(cpp), '-o', str(exe)], capture_output=True, text=True)
        (output / 'compile.log').write_text(build.stdout + build.stderr, encoding='utf-8')
        print(build.stdout + build.stderr, end='')
        build.check_returncode()
        result = subprocess.run([str(exe)], capture_output=True, text=True)
        (output / 'result.log').write_text(result.stdout + result.stderr, encoding='utf-8')
        print(result.stdout + result.stderr, end='')
        result.check_returncode()


if __name__ == '__main__':
    main()
