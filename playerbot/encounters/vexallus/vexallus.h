#pragma once
#include "playerbot/BossBurstPolicy.h"

#include "playerbot/playerbot.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/DebuffRecovery.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "Groups/Group.h"
#include "Maps/Map.h"
#include "Spells/SpellAuras.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include <algorithm>
#include <cstdlib>
#include <map>
#include <mutex>
#include <set>
#include <tuple>

namespace ai::vexallus {

    constexpr uint32 MapId = 585;


    constexpr uint32 Boss = 24744;


    constexpr uint32 PureEnergy = 24745;


    constexpr uint32 OverloadAura = 44352;


    constexpr uint32 OverloadDamage = 44353;


    constexpr uint32 Feedback = 44335;



    struct Task
    {
        ObjectGuid owner, target;
        bool operator==(Task const& other) const { return owner == other.owner && target == other.target; }
    };


    struct Plan
    {
        ObjectGuid boss, collector;
        std::vector<Task> tasks;
        std::vector<ObjectGuid> energyPair;
        std::vector<Task> waveAssignments;
        std::set<ObjectGuid> pendingCleanses;
        unsigned wave = 0;
        bool active = false, overload = false;
    };

    Creature* Leader(Unit const* energy);
    bool LiveEnergy(Unit const* energy);
    bool EnergyThreatIrrelevant(Unit* energy);
    unsigned Stacks(Player* member);
    bool Collector(Player* member, Player* bot, Creature* boss, bool includeTank = false);
// Cast admission also needs the live phase while Build probes collectors.
    // Keep this lookup independent of Current's mutex and cached assignment.
    Creature* ActiveBoss(Player* bot);
    void AssignSpread(Player* bot, Creature* boss, std::vector<Creature*> const& energies,
        Plan const& previous, Plan& plan, bool includeTank = false, bool distinct = false);
    Plan HeroicPlan(Player* bot, Creature* boss, std::vector<Creature*> const& energies,
        Plan const& previous, Plan plan);
    Plan Build(Player* bot, Plan const& previous);
    Plan Current(Player* bot);
    bool HoldFeedbackCleanse(Player* bot);
    Creature* OverloadBoss(Player* bot);
    bool AllowsHealing(Player* healer, Unit* target);
    bool IsOverload(Unit const* source, uint32 spell);
    bool AllowsTarget(Unit const* target, Player* bot);

} // ai::vexallus

namespace ai::vexallus { Unit* FocusTarget(Player* bot, Plan const& plan); bool WandResting(Player* bot); }

namespace ai::vexallus
{
    bossburst::Decision BurstDecision(Player* bot);
    bool TryBurst(PlayerbotAI* ai, bossburst::Actions const& actions);
}

namespace ai::vexallus { bool UpdateFocus(PlayerbotAI* ai); }
