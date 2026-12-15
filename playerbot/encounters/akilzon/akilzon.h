#pragma once

#include "playerbot/playerbot.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/ScriptDevAI/scripts/eastern_kingdoms/zulaman/zulaman.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "Entities/DynamicObject.h"
#include "Spells/SpellMgr.h"
#include "Maps/MapPersistentStateMgr.h"
#include "Globals/ObjectMgr.h"
#include <array>
#include <map>
#include <set>

namespace ai::akilzon {
    bool GauntletNeedsMove(Player* bot, partypos::Slot const& slot);

    constexpr uint32 Eagle = 24858;


    constexpr uint32 Seed = 27243;


    constexpr uint32 SeedExplosion = 27285;


    constexpr size_t SeedPackSize = 3;


    constexpr uint32 GauntletEagle = 24159;


    constexpr uint32 GauntletWarrior = 24225;

// Native linking order, not GUID/Y order: the road turns at pair three.
    constexpr std::array<uint32, 4> GauntletWalkers = {{5680398, 5680400, 5680399, 5680401}};


    constexpr std::array<uint32, 4> GauntletProtectors = {{5680404, 5680403, 5680402, 5680405}};


    constexpr uint32 GauntletTempest = 5680395;

struct GauntletProgress
    {
        bool released = false, finalReleased = false, firstPairsEngaged = false;
        bool campConsecrated = false, rallyReleased = false, followersReleased = false;
        float rallyY = 0.0f;
        std::set<uint32> mountingAttempted, mountingResolved;
        std::set<uint32> rideArrived;
        std::set<uint32> wallPassed, entered;
    };

    std::set<Unit*> GauntletEnemies(Player* bot);
    bool GauntletSpawnDead(Player* bot, uint32 guid);
    bool GauntletFinished(Player* bot);
    bool GauntletActive(Player* bot);
    Player* GauntletTank(Player* bot);
    bool GauntletOnFoot(Player* lead);
    std::set<Unit*> GauntletEnemies(Player* bot);
    Player* GauntletPullTank(Player* bot);
    bool GauntletSpawnDead(Player* bot, uint32 guid);
// The road ended when the Tempest died. Remaining spawned adds are ordinary
    // combat targets from then on, not a reason to keep walking road seats.
    bool GauntletFinished(Player* bot);
    GauntletProgress& GauntletMemory(Player* bot);
    void GauntletBeginFrame(Player* bot);
    enum class GauntletRide { None, Riding, Arrived };
    GauntletRide GauntletRideOf(Player* bot);
    bool GauntletPreparingWithLeader(Player* bot);
    bool GauntletWantsMount(Player* bot);
    void GauntletMountResolved(Player* bot);
    bool GauntletCampCombatReady(Player* bot, Player* lead);
    bool GauntletTravelHeld(Player* bot);
    bool GauntletRideSlot(Player* bot, partypos::Slot& out);
    bool GauntletCampOpening(Player* bot);
    void GauntletCampConsecrated(Player* bot);
    uint32 GauntletStage(Player* bot);
    int GauntletDamagePriority(Player* bot, Unit* enemy);
// Walkers share priority 5. Their scripted order is only a same-tier tie-break.
    int GauntletDamageOrder(Player* bot, Unit* enemy);
    bool GauntletDamageHeld(Player* bot, Unit* enemy);
    bool GauntletAdvanceReady(Player* bot);
    bool GauntletTankAdvance(Player* bot);
    bool GauntletBurstTarget(Player* bot, Unit* enemy);
    bool GauntletRunIn(Player* bot);
    DynamicObject* GauntletConsecration(Player* bot, Player* tank);
    bool InsideConsecration(Unit* unit, DynamicObject* ground);
    Player* GauntletAssignedTank(Player* bot, Unit* enemy);
    bool GauntletPermitsPull(Player* bot, Unit* enemy);
    void GauntletAppendPullTargets(Player* bot, float range, std::vector<Unit*>& targets);
    bool GauntletPermitsApproach(Player* bot, Unit* enemy);
    bool GauntletAdvanceSlot(Player* bot, partypos::Slot& out);
    Player* GauntletReturnTank(Player* bot, std::set<Unit*> const& enemies);
    DynamicObject* GauntletConsecration(Player* bot, Player* tank = nullptr);
    bool InsideConsecration(Unit* unit, DynamicObject* ground);
// Protection permits a burst against the gathered pack. Magical damage
    // remains native; this is a threat-policy exception, not total immunity.
    bool ProtectedGauntletAoe(Player* bot, Unit* enemy = nullptr);
    bool GauntletRangedPosition(Player* bot);
    bool GauntletPositionActive(Player* bot);
    bool GauntletRouteAllowed(Player* bot, partypos::Slot const& slot,
        std::vector<pullback::Point>* checkedPath = nullptr, pullback::FailureDetails* failure = nullptr);
    bool GauntletCasterSlot(Player* bot, Player* tank, partypos::Slot& out);
    bool GauntletAoeTargetAllowed(Player* bot, Unit* enemy);
    void GauntletGroundPoint(Player* bot, uint32 spellId, float& x, float& y, float& z);
// Feed the existing mechanic slot executor: OT returns into the ground
    // effect instead of starting an independent radial flee controller.
    bool GauntletSlot(Player* bot, partypos::Slot& out);
    Player* MainTank(Player* bot);
    Creature* ActiveBoss(Player* bot);
    bool OpeningHeld(Player* bot, Unit* boss);
    bool RecoverBoss(PlayerbotAI* ai, Creature* boss);
    std::vector<Creature*> LiveEagles(Creature* boss);

} // ai::akilzon

namespace ai::akilzon { bool UpdateFocus(PlayerbotAI* ai); bool IsEagle(Unit const* unit); }

namespace ai::akilzon { bool StormActive(Player* bot); }
