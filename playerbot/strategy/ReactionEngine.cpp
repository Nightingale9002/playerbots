
#include "playerbot/playerbot.h"

#include "ReactionEngine.h"
#include "Spells/Spell.h"
#include "MotionGenerators/MotionMaster.h"
#include "playerbot/TargetCastAdmission.h"
#include "playerbot/encounters/magtheridon/magtheridon.h"
#include "playerbot/strategy/actions/DungeonActions.h"
#include "playerbot/strategy/triggers/BotStateTriggers.h"
#include "playerbot/strategy/triggers/ChatCommandTrigger.h"
#include <cstdio>
#include <cstdlib>
#include <iomanip>
#include <map>
#include <memory_resource>
#include <set>
#include <vector>

using namespace ai;

namespace
{
    void TraceReaction(PlayerbotAI* ai, Action* action, Event const& event, char const* phase, int result)
    {
        static uint32 const tracedGuid = []()
        {
            uint32 guid = 0;
            char trailing = 0;
            char const* selector = std::getenv("PB_REACTION_TRACE");
            return selector && std::sscanf(selector, "%u%c", &guid, &trailing) == 1 ? guid : 0;
        }();
        Player* bot = ai->GetBot();
        if (!tracedGuid || !bot || bot->isRealPlayer() || bot->GetGUIDLow() != tracedGuid)
            return;

        Spell* cast = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL);
        sLog.outError("[BOT-REACTION] ms=%u tick=%u guid=%u map=%u inst=%u phase=%s action=\"%s\" source=\"%s\" interruptCast=%u interruptMove=%u cast=%u mana=%u hp=%u result=%d",
            WorldTimer::getMSTime(), ai->GetAITick(), bot->GetGUIDLow(), bot->GetMapId(), bot->GetInstanceId(), phase,
            action->getName().c_str(), event.getSource().c_str(), uint32(action->ShouldReactionInterruptCast()),
            uint32(action->ShouldReactionInterruptMovement()), cast ? cast->m_spellInfo->Id : 0,
            bot->GetPower(POWER_MANA), bot->GetHealth(), result);
    }
}

void Reaction::SetAction(Action* inAction)
{
    if (inAction)
    {
        SetDuration(inAction->GetDuration());
        action = inAction;
    }
}

bool Reaction::Update(uint32 elapsed)
{
    // Update remaining duration
    duration = duration > elapsed ? duration - elapsed : 0;

    // TO DO: Check if the reaction got interrupted (stun, knockback, ...)
    // ...

    // Return true when the reaction has finished
    return !IsActive();
}

ReactionEngine::ReactionEngine(PlayerbotAI* ai, AiObjectContext* factory, BotState engineState) 
: Engine(ai, factory, engineState)
, aiReactionUpdateDelay(0U)
{
    
}

bool ReactionEngine::FindReaction(bool isStunned)
{
    // Don't find a new reaction if the previous reaction is still running
    if(!IsReacting())
    {
        ObserveEvents();

        ActionBasket* reactionItem = NULL;

        // Look for the best reaction (if any available)
        int iterations = 0;
        int iterationsPerTick = queue.Size() *  sPlayerbotAIConfig.iterationsPerTick;
        do 
        {
            // Get the best reaction in the queue (sorted by relevance)
            reactionItem = queue.Peek();
            if (reactionItem)
            {
                const bool skipReactionPrerequisites = reactionItem->isSkipPrerequisites();
                float reactionRelevance = reactionItem->getRelevance();
                // Keep an event value across queue mutation.
                const Event reactionEvent = reactionItem->getEvent();

                // Extract the reaction from the queue (removed)
                ActionNode* reactionNode = queue.Pop(reactionItem);

                // Pairs with Engine::ProcessTriggers(): a reaction that consumed an external packet
                // event must hand its trigger back, or the armed trigger would suppress every later
                // packet of the same opcode (there is no other release path on this engine).
                ReleaseExternalEvent(reactionEvent.getSource());
                if (reactionNode)
                {
                    if (!IsEventTrigger(aiObjectContext->GetTrigger(reactionEvent.getSource())))
                    {
                        delete reactionNode;
                        continue;
                    }
                    Action* reaction = InitializeAction(reactionNode);
                    if (reaction)
                    {
                        // Update the reaction relevance
                        reaction->setRelevance(reactionRelevance);

                        // Check if the reaction is useful
                        if (reaction->isUseful() && (!isStunned || reaction->isUsefulWhenStunned()))
                        {
                            // Process the multipliers
                            for (std::list<Multiplier*>::iterator i = multipliers.begin(); i != multipliers.end(); i++)
                            {
                                reactionRelevance *= (*i)->GetValue(reaction);
                                reaction->setRelevance(reactionRelevance);
                                if (reactionRelevance <= 0.0f)
                                {
                                    // Multiplier made reaction useless
                                    break;
                                }
                            }

                            if (!CanPreemptMaintainedControl(reaction, reactionRelevance))
                            {
                                delete reactionNode;
                                continue;
                            }

                            // Process prerequisites
                            if (!skipReactionPrerequisites)
                            {
                                // Add the prerequisites to the queue with a slight higher relevance than this action to be processed in the next iteration
                                if (MultiplyAndPush(reactionNode->getPrerequisites(), reactionRelevance + 0.02, false, reactionEvent, "prereq"))
                                {
                                    // Add this reaction to the queue again to be processed after the prerequisite
                                    PushAgain(reactionNode, reactionRelevance + 0.01, reactionEvent);
                                    continue;
                                }
                            }

                            // Check if the reaction is possible
                            if ((reactionRelevance > 0.0f) && reaction->isPossible())
                            {
                                // Reaction found
                                incomingReaction.SetAction(reaction);
                                incomingReaction.SetEvent(reactionEvent);
                                TraceReaction(ai, reaction, reactionEvent, "selected", -1);
                                delete reactionNode;
                                break;
                            }
                            else
                            {
                                // Add the alternative reactions to the queue
                                MultiplyAndPush(reactionNode->getAlternatives(), reactionRelevance + 0.03, false, reactionEvent, "alt");
                            }
                        }
                    }

                    // Delete the reaction node
                    delete reactionNode;
                }
            }
        }
        while (reactionItem && ++iterations <= iterationsPerTick);

        // Remove the expired reactions
        queue.RemoveExpired();

        return incomingReaction.IsValid();
    }

    return false;
}

bool ReactionEngine::IsEventTrigger(const Trigger* trigger)
{
    // Chat commands predate IsExternalEvent(), which describes packet retention.
    // Named events and non-null owners alone do not identify an external request.
    return trigger && (trigger->IsExternalEvent()
        || dynamic_cast<const ChatCommandTrigger*>(trigger)
        || dynamic_cast<const CombatStartTrigger*>(trigger)
        || dynamic_cast<const CombatEndTrigger*>(trigger)
        || dynamic_cast<const DeathTrigger*>(trigger)
        || dynamic_cast<const ResurrectTrigger*>(trigger));
}

void ReactionEngine::ProcessEventTriggers()
{
    Engine* sources[] = {this, nullptr};
    // Combat no longer runs its ordinary queue. Its registered packet handlers
    // (the default strategy, for example) still owe their external replies.
    if (ai->currentState == BotState::BOT_STATE_COMBAT)
        if (Engine* combat = ai->engines[(uint8)BotState::BOT_STATE_COMBAT])
            sources[1] = combat;

    // These tree nodes all expire at the end of this observation pass. Share a
    // scoped arena instead of allocating and freeing each node on the heap.
    char triggerStorage[8192];
    std::pmr::monotonic_buffer_resource triggerMemory(triggerStorage, sizeof(triggerStorage));
    std::pmr::map<Trigger*, Event> checked(&triggerMemory);
    std::pmr::set<Trigger*> observed(&triggerMemory);
    for (Engine* source : sources)
    {
        if (!source) continue;
        std::lock_guard<std::recursive_mutex> strategiesLock(source->strategiesMutex);
        for (TriggerNode* node : source->triggers)
        {
            if (!node) continue;
            Trigger* trigger = node->getTrigger();
            if (!trigger)
            {
                trigger = source->aiObjectContext->GetTrigger(node->getName());
                node->setTrigger(trigger);
            }
            if (!IsEventTrigger(trigger)) continue;
            observed.insert(trigger);
            auto found = checked.find(trigger);
            if (found == checked.end())
            {
                if (!(testMode || trigger->IsAlreadyTriggered() || trigger->needCheck()))
                    continue;
                found = checked.emplace(trigger, trigger->Check()).first;
#ifdef PLAYERBOT_ELUNA
                if (Eluna* e = ai->GetBot()->GetEluna())
                    e->OnTriggerCheck(ai, trigger->getName(), !!found->second);
#endif
            }
            if (!!found->second && MultiplyAndPush(node->getHandlers(), 0.0f, false, found->second, "trigger")
                && trigger->IsExternalEvent())
                unhandledExternalEvents[trigger->getName()] = trigger;
        }
    }
    for (Trigger* trigger : observed)
        if (unhandledExternalEvents.find(trigger->getName()) == unhandledExternalEvents.end())
            trigger->Reset();
}

void ReactionEngine::ObserveEvents()
{
    if (eventsObserved) return;
    eventsObserved = true;
    aiObjectContext->Update();
    ai->HandleCommands();
    ProcessEventTriggers();
}

void ReactionEngine::Advance(uint32 elapsed)
{
    aiReactionUpdateDelay = aiReactionUpdateDelay > elapsed ? aiReactionUpdateDelay - elapsed : 0U;
    if (CanUpdateAIReaction() && IsReacting() && ongoingReaction.Update(elapsed))
        StopReaction();
}

bool ReactionEngine::PrepareBossPriority(uint32 elapsed)
{
    eventsObserved = false;
    Advance(elapsed);
    Player* bot = ai->GetBot();
    if (!bot->IsInWorld() || !bot->IsAlive() || !bot->IsInCombat()
        || bot->IsBeingTeleported() || HasIncomingReaction())
        return false;
    if (IsReacting() && IsEventTrigger(aiObjectContext->GetTrigger(ongoingReaction.GetEvent().getSource())))
        return false;
    ObserveEvents();
    return queue.Peek() == nullptr;
}

bool ReactionEngine::PrepareAutonomous()
{
    if (!CanUpdateAIReaction() || IsReacting() || HasIncomingReaction())
        return false;
    ObserveEvents();
    return true;
}

bool ReactionEngine::ExecuteAutonomous(Action* action, Event& event, bool* realExecuted)
{
    if (realExecuted) *realExecuted = false;
    if (!CanPreemptMaintainedControl(action, action->getRelevance()))
        return false;
    // The FSM selects and executes once; the reaction facility only retains its
    // existing listener/duration protocol. Execute may reset every engine.
    Event executionEvent(event);
    incomingReaction.SetAction(action);
    incomingReaction.SetEvent(executionEvent);
    TraceReaction(ai, action, executionEvent, "selected-fsm", -1);
    MotionMaster::MovementScope movementOwner(*ai->GetBot()->GetMotionMaster(), MovementOwner::Reaction);
    if (action->ShouldReactionInterruptCastBeforeExecute())
        ai->InterruptSpell(true, /*keepUsefulHeals=*/true);
    if (action->ShouldReactionInterruptMovement())
        ai->StopMoving();
    bool executed = false;
    ListenAndExecute(action, executionEvent, &executed);
    if (executed)
        ongoingReaction = incomingReaction;
    incomingReaction.Reset();
    if (realExecuted) *realExecuted = executed;
    return executed;
}

bool ReactionEngine::CanPreemptMaintainedControl(Action* action, float relevance)
{
    if (!action) return true;
    bool const interrupts = action->ShouldReactionInterruptCast()
        || action->ShouldReactionInterruptMovement() || IsMechanicCastAction(action);
    if (ai::magtheridon::CastingAbyssalBanish(ai->GetBot()))
        return (!interrupts && !action->ShouldReactionInterruptCastBeforeExecute())
            || dynamic_cast<MoveAwayFromHazard*>(action) != nullptr;
    if (!interrupts || !ai::targetadmission::MaintainingControlCast(ai->GetBot())) return true;
    // Keep the existing emergency band and native hazard escape above upkeep.
    // Ordinary high-ranked positioning is not itself an emergency cast permit.
    return (relevance >= ACTION_EMERGENCY && relevance < ACTION_PASSTROUGH)
        || dynamic_cast<MoveAwayFromHazard*>(action)
        || (relevance >= ACTION_CRITICAL_HEAL && IsRestrictedSupportAction(action, relevance));
}

bool ReactionEngine::StartReaction()
{
    bool reactionExecuted = false;
    if (incomingReaction.IsValid())
    {
        // Execute the incoming reaction
        Action* action = incomingReaction.GetAction();
        if (IsEventTrigger(aiObjectContext->GetTrigger(incomingReaction.GetEvent().getSource()))
            && CanPreemptMaintainedControl(action, action->getRelevance()))
            reactionExecuted = ListenAndExecute(action, incomingReaction.GetEvent());
        if (reactionExecuted)
        {
            // Move the incoming reaction to the ongoing reaction
            ongoingReaction = incomingReaction;
        }

        // Remove the incoming reaction
        incomingReaction.Reset();
    }

    return reactionExecuted;
}

void ReactionEngine::StopReaction()
{
    ongoingReaction.Reset();
    aiReactionUpdateDelay = 0U;

    // TO DO: Interrupt if the action is still running
    // ...
}

bool ReactionEngine::Update(uint32 elapsed, bool minimal, bool isStunned, bool& reactionFound)
{
    Advance(elapsed);

    reactionFound = false;

    // Can update reaction?
    if (CanUpdateAIReaction())
    {
        if (!IsReacting())
        {
            if (HasIncomingReaction())
            {
                // Start the incoming reaction
                StartReaction();
            }
            else
            {
                // Look for an available reaction
                if (FindReaction(isStunned))
                {
                    reactionFound = true;
                }
            }
        }

        // Only add a reaction update delay if no reaction is pending or currently running
        if (!HasIncomingReaction() && !IsReacting())
        {
            if (aiReactionUpdateDelay < sPlayerbotAIConfig.reactDelay)
                aiReactionUpdateDelay = minimal ? sPlayerbotAIConfig.reactDelay * 10 : sPlayerbotAIConfig.reactDelay;
        }
    }

    // The next standalone event update starts a fresh observation window.
    eventsObserved = false;
    return HasIncomingReaction() || IsReacting();
}

bool ReactionEngine::ListenAndExecute(Action* action, Event& event)
{
    return ListenAndExecute(action, event, nullptr);
}

bool ReactionEngine::ListenAndExecute(Action* action, Event& event, bool* realExecuted)
{
    bool actionExecuted = false;
    bool executed = false;
    if (actionExecutionListeners.Before(action, event))
    {
        bool const allowed = actionExecutionListeners.AllowExecution(action, event);
        executed = allowed ? action->Execute(event) : false;
        actionExecuted = allowed ? executed : true;
        if (actionExecuted)
        {
            if (!incomingReaction.GetAction()) //Prevent reset during action.
                incomingReaction.SetAction(action);
            ai->SetActionDuration(action);
        }
    }

    if (realExecuted) *realExecuted = executed;

    if (ai->HasStrategy("debug", BotState::BOT_STATE_NON_COMBAT))
    {
        std::ostringstream out;
        out << "do: ";
        out << action->getName();
        if (actionExecuted)
            out << " 1 (";
        else
            out << " 0 (";

        out << std::fixed << std::setprecision(2);
        out << action->getRelevance() << ")";

        if (!event.getSource().empty())
            out << " [" << event.getSource() << "]";

        out << " [reaction]";

        if(actionExecuted)
            out << " (duration: " << ((float)incomingReaction.GetDuration() / static_cast<float>(IN_MILLISECONDS)) << "s)";

        ai->TellPlayerNoFacing(ai->GetMaster(), out);
    }

    actionExecuted = actionExecutionListeners.OverrideResult(action, actionExecuted, event);
    actionExecutionListeners.After(action, actionExecuted, event);
    TraceReaction(ai, action, event, "executed", actionExecuted ? 1 : 0);
    return actionExecuted;
}

ai::Action* ReactionEngine::InitializeAction(ActionNode* actionNode)
{
    Action* action = actionNode->getAction();
    if (!action)
    {
        action = aiObjectContext->GetAction(actionNode->getName());
        actionNode->setAction(action);
    }

    if (action)
    {
        action->SetReaction(true);
    }

    return action;
}

void ReactionEngine::SetReactionDuration(const Action* action)
{
    if (action && (IsReacting() || HasIncomingReaction()))
    {
        if (ongoingReaction.GetAction() == action)
        {
            ongoingReaction.SetDuration(action->GetDuration());
        }
        else if (incomingReaction.GetAction() == action)
        {
            incomingReaction.SetDuration(action->GetDuration());
        }
    }
}

bool ReactionEngine::CancelReaction(char const* actionName)
{
    bool cancelled = false;
    if (Action* action = ongoingReaction.GetAction(); action && action->getName() == actionName)
    {
        StopReaction();
        cancelled = true;
    }
    if (Action* action = incomingReaction.GetAction(); action && action->getName() == actionName)
    {
        incomingReaction.Reset();
        cancelled = true;
    }
    return cancelled;
}

void ReactionEngine::Reset()
{
    ongoingReaction.Reset();
    incomingReaction.Reset();
    aiReactionUpdateDelay = 0U;
    eventsObserved = false;
}

bool ReactionEngine::CanUpdateAIReaction() const
{
    Player* bot = ai->GetBot();
    return (aiReactionUpdateDelay < 100U) && 
            bot->IsInWorld() &&
           !bot->IsBeingTeleported();
}

const Reaction* ReactionEngine::GetReaction() const
{
    const Reaction* reaction = nullptr;
    if (ongoingReaction.IsValid())
    {
        reaction = &ongoingReaction;
    }
    else if (incomingReaction.IsValid())
    {
        reaction = &incomingReaction;
    }

    return reaction;
}
