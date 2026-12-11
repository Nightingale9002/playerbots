#pragma once
#include "playerbot/BossBurstPolicy.h"
class Player;
class Unit;
class Creature;
class PlayerbotAI;

namespace ai::prince
{
    inline bool BurstReady(float healthPercent) { return healthPercent <= 60.0f; }
    bossburst::Decision BurstDecision(Player* bot);
    bool TryBurst(PlayerbotAI* ai, bossburst::Actions const& actions, bool groupHaste);
}
