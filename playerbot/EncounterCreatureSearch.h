#pragma once
#include "Common.h"
class Player;
class Creature;

namespace encountertactics
{
    Creature* FindCreature(Player* bot, uint32 entry, float radius, bool engaged = true);
}
