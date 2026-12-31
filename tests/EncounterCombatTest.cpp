// c++ -std=c++17 tests/EncounterCombatTest.cpp -o /tmp/encounter-test && /tmp/encounter-test
#include <cstdint>
using uint32 = std::uint32_t;
using uint64 = std::uint64_t;
#include "../playerbot/encounters/kargath/kargath.h"
#include "../playerbot/TargetCastAdmission.h"
#include "../playerbot/BossBurstControl.h"
#include "../playerbot/EncounterCombat.h"
#include "../playerbot/EncounterPullCountdown.h"
#include "../playerbot/encounters/morogrim/morogrim.h"
#include "../playerbot/QuagmirranGeometry.h"
#include <type_traits>
#include <cstdio>

using namespace ai::encountercombat;

using CastCheck = ai::targetadmission::EncounterSpell;
static_assert(std::is_aggregate_v<CastCheck>);
static_assert(std::is_same_v<decltype(&CastCheck::Opening), std::optional<bool> (CastCheck::*)() const>);
static_assert(std::is_same_v<decltype(&CastCheck::PriorityTarget), decltype(&CastCheck::Opening)>);
static_assert(std::is_same_v<decltype(&CastCheck::ReservedTarget), std::optional<bool> (CastCheck::*)(bool) const>);
static_assert(std::is_same_v<decltype(&RescueNova), bool (*)(Player*, Unit*)>);

// A positive exemption only short-circuits a non-immune spell.
// A hold always wins, including when the actor needs no threat monitoring.
static_assert(!ThreatDecision{}.Applies() && !ThreatDecision{}.OverridesSpell(false));
static_assert(!ThreatDecision{}.OverridesSpell(true));
static_assert(ThreatDecision{ThreatAction::Allow, false}.OverridesSpell(false));
static_assert(!ThreatDecision{ThreatAction::Allow, true}.OverridesSpell(true));
static_assert(ThreatDecision{ThreatAction::Hold, false}.OverridesSpell(true));
static_assert(ThreatDecision{ThreatAction::Hold, true}.Holds());

static_assert(ai::kargath::Matches(540, 16808));
static_assert(!ai::kargath::Matches(540, 16809));
static_assert(!ai::kargath::Matches(541, 16808));

// Check the server callback and default arguments without linking the game.
using CastGate = bool (*)(Unit*, SpellEntry const*, Item*, Unit*, std::uint32_t);
static_assert(std::is_same_v<decltype(&ai::bossburst::AllowCast), CastGate>);
static_assert(std::is_same_v<decltype(ai::targetadmission::AllowsAttack(nullptr, nullptr)), bool>);
static_assert(std::is_same_v<decltype(ai::targetadmission::Allows(nullptr, nullptr, nullptr, 0, true)), bool>);
static_assert(std::is_same_v<decltype(ai::bossburst::OffensiveSpell(nullptr, false)), bool>);

// A surfacing boss returns control to the rotation when no island add is
// available. During submerge the same miss must hold all normal targeting.
static_assert(DamageMode(false, false, false) == FocusMode::Default);
static_assert(DamageMode(false, true, false) == FocusMode::Hold);
static_assert(DamageMode(true, true, false) == FocusMode::Single);
static_assert(DamageMode(true, false, false) == FocusMode::Single);
static_assert(DamageMode(true, false, true) == FocusMode::AreaFirst);
static_assert(DamageMode(false, true, true) == FocusMode::Hold);
static_assert(!TankAssignment{}.ownsTargets);
static_assert(TankAssignment{true, nullptr}.ownsTargets);

static_assert(RedirectResult(false, false) == Redirect::Default);
static_assert(RedirectResult(true, false) == Redirect::Hold);
static_assert(RedirectResult(true, true) == Redirect::Cast);
static_assert(AssignedPickup(0.f) == Pickup::Wait);
static_assert(AssignedPickup(0.01f) == Pickup::Proceed);
static_assert(PeriodicTickDue(-1, 0, 0));
static_assert(!PeriodicTickDue(0, -1, 0));
static_assert(PeriodicTickDue(1400, 1400, 1400));
static_assert(!PeriodicTickDue(1401, 2000, 1400));
static_assert(!PeriodicTickDue(1400, 1399, 1400));

static_assert(ReserveSoulstone(0,false) && ReserveSoulstone(1,false) && !ReserveSoulstone(2,false));
static_assert(ReserveSoulstone(0,true) && !ReserveSoulstone(1,true));
static_assert(SoulstonePriority(true, true, false, false, false, false) == SoulstoneRole::Preferred);
static_assert(SoulstonePriority(true, false, false, true, false, false) == SoulstoneRole::Skip);
static_assert(SoulstonePriority(true, false, true, false, false, false) == SoulstoneRole::Skip);
static_assert(SoulstonePriority(false, true, false, false, false, false) == SoulstoneRole::Skip);
static_assert(SoulstonePriority(false, false, false, false, true, false) == SoulstoneRole::Healer);
static_assert(SoulstonePriority(false, false, false, false, false, true) == SoulstoneRole::Tank);
static_assert(SoulstoneRole::Preferred < SoulstoneRole::Healer && SoulstoneRole::Healer < SoulstoneRole::Tank);

// Five overlapping item casts, as in the raid log. Index 0 is the
// resistance tank. Four other warlocks start before the tank can cast.
static bool DifferentRecipients()
{
    bool pending[6]{}, covered[6]{};
    auto pick = [&](bool self)
    {
        int selected = -1;
        auto best = SoulstoneRole::Skip;
        for (int i = 0; i < 6; ++i)
        {
            auto const rank = SoulstonePriority(i == 0, self && i == 0,
                covered[i], pending[i], i > 0 && i < 5, i == 5);
            if (rank < best)
            {
                selected = i;
                best = rank;
            }
        }
        return selected;
    };
    for (int i = 0; i < 4; ++i)
    {
        if (pick(false) != i) return false;
        pending[i] = true;
    }
    for (int i = 0; i < 4; ++i)
    {
        pending[i] = false;
        covered[i] = true;
    }
    if (pick(true) != 4) return false;
    pending[4] = true;
    if (pick(false) != 5) return false;
    pending[4] = false; // interruption
    return pick(true) == 4;
}

static_assert(CastPriority(true, false) > CastPriority(true, true));
static_assert(CastPriority(true, true) > CastPriority(false, true));
static_assert(PreferCast({nullptr, 2, 1}, {nullptr, 1, 100}));
static_assert(PreferCast({nullptr, 1, 2}, {nullptr, 1, 1}));
static_assert(!PreferCast({nullptr, 1, 2}, {nullptr, 1, 2}));

struct Point
{
    float x, y, z;
    Point operator-(Point const& p) const { return {x - p.x, y - p.y, z - p.z}; }
    float squaredLength() const { return x*x + y*y + z*z; }
};

static_assert(gauntlet::RescueThreshold(true) == 2 && gauntlet::RescueThreshold(false) == 4);
static_assert(waves::Priority(true, false, false, false) == 0);
static_assert(waves::Priority(true, true, false, false) == 4);
static_assert(waves::Priority(false, true, true, true) == 1);
static_assert(waves::Priority(false, false, false, true) == 2);
static_assert(waves::Priority(false, true, false, false) == 3);
static_assert(waves::PreferSeed(101, 2, 9, 100, 3, 1));
static_assert(!waves::PreferSeed(100, 2, 1, 100, 3, 9));
static_assert(waves::PreferSeed(100, 3, 1, 100, 3, 9));
static_assert(!waves::PreferSeed(100, 3, 9, 100, 3, 9));

static_assert(ChooseDispel(true, true, false) == DispelAction::Area);
static_assert(ChooseDispel(true, false, false) == DispelAction::None);
static_assert(ChooseDispel(true, true, true) == DispelAction::None);
static_assert(ChooseDispel(false, false, true) == DispelAction::Single);

static_assert(encounterpull::ResourceReady(0, 0));
static_assert(!encounterpull::ResourceReady(9499, 10000));
static_assert(encounterpull::ResourceReady(9500, 10000));
static_assert(!encounterpull::ResourceReady(95, 101));
static_assert(encounterpull::ResourceReady(0xffffffffu, 0xffffffffu));
static_assert(waves::Entries::Required(false) == 10 && waves::Entries::Required(true) == 15);

int main()
{
    unsigned owners[3]{};
    bool needed[3]{true, true, false};
    ai::morogrim::AssignTraps(owners, needed, {{1, {}}, {2, {}}, {3, {}}, {4, {}}});
    if (owners[0] != 1 || owners[1] != 2) return 3;
    ai::morogrim::AssignTraps(owners, needed, {{2, {}}, {3, {}}, {4, {}}});
    if (owners[0] != 3 || owners[1] != 2) return 3;
    ai::morogrim::AssignTraps(owners, needed, {{1, {}}, {2, {}}, {3, {}}, {4, {}}});
    if (owners[0] != 3 || owners[1] != 2) return 3;
    ai::morogrim::AssignTraps(owners, needed, {{3, {}}});
    if (owners[0] != 3 || owners[1]) return 3;
    needed[0] = false;
    ai::morogrim::AssignTraps(owners, needed, {{4, {}}});
    if (owners[0] || owners[1] != 4) return 3;
    ai::morogrim::AssignTraps(owners, needed, {});
    if (owners[0] || owners[1]) return 3;

    unsigned posts[3]{};
    bool all[3]{true, true, true};
    ai::morogrim::AssignTraps(posts, all, {{1, {}}, {2, {}}, {3, {}}, {4, {}}});
    ai::morogrim::AssignTraps(posts, all, {{2, {}}, {3, {}}, {4, {}}});
    if (posts[0]!=4 || posts[1]!=2 || posts[2]!=3) return 4;
    // A hunter returning from the low side must not cross the raid.
    unsigned grave[3]{};
    ai::morogrim::AssignTraps(grave, all, {{1,{6,1,4}}, {2,{3,2,0}}, {3,{2,3,1}}});
    if (grave[0]!=3 || grave[1]!=1 || grave[2]!=2) return 41;
    // Do not take the fastest high-side runner if that leaves the low side late.
    unsigned overlap[3]{};
    ai::morogrim::AssignTraps(overlap, all, {{1,{2,2,0}}, {2,{3,6,1}}});
    if (overlap[0]!=2 || overlap[1]!=1 || overlap[2]) return 42;
    ai::morogrim::AssignTraps(grave, all, {{1,{1,4,0}}, {2,{4,1,0}}});
    if (grave[0]!=2 || grave[1]!=1 || grave[2]) return 43;
    unsigned solo[3]{};
    ai::morogrim::AssignTraps(solo, all, {{1,{6,1,0}}});
    if (solo[0] || solo[1]!=1 || solo[2]) return 44;
    ai::morogrim::PackCount pack;
    if (pack.Add(0,false,true) || pack.Add(1,false,true) || pack.Add(0,false,true)
        || !pack.Add(0,false,true)) return 5;
    pack = {};
    if (pack.Add(0,true,false) || pack.Add(1,true,false) || !pack.Add(1,true,false)) return 6;

    waves::Entries entries;
    entries.Begin(42, 1);
    entries.entered.insert(7);
    entries.Begin(42, 1);
    entries.entered.insert(7);
    entries.entered.insert((1ull << 32) + 7);
    if (entries.entered.size() != 2) return 1;
    entries.Begin(42, 2);
    if (!entries.entered.empty()) return 1;
    entries.entered.insert(8);
    entries.Begin(43, 2);
    if (!entries.entered.empty()) return 1;
    entries.entered.insert(9);
    entries.Reset();
    if (entries.instance || entries.wave || !entries.entered.empty()) return 1;
    for (float radius : {35.0f, 55.0f})
    {
        float const limit = radius + 1.5f;
        float const angle = (radius == 35 ? 82 : 71) * quagmirran::GEO_TWO_PI / 360;
        auto exits = [&](float r, bool marked, bool tank) {
            return quagmirran::SprayExits(r, 0, 0, 0, angle, limit, marked, tank, 5, 14);
        };
        if (!exits(5, true, false).empty() || !exits(5, true, true).empty()) return 80;
        auto edge = exits(limit-3, true, false);
        if (edge.size() != 1 || edge.front().x <= limit || edge.front().y != 0) return 81;
        auto sides = exits(5, false, true);
        if (sides.size() != 2 || sides[0].y*sides[1].y >= 0) return 82;
        for (auto p : sides) if (std::hypot(p.x,p.y) > 5.01f) return 83;
        auto close = exits(10, false, false);
        if (close.empty() || close.front().distance >= 9) return 84;
        for (auto p : quagmirran::SprayExits(10,0,0,0.4f,angle,limit,false,false,5,45))
            if (quagmirran::Unsafe(p.x,p.y,0,limit,0,0,0.4f,angle,false)) return 85;
        if (quagmirran::RadialSegment(20,0,21,4,0) || quagmirran::RadialSegment(20,0,19,0,0)) return 86;
    }
    // The first center is blocked. Exact radius is excluded, ties keep the first castable center.
    std::vector<Point> patients{{0,0,0}, {1,0,0}, {2,0,0}, {3,0,0}};
    std::vector<Point> centers{{1,0,0}, {0,0,0}, {3,0,0}, {2,0,0}};
    int checks = 0;
    auto best = BestDispelPoint(patients, centers, 2, [&](Point p) { ++checks; return p.x != 1; });
    if (checks != 3 || best.covered != 3 || best.x != 2) return 10;
    auto tie = BestDispelPoint(patients, centers, 2, [](Point) { return true; });
    if (tie.covered != 3 || tie.x != 1) return 11;
    auto none = BestDispelPoint(patients, centers, 2, [](Point) { return false; });
    if (none.covered) return 12;

    // Pulse, healer off the pursuit lane, and the edges of the projected path.
    if (PursuitRange(121, 11, 25, 22.5f, true) != Pursuit::Escape
        || PursuitRange(144, 11, 25, 22.5f, true) != Pursuit::CheckLane
        || PursuitRange(625, 11, 25, 22.5f, false) != Pursuit::Escape
        || PursuitRange(1156, 11, 25, 22.5f, false) != Pursuit::Safe
        || !InPursuitLane(31, 11, 20, 0, 11)
        || InPursuitLane(32, 0, 20, 0, 11)
        || InPursuitLane(20, 12, 20, 0, 11)
        || InPursuitLane(-1, 0, 20, 0, 11)
        || InPursuitLane(1, 0, 0, 0, 11))
        return 1;
    if (!DifferentRecipients()) return 2;
    std::puts("encounter combat checks passed");
}
