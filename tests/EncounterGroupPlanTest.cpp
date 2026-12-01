#include <algorithm>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using uint32 = std::uint32_t;
#include "playerbot/EncounterGroupPlan.h"

namespace
{
    using ai::encountergroup::Plan;
    using ai::spread::EncounterGroupSpec;
    using ai::spread::GroupMember;

    unsigned checks = 0;

    void Check(bool condition, char const* message)
    {
        ++checks;
        if (!condition) throw std::runtime_error(message);
    }

    EncounterGroupSpec Spec(unsigned index, char const* name, char const* composition,
        unsigned healers, std::vector<uint32> targets)
    {
        EncounterGroupSpec spec;
        spec.map = 565;
        spec.encounterEntry = 18831;
        spec.index = index;
        spec.name = name;
        spec.point = {100.0f + float(index) * 20.0f, 170.0f, -10.0f};
        spec.healers = healers;
        spec.targets = std::move(targets);
        if (!ai::spread::ParseComposition(composition, spec.composition))
            throw std::runtime_error("invalid test fixture composition");
        return spec;
    }

    std::vector<EncounterGroupSpec> MaulgarSpecs()
    {
        return {
            Spec(0, "maintank", "1:1,2:1,11:1", 2, {18831}),
            Spec(1, "magetank", "8:1,5:1,7:1", 2, {18832}),
            Spec(2, "kiggler", "9:2,7:1", 1, {18835}),
            Spec(3, "raid", "1:2,2:1,3:3,4:1,5:2,7:3,8:1,9:2,11:1", 2,
                {18836, 18834})
        };
    }

    std::vector<GroupMember> MaulgarRoster()
    {
        // One actual 25-player preset: three tanks, seven healers, fifteen DPS.
        // Class and current role remain separate, including shadow priest and
        // damage shamans beside healers of the same classes.
        // GUIDs identify this fixture; they are not raid25p slot numbers.
        return {
            {1, 1, false, true}, {2, 2, true, false}, {3, 11, true, false},
            {4, 8, false, false}, {5, 5, true, false}, {6, 7, true, false},
            {7, 3, false, false}, {8, 9, false, false}, {9, 7, true, false},
            {10, 1, false, false}, {11, 1, false, false}, {12, 2, false, true},
            {13, 3, false, false}, {14, 3, false, false}, {15, 4, false, false},
            {16, 5, true, false}, {17, 5, false, false}, {18, 7, true, false},
            {19, 7, false, false}, {20, 7, false, false}, {21, 8, false, false},
            {22, 9, false, false}, {23, 9, false, false}, {24, 9, false, false},
            {25, 11, false, true}
        };
    }

    GroupMember const& Member(std::vector<GroupMember> const& roster, unsigned guid)
    {
        auto const found = std::find_if(roster.begin(), roster.end(),
            [=](GroupMember const& member) { return member.guid == guid; });
        if (found == roster.end()) throw std::runtime_error("unknown fixture guid");
        return *found;
    }

    unsigned HealerOf(Plan const& plan, unsigned group)
    {
        for (unsigned guid : plan.assignment.membersPerGroup.at(group))
            if (plan.healers.count(guid)) return guid;
        throw std::runtime_error("fixture group has no healer");
    }

    void PresetAssignment()
    {
        auto const specs = MaulgarSpecs();
        auto const roster = MaulgarRoster();
        Check(std::count_if(roster.begin(), roster.end(),
                  [](GroupMember const& member) { return member.tank; }) == 3
                && Member(roster, 1).tank && Member(roster, 12).tank && Member(roster, 25).tank,
            "real preset must contain one protection warrior, one protection paladin and one bear");
        Plan const plan = ai::encountergroup::Build(specs, roster);
        Check(plan.valid, "25-player preset must produce a complete plan");
        Check(plan.assignment.complete && plan.assignment.unassigned.empty(),
            "all 25 players must be assigned");
        Check(plan.membership.size() == 25, "membership must contain all 25 unique players");
        Check(plan.healers.size() == 7, "preset must bind exactly seven actual healers");
        std::vector<unsigned> const expectedSizes = {3, 3, 3, 16};
        for (unsigned g = 0; g < specs.size(); ++g)
        {
            auto const& members = plan.assignment.membersPerGroup.at(g);
            Check(members.size() == expectedSizes[g], "group seat count must match the preset");
            unsigned actualHealers = 0;
            for (unsigned guid : members)
            {
                Check(plan.membership.at(guid) == g, "assignment and membership must agree");
                if (Member(roster, guid).healer) ++actualHealers;
            }
            Check(actualHealers == specs[g].healers, "every group must meet its exact healer quota");
            for (auto const& requirement : specs[g].composition)
                Check(std::count_if(members.begin(), members.end(), [&](unsigned guid)
                    { return Member(roster, guid).classId == requirement.first; }) == requirement.second,
                    "every group must meet each class count");
        }
        Check(Member(roster, plan.owners.at(18831)).tank, "Maulgar must have a conventional tank");
        Check(Member(roster, plan.owners.at(18832)).classId == 8,
            "Krosh must be held by the group's mage");
        Check(Member(roster, plan.owners.at(18835)).classId == 9
                && plan.coOwners.at(18835).size()==2,
            "Kiggler must have two warlocks maintaining threat through polymorph");
        for(unsigned guid:plan.coOwners.at(18835))
            Check(Member(roster,guid).classId==9 && ai::encountergroup::FocusEntry(plan,guid)==18835,
                "both ranged tanks must retain Kiggler while he lives");

        auto reversed = roster;
        std::reverse(reversed.begin(), reversed.end());
        auto const again = ai::encountergroup::Build(specs, reversed);
        Check(again.valid && again.membership == plan.membership && again.owners == plan.owners
                && again.coOwners==plan.coOwners,
            "input roster iteration order must not alter a deterministic assignment");
    }

    void RejectDraftAndMissingHealers()
    {
        std::vector<EncounterGroupSpec> const oldDraft = {
            Spec(0, "maintank", "1:1,5:2", 2, {18831}),
            Spec(1, "magetank", "8:1,5:2", 2, {18832}),
            Spec(2, "kiggler", "3:1,9:1,5:1", 1, {18835}),
            Spec(3, "raid", "1:1,9:1,5:3", 3, {18836, 18834})
        };
        Check(!ai::encountergroup::Build(oldDraft, MaulgarRoster()).valid,
            "old 14-seat/eight-priest draft must reject the 25-player preset");

        auto missing = MaulgarRoster();
        for (auto& member : missing)
            if (member.guid == 16) member.healer = false;
        auto const assignment = ai::spread::AssignByComposition(MaulgarSpecs(), missing);
        Check(!assignment.complete, "a missing healer must not be replaced by a shadow priest");
        Check(!ai::encountergroup::Build(MaulgarSpecs(), missing).valid,
            "same class counts with only six actual healers must reject the plan");
    }

    void GlobalHealerAllocation()
    {
        // Giving the first group the paladin healer would leave the later
        // paladin-only healing duty impossible. The first group can instead
        // use its priest healer and its damage paladin.
        std::vector<EncounterGroupSpec> const specs = {
            Spec(0, "flexible", "2:1,5:1", 1, {18834}),
            Spec(1, "paladin-needed", "2:1,1:1", 1, {18831})
        };
        std::vector<GroupMember> const roster = {
            {101, 2, true, false}, {102, 2, false, false},
            {103, 5, true, false}, {104, 1, false, true}
        };
        Plan const plan = ai::encountergroup::Build(specs, roster);
        Check(plan.valid, "globally feasible cross-group healer allocation must succeed");
        Check(plan.membership.at(101) == 1 && plan.membership.at(103) == 0
                && plan.membership.at(102) == 0,
            "scarce paladin healer must remain available for the constrained group");
    }

    void RaidTargetsAndFrozenMembership()
    {
        auto const roster = MaulgarRoster();
        Plan plan = ai::encountergroup::Build(MaulgarSpecs(), roster);
        Check(plan.valid, "target-order fixture must be valid");
        unsigned const blindeyeTank = plan.owners.at(18836);
        unsigned const olmTank = plan.owners.at(18834);
        Check(blindeyeTank == 25 && olmTank == 12,
            "the bear must hold Blindeye and the protection paladin must hold Olm");
        Check(blindeyeTank != olmTank, "two raid tanks must hold different live bosses");
        Check(Member(roster, blindeyeTank).tank && Member(roster, olmTank).tank,
            "both raid target owners must be actual tanks");
        Check(ai::encountergroup::FocusEntry(plan, blindeyeTank) == 18836
                && ai::encountergroup::FocusEntry(plan, olmTank) == 18834,
            "both tanks must hold their targets before the first kill");
        Check(ai::encountergroup::FocusEntry(plan, 15) == 18836,
            "raid DPS must start on Blindeye");

        auto const membership = plan.membership;
        auto const assignment = plan.assignment.membersPerGroup;
        auto const owners = plan.owners;
        plan.dead.insert(999999);
        Check(ai::encountergroup::FocusEntry(plan, 15) == 18836,
            "an unrelated or unknown death must not advance the kill order");
        unsigned const raidHealer = HealerOf(plan, 3);
        Check(!ai::encountergroup::AllowsHealing(plan, raidHealer, 4),
            "unknown death must not release a bound healer");
        plan.dead.insert(18836);
        Check(ai::encountergroup::FocusEntry(plan, 15) == 18834,
            "raid DPS must advance to Olm only after Blindeye is confirmed dead");
        Check(ai::encountergroup::FocusEntry(plan, olmTank) == 18834,
            "Olm's tank must retain Olm after Blindeye's death");
        Check(!ai::encountergroup::AllowsHealing(plan, raidHealer, 4),
            "one kill in a two-target group must not release its healers");
        Check(plan.membership == membership && plan.assignment.membersPerGroup == assignment
                && plan.owners == owners,
            "death progress must never rebuild membership or ownership");
    }

    void CompletedGroupSupportAndHealing()
    {
        Plan plan = ai::encountergroup::Build(MaulgarSpecs(), MaulgarRoster());
        Check(plan.valid, "support fixture must be valid");
        unsigned const mage = plan.owners.at(18832);
        unsigned const mageHealer = HealerOf(plan, 1);
        unsigned const raidHealer = HealerOf(plan, 3);
        Check(ai::encountergroup::AllowsHealing(plan, mageHealer, mage),
            "bound healer must cover its own ranged tank");
        Check(!ai::encountergroup::AllowsHealing(plan, mageHealer, 15),
            "bound healer must not triage another active group's DPS");
        Check(!ai::encountergroup::AllowsHealing(plan, mageHealer, 999999),
            "unknown patients must not enter an active group");

        plan.dead.insert(18832);
        Check(ai::encountergroup::FocusEntry(plan, mage) == 18836,
            "completed mage group must first assist the last group's first target");
        Check(ai::encountergroup::AllowsHealing(plan, mageHealer, 15),
            "own target death must release the mage group's healer");
        plan.dead.insert(18836);
        Check(ai::encountergroup::FocusEntry(plan, mage) == 18834,
            "released group must preserve the raid group's Blindeye-then-Olm order");
        Check(!ai::encountergroup::AllowsHealing(plan, raidHealer, mage),
            "raid healer must stay bound while Olm lives");
        plan.dead.insert(18834);
        Check(ai::encountergroup::AllowsHealing(plan, raidHealer, mage),
            "raid healer must release after both owned targets die");
        Check(ai::encountergroup::FocusEntry(plan, mage) == 18835,
            "after the raid group finishes, support must advance to Kiggler");
        plan.dead.insert(18835);
        Check(ai::encountergroup::FocusEntry(plan, mage) == 18831,
            "after Kiggler, released members must assist Maulgar");
        plan.dead.insert(18831);
        Check(ai::encountergroup::FocusEntry(plan, mage) == 0,
            "fully completed encounter must have no combat focus");
    }

    void RejectInvalidInputs()
    {
        auto duplicateGuid = MaulgarRoster();
        duplicateGuid.back().guid = duplicateGuid.front().guid;
        Check(!ai::encountergroup::Build(MaulgarSpecs(), duplicateGuid).valid,
            "duplicate roster guid must reject the plan");

        auto sharedTarget = MaulgarSpecs();
        sharedTarget[1].targets = {18831};
        Check(!ai::encountergroup::Build(sharedTarget, MaulgarRoster()).valid,
            "two groups must not own the same target");
        auto repeatedTarget = MaulgarSpecs();
        repeatedTarget[3].targets = {18836, 18836};
        Check(!ai::encountergroup::Build(repeatedTarget, MaulgarRoster()).valid,
            "a group's kill order must not repeat an entry");

        auto excess = MaulgarRoster();
        excess.push_back({26, 9, false, false});
        Check(!ai::encountergroup::Build(MaulgarSpecs(), excess).valid,
            "a 26th unassigned player must reject a 25-seat plan");
        for (unsigned guid = 27; guid <= 41; ++guid) excess.push_back({guid, 9, false, false});
        Check(!ai::spread::AssignByComposition(MaulgarSpecs(), excess).complete,
            "a roster above the raid limit must reject assignment");
    }
}

int main()
{
    try
    {
        PresetAssignment();
        RejectDraftAndMissingHealers();
        GlobalHealerAllocation();
        RaidTargetsAndFrozenMembership();
        CompletedGroupSupportAndHealing();
        RejectInvalidInputs();
        std::cout << "EncounterGroupPlan: " << checks << " scenario assertions passed\n";
        return 0;
    }
    catch (std::exception const& error)
    {
        std::cerr << "EncounterGroupPlan assertion " << checks << " failed: " << error.what() << '\n';
        return 1;
    }
}
