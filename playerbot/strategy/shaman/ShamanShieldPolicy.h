#pragma once

#include "playerbot/AiFactory.h"
#include "playerbot/strategy/DpsFsm.h"

namespace ai
{
    // One stable policy across preparation, upkeep and the native buff engine.
    // Do not switch with transient mana thresholds: that caused mutual overwrites.
    inline char const* SelectShamanShield(bool elemental, bool waterKnown, bool lightningKnown)
    {
        if (elemental && lightningKnown)
            return "lightning shield";
        if (waterKnown)
            return "water shield";
        return lightningKnown ? "lightning shield" : nullptr;
    }

    inline char const* PreferredShamanShield(PlayerbotAI* ai, bool elemental)
    {
        AiObjectContext* context = ai->GetAiObjectContext();
        return SelectShamanShield(elemental,
            context->GetValue<uint32>("spell id", "water shield")->Get() != 0,
            context->GetValue<uint32>("spell id", "lightning shield")->Get() != 0);
    }

    inline char const* PreferredShamanShield(PlayerbotAI* ai)
    {
        return PreferredShamanShield(ai, AiFactory::GetPlayerSpecTab(ai->GetBot()) == 0);
    }

}
