#pragma once

class PlayerbotAI;

namespace ai
{
    namespace dpsfsm
    {
        // True reserves this tick for pending pull progress or a ranged-opening
        // hold. False lets the FSM continue after an idle/completed pull, or an
        // already-started pull whose combat/return phase has its own executor.
        bool TickPull(PlayerbotAI* ai);
    }
}
