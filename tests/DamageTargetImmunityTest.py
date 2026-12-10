#!/usr/bin/env python3
"""Compile real damage admission/selection against explicit world and aura stubs.

Run in local WSL. This verifies production functions and call-site wiring, not
real DBC, spell execution, creature perception, or gameplay.
"""
import argparse
from pathlib import Path
import subprocess
import tempfile


def block(source, marker):
    start = source.index(marker)
    opening = source.index('{', start)
    depth, end = 1, opening + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-root', type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--check-fsm', action='store_true', help='also require FSM retention/priority integration')
    args = parser.parse_args()
    root = args.source_root.resolve()
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='damage-target-immunity-'))
    output.mkdir(parents=True, exist_ok=True)
    read = lambda path: (root / path).read_text(encoding='utf-8-sig')
    possible = read('playerbot/strategy/values/PossibleAttackTargetsValue.cpp')
    dps = read('playerbot/strategy/values/DpsTargetValue.cpp')
    least = read('playerbot/strategy/values/LeastHpTargetValue.h')
    attack = block(read('playerbot/strategy/actions/AttackAction.cpp'), 'bool AttackAction::Attack(')
    core = root.parents[1] / 'game'
    unit = (core / 'Entities/Unit.cpp').read_text(encoding='utf-8-sig')
    creature = (core / 'Entities/Creature.cpp').read_text(encoding='utf-8-sig')

    # Structural checks cover the actual entry points that are too broad to stub.
    assert 'AllowsDamageTarget(target, bot)' in attack
    assert attack.index('AllowsDamageTarget(target, bot)') < attack.index('SetSelectionGuid(')
    assert 'AllowsDamageTarget(target, player)' in block(possible, 'bool PossibleAttackTargetsValue::IsValid(')
    allows = block(possible, 'bool PossibleAttackTargetsValue::AllowsTarget(')
    control = block(possible, 'bool PossibleAttackTargetsValue::IsControlEligible(')
    assert 'AllowsDamageTarget' not in allows and 'IsImmuneToDamage' not in allows
    assert 'AllowsDamageTarget' not in control and 'IsImmuneToDamage' not in control
    if args.check_fsm:
        fsm = read('playerbot/strategy/DpsFsm.cpp')
        priority = block(fsm, 'Unit* ActivePriorityTarget(')
        assert 'AllowsDamageTarget(target, bot)' in priority
        assert fsm.count('!PossibleAttackTargetsValue::AllowsDamageTarget(victim, bot)') >= 2
        assert '!PossibleAttackTargetsValue::AllowsDamageTarget(bot->GetVictim(), bot)' in fsm

    fixture = r'''
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <list>
#include <map>
#include <vector>
using uint32=uint32_t;using int32=int32_t;using uint8=uint8_t;
using ObjectGuid=uint32;
constexpr int TYPEID_UNIT=1,TYPEID_PLAYER=2;
enum class BotState {BOT_STATE_COMBAT};
constexpr int MECHANIC_BANISH=18,MECHANIC_INVULNERABILITY=25,MECHANIC_IMMUNE_SHIELD=29;
constexpr uint32 SPELL_SCHOOL_NORMAL=0,MAX_SPELL_SCHOOL=7,NPC_HATCHLING=99;
enum SpellSchoolMask {SPELL_SCHOOL_MASK_ALL=127};
constexpr int IMMUNITY_SCHOOL=0,IMMUNITY_DAMAGE=1;
struct SpellEntry {uint32 Mechanic=0,mechanics=0;};
uint32 GetAllSpellMechanicMask(SpellEntry const* spell){return spell->mechanics;}
struct SpellAuraHolder {SpellEntry const* info=nullptr;bool positive=false;
 SpellEntry const* GetSpellProto()const{return info;}bool IsPositive()const{return positive;}};
struct SpellImmune {uint32 type=0;};using SpellImmuneList=std::vector<SpellImmune>;
struct Player;struct PlayerbotAI;
struct CombatManager {bool evade=false;bool IsInEvadeMode(){return evade;}};
struct Unit {
 virtual ~Unit()=default;
 int type=TYPEID_UNIT,rank=3,map=585;uint32 guid=1,entry=24697;
 bool alive=true,world=true,attackable=true,allowed=true,charmed=false,team=false;
 bool skull=false,cc=false,marked=false,melee=true,hasCharmer=false;
 float distance=5,health=100;
 CombatManager combat;SpellImmuneList m_spellImmune[2];
 std::map<uint32,SpellAuraHolder*> auras;
 virtual bool IsImmuneToDamage(SpellSchoolMask);
 bool IsCreature(){return type==TYPEID_UNIT;}bool IsPlayer(){return type==TYPEID_PLAYER;}
 bool IsInTeam(Player*,bool){return team;}
 auto const& GetSpellAuraHolderMap(){return auras;}
 bool IsAlive(){return alive;}bool IsInWorld(){return world;}
 bool IsInMap(Unit* other){return map==other->map;}
 int GetTypeId(){return type;}uint32 GetEntry(){return entry;}ObjectGuid GetObjectGuid(){return guid;}
 uint32 GetMapId(){return uint32(map);}
 CombatManager& GetCombatManager(){return combat;}bool HasCharmer(){return hasCharmer;}
 float GetHealth(){return health;}
};
struct CreatureInfo {uint32 SchoolImmuneMask=0;};
struct Creature:Unit {CreatureInfo info;bool critter=false;
 CreatureInfo* GetCreatureInfo(){return &info;}bool IsCritter(){return critter;}
 bool IsImmuneToDamage(SpellSchoolMask)override;
};
struct GroupReference {Player* player=nullptr;GroupReference* following=nullptr;
 Player* getSource(){return player;}GroupReference* next(){return following;}};
struct Group {GroupReference* first=nullptr;GroupReference* GetFirstMember(){return first;}};
struct Player:Unit {PlayerbotAI* ai=nullptr;Unit* victim=nullptr;Group* group=nullptr;bool tank=false;
 Player(){type=TYPEID_PLAYER;guid=200;}
 PlayerbotAI* GetPlayerbotAI(){return ai;}Group* GetGroup(){return group;}Unit* GetVictim(){return victim;}
 bool CanAttack(Unit* u){return u->attackable;}bool IsInGroup(Player* p){return p!=this&&group&&group==p->group;}
 bool IsWithinDistInMap(Unit* u,float range){return IsInMap(u)&&u->distance<=range;}
 float GetDistance(Unit* u,bool,int){return u->distance;}
};
constexpr int DIST_CALC_COMBAT_REACH=0;
struct ThreatManager {float threat=20;float getThreat(Player*){return threat;}};
struct PlayerbotAI {Player* bot;ObjectGuid mark=0;std::vector<Unit*> attackers;
 Player* GetBot(){return bot;}static bool IsTank(Player* p){return p->tank;}
 bool HasStrategy(char const*,BotState){return false;}
 bool IsMelee(Player* player){return player->melee;}
 Unit* GetUnit(ObjectGuid guid){for(Unit* u:attackers)if(u->guid==guid)return u;return nullptr;}
};
struct Facade {bool IsCharmed(Unit* u){return u->charmed;}}sServerFacade;
struct Config {bool skipCritters=true;}sPlayerbotAIConfig;
struct PullStrategy {static PullStrategy* Get(PlayerbotAI*){return nullptr;}
 bool IsManualPullTarget(Unit*){return false;}};
namespace targetpolicy {bool IgnoresAll(int ignore){return ignore!=0;}
 // This immunity fixture has no configured control opt-out; IgnoreCc tests use the real policy.
 bool IgnoresControl(int){return false;}}
namespace kaelthas {bool MayFocusPhoenix(Player*,Unit*){return true;}}
// No Nightbane assignment or Maulgar role restriction is present in this immunity fixture.
namespace nightbane {bool Handles(Player*,Unit*){return false;}}
namespace maulgartarget {bool Allows(uint32,uint32,bool,bool){return true;}}
namespace akilzon {bool GauntletDamageHeld(Player*,Unit*){return false;}
 int GauntletDamagePriority(Player*,Unit*){return -1;}
 // This damage-immunity fixture has no encounter wave/stage order.
 int GauntletDamageOrder(Player*,Unit*){return 0;}}
namespace janalai {bool IsHatcher(Unit*){return false;}bool ActiveInstance(Player*){return false;}}
namespace wizardofoz {bool ReservedLion(Player*,Unit*){return false;}}
int PriorityTargetRank(Unit* u){return u->rank;}
struct PossibleAttackTargetsValue {
 static bool AllowsTarget(Unit* u,Player*,bool=false){return u&&u->allowed;}
 static bool AllowsDamageTarget(Unit*,Player*,bool=false);static bool IsImmuneToDamage(Unit*,Player*);
 static bool IsPossibleTarget(Unit*,Player*,float,bool,bool=false);static bool IsControlEligible(Unit*,Player*,bool=false);
 static int ThreatTier(Unit*,Player*);
 static int CompareFocusPriority(Unit*,Unit*,Player*);
 static int PriorityRankOf(Unit* u){return u->rank;}static int IgnoreModeOf(Unit*){return 0;}
 static bool HasIgnoreCCRti(Unit*,Player*){return false;}static bool IsTapped(Unit*,Player*){return true;}
 static bool HasBreakableCC(Unit* u,Player*){return u->cc;}
 // CC release ordering is exercised by CrowdControlOrderTest; retain protection here.
 static bool ShouldProtectCrowdControl(Unit*,Player*){return true;}
 static bool HasUnBreakableCC(Unit*,Player*){return false;}
 static bool IsCcTarget(Unit* u,Player*){return u->marked;}
 static bool IsCcMarked(Unit* u,Player*){return u->marked;}
 static bool IsMeleeAttacker(Unit* u){return u->melee;}
 static bool IsSkullMarked(Unit* u,Player*){return u->skull;}
 static bool IsPlayerSkullMarked(Unit* u,Player* p){return IsSkullMarked(u,p);}
};
struct FindNonCcTargetStrategy {PlayerbotAI* ai;Unit* result=nullptr;
 explicit FindNonCcTargetStrategy(PlayerbotAI* a):ai(a){}
 virtual ~FindNonCcTargetStrategy()=default;virtual void CheckAttacker(Unit*,ThreatManager*){}
 bool IsCcTarget(Unit* u){return u->marked;}
};
'''
    for source, marker in [
        (unit, 'bool Unit::IsImmuneToDamage('),
        (creature, 'bool Creature::IsImmuneToDamage('),
        (possible, 'bool PossibleAttackTargetsValue::IsImmuneToDamage('),
        (possible, 'bool PossibleAttackTargetsValue::AllowsDamageTarget('),
        (possible, 'int PossibleAttackTargetsValue::ThreatTier('),
        (possible, 'int PossibleAttackTargetsValue::CompareFocusPriority('),
        (possible, 'bool PossibleAttackTargetsValue::IsPossibleTarget('),
        (possible, 'bool PossibleAttackTargetsValue::IsControlEligible('),
    ]:
        fixture += '\n' + block(source, marker) + '\n'
    fixture += block(least, 'class FindDpsThreatTargetStrategy :') + ';\n'
    fixture += r'''
struct TargetValue {PlayerbotAI* ai;
 Unit* FindTarget(FindDpsThreatTargetStrategy* strategy){ThreatManager manager;
  for(Unit* u:ai->attackers){strategy->CheckAttacker(u,&manager);}
  return strategy->result;}
};
struct RtiTargetValue:TargetValue {ObjectGuid Calculate(){return ai->mark;}};
struct DpsTargetValue:RtiTargetValue {ObjectGuid Calculate();};
struct DpsAoeTargetValue:RtiTargetValue {ObjectGuid Calculate();};
'''
    fixture += block(dps, 'ObjectGuid DpsTargetValue::Calculate(') + '\n'
    fixture += block(dps, 'ObjectGuid DpsAoeTargetValue::Calculate(') + '\n'
    fixture += r'''
int main(){
 int checks=0,failures=0;
 auto check=[&](bool value,char const* label){++checks;if(!value){++failures;std::cout<<"FAIL "<<label<<"\n";}};
 Player bot;PlayerbotAI ai{&bot,0,{}};bot.ai=&ai;
 Creature normal,held;normal.guid=2;held.guid=3;held.rank=5;held.skull=true;
 SpellEntry banish;banish.mechanics=1u<<(MECHANIC_BANISH-1);
 SpellAuraHolder aura{&banish,false};held.auras[18647]=&aura;
 check(!PossibleAttackTargetsValue::AllowsDamageTarget(nullptr,&bot),"null damage target rejected");
 check(!PossibleAttackTargetsValue::AllowsDamageTarget(&normal,nullptr),"null bot rejected");
 check(PossibleAttackTargetsValue::AllowsDamageTarget(&normal,&bot),"normal target admitted");
 normal.allowed=false;check(!PossibleAttackTargetsValue::AllowsDamageTarget(&normal,&bot),"existing gate preserved");normal.allowed=true;
 check(!PossibleAttackTargetsValue::AllowsDamageTarget(&held,&bot),"negative banish aura rejected");
 check(!PossibleAttackTargetsValue::IsPossibleTarget(&held,&bot,60,true),"ignore CC never bypasses total immunity");
 check(PossibleAttackTargetsValue::IsPossibleTarget(&normal,&bot,60,false),"normal candidate retained");
 check(PossibleAttackTargetsValue::ThreatTier(&held,&bot)==-1,"immune skull tier rejected");
 bot.victim=&held;ai.attackers={&held,&normal};ai.mark=held.guid;
 DpsTargetValue value;value.ai=&ai;DpsAoeTargetValue aoe;aoe.ai=&ai;
 check(value.Calculate()==normal.guid,"immune current and mark switch to next normal target");
 check(aoe.Calculate()==normal.guid,"AOE skips immune mark");
 Player tank;tank.tank=true;tank.victim=&held;Group group;GroupReference ref{&tank,nullptr};group.first=&ref;bot.group=&group;
 normal.rank=0;bot.victim=nullptr;ai.mark=0;
 check(value.Calculate()==normal.guid,"tank immune victim cannot replace normal candidate");normal.rank=3;
 ai.attackers={&held};ai.mark=held.guid;
 check(value.Calculate()==0&&aoe.Calculate()==0,"only immune target yields no damage target");
 held.auras.clear();check(value.Calculate()==held.guid,"released target eligible again");held.auras[18647]=&aura;
 // Exhaust every combination; one immune school must not imply total immunity.
 Creature schoolTarget;
 for(uint32 mask=0;mask<=SPELL_SCHOOL_MASK_ALL;++mask){
  schoolTarget.info.SchoolImmuneMask=mask;
  schoolTarget.m_spellImmune[IMMUNITY_SCHOOL].clear();
  check(PossibleAttackTargetsValue::AllowsDamageTarget(&schoolTarget,&bot)==(mask!=SPELL_SCHOOL_MASK_ALL),"template school mask boundary");
  schoolTarget.info.SchoolImmuneMask=0;
  schoolTarget.m_spellImmune[IMMUNITY_SCHOOL]={{mask}};
  check(PossibleAttackTargetsValue::AllowsDamageTarget(&schoolTarget,&bot)==(mask!=SPELL_SCHOOL_MASK_ALL),"runtime school mask boundary");
 }
 schoolTarget.info.SchoolImmuneMask=1;
 schoolTarget.m_spellImmune[IMMUNITY_SCHOOL]={{2|4|8}};
 schoolTarget.m_spellImmune[IMMUNITY_DAMAGE]={{16|32|64}};
 check(!PossibleAttackTargetsValue::AllowsDamageTarget(&schoolTarget,&bot),"combined template and runtime immunities cover all schools");
 schoolTarget.info.SchoolImmuneMask=0;schoolTarget.m_spellImmune[IMMUNITY_SCHOOL]={{4}};schoolTarget.m_spellImmune[IMMUNITY_DAMAGE].clear();
 check(schoolTarget.IsImmuneToDamage(SPELL_SCHOOL_MASK_ALL),"core ALL query means any overlap");
 check(PossibleAttackTargetsValue::AllowsDamageTarget(&schoolTarget,&bot),"single fire immunity remains damage eligible");
 check(PossibleAttackTargetsValue::IsControlEligible(&schoolTarget,&bot),"damage immunity does not remove control eligibility");
 schoolTarget.m_spellImmune[IMMUNITY_SCHOOL]={{SPELL_SCHOOL_MASK_ALL}};
 check(!PossibleAttackTargetsValue::AllowsDamageTarget(&schoolTarget,&bot),"all school immune target is not damage eligible");
 check(PossibleAttackTargetsValue::IsControlEligible(&schoolTarget,&bot),"all damage immune target still has independent control admission");
 std::cout<<"checks="<<checks<<" failures="<<failures<<"\n";return failures?1:0;
}
'''
    cpp = output / 'generated.cpp'
    cpp.write_text(fixture, encoding='utf-8')
    compiled = subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
                               '-fsanitize=undefined', '-fno-sanitize-recover=all', str(cpp),
                               '-o', str(output / 'test')], capture_output=True, text=True)
    (output / 'compile.log').write_text(compiled.stdout + compiled.stderr, encoding='utf-8')
    if compiled.returncode:
        print(compiled.stdout + compiled.stderr)
        return compiled.returncode
    result = subprocess.run([str(output / 'test')], capture_output=True, text=True, timeout=20)
    (output / 'results.txt').write_text(result.stdout + result.stderr, encoding='utf-8')
    print(result.stdout + result.stderr, end='')
    print('wiring=passed' + (' including FSM retention/priority' if args.check_fsm else ' (FSM integration not checked)'))
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
