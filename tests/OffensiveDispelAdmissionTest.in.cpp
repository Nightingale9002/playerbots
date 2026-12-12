#include <cstdint>
#include <cmath>
#include <iostream>
#include <list>
#include <map>
#include <stdexcept>
#include <string>
#include <type_traits>
using uint8 = std::uint8_t;
using uint32 = std::uint32_t;
using ObjectGuid = unsigned;
@ENUMS@
constexpr uint8 EFFECT_MASK_ALL = 7;
constexpr unsigned MAX_EFFECT_INDEX = 3;
struct Item {};
struct SpellEntry {
    uint32 Id = 0, Dispel = DISPEL_MAGIC;
    uint32 Effect[3] = {}, EffectApplyAuraName[3] = {};
};
struct SpellAuraHolder {
    SpellEntry* spell;
    bool positive = true;
    SpellEntry const* GetSpellProto() const { return spell; }
    bool IsPositive() const { return positive; }
};
struct PlayerbotAI;
struct Unit {
    unsigned guid = 0, ignore = 0, type = TYPEID_UNIT;
    bool alive = true, world = true, friendly = false, casting = false;
    float distance = 10, priority = 0;
    mutable unsigned auraReads = 0;
    std::map<unsigned, SpellAuraHolder*> auras;
    bool IsAlive() const { return alive; }
    bool IsInWorld() const { return world; }
    unsigned GetTypeId() const { return type; }
    bool IsNonMeleeSpellCasted(bool, bool = false, bool = false) const { return casting; }
    auto const& GetSpellAuraHolderMap() const { ++auraReads; return auras; }
};
struct Player : Unit {
    unsigned klass = CLASS_MAGE;
    PlayerbotAI* ai = nullptr;
    Player() { type = TYPEID_PLAYER; }
    bool IsFriend(Unit* target) const { return target == this || (target && target->friendly); }
    unsigned getClass() const { return klass; }
    float GetDistance(Unit* target) const { return target->distance; }
    PlayerbotAI* GetPlayerbotAI() const { return ai; }
};
namespace ai {
namespace combatcooldowns {bool AllowCast(Player*,SpellEntry const*,bool,Unit*){return true;}}
namespace targetpolicy {
@TARGET_POLICY@
}
unsigned ignoreLookups = 0;
struct PossibleAttackTargetsValue {
    static targetpolicy::IgnoreMode IgnoreModeOf(Unit* unit) {
        ++ignoreLookups; return targetpolicy::FromStorage(unit->ignore);
    }
    static bool IsEngagedAttacker(Unit*, Player*) { return true; }
    static float PriorityRankOf(Unit* unit) { return unit->priority; }
    static bool AllowsTarget(Unit*, Player*) { return true; }
};
namespace targetadmission {
@UTILITY@
@DISPEL_GATE@
bool AllowsAoePrimary(Player*, SpellEntry const*, Unit*) { return true; }
bool IsManualOpening(Player*, Unit*, SpellEntry const*, Unit*) { return false; }
bool AssignedControl(Player*, Unit*, SpellEntry const*, Unit*) { return false; }
bool CanPrecastBanish(Player*, Unit*, SpellEntry const*, Unit*) { return false; }
bool AllowsVexallusSpell(Player*, Unit*, SpellEntry const*, Unit*, uint8) { return true; }
}
namespace maulgaropening { bool Reserved(Player*, Unit*, SpellEntry const*, Unit*) { return false; } }
namespace zuljin { bool AllowsEagleSpell(Player*, SpellEntry const*) { return true; } }
namespace vexallus { bool AllowsHealing(Player*, Unit*) { return true; } }
namespace dispelpolicy { bool AllowsCast(Player*, SpellEntry const*, Unit*) { return true; } }
namespace chaincc { bool Allows(Unit*, SpellEntry const*, Unit*) { return true; } }
namespace spelladmission { bool CanAffect(Player*, SpellEntry const*, Unit*) { return true; } }
namespace bossburst {
bool LongBurstAllowed(Player*,SpellEntry const*,bool){return true;}
bool OffensiveSpell(SpellEntry const*, bool) { return false; }
int ForEncounter(Player*) { return 0; }
bool Allows(int, bool) { return true; }
}
namespace dw { float Get(char const* name) { return std::string(name) == "dispel.distance" ? -1.f : 1.f; } }
namespace mage {
static constexpr uint32 kExcludedBeastShapeSpellIds[] = {33499u, 33949u};
@EXCLUDED_BUFF@
@EXCLUDED_TARGET@
}
struct AttackAction { static bool WaitingForTankThreat(PlayerbotAI*, Player*, Unit*) { return false; } };
struct Event {};
class DispelEnemyAction {
    PlayerbotAI* ai;
public:
    explicit DispelEnemyAction(PlayerbotAI* actor) : ai(actor) {}
    bool isPossible();
    bool Execute(Event&);
};
Unit* FindDispelEnemy(PlayerbotAI*, std::string&, bool = false);
}
bool IsPositiveSpell(SpellEntry const*, Player*, Unit*) { return false; }
namespace ai::bossburst {
@NATIVE_GATE@
}
template<class T> struct Value { T value{}; T Get() { return value; } };
struct Context {
    Value<std::list<ObjectGuid>> targets;
    Value<uint32> selectedSpell;
    std::map<std::string, unsigned> ids;
    template<class T> Value<T>* GetValue(std::string const&, std::string const& name = {}) {
        if constexpr (std::is_same_v<T, uint32>) {
            selectedSpell.value = ids[name]; return &selectedSpell;
        } else return &targets;
    }
};
struct Facade {
    std::map<unsigned, SpellEntry> spells;
    SpellEntry const* LookupSpellInfo(unsigned id) {
        auto it = spells.find(id); return it == spells.end() ? nullptr : &it->second;
    }
} sServerFacade;
struct PlayerbotAI {
    Player* bot;
    Context context;
    std::map<unsigned, Unit*> units;
    unsigned probes = 0, prepared = 0, gcd = 0, delay = 0, replacements = 0;
    bool usefulCast = true;
    explicit PlayerbotAI(Player* actor) : bot(actor) { bot->ai = this; }
    Player* GetBot() const { return bot; }
    Context* GetAiObjectContext() { return &context; }
    Unit* GetUnit(unsigned guid) { auto it = units.find(guid); return it == units.end() ? nullptr : it->second; }
    bool IsRealPlayer() const { return false; }
    bool CanCastSpell(std::string const& name, Unit* target, uint8) {
        ++probes;
        return ai::bossburst::AllowCast(bot, sServerFacade.LookupSpellInfo(context.ids[name]), nullptr, target);
    }
    bool CastSpell(std::string const& name, Unit* target) {
        return CastSpellBody(context.ids[name], target, nullptr, true, nullptr);
    }
    bool CastSpellBody(uint32, Unit*, Item*, bool, uint32*);
};
namespace ai::dpsfsm { bool IsForbiddenRankOneHeal(uint32) { return false; } }
using namespace ai;
@BODY_PREFIX@
@SELECTOR@
unsigned checks = 0;
void Check(bool pass, char const* message) { ++checks; if (!pass) throw std::runtime_error(message); }
void Run() {
    Player bot; PlayerbotAI actor(&bot);
    SpellEntry steal{30449}; steal.Effect[0] = SPELL_EFFECT_STEAL_BENEFICIAL_BUFF;
    SpellEntry purge{370}; purge.Effect[0] = SPELL_EFFECT_DISPEL;
    SpellEntry frostbolt{27072}; frostbolt.Effect[0] = SPELL_EFFECT_SCHOOL_DAMAGE;
    sServerFacade.spells = {{30449, steal}, {370, purge}, {27072, frostbolt}};
    actor.context.ids = {{"spellsteal",30449}, {"dispel magic",370}, {"purge",370}, {"tranquilizing shot",370}, {"frostbolt",27072}};
    Unit ignored, legal, friendTarget;
    ignored.guid = 1; ignored.ignore = 64; ignored.priority = 1000;
    legal.guid = 2; friendTarget.friendly = true; friendTarget.ignore = 64;
    SpellEntry magicAura{11838}, enrageAura{999}; enrageAura.Dispel = DISPEL_ENRAGE;
    SpellAuraHolder magic{&magicAura}, enrage{&enrageAura};
    ignored.auras = {{1,&magic}, {2,&enrage}}; legal.auras = ignored.auras;
    actor.units = {{1,&ignored}, {2,&legal}};
    actor.context.targets.value = {1,2};
    for (unsigned klass : {CLASS_MAGE, CLASS_PRIEST, CLASS_SHAMAN, CLASS_HUNTER}) {
        bot.klass = klass;
        for (bool castable : {false,true}) {
            std::string name;
            auto const probes = actor.probes, reads = ignored.auraReads;
            Check(FindDispelEnemy(&actor,name,castable) == &legal, "ignored target cannot outrank a legal dispel target");
            Check(ignored.auraReads == reads, "ignore rejection precedes aura enumeration");
            Check(actor.probes-probes == unsigned(castable), "ignored target never reaches a native capability probe");
        }
    }
    bot.klass = CLASS_MAGE;
    actor.context.targets.value = {1};
    DispelEnemyAction action(&actor); Event event;
    Check(!action.isPossible(), "all-ignored candidates make the public action impossible");
    Check(!action.Execute(event), "all-ignored execution submits no cast");
    Check(actor.prepared == 0 && actor.gcd == 0 && actor.delay == 0 && actor.replacements == 0 && actor.usefulCast,
        "invalid utility preserves current cast, GCD and AI wait");
    Check(!actor.CastSpell("spellsteal", &ignored), "direct public cast is rejected before preparation");
    Check(actor.prepared == 0 && actor.usefulCast, "direct rejection preserves useful channel");
    Check(!bossburst::AllowCast(&bot,&steal,nullptr,&ignored), "native/FSM gate also rejects ignored explicit target");
    for (unsigned mode=0; mode<=127; ++mode) {
        ignored.ignore = mode;
        Check(targetadmission::AllowsDispelTarget(&bot,&steal,&ignored,7) == !(mode&64), "steal shares final ignore64 policy");
        Check(targetadmission::AllowsDispelTarget(&bot,&purge,&ignored,7) == !(mode&64), "offensive dispel shares ignore64 policy");
        Check(targetadmission::AllowsDispelTarget(&bot,&purge,&friendTarget,7), "friendly dispel remains admitted");
        auto const lookups = ignoreLookups;
        Check(targetadmission::AllowsDispelTarget(&bot,&frostbolt,&ignored,7), "damage is not forbidden by dispel policy");
        Check(ignoreLookups == lookups, "ordinary damage does not add an ignore lookup");
    }
    ignored.ignore = 64;
    Check(targetadmission::AllowsDispelTarget(&bot,&steal,&ignored,2), "masked-out dispel effect does not reject");
    SpellEntry secondary = steal; secondary.Effect[0] = 0; secondary.Effect[2] = SPELL_EFFECT_STEAL_BENEFICIAL_BUFF;
    Check(!targetadmission::AllowsDispelTarget(&bot,&secondary,&ignored,4), "later dispel effect is covered");
    Check(actor.CastSpell("frostbolt",&ignored), "normal output continues after rejected utility");
    Check(actor.prepared == 1 && actor.gcd == 1, "only normal output commits one native preparation");
    actor.prepared = actor.gcd = actor.replacements = 0; actor.usefulCast = true;
    actor.context.targets.value = {2};
    Check(action.isPossible() && action.Execute(event), "legal public spellsteal remains usable");
    Check(actor.prepared == 1 && actor.gcd == 1, "legal dispel submits exactly once");
    SpellEntry excluded{33499}; SpellAuraHolder beast{&excluded}; legal.auras[3] = &beast;
    Check(!action.isPossible(), "existing excluded beast-shape target protection remains");
}
int main() {
    try { Run(); std::cout << "OffensiveDispelAdmission: " << checks << " checks passed\n"; }
    catch (std::exception const& e) { std::cerr << "Check " << checks << ": " << e.what() << '\n'; return 1; }
}
