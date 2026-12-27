#pragma once

#include "playerbot/playerbot.h"
#include "playerbot/strategy/RaidDebuffPolicy.h"
#include "Groups/Group.h"
#include "Spells/SpellMgr.h"
#include "Spells/Spell.h"
#include "Spells/SpellAuras.h"
#include "Spells/SpellStacking.h"
#include "Movement/MoveSpline.h"
#include "playerbot/EscapePathSafety.h"
#include "Grids/CellImpl.h"
#include "Grids/GridNotifiers.h"
#include "Grids/GridNotifiersImpl.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/ScriptDevAI/scripts/eastern_kingdoms/zulaman/zulaman.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>
#include <list>

namespace ai { struct HazardPosition; }

namespace ai::zuljin {

    constexpr uint32 Boss = 23863, FlameBreath = 43215, PillarTrigger = 43218;


    constexpr uint32 BearForm = 42594, EagleForm = 42606, LynxForm = 42607, DragonhawkForm = 42608;


    constexpr uint32 Paralysis = 43095, ClawRage = 42583, LynxRush = 43153;


    constexpr uint32 Vortex = 24136, VortexAura = 43120, VortexDamage = 43121, MassDispel = 32375;

    Creature* ActiveBoss(Player* bot);
    // The player keeps the mark longer than the boss keeps striking.
    // Only the active strike train can justify a full-health pre-cast.
    inline Aura* ClawPulse(Unit* patient)
    {
        if (!patient || !patient->IsPlayer() || patient->GetMapId() != 568
            || !patient->HasAura(ClawRage, EFFECT_INDEX_1)
            || patient->IsImmuneToDamage(SPELL_SCHOOL_MASK_NORMAL)) return nullptr;
        Creature* boss = ActiveBoss(static_cast<Player*>(patient));
        return boss && boss->GetVictim() == patient ? boss->GetAura(43149, EFFECT_INDEX_0) : nullptr;
    }

    inline Aura* RushBleed(Unit* patient)
    {
        auto* bleed = patient && patient->IsPlayer() && patient->GetMapId() == 568
            ? patient->GetAura(LynxRush, EFFECT_INDEX_2) : nullptr;
        return bleed && !patient->IsImmuneToDamage(SPELL_SCHOOL_MASK_NORMAL) ? bleed : nullptr;
    }

    // Lynx Rush temporarily swaps the victim on each charge. It does
    // not warrant the immunity reserved for Claw Rage or critical bleeds.
    inline bool RoutineRush(Player* patient)
    {
        if (!patient || patient->GetMapId() != 568 || patient->GetHealthPercent() < 35.0f
            || patient->HasAura(ClawRage, EFFECT_INDEX_1)) return false;
        // Rush changes the victim before the charge applies its bleed.
        Creature* boss = ActiveBoss(patient);
        return boss && boss->HasAura(43152) && (boss->GetVictim() == patient || RushBleed(patient));
    }

    bool Eagle(Player* bot);
    bool HoldForThreatReset(Player* bot, Unit* target);
    bool ReserveDirectDamage(Unit* target, unsigned lifetimeMs);
    bool AllowsPetSpell(Player* owner, uint32 spellId);
    bool RecallPet(Player* bot, Unit* target);
    Creature* RecoveryBoss(Player* bot);
    bool EagleCurseTarget(Player* bot, Unit* target);
    std::vector<Creature*> Vortexes(Player* bot);
    bool CastFits(float distance, float radius, float speed, uint32 castMs, uint32 marginMs);
    bool EagleSpread(Player* bot);
    Unit* ChasingVortex(Player* bot);
    struct EaglePoint { float x, y, z; };
    bool PreferBridgeInterior(Player* bot);
    bool InsideBridgeTurn(float y);
    float PlatformEdgePenalty(float x, float y);
    bool KitePoint(Player* bot, Unit* vortex, EaglePoint& out);
    EaglePoint const* BridgeReturnBend(Player* bot, float seatX, float seatY);
    bool WallRole(Player* bot);
    void ObserveWindHit(Player* bot, WorldPacket const& packet);
    bool RecentWindHit(Player* bot);
    void VortexHazards(Player* bot, std::list<HazardPosition>& hazards);
    bool HoldEagleLanding(Player* bot, float x, float y);
    // Both wings and the fire gate. Keep the bridge approach clear.
    struct WallSeat { float x, y; };
    // Separate the waiting runners across the bridge approach. Chase
    // ownership is determined by the vortex, not by these assignments.
    inline constexpr WallSeat EagleEntries[] = {
        {136.0f, 695.0f}, {104.0f, 695.0f}, {120.0f, 695.0f}
    };
    inline constexpr WallSeat WallSeats[] = {
        {140.0f, 705.0f}, {100.0f, 705.0f}, {130.0f, 727.0f},
        {140.0f, 715.0f}, {100.0f, 715.0f}, {110.0f, 727.0f}
    };
    // Keep the middle of the fire gate clear of stationary players.
    // Both side seats are 10 yards away and allow 3 yards of drift.
    inline bool AtFireGateCenter(float x, float y)
    {
        return std::hypot(x - 120.0f, y - 727.0f) < 7.0f;
    }
    float VortexRadius();
    bool VortexPathNear(Unit* vortex, float x, float y, float radius, uint32 horizonMs);
    bool EagleReturnSafe(Player* bot, Movement::PointsArray const& path);
    bool CastWindow(Player* bot, uint32 castMs);
    std::vector<Player*> ParalysisTargets(Player* bot);
// A maximum-coverage circle has a patient on its boundary or two patients
    // on the boundary. Include both circle centers for each pair, plus the mean.
    std::vector<G3D::Vector3> DispelCenters(std::vector<G3D::Vector3> const& points, float radius);
    bool HealingSpell(SpellEntry const* spell);
    bool PureHot(SpellEntry const* spell);
    bool EagleNeedsDirectHeal(float hpPct, float emergencyHp);
    char const* EagleBigHealName(uint8 playerClass);
    bool EagleBigHeal(SpellEntry const* spell);
    bool PeriodicOffense(SpellEntry const* spell);
    bool AllowsEagleSpell(Player* bot, SpellEntry const* spell);
    std::vector<SpellEntry const*> EagleDamageSpells(Player* bot, Unit* target, bool missingOnly = true);
    Player* ProtectionTarget(Player* bot);

} // ai::zuljin
