#pragma once

#include <cstdint>

namespace ai::movementplanning
{
    // One planning frame per bot every 500 ms. Movement execution and spell
    // decisions keep their own update rates. A map change starts a fresh frame.
    class Cadence
    {
        std::uint32_t last = 0, map = 0, instance = 0;
        bool initialized = false;
    public:
        bool Begin(std::uint32_t now, std::uint32_t mapId, std::uint32_t instanceId)
        {
            if (initialized && map == mapId && instance == instanceId
                && std::uint32_t(now - last) < 500) return false;
            initialized = true;
            last = now; map = mapId; instance = instanceId;
            return true;
        }
    };

    // Commands outside UpdateAI remain immediate. The scope follows the bot
    // across worker threads through its own Cadence, never a thread timer.
    class Frame
    {
        inline static thread_local bool allowed = true;
        bool previous;
    public:
        explicit Frame(bool due) : previous(allowed) { allowed = due; }
        Frame(Frame const&) = delete;
        Frame& operator=(Frame const&) = delete;
        ~Frame() { allowed = previous; }
        static bool Allowed() { return allowed; }
    };
}
