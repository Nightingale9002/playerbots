// Dependency stubs exercise the production estimator, without a map/DBC server.
// Build from PlayerBots: g++ -std=c++17 -Wall -Wextra -Werror -I. tests/HealCastEstimateTest.cpp -o /tmp/heal-estimate-test
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <list>
#include <utility>
#include <vector>

using uint8 = std::uint8_t;
using uint32 = std::uint32_t;
using int32 = std::int32_t;
enum SpellEffectIndex { EFFECT_INDEX_0, EFFECT_INDEX_1, EFFECT_INDEX_2, MAX_EFFECT_INDEX };
enum SpellModOp { SPELLMOD_DAMAGE, SPELLMOD_SPELL_BONUS_DAMAGE, SPELLMOD_ALL_EFFECTS,
    SPELLMOD_EFFECT1, SPELLMOD_EFFECT2, SPELLMOD_EFFECT3, SPELLMOD_RADIUS,
    SPELLMOD_JUMP_TARGETS, SPELLMOD_EFFECT_PAST_FIRST, SPELLMOD_COST };
enum { SPELL_EFFECT_HEAL = 10, SPELL_EFFECT_APPLY_AURA = 6, SPELL_AURA_PERIODIC_HEAL = 8,
    SPELL_AURA_ADD_FLAT_MODIFIER, SPELL_AURA_ADD_PCT_MODIFIER,
    TARGET_UNIT_CASTER = 1, TARGET_UNIT_FRIEND = 21,
    TARGET_ENUM_UNITS_PARTY_WITHIN_CASTER_RANGE = 20, TARGET_UNIT_FRIEND_CHAIN_HEAL = 45,
    SPELLFAMILY_PRIEST = 6, SPELLFAMILY_PALADIN = 10, SPELLFAMILY_SHAMAN = 11,
    SPELLFAMILY_DRUID = 7, TYPEID_PLAYER = 4, TYPEID_UNIT = 3, DIST_CALC_NONE = 0, HEAL = 0 };
constexpr float AOE_LEEWAY = 2.0f;
struct SpellEntry
{
    uint32 Id = 100, SpellFamilyName = SPELLFAMILY_PRIEST, TargetAuraState = 0, MaxAffectedTargets = 0;
    uint32 maxLevel = 0, baseLevel = 1, spellLevel = 1, rangeIndex = 1;
    uint32 Effect[3]{}, EffectImplicitTargetA[3]{}, EffectImplicitTargetB[3]{}, EffectApplyAuraName[3]{};
    uint32 EffectRadiusIndex[3]{}, EffectChainTarget[3]{};
    int32 EffectBaseDice[3]{}, EffectDieSides[3]{};
    float EffectRealPointsPerLevel[3]{}, EffectDicePerLevel[3]{}, EffectPointsPerComboPoint[3]{};
    float DmgMultiplier[3] = { 1.0f, 1.0f, 1.0f };
    bool channel = false;
};
bool IsAuraApplyEffect(SpellEntry const* info, SpellEffectIndex effect) { return info->Effect[effect] == SPELL_EFFECT_APPLY_AURA; }
bool IsChanneledSpell(SpellEntry const* info) { return info->channel; }
struct SpellModifier { bool isFinite = false; SpellModOp op = SPELLMOD_DAMAGE; };
struct Aura { SpellModifier* mod = nullptr; SpellModifier* GetSpellModifier() { return mod; } };
struct Group;
struct Player;
struct Pet;
struct Unit
{
    virtual ~Unit() = default;
    uint32 health = 1000, maximum = 1000, type = TYPEID_UNIT;
    float x = 0.0f, y = 0.0f, takenMultiplier = 1.0f;
    bool alive = true, world = true, sameMap = true, friendly = true, valid = true;
    bool noLos = false, ignoreLos = false, immune = false;
    Group* group = nullptr;
    bool IsAlive() const { return alive; }
    bool IsInWorld() const { return world; }
    bool IsInMap(Unit*) const { return sameMap; }
    uint32 GetTypeId() const { return type; }
    uint32 GetHealth() const { return health; }
    uint32 GetMaxHealth() const { return maximum; }
    float GetHealthPercent() const { return 100.0f * health / maximum; }
    bool CanAssistSpell(Unit* target, SpellEntry const*) const { return target->friendly; }
    bool IsInGroup(Unit* target) const { return group && group == target->group; }
    float GetDistance(Unit* target, bool, int) const { return (x-target->x)*(x-target->x)+(y-target->y)*(y-target->y); }
    bool IsWithinDistInMap(Unit* target, float radius) const { return target->sameMap && GetDistance(target,true,0) <= radius*radius; }
    bool IsWithinLOSInMap(Unit* target, bool) const { return !target->noLos && !noLos; }
    bool IgnoreLosWhenCastingOnMe() const { return ignoreLos; }
    bool IsImmuneToSpellEffect(SpellEntry const*, SpellEffectIndex, bool) const { return immune; }
    bool IsImmuneToSpell(SpellEntry const*, bool, uint8, Unit*) const { return immune; }
    uint32 SpellHealingBonusTaken(Unit*, SpellEntry const*, SpellEffectIndex, uint32 amount, int) const
    { return uint32(amount * takenMultiplier); }
};
struct Creature : Unit { Unit* owner = nullptr; Unit* GetOwner(void*, bool) { return owner; } };
struct Pet : Creature {};
struct GroupReference
{
    Player* player = nullptr; GroupReference* following = nullptr;
    GroupReference* next() { return following; }
    Player* getSource() { return player; }
};
struct Group { std::vector<GroupReference> refs; GroupReference* GetFirstMember() { return refs.empty() ? nullptr : &refs[0]; } };
struct Player : Unit
{
    Player() { type = TYPEID_PLAYER; }
    uint8 subgroup = 0;
    uint32 rank = 350;
    bool moving = false, walking = false;
    float doneMultiplier = 1.0f, doneFlat = 0.0f, radiusBonus = 0.0f;
    uint32 jumpBonus = 0;
    int nonPreviewMods = 0, bonusCalls = 0;
    Pet* pet = nullptr;
    std::vector<Aura*> modifiers;
    Group* GetGroup() { return group; }
    uint8 GetSubGroup() const { return subgroup; }
    Pet* GetPet() { return pet; }
    uint32 GetSpellRank(SpellEntry const*) { return rank; }
    bool IsMoving() const { return moving; }
    bool IsWalking() const { return walking; }
    std::vector<Aura*> const& GetAurasByType(int) const { return modifiers; }
    template<class T> void ApplySpellMod(uint32, SpellModOp op, T& value, bool finalUse)
    {
        if (finalUse) ++nonPreviewMods;
        if (op == SPELLMOD_RADIUS) value += T(radiusBonus);
        if (op == SPELLMOD_JUMP_TARGETS) value += T(jumpBonus);
    }
    uint32 SpellHealingBonusDone(Unit*, SpellEntry const*, SpellEffectIndex, int32 amount, int)
    { ++bonusCalls; return uint32(std::max(0.0f, amount * doneMultiplier + doneFlat)); }
};
using UnitList = std::list<Unit*>;
struct Spell
{
    Player* caster; SpellEntry const* m_spellInfo;
    int32 m_currentBasePoints[3] = { 100, 100, 100 };
    Unit* target = nullptr;
    struct Targets { Unit* unit = nullptr; Unit* getUnitTarget() { return unit; } } m_targets;
    bool script = false;
    Spell(Player* bot, SpellEntry const* info, Unit* unit) : caster(bot), m_spellInfo(info), target(unit) { m_targets.unit = unit; }
    Player* GetCaster() { return caster; }
    Player* GetAffectiveCaster() { return caster; }
    void* GetSpellScript() { return script ? this : nullptr; }
    bool CheckTarget(Unit* unit, SpellEffectIndex, bool, bool) const { return unit->valid; }
};
struct RadiusEntry { float value = 30.0f; };
struct RadiusStore { RadiusEntry entry; RadiusEntry const* LookupEntry(uint32) { return &entry; } } sSpellRadiusStore, sSpellRangeStore;
float GetSpellRadius(RadiusEntry const* entry) { return entry->value; }
float GetSpellMaxRange(RadiusEntry const* entry) { return entry->value; }
struct SpellTargetMgr { static float GetJumpRadius(uint32) { return 10.0f; } };
struct LowestHPNearestOrder
{
    Unit* previous;
    explicit LowestHPNearestOrder(Unit* unit) : previous(unit) {}
    bool operator()(Unit* a, Unit* b) const
    {
        if (a->GetHealthPercent() == b->GetHealthPercent())
            return previous->GetDistance(a,true,0) < previous->GetDistance(b,true,0);
        return a->GetHealthPercent() < b->GetHealthPercent();
    }
};
namespace MaNGOS
{
    struct AnyFriendlyOrGroupMemberUnitInUnitRangeCheck
    {
        Player* caster; Unit* primary; Group* group; SpellEntry const* spell; float range;
        AnyFriendlyOrGroupMemberUnitInUnitRangeCheck(Player* c, Unit* t, Group* g, SpellEntry const* s, float r)
            : caster(c), primary(t), group(g), spell(s), range(r) {}
        bool operator()(Unit* unit) const
        { return unit->alive && primary->IsWithinDistInMap(unit,range) && caster->CanAssistSpell(unit,spell) && (!group || unit->group == group); }
    };
    template<class Check> struct UnitListSearcher
    {
        UnitList& list; Check& check;
        UnitListSearcher(UnitList& values, Check& filter) : list(values), check(filter) {}
    };
}
std::vector<Unit*> worldUnits;
struct Cell
{
    template<class Visitor> static void VisitAllObjects(Player*, Visitor& visitor, float, bool dontLoad)
    {
        if (!dontLoad) std::abort();
        for (Unit* unit : worldUnits) if (visitor.check(unit)) visitor.list.push_back(unit);
    }
};
#define PLAYERBOT_HEAL_CAST_ESTIMATE_TEST
#include "playerbot/HealCastEstimate.h"
#include "playerbot/strategy/DpsFsmPolicy.h"

int assertions = 0;
void Check(bool value, char const* message)
{
    ++assertions;
    if (!value) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}
bool Near(float a, float b) { return std::abs(a-b) < 0.01f; }
void Party(Group& group, std::initializer_list<Player*> players)
{
    group.refs.clear();
    for (Player* player : players) { player->group = &group; group.refs.push_back({player,nullptr}); }
    for (std::size_t i=1; i<group.refs.size(); ++i) group.refs[i-1].following = &group.refs[i];
}
SpellEntry Direct(uint32 mode = TARGET_UNIT_FRIEND)
{
    SpellEntry info; info.Effect[0] = SPELL_EFFECT_HEAL; info.EffectImplicitTargetA[0] = mode; return info;
}
int main()
{
    using ai::healcast::Estimate;
    Player bot, patient; patient.health = 960;
    SpellEntry direct = Direct(); Spell cast(&bot,&direct,&patient);
    auto e = Estimate(&bot,&cast,500,{{&patient,40.0f}});
    Check(e.supported && Near(e.raw,100) && Near(e.effective,60), "remaining-time injury adds to actual deficit");
    Check(bot.nonPreviewMods == 0, "all estimator spellmod applications are previews");
    patient.takenMultiplier = 0.5f; bot.doneMultiplier = 2.0f;
    e = Estimate(&bot,&cast,500,{});
    Check(Near(e.raw,100) && Near(e.effective,40), "done and target-specific taken bonuses are applied");
    bot.doneMultiplier = patient.takenMultiplier = 1.0f;
    direct.EffectBaseDice[0]=1; direct.EffectDieSides[0]=11;
    Check(ai::healcast::MeanBase(&bot,&cast,EFFECT_INDEX_0)==105, "dice mean replaces random roll");
    direct.EffectBaseDice[0]=11; direct.EffectDieSides[0]=1;
    Check(ai::healcast::MeanBase(&bot,&cast,EFFECT_INDEX_0)==100, "core sides-one case adds baseDice, without a range");
    direct.EffectBaseDice[0]=-9; direct.EffectDieSides[0]=-1;
    Check(ai::healcast::MeanBase(&bot,&cast,EFFECT_INDEX_0)==104, "negative dice endpoints use the same ordered-range mean");
    direct.EffectBaseDice[0]=1; direct.EffectDieSides[0]=11;
    direct.EffectRealPointsPerLevel[0]=2; direct.EffectDicePerLevel[0]=1;
    direct.spellLevel=60; direct.maxLevel=65;
    Check(ai::healcast::MeanBase(&bot,&cast,EFFECT_INDEX_0)==117, "caster level is clamped before level-based base and dice");
    direct = Direct();

    // Binding heal is two different effects, not two copies of their sum.
    SpellEntry binding = Direct(); binding.Effect[1]=SPELL_EFFECT_HEAL;
    binding.EffectImplicitTargetA[1]=TARGET_UNIT_CASTER;
    Spell link(&bot,&binding,&patient); link.m_currentBasePoints[1]=200;
    patient.health=900; bot.health=1000;
    e=Estimate(&bot,&link,500,{});
    Check(e.supported && Near(e.raw,300) && Near(e.effective,100), "binding heal includes full caster and injured ally independently");
    link.m_targets.unit=&bot; bot.health=850;
    e=Estimate(&bot,&link,500,{});
    Check(Near(e.raw,300) && Near(e.effective,150), "multiple effects on one patient share one health deficit");

    Player ally, otherSubgroup, far; Pet pet;
    Group party; Party(party,{&bot,&patient,&ally,&otherSubgroup,&far});
    otherSubgroup.subgroup=1; far.x=31; ally.pet=&pet; pet.group=&party;
    bot.health=1000; patient.health=900; ally.health=1000; pet.health=950;
    SpellEntry prayer=Direct(TARGET_ENUM_UNITS_PARTY_WITHIN_CASTER_RANGE);
    prayer.EffectRadiusIndex[0]=1; Spell aoe(&bot,&prayer,&patient);
    e=Estimate(&bot,&aoe,500,{});
    Check(e.supported && Near(e.raw,400) && Near(e.effective,150), "party heal uses caster subgroup, pets, full members and caster-centred radius");
    ally.health=900; pet.health=1000;
    e=Estimate(&bot,&aoe,500,{});
    ai::dpsfsm::policy::DirectHealCancelInput groupInput;
    groupInput.singleTargetDirect=true; groupInput.remainingMs=500;
    groupInput.expectedHeal=e.raw; groupInput.projectedDeficit=e.effective;
    Check(Near(e.raw,400) && Near(e.effective,200)
        && !ai::dpsfsm::policy::ShouldCancelDirectHeal(groupInput), "multiple injured party members at exactly 50 percent retain the cast");
    patient.health=901; e=Estimate(&bot,&aoe,500,{});
    groupInput.projectedDeficit=e.effective;
    Check(Near(e.effective,199) && ai::dpsfsm::policy::ShouldCancelDirectHeal(groupInput), "aggregate party healing below 50 percent cancels");
    patient.health=900; ally.health=1000; pet.health=950;
    bot.radiusBonus=1;
    e=Estimate(&bot,&aoe,500,{});
    Check(Near(e.raw,500), "radius spellmod includes a member on its new boundary");
    bot.radiusBonus=0; bot.moving=true;
    Check(Near(Estimate(&bot,&aoe,500,{}).raw,500), "moving caster uses the core AOE leeway");
    bot.moving=false;

    // A low-health chain candidate out of hop range must not hide a reachable one.
    Player primary, lowest, next, last, stranger;
    Party(party,{&bot,&primary,&lowest,&next,&last});
    primary.x=0; primary.health=900; lowest.x=25; lowest.health=10;
    next.x=8; next.health=100; last.x=17; last.health=200;
    stranger.x=1; stranger.health=1;
    bot.x=-20; worldUnits={&primary,&lowest,&next,&last,&stranger};
    SpellEntry chain=Direct(TARGET_UNIT_FRIEND_CHAIN_HEAL);
    chain.EffectChainTarget[0]=3; chain.DmgMultiplier[0]=0.5f;
    Spell bounce(&bot,&chain,&primary);
    e=Estimate(&bot,&bounce,500,{});
    Check(e.supported && Near(e.raw,175) && Near(e.effective,175), "chain walks reachable low-HP targets with 1,1/2,1/4 weights and group filtering");
    last.noLos=true;
    e=Estimate(&bot,&bounce,500,{});
    Check(Near(e.raw,150), "chain LOS failure prevents the third hop");
    last.noLos=false; next.valid=false;
    e=Estimate(&bot,&bounce,500,{});
    Check(Near(e.raw,125), "post-selection target failure retains attenuation and does not retarget");
    next.valid=true;
    primary.group=nullptr; stranger.group=nullptr;
    worldUnits={&primary,&stranger};
    e=Estimate(&bot,&bounce,500,{});
    Check(Near(e.raw,150), "ungrouped primary uses the core assistable-world candidate path");

    SpellEntry regrowth=Direct(); regrowth.Effect[1]=SPELL_EFFECT_APPLY_AURA;
    regrowth.EffectApplyAuraName[1]=SPELL_AURA_PERIODIC_HEAL;
    Spell hot(&bot,&regrowth,&patient);
    e=Estimate(&bot,&hot,500,{});
    Check(e.supported && Near(e.raw,100), "Regrowth only includes its direct effect");
    regrowth.Effect[0]=0;
    Check(!Estimate(&bot,&hot,500,{}).supported, "pure HoT has no cancellable direct estimate");
    regrowth=Direct(); regrowth.channel=true;
    Check(!Estimate(&bot,&hot,500,{}).supported, "channeled healing is excluded");
    regrowth.channel=false; hot.script=true;
    Check(!Estimate(&bot,&hot,500,{}).supported, "scripted casts retain their own semantics");
    hot.script=false;
    SpellModifier finite{true,SPELLMOD_DAMAGE}; Aura aura{&finite}; bot.modifiers={&aura};
    int const before=bot.bonusCalls;
    Check(!Estimate(&bot,&hot,500,{}).supported && bot.bonusCalls==before, "finite healing buffs never reach a consuming bonus API");
    finite.op=SPELLMOD_COST;
    Check(Estimate(&bot,&hot,500,{}).supported, "finite cost-only buffs do not disable the pure healing observation");
    bot.modifiers.clear(); bot.group=nullptr;

    // Feed actual estimated values to the production policy for the strict 50% edge.
    patient.health=951; cast.m_targets.unit=&patient;
    for (uint32 deficit : {49u,50u,51u})
    {
        patient.health=1000-deficit; e=Estimate(&bot,&cast,500,{});
        ai::dpsfsm::policy::DirectHealCancelInput input;
        input.singleTargetDirect=true; input.remainingMs=500; input.targetHpPct=99;
        input.expectedHeal=e.raw; input.projectedDeficit=e.effective; input.minEffectiveFraction=0.5f;
        Check(ai::dpsfsm::policy::ShouldCancelDirectHeal(input)==(deficit<50), "strictly over 50 percent overheal cancels; equality stays");
    }
    Check(bot.nonPreviewMods==0, "all target models preserve spellmod preview mode");
    std::cout << "PASS HealCastEstimate assertions=" << assertions << '\n';
}
