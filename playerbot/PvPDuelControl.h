#pragma once
#include <atomic>
#include <cstdint>

namespace pvp_duel_control
{
    // Set only by the verified loopback native lab during a training duel.
    inline std::atomic<std::uint32_t> trainee{0};
    inline std::atomic<std::uint32_t> peer{0}; // second actor for a scripted parity run only
}
