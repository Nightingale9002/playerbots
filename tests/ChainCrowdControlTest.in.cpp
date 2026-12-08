#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <list>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>
using uint8 = std::uint8_t;
using uint32 = std::uint32_t;
using int32 = std::int32_t;
// ACTUAL_NATIVE_ENUMS
using SpellEffectIndex = uint32;
constexpr uint32 MAX_EFFECT_INDEX = 3;
constexpr uint8 EFFECT_MASK_ALL = (1u << MAX_EFFECT_INDEX)-1;
constexpr int TYPEID_UNIT = 3, TYPEID_PLAYER = 4;
constexpr int DIST_CALC_NONE = 0, DIST_CALC_COMBAT_REACH = 1;
constexpr float ATTACK_DISTANCE = 5.f, M_PI_F = 3.14159265358979323846f;
constexpr uint32 CHAIN_SPELL_JUMP_RADIUS = 10;

// Deliberately small DBC/world interfaces: none performs chain-CC policy.
struct SpellEntry {
    uint32 Id = 1000;
    uint32 Effect[3]{}, EffectApplyAuraName[3]{}, EffectChainTarget[3]{};
    uint32 EffectImplicitTargetA[3]{}, EffectImplicitTargetB[3]{};
    uint32 AttributesEx2 = 0, AttributesEx5 = 0, DmgClass = SPELL_DAMAGE_CLASS_MAGIC, rangeIndex = 4;
    float minimum = 0.f, searchRange = 40.f;
    bool chainFromCaster = false, meleeTargeting = false, nativeRange = false;
    bool HasAttribute(SpellAttributesEx2 flag) const {
        return (AttributesEx2 & flag) || (flag == SPELL_ATTR_EX2_CHAIN_FROM_CASTER && chainFromCaster);
    }
    bool HasAttribute(SpellAttributesEx5 flag) const {
        return (AttributesEx5 & flag) || (flag == SPELL_ATTR_EX5_MELEE_CHAIN_TARGETING && meleeTargeting);
    }
};
// ACTUAL_DAMAGE_CLASSIFIER
struct Player;
struct PlayerbotAI {};
struct Item {};
struct Unit {
    int id = 0, type = TYPEID_UNIT;
    uint32 map = 568, instance = 1;
    float x = 0, y = 0, z = 0, facing = 0, reach = 0;
    bool alive = true, world = true, friendly = false, attackable = true;
    bool fear = false, stun = false, longControl = false, root = false;
    // [2026-12-05] "打了会破控"的控制（复用生产 HasBreakableCC 的口径）：变形/冰冻/闷棍/凿击/束缚亡灵。
    bool polymorph = false, frozen = false, sap = false, gouge = false, shackle = false;
    bool immune = false, ignoreLos = false, banished = false, executingControl = false;
    Player* owner = nullptr;
    Unit* secondary = nullptr;
    int selectionCalls = 0;
    std::set<int> blockedLos;
    bool IsAlive() const { return alive; }
    bool IsInWorld() const { return world; }
    bool IsPlayer() const { return type == TYPEID_PLAYER; }
    uint32 GetMapId() const { return map; }
    uint32 GetEntry() const { return 0; }
    bool HasAura(uint32) const { return false; }
    bool IsInMap(Unit const* other) const { return map == other->map && instance == other->instance; }
    bool IsFriend(Unit const* other) const { return other == this || other->friendly; }
    bool CanAttack(Unit const* other) const { return !IsFriend(other) && other->attackable && !other->immune; }
    bool IsCrowdControlled() const { return fear || stun; }
    bool HasAuraType(AuraType typeName) const { return typeName == SPELL_AURA_MOD_ROOT && root; }
    bool IgnoreLosWhenCastingOnMe() const { return ignoreLos; }
    bool IsWithinLOSInMap(Unit const* other, bool) const { return !blockedLos.count(other->id); }
    float GetDistance(Unit const* other, bool is3D, int calc) const {
        float const dz = is3D ? z-other->z : 0.f;
        float distance = std::sqrt((x-other->x)*(x-other->x) + (y-other->y)*(y-other->y) + dz*dz);
        if (calc == DIST_CALC_COMBAT_REACH) distance = std::max(0.f, distance-reach-other->reach);
        return calc == DIST_CALC_NONE ? distance*distance : distance;
    }
    bool IsWithinDistInMap(Unit const* other, float range) const {
        return IsInMap(other) && GetDistance(other, true, DIST_CALC_NONE) <= range*range;
    }
    bool HasInArc(Unit const* other, float cone) const {
        float angle = std::remainder(std::atan2(other->y-y, other->x-x)-facing, 2.f*M_PI_F);
        return std::fabs(angle) <= cone/2.f;
    }
    Player* GetSpellModOwner() const { return owner; }
    int GetTypeId() const { return type; }
    Unit* SelectRandomUnfriendlyTarget(Unit*) { ++selectionCalls; return secondary; }
    SpellAuraProcResult HastePrefix(SpellEntry const* hasteSpell, Unit* pVictim);
    SpellAuraProcResult DummyPrefix(SpellEntry const* dummySpell, Unit* pVictim, SpellEntry const* spellInfo = nullptr);
};
struct Player : Unit {
    int32 jumpDelta = 0;
    uint32 lastModSpell = 0;
    SpellModOp lastModOp = SPELLMOD_DAMAGE;
    uint32 modCalls = 0;
    uint32 finiteCharges = 64;
    inline static uint32 finiteChargesConsumed = 0;
    PlayerbotAI ai;
    bool hasAi = true;
    Player() { type = TYPEID_PLAYER; owner = this; id = 100; friendly = true; }
    PlayerbotAI* GetPlayerbotAI() { return hasAi ? &ai : nullptr; }
    uint32 getClass() const { return CLASS_MAGE; }
    void ApplySpellMod(uint32 spell, SpellModOp op, uint32& count, bool finalUse = true) {
        ++modCalls; lastModSpell = spell; lastModOp = op;
        count = uint32(std::max<int32>(0, int32(count)+jumpDelta));
        if (finalUse && finiteCharges) { --finiteCharges; ++finiteChargesConsumed; }
    }
};
std::vector<Unit*> worldUnits;
uint32 scans = 0;
namespace MaNGOS {
struct AnyUnitInObjectRangeCheck {
    Unit* center; float radius;
    AnyUnitInObjectRangeCheck(Unit* from, float range) : center(from), radius(range) {}
    bool operator()(Unit* unit) const {
        return unit && unit->IsInWorld() && center->IsWithinDistInMap(unit, radius);
    }
};
template<class Check> struct UnitListSearcher {
    std::list<Unit*>& result; Check& check;
    UnitListSearcher(std::list<Unit*>& into, Check& filter) : result(into), check(filter) {}
    void Visit(Unit* unit) { if (check(unit)) result.push_back(unit); }
};
}
namespace Cell {
template<class Searcher> void VisitAllObjects(Unit*, Searcher& searcher, float) {
    ++scans;
    for (Unit* unit : worldUnits) searcher.Visit(unit);
}
}
struct SpellTargetMgr {
    static std::map<uint32, float> jumps;
    static float GetJumpRadius(uint32 id) { return jumps.count(id) ? jumps.at(id) : 10.f; }
};
std::map<uint32, float> SpellTargetMgr::jumps;
struct SpellRangeEntry { uint32 ID = 4; float maxRange = 30; };
struct RangeStore {
    std::map<uint32, SpellRangeEntry> entries{{4, {4, 30}}, {114, {114, 35}}};
    SpellRangeEntry const* LookupEntry(uint32 id) const { return &entries.at(id); }
} sSpellRangeStore;
// This is the production range helper with its name changed to distinguish it
// from the configurable boundary double used by the general geometry cases.
// ACTUAL_NATIVE_CHAIN_RANGE
void GetChainJumpRange(SpellEntry const* spell, SpellEffectIndex index, float& minimum, float& maximum) {
    if (spell->nativeRange) NativeGetChainJumpRange(spell, index, minimum, maximum);
    else { minimum = spell->minimum; maximum = spell->searchRange; }
}
struct SpellCone { float coneAngle = 60.f; };
struct ConeStore {
    std::map<uint32, SpellCone> entries;
    template<class T> T const* LookupEntry(uint32 id) const {
        auto it = entries.find(id); return it == entries.end() ? nullptr : &it->second;
    }
} sSpellCones;
struct SpellMgr {
    std::map<uint32, uint32> first;
    uint32 GetFirstSpellInChain(uint32 id) const { return first.count(id) ? first.at(id) : id; }
} sSpellMgr;
namespace G3D { float toRadians(float degrees) { return degrees*M_PI_F/180.f; } }
namespace ai { namespace partycontrol {
bool HasLongControl(Unit* unit) { return unit->longControl; }
bool HasBanish(Unit* unit) { return unit && unit->banished; }
bool ObserveLongControl(Player*, Unit* unit) { return unit && unit->executingControl; }
} }
// [2026-12-05] 生产 chaincc::Controlled() 复用 PossibleAttackTargetsValue::HasBreakableCC()。
//   这里按同一份"会被伤害打破"的清单做替身：变形/冰冻/闷棍/凿击/束缚亡灵。
namespace ai {
struct PossibleAttackTargetsValue {
    static bool HasBreakableCC(Unit* target, Player*) {
        return target && (target->polymorph || target->frozen || target->sap
            || target->gouge || target->shackle);
    }
};
}
// ACTUAL_CHAIN_CC_HEADER

// These wrappers execute the real entry prefixes through their chain-CC guard.
// Other utility admission stays open; manual authorization remains explicit.
namespace ai {
namespace encountergroup {
bool Active(Player*) { return false; }
bool HasAssignedOwner(Player*,Unit*) { return false; }
Player* Owner(Player*,Unit*) { return nullptr; }
Player* PlannedTank(Player*,Player*) { return nullptr; }
bool AllowsHealing(Player*,Unit*) { return true; }
bool AllowsTarget(Player*,Unit*) { return true; }
}
namespace pullback { bool HoldDps(Player*, Unit*) { return false; } }
namespace maulgaropening {
bool Salvation(SpellEntry const*) { return false; }
bool AllowsSpell(Player*, Unit*, SpellEntry const*, Unit*) { return true; }
bool Reserved(Player*, Unit*, SpellEntry const*, Unit*) { return false; }
}
namespace zuljin { bool AllowsEagleSpell(Player*, SpellEntry const*) { return true; } }
namespace nightbane { bool AllowsSpell(Player*, SpellEntry const*) { return true; } }
namespace dispelpolicy { bool AllowsCast(Player*, SpellEntry const*, Unit*) { return true; } }
namespace targetadmission {
bool manual = false, reserved = true, utility = true;
Unit* authorized = nullptr;
Player* controller = nullptr;
Player* Controller(Unit*) { return controller; }
bool AllowsMaulgarTarget(Player*, Unit*, Unit*) { return true; }
bool AllowsAoePrimary(Player*, SpellEntry const*, Unit*) { return true; }
bool AllowsUtility(Player*, SpellEntry const*, Unit*, uint8) { return utility; }
// ACTUAL_DISPEL_GATE
bool IsManualOpening(Player*, Unit*, SpellEntry const*, Unit* target) { return manual && target == authorized; }
bool IsReservedOpening(Player*, Unit*, SpellEntry const*, Unit*) { return reserved; }
// ACTUAL_TARGET_PREFIX
}
namespace bossburst {
// ACTUAL_BURST_PREFIX
}
}

struct Spell {
    using BotTargetGate = bool (*)(Unit*, SpellEntry const*, Unit*, uint8, bool, Unit*);
    static BotTargetGate& BotTargetGateProvider() { static BotTargetGate gate = nullptr; return gate; }
};
SpellAuraProcResult Unit::HastePrefix(SpellEntry const* hasteSpell, Unit* pVictim) {
    Unit* target = nullptr;
    switch (hasteSpell->Id) {
        // ACTUAL_HASTE_PROC_PREFIX
            return target ? SPELL_AURA_PROC_OK : SPELL_AURA_PROC_FAILED;
        }
    }
    return SPELL_AURA_PROC_CANT_TRIGGER;
}
SpellAuraProcResult Unit::DummyPrefix(SpellEntry const* dummySpell, Unit* pVictim, SpellEntry const* spellInfo) {
    Unit* target = nullptr;
    switch (dummySpell->Id) {
        // ACTUAL_DUMMY_PROC_PREFIX
            return target ? SPELL_AURA_PROC_OK : SPELL_AURA_PROC_FAILED;
        }
    }
    return SPELL_AURA_PROC_CANT_TRIGGER;
}
struct GateAudit {
    static int calls;
    static bool exact;
    static Unit* expectedCaster;
    static Unit* expectedPrimary;
    static SpellEntry const* expectedBuff;
    static bool Allows(Unit* caster, SpellEntry const* spell, Unit* target, uint8 mask, bool direct, Unit* primary) {
        ++calls;
        exact = caster == expectedCaster && spell == expectedBuff && target == expectedPrimary
            && primary == expectedPrimary && mask == EFFECT_MASK_ALL && !direct;
        return ai::targetadmission::Allows(caster, spell, target, mask, direct, primary);
    }
};
int GateAudit::calls = 0;
bool GateAudit::exact = false;
Unit* GateAudit::expectedCaster = nullptr;
Unit* GateAudit::expectedPrimary = nullptr;
SpellEntry const* GateAudit::expectedBuff = nullptr;

struct Fixture {
    Player caster;
    Unit primary, relay, held, spare;
    SpellEntry chain;
    Fixture() {
        primary.id = 1; primary.x = 20;
        relay.id = 2; relay.x = 29;
        held.id = 3; held.x = 38; held.polymorph = true;
        spare.id = 4; spare.x = 100;
        chain.Effect[0] = SPELL_EFFECT_SCHOOL_DAMAGE;
        chain.EffectImplicitTargetA[0] = TARGET_UNIT_ENEMY;
        chain.EffectChainTarget[0] = 3;
        worldUnits = {&caster, &primary, &relay, &held, &spare};
        caster.secondary = &relay;
        scans = 0;
        SpellTargetMgr::jumps.clear(); sSpellCones.entries.clear(); sSpellMgr.first.clear();
        ai::targetadmission::controller = &caster;
        ai::targetadmission::manual = false; ai::targetadmission::reserved = true;
        ai::targetadmission::utility = true; ai::targetadmission::authorized = &primary;
    }
    bool allowed() { return ai::chaincc::Allows(&caster, &chain, &primary); }
};

int main() {
    int checks = 0, failures = 0;
    auto check = [&](bool result, std::string const& label) {
        ++checks;
        std::cout << (result ? "PASS " : "FAIL ") << label << '\n';
        if (!result) ++failures;
    };
    {
        Fixture f;
        check(!f.allowed(), "second jump reaches controlled enemy");
        f.chain.EffectChainTarget[0] = 2;
        check(f.allowed(), "two total targets cannot reach a third target");
        f.held.x = 29;
        check(!f.allowed(), "first jump detects CC despite competing equal-distance enemy");
        f.held.x = 30;
        check(!f.allowed(), "jump radius exact boundary is protected");
        f.held.x = 30.01f;
        check(f.allowed(), "beyond jump radius is admitted with one jump");
        f.held.x = 29; f.held.z = 5;
        check(f.allowed(), "native jump distance includes vertical separation");
        f.held.z = 0;
        f.chain.EffectChainTarget[0] = 1;
        f.held.x = 21;
        check(f.allowed(), "single target spell remains admitted");
        f.chain.EffectChainTarget[0] = 0;
        check(f.allowed(), "zero chain count remains admitted");
    }
    {
        Fixture f;
        f.held.x = 29;
        f.held.immune = true; f.held.attackable = false;
        check(!f.allowed(), "immune breakable-CC enemy is still protected");
        f.held.banished = true;
        check(!f.allowed(), "banish does not bypass breakable-CC protection");
        f.held.banished = false; f.held.immune = false; f.held.attackable = true;
        f.held.polymorph = false;
        f.held.longControl = true;
        check(f.allowed(), "long-control bookkeeping alone does not block chain");
        f.held.longControl = false; f.held.executingControl = true;
        check(f.allowed(), "executing control without breakable aura does not block chain");
        f.held.executingControl = false; f.held.root = true;
        check(!f.allowed(), "rooted collateral still protects chain");
        f.held.root = false; f.held.stun = true;
        check(f.allowed(), "stun alone does not block chain");
        f.held.stun = false; f.held.fear = true;
        check(f.allowed(), "fear alone does not block chain");
        f.held.fear = false; f.held.frozen = true;
        check(!f.allowed(), "frozen collateral protects chain");
        f.held.frozen = false; f.held.sap = true;
        check(!f.allowed(), "sap collateral protects chain");
        f.held.sap = false; f.held.gouge = true;
        check(!f.allowed(), "gouge collateral protects chain");
        f.held.gouge = false; f.held.shackle = true;
        check(!f.allowed(), "shackle collateral protects chain");
        f.held.shackle = false; f.held.polymorph = true;
        f.held.friendly = true;
        check(f.allowed(), "controlled friendly does not block enemy chain");
        f.held.friendly = false; f.held.alive = false;
        check(f.allowed(), "dead controlled enemy does not block chain");
        f.held.alive = true; f.held.world = false;
        check(f.allowed(), "removed controlled enemy does not block chain");
        f.held.world = true; ++f.held.instance;
        check(f.allowed(), "different instance does not block chain");
        --f.held.instance; ++f.held.map;
        check(f.allowed(), "different map does not block chain");
    }
    {
        Fixture f;
        SpellEntry flurry;
        flurry.Id = 13877;
        f.held.x = 2; f.held.polymorph = false; f.held.stun = true;
        check(ai::chaincc::Allows(&f.caster, &flurry, &f.primary),
            "stun does not block melee extra-target skills");
        f.held.stun = false; f.held.polymorph = true;
        check(!ai::chaincc::Allows(&f.caster, &flurry, &f.primary),
            "breakable control still blocks melee extra-target skills");
    }
    {
        Fixture f;
        f.relay.friendly = true;
        check(f.allowed(), "friendly relay cannot bridge to second-jump control");
        f.relay.friendly = false; f.relay.attackable = false;
        check(f.allowed(), "unattackable relay cannot bridge to second-jump control");
        f.relay.attackable = true; f.primary.blockedLos.insert(f.relay.id);
        check(f.allowed(), "first-jump LOS failure prevents bridge");
        f.primary.blockedLos.clear(); f.relay.blockedLos.insert(f.held.id);
        check(f.allowed(), "second-jump LOS failure excludes control");
        f.held.ignoreLos = true;
        check(!f.allowed(), "native ignore-LOS target restores second-jump protection");
        f.held.ignoreLos = false; f.relay.blockedLos.clear();
        f.caster.blockedLos.insert(f.held.id);
        check(!f.allowed(), "later jumps use relay LOS instead of caster LOS");
        f.held.x = 41;
        check(f.allowed(), "unreachable control beyond second jump is admitted");
    }
    {
        Fixture f;
        f.chain.EffectChainTarget[0] = 2; f.caster.jumpDelta = 1;
        check(!f.allowed(), "spellmod extra jump protects third target");
        check(f.caster.lastModOp == SPELLMOD_JUMP_TARGETS && f.caster.lastModSpell == f.chain.Id,
              "spellmod receives actual spell id and native jump operation");
        f.chain.EffectChainTarget[0] = 3; f.caster.jumpDelta = -1;
        check(f.allowed(), "spellmod reducing chain budget releases third target");
        f.chain.EffectChainTarget[0] = 1; f.caster.jumpDelta = 1; f.held.x = 29;
        check(!f.allowed(), "spellmod can turn single DBC target into protected chain");
        f.caster.jumpDelta = 0; f.chain.EffectChainTarget[0] = 3;
        SpellTargetMgr::jumps[f.chain.Id] = 8;
        check(f.allowed(), "SpellTargetMgr spell-specific shorter jump is respected");
        SpellTargetMgr::jumps[f.chain.Id] = 18;
        f.chain.EffectChainTarget[0] = 2;
        check(!f.allowed(), "SpellTargetMgr longer jump reaches control directly");
    }
    {
        Fixture f;
        f.held.x = 29;
        f.chain.Effect[0] = SPELL_EFFECT_HEAL;
        check(f.allowed(), "chain healing remains admitted near enemy CC");
        f.chain.Effect[0] = SPELL_EFFECT_SCHOOL_DAMAGE;
        f.chain.EffectImplicitTargetA[0] = TARGET_UNIT_CASTER;
        check(f.allowed(), "non-enemy target metadata remains admitted");
        f.chain.EffectImplicitTargetB[0] = TARGET_UNIT_ENEMY;
        check(!f.allowed(), "enemy chain in implicit target B is protected");
        f.chain = SpellEntry{};
        f.chain.Effect[2] = SPELL_EFFECT_WEAPON_DAMAGE;
        f.chain.EffectImplicitTargetA[2] = TARGET_UNIT_ENEMY;
        f.chain.EffectChainTarget[2] = 2;
        check(!f.allowed(), "last spell effect and weapon damage participate");
        f.chain.Effect[2] = SPELL_EFFECT_APPLY_AURA;
        f.chain.EffectApplyAuraName[2] = SPELL_AURA_PERIODIC_DAMAGE;
        check(!f.allowed(), "native periodic damage classifier participates");
        f.chain.EffectApplyAuraName[2] = SPELL_AURA_MOD_STUN;
        check(f.allowed(), "non-damaging control chain is admitted");
    }
    {
        Fixture f;
        f.chain.searchRange = 17;
        check(f.allowed(), "native initial search range clamps even reachable second jump");
        f.chain.searchRange = 18;
        check(!f.allowed(), "initial search range exact boundary is protected");
        f.primary.x = 25; f.relay.x = 100; f.held.x = 34; f.chain.searchRange = 30;
        check(!f.allowed(), "ordinary chain search anchors on primary");
        f.chain.chainFromCaster = true;
        check(f.allowed(), "chain-from-caster search anchors on caster");
        f.held.x = 30;
        check(!f.allowed(), "chain-from-caster exact range remains protected");
        f.chain.chainFromCaster = false; f.primary.x = 15; f.held.x = 7; f.chain.minimum = 8;
        check(!f.allowed(), "potential controlled collateral inside native minimum remains protected");
        f.held.x = 8;
        check(!f.allowed(), "hunter minimum range exact boundary is protected");
        f.held.reach = 1;
        check(!f.allowed(), "combat reach does not erase potential controlled collateral inside minimum");
        f.held.reach = 0; f.held.x = 7; f.held.z = 4;
        check(!f.allowed(), "vertical separation still protects reachable controlled collateral");
    }
    {
        Fixture f;
        f.primary.x = 5; f.relay.x = 100; f.held.x = 4; f.held.y = 4;
        f.chain.meleeTargeting = true;
        check(f.allowed(), "native default melee-chain cone excludes side control");
        sSpellCones.entries[f.chain.Id] = {120};
        check(!f.allowed(), "DBC cone widening protects side control");
        sSpellMgr.first[f.chain.Id] = 900;
        sSpellCones.entries.clear(); sSpellCones.entries[900] = {120};
        check(!f.allowed(), "cone lookup follows first spell rank");
        f.caster.facing = M_PI_F;
        check(f.allowed(), "melee-chain cone follows caster facing");
        f.caster.facing = 0; f.held.y = 0; f.held.x = 14; f.chain.searchRange = 10;
        check(f.allowed(), "melee-chain range uses caster anchor");
    }
    {
        Fixture f;
        // Local spell_template evidence: Multi-Shot 2643, effect 121, enemy 6,
        // chain 3, ranged class 3, Ex2 131072, Ex5 32768, range 114.
        f.chain.Id = 2643; f.chain.Effect[0] = 121;
        f.chain.EffectImplicitTargetA[0] = 6;
        f.chain.AttributesEx2 = 131072; f.chain.AttributesEx5 = 32768;
        f.chain.DmgClass = 3; f.chain.rangeIndex = 114; f.chain.nativeRange = true;
        check(!f.chain.HasAttribute(SPELL_ATTR_EX2_CHAIN_FROM_CASTER)
              && !f.chain.HasAttribute(SPELL_ATTR_EX5_MELEE_CHAIN_TARGETING),
              "real Multi-Shot database flags retain primary-centered chain without cone");
        f.primary.x = 25; f.relay.x = 100; f.held.x = 29;
        check(!f.allowed(), "real Multi-Shot metadata protects forward controlled collateral");
        f.held.x = 30;
        check(!f.allowed(), "real Multi-Shot control thirty yards from caster is protected");
        f.held.x = 30.01f;
        check(!f.allowed(), "real Multi-Shot search is not incorrectly clamped thirty yards from caster");
        f.held.x = 35;
        check(!f.allowed(), "real Multi-Shot control thirty-five yards from caster can be first collateral");
        f.held.x = 35.01f;
        check(f.allowed(), "real Multi-Shot still respects native jump radius from primary");
        f.primary.x = 5; f.held.x = 4;
        check(!f.allowed(), "real Multi-Shot preserves native first candidate inside hunter minimum");
        f.held.x = 5;
        check(!f.allowed(), "real Multi-Shot native five-yard minimum boundary is protected");
        f.primary.x = 5; f.held.x = -5; f.held.y = 0;
        check(!f.allowed(), "real Multi-Shot protects reachable controlled enemy behind caster without invented cone");
        f.held.x = 4; f.held.y = 4;
        check(!f.allowed(), "real Multi-Shot protects reachable side controlled enemy without invented cone");
        f.held.y = 0; f.held.x = 12; f.primary.x = 10;
        check(!f.allowed(), "real Multi-Shot forward enemy beyond hunter minimum is protected");
        // Native minimum pruning skips its first candidate after primary removal.
        // Keep both a protected candidate and a possible unprotected relay there.
        f.primary.x = 20; f.relay.x = 12; f.held.x = 4;
        check(!f.allowed(), "real hunter chain 20 to 12 to controlled 4 retains minimum-range candidate");
        f.chain.EffectChainTarget[0] = 2;
        check(f.allowed(), "real hunter chain cannot reach controlled 4 from primary 20 in one hop");
        f.chain.EffectChainTarget[0] = 3;
        f.primary.x = -6; f.relay.x = 2; f.held.x = 10;
        check(!f.allowed(), "real hunter chain retains uncontrolled relay inside minimum before outside control");
        f.chain.EffectChainTarget[0] = 2;
        check(f.allowed(), "real hunter relay inside minimum still consumes one jump");
    }
    {
        Fixture f;
        f.primary.polymorph = true;
        check(!f.allowed(), "breakable-controlled hostile primary blocks chain");
        f.primary.friendly = true; f.held.x = 100;
        check(f.allowed(), "friendly primary control is not mistaken for enemy control");
        f.primary.friendly = false; f.primary.alive = false;
        check(f.allowed(), "dead primary does not initiate footprint scan");
        f.primary.alive = true; f.primary.world = false;
        check(f.allowed(), "removed primary does not initiate footprint scan");
        f.primary.world = true; ++f.primary.map;
        check(f.allowed(), "cross-map primary does not initiate footprint scan");
        check(ai::chaincc::Allows(nullptr, &f.chain, &f.primary), "null caster is admitted by helper");
        check(ai::chaincc::Allows(&f.caster, nullptr, &f.primary), "null spell is admitted by helper");
        check(ai::chaincc::Allows(&f.caster, &f.chain, nullptr), "missing primary is admitted for ordinary chain");
        check(ai::chaincc::Allows(&f.caster, &f.chain, &f.caster), "self primary is admitted for ordinary chain");
        f.caster.world = false;
        check(f.allowed(), "removed caster does not initiate footprint scan");
    }
    {
        for (uint32 map : {0u, 1u, 530u, 532u, 568u, 585u}) {
            Fixture f;
            f.caster.map = f.primary.map = f.relay.map = f.held.map = map;
            check(!f.allowed(), "protection is encounter-independent on map " + std::to_string(map));
        }
    }
    {
        for (uint32 id : {13877u, 33735u, 12328u, 18765u, 35429u, 22482u, 12723u, 26654u}) {
            Fixture f;
            f.chain = SpellEntry{}; f.chain.Id = id; f.held.x = 5;
            check(!ai::chaincc::Allows(&f.caster, &f.chain, &f.caster),
                  "extra-target activation or copied attack protects CC: " + std::to_string(id));
            f.held.x = 5.01f;
            check(ai::chaincc::Allows(&f.caster, &f.chain, nullptr),
                  "extra-target radius ends at native five yards: " + std::to_string(id));
        }
        Fixture f;
        f.chain = SpellEntry{}; f.chain.Id = 13877; f.held.x = 4; f.primary.x = 30;
        check(!f.allowed(), "Blade Flurry centers footprint on caster instead of primary");
        f.caster.blockedLos.insert(f.held.id);
        check(f.allowed(), "extra-target attack respects native LOS");
        f.caster.blockedLos.clear(); f.held.friendly = true;
        check(f.allowed(), "friendly CC does not suppress extra-target activation");
        f.held.friendly = false; f.held.polymorph = false; f.held.root = true; f.held.immune = true;
        check(!f.allowed(), "immune rooted enemy still suppresses extra-target activation");
        f.held.root = false;
        check(f.allowed(), "extra-target activation immediately resumes after control ends");
        f.held.root = true; f.chain.Id = 999999;
        check(f.allowed(), "unrelated self buff is admitted");
    }
    {
        Fixture f;
        using namespace ai;
        check(!bossburst::AllowCast(&f.caster, &f.chain, nullptr, &f.primary),
              "actual cast prefix rejects unsafe automatic chain");
        check(!targetadmission::Allows(&f.caster, &f.chain, &f.primary, 7, true),
              "actual target prefix rejects unsafe direct chain");
        targetadmission::manual = true;
        check(bossburst::AllowCast(&f.caster, &f.chain, nullptr, &f.primary),
              "manual cast opener returns before chain guard");
        check(targetadmission::Allows(&f.caster, &f.chain, &f.primary, 7, true),
              "reserved manual direct opener returns before chain guard");
        check(targetadmission::Allows(&f.caster, &f.chain, &f.relay, 7, false, &f.primary),
              "manual native collateral retains original primary exemption");
        targetadmission::reserved = false;
        check(!targetadmission::Allows(&f.caster, &f.chain, &f.primary, 7, true),
              "unreserved manual target does not bypass chain guard");
        targetadmission::manual = false; targetadmission::reserved = true;
        check(!targetadmission::Allows(&f.caster, &f.chain, &f.relay, 7, false, &f.primary),
              "automatic native collateral checks footprint from original primary");
        targetadmission::manual = true;
        Item item;
        check(!bossburst::AllowCast(&f.caster, &f.chain, &item, &f.primary),
              "item cast does not inherit manual opener exemption");
        check(!bossburst::AllowCast(&f.caster, &f.chain, nullptr, &f.primary, 10),
              "item-cheat source id does not inherit manual opener exemption");
        targetadmission::utility = false;
        check(!targetadmission::Allows(&f.caster, &f.chain, &f.primary, 7, true),
              "manual target retains preceding utility admission");
        targetadmission::manual = false; targetadmission::utility = true;
        f.held.polymorph = false; f.held.root = false;
        check(bossburst::AllowCast(&f.caster, &f.chain, nullptr, &f.primary),
              "safe automatic cast passes actual admission prefix");
        check(targetadmission::Allows(&f.caster, &f.chain, &f.primary, 7, true),
              "safe automatic target passes actual admission prefix");
    }
    {
        for (uint32 id : {13877u, 33735u, 12328u, 18765u, 35429u}) {
            Fixture f;
            f.chain = SpellEntry{}; f.chain.Id = id; f.held.x = 4; f.held.polymorph = false;
            bool const blade = id == 13877 || id == 33735;
            auto proc = [&]() { return blade ? f.caster.HastePrefix(&f.chain, &f.primary)
                                             : f.caster.DummyPrefix(&f.chain, &f.primary); };
            GateAudit::expectedCaster = &f.caster; GateAudit::expectedPrimary = &f.primary;
            GateAudit::expectedBuff = &f.chain; GateAudit::calls = 0;
            Spell::BotTargetGateProvider() = &GateAudit::Allows;
            check(proc() == SPELL_AURA_PROC_OK && f.caster.selectionCalls == 1,
                  "active buff native proc selects extra target before CC: " + std::to_string(id));
            check(GateAudit::calls == 1 && GateAudit::exact,
                  "native proc invokes provider with original buff and victim: " + std::to_string(id));
            f.held.polymorph = true; GateAudit::calls = 0; f.caster.selectionCalls = 0;
            check(proc() == SPELL_AURA_PROC_FAILED && f.caster.selectionCalls == 0,
                  "CC appearing during active buff vetoes before native random selection: " + std::to_string(id));
            check(GateAudit::calls == 1 && GateAudit::exact,
                  "unsafe active proc actually calls wholecast admission: " + std::to_string(id));
            f.held.polymorph = false;
            check(proc() == SPELL_AURA_PROC_OK && f.caster.selectionCalls == 1,
                  "active buff native proc resumes as soon as CC expires: " + std::to_string(id));
            f.held.polymorph = true; Spell::BotTargetGateProvider() = nullptr;
            check(proc() == SPELL_AURA_PROC_OK && f.caster.selectionCalls == 2,
                  "unregistered bot provider preserves native proc: " + std::to_string(id));
        }
        Fixture f;
        f.chain = SpellEntry{}; f.chain.Id = 12328;
        SpellEntry copy; copy.Id = 12723;
        GateAudit::calls = 0; Spell::BotTargetGateProvider() = &GateAudit::Allows;
        check(f.caster.DummyPrefix(&f.chain, &f.primary, &copy) == SPELL_AURA_PROC_FAILED
              && GateAudit::calls == 0 && f.caster.selectionCalls == 0,
              "Sweeping Strikes copied attack retains native recursion protection");
        Spell::BotTargetGateProvider() = nullptr;
    }
    check(Player::finiteChargesConsumed == 0, "all helper jump-count previews preserve finite spellmod charges");
    std::cout << "checks=" << checks << " failures=" << failures << '\n';
    return failures ? 1 : 0;
}
