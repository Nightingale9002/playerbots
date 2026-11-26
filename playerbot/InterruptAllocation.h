#ifndef PLAYERBOT_INTERRUPT_ALLOCATION_H
#define PLAYERBOT_INTERRUPT_ALLOCATION_H

#include <cstddef>
#include <vector>

namespace ai::interrupts
{
struct AllocationTask
{
    std::vector<std::size_t> actors;
};

inline std::vector<int> Allocate(std::vector<AllocationTask> const& tasks, std::size_t actorCount)
{
    const std::size_t unowned = tasks.size();
    std::vector<std::size_t> owners(actorCount, unowned);
    std::vector<int> assignments(tasks.size(), -1);

    // An augmenting path may move an earlier task, but never leaves it unassigned.
    auto augment = [&](auto&& self, std::size_t taskIndex, std::vector<bool>& visited) -> bool
    {
        for (std::size_t actor : tasks[taskIndex].actors)
        {
            if (actor >= actorCount || visited[actor])
                continue;

            visited[actor] = true;
            if (owners[actor] == unowned || self(self, owners[actor], visited))
            {
                owners[actor] = taskIndex;
                assignments[taskIndex] = static_cast<int>(actor);
                return true;
            }
        }
        return false;
    };

    // Input order defines priority; each actor can own only one task.
    for (std::size_t taskIndex = 0; taskIndex < tasks.size(); ++taskIndex)
    {
        std::vector<bool> visited(actorCount, false);
        augment(augment, taskIndex, visited);
    }
    return assignments;
}
}

#endif
