#include "playerbot/MaulgarTargetPolicy.h"
#include <cstdint>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>
#include <memory>
#include <utility>
#include <vector>
using uint32 = uint32_t;
using uint8 = uint8_t;
using ObjectGuid = unsigned;
namespace Movement { using PointsArray = std::vector<int>; }
enum { CLASS_HUNTER = 3 };
enum class MovementOwner { TrackedCone };
struct Motion { void ReserveBotMovement(MovementOwner) {} };
struct Group { unsigned GetId() const { return 42; } } group;
struct SpellEntry {};
struct PlayerbotAI;
struct Player;
struct Unit
{
    unsigned map = 565, entry = 0;
    Player* controller = nullptr;
    virtual ~Unit() = default;
    virtual bool IsPlayer() const { return false; }
    unsigned GetMapId() const { return map; }
    unsigned GetEntry() const { return entry; }
    Player const* GetControllingPlayer() const { return controller; }
};
struct Player : Unit
{
    unsigned guid = 0, klass = 0;
    bool melee = false, heal = false, combat = false, immune = false, eligible = true;
    Unit* pet = nullptr;
    PlayerbotAI* ai = nullptr;
    Motion motion;
    explicit Player(unsigned id = 0, unsigned cls = 0) : guid(id), klass(cls) { controller = this; }
    bool IsPlayer() const override { return true; }
    unsigned GetGUIDLow() const { return guid; }
    ObjectGuid GetObjectGuid() const { return guid; }
    unsigned getClass() const { return klass; }
    unsigned GetInstanceId() const { return 7; }
    Group* GetGroup() const { return &group; }
    Unit* GetPet() const { return pet; }
    PlayerbotAI* GetPlayerbotAI() const { return ai; }
    Motion* GetMotionMaster() { return &motion; }
    bool IsInCombat() const { return combat; }
    bool HasAura(unsigned) const { return false; }
    bool IsFriend(Unit* target) const { return target && target->IsPlayer(); }
};
struct PlayerbotAI
{
    Player* bot;
    explicit PlayerbotAI(Player* player) : bot(player) { player->ai = this; }
    Player* GetBot() const { return bot; }
    bool IsMelee(Player* bot) { return bot->melee; }
    static bool IsHeal(Player* bot) { return bot->heal; }
};
struct WorldTimer { static uint32 now; static uint32 getMSTime() { return now; } };
uint32 WorldTimer::now = 100;
struct Log { template<class... T> void outString(char const*, T...) {} } sLog;
namespace ai {
struct PossibleAttackTargetsValue
{
    static bool AllowsDamageTarget(Unit*, Player*);
    static bool AllowsTarget(Unit*, Player* bot) { return bot->eligible; }
    static bool IsImmuneToDamage(Unit*, Player* bot) { return bot->immune; }
};
@DAMAGE_TARGET@
namespace maulgaropening { struct Opening; }
namespace maulgarmovement {
struct Plan
{
    bool valid = true;
    std::map<unsigned, unsigned> owners, membership;
    std::map<unsigned, std::set<unsigned>> coOwners;
};
struct Preparation
{
    bool solved = true, opening = false;
    Plan plan;
    std::uint64_t generation = 1;
    std::uint64_t dutyGeneration = 1;
    std::shared_ptr<maulgaropening::Opening> coordinator;
} prep;
Preparation* CurrentPreparation(Player*) { return &prep; }
struct Tokens { std::uint64_t next = 0; std::uint64_t NextToken() { return ++next; } } tokens;
Tokens& Preparations() { return tokens; }
}
namespace encountergroup {
using Plan = maulgarmovement::Plan;
bool ReadyPlan(Player*, Plan&, std::map<unsigned,unsigned>*, bool*, std::uint64_t*);
}
namespace maulgaropening {
@STEP@
@OPENING@
std::map<unsigned, Player*> members;
unsigned events = 0;
Opening* Current(Player*)
{
    auto const& state = maulgarmovement::prep.coordinator;
    return !state || state->finished ? nullptr : state.get();
}
Player* Member(Player*, unsigned guid)
{
    auto it = members.find(guid);
    return it == members.end() ? nullptr : it->second;
}
void Schedule(Player*, std::uint64_t) { ++events; }
@START@
@OBSERVER@
@OPENING_ATTACK@
@OWNS_AI@
}
namespace encountergroup {
bool ReadyPlan(Player*, Plan& plan, std::map<unsigned,unsigned>* md, bool* automatic, std::uint64_t* generation)
{
    plan=maulgarmovement::prep.plan;
    std::vector<unsigned> hunters;
    for(auto const& m:plan.membership)
        if(Player* p=maulgaropening::Member(nullptr,m.first);p && p->getClass()==CLASS_HUNTER)hunters.push_back(m.first);
    if(!plan.valid || hunters.size()<3)return false;
    unsigned i=0;
    for(unsigned target:{18831u,18834u,18836u})(*md)[hunters[i++]]=plan.owners.at(target);
    *automatic=true;*generation=maulgarmovement::prep.dutyGeneration;
    return true;
}
}
namespace kaelthas { bool MayFocusPhoenix(Player*, Unit*) { return true; } }
namespace wizardofoz { bool ReservedLion(Player*, Unit*) { return false; } }
namespace operalovers { bool AllowsDamage(Player*, Unit*) { return true; } }
namespace delrissa { bool AllowsDamage(Player*, Unit*) { return true; } }
namespace malacrass { bool AllowsDamage(Player*, Unit*) { return true; } }
namespace gruul { bool ThreatHold(Player*, Unit*, bool&, bool* = nullptr) { return false; } }
namespace targetadmission {
@CONTROLLER@
@HELPER@
@ATTACK@
@SPELL_PREFIX@
}
}
unsigned assertions = 0;
void Check(bool pass, char const* message)
{
    ++assertions;
    if (!pass) throw std::runtime_error(message);
}
void TargetGates()
{
    using namespace ai;
    SpellEntry spell;
    Unit target, primary, pet;
    for (unsigned map : {565u, 530u})
        for (unsigned entry : {18831u, 18832u, 18834u, 18835u, 18836u, 19389u})
            for (bool melee : {false, true})
            {
                Player bot(100, CLASS_HUNTER); PlayerbotAI ai(&bot);
                bot.melee = melee; bot.pet = &pet; pet.controller = &bot;
                target.map = map; target.entry = entry;
                bool const restricted = map == 565 && (entry == 18832 || entry == 18835);
                Check(PossibleAttackTargetsValue::AllowsDamageTarget(&target, &bot) == !(restricted && melee), "melee selection");
                Check(targetadmission::AllowsAttack(&bot, &target) == !(restricted && melee), "player auto attack");
                Check(targetadmission::AllowsAttack(&pet, &target) == !restricted, "hunter pet attack");
                for (bool direct : {false, true})
                {
                    Check(targetadmission::Allows(&pet, &spell, &target, 7, direct, &primary) == !restricted, "pet spell / collateral");
                    Check(targetadmission::Allows(&bot, &spell, &target, 7, direct, &primary) == !(restricted && melee), "player spell / collateral");
                }
            }
    Player ranged(200, 9); PlayerbotAI ai(&ranged);
    target.map = 565; target.entry = 18832;
    Check(targetadmission::AllowsAttack(&ranged, &target), "mage / warlock ranged tank remains eligible");
    ranged.eligible = false;
    Check(!targetadmission::AllowsAttack(&ranged, &target), "existing target protection preserved");
    ranged.eligible = true; ranged.immune = true;
    Check(!PossibleAttackTargetsValue::AllowsDamageTarget(&target, &ranged), "existing immunity protection preserved");
    Unit human;
    Check(targetadmission::AllowsAttack(&human, &target), "uncontrolled actor unaffected");
}
void OpeningRolesAndNativeEdges()
{
    using namespace ai;
    using namespace ai::maulgaropening;
    std::map<unsigned, Player> roster;
    for (unsigned guid : {101u, 102u, 104u, 105u, 106u, 107u, 201u, 202u, 203u})
    {
        auto it = roster.emplace(guid, Player(guid, guid >= 201 ? CLASS_HUNTER : 9)).first;
        it->second.controller = &it->second;
        members[guid] = &it->second;
        maulgarmovement::prep.plan.membership[guid] = 0;
    }
    auto& prep = maulgarmovement::prep;
    prep.plan.owners = {{18831,101}, {18832,102}, {18834,104}, {18835,105}, {18836,106}};
    prep.plan.coOwners = {{18835,{105,107}}};
    Player* driver = members.at(101);
    Check(Start(driver), "valid opening starts");
    Opening* state = Current(driver);
    Check(state && prep.opening && events == 1, "one native event scheduled");
    Check(Start(driver) && events == 1, "opening is idempotent");
    Check(state->tanks.size() == 6 && state->steps.size() == 6, "six receivers and six ranged casters");
    for (unsigned guid : {101u,104u,106u})
        Check(state->tanks.count(guid) && !state->steps.count(guid), "physical tank never receives a pull cast or path");
    for (unsigned guid : {102u,105u,107u})
        Check(state->steps.at(guid).tank, "mage and both warlocks own ranged openers");
    Check(state->misdirection == std::map<unsigned,unsigned>{{201,101},{202,104},{203,106}}, "three hunters redirect to distinct physical tanks");
    for (unsigned guid : {201u,202u,203u})
        Check(!state->steps.at(guid).tank, "hunter is a pull caster, not a receiver");
    PlayerbotAI tankAi(driver);
    Check(OwnsAI(&tankAi), "physical tank waits before mage combat");
    Unit krosh; krosh.entry = 18832;
    Unit maulgar; maulgar.entry = 18831;
    WorldTimer::now = 1000;
    NativeCombatStart(members.at(102), &krosh);
    Check(state->mageEntered == 1000 && state->mageFirst, "mage native combat edge recorded");
    Check(state->entered.size() == 1 && OwnsAI(&tankAi), "mage edge does not fabricate receiver combat");
    WorldTimer::now = 1700; driver->combat = true;
    NativeCombatStart(driver, &maulgar);
    Check(state->entered.at(101) == 1700, "stationary physical receiver observed without an opener step");
    Check(!OwnsAI(&tankAi), "physical tank released only after native combat");
    NativeCombatStart(driver, &maulgar);
    Check(state->entered.size() == 2, "duplicate native edge ignored");
    prep.coordinator.reset(); prep.opening = false; driver->combat = false;
    Check(Start(driver), "second independent fixture starts");
    state = Current(driver);
    NativeCombatStart(members.at(201), &maulgar);
    Check(!state->mageFirst && state->failed && state->entered.empty(), "early hunter combat fails mage-first condition");
    prep.coordinator.reset(); members.clear();
}
int main()
{
    try
    {
        TargetGates();
        OpeningRolesAndNativeEdges();
        std::cout << "MaulgarCombatPolicy: " << assertions << " assertions passed\n";
        return 0;
    }
    catch (std::exception const& error)
    {
        std::cerr << "Assertion " << assertions << " failed: " << error.what() << '\n';
        return 1;
    }
}
