#pragma once
#include <cstdint>
#include <optional>

namespace playerbot
{
    struct FixedGearLoadout { unsigned phase, classId, tab; std::int32_t items[19]; };

    std::optional<FixedGearLoadout> FindFixedGearLoadout(unsigned phase, unsigned classId, unsigned tab);
}
