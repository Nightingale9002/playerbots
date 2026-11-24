#pragma once
#include <array>
#include <functional>
#include <vector>

namespace ai::delrissa
{
    // At most four native companions. Each slot is one independently maintainable
    // spell (not one player); a mage cannot maintain two polymorph assignments.
    struct ControlEdge { unsigned slot; int quality; };
    inline std::array<int, 4> MatchControls(std::array<std::vector<ControlEdge>, 4> const& edges,
        unsigned slots)
    {
        std::array<int, 4> best{{-1,-1,-1,-1}}, current = best;
        std::vector<bool> used(slots, false);
        int bestCount = -1, bestQuality = -1;
        std::function<void(unsigned,int,int)> visit = [&](unsigned target, int count, int quality)
        {
            if (target == 4)
            {
                if (count > bestCount || (count == bestCount && quality > bestQuality))
                { best = current; bestCount = count; bestQuality = quality; }
                return;
            }
            for (auto const& edge : edges[target])
                if (edge.slot < slots && !used[edge.slot])
                {
                    used[edge.slot] = true; current[target] = int(edge.slot);
                    visit(target + 1, count + 1, quality + edge.quality);
                    used[edge.slot] = false;
                }
            current[target] = -1;
            visit(target + 1, count, quality);
        };
        visit(0, 0, 0);
        return best;
    }
}
