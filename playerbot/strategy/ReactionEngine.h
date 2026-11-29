#pragma once

#include "Engine.h"

namespace ai
{
    struct Reaction
    {
        bool IsValid() const { return action != nullptr; }
        bool IsActive() const { return IsValid() ? duration > 100U : false; }
        void Reset() { action = nullptr; duration = 0U; }

        bool Update(uint32 elapsed);
        
        void SetAction(Action* inAction);
        Action* GetAction() const { return action; }
        
        void SetEvent(const Event& inEvent) { event = Event(inEvent); }
        Event& GetEvent() { return event; }
        
        uint32 GetDuration() const { return duration; }
        void SetDuration(uint32 inDuration) { duration = inDuration; }
        bool ShouldInterruptCast() const { return action ? action->ShouldReactionInterruptCast() : false; }
        bool ShouldInterruptMovement() const { return action ? action->ShouldReactionInterruptMovement() : false; }

    private:
        Event event;
        Action* action = nullptr;
        uint32 duration = 0U;
    };

    class ReactionEngine : public Engine
    {
        friend bool dpsfsm::detail::TickRegisteredActions(PlayerbotAI* ai, dpsfsm::StrategyActionPhase phase);

    public:
        ReactionEngine(PlayerbotAI* ai, AiObjectContext* factory, BotState engineState);

        void Reset();
        bool Update(uint32 elapsed, bool minimal, bool isStunned, bool& reactionFound);
        // Age the event protocol before Boss work; commands and active actions retain ownership.
        bool PrepareBossPriority(uint32 elapsed);
        bool IsReacting() const { return ongoingReaction.IsValid(); }
        bool HasIncomingReaction() const { return incomingReaction.IsValid(); }
        void SetReactionDuration(const Action* action);
        bool CancelReaction(char const* actionName);
        const Reaction* GetReaction() const;
        static bool IsEventTrigger(const Trigger* trigger);

    private:
        bool FindReaction(bool isStunned);
        void ProcessEventTriggers();
        void Advance(uint32 elapsed);
        void ObserveEvents();
        bool PrepareAutonomous();
        bool ExecuteAutonomous(Action* action, Event& event, bool* realExecuted);
        bool CanPreemptMaintainedControl(Action* action, float relevance);
        bool StartReaction();
        void StopReaction();

        bool CanUpdateAIReaction() const;

        Action* InitializeAction(ActionNode* actionNode) override;
        bool ListenAndExecute(Action* action, Event& event) override;
        bool ListenAndExecute(Action* action, Event& event, bool* realExecuted);

    protected:
        Reaction incomingReaction;
        Reaction ongoingReaction;

    private:
        uint32 aiReactionUpdateDelay;
        bool eventsObserved = false;
    };
}
