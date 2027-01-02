#pragma once
#include <optional>
namespace bossarena { struct Arena; }

namespace ai::maiden
{
    constexpr unsigned MapId = 532;
    constexpr unsigned BossId = 16457;
    std::optional<bossarena::Arena> Room();
}
