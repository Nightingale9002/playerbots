#pragma once

#include "Common.h"
#include <optional>

class Player;
class Creature;
class PlayerbotAI;
class Unit;
struct SpellEntry;
namespace encountertactics { struct FormationGeometry; }

namespace ai::hydross
{
    enum class ResistanceGear { None, Frost, Nature };

    struct Tanks
    {
        Player* ice = nullptr;
        Player* nature = nullptr;
        Player* adds = nullptr;
    };

    // No result outside this encounter. Empty roles mean the lock failed.
    std::optional<Tanks> OnReadyCheck(Player* requester);
    ResistanceGear GearFor(Player* member);
    bool ReadyForPull(Player* tank, Unit* target);
    bool WalkInOpening(Player* tank, Unit* target);
    bool Tick(PlayerbotAI* ai);
    Creature* CollectorRecoveryBoss(Player* bot);
    double DamageWindowSeconds(Player* bot, Unit* target);
    Player* HealingAnchor(Player* member);
    Player* AssignedBossTank(Player* bot, Unit* target, Player** scheduled = nullptr);
    bool HasTankDuty(Player* bot);
    bool IsCollector(Player* bot);
    bool HasFormation(Unit const* target);
    encountertactics::FormationGeometry FormationFor(Player* bot, Unit* target);
    bool AllowsTarget(Player* bot, Unit* target);
    bool CollectorWave(Player* bot);
    bool HoldConsecration(Player* bot);
    Player* FrostTotemAnchor(Player* shaman);
    Player* SpawnRescueTarget(Player* collector);
    bool AllowsTankSplash(Player* bot, Unit* target, SpellEntry const* spell);
    bool AllowsSpell(Player* bot, Unit* caster, Unit* target, SpellEntry const* spell, uint8 mask);
    bool AllowsAttack(Player* bot, Unit* target);
    bool PriorityAdd(Player* bot, Unit* target);
    bool HoldRangedSlot(Player* bot, Unit* target);
    Player* ResistanceTank(Player* member, bool frost);
}
