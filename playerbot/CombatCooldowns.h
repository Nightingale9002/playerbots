#pragma once

#include "Common.h"

class Unit;
class Player;
class PlayerbotAI;
struct SpellEntry;

namespace ai { namespace combatcooldowns {
    enum class Action { None, Relief, IceBlock, ColdSnap, Readiness, Preparation };
    void BeginFrame(PlayerbotAI* ai);
    void ObserveDamage(Unit* dealer, Unit* victim, uint32 damage, bool periodic);
    void ObserveCast(Unit* caster, SpellEntry const* spell);
    bool AllowCast(Player* bot, SpellEntry const* spell, bool item, Unit* target);
    bool HasBossBurstTarget(Player* bot, SpellEntry const* spell, Unit* target);
    bool HasBurstCandidate(PlayerbotAI* ai, Unit* target);
    double RemainingSeconds(PlayerbotAI* ai, Unit* target);
    Action PlanRelief(PlayerbotAI* ai, Unit* target);
    void SelectReliefTarget(PlayerbotAI* ai, Unit* target);
    void TrackBlock(Player* bot, uint32 spell, Unit* threatTarget);
    bool Recover(PlayerbotAI* ai);
}}
