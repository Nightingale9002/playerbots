#pragma once

#include "playerbot/BotHazardPath.h"
#include <algorithm>
#include <cstdint>

namespace ai::botmove
{
    // The core rechecks an admitted spline against live hazards. A caller that
    // already budgeted its probes can ask the hook to validate without replanning.
    class HazardRouteValidationScope
    {
        inline static thread_local Player* validateOnly = nullptr;
        Player* previous;
    public:
        explicit HazardRouteValidationScope(Player* bot) : previous(validateOnly)
        { if (bot) validateOnly = bot; }
        ~HazardRouteValidationScope() { validateOnly = previous; }
        HazardRouteValidationScope(HazardRouteValidationScope const&) = delete;
        HazardRouteValidationScope& operator=(HazardRouteValidationScope const&) = delete;
        static bool OnlyFor(Player* bot) { return validateOnly == bot; }
    };

    // One budget per encounter group, advanced with the start of the world update.
    class HazardEscapeBudget
    {
        static constexpr unsigned Limit = 6;
        struct Request { std::uint32_t player, lastSeen; };
        std::vector<Request> waiting;
        std::vector<std::uint32_t> served;
        std::uint32_t windowStart = 0;
        unsigned grants = 0, deferrals = 0;

    public:
        bool Take(std::uint32_t player, std::uint32_t worldTick)
        {
            if (worldTick - windowStart >= 50)
            {
                windowStart = worldTick;
                served.clear();
                waiting.erase(std::remove_if(waiting.begin(), waiting.end(), [&](Request const& request)
                    { return worldTick - request.lastSeen >= 500; }), waiting.end());
            }
            if (std::find(served.begin(), served.end(), player) == served.end())
            {
                auto request = std::find_if(waiting.begin(), waiting.end(), [&](Request const& item)
                    { return item.player == player; });
                if (request == waiting.end())
                    request = waiting.insert(waiting.end(), {player, worldTick});
                request->lastSeen = worldTick;
                // Reserve the remaining probes for the oldest requests. They
                // can run in any actor update order within this window.
                if (unsigned(request - waiting.begin()) < Limit - served.size())
                {
                    waiting.erase(request);
                    served.push_back(player);
                    ++grants;
                    return true;
                }
            }
            ++deferrals;
            return false;
        }

        void Release(std::uint32_t player)
        {
            waiting.erase(std::remove_if(waiting.begin(), waiting.end(), [&](Request const& request)
                { return request.player == player; }), waiting.end());
        }

        unsigned Grants() const { return grants; }
        unsigned Deferrals() const { return deferrals; }
    };

    HazardEscape EscapeFromHazards(Player* bot, std::vector<hazard::Hazard> const& hazards,
        HazardEscapeBudget& budget, HazardPathAdmission const& admits = {},
        HazardEscapeSearch const& search = {});
}
