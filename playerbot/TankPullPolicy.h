#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

namespace ai { namespace tankpull
{
    struct Candidate
    {
        uint32_t guid;
        unsigned held;
        bool paladin;
        float distance;
    };

    struct Roles
    {
        uint32_t puller = 0, holder = 0;
        bool handoff = false;
    };

    // Empty tanks fetch first. Otherwise a paladin receives the old pack;
    // without one, free the tank with fewer enemies to transfer.
    inline Roles Choose(std::vector<Candidate> candidates)
    {
        if (candidates.size() < 2) return {};
        std::sort(candidates.begin(), candidates.end(), [](Candidate const& a, Candidate const& b)
        {
            if (a.held != b.held) return a.held < b.held;
            if (a.paladin != b.paladin) return !a.paladin;
            if (a.distance != b.distance) return a.distance < b.distance;
            return a.guid < b.guid;
        });
        Candidate const* holder = nullptr;
        for (Candidate const& candidate : candidates)
            if (!holder || (candidate.paladin && !holder->paladin)
                || (candidate.paladin == holder->paladin && candidate.held > holder->held))
                holder = &candidate;
        Candidate const* puller = &candidates.front();
        if (puller->held == 0)
        {
            // An empty paladin still fetches when every other tank is occupied.
            for (Candidate const& candidate : candidates)
                if (candidate.guid != puller->guid && (!holder || holder->guid == puller->guid
                    || candidate.held > holder->held)) holder = &candidate;
        }
        else
            for (Candidate const& candidate : candidates)
                if (candidate.guid != holder->guid) { puller = &candidate; break; }
        return {puller->guid, holder->guid, puller->held != 0};
    }

    inline bool Released(unsigned remaining, bool allSecured)
    {
        return remaining == 0 && allSecured;
    }
}}
