#pragma once
#include "DungeonActions.h"
#include "playerbot/strategy/generic/KarazhanDungeonStrategies.h"
#include "ChangeStrategyAction.h"
#include "UseItemAction.h"

namespace ai
{
    class KarazhanEnableDungeonStrategyAction : public ChangeAllStrategyAction
    {
    public:
        KarazhanEnableDungeonStrategyAction(PlayerbotAI* ai) : ChangeAllStrategyAction(ai, "enable karazhan strategy", "+karazhan") {}
    };

    class KarazhanDisableDungeonStrategyAction : public ChangeAllStrategyAction
    {
    public:
        KarazhanDisableDungeonStrategyAction(PlayerbotAI* ai) : ChangeAllStrategyAction(ai, "disable karazhan strategy", "-karazhan") {}
    };

    class NetherspiteEnableFightStrategyAction : public ChangeAllStrategyAction
    {
    public:
        NetherspiteEnableFightStrategyAction(PlayerbotAI* ai) : ChangeAllStrategyAction(ai, "enable netherspite fight strategy", "+netherspite") {}
    };

    class NetherspiteDisableFightStrategyAction : public ChangeAllStrategyAction
    {
    public:
        NetherspiteDisableFightStrategyAction(PlayerbotAI* ai) : ChangeAllStrategyAction(ai, "disable netherspite fight strategy", "-netherspite") {}
    };

    class VoidZoneMoveAwayAction : public MoveAwayFromCreature
    {
    public:
        VoidZoneMoveAwayAction(PlayerbotAI* ai) : MoveAwayFromCreature(ai, "move away from void zone", 16697, 6.0f) {}
    };

    class RemoveNetherPortalBuffsFromNetherspiteAction : public Action
    {
    public:
        RemoveNetherPortalBuffsFromNetherspiteAction(PlayerbotAI* ai) : Action(ai, "remove nether portal buffs from netherspite") {}
        virtual bool Execute(Event& event) override;
    };

    class AddNetherPortalPerseverenceForTankAction : public Action
    {
    public:
        AddNetherPortalPerseverenceForTankAction(PlayerbotAI* ai) : Action(ai, "add nether portal - perseverence for tank") {}
        bool Execute(Event& event) override
        {
            if (ai->IsTank(bot))
            {
                ai->AddAura(bot, 30421);
                NetherspiteFightStrategy* strategy = NetherspiteFightStrategy::Get(ai);
                if (strategy)
                {
                    // Need to fixate aggro to mimic red beam spell hit script
                    Unit* target = ai->GetUnit(strategy->GetBossGuid());
                    if (target)
                        target->FixateTarget(bot);
                }
                    
                return true;
            }
            
            return false;

        }
    };

    class RemoveNetherPortalPerseverenceAction : public Action
    {
    public:
        RemoveNetherPortalPerseverenceAction(PlayerbotAI* ai) : Action(ai, "remove nether portal - perseverence") {}
        bool Execute(Event& event) override
        {
            bot->RemoveAurasDueToSpell(30421);
            return true;
        }
    };

    class RemoveNetherPortalSerenityAction : public Action
    {
    public:
        RemoveNetherPortalSerenityAction(PlayerbotAI* ai) : Action(ai, "remove nether portal - serenity") {}
        bool Execute(Event& event) override
        {
            bot->RemoveAurasDueToSpell(30422);
            return true;
        }
    };

    class RemoveNetherPortalDominanceAction : public Action
    {
    public:
        RemoveNetherPortalDominanceAction(PlayerbotAI* ai) : Action(ai, "remove nether portal - dominance") {}
        bool Execute(Event& event) override
        {
            bot->RemoveAurasDueToSpell(30423);
            return true;
        }
    };

    class ShadeOfAranEnableFightStrategyAction : public ChangeAllStrategyAction
    {
    public:
        ShadeOfAranEnableFightStrategyAction(PlayerbotAI* ai) : ChangeAllStrategyAction(ai, "enable shade of aran fight strategy", "+shade of aran") {}
    };

    class ShadeOfAranDisableFightStrategyAction : public ChangeAllStrategyAction
    {
    public:
        ShadeOfAranDisableFightStrategyAction(PlayerbotAI* ai) : ChangeAllStrategyAction(ai, "disable shade of aran fight strategy", "-shade of aran") {}
    };

    class ShadeOfAranMoveAwayAction : public MoveAwayFromCreature
    {
    public:
        ShadeOfAranMoveAwayAction(PlayerbotAI* ai) : MoveAwayFromCreature(ai, "move away from shade of aran", 16524, 22.0f, false, false) {}
        bool Execute(Event& event) override;
        bool ShouldReactionInterruptMovement() const override { return false; }
        bool ShouldReactionInterruptCast() const override { return false; }
    };

    class ShadeOfAranFirePhaseStartedAction : public Action
    {
    public:
        ShadeOfAranFirePhaseStartedAction(PlayerbotAI* ai) : Action(ai, "start aran fire phase") {}
        bool Execute(Event& event) override;
    };

    class ShadeOfAranFrostPhaseStartedAction : public Action
    {
    public:
        ShadeOfAranFrostPhaseStartedAction(PlayerbotAI* ai) : Action(ai, "start aran frost phase") {}
        bool Execute(Event& event) override;
    };

    class ShadeOfAranArcanePhaseStartedAction : public Action
    {
    public:
        ShadeOfAranArcanePhaseStartedAction(PlayerbotAI* ai) : Action(ai, "start aran arcane phase") {}
        bool Execute(Event& event) override;
    };

    class ShadeOfAranArcanePhaseEndedAction : public Action
    {
    public:
        ShadeOfAranArcanePhaseEndedAction(PlayerbotAI* ai) : Action(ai, "end aran arcane phase") {}
        bool Execute(Event& event) override;
    };

    class ShadeOfAranElementalsAction : public Action
    {
    public:
        ShadeOfAranElementalsAction(PlayerbotAI* ai) : Action(ai, "start aran elementals") {}
        bool Execute(Event& event) override;
    };

    class BigBadWolfEnableFightStrategyAction : public ChangeAllStrategyAction
    {
    public:
        BigBadWolfEnableFightStrategyAction(PlayerbotAI* ai) : ChangeAllStrategyAction(ai, "enable big bad wolf fight strategy", "+big bad wolf") {}
    };

    class BigBadWolfDisableFightStrategyAction : public ChangeAllStrategyAction
    {
    public:
        BigBadWolfDisableFightStrategyAction(PlayerbotAI* ai) : ChangeAllStrategyAction(ai, "disable big bad wolf fight strategy", "-big bad wolf") {}
    };

    class BigBadWolfMoveAwayAction : public MoveAwayFromCreature
    {
    public:
        BigBadWolfMoveAwayAction(PlayerbotAI* ai) : MoveAwayFromCreature(ai, "move away from big bad wolf", 17521, 28.0f, true) {}
    };

    // Orbit constants for the Big Bad Wolf fixate kite (Karazhan Opera, 17521).
    // A group is not a formation: this is a temporary movement, it never touches
    // plan.routes / PreparedRoute / AssignSeats.
    namespace bigbadwolfkite
    {
        uint32 constexpr WOLF_ENTRY = 17521;            // The Big Bad Wolf
        uint32 constexpr MARKED_AURA = 30756;           // Little Red Riding Hood (player debuff)
        float constexpr KITE_RADIUS = 10.0f;            // inner edge of the orbit band
        float constexpr KITE_RADIUS_OUTER = 11.5f;      // outer edge: clear the 10 yd Terrifying Howl
        float constexpr KITE_RADIUS_TOLERANCE = 1.5f;   // band slack before a radial correction
        float constexpr KITE_ANGLE_STEP = 0.40f;        // rad per sample (~23 deg; ~4.6 yd at 11.5 yd)
        uint32 constexpr KITE_REPATH_MS = 500;          // recompute cadence
        float constexpr KITE_TARGET_DRIFT = 1.5f;       // re-issue only when the target moved this much
        unsigned constexpr KITE_ARC_POINTS = 3;         // arc samples for the rounded corner fold
        float constexpr KITE_EMERGENCY_DIST = 6.5f;     // closer than this: pull straight out first
        int constexpr KITE_ROTATE_DIR = +1;             // orbit direction; a single sign to flip if needed
        float constexpr KITE_ARENA_CENTER_X = -10892.0f; // Opera stage centre (wolf spawn)
        float constexpr KITE_ARENA_CENTER_Y = -1758.0f;
        float constexpr KITE_ARENA_RADIUS = 28.0f;      // waypoints are clamped inside this circle
    }

    // Kites the Big Bad Wolf: orbits the wolf's live position inside the
    // 10.0-11.5 yd band, clockwise, with 3-point arc waypoints for rounded
    // corners. Re-issues at most every KITE_REPATH_MS.
    class BigBadWolfKiteAction : public MovementAction
    {
    public:
        BigBadWolfKiteAction(PlayerbotAI* ai) : MovementAction(ai, "kite big bad wolf") {}
        bool Execute(Event& event) override;
        bool isPossible() override;
        // The marked member must move even when the "stay" strategy is loaded.
        bool isUseful() override { return true; }
    };

    class PrinceMalchezaarEnableFightStrategyAction : public ChangeAllStrategyAction
    {
    public:
        PrinceMalchezaarEnableFightStrategyAction(PlayerbotAI* ai) : ChangeAllStrategyAction(ai, "enable prince malchezaar fight strategy", "+prince malchezaar") {}
    };

    class PrinceMalchezaarDisableFightStrategyAction : public ChangeAllStrategyAction
    {
    public:
        PrinceMalchezaarDisableFightStrategyAction(PlayerbotAI* ai) : ChangeAllStrategyAction(ai, "disable prince malchezaar fight strategy", "-prince malchezaar") {}
    };

    class NetherspiteInfernalMoveAwayAction : public MoveAwayFromCreature
    {
    public:
        NetherspiteInfernalMoveAwayAction(PlayerbotAI* ai) : MoveAwayFromCreature(ai, "move away from netherspite infernal", 17646, 22.0f, false, true) {}

        bool Execute(Event& event) override;
    };

    class PrinceMalchezaarMoveAwayAction : public MoveAwayFromCreature
    {
    public:
        PrinceMalchezaarMoveAwayAction(PlayerbotAI* ai) : MoveAwayFromCreature(ai, "move away from prince malchezaar", 15690, 32.0f, false, true) {}
    };
    
}