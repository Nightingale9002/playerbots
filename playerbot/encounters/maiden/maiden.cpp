#include "playerbot/encounters/maiden/maiden.h"
#include "playerbot/BossArena.h"

namespace ai::maiden
{
    std::optional<bossarena::Arena> Room()
    {
        return bossarena::ConfiguredRoom(MapId, BossId);
    }
}
