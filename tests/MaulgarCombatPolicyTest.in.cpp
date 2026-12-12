#include "playerbot/MaulgarTargetPolicy.h"
#include <cstdint>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>
using uint32 = uint32_t;
using int32 = std::int32_t;
using uint8 = uint8_t;
using ObjectGuid = unsigned;
namespace Movement { using PointsArray = std::vector<int>; }
enum { CLASS_HUNTER = 3 };
enum class MovementOwner { TrackedCone };
struct Motion { void ReserveBotMovement(MovementOwner) {} };
struct Group { unsigned GetId() const { return 42; } } group;
struct SpellEntry { unsigned Id = 0; bool positive = false; };
struct PlayerbotAI;
struct Player;
struct Unit
{
    unsigned map = 565, entry = 0;
    Player* controller = nullptr;
    virtual ~Unit() = default;
    virtual bool IsPlayer() const { return false; }
    virtual bool IsInCombat() const { return false; }
    unsigned GetMapId() const { return map; }
    unsigned GetEntry() const { return entry; }
    Player const* GetControllingPlayer() const { return controller; }
};
struct Player : Unit
{
    unsigned guid = 0, klass = 0;
    bool melee = false, heal = false, combat = false, immune = false, eligible = true, real = false;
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
    bool isRealPlayer() const { return real; }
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
namespace ai::encountergroup {
std::vector<unsigned> announcements;
void AnnounceCountdown(Player*,unsigned seconds) { announcements.push_back(seconds); }
}
@COUNTDOWN@
struct Log { template<class... T> void outString(char const*, T...) {} } sLog;
bool IsPositiveSpell(SpellEntry const* spell, Unit*, Unit*) { return spell->positive; }
namespace ai {
namespace pullback { bool HoldDps(Player*, Unit*) { return false; } }
namespace botmove { bool Reserve(Player* p, MovementOwner owner) { p->motion.ReserveBotMovement(owner); return true; } }
struct PossibleAttackTargetsValue
{
    static bool AllowsDamageTarget(Unit*, Player*, bool manualPull = false);
    static bool AllowsTarget(Unit*, Player* bot, bool = false) { return bot->eligible; }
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
Unit* krosh = nullptr;
Unit* Boss(Player*, unsigned) { return krosh; }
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
@WAIT_MAGE@
@RELEASE_MAGE@
@SPELL_OBSERVER@
void Finish(Player*,Opening& state,char const*) { state.failed=state.finished=true; }
void ScheduleReadyOpening(Player* driver)
{
    auto state=Current(driver);
    @SCHEDULE_READY@
}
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
    if(automatic)*automatic=true;
    if(generation)*generation=maulgarmovement::prep.dutyGeneration;
    return true;
}
}
namespace kaelthas { bool MayFocusPhoenix(Player*, Unit*) { return true; } }
namespace wizardofoz { bool ReservedLion(Player*, Unit*) { return false; } }
namespace operalovers { bool AllowsDamage(Player*, Unit*) { return true; } }
namespace delrissa { bool AllowsDamage(Player*, Unit*) { return true; } }
namespace malacrass { bool AllowsDamage(Player*, Unit*) { return true; } }
namespace gruul { bool ThreatHold(Player*, Unit*, bool&, bool* = nullptr) { return false; } }
namespace nightbane { bool AllowsSpell(Player*, SpellEntry const*) { return true; } }
namespace targetadmission {
bool AllowsUtility(Player*, SpellEntry const*, Unit*, uint8) { return true; }
bool AllowsPriorityControl(Player*, Unit*, SpellEntry const*, Unit*, uint8) { return true; }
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
    Check(encountergroup::announcements.empty(), "pre-staging start does not announce a premature countdown");
    state->steps.at(102).castMs=2500;
    ScheduleReadyOpening(driver);
    Check(state->scheduled && encounterpull::EndsAt(driver)==state->mageCombatAt && state->mageCombatAt==WorldTimer::now+10000,
        "ready scheduling and the announced countdown share exactly one deadline");
    Check(encountergroup::announcements==std::vector<unsigned>{10}, "ready opening announces ten seconds once");
    auto const initialTime=WorldTimer::now;
    WorldTimer::now+=7000;
    encounterpull::Tick(driver); encounterpull::Tick(driver);
    Check(encountergroup::announcements==std::vector<unsigned>({10,9,8,7,6,5,4,3}), "shared countdown fills every elapsed second once");
    WorldTimer::now=initialTime+12000;
    encounterpull::Tick(driver); encounterpull::Tick(driver);
    Check(encountergroup::announcements==std::vector<unsigned>({10,9,8,7,6,5,4,3,2,1}), "late final tick fills two and one without zero or duplicate");
    WorldTimer::now=initialTime;
    Check(state->steps.at(201).begin==0 && state->steps.at(102).begin==state->mageCombatAt-2500,
        "scheduled hunter waits for launch while mage retains native cast lead");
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
    maulgarmovement::krosh = &krosh;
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
    state->steps.at(105).contactMs=12000;
    ScheduleReadyOpening(driver);
    Check(state->mageCombatAt==WorldTimer::now+12250 && encounterpull::EndsAt(driver)==state->mageCombatAt,
        "long native lead extends the actual shared countdown deadline");
    Check(encountergroup::announcements.back()==13, "extended countdown announces its real remaining seconds");
    NativeCombatStart(members.at(201), &maulgar);
    Check(!state->mageFirst && state->failed && state->entered.empty(), "early hunter combat fails mage-first condition");

    // A countdown or cast start does not release a human opener's bot team.
    prep.coordinator.reset();
    members.at(102)->real = true;
    Check(Start(driver), "human mage opening starts");
    state = Current(driver);
    state->scheduled = true;
    Check(state->mageExternal && !state->steps.count(102), "human receives no bot cast step");
    for (auto const& step : state->steps)
        Check(WaitingForMage(*state,step.first), "all bot openers wait for human native launch");
    WorldTimer::now += 11000;
    Check(WaitingForMage(*state,201), "elapsed countdown never releases a late or cancelled human cast");
    SpellEntry spell{123,false}, positive{456,true};
    NativeSpellLaunched(members.at(105), &spell, &krosh);
    NativeSpellLaunched(members.at(102), &spell, &maulgar);
    NativeSpellLaunched(members.at(102), &positive, &krosh);
    Check(!state->mageLaunched, "other caster, wrong target and positive spell do not release");
    NativeSpellLaunched(members.at(102), &spell, &krosh);
    Check(state->mageLaunched == WorldTimer::now, "human hostile SPELL_GO releases bot openers");
    for (auto const& step : state->steps)
        Check(!WaitingForMage(*state,step.first) && step.second.begin == WorldTimer::now,
            "human release anchors every bot opener to the actual event");
    auto const released = state->mageLaunched;
    WorldTimer::now += 100;
    NativeSpellLaunched(members.at(102), &spell, &krosh);
    Check(state->mageLaunched == released, "duplicate SPELL_GO cannot reschedule openers");

    prep.coordinator.reset();
    Check(Start(driver), "human combat-edge fixture starts");
    state = Current(driver); state->scheduled = true;
    NativeCombatStart(members.at(102), &krosh);
    Check(state->mageLaunched == WorldTimer::now && state->mageEntered == WorldTimer::now,
        "human native combat edge also releases without fabricated combat");

    prep.coordinator.reset(); members.at(102)->real = false;
    // [2026-12-12] 玩家主T：由一只 bot 坦克驱动议会读秒；真人不是 opener，只作为接怪者/
    //   误导接收者，靠原生进战沿记录，不被自动移动或施法。
    members.at(101)->real = true;
    Check(Start(members.at(104)), "bot-driven opening with a human main tank starts");
    state = Current(members.at(104));
    Check(state->tanks.count(101) && !state->steps.count(101), "human main tank has no opener step");
    Check(state->misdirection.at(201) == 101, "hunter misdirects the human main tank");
    NativeCombatStart(members.at(102), &krosh);
    Check(state->mageEntered != 0, "bot mage still opens the council countdown");
    members.at(101)->combat = true;
    NativeCombatStart(members.at(101), &maulgar);
    Check(state->entered.count(101) == 1, "human main tank native combat edge recorded");
    members.at(101)->real = false;
    members.at(101)->combat = false;
    prep.coordinator.reset();
    // [2026-12-12] 玩家是其他职责（这里取误导猎人）：真人猎人不进 bot 的起手调度
    //   （没有 step、也不进误导表），其余 bot 猎人照常读数并保留自己的目标。
    members.at(201)->real = true;
    Check(Start(members.at(104)), "opening with a human hunter starts");
    state = Current(members.at(104));
    Check(!state->steps.count(201) && !state->misdirection.count(201), "human hunter is not scheduled");
    Check(state->steps.count(202) && state->steps.count(203), "the other hunters keep their steps");
    members.at(201)->real = false;
    prep.coordinator.reset();
    Check(Start(driver), "bot mage event fixture starts");
    state = Current(driver); state->scheduled = true; state->steps.at(102).spell = 123;
    state->steps.at(105).begin = 777;
    Check(WaitingForMage(*state,201) && !WaitingForMage(*state,105), "bot hunter waits while bot tank keeps planned timing");
    NativeSpellLaunched(members.at(102), &positive, &krosh);
    Check(!state->mageLaunched, "bot mage must use its planned spell");
    NativeSpellLaunched(members.at(102), &spell, &krosh);
    Check(state->steps.at(201).begin == WorldTimer::now && state->steps.at(105).begin == 777,
        "bot SPELL_GO releases hunters and preserves the other bot tank schedule");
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
