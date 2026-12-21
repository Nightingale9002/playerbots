#pragma once

#include "Common.h"

class Player;
class Creature;
class PlayerbotAI;
class Unit;
struct SpellEntry;
namespace encountertactics { struct FormationGeometry; }

namespace ai::hydross
{
    enum class ResistanceGear { None, Frost, Nature };

    void OnReadyCheck(Player* requester);
    ResistanceGear GearFor(Player* member);
    bool ReadyForPull(Player* tank, Unit* target);
    bool WalkInOpening(Player* tank, Unit* target);
    bool Tick(PlayerbotAI* ai);
    Creature* CollectorRecoveryBoss(Player* bot);
    double DamageWindowSeconds(Player* bot, Unit* target);
    Player* HealingAnchor(Player* member);
    Player* AssignedBossTank(Player* bot, Unit* target, Player** scheduled = nullptr);
    bool IsCollector(Player* bot);
    bool HasFormation(Unit const* target);
    encountertactics::FormationGeometry FormationFor(Player* bot, Unit* target);
    bool AllowsTarget(Player* bot, Unit* target);
    bool CollectorWave(Player* bot);
    bool HoldConsecration(Player* bot);
    Player* FrostTotemAnchor(Player* shaman);
    Player* SpawnRescueTarget(Player* collector);
    bool AllowsCollectorSplash(Player* bot, Unit* target, SpellEntry const* spell);
    bool AllowsSpell(Player* bot, Unit* caster, Unit* target, SpellEntry const* spell, uint8 mask);
    bool AllowsAttack(Player* bot, Unit* target);
    bool PriorityAdd(Player* bot, Unit* target);
    Player* ResistanceTank(Player* member, bool frost);
}
