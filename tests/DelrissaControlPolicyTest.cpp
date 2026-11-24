#include "playerbot/DelrissaControlPolicy.h"
#include <iostream>
#include <limits>
#include <random>
#include <utility>

using Edges = std::array<std::vector<ai::delrissa::ControlEdge>, 4>;
using Score = std::pair<int, int>;

// Independent oracle: enumerate assignments by base-(slots+1) integer; then
// reject missing edges and duplicate resources. It does not recurse over edges.
Score Oracle(Edges const& edges, unsigned slots)
{
    unsigned limit = 1;
    for (unsigned i = 0; i < 4; ++i) limit *= slots + 1;
    Score best{-1, std::numeric_limits<int>::min()};
    for (unsigned encoded = 0; encoded < limit; ++encoded)
    {
        unsigned n = encoded, used = 0;
        Score score{0, 0};
        bool valid = true;
        for (unsigned t = 0; t < 4; ++t)
        {
            unsigned const slot = n % (slots + 1);
            n /= slots + 1;
            if (slot == slots) continue;
            if (used & (1u << slot)) { valid = false; break; }
            used |= 1u << slot;
            bool found = false;
            for (auto const& edge : edges[t])
                if (edge.slot == slot)
                { ++score.first; score.second += edge.quality; found = true; break; }
            if (!found) { valid = false; break; }
        }
        if (valid && score > best) best = score;
    }
    return best;
}

bool Check(Edges const& edges, unsigned slots)
{
    auto const actual = ai::delrissa::MatchControls(edges, slots);
    Score score{0, 0};
    unsigned used = 0;
    for (unsigned t = 0; t < 4; ++t)
    {
        int const slot = actual[t];
        if (slot < 0) continue;
        if (unsigned(slot) >= slots || (used & (1u << slot))) return false;
        used |= 1u << slot;
        bool found = false;
        for (auto const& edge : edges[t])
            if (edge.slot == unsigned(slot))
            { ++score.first; score.second += edge.quality; found = true; break; }
        if (!found) return false;
    }
    return score == Oracle(edges, slots);
}

int main()
{
    unsigned cases = 0;
    for (unsigned mask = 0; mask < 65536; ++mask)
        for (unsigned variant = 0; variant < 2; ++variant)
        {
            Edges edges;
            for (unsigned t = 0; t < 4; ++t)
                for (unsigned s = 0; s < 4; ++s)
                    if (mask & (1u << (t * 4 + s)))
                        edges[t].push_back({s, variant ? int((t * 13 + s * 7) % 23) - 11 : 0});
            if (!Check(edges, 4)) { std::cout << "FAIL exhaustive mask=" << mask << " variant=" << variant << '\n'; return 1; }
            ++cases;
        }
    std::mt19937 rng(24560);
    for (unsigned i = 0; i < 10000; ++i)
    {
        unsigned slots = rng() % 9;
        Edges edges;
        for (unsigned t = 0; t < 4; ++t)
        {
            for (unsigned s = 0; s < slots; ++s)
                if (rng() & 1) edges[t].push_back({s, int(rng() % 401) - 200});
            edges[t].push_back({slots + 2, 10000}); // invalid edges must be ignored
        }
        if (!Check(edges, slots)) { std::cout << "FAIL random index=" << i << " slots=" << slots << '\n'; return 1; }
        ++cases;
    }
    std::cout << "PASS cases=" << cases << " exhaustive_graphs=65536 quality_variants=2 random_cases=10000 slots=0..8\n";
}
