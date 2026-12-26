#pragma once
#include <functional>

class Player;
class Unit;
namespace ai::dpsfsm { enum class TickResult; }

namespace ai::healing
{
    // Encounter decisions only. Casting, costs, cooldowns and triage execution
    // stay in the shared healer executor.
    struct Strategy
    {
        bool active = false;
        Player* tank = nullptr;
        Player* focus = nullptr;
        bool raidHealing = false;
        float healthGoal = 0.0f;
        bool fixedDuty = false;
        bool maintainTankHot = false;
        // Assigned tank healers only. A raid healer may also maintain HoTs.
        bool precastTank = false;
    };

    inline constexpr unsigned PressureHealers = 4;
    bool Stagger(Player* bot, Player* tank, unsigned castMs);
    // A phase can reserve health without triggering preemptive HoTs on healthy players.
    struct RaidHealthPolicy
    {
        float priorityBelow = 0.f;
        bool allowHealthCost = true;
        float minHealthPct = 0.f;

        constexpr bool AllowsHealthCost(float hp) const
        {
            return allowHealthCost && hp >= minHealthPct;
        }
    };
    RaidHealthPolicy RaidHealth(Player* bot);
    bool UseMarkedHealRange(Player* bot, Unit* patient);
    Strategy For(Player* bot);
    using Execute = std::function<dpsfsm::TickResult(Strategy const&)>;
    bool Dispatch(Player* bot, Execute const& execute, dpsfsm::TickResult& result);
}
