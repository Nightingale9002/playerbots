#!/usr/bin/env python3
"""Run the production invitation tick and UpdateAI entry against explicit doubles.

The native invite, session, action execution and decision scheduler are doubles.
The production entry through UpdateGroupInvitation and its retry logic are extracted
unchanged. This is an offline scheduling test, not an in-game group acceptance test.
"""
import argparse
import hashlib
import json
from pathlib import Path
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


FIXTURE = r'''
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
using uint32 = uint32_t;
constexpr int SPELL_ID_PASSIVE_RESURRECTION_SICKNESS = 15007;
struct Event {};
enum class MovementOwner { Ordinary };
struct MotionMaster {
    void BeginBotMovementUpdate() {}
    struct MovementScope { MovementScope(MotionMaster&, MovementOwner) {} };
};
struct Session { bool logout = false; bool isLogingOut() const { return logout; } };
struct Group {
    uint32 leader = 2;
    uint32 GetLeaderGuid() const { return leader; }
};
struct Player {
    bool real = false, world = true, teleport = false, charmed = false, logoutStun = false;
    bool invite = true, joined = false, inviterAvailable = true, groupFull = false;
    bool sickness = false;
    MotionMaster motion;
    Session session;
    Group pendingGroup;
    bool isRealPlayer() const { return real; }
    bool IsInWorld() const { return world; }
    bool IsBeingTeleported() const { return teleport; }
    bool HasCharmer() const { return charmed; }
    bool IsStunnedByLogout() const { return logoutStun; }
    bool HasAura(int) const { return sickness; }
    void RemoveAurasDueToSpell(int) { sickness = false; }
    MotionMaster* GetMotionMaster() { return &motion; }
    Session* GetSession() { return &session; }
    Group* GetGroupInvite() { return invite ? &pendingGroup : nullptr; }
    uint32 GetObjectGuid() const { return 1; }
};
struct PlayerbotAI {
    explicit PlayerbotAI(Player* player) : bot(player) {}
    Player* bot;
    uint32 m_groupInvitationRetryDelay = 0;
    int attempts = 0, decisions = 0, commandTicks = 0;
    // These replace the decision scheduler after the production entry prefix.
    bool combat = false, reaction = false, actionDeferred = false;
    uint32 aiDelay = 0;
    bool commandTeleports = false, commandRemovesWorld = false;
    struct Budget { void BeginTick() {} } m_skillTick;
    void HandleCommands() {
        ++commandTicks;
        if (commandTeleports) bot->teleport = true;
        if (commandRemovesWorld) bot->world = false;
    }
    bool DoSpecificAction(std::string const& name, Event, bool silent) {
        if (name != "accept invitation" || !silent) throw std::runtime_error("wrong action");
        ++attempts;
        if (actionDeferred || !bot->inviterAvailable) return false;
        // Native acceptance removes the pending invite even if the group is full.
        bot->invite = false;
        bot->joined = !bot->groupFull;
        return bot->joined;
    }
    void UpdateGroupInvitation(uint32 elapsed);
    void UpdateAI(uint32 elapsed, bool minimal = false);
};
// INSERT_TICK
// INSERT_ENTRY
    (void)minimal;
    if (combat || reaction || aiDelay) return;
    ++decisions;
}
int cases = 0;
void check(bool value, char const* message) {
    if (!value) throw std::runtime_error(message);
}
void passed(char const* name) { ++cases; std::cout << "PASS " << name << '\n'; }
int main() {
    for (int busy = 0; busy < 4; ++busy) {
        Player bot; PlayerbotAI ai(&bot);
        ai.combat = busy == 0; ai.reaction = busy == 1;
        ai.aiDelay = busy == 2 ? 60000 : 0;
        ai.UpdateAI(100, busy == 3);
        check(bot.joined && ai.attempts == 1, "invite delayed by decisions");
        if (busy < 3) check(ai.decisions == 0, "busy scheduler double was not active");
        for (int i = 0; i < 30; ++i) ai.UpdateAI(100);
        check(ai.attempts == 1, "accepted invite repeated");
        passed("accepts before busy/minimal decisions without a packet event");
    }
    {
        Player bot; PlayerbotAI ai(&bot); bot.pendingGroup.leader = bot.GetObjectGuid();
        ai.UpdateAI(100); ai.UpdateAI(5000);
        check(bot.invite && ai.attempts == 0, "forming leader treated as recipient");
        bot.pendingGroup.leader = 2; ai.UpdateAI(1);
        check(bot.joined && ai.attempts == 1, "recipient invite inherited forming delay");
        passed("forming leader invite is preserved without accepting or declining");
    }
    {
        Player bot; bot.inviterAvailable = false; PlayerbotAI ai(&bot);
        ai.UpdateAI(100);
        check(bot.invite && ai.attempts == 1, "unavailable inviter consumed invite");
        for (int i = 0; i < 99; ++i) ai.UpdateAI(10);
        check(ai.attempts == 1, "retry was not limited");
        bot.inviterAvailable = true; ai.UpdateAI(10);
        check(bot.joined && ai.attempts == 2, "pending invite was not retried");
        passed("unavailable inviter retries after one second");
    }
    {
        Player bot; PlayerbotAI ai(&bot); ai.actionDeferred = true;
        ai.UpdateAI(100); ai.UpdateAI(500);
        check(ai.attempts == 1 && bot.invite, "deferred action retried too soon");
        ai.actionDeferred = false; ai.UpdateAI(500);
        check(bot.joined && ai.attempts == 2, "deferred action never retried");
        passed("deferred existing action remains pending");
    }
    for (int guard = 0; guard < 6; ++guard) {
        Player bot; PlayerbotAI ai(&bot);
        bot.real = guard == 0; bot.world = guard != 1; bot.teleport = guard == 2;
        bot.charmed = guard == 3; bot.logoutStun = guard == 4; bot.session.logout = guard == 5;
        ai.UpdateAI(100);
        check(bot.invite && ai.attempts == 0, "unsafe state accepted invite");
        bot.real = false; bot.world = true; bot.teleport = bot.charmed = false;
        bot.logoutStun = bot.session.logout = false;
        ai.UpdateAI(100);
        check(bot.joined && ai.attempts == 1, "safe state did not resume pending invite");
        passed("human/world/teleport/charm/logout guard resumes safely");
    }
    {
        Player bot; PlayerbotAI ai(&bot); ai.commandTeleports = true;
        ai.UpdateAI(100);
        check(ai.attempts == 0 && bot.invite, "accepted while command started teleport");
        ai.commandTeleports = false; bot.teleport = false; ai.UpdateAI(100);
        check(bot.joined, "command teleport lost pending invite");
        passed("command teleport defers invitation");
    }
    {
        Player bot; PlayerbotAI ai(&bot); ai.commandRemovesWorld = true;
        ai.UpdateAI(100);
        check(ai.attempts == 0 && bot.invite, "accepted after command removed world");
        passed("command removal returns before invitation");
    }
    {
        Player bot; PlayerbotAI ai(&bot); bot.groupFull = true;
        ai.UpdateAI(100);
        for (int i = 0; i < 50; ++i) ai.UpdateAI(100);
        check(!bot.invite && !bot.joined && ai.attempts == 1, "consumed invite retried");
        passed("native failure clearing invite is not replayed");
    }
    {
        Player bot; PlayerbotAI ai(&bot); bot.inviterAvailable = false;
        ai.UpdateAI(100); bot.invite = false; ai.UpdateAI(100);
        check(ai.attempts == 1 && ai.m_groupInvitationRetryDelay == 0, "cancellation kept retry");
        bot.invite = bot.inviterAvailable = true; ai.UpdateAI(1);
        check(bot.joined && ai.attempts == 2, "new invite inherited old delay");
        passed("withdrawn invite resets delay for next invite");
    }
    {
        Player bot; PlayerbotAI ai(&bot); bot.inviterAvailable = false;
        ai.UpdateAI(100); bot.inviterAvailable = true; ai.UpdateAI(60000);
        check(bot.joined && ai.attempts == 2, "large elapsed underflowed retry");
        passed("long tick accepts without timer underflow");
    }
    {
        PlayerbotAI ai(nullptr); ai.UpdateAI(100);
        check(ai.attempts == 0 && ai.commandTicks == 0, "null player entered invitation code");
        passed("missing player returns before invitation");
    }
    std::cout << "TOTAL " << cases << " passed; action/session/world/remaining scheduler are doubles\n";
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-root', type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    root = args.source_root.resolve()
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='group-invitation-'))
    out.mkdir(parents=True, exist_ok=True)
    path = root / 'playerbot/PlayerbotAI.cpp'
    source = path.read_text(encoding='utf-8-sig')
    tick = block(source, 'void PlayerbotAI::UpdateGroupInvitation(')
    entry = source[source.index('void PlayerbotAI::UpdateAI(uint32 elapsed, bool minimal)'):]
    entry = entry[:entry.index('    // Native combat edges')]
    if 'UpdateGroupInvitation(elapsed);' not in entry:
        raise RuntimeError('Invitation check missing before decision scheduler')
    fixture = FIXTURE.replace('// INSERT_TICK', tick).replace('// INSERT_ENTRY', entry)
    (out / 'sources.json').write_text(json.dumps({
        'source': str(path), 'tick_sha256': hashlib.sha256(tick.encode()).hexdigest(),
        'entry_sha256': hashlib.sha256(entry.encode()).hexdigest(),
        'scope': 'Production entry prefix and invitation tick; other interfaces are doubles',
    }, indent=2), encoding='utf-8')
    cpp = out / 'generated.cpp'
    cpp.write_text(fixture, encoding='utf-8')
    binary = out / 'test'
    result = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-g', '-O1',
                             '-fsanitize=address,undefined', '-fno-pie', '-no-pie',
                             str(cpp), '-o', str(binary)],
                            text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=120)
    (out / 'compile.log').write_text(result.stdout, encoding='utf-8')
    if not result.returncode:
        result = subprocess.run([str(binary)], text=True, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, timeout=60)
        (out / 'results.txt').write_text(result.stdout, encoding='utf-8')
    print(result.stdout, end='')
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
