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

namespace ai::zuljin {

    constexpr uint32 Boss = 23863;


    constexpr uint32 BearForm = 42594, EagleForm = 42606, LynxForm = 42607;


    constexpr uint32 Paralysis = 43095, ClawRage = 42583, LynxRush = 43153;


    constexpr uint32 Vortex = 24136, VortexAura = 43120, VortexDamage = 43121, MassDispel = 32375;

    Creature* ActiveBoss(Player* bot);
    bool Eagle(Player* bot);
    bool EagleCurseTarget(Player* bot, Unit* target);
    std::vector<Creature*> Vortexes(Player* bot);
    bool CastFits(float distance, float radius, float speed, uint32 castMs, uint32 marginMs);
    bool EagleSoakRole(bool healer, bool melee, uint8 classId);
    bool EagleSoaks(Player* bot);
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
