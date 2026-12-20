#pragma once

#include "playerbot/AiFactory.h"
#include "playerbot/strategy/DpsFsm.h"

namespace ai
{
    // One stable policy across preparation, upkeep and the native buff engine.
    // Do not switch with transient mana thresholds: that caused mutual overwrites.
    inline char const* PreferredShamanShield(PlayerbotAI* ai)
    {
        AiObjectContext* context = ai->GetAiObjectContext();
        if (context->GetValue<uint32>("spell id", "water shield")->Get())
            return "water shield";
        return context->GetValue<uint32>("spell id", "lightning shield")->Get()
            ? "lightning shield" : nullptr;
    }
}
