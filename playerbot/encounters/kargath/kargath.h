#pragma once
#include <optional>

class Player;
class PlayerbotAI;
class Unit;
namespace bossarena { struct Arena; }
namespace ai::spread { struct Profile; }

namespace ai::kargath
{
    constexpr unsigned MapId = 540;
    constexpr unsigned BossId = 16808;
    constexpr bool Matches(unsigned map, unsigned entry) { return map == MapId && entry == BossId; }
    constexpr float BacklineSeparation = 15.0f;
    spread::Profile Formation();
    bool EnterArena(PlayerbotAI* ai);
    void UpdateTankPosition(PlayerbotAI* ai);
    bool Active(Player const* bot);
    std::optional<bossarena::Arena> Bounds(Player const* bot);
    std::optional<bossarena::Arena> OccupiedBounds(Player const* bot);
    Unit* ActiveBoss(Player const* bot);
    void ReleaseBladeDanceChase(PlayerbotAI* ai);
    bool TryBladeDanceProtection(PlayerbotAI* ai);
    void TankPoint(Player* tank, Unit* boss, float& x, float& y, float& z);
    bool AllowsTarget(Player const* bot, Unit const* target);
    bool DeferRearPickup(Player* tank, Unit* target);
}
