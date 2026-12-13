#!/usr/bin/env python3
"""Exercise item origin and failed-cast ordering using extracted production gates.

World, encounter and native cooldown/range results are explicit test interfaces;
this is not a live server or DBC replay. FsmStrategyActionsTest covers dispatch.
"""
import argparse
from pathlib import Path
import re
import subprocess
import tempfile


def block(source, marker):
    start = source.index(marker)
    pos = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[pos] == '{') - (source[pos] == '}')
        pos += 1
    return source[start:pos]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]

    def read(path):
        return (root / path).read_text(encoding='utf-8-sig')

    header = read('../../game/Spells/Spell.h')
    native = read('../../game/Spells/Spell.cpp')
    check = block(native, 'SpellCastResult Spell::CheckCast(bool strict)')
    gate = check[check.index('{') + 1:check.index('    if (m_caster && m_caster->GetMotionMaster()')]
    callback = re.search(r'using BotCastGate = [^;]+;', header).group()
    origin = re.search(r'uint32 m_botItemId[^;]+;', header).group()
    use = read('playerbot/strategy/actions/UseItemAction.cpp')
    force = block(use, 'SpellCastResult BotUseItemSpell::ForceSpellStart(')
    admission = block(read('playerbot/BossBurstControl.h'), '    inline bool AllowCast(')

    # Audit every item-cheat entry, including the admission probe, for origin.
    for path, marker, assignment in [
        ('playerbot/strategy/actions/UseItemAction.cpp', 'bool UseAction::UseItemInternal(', 'spell->m_botItemId = itemId;'),
        ('playerbot/strategy/actions/GenericSpellActions.cpp', 'bool CastItemTargetAction::Execute(', 'spell->m_botItemId = itemId;'),
        ('playerbot/strategy/rogue/RogueActions.h', 'class ApplyPoisonAction', 'spell->m_botItemId = poisonItemId;'),
    ]:
        body = block(read(path), marker)
        assert body.index(assignment) < body.index('spell->ForceSpellStart('), path
    probe = block(use, 'bool ai::potions::CanUse(')
    assert probe.index('probe.m_botItemId = itemId;') < probe.index('probe.CheckCast(')
    for path, name in [
        ('playerbot/strategy/actions/UseItemAction.h', 'class UseAction :'),
        ('playerbot/strategy/actions/UseItemAction.h', 'class UseEmergencyConsumableAction :'),
        ('playerbot/strategy/actions/GenericSpellActions.h', 'class CastItemTargetAction :'),
    ]:
        assert 'ShouldReactionInterruptCastBeforeExecute() const override { return false; }' in block(read(path), name)

    fixture = r'''
#include <cassert>
#include <cstdint>
#include <iostream>
using uint32=uint32_t;using uint8=uint8_t;
constexpr int TYPEID_PLAYER=4, MAX_EFFECT_INDEX=3, SPELL_STATE_TARGETING=1;
constexpr uint8 EFFECT_MASK_ALL=7;
enum SpellCastResult {SPELL_CAST_OK,SPELL_FAILED_NOT_READY,SPELL_FAILED_BAD_TARGETS,SPELL_FAILED_REAGENTS,SPELL_FAILED_OUT_OF_RANGE};
struct SpellEntry {bool offensive=false;};
struct Item {};
struct SpellEvent {explicit SpellEvent(void*){}};
struct Events {void AddEvent(SpellEvent* e,int){delete e;}int CalculateTime(int n){return n;}};
struct WorldObject {Events m_events;};
struct Unit : WorldObject {int GetTypeId(){return TYPEID_PLAYER;}};
struct Player : Unit {
    bool casting=true;unsigned replacements=0;
    void* GetPlayerbotAI(){return this;}bool IsFriend(Unit*){return true;}
};
struct SpellCastTargets {Unit* target=nullptr;Unit* getUnitTarget(){return target;}};
struct Aura {SpellEntry const* GetSpellProto(){return nullptr;}};
bool eagleAllows=false,targetsAllow=true,dispelAllows=true,burstAllows=true,lastOffensiveItem=false,manualOpening=false,cooldownAllows=true;
bool IsPositiveSpell(SpellEntry const*,Player*,Unit*){return true;}
struct PossibleAttackTargetsValue {
    static bool AllowsTarget(Unit*,Player*){return targetsAllow;}
    static bool AllowsTargetWithoutControl(Unit*,Player*){return targetsAllow;}
};
namespace ai {
namespace partycontrol {bool IsLongControl(SpellEntry const*){return false;}}
namespace combatcooldowns {bool AllowCast(Player*,SpellEntry const*,bool,Unit*){return cooldownAllows;}}
namespace maulgaropening {bool Reserved(Player*,Unit*,SpellEntry const*,Unit*){return false;}}
namespace chaincc {bool Allows(Unit*,SpellEntry const*,Unit*){return true;}}
namespace zuljin {bool AllowsEagleSpell(Player*,SpellEntry const*){return eagleAllows;}}
namespace dispelpolicy {bool AllowsCast(Player*,SpellEntry const*,Unit*){return dispelAllows;}}
namespace targetadmission {
bool AllowsDispelTarget(Player*,SpellEntry const*,Unit*,uint8){return dispelAllows;}
bool AllowsAoePrimary(Player*,SpellEntry const*,Unit*){return targetsAllow;}
bool IsManualOpening(Player*,Unit*,SpellEntry const*,Unit*){return manualOpening;}
bool AllowsVexallusSpell(Player*,Unit*,SpellEntry const*,Unit*,uint8){return true;}
bool AssignedControl(Player*,Unit*,SpellEntry const*,Unit*){return false;}
bool AllowsUtility(Player*,SpellEntry const*,Unit*,uint8){return true;}
bool AllowsPriorityControl(Player*,Unit*,SpellEntry const*,Unit*,uint8){return true;}
bool AllowsLongControl(Player*,Unit*,SpellEntry const*,Unit*,bool,bool){return true;}
bool CanPrecastBanish(Player*,Unit*,SpellEntry const*,Unit*){return false;}
}
namespace vexallus {bool AllowsHealing(Player*,Unit*){return true;}}
namespace spelladmission {bool CanAffect(Player*,SpellEntry const*,Unit*){return targetsAllow;}}
namespace bossburst {
bool LongBurstAllowed(Player*,SpellEntry const*,bool){return true;}
bool OffensiveSpell(SpellEntry const* s,bool item){lastOffensiveItem=item;return s->offensive;}
int ForEncounter(Player*){return 0;}bool Allows(int,bool){return burstAllows;}
/* ADMISSION */
}}
struct BotUseItemSpell {
    /* CALLBACK */
    static BotCastGate& BotCastGateProvider(){static BotCastGate provider=&ai::bossburst::AllowCast;return provider;}
    Player* m_caster;SpellEntry const* m_spellInfo;Item* m_CastItem=nullptr;
    SpellCastTargets m_targets;bool m_IsTriggeredSpell=false;
    /* ORIGIN */
    bool m_ignoreCastTime=false,itemCheats=true,prepared=false,finished=false;
    int m_spellState=0;SpellEntry const* m_triggeredByAuraSpell=nullptr;
    SpellCastResult nativeResult=SPELL_CAST_OK,prepareResult=SPELL_CAST_OK;
    BotUseItemSpell(Player* bot,SpellEntry const* info):m_caster(bot),m_spellInfo(info){}
    WorldObject* GetTrueCaster(){return m_caster;}
    SpellCastResult CheckCast(){
        /* NATIVE_GATE */
    return nativeResult;
    }
    SpellCastResult PreCastCheck(){assert(m_caster->casting);return CheckCast();}
    bool OpenLockCheck(){return false;}
    void SendCastResult(SpellCastResult){}
    void finish(bool){finished=true;}
    // Native Prepare's cast-slot replacement is a controlled interface here.
    SpellCastResult Prepare(){prepared=true;m_caster->casting=false;++m_caster->replacements;return prepareResult;}
    SpellCastResult ForceSpellStart(SpellCastTargets const*,Aura* = nullptr);
};
/* FORCE */
unsigned checks=0;
void expect(bool condition){++checks;assert(condition);}
int main(){
    Player bot;SpellEntry resource,offensive{true};Item owned;SpellCastTargets targets{&bot};
    for(uint32 id : {20520u,12662u,22832u,22829u}){
        for(bool realItem : {false,true}){
            bot.casting=true;BotUseItemSpell spell(&bot,&resource);
            spell.m_botItemId=realItem?0:id;spell.m_CastItem=realItem?&owned:nullptr;
            expect(spell.ForceSpellStart(&targets)==SPELL_CAST_OK);
            expect(spell.prepared);expect(!bot.casting);expect(lastOffensiveItem);
        }
    }
    bot.casting=true;BotUseItemSpell rejectedAtEmission(&bot,&resource);
    rejectedAtEmission.m_botItemId=20520;rejectedAtEmission.prepareResult=SPELL_FAILED_NOT_READY;
    expect(rejectedAtEmission.ForceSpellStart(&targets)==SPELL_FAILED_NOT_READY);
    expect(rejectedAtEmission.prepared);
    bot.casting=true;BotUseItemSpell ordinary(&bot,&offensive);
    expect(ordinary.m_botItemId==0);
    expect(ordinary.ForceSpellStart(&targets)==SPELL_FAILED_NOT_READY);
    expect(bot.casting);expect(!ordinary.prepared);
    for(auto failure : {SPELL_FAILED_NOT_READY,SPELL_FAILED_OUT_OF_RANGE}){
        for(unsigned retry=0;retry<300;++retry){
            bot.casting=true;auto before=bot.replacements;BotUseItemSpell spell(&bot,&resource);
            spell.m_botItemId=20520;spell.nativeResult=failure;
            expect(spell.ForceSpellStart(&targets)==failure);
            expect(bot.casting);expect(!spell.prepared);expect(spell.finished);
            expect(bot.replacements==before);
        }
    }
    for(bool invalidTarget : {false,true}){
        bot.casting=true;targetsAllow=!invalidTarget;dispelAllows=invalidTarget;
        BotUseItemSpell spell(&bot,&resource);spell.m_botItemId=20520;
        expect(spell.ForceSpellStart(&targets)==SPELL_FAILED_NOT_READY);expect(bot.casting);
    }
    targetsAllow=dispelAllows=true;burstAllows=true;manualOpening=false;cooldownAllows=false;
    for(bool offensiveCast:{false,true}){
        bot.casting=true;BotUseItemSpell spell(&bot,offensiveCast?&offensive:&resource);
        spell.m_botItemId=20520;
        expect(spell.ForceSpellStart(&targets)==SPELL_FAILED_NOT_READY);
        expect(bot.casting);expect(!spell.prepared);
    }
    cooldownAllows=true;burstAllows=false;manualOpening=true;
    for(bool realItem : {false,true}){
        bot.casting=true;BotUseItemSpell spell(&bot,&offensive);
        spell.m_botItemId=realItem?0:20520;spell.m_CastItem=realItem?&owned:nullptr;
        expect(spell.ForceSpellStart(&targets)==SPELL_FAILED_NOT_READY);
        expect(lastOffensiveItem);expect(bot.casting);
    }
    std::cout<<"checks="<<checks<<" failures=0 scope=production item gate/ForceSpellStart; controlled native/world interfaces\n";
}
'''
    for marker, value in [('CALLBACK', callback), ('ORIGIN', origin), ('ADMISSION', admission),
                          ('NATIVE_GATE', gate), ('FORCE', force)]:
        fixture = fixture.replace('/* ' + marker + ' */', value)
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='item-use-admission-'))
    output.mkdir(parents=True, exist_ok=True)
    cpp, binary = output / 'actual.cpp', output / 'ItemUseAdmissionTest'
    cpp.write_text(fixture, encoding='utf-8')
    built = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O0', '-g1',
                            '-fsanitize=address,undefined', '-fno-pie', '-no-pie', str(cpp),
                            '-o', str(binary)], text=True, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, timeout=180)
    (output / 'compile.log').write_text(built.stdout, encoding='utf-8')
    if built.returncode:
        print(built.stdout, end='')
        return built.returncode
    result = subprocess.run([str(binary)], text=True, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, timeout=20)
    (output / 'results.txt').write_text(result.stdout, encoding='utf-8')
    print(result.stdout, end='')
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
