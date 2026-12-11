#!/usr/bin/env python3
"""Run extracted ordered/party-engaged admission and both FSM filtering loops.

Run in WSL with g++; --output-dir preserves the generated fixture and results.
World scans, faction/flags, database ranks, roles and threat answers are explicit
fixtures. This covers discovery and candidate selection, not a full FSM tick,
real combat, spell damage, navigation, or database loading.
"""
import argparse
from pathlib import Path
import re
import subprocess
import tempfile


def block(source, marker):
    """Extract a balanced C++ block while skipping comments and literals."""
    start = source.index(marker)
    brace = source.index('{', start)
    depth, pos, mode = 1, brace + 1, ''
    while depth:
        if pos >= len(source):
            raise ValueError('Unclosed block: ' + marker)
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


FIXTURE = r'''
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <set>
#include <string>
#include <vector>
#include "playerbot/TargetRulePolicy.h"
using ObjectGuid = unsigned;
using uint32 = unsigned;
constexpr int TYPEID_UNIT=3, TYPEID_PLAYER=4, REACT_PASSIVE=0;
constexpr unsigned UNIT_FIELD_FLAGS=0, UNIT_FLAG_NOT_ATTACKABLE_1=1,
    UNIT_FLAG_UNTARGETABLE=2, UNIT_FLAG_UNINTERACTIBLE=4,
    SPELL_AURA_SPIRIT_OF_REDEMPTION=1;
struct Unit;
struct Player;
struct PlayerbotAI { bool IsInVehicle()const{return false;} };
struct UnitAI { int react=REACT_PASSIVE; bool HasReactState(int state)const{return react==state;} };
struct CombatManager { bool evade=false; bool IsInEvadeMode()const{return evade;} };
struct ThreatManager { float threat=0; float getThreat(Player*)const{return threat;} };
struct Camera { Unit* GetBody()const{return nullptr;} };
struct Group {
    ObjectGuid skull=0; bool playerSet=true;
    ObjectGuid GetTargetIcon(int)const{return skull;}
    bool IsPlayerTargetIcon(int)const{return playerSet;}
};
struct Unit {
    virtual ~Unit()=default;
    ObjectGuid guid=2;
    int type=TYPEID_UNIT, priority=0;
    unsigned flags=0, map=585, ignore=0;
    bool alive=true, world=true, combat=false, hostile=false, friendly=false,
        attackable=true, visible=true, canEnter=true, focusAllowed=true,
        freeAttack=false, partyEngaged=false, focusSummon=false,
        immune=false, protectedControl=false, threatHold=false;
    float distance=12;
    Unit* victim=nullptr;
    UnitAI ai;
    CombatManager manager;
    ThreatManager threat;
    bool IsAlive()const{return alive;}
    bool IsInWorld()const{return world;}
    bool IsInCombat()const{return combat;}
    bool IsInMap(Unit const* other)const{return map==other->map;}
    unsigned GetMapId()const{return map;}
    int GetTypeId()const{return type;}
    ObjectGuid GetObjectGuid()const{return guid;}
    Unit* GetVictim()const{return victim;}
    UnitAI const* AI()const{return &ai;}
    bool CanEnterCombat()const{return canEnter;}
    CombatManager& GetCombatManager(){return manager;}
    ThreatManager& getThreatManager(){return threat;}
    bool HasFlag(unsigned,unsigned value)const{return flags&value;}
    bool HasAuraType(unsigned)const{return false;}
    bool IsVisibleForOrDetect(Player*,Unit*,bool)const{return visible;}
    bool CanAttack(Unit* target)const{
        return target && target->attackable && !target->friendly
            && !(target->flags&(UNIT_FLAG_NOT_ATTACKABLE_1|UNIT_FLAG_UNTARGETABLE|UNIT_FLAG_UNINTERACTIBLE));
    }
};
struct Player : Unit {
    Group group;
    PlayerbotAI playerAI;
    bool tank=false, arena=false;
    unsigned bgTeam=0;
    Player(){guid=1;type=TYPEID_PLAYER;combat=true;}
    Group* GetGroup(){return &group;}
    PlayerbotAI* GetPlayerbotAI(){return &playerAI;}
    Camera GetCamera()const{return {};}
    float GetDistance(Unit* target)const{return target->distance;}
    bool InArena()const{return arena;}
    unsigned GetBGTeam()const{return bgTeam;}
};
struct ServerFacade {
    bool UnitIsDead(Unit* target)const{return !target->alive;}
    bool IsFriendlyTo(Unit* target,Player*)const{return target->friendly;}
    bool IsHostileTo(Player*,Unit* target)const{return target->hostile;}
} sServerFacade;
namespace kaelthas { bool MayFocusPhoenix(Player*,Unit* target){return !target||target->focusAllowed;} }
// This admission fixture has no Akilzon wave; real stage ordering has its own suite.
namespace akilzon { bool GauntletPermitsPull(Player*, Unit*){return false;} int GauntletDamageOrder(Player*,Unit*){return 0;} }
namespace partypos { bool EngagedByParty(Player*,Unit* target){return target->partyEngaged;} }
struct RtiTargetValue { static int GetRtiIndex(std::string const&){return 7;} };
struct CanFreeMoveValue { static bool CanFreeAttack(PlayerbotAI*,Unit* target){return target->freeAttack;} };
int PriorityTargetRank(Unit* target){return target?target->priority:0;} // Explicit DB fixture.
struct PossibleAttackTargetsValue {
    static bool IsFocusEligible(Unit*,Player*);
    static bool IsSkullMarked(Unit*,Player*);
    static bool IsPlayerSkullMarked(Unit*,Player*);
    static bool IsOrderedFocus(Unit*,Player*);
    static bool AllowsIdleTarget(Unit*,Player*);
    static int CompareFocusPriority(Unit*,Unit*,Player*);
    static ai::targetpolicy::IgnoreMode IgnoreModeOf(Unit* target){return ai::targetpolicy::FromStorage(target->ignore);}
    static bool IsEngagedFocusSummon(Unit* target,Player*){return target->focusSummon;}
    // Real role-mask policy; encounter/immune/control answers are explicit fixtures.
    static int ThreatTier(Unit* target,Player* bot){
        if(!target||!bot)return -1;
        return ai::targetpolicy::Allows(IgnoreModeOf(target),bot->tank)
            && !target->immune && !target->protectedControl ? target->priority : -1;
    }
};
namespace targetpolicy = ai::targetpolicy;
struct PossibleTargetsValue {
    static bool IsFriendly(Unit*,Player*);
    static bool IsAttackable(Unit*,Player*);
    static bool IsValid(Unit*,Player*,bool=false,bool=false);
};
// ACTUAL_FOCUS_FUNCTIONS
// ACTUAL_POSSIBLE_FUNCTIONS
bool IsEngagedHostile(Unit* target){return target->combat;}
struct AttackAction { static bool WaitingForTankThreat(PlayerbotAI*,Player*,Unit* target){return target->threatHold;} };
std::vector<Unit*> world;
struct FocusMemory { void Clear(){} };
struct GuidMemory {void Clear(){}};
struct BotMem { GuidMemory lastPreempt; unsigned lastPreemptAt=0; std::set<ObjectGuid> priorityPreempted; FocusMemory priorityFocus; };
bool PreemptCombatGate(Player* bot,BotMem* m){
    // ACTUAL_COMBAT_GATE
    return true;
}
// ACTUAL_DISCOVERY
// OLD_DISCOVERY
// BEFORE_PARTY_DISCOVERY
// ACTUAL_SELECTION
// OLD_DISCOVERY_SELECTION
// OLD_RECHECK_SELECTION
// BEFORE_PARTY_DISCOVERY_SELECTION
// BEFORE_PARTY_RECHECK_SELECTION
int checks=0;
void check(bool result,char const* name){
    ++checks;
    if(!result){std::cerr<<"FAIL "<<name<<'\n';std::exit(1);}
}
struct Fixture {
    Player bot;
    Unit target,current;
    Fixture(){current.guid=3;current.hostile=true;current.combat=true;bot.victim=&current;world={&target};}
    Unit* pick(){return SelectCandidate(&bot.playerAI,&bot);}
    int count(bool ordered=false,bool engaged=false){return CountHostilesNear(&bot.playerAI,&bot,60,nullptr,engaged,ordered);}
    void skull(){bot.group.skull=target.guid;}
    void prio(){target.priority=5;}
};
int main(){
    {Fixture f;f.bot.tank=true;f.bot.victim=nullptr;f.target.combat=true;f.target.partyEngaged=true;
     f.target.priority=3;f.target.ignore=targetpolicy::ToStorage(targetpolicy::IgnoreMode::Flee);
     check(f.count(false,true)==1,"tank discovery includes engaged neutral Midnight with flee-only mask");
     check(f.count()==1,"ordinary combat count includes party-engaged neutral");
     check(f.pick()==&f.target,"tank can select engaged neutral without skull or prio5");
     check(CountHostilesNearBeforeParty(&f.bot.playerAI,&f.bot,60,nullptr,true)==0,
           "pre-fix discovery loses engaged neutral tank target");
     check(SelectBeforePartyDiscovery(&f.bot.playerAI,&f.bot)==nullptr,
           "pre-fix discovery blocks engaged neutral selection");
     check(SelectBeforePartyRecheck(&f.bot.playerAI,&f.bot)==nullptr,
           "pre-fix recheck blocks engaged neutral selection");}
    {Fixture f;f.target.combat=true;f.target.partyEngaged=true;f.target.priority=3;
     check(f.pick()==&f.target,"DPS can select party-engaged neutral priority target");
     check(SelectCandidate(&f.bot.playerAI,&f.bot,true)==nullptr,"engagement does not invent explicit focus order");}
    {Fixture f;f.bot.victim=nullptr;f.target.combat=true;f.target.partyEngaged=true;
     check(f.pick()==&f.target,"unranked party-engaged neutral can be reacquired");}
    {Fixture f;f.target.combat=true;f.target.freeAttack=true;f.target.priority=3;
     check(f.count()==0,"unrelated neutral combat stays outside party discovery");
     check(f.pick()==nullptr,"unrelated neutral combat cannot preempt");}
    {Fixture f;f.target.combat=true;f.target.partyEngaged=true;f.target.priority=3;f.target.attackable=false;
     check(f.count()==0,"engaged neutral still requires CanAttack");check(f.pick()==nullptr,"unattackable engaged neutral rejected");}
    {Fixture f;f.target.combat=true;f.target.partyEngaged=true;f.target.priority=3;f.target.friendly=true;
     check(f.count()==0,"friendly engaged unit rejected");}
    {Fixture f;f.bot.tank=true;f.target.combat=true;f.target.partyEngaged=true;f.target.priority=3;
     f.target.ignore=targetpolicy::ToStorage(targetpolicy::IgnoreMode::Tank);
     check(f.pick()==nullptr,"engaged neutral respects tank ignore mask");}
    {Fixture f;f.target.combat=true;f.target.partyEngaged=true;f.target.priority=3;
     f.target.ignore=targetpolicy::ToStorage(targetpolicy::IgnoreMode::Dps);
     check(f.pick()==nullptr,"engaged neutral respects DPS ignore mask");}
    {Fixture f;f.target.combat=true;f.target.partyEngaged=true;f.target.priority=3;f.target.protectedControl=true;
     check(f.pick()==nullptr,"engaged neutral respects control protection");}
    {Fixture f;f.target.combat=true;f.target.partyEngaged=true;f.target.priority=3;f.target.threatHold=true;
     check(f.pick()==nullptr,"engaged neutral respects threat waiting");}
    {Fixture f;f.skull();check(f.pick()==&f.target,"neutral player skull selected");
     check(f.count()==0,"default AOE excludes neutral skull");
     check(SelectOldDiscovery(&f.bot.playerAI,&f.bot)==nullptr,"old discovery blocks neutral skull");
     check(SelectOldRecheck(&f.bot.playerAI,&f.bot)==nullptr,"old recheck blocks neutral skull");}
    {Fixture f;f.prio();check(f.pick()==&f.target,"neutral manual prio5 selected");
     check(f.count()==0,"default AOE excludes neutral prio5");
     check(SelectOldDiscovery(&f.bot.playerAI,&f.bot)==nullptr,"old discovery blocks neutral prio5");
     check(SelectOldRecheck(&f.bot.playerAI,&f.bot)==nullptr,"old recheck blocks neutral prio5");}
    {Fixture f;f.target.hostile=true;f.prio();check(f.pick()==&f.target,"hostile priority selection preserved");
     check(f.count()==1,"default AOE counts hostile");
     check(SelectOldDiscovery(&f.bot.playerAI,&f.bot)==&f.target,"old discovery hostile control");
     check(SelectOldRecheck(&f.bot.playerAI,&f.bot)==&f.target,"old recheck hostile control");}
    {Fixture f;f.skull();f.target.flags=UNIT_FLAG_UNINTERACTIBLE;check(f.pick()==nullptr,"inactive crystal stays unattackable");}
    {Fixture f;f.prio();f.target.flags=UNIT_FLAG_NOT_ATTACKABLE_1;check(f.pick()==nullptr,"nonattackable stays rejected");}
    {Fixture f;f.prio();f.target.flags=UNIT_FLAG_UNTARGETABLE;check(f.pick()==nullptr,"untargetable stays rejected");}
    {Fixture f;f.prio();f.bot.combat=false;check(f.pick()==nullptr,"out of combat no priority preempt");}
    {Fixture f;f.skull();f.bot.combat=false;check(f.pick()==nullptr,"out of combat no skull preempt");}
    {Fixture f;f.prio();f.target.ignore=targetpolicy::ToStorage(targetpolicy::IgnoreMode::Dps);
     check(f.count(true)==1,"role gate remains after focus discovery");check(f.pick()==nullptr,"DPS role denial preserved");}
    {Fixture f;f.prio();f.target.ignore=targetpolicy::ToStorage(targetpolicy::IgnoreMode::All);check(f.pick()==nullptr,"all role denial preserved");}
    {Fixture f;f.target.freeAttack=true;check(f.pick()==nullptr,"neutral without order rejected");}
    {Fixture f;f.target.freeAttack=true;f.skull();f.bot.group.playerSet=false;check(f.pick()==nullptr,"automatic skull is not explicit neutral order");}
    {Fixture f;f.skull();f.target.friendly=true;check(f.pick()==nullptr,"friendly skull rejected");}
    {Fixture f;f.prio();f.target.manager.evade=true;check(f.pick()==nullptr,"evading prio5 rejected");}
    {Fixture f;f.prio();f.target.alive=false;check(f.pick()==nullptr,"dead prio5 rejected");}
    {Fixture f;f.prio();f.target.world=false;check(f.pick()==nullptr,"out of world prio5 rejected");}
    {Fixture f;f.prio();f.target.map=530;check(f.pick()==nullptr,"different map prio5 rejected");}
    {Fixture f;f.prio();f.target.distance=61;check(f.pick()==nullptr,"discovery range remains sixty");}
    {Fixture f;f.prio();f.target.attackable=false;check(f.pick()==nullptr,"CanAttack denial preserved");}
    {Fixture f;f.prio();f.target.ai.react=1;check(f.pick()==nullptr,"idle aggressive prio5 cannot start pull");}
    {Fixture f;f.skull();f.target.ai.react=1;check(f.pick()==nullptr,"idle aggressive skull cannot start pull");}
    {Fixture f;f.prio();f.target.ai.react=1;f.target.ignore=8;check(f.pick()==&f.target,"combat mask explicitly admits idle mechanic");}
    {Fixture f;f.prio();f.target.ai.react=1;f.target.canEnter=false;check(f.pick()==&f.target,"noncombat mechanic focus remains legal");}
    {Fixture f;f.prio();f.target.focusAllowed=false;check(f.pick()==nullptr,"encounter focus restriction preserved");}
    {Fixture f;f.prio();f.target.immune=true;check(f.pick()==nullptr,"damage immunity answer still rejects");}
    {Fixture f;f.prio();f.target.protectedControl=true;check(f.pick()==nullptr,"control protection answer still rejects");}
    {Fixture f;f.prio();f.target.threatHold=true;check(f.pick()==nullptr,"threat hold answer still rejects");}
    {Fixture f;f.skull();f.current.priority=5;check(f.pick()==&f.target,"skull precedes automatic priority five");}
    {Fixture f;f.skull();f.prio();f.current.priority=5;check(f.pick()==&f.target,"equal tier skull wins");}
    {Fixture f;f.prio();f.current.priority=5;check(f.pick()==nullptr,"equal tier automatic target stays stable");}
    {Fixture f;f.prio();f.target.ignore=29;f.target.ai.react=1;
     check(SelectCandidate(&f.bot.playerAI,&f.bot,true)==&f.target,"totem prio5 and ignore29 selected during encounter focus");
     check(targetpolicy::IgnoresFlee(PossibleAttackTargetsValue::IgnoreModeOf(&f.target)),"totem mask suppresses automatic flee");
     check(targetpolicy::IgnoresThreat(PossibleAttackTargetsValue::IgnoreModeOf(&f.target)),"totem mask suppresses threat waiting");
     f.bot.tank=true;check(SelectCandidate(&f.bot.playerAI,&f.bot,true)==nullptr,"totem mask excludes tank pickup");}
    {Fixture f;f.target.hostile=true;f.target.combat=true;f.target.partyEngaged=true;f.target.priority=3;
     check(SelectCandidate(&f.bot.playerAI,&f.bot,true)==nullptr,"encounter preempt leaves ordinary helper queue in charge");
     check(f.pick()==&f.target,"ordinary combat preemption retains nonordered priority");}
    {Fixture f;f.skull();check(f.count(true,true)==0,"engagedOnly filter still applies");
     f.target.combat=true;check(f.count(true,true)==1,"engaged ordered neutral admitted when requested");}
    {Player bot,enemy;bot.arena=enemy.arena=true;enemy.friendly=true;enemy.bgTeam=1;
     check(!PossibleTargetsValue::IsFriendly(&enemy,&bot),"TBC enemy arena team friendship override retained");
     enemy.bgTeam=0;check(PossibleTargetsValue::IsFriendly(&enemy,&bot),"TBC same arena team remains friendly");}
    std::cout<<"PASS "<<checks<<" extracted production checks (4 old-order negatives; 3 pre-fix engagement negatives; 2 hostile controls)\n";
}
'''


def generate(module):
    fsm = (module / 'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8-sig')
    focus = (module / 'playerbot/strategy/values/PossibleAttackTargetsValue.cpp').read_text(encoding='utf-8-sig')
    possible = (module / 'playerbot/strategy/values/PossibleTargetsValue.cpp').read_text(encoding='utf-8-sig')
    preempt = block(fsm, '    static bool TryPriorityPreempt(')
    count = block(fsm, '    int CountHostilesNear(')
    signature = count[:count.index('{')]
    if not re.search(r'bool includeOrderedFocus\s*=\s*false', signature):
        raise ValueError('Ordinary discovery must default includeOrderedFocus=false')
    opt_ins = re.findall(r'CountHostilesNear\([^\n;]*,\s*false,\s*true\s*\);', fsm)
    single = block(fsm, '    static Unit* SelectSingleDamageTarget(')
    if len(opt_ins) != 2 or not all(call in preempt or call in single for call in opt_ins):
        raise ValueError('Only priority preemption and the single-target layer may discover ordered neutrals')
    tail = count[count.index('        int n = 0;'):count.rfind('}')]
    party_filter = '                && !partypos::EngagedByParty(bot, u)\n'
    recheck = ('!sServerFacade.IsHostileTo(bot, u)\n' + party_filter
               + '                && !PossibleAttackTargetsValue::IsOrderedFocus(u, bot)')
    discovery = ('!sServerFacade.IsHostileTo(bot, u)\n'
                 + party_filter
                 + '                && !(includeOrderedFocus && PossibleAttackTargetsValue::IsOrderedFocus(u, bot))')
    if tail.count(discovery) != 1 or preempt.count(recheck) != 1:
        raise ValueError('Expected exactly one ordered-neutral filter at each production stage')
    scan = '''
        (void)ai;
        std::vector<Unit*> list;
        // Stub shared world scan; production PossibleTargetsValue filters every unit.
        for (Unit* unit : world)
            if (PossibleTargetsValue::IsValid(unit,bot,false)) list.push_back(unit);
        std::set<ObjectGuid> scenario;
    '''
    discovery_fn = signature + '{\n' + scan + tail + '}\n'
    old_discovery = discovery_fn.replace('CountHostilesNear(', 'CountHostilesNearOld(', 1).replace(
        discovery, '!sServerFacade.IsHostileTo(bot, u)').replace('(void)ai;', '(void)ai; (void)includeOrderedFocus;')
    before_party_discovery = discovery_fn.replace('CountHostilesNear(', 'CountHostilesNearBeforeParty(', 1).replace(
        party_filter, '')
    candidate_start = preempt.index('        std::vector<Unit*> cands;')
    candidate_loop = block(preempt, '        for (Unit* u : cands)')
    candidate_end = preempt.index(candidate_loop) + len(candidate_loop)
    candidate_body = preempt[candidate_start:candidate_end]
    prefix = '''
        BotMem mem;
        if(!PreemptCombatGate(bot,&mem))return nullptr;
        float const kScanRange=60;
        Unit* victim=bot->GetVictim();
        if(victim&&!victim->IsAlive())victim=nullptr;
    '''
    selection = ('Unit* SelectCandidate(PlayerbotAI* ai,Player* bot,bool orderedOnly=false){\n' + prefix
                 # Full preemption uses pickTier after this extracted discovery/selection scope.
                 + candidate_body + '\n(void)pickTier;\nreturn pick;\n}\n')
    old_selection_scan = selection.replace('SelectCandidate(', 'SelectOldDiscovery(', 1).replace(
        'CountHostilesNear(', 'CountHostilesNearOld(')
    old_selection_recheck = selection.replace('SelectCandidate(', 'SelectOldRecheck(', 1).replace(
        recheck, '!sServerFacade.IsHostileTo(bot, u)')
    before_party_selection_scan = selection.replace('SelectCandidate(', 'SelectBeforePartyDiscovery(', 1).replace(
        'CountHostilesNear(', 'CountHostilesNearBeforeParty(')
    before_party_selection_recheck = selection.replace('SelectCandidate(', 'SelectBeforePartyRecheck(', 1).replace(
        recheck, recheck.replace(party_filter, ''))
    functions = ['AllowsIdleTarget', 'IsFocusEligible', 'IsSkullMarked', 'IsPlayerSkullMarked', 'IsOrderedFocus']
    focus_functions = '\n\n'.join(block(focus, 'bool PossibleAttackTargetsValue::' + name + '(') for name in functions)
    focus_functions += '\n\n' + block(focus, 'int PossibleAttackTargetsValue::CompareFocusPriority(')
    possible_functions = '\n\n'.join(block(possible, 'bool PossibleTargetsValue::' + name + '(')
                                      for name in ['IsFriendly', 'IsAttackable', 'IsValid'])
    combat_gate = block(preempt, '        if (!bot->IsInCombat())')
    return (FIXTURE.replace('// ACTUAL_FOCUS_FUNCTIONS', focus_functions)
            .replace('// ACTUAL_POSSIBLE_FUNCTIONS', possible_functions)
            .replace('// ACTUAL_COMBAT_GATE', combat_gate)
            .replace('// ACTUAL_DISCOVERY', discovery_fn)
            .replace('// OLD_DISCOVERY\n', old_discovery)
            .replace('// BEFORE_PARTY_DISCOVERY\n', before_party_discovery)
            .replace('// ACTUAL_SELECTION', selection)
            .replace('// OLD_DISCOVERY_SELECTION', old_selection_scan)
            .replace('// OLD_RECHECK_SELECTION', old_selection_recheck)
            .replace('// BEFORE_PARTY_DISCOVERY_SELECTION', before_party_selection_scan)
            .replace('// BEFORE_PARTY_RECHECK_SELECTION', before_party_selection_recheck))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    fixture = generate(module)
    print('PASS 2 production wiring checks (default off; one priority-only opt-in)')
    with tempfile.TemporaryDirectory(prefix='neutral-ordered-focus-') as temporary:
        output = args.output_dir or Path(temporary)
        output.mkdir(parents=True, exist_ok=True)
        cpp, binary = output / 'actual.cpp', output / 'NeutralOrderedFocusTest'
        cpp.write_text(fixture, encoding='utf-8')
        built = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                                '-Wno-unused-variable', '-O1', '-g', '-fsanitize=address,undefined',
                                '-fno-pie', '-no-pie', '-I', str(module), str(cpp), '-o', str(binary)],
                               text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=60)
        (output / 'compile.log').write_text(built.stdout, encoding='utf-8')
        if built.returncode:
            print(built.stdout, end='')
            return built.returncode
        run = subprocess.run([str(binary)], text=True, stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT, timeout=20)
        (output / 'results.txt').write_text(run.stdout, encoding='utf-8')
        print(run.stdout, end='')
        return run.returncode


if __name__ == '__main__':
    raise SystemExit(main())
