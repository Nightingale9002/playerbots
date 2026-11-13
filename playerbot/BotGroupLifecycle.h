#pragma once

#include <cstdint>
#include <ctime>
#include <map>
#include <mutex>
#include <set>

namespace playerbot
{
// Shared by every public bot, regardless of its login/recruitment entry point.
// Membership and active-scenario facts come from the core; this only owns history
// and the grace clock. No database query or gameplay action belongs here.
class BotGroupLifecycle
{
public:
    void RememberHuman(uint32_t group)
    {
        std::lock_guard<std::mutex> lock(mutex);
        State& state = groups[group];
        state.hadHuman = true;
        state.absenceStarted = false;
    }

    bool ShouldDisband(uint32_t group, uint8_t mode, bool humanPresent,
        bool protectedActivity, bool autonomousInstance, std::time_t now)
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (humanPresent)
        {
            State& state = groups[group];
            state.hadHuman = true;
            state.absenceStarted = false;
            return false;
        }
        auto found = groups.find(group);
        bool const hadHuman = found != groups.end() && found->second.hadHuman;
        if (!mode || (mode == 1 && !hadHuman))
            return false;
        State& state = groups[group];
        if (protectedActivity || (mode == 1 && !hadHuman && autonomousInstance))
        {
            state.absenceStarted = false;
            return false;
        }
        if (!state.absenceStarted || now < state.absentSince)
        {
            state.absentSince = now;
            state.absenceStarted = true;
            return false;
        }
        return now - state.absentSince >= 60;
    }

    void Forget(uint32_t group)
    {
        std::lock_guard<std::mutex> lock(mutex);
        groups.erase(group);
    }

    void ForgetMissing(std::set<uint32_t> const& active)
    {
        std::lock_guard<std::mutex> lock(mutex);
        for (auto it = groups.begin(); it != groups.end(); )
            if (!active.count(it->first)) it = groups.erase(it);
            else ++it;
    }

private:
    struct State
    {
        bool hadHuman = false;
        bool absenceStarted = false;
        std::time_t absentSince = 0;
    };
    std::mutex mutex;
    std::map<uint32_t, State> groups;
};
}
