#pragma once

class PlayerbotAI;

namespace ai
{
    namespace dpsfsm
    {
        enum class StrategyActionPhase { Boss, Support, Autonomous };

        // Boss roots have their own priority within the same FSM executor.
        bool TickBossStrategyActions(PlayerbotAI* ai);

        // Restricted ordinary support follows the Boss priority branch.
        // One real Execute success, including an approved reach prerequisite, consumes
        // the tick. Defaults, ordinary queue entries and continuers are never scheduled.
        bool TickStrategyActions(PlayerbotAI* ai);

        // The same executor owns autonomous roots registered in the reaction table.
        // Commands, packets and lifecycle transitions keep their event protocol.
        bool TickAutonomousReactions(PlayerbotAI* ai);

        namespace detail
        {
            bool TickRegisteredActions(PlayerbotAI* ai, StrategyActionPhase phase);
        }
    }
}
