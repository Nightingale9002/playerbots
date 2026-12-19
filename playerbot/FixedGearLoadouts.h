#pragma once
#include <cstdint>
#include <optional>

class Player;

namespace playerbot
{
    struct FixedGearLoadout
    {
        unsigned phase, classId, tab;
        std::int32_t items[19];
        std::uint32_t gems[19][3]{};
        std::uint32_t gemRevision = 0;
    };

    std::optional<FixedGearLoadout> FindFixedGearLoadout(unsigned phase, unsigned classId, unsigned tab, Player const& bot);
    // Uses the active SpecScope, including an uncommitted specialization change.
    std::optional<FixedGearLoadout> FindFixedGearGemLoadout(Player* bot, unsigned weight);
}
