#include "playerbot/encounters/delrissa/delrissa.h"
#include "playerbot/encounters/vexallus/vexallus.h"
#include "playerbot/encounters/kaelthas/kaelthas.h"
#include "playerbot/EncounterTactics.h"
#include "playerbot/EncounterAddRange.h"
#include "playerbot/EncounterGroupRuntime.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/PullbackSafety.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/encounters/curator/curator.h"
#include "playerbot/encounters/hydross/hydross.h"
#include "playerbot/encounters/magtheridon/magtheridon.h"
#include "playerbot/encounters/malacrass/malacrass.h"
#include "Grids/CellImpl.h"
#include "Grids/GridNotifiers.h"
#include "Grids/GridNotifiersImpl.h"
#include <limits>

namespace
{
    using FormationProvider = encountertactics::FormationGeometry (*)(Player*, Unit*);

    FormationProvider FindFormationProvider(Unit const* boss)
    {
        if (ai::hydross::HasFormation(boss)) return ai::hydross::FormationFor;
        return nullptr;
    }
}

namespace encountertactics
{
    FormationGeometry FormationFor(Player* member, Unit* boss)
    {
        auto const provider = FindFormationProvider(boss);
        return provider ? provider(member, boss) : FormationGeometry{};
    }

    float FormationMeleeClearance(Player const* member, Unit const* boss)
    {
        return FindFormationProvider(boss) ? boss->GetCombinedCombatReach(member, true) + MELEE_LEEWAY : 0.0f;
    }

    ai::spread::Point FormationGeometry::RangedGridCenter() const
    {
        if (rangedAnchors.empty()) return bossDestination;
        ai::spread::Point center{};
        for (auto const& anchor : rangedAnchors)
        {
            center.x += anchor.x;
            center.y += anchor.y;
            center.z += anchor.z;
        }
        float const count = float(rangedAnchors.size());
        center.x /= count;
        center.y /= count;
        center.z /= count;
        return center;
    }

    float FormationGeometry::ClosestRangedAnchor(float x, float y) const
    {
        float nearest = std::numeric_limits<float>::infinity();
        for (auto const& anchor : rangedAnchors)
            nearest = std::min(nearest, partypos::Dist2d(x, y, anchor.x, anchor.y));
        return nearest;
    }

    bool FormationGeometry::OutsideMeleeCorridors(float x, float y, float radius) const
    {
        if (radius <= 0.0f) return true;
        for (auto const& segment : meleeCorridors)
            if (ai::pullback::SegmentDistance({x, y, 0.0f}, {segment.start.x, segment.start.y, 0.0f},
                    {segment.end.x, segment.end.y, 0.0f}) < radius)
                return false;
        return true;
    }

    bool InRangeOfAnchor(Map* map, float x, float y, float z, ai::spread::Point const& anchor,
        float minimum, float maximum)
    {
        float const dx = x - anchor.x, dy = y - anchor.y, dz = z - anchor.z;
        float const distanceSq = dx * dx + dy * dy + dz * dz;
        return minimum <= maximum && distanceSq >= minimum * minimum && distanceSq <= maximum * maximum
            && map->IsInLineOfSight(x, y, z + 1.5f, anchor.x, anchor.y, anchor.z + 1.5f, false);
    }

    bool FormationGeometry::InRangeOfAnchors(Map* map, float x, float y, float z, float minimum, float maximum) const
    {
        return std::all_of(rangedAnchors.begin(), rangedAnchors.end(), [&](auto const& anchor)
        {
            return InRangeOfAnchor(map, x, y, z, anchor, minimum, maximum);
        });
    }

    bool FormationGeometry::AllowsRangedPosition(Map* map, float x, float y, float z,
        float clearance, float minimum, float maximum) const
    {
        return OutsideMeleeCorridors(x, y, clearance) && InRangeOfAnchors(map, x, y, z, minimum, maximum);
    }

    Creature* FindCreature(Player* bot, uint32 entry, float radius, bool engaged)
    {
        if (!bot || !bot->IsInWorld() || !bot->GetMap()) return nullptr;
        Creature* best = nullptr;
        auto consider = [&](Unit* unit)
        {
            if (!unit || unit->GetTypeId() != TYPEID_UNIT || unit->GetEntry() != entry
                || !unit->IsAlive() || !unit->IsInWorld() || !unit->IsInMap(bot)
                || !bot->IsWithinDistInMap(unit, radius)
                || (engaged && (!unit->IsInCombat() || !partypos::EngagedByParty(bot, unit)))) return;
            if (!best || unit->GetObjectGuid() < best->GetObjectGuid()) best = static_cast<Creature*>(unit);
        };
        consider(bot->GetVictim());
        for (Unit* enemy : bot->getAttackers()) consider(enemy);
        if (Group* group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (!member || !member->IsAlive() || !member->IsInWorld() || !member->IsInMap(bot)) continue;
                consider(member->GetVictim());
                for (Unit* enemy : member->getAttackers()) consider(enemy);
            }
        if (best) return best;
        std::list<Creature*> nearby;
        MaNGOS::AllCreaturesOfEntryInRangeCheck check(bot, entry, radius);
        MaNGOS::CreatureListSearcher<MaNGOS::AllCreaturesOfEntryInRangeCheck> searcher(nearby, check);
        Cell::VisitAllObjects(bot, searcher, radius, true);
        for (Creature* unit : nearby) consider(unit);
        return best;
    }

    bool UsesDirectRangeRecovery(Player* bot, Unit* target)
    {
        if (!bot || !target) return false;
        size_t count = 0;
        auto const* rules = ai::spread::CombatRules(count);
        for (size_t i = 0; i < count; ++i)
        {
            auto const& rule = rules[i];
            if (rule.mapId != bot->GetMapId() || !rule.backline) continue;
            if (target->GetEntry() == rule.entry) return true;
            if (target->GetEntry() == rule.priorityAdd && encounteradds::PolicyBoss(bot)) return true;
        }
        return false;
    }
}

namespace
{
    using namespace ai;
    static bool WizardOfOzFireFocus(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        auto const fight = wizardofoz::Inspect(bot);
        Unit* straw = fight.straw;
        if (!fight.active || !straw || !straw->IsInCombat()
            || straw->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_IMMUNE_TO_PLAYER)
            || !PossibleAttackTargetsValue::AllowsTarget(straw, bot)
            || wizardofoz::FireOwner(bot) != bot) return false;
        Unit* target = encountertactics::ManualFocus(bot);
        // Automatic skull marks follow prio; only a player's mark overrides this duty.
        if (target && !bot->GetGroup()->IsPlayerTargetIcon(7)) target = nullptr;
        if (!target) target = straw;
        Unit* previous = bot->GetVictim();
        if (previous != target)
        {
            bot->InterruptNonMeleeSpells(false);
            if (previous) bot->MeleeAttackStop(previous);
            bot->Attack(target, false);
        }
        ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Set(target->GetObjectGuid());
        bot->SetSelectionGuid(target->GetObjectGuid());
        return true;
    }
    static bool RomuloJulianneFocus(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        Unit* target = operalovers::Focus(bot);
        if (!target || PlayerbotAI::IsTank(bot) || PlayerbotAI::IsHeal(bot)
            || !PossibleAttackTargetsValue::AllowsTarget(target, bot)) return false;
        Unit* previous = bot->GetVictim();
        if (previous != target)
        {
            dpsfsm::SuspendOffense(bot);
            if (previous) bot->MeleeAttackStop(previous);
            bot->Attack(target, ai->IsMelee(bot));
            ai->GetAiObjectContext()->GetValue<ObjectGuid>("old target")->Set(
                previous ? previous->GetObjectGuid() : ObjectGuid());
        }
        ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Set(target->GetObjectGuid());
        bot->SetSelectionGuid(target->GetObjectGuid());
        return true;
    }



}

namespace encountertactics
{
    FocusDecision UpdateFocus(PlayerbotAI* ai)
    {
        struct Provider { bool (*update)(PlayerbotAI*); bool orderedPreempt; };
        static Provider const providers[] = {
            {ai::curator::UpdateFocus, false}, {WizardOfOzFireFocus, false},
            {RomuloJulianneFocus, false}, {ai::delrissa::UpdateFocus, false},
            {ai::malacrass::UpdateFocus, true}, {ai::vexallus::UpdateFocus, false},
            {ai::magtheridon::UpdateFocus, false},
        };
        FocusDecision result;
        for (auto const& provider : providers)
            if (provider.update(ai))
            {
                result.ownsFocus = true;
                result.allowsPriorityPreempt &= provider.orderedPreempt;
                result.orderedPreemptOnly |= provider.orderedPreempt;
            }
        return result;
    }
}

namespace encountertactics
{
    bool IgnoresThreat(Unit* target)
    {
        if (!target) return false;
        if (ai::kaelthas::PhaseTwo(target)) return true;
        if (ai::delrissa::RandomThreat(target)) return true;
        if (ai::vexallus::EnergyThreatIrrelevant(target)) return true;
        // Zuljin resets threat on entering eagle form, then stays stunned at
        // the center while the vortices attack independently of boss threat.
        if (target->GetTypeId() == TYPEID_UNIT && target->GetEntry() == 23863
            && target->IsAlive() && target->IsInCombat() && target->HasAura(42606)) return true;
        size_t count = 0;
        auto const* rules = ai::spread::CombatRules(count);
        for (size_t i = 0; i < count; ++i)
            if (rules[i].mapId == target->GetMapId() && rules[i].ignoreThreat
                && (rules[i].entry == target->GetEntry() || rules[i].priorityAdd == target->GetEntry())) return true;
        return false;
    }

    std::array<ObjectGuid, 2> GroupDamageTargets(Player* bot)
    {
        return bot && bot->IsInWorld() && bot->GetMapId() == ai::magtheridon::MapId
            ? ai::magtheridon::DamageFocus(bot) : std::array<ObjectGuid, 2>{};
    }

    bool AllowsGroupDamage(Player* bot, Unit* target, std::array<ObjectGuid, 2> const& targets)
    {
        return targets.front().IsEmpty()
            || (std::find(targets.begin(), targets.end(), target->GetObjectGuid()) != targets.end()
                && ai::magtheridon::AllowsAttack(bot, target));
    }
}
