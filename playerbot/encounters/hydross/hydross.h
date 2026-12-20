#pragma once

#include "Common.h"
#include "playerbot/SpreadGeometry.h"

class Player;
class PlayerbotAI;
class Unit;
struct SpellEntry;

namespace ai::hydross
{
    enum class ResistanceGear { None, Frost, Nature };

    void OnReadyCheck(Player* requester);
    ResistanceGear GearFor(Player* member);
    bool ReadyForPull(Player* tank, Unit* target);
    bool WalkInOpening(Player* tank, Unit* target);
    bool Tick(PlayerbotAI* ai);
    Player* AssignedBossTank(Player* bot, Unit* target);
    struct PullRoute
    {
        spread::Point turn;
        spread::Point destination;
        spread::Point ice;
        spread::Point nature;
        spread::Point iceExit;
    };
    PullRoute PlannedPullRoute(Player* bot, Unit* target);
    float RangedMeleeClearance(Player const* bot, Unit const* target);
    bool AllowsTarget(Player* bot, Unit* target);
    bool AllowsSpell(Player* bot, Unit* caster, Unit* target, SpellEntry const* spell, uint8 mask);
    bool AllowsAttack(Player* bot, Unit* target);
    bool PriorityAdd(Player* bot, Unit* target);
    Player* ResistanceTank(Player* member, bool frost);
}
