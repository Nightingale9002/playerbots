#include "playerbot/EncounterTactics.h"
#include "playerbot/EncounterAddRange.h"
#include "playerbot/EncounterGroupRuntime.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/encounters/curator/curator.h"
#include "playerbot/encounters/magtheridon/magtheridon.h"
#include "playerbot/encounters/malacrass/malacrass.h"
#include "Grids/CellImpl.h"
#include "Grids/GridNotifiers.h"
#include "Grids/GridNotifiersImpl.h"

namespace encountertactics
{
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
