#pragma once

class Player;
class PlayerbotAI;
class Unit;

namespace ai::hydross
{
    enum class ResistanceGear { None, Frost, Nature };

    void OnReadyCheck(Player* requester);
    ResistanceGear GearFor(Player* member);
    bool ReadyForPull(Player* tank, Unit* target);
    bool Tick(PlayerbotAI* ai);
    Player* AssignedBossTank(Player* bot, Unit* target);
    bool AllowsTarget(Player* bot, Unit* target);
    bool AllowsAttack(Player* bot, Unit* target);
    bool PriorityAdd(Player* bot, Unit* target);
    Player* ResistanceTank(Player* member, bool frost);
}
