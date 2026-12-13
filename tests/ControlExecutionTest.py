#!/usr/bin/env python3
"""Compile the production control execution tracker against native-state fixtures."""

import argparse
from pathlib import Path
import re
import subprocess
import tempfile


def function_body(source, signature, start=0):
    begin = source.index(signature, start)
    masked = re.sub(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'',
                    lambda match: ' ' * len(match.group()), source, flags=re.DOTALL)
    opening = masked.index('{', begin)
    depth = 1
    cursor = opening + 1
    while depth:
        depth += (masked[cursor] == '{') - (masked[cursor] == '}')
        cursor += 1
    return source[opening:cursor], cursor


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--negative-control',
                        choices=['incapacitation', 'incidental-control', 'frozen'],
                        help='Restore one obsolete classification in the generated fixture.')
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    core = root.parents[2]
    header = (root / 'playerbot/PartyControl.h').read_text(encoding='utf-8')
    spell_source = (core / 'src/game/Spells/Spell.cpp').read_text(encoding='utf-8')
    unit_source = (core / 'src/game/Entities/Unit.cpp').read_text(encoding='utf-8')
    ai_source = (root / 'playerbot/PlayerbotAI.cpp').read_text(encoding='utf-8')
    target_source = (root / 'playerbot/strategy/values/PossibleAttackTargetsValue.cpp').read_text(encoding='utf-8')
    protections = []
    for name in ['ShouldProtectCrowdControl', 'ProtectBreakableCC', 'ProtectStar',
                 'ShouldKeepCrowdControlDistance']:
        signature = 'bool PossibleAttackTargetsValue::' + name + '(Unit* target, Player* bot)'
        body, _ = function_body(target_source, signature)
        protections.append(signature + '\n' + body)
    signature = 'bool PossibleAttackTargetsValue::HasBreakableCC(Unit* target, Player* player)'
    body, _ = function_body(target_source, signature)
    if args.negative_control == 'frozen':
        body = body.replace('{', '{\n    if (sServerFacade.IsFrozen(target)) return true;', 1)
    protections.append(signature + '\n' + body)
    signature = 'bool PossibleAttackTargetsValue::AllowsTarget(Unit* target, Player* bot, bool manualPull)'
    body, _ = function_body(target_source, signature)
    protections.append(signature + '\n' + body)

    # Verify the real start owns the write, and both overloads of the planning
    # probe stay read-only. The C++ cases below execute the production tracker.
    start, _ = function_body(spell_source, 'void Spell::SendSpellStart() const')
    assert start.count('partycontrol::RecordLongControlStart(') == 1
    assert start.index('if (!IsNeedSendToClient())') < start.index('RecordLongControlStart(')
    assert '#ifdef ENABLE_PLAYERBOTS' in start
    prepare, _ = function_body(spell_source, 'SpellCastResult Spell::Prepare()')
    assert 'SendSpellStart();' in prepare
    native_start, _ = function_body(spell_source, 'SpellCastResult Spell::SpellStart(')
    assert native_start.index('PreCastCheck()') < native_start.index('Prepare();')
    probes = list(re.finditer(r'bool PlayerbotAI::CanCastSpell\(', ai_source))
    assert probes
    for probe in probes:
        body, _ = function_body(ai_source, 'bool PlayerbotAI::CanCastSpell(', probe.start())
        assert 'RecordLongControlStart' not in body

    remove_aura, _ = function_body(unit_source, 'void Unit::RemoveSpellAuraHolder(')
    assert remove_aura.count('partycontrol::RecordLongControlBreak(') == 1
    start = remove_aura.index('#ifdef ENABLE_PLAYERBOTS')
    end = remove_aura.index('#endif', start)
    remove_hook = remove_aura[start:end].split('\n', 1)[1]
    assert 'RecordLongControlBreak' in remove_hook

    production = re.sub(r'^\s*#(?:include|pragma)\b[^\n]*\n', '', header, flags=re.MULTILINE)
    if args.negative_control == 'incapacitation':
        marker = 'if (IsBreakableIncapacitation(spell)) return true;'
        assert production.count(marker) == 1
        production = production.replace(marker, '', 1)
    if args.negative_control == 'incidental-control':
        marker = 'return partycontrol::HasLongControl(target) || executing;'
        replacement = ('return partycontrol::HasLongControl(target) || executing'
                       ' || target->IsCrowdControlled() || target->HasAuraType(SPELL_AURA_MOD_ROOT);')
        assert sum(part.count(marker) for part in protections) == 1
        protections = [part.replace(marker, replacement, 1) for part in protections]
    native_enums = []
    for filename, marker in [('Globals/SharedDefines.h', 'enum Mechanics'),
                             ('Spells/SpellAuraDefines.h', 'enum AuraType'),
                             ('Spells/SpellEffectDefines.h', 'enum SpellEffects'),
                             ('Entities/Unit.h', 'enum AuraRemoveMode')]:
        enum_source = (core / 'src/game' / filename).read_text(encoding='utf-8')
        body, _ = function_body(enum_source, marker)
        native_enums.append(marker + '\n' + body + ';')
    fixture = r'''
#include <cassert>
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <map>
#include <mutex>
#include <tuple>
#include <vector>
using uint32 = std::uint32_t;
using uint8 = std::uint8_t;
using SpellEffectIndex = uint32;
struct ObjectGuid {
    uint32 value = 0;
    ObjectGuid() = default;
    ObjectGuid(uint32 guid) : value(guid) {}
    explicit operator bool() const { return value != 0; }
    bool operator==(ObjectGuid other) const { return value == other.value; }
    bool operator!=(ObjectGuid other) const { return value != other.value; }
    bool operator<(ObjectGuid other) const { return value < other.value; }
};
constexpr uint32 MAX_EFFECT_INDEX = 3;
constexpr uint8 EFFECT_MASK_ALL = 7;
// NATIVE_ENUMS
constexpr uint32 AURA_INTERRUPT_FLAG_DAMAGE=0x2;
enum Types { TYPEID_UNIT=3, TYPEID_PLAYER=4 };
enum CurrentSpellTypes { CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL };
enum SpellStates { SPELL_STATE_CASTING, SPELL_STATE_CHANNELING, SPELL_STATE_FINISHED };
struct SpellEntry {
    uint32 Id=0, Mechanic=0, AuraInterruptFlags=0;
    uint32 Effect[3]{}, EffectMechanic[3]{}, EffectApplyAuraName[3]{};
};
bool IsAuraApplyEffect(SpellEntry const* spell, uint32 effect) {
    return spell->Effect[effect] == SPELL_EFFECT_APPLY_AURA;
}
uint32 GetSpellMechanicMask(SpellEntry const* spell, uint8) {
    uint32 result = spell->Mechanic ? 1u << (spell->Mechanic-1) : 0;
    for (uint32 mechanic : spell->EffectMechanic) if (mechanic) result |= 1u << (mechanic-1);
    return result;
}
struct SpellTargets {
    ObjectGuid target;
    ObjectGuid getUnitTargetGuid() const { return target; }
};
struct Spell {
    SpellEntry const* m_spellInfo = nullptr;
    SpellTargets m_targets;
    SpellStates state = SPELL_STATE_CASTING;
    SpellStates getState() const { return state; }
    uint32 GetCastedTime() const { return 1500; }
};
struct SpellAuraHolder {
    SpellEntry const* spell = nullptr;
    ObjectGuid caster;
    int duration = 20000;
    bool deleted = false;
    bool IsDeleted() const { return deleted; }
    SpellEntry const* GetSpellProto() const { return spell; }
    int GetAuraDuration() const { return duration; }
    ObjectGuid GetCasterGuid() const { return caster; }
    uint32 GetId() const { return spell->Id; }
    bool HasMechanic(uint32 mechanic) const {
        if (spell->Mechanic == mechanic) return true;
        for (uint32 effect : spell->EffectMechanic) if (effect == mechanic) return true;
        return false;
    }
};
struct Unit {
    ObjectGuid guid;
    uint32 map=568, instance=7, type=TYPEID_UNIT;
    bool alive=true, world=true, rooted=false, stunned=false, frozen=false, polymorphed=false;
    bool combat=true, targetAllowed=true, friendly=true;
    Unit* victim=nullptr;
    Unit* owner=nullptr;
    Spell* casts[2]{};
    std::map<uint32, SpellAuraHolder*> auras;
    bool IsAlive() const { return alive; }
    bool IsInWorld() const { return world; }
    bool IsInMap(Unit const* other) const { return map==other->map && instance==other->instance; }
    ObjectGuid GetObjectGuid() const { return guid; }
    uint32 GetMapId() const { return map; }
    uint32 GetInstanceId() const { return instance; }
    uint32 GetTypeId() const { return type; }
    bool IsPlayer() const { return type==TYPEID_PLAYER; }
    bool IsInCombat() const { return combat; }
    bool IsFriend(Unit* unit) const { return unit->friendly; }
    Unit* GetVictim() const { return victim; }
    void RemoveControl(AuraRemoveMode mode, SpellAuraHolder* holder, Unit* caster);
    bool HasCharmer() const { return false; }
    Unit* GetOwner() const { return owner; }
    Spell* GetCurrentSpell(CurrentSpellTypes slot) const { return casts[slot]; }
    auto const& GetSpellAuraHolderMap() const { return auras; }
    bool IsCrowdControlled() const { return stunned; }
    bool IsPolymorphed() const { return polymorphed; }
    bool HasAuraType(uint32 type) const { return type==SPELL_AURA_MOD_ROOT && rooted; }
};
struct Facade {bool IsFrozen(Unit* unit) const {return unit->frozen;}};
[[maybe_unused]] Facade sServerFacade;
struct Player;
struct PlayerbotAI {
    static bool IsTank(Player* player);
    bool HasAura(char const*,Unit*) const {return false;}
};
struct Pet : Unit {};
struct GroupReference {
    Player* player=nullptr;
    GroupReference* following=nullptr;
    GroupReference* next() const { return following; }
    Player* getSource() const { return player; }
};
struct Group {
    uint32 id=41;
    GroupReference* first=nullptr;
    std::vector<ObjectGuid> members;
    uint32 GetId() const { return id; }
    GroupReference* GetFirstMember() const { return first; }
    bool IsMember(ObjectGuid guid) const {
        return std::find(members.begin(),members.end(),guid)!=members.end();
    }
};
struct Player : Unit {
    Group* group=nullptr;
    Pet* pet=nullptr;
    bool teleport=false, tank=false;
    Player() { type=TYPEID_PLAYER; }
    Group* GetGroup() const { return group; }
    Pet* GetPet() const { return pet; }
    bool IsBeingTeleported() const { return teleport; }
    bool IsInGroup(Player* member) const { return group==member->group; }
    PlayerbotAI* GetPlayerbotAI() const { return nullptr; }
};
bool PlayerbotAI::IsTank(Player* player) { return player->tank; }
namespace WorldTimer {
    uint32 now=1000;
    uint32 getMSTime() { return now; }
    uint32 getMSTimeDiff(uint32 before, uint32 after) { return after-before; }
}
// PRODUCTION
void Unit::RemoveControl(AuraRemoveMode mode, SpellAuraHolder* holder, Unit* caster)
{
    SpellEntry const* aurSpellInfo = holder->GetSpellProto();
    // REMOVE_HOOK
    auras.erase(holder->GetId());
}
namespace ai {
struct PossibleAttackTargetsValue {
    static bool AllowsTarget(Unit*,Player*,bool=false);
    static bool AllowsTargetWithoutControl(Unit* target,Player*,bool) { return target->targetAllowed; }
    static bool ShouldProtectCrowdControl(Unit*,Player*);
    static bool ProtectBreakableCC(Unit*,Player*);
    static bool ProtectStar(Unit*,Player*);
    static bool ShouldKeepCrowdControlDistance(Unit*,Player*);
    static bool HasIgnoreCCRti(Unit*,Player*) { return false; }
    static bool HasBreakableCC(Unit*,Player*);
    static bool IsControlEligible(Unit*,Player*,bool=false) { return true; }
    static bool IsCcMarked(Unit*,Player*) { return true; }
};
namespace malacrass { bool IsActor(Unit*) { return false; } bool Reserved(Player*,Unit*) { return false; } }
namespace delrissa { bool ReleasedFocus(Player*,Unit*) { return false; } }
namespace partypos { bool EngagedByParty(Player*,Unit*) { return true; } }
bool MechanicControlActor(Unit*) { return false; }
Unit* genericKill=nullptr;
Unit* ControlKillTarget(Player*,Unit*) { return genericKill; }
bool StarControlled(Unit* target) { return partycontrol::HasLongControl(target); }
struct PullStrategy {
    static PullStrategy* Get(void*) { return nullptr; }
    bool IsManualPullTarget(Unit*) { return false; }
};
// PROTECTIONS
}
static uint32 checks=0;
#undef assert
#define assert(condition) do { ++checks; if (!(condition)) { \
    std::cerr << "FAIL line " << __LINE__ << ": " << #condition << "\n"; std::abort(); } } while (false)
int main() {
    using namespace ai::partycontrol;
    SpellEntry sheep, banish, damage;
    sheep.Id=118; sheep.Mechanic=MECHANIC_POLYMORPH;
    banish.Id=710; banish.Mechanic=MECHANIC_BANISH;
    damage.Id=133;
    Player observer, human, other;
    observer.guid=1; human.guid=2; other.guid=3;
    Group group;
    GroupReference second{&human,nullptr}, first{&observer,&second};
    group.first=&first; group.members={observer.guid,human.guid}; observer.group=human.group=&group;
    // Native metadata shapes from the local Spell table. The actual production
    // classifiers and tracker below decide the result; no spell-id stub does.
    SpellEntry gouge,repentance,freeze,hoj,nova,frostbite,slow,taunt;
    gouge.Id=1776;gouge.AuraInterruptFlags=AURA_INTERRUPT_FLAG_DAMAGE;
    gouge.Effect[0]=SPELL_EFFECT_SCHOOL_DAMAGE;gouge.Effect[2]=SPELL_EFFECT_APPLY_AURA;
    gouge.EffectMechanic[2]=MECHANIC_KNOCKOUT;gouge.EffectApplyAuraName[2]=SPELL_AURA_MOD_STUN;
    repentance.Id=20066;repentance.Mechanic=MECHANIC_KNOCKOUT;
    repentance.AuraInterruptFlags=AURA_INTERRUPT_FLAG_DAMAGE;
    repentance.Effect[0]=SPELL_EFFECT_APPLY_AURA;repentance.EffectApplyAuraName[0]=SPELL_AURA_MOD_STUN;
    freeze=repentance;freeze.Id=3355;freeze.Mechanic=MECHANIC_FREEZE;
    freeze.EffectApplyAuraName[0]=SPELL_AURA_MOD_CONFUSE;
    hoj=repentance;hoj.Id=10308;hoj.Mechanic=MECHANIC_STUN;hoj.AuraInterruptFlags=0;
    nova.Id=122;nova.Effect[0]=SPELL_EFFECT_SCHOOL_DAMAGE;nova.Effect[1]=SPELL_EFFECT_APPLY_AURA;
    nova.EffectMechanic[1]=MECHANIC_ROOT;nova.EffectApplyAuraName[1]=SPELL_AURA_MOD_ROOT;
    frostbite.Id=12494;frostbite.Mechanic=MECHANIC_ROOT;
    frostbite.Effect[0]=SPELL_EFFECT_APPLY_AURA;frostbite.EffectApplyAuraName[0]=SPELL_AURA_MOD_ROOT;
    slow.Id=27072;slow.Effect[0]=SPELL_EFFECT_APPLY_AURA;
    slow.EffectMechanic[0]=MECHANIC_SNARE;slow.EffectApplyAuraName[0]=SPELL_AURA_MOD_DECREASE_SPEED;
    taunt.Id=31790;taunt.Effect[0]=SPELL_EFFECT_ATTACK_ME;taunt.Effect[1]=SPELL_EFFECT_APPLY_AURA;
    taunt.EffectApplyAuraName[1]=SPELL_AURA_MOD_TAUNT;
    uint32 sampleGuid=500;
    for (SpellEntry const* info : {&gouge,&repentance,&freeze}) {
        executiondetail::Records().clear();WorldTimer::now=6000;
        Unit sample;sample.guid=sampleGuid++;sample.stunned=true;sample.frozen=info==&freeze;
        SpellAuraHolder applied{info,human.guid,20000,false};sample.auras[info->Id]=&applied;
        assert(IsBreakableIncapacitation(info)==(info!=&freeze));
        assert(IsLongControl(info) && HasLongControl(&sample));
        assert(ai::PossibleAttackTargetsValue::HasBreakableCC(&sample,&observer)==(info!=&freeze));
        assert(ai::PossibleAttackTargetsValue::ShouldKeepCrowdControlDistance(&sample,&observer)==(info==&freeze));
        auto observed=ObserveLongControl(&observer,&sample);
        assert(observed && observed.owner==human.guid && observed.spell==info->Id);
        sample.auras.clear();
        WorldTimer::now=8999;assert(ObserveLongControl(&observer,&sample));
        WorldTimer::now=9000;assert(!ObserveLongControl(&observer,&sample));
        RecordLongControlStart(&human,info,&sample);
        assert(ObserveLongControl(&observer,&sample));
        WorldTimer::now=11999;assert(!ai::PossibleAttackTargetsValue::ShouldKeepCrowdControlDistance(&sample,&observer));
        WorldTimer::now=12000;assert(!ai::PossibleAttackTargetsValue::ShouldKeepCrowdControlDistance(&sample,&observer));
    }
    for (SpellEntry const* info : {&hoj,&nova,&frostbite,&slow,&taunt}) {
        executiondetail::Records().clear();WorldTimer::now=13000;
        Unit sample;sample.guid=sampleGuid++;sample.stunned=info==&hoj;
        sample.rooted=info==&nova || info==&frostbite;sample.frozen=sample.rooted;
        SpellAuraHolder applied{info,human.guid,20000,false};sample.auras[info->Id]=&applied;
        assert(!IsBreakableIncapacitation(info));
        assert(!IsLongControl(info) && !HasLongControl(&sample));
        assert(!ai::PossibleAttackTargetsValue::HasBreakableCC(&sample,&observer));
        assert(!ai::PossibleAttackTargetsValue::ShouldKeepCrowdControlDistance(&sample,&observer));
        assert(!ObserveLongControl(&observer,&sample));
        sample.auras.clear();RecordLongControlStart(&human,info,&sample);
        assert(!ObserveLongControl(&observer,&sample));
        Spell active{info,{sample.guid},SPELL_STATE_CASTING};human.casts[0]=&active;
        assert(!ObserveLongControl(&observer,&sample));
        human.casts[0]=nullptr;
        assert(executiondetail::Records().empty());
    }
    SpellEntry unrelatedRoot=nova;unrelatedRoot.AuraInterruptFlags=AURA_INTERRUPT_FLAG_DAMAGE;
    assert(!IsBreakableIncapacitation(&unrelatedRoot) && !IsLongControl(&unrelatedRoot));
    SpellEntry inactiveStun=repentance;inactiveStun.Effect[0]=SPELL_EFFECT_NONE;
    assert(!IsBreakableIncapacitation(&inactiveStun) && !IsLongControl(&inactiveStun));
    assert(!IsBreakableIncapacitation(nullptr));
    executiondetail::Records().clear();WorldTimer::now=1000;
    Unit target; target.guid=101;
    assert(!ObserveLongControl(&observer,&target)); // Knowing a CC spell does not execute it.
    RecordLongControlStart(&human,&damage,&target);
    assert(!ObserveLongControl(&observer,&target));

    // The native start hook closes the gap before the first polling observation.
    RecordLongControlStart(&human,&sheep,&target);
    auto result=ObserveLongControl(&observer,&target);
    assert(result && result.owner==human.guid && result.spell==118);
    WorldTimer::now=3999; assert(ObserveLongControl(&observer,&target));
    WorldTimer::now=4000; assert(!ObserveLongControl(&observer,&target));

    // A genuine ongoing cast refreshes the observation even after three seconds.
    Spell cast{&sheep,{target.guid},SPELL_STATE_CASTING};
    human.casts[CURRENT_GENERIC_SPELL]=&cast;
    WorldTimer::now=10000; assert(ObserveLongControl(&observer,&target));
    WorldTimer::now=14000; assert(ObserveLongControl(&observer,&target));
    human.casts[CURRENT_GENERIC_SPELL]=nullptr;
    WorldTimer::now=16999; assert(ObserveLongControl(&observer,&target));
    WorldTimer::now=17000; assert(!ObserveLongControl(&observer,&target));
    human.casts[CURRENT_GENERIC_SPELL]=&cast; cast.state=SPELL_STATE_FINISHED;
    assert(!ObserveLongControl(&observer,&target));
    human.casts[CURRENT_GENERIC_SPELL]=nullptr;

    // Real auras work without PlayerbotAI, including instant controls.
    SpellAuraHolder aura{&sheep,human.guid,20000,false};
    target.auras[118]=&aura;
    WorldTimer::now=20000; assert(ObserveLongControl(&observer,&target));
    human.world=false; second.player=nullptr;
    WorldTimer::now=24000; assert(ObserveLongControl(&observer,&target).owner==human.guid);
    target.auras.clear(); assert(!ObserveLongControl(&observer,&target));
    human.world=true; second.player=&human; target.auras[118]=&aura;
    human.alive=false;
    WorldTimer::now=25000; assert(ObserveLongControl(&observer,&target));
    target.auras.clear(); assert(!ObserveLongControl(&observer,&target));
    human.alive=true;
    WorldTimer::now=26000; target.auras[118]=&aura;
    assert(ObserveLongControl(&observer,&target));
    target.auras.clear();
    WorldTimer::now=28999; assert(ObserveLongControl(&observer,&target));
    WorldTimer::now=29000; assert(!ObserveLongControl(&observer,&target));

    // Invalid/deleted auras cannot create execution or masquerade as Banish.
    aura.duration=0; target.auras[118]=&aura;
    assert(!ObserveLongControl(&observer,&target));
    aura.duration=20000; aura.deleted=true;
    assert(!ObserveLongControl(&observer,&target));
    aura.deleted=false; target.auras.clear();
    SpellAuraHolder banished{&banish,human.guid,30000,false};
    assert(!HasBanish(&target)); target.auras[118]=&aura;
    assert(!HasBanish(&target)); target.auras[710]=&banished;
    assert(HasBanish(&target)); banished.duration=0; assert(!HasBanish(&target));
    banished.duration=30000; banished.deleted=true; assert(!HasBanish(&target));
    banished.deleted=false; banished.duration=-1; assert(HasBanish(&target));
    target.auras.clear();

    // A disappeared effect cannot borrow a dead, departed or remote controller.
    WorldTimer::now=30000; RecordLongControlStart(&human,&sheep,&target);
    human.alive=false; assert(!ObserveLongControl(&observer,&target)); human.alive=true;
    RecordLongControlStart(&human,&sheep,&target);
    Group separate; separate.id=42; human.group=&separate;
    assert(!ObserveLongControl(&observer,&target)); human.group=&group;
    RecordLongControlStart(&human,&sheep,&target);
    human.instance=8; assert(!ObserveLongControl(&observer,&target)); human.instance=7;
    RecordLongControlStart(&human,&sheep,&target);
    human.teleport=true; assert(!ObserveLongControl(&observer,&target)); human.teleport=false;

    // The same target GUID is isolated by group, map and instance.
    RecordLongControlStart(&human,&sheep,&target);
    GroupReference outsider{&other,nullptr}; separate.first=&outsider; other.group=&separate;
    assert(!ObserveLongControl(&other,&target));
    observer.map=target.map=1; assert(!ObserveLongControl(&observer,&target));
    observer.map=target.map=568;
    observer.instance=target.instance=8; assert(!ObserveLongControl(&observer,&target));
    observer.instance=target.instance=7;
    Unit another; another.guid=102; assert(!ObserveLongControl(&observer,&another));

    // Pet casts resolve to the party member, and another live cast takes over.
    Pet pet; pet.guid=201; pet.owner=&human; human.pet=&pet;
    Spell petCast{&sheep,{another.guid},SPELL_STATE_CHANNELING};
    pet.casts[CURRENT_CHANNELED_SPELL]=&petCast;
    auto petResult=ObserveLongControl(&observer,&another);
    assert(petResult && petResult.owner==human.guid);
    pet.casts[CURRENT_CHANNELED_SPELL]=nullptr;
    RecordLongControlStart(&pet,&sheep,&another);
    assert(ObserveLongControl(&observer,&another));
    human.pet=nullptr;
    human.alive=false;
    cast.state=SPELL_STATE_CASTING;
    observer.casts[CURRENT_GENERIC_SPELL]=&cast;
    assert(ObserveLongControl(&observer,&target).owner==observer.guid);
    observer.casts[CURRENT_GENERIC_SPELL]=nullptr;

    // Stale records are pruned on subsequent control observations.
    WorldTimer::now=200000; assert(!ObserveLongControl(&observer,&target));
    assert(executiondetail::Records().empty());
    human.alive=true;
    ai::genericKill=&target;
    assert(!ai::PossibleAttackTargetsValue::ShouldProtectCrowdControl(&target,&observer));
    assert(!ai::PossibleAttackTargetsValue::ProtectStar(&target,&observer));
    assert(!ai::PossibleAttackTargetsValue::ProtectBreakableCC(&target,&observer));
    RecordLongControlStart(&human,&sheep,&target);
    assert(ai::PossibleAttackTargetsValue::ShouldProtectCrowdControl(&target,&observer));
    assert(ai::PossibleAttackTargetsValue::ProtectStar(&target,&observer));
    assert(ai::PossibleAttackTargetsValue::ProtectBreakableCC(&target,&observer));
    target.auras[118]=&aura;
    WorldTimer::now=220000;
    assert(ai::PossibleAttackTargetsValue::ProtectBreakableCC(&target,&observer));
    target.auras.clear();
    WorldTimer::now=222999;
    assert(ai::PossibleAttackTargetsValue::ShouldProtectCrowdControl(&target,&observer));
    assert(ai::PossibleAttackTargetsValue::ProtectStar(&target,&observer));
    assert(ai::PossibleAttackTargetsValue::ProtectBreakableCC(&target,&observer));
    WorldTimer::now=223000;
    assert(!ai::PossibleAttackTargetsValue::ShouldProtectCrowdControl(&target,&observer));
    assert(!ai::PossibleAttackTargetsValue::ProtectStar(&target,&observer));
    assert(!ai::PossibleAttackTargetsValue::ProtectBreakableCC(&target,&observer));

    // A failed cast never ended an applied aura, so its usual grace holds.
    using Targets = ai::PossibleAttackTargetsValue;
    WorldTimer::now=230000;
    observer.tank=true;
    target.victim=&human;
    RecordLongControlStart(&observer,&sheep,&target);
    assert(!Targets::AllowsTarget(&target,&observer));

    // An actual early loss releases the damage-target gate while the enemy
    // attacks a non-tank. Other encounter observers still see their record.
    executiondetail::Records().clear();
    target.auras[118]=&aura;
    assert(!Targets::AllowsTarget(&target,&observer));
    target.RemoveControl(AURA_REMOVE_BY_DEFAULT,&aura,&human);
    assert(Targets::AllowsTarget(&target,&observer));
    assert(!Targets::ProtectStar(&target,&human));
    assert(!Targets::ProtectBreakableCC(&target,&human));
    assert(ObserveLongControl(&observer,&target));
    target.targetAllowed=false;
    assert(!Targets::AllowsTarget(&target,&observer));
    target.targetAllowed=true;

    // The existing grace remains for a tank victim, an outsider, or no victim.
    for (Unit* victim : {static_cast<Unit*>(&observer),static_cast<Unit*>(&other),static_cast<Unit*>(nullptr)})
    {
        target.victim=victim;
        assert(!Targets::AllowsTarget(&target,&observer));
    }
    WorldTimer::now=232999;
    assert(!Targets::AllowsTarget(&target,&observer));
    WorldTimer::now=233000;
    assert(Targets::AllowsTarget(&target,&observer));

    // A natural expiration or a stack replacement retains the usual grace.
    target.victim=&human;
    for (auto mode : {AURA_REMOVE_BY_EXPIRE,AURA_REMOVE_BY_STACK})
    {
        target.auras[118]=&aura;
        assert(!Targets::AllowsTarget(&target,&observer));
        target.RemoveControl(mode,&aura,&human);
        assert(!Targets::AllowsTarget(&target,&observer));
    }

    // A live replacement protects the target from ordinary rescue. Once it
    // is cancelled, the actual earlier dispel makes the target available.
    target.auras[118]=&aura;
    target.RemoveControl(AURA_REMOVE_BY_DISPEL,&aura,&human);
    cast.state=SPELL_STATE_CASTING;
    observer.casts[CURRENT_GENERIC_SPELL]=&cast;
    RecordLongControlStart(&observer,&sheep,&target);
    assert(!Targets::AllowsTarget(&target,&observer));
    observer.casts[CURRENT_GENERIC_SPELL]=nullptr;
    assert(Targets::AllowsTarget(&target,&observer));
    target.auras[118]=&aura;
    assert(!Targets::AllowsTarget(&target,&observer));
    target.RemoveControl(AURA_REMOVE_BY_EXPIRE,&aura,&human);
    assert(!Targets::AllowsTarget(&target,&observer));
    std::cout << checks << " control execution/classification checks, 0 failures; production tracker and admission, not gameplay\n";
}
'''
    fixture = fixture.replace('// PRODUCTION', production)
    fixture = fixture.replace('// NATIVE_ENUMS', '\n'.join(native_enums))
    fixture = fixture.replace('// PROTECTIONS', '\n'.join(protections))
    fixture = fixture.replace('// REMOVE_HOOK', remove_hook)
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='control-execution-'))
    output.mkdir(parents=True, exist_ok=True)
    source = output / 'test.cpp'
    binary = output / 'test'
    source.write_text(fixture, encoding='utf-8')
    build = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1',
                            str(source), '-o', str(binary)], capture_output=True, text=True, timeout=60)
    (output / 'compile.log').write_text(build.stdout + build.stderr, encoding='utf-8')
    if build.returncode:
        print(build.stderr, end='')
        return build.returncode
    run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=20)
    (output / 'result.log').write_text(run.stdout + run.stderr, encoding='utf-8')
    print(run.stdout + run.stderr, end='')
    return run.returncode


if __name__ == '__main__':
    raise SystemExit(main())
