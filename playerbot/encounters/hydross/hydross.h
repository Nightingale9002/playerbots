#pragma once

class Player;
class PlayerbotAI;
class Unit;

namespace ai::hydross
{
    bool Tick(PlayerbotAI* ai);
    bool AllowsTarget(Player* bot, Unit* target);
    bool AllowsAttack(Player* bot, Unit* target);
    bool PriorityAdd(Player* bot, Unit* target);
    Player* ResistanceTank(Player* member, bool frost);
}
