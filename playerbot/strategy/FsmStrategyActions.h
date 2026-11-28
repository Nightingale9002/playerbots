#pragma once

class PlayerbotAI;

namespace ai
{
    namespace dpsfsm
    {
        // FSM priority branch over registered encounter rules and restricted support.
        // One real Execute success, including an approved reach prerequisite, consumes
        // the tick. Defaults, ordinary queue entries and continuers are never scheduled.
        bool TickStrategyActions(PlayerbotAI* ai);

        // The same executor owns autonomous roots registered in the reaction table.
        // Commands, packets and lifecycle transitions keep their event protocol.
        bool TickAutonomousReactions(PlayerbotAI* ai);

        namespace detail
        {
            bool TickRegisteredActions(PlayerbotAI* ai, bool autonomousReactions);
        }
    }
}
