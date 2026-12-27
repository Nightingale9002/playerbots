#include "playerbot/playerbot.h"
#include "playerbot/encounters/janalai/janalai.h"
#include "playerbot/encounters/magtheridon/magtheridon.h"
#include "playerbot/FleeTargetPolicy.h"

namespace ai::fleerules
{
    bool Ignored(Player* bot, Unit* enemy)
    {
        if (!enemy) return false;
        // Banish can leave a stale victim. Stop returning to the tank as soon
        // as the isolation lands, without ignoring a pending cast or other attackers.
        if (enemy->hasUnitState(UNIT_STAT_ISOLATED)) return true;
        if (magtheridon::IgnoresFlee(enemy) || targetpolicy::IgnoresFlee(PossibleAttackTargetsValue::IgnoreModeOf(enemy))) return true;
        // Ordinary creatures never drive automatic flight. Low-level elites use
        // the core's player-relative trivial test, including native boss levels.
        // This is flee-only: target admission, threat and mechanic escapes stay
        // with their existing policies and higher-priority movement owners.
        return bot && enemy->GetTypeId() == TYPEID_UNIT
            && (!static_cast<Creature*>(enemy)->IsElite() || enemy->IsTrivialForTarget(bot));
    }

    bool HasDanger(Player* bot, Unit* fallback)
    {
        if (!bot) return false;
        // Janalai's fixed collection positions own ordinary pursuit decisions.
        // Ground and bomb escapes use their own higher-priority movement path.
        if (janalai::HoldAgainstHatchlings(bot)) return false;
        if (Source(bot, fallback)) return true;
        if (fallback) return false;
        for (Unit* enemy : bot->getAttackers())
            if (Pursuing(bot, enemy)) return false;
        // Preserve resource/health decisions when there is no pursuing enemy.
        return true;
    }
}
