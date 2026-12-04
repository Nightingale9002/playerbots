#!/usr/bin/env python3
"""Exercise production opener choice, summon cleanup and explicit movement priority."""
from pathlib import Path
import argparse
import subprocess
import tempfile


def extract(text, signature):
    start = text.index(signature)
    end = text.index('{', start) + 1
    depth = 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    core = root.parents[1] / 'game'
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='manual-pull-orders-'))
    out.mkdir(parents=True, exist_ok=True)
    strategy = (root / 'playerbot/strategy/generic/PullStrategy.cpp').read_text(encoding='utf-8-sig')
    fsm = (root / 'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8-sig')
    actions = (root / 'playerbot/strategy/actions/PullActions.cpp').read_text(encoding='utf-8-sig')
    summon = (root / 'playerbot/strategy/actions/UseMeetingStoneAction.cpp').read_text(encoding='utf-8-sig')
    ai_source = (root / 'playerbot/PlayerbotAI.cpp').read_text(encoding='utf-8-sig')
    shortcut = (root / 'playerbot/strategy/actions/ChatShortcutActions.cpp').read_text(encoding='utf-8-sig')
    policy = (root / 'playerbot/EncounterSpreadPolicy.h').read_text(encoding='utf-8-sig')
    assert '555u, 18667u' not in policy
    assert 'MovementOwner::ManualPull' in extract(actions, 'bool ReachPullAction::Execute(')
    assert 'MovementOwner::ManualPull' in extract(actions, 'bool PullAction::Execute(')
    assert 'StopOwnedBotMovement(MovementOwner::ManualPull)' in extract(actions, 'bool PullEndAction::Execute(')
    assert 'dpsfsm::CancelCombatPush(ai);' in extract(strategy, 'void PullStrategy::ClearManualPull(')
    assert 'openingSpell = GetPullActionName();' in extract(strategy, 'void PullStrategy::RequestPull(')
    assert 'MovementOwner::Opening' not in extract(fsm, 'static bool TickCombatPush(')
    tick = fsm[fsm.index('static bool TickInner(PlayerbotAI* ai)'):]
    marker = '!playerPullMovement && (!mechanic.ownsPosition'
    assert tick.index('playerPullMovement && TickPlayerPullback(ai)') < tick.index(marker)
    assert marker in tick
    survival = fsm[fsm.index('bool TickSurvival(PlayerbotAI* ai)'):]
    assert survival.index('if (PlayerPullMovement(ai))') < survival.index('TickSurvivalInstants(ai')
    assert 'PrepareSummon(p, requesterGuid);' in summon
    assert 'RESET_AI_VALUE(GuidPosition,"summon follow target");' in extract(ai_source, 'void PlayerbotAI::Reset(bool full)')
    assert 'GetValue<GuidPosition>("summon follow target")->Reset();' in extract(shortcut, 'bool FollowChatShortcutAction::Execute(')
    follow = extract(ai_source, 'Unit* PlayerbotAI::GetFollowTarget()')
    follow = follow[follow.index('    GuidPosition summonTarget'):follow.index('    GuidPosition manualTarget')]
    fixture = r'''
#include <cstdint>
#include <iostream>
#include <map>
#include <string>
#include <type_traits>
#include "MotionGenerators/MovementOwnership.h"
using uint32=uint32_t;
using ObjectGuid=int;
constexpr int DIST_CALC_NONE=0;
enum {CLASS_WARRIOR=1,CLASS_PALADIN=2,CLASS_SHAMAN=7,CLASS_DRUID=11,
CREATURE_TYPE_HUMANOID=7,CREATURE_TYPE_UNDEAD=6,CREATURE_TYPE_DEMON=3,POWER_MANA=0,
FORM_NONE=0,FORM_BATTLESTANCE=1,FORM_BEAR=5,FORM_DIREBEAR=8};
using ShapeshiftForm=int;
struct SpellEntry {int cost=100;};
struct Unit {int guid=2,type=CREATURE_TYPE_DEMON; int GetObjectGuid(){return guid;}
 int GetCreatureType(){return type;}};
struct Player;
struct GuidPosition {Player* player=nullptr; GuidPosition()=default; explicit GuidPosition(Player* p):player(p){}
 bool IsPlayer(){return player!=nullptr;} bool operator!=(int guid); Player* GetPlayer(){return player;}};
struct Context {
 template<class T> struct Value {T value{}; T Get(){if constexpr(std::is_same_v<T,uint32>)return 1;else return value;}
 void Set(T v){value=v;} void Reset(){value=T{};}};
 template<class T> Value<T>* GetValue(char const* name,char const* =nullptr){static std::map<std::string,Value<T>> v;return &v[name];}
};
using uint8=uint8_t;
struct PlayerbotAI;
struct MotionMaster {
 MovementOwnership ownership;bool moving=true;int holds=0;
 bool OwnsBotMovement(MovementOwner owner){return ownership.Owns(owner);}
 void HoldBotPosition(MovementOwner owner){if(ownership.MaySubmit(owner)){++holds;moving=false;ownership.InvalidateMotion();ownership.Reserve(owner);}}
 void ReserveBotMovement(MovementOwner owner){ownership.Reserve(owner);}
};
struct Player : Unit {
 int cls=CLASS_PALADIN,power=1000,form=FORM_NONE,repairs=0,totems=4,unsummons=0;
 bool ready=true,combat=false,real=false,tank=true,taxi=false,casting=true,petAttacking=true;
 PlayerbotAI* ai=nullptr;MotionMaster motion;
 int getClass(){return cls;} int GetPower(int){return power;} bool IsSpellReady(uint32){return ready;}
 int GetShapeshiftForm(){return form;} bool IsInCombat(){return combat;}
 float GetDistance(Unit*){return 20;} float GetDistance(Unit*,bool,int){return 20;} bool HasAura(int){return false;}
 bool isRealPlayer(){return real;} void UnsummonAllTotems(){++unsummons;totems=0;}
 void DurabilityRepairAll(bool,float,bool){++repairs;} PlayerbotAI* GetPlayerbotAI(){return ai;}
 void CombatStopWithPets(bool){combat=false;casting=false;petAttacking=false;}
 bool IsTaxiFlying(){return taxi;}void TaxiFlightInterrupt(){taxi=false;}
 MotionMaster* GetMotionMaster(){return &motion;}
};
bool GuidPosition::operator!=(int guid){return player && player->guid!=guid;}
struct PlayerbotAI {
 Player bot; Unit* target=nullptr; Player* leader=nullptr;bool knows=true,seal=false,follow=false,pendingPull=true;
 int resets=0,cancelFollow=0;Context ctx;
 Player* GetBot(){return &bot;} bool IsTank(Player* p){return p->tank;}
 bool HasSpell(char const*){return knows;} bool CanCastSpell(char const*,Unit*,int,void*,bool){return true;}
 bool GetSpellRange(std::string,float* mx,float* mn,Unit*){*mx=30;*mn=10;return true;}
 bool HasStrategy(char const*,int){return false;} Unit* GetUnit(int){return target;}
 Context* GetAiObjectContext(){return &ctx;}
 template<class... T> bool HasAnyAuraOf(T...){return seal;}
 void Reset(bool){++resets;pendingPull=false;bot.motion.moving=false;bot.motion.ownership.Reset();
 ctx.GetValue<GuidPosition>("summon follow target")->Reset();}
 void CancelPlayerPullFollow(){++cancelFollow;}
};
namespace ai {}
namespace ai::combatmovement {struct State{int manualPullbackUntil=0;}state;State& StateOf(Player*){return state;}}
struct Accessor {std::map<int,Player*> players;Player* FindPlayer(int id){return players[id];}}sObjectAccessor;
struct Event {Event(char const*,char const*,Player*){}};
struct FollowChatShortcutAction {PlayerbotAI* ai;explicit FollowChatShortcutAction(PlayerbotAI* p):ai(p){}
 bool Execute(Event&){ai->follow=true;ai->ctx.GetValue<GuidPosition>("summon follow target")->Reset();return true;}};
namespace BotState {constexpr int BOT_STATE_COMBAT=1;}
struct Spell {static int CalculatePowerCost(SpellEntry const* spell,Player*){return spell->cost;}};
struct Facade {SpellEntry spell; SpellEntry const* LookupSpellInfo(uint32 id){return id?&spell:nullptr;}} sServerFacade;
struct PullStrategy {
 enum class OpeningMode {Automatic,Ranged,Push};
 PlayerbotAI* ai; OpeningMode openingMode=OpeningMode::Ranged;
 std::string pullActionName="avenger's shield",preActionName,openingSpell;
 int manualPullTarget=0,openingSpellTarget=0;
 Unit* GetTarget()const{return ai->target;} bool IsCloseBossPull()const{return false;}
 std::string GetPullActionName()const; std::string GetPreActionName()const;
 std::string GetSpellName() const { return pullActionName; }
 bool UsesMeleeFallback(Unit*) const;
};
// INSERT_ACTION
// INSERT_PRE
// INSERT_SUMMON
// INSERT_RESERVE
Unit* FollowTarget(PlayerbotAI* ai){auto* aiObjectContext=ai->GetAiObjectContext();auto* bot=ai->GetBot();
// INSERT_FOLLOW
return ai->leader;
}
int checks=0;
void check(bool ok,char const* message){++checks;if(!ok){std::cerr<<"FAIL "<<message<<'\n';std::exit(1);}}
int main(){
 PlayerbotAI ai;Unit target;ai.target=&target;PullStrategy pull{&ai};
 check(pull.GetPullActionName()=="exorcism","demon uses exorcism before shield");
 target.type=CREATURE_TYPE_UNDEAD;check(pull.GetPullActionName()=="exorcism","undead uses exorcism");
 target.type=CREATURE_TYPE_HUMANOID;check(pull.GetPullActionName()=="avenger's shield","humanoid falls back");
 target.type=CREATURE_TYPE_DEMON;ai.knows=false;check(pull.GetPullActionName()=="avenger's shield","unknown falls back");
 ai.knows=true;ai.bot.ready=false;check(pull.GetPullActionName()=="avenger's shield","cooldown falls back");
 ai.bot.ready=true;ai.bot.power=99;check(pull.GetPullActionName()=="avenger's shield","mana falls back");
 ai.bot.power=100;check(pull.GetPullActionName()=="exorcism","exact mana is sufficient");
 ai.bot.tank=false;check(pull.GetPullActionName()=="avenger's shield","healer retains opener");
 ai.bot.tank=true;pull.preActionName="seal of righteousness";
 check(pull.GetPreActionName().empty(),"exorcism requires no judgement seal");
 pull.openingSpell="exorcism";pull.openingSpellTarget=target.guid;ai.bot.ready=false;
 check(pull.GetPullActionName()=="exorcism","emission retains spell after cooldown starts");
 target.guid=3;check(pull.GetPullActionName()=="avenger's shield","old target does not retain spell");
 pull.openingMode=PullStrategy::OpeningMode::Push;
 check(pull.GetPullActionName()=="judgement","push retains close opener");
 Player sender,leader;sender.guid=55;leader.guid=66;ai.leader=&leader;ai.bot.ai=&ai;
 sObjectAccessor.players[sender.guid]=&sender;ai.bot.cls=CLASS_SHAMAN;ai.bot.taxi=true;
 PrepareSummon(&ai.bot,sender.guid);
 check(ai.bot.totems==0&&ai.bot.unsummons==1,"summon clears all shaman totems");
 check(!ai.bot.casting&&!ai.bot.petAttacking&&!ai.bot.combat,"summon cancels casting and combat with pets");
 check(!ai.pendingPull&&!ai.bot.motion.moving&&ai.resets==1,"summon resets pending pull and motion");
 check(!ai.bot.taxi&&ai.cancelFollow==1,"summon cancels taxi and old pull-follow");
 check(ai.follow&&FollowTarget(&ai)==&sender,"summon follows sender before group leader");
 ai.ctx.GetValue<GuidPosition>("summon follow target")->Reset();
 check(FollowTarget(&ai)==&leader,"normal follow restores group leader after override reset");
 ai.bot.cls=CLASS_PALADIN;PrepareSummon(&ai.bot,sender.guid);check(ai.bot.unsummons==1,"other classes untouched");
 ai.bot.cls=CLASS_SHAMAN;ai.bot.real=true;int resets=ai.resets;PrepareSummon(&ai.bot,sender.guid);
 check(ai.bot.unsummons==1,"summon never alters real player's totems");
 check(ai.resets==resets,"summon never resets real player actions");
 ai.bot.motion.ownership.Commit(MovementOwner::Formation);ai.bot.motion.moving=true;
 ReservePlayerPullMovement(&ai.bot);
 check(!ai.bot.motion.moving&&ai.bot.motion.holds==1,"manual order cancels running automatic route");
 ai.bot.motion.ownership.Commit(MovementOwner::ManualPull);ai.bot.motion.moving=true;
 ReservePlayerPullMovement(&ai.bot);
 check(ai.bot.motion.moving&&ai.bot.motion.holds==1,"manual route continues without relaunch");
 for(auto automatic:{MovementOwner::Combat,MovementOwner::Stay,MovementOwner::Opening,
 MovementOwner::Pullback,MovementOwner::Formation,MovementOwner::Seat,MovementOwner::Mechanic,
 MovementOwner::Reaction,MovementOwner::TrackedCone,MovementOwner::CastAvoidance,
 MovementOwner::AuraSeparation,MovementOwner::Escape,MovementOwner::MeleeEscape}){
   MovementOwnership m;m.Commit(automatic);check(m.Reserve(MovementOwner::ManualPull),"manual pull preempts automatic");
   check(!m.MaySubmit(automatic),"automatic cannot overwrite manual pull");
   m.Release(MovementOwner::ManualPull);check(m.MaySubmit(automatic),"release restores automatic");
   m.Reset();m.Commit(automatic);check(m.Reserve(MovementOwner::ManualPullback),"manual pullback preempts automatic");
 }
 MovementOwnership m;m.Commit(MovementOwner::ManualPull);
 check(m.MaySubmit(MovementOwner::Native),"native control remains authoritative");
 std::cout<<checks<<" checks passed\n";
}
'''
    fixture = fixture.replace('// INSERT_ACTION', extract(strategy, 'std::string PullStrategy::GetPullActionName() const'))
    fixture = fixture.replace('// INSERT_PRE', extract(strategy, 'bool PullStrategy::UsesMeleeFallback(') + '\n'
        + extract(strategy, 'std::string PullStrategy::GetPreActionName() const'))
    fixture = fixture.replace('// INSERT_SUMMON', extract(summon, 'void PrepareSummon('))
    fixture = fixture.replace('// INSERT_RESERVE', extract(fsm, 'static void ReservePlayerPullMovement('))
    fixture = fixture.replace('// INSERT_FOLLOW', follow)
    cpp = out / 'generated.cpp'
    cpp.write_text(fixture, encoding='utf-8')
    build = subprocess.run(['g++', '-std=c++17', '-DMANGOSBOT_ONE', '-Wall', '-Wextra', '-Werror',
                            '-Wno-missing-field-initializers', '-g', '-O1', '-fsanitize=address,undefined',
                            '-fno-pie', '-no-pie', '-I', str(core), str(cpp), '-o', str(out / 'test')],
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
