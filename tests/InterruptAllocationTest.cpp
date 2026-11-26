#include "../playerbot/InterruptAllocation.h"

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
using ai::interrupts::Allocate;
using ai::interrupts::AllocationTask;

void Require(bool condition, std::string const& message)
{
    if (!condition)
        throw std::runtime_error(message);
}

void CheckAssignments(std::vector<AllocationTask> const& tasks, std::size_t actorCount,
    std::vector<int> const& assignments)
{
    Require(assignments.size() == tasks.size(), "Assignment count differs from task count");
    std::vector<bool> used(actorCount, false);
    for (std::size_t taskIndex = 0; taskIndex < tasks.size(); ++taskIndex)
    {
        int assigned = assignments[taskIndex];
        if (assigned == -1)
            continue;

        Require(assigned >= 0 && static_cast<std::size_t>(assigned) < actorCount,
            "Assignment contains an invalid actor");
        std::size_t actor = static_cast<std::size_t>(assigned);
        Require(std::find(tasks[taskIndex].actors.begin(), tasks[taskIndex].actors.end(), actor)
                != tasks[taskIndex].actors.end(),
            "Task received an actor outside its eligible set");
        Require(!used[actor], "Actor was assigned to more than one task");
        used[actor] = true;
    }
}

void Expect(char const* name, std::vector<AllocationTask> const& tasks,
    std::size_t actorCount, std::vector<int> const& expected)
{
    std::vector<int> assignments = Allocate(tasks, actorCount);
    CheckAssignments(tasks, actorCount, assignments);
    Require(assignments == expected, name);
}

void CheckPriorityAndAugmentation()
{
    // High casts precede the reserve task, which precedes low casts.
    Expect("High/reserve/low priority order", {{{0}}, {{1, 2}}, {{1}}, {{2}}},
        3, {0, 2, 1, -1});
    Expect("All high casts precede reserve", {{{0, 1}}, {{0, 1}}, {{0, 1}}, {{0, 1}}},
        2, {1, 0, -1, -1});
    Expect("Scarce ranged actor stays on high threat", {{{0}}, {{0, 1}}},
        2, {0, 1});
    Expect("Augmentation moves earlier tasks without dropping them", {{{0, 1}}, {{1, 2}}, {{0}}},
        3, {1, 2, 0});
    Expect("An uncovered reserve does not block low casts", {{{0}}, {{}}, {{1}}},
        2, {0, -1, 1});
}

void CheckReserveCapacity()
{
    for (std::size_t actorCount = 1; actorCount <= 5; ++actorCount)
    {
        std::vector<std::size_t> actors;
        for (std::size_t actor = 0; actor < actorCount; ++actor)
            actors.push_back(actor);

        std::vector<AllocationTask> lowTasks(actorCount, AllocationTask{actors});
        std::vector<int> noReserve = Allocate(lowTasks, actorCount);
        CheckAssignments(lowTasks, actorCount, noReserve);
        Require(std::count(noReserve.begin(), noReserve.end(), -1) == 0,
            "Without reserve, the last actor must remain usable");

        lowTasks.insert(lowTasks.begin(), AllocationTask{actors});
        std::vector<int> withReserve = Allocate(lowTasks, actorCount);
        CheckAssignments(lowTasks, actorCount, withReserve);
        Require(withReserve.front() != -1, "Reserve task must retain one actor");
        Require(std::count(withReserve.begin() + 1, withReserve.end(), -1) == 1,
            "One reserve must leave N-1 actors for low casts");
        Require(withReserve.back() == -1, "The lowest priority cast must lose contention");
    }
}

void CheckEdgesAndDeterminism()
{
    Expect("A shared actor cannot be counted twice", {{{0, 0}}, {{0}}, {{0}}},
        1, {0, -1, -1});
    Expect("Out-of-range actor indices are ignored", {{{99, 2, 1}}, {{99, 0}}, {{2, 3}}},
        2, {1, 0, -1});
    Expect("No actors", {{{0}}, {{}}}, 0, {-1, -1});
    Expect("No tasks", {}, 3, {});

    std::vector<AllocationTask> tasks = {{{0, 1}}, {{0}}, {{1, 2}}, {{2}}};
    for (int iteration = 0; iteration < 32; ++iteration)
        Expect("Allocation must be deterministic", tasks, 3, {1, 0, 2, -1});

    Expect("Actor order breaks ties", {{{1, 0}}}, 2, {1});
}

struct Quality
{
    std::size_t matched = 0;
    std::uint32_t priority = 0;
};

Quality Measure(std::vector<int> const& assignments)
{
    Quality quality;
    for (std::size_t task = 0; task < assignments.size(); ++task)
    {
        if (assignments[task] != -1)
        {
            ++quality.matched;
            quality.priority |= std::uint32_t{1} << (assignments.size() - task - 1);
        }
    }
    return quality;
}

Quality BruteForceBest(std::vector<AllocationTask> const& tasks)
{
    Quality best;
    auto enumerate = [&](auto&& self, std::size_t task, std::uint32_t used,
                         Quality candidate) -> void
    {
        if (task == tasks.size())
        {
            if (candidate.matched > best.matched
                || (candidate.matched == best.matched && candidate.priority > best.priority))
                best = candidate;
            return;
        }

        self(self, task + 1, used, candidate);
        for (std::size_t actor : tasks[task].actors)
        {
            std::uint32_t bit = std::uint32_t{1} << actor;
            if ((used & bit) != 0)
                continue;

            Quality assigned = candidate;
            ++assigned.matched;
            assigned.priority |= std::uint32_t{1} << (tasks.size() - task - 1);
            self(self, task + 1, used | bit, assigned);
        }
    };
    enumerate(enumerate, 0, 0, Quality{});
    return best;
}

std::size_t CheckAllSmallGraphs()
{
    std::size_t checked = 0;
    for (std::size_t actorCount = 0; actorCount <= 3; ++actorCount)
    {
        for (std::size_t taskCount = 0; taskCount <= 4; ++taskCount)
        {
            std::uint32_t graphCount = std::uint32_t{1} << (actorCount * taskCount);
            for (std::uint32_t graph = 0; graph < graphCount; ++graph)
            {
                std::vector<AllocationTask> tasks(taskCount);
                for (std::size_t task = 0; task < taskCount; ++task)
                    for (std::size_t actor = 0; actor < actorCount; ++actor)
                        if ((graph & (std::uint32_t{1} << (task * actorCount + actor))) != 0)
                            tasks[task].actors.push_back(actor);

                std::vector<int> assignments = Allocate(tasks, actorCount);
                CheckAssignments(tasks, actorCount, assignments);
                Quality actual = Measure(assignments);
                Quality best = BruteForceBest(tasks);
                std::string context = " for actors=" + std::to_string(actorCount)
                    + ", tasks=" + std::to_string(taskCount) + ", graph=" + std::to_string(graph);
                Require(actual.matched == best.matched, "Matching is not maximum" + context);
                Require(actual.priority == best.priority, "Higher priority task was lost" + context);
                ++checked;
            }
        }
    }
    return checked;
}
}

int main()
{
    try
    {
        CheckPriorityAndAugmentation();
        CheckReserveCapacity();
        CheckEdgesAndDeterminism();
        std::size_t checked = CheckAllSmallGraphs();
        std::cout << "Interrupt allocation tests passed (" << checked << " exhaustive graphs).\n";
        return 0;
    }
    catch (std::exception const& error)
    {
        std::cerr << "Interrupt allocation test failed: " << error.what() << '\n';
        return 1;
    }
}
