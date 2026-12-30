#include "playerbot/encounters/hyjal/hyjal.h"
#include "playerbot/encounters/the_eye_kaelthas/the_eye_kaelthas.h"
#include "playerbot/encounters/curator/curator.h"
#include "playerbot/playerbot.h"
#include "FsmStrategyActions.h"
#include "FsmSupportRules.h"
#include "Engine.h"
#include "ReactionEngine.h"
#include "generic/WorldPacketHandlerStrategy.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/EncounterSpreadRules.h"
#include "playerbot/EncounterAddRange.h"
#include "playerbot/encounters/janalai/janalai.h"
#include "playerbot/BehaviorAudit.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/strategy/actions/GenericSpellActions.h"
#include "playerbot/strategy/actions/ReachTargetActions.h"
#include "playerbot/strategy/actions/AttackAction.h"
#include "playerbot/strategy/druid/DruidActions.h"
#include "playerbot/ServerFacade.h"
#include "Spells/SpellMgr.h"
#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <memory_resource>
#include <set>
#include <utility>
#include <vector>

using namespace ai;

namespace
{
    static bool IsBossRuleSource(const std::string& strategySource)
    {
        static const std::string prefix = "custom::boss_";
        return strategySource.size() > prefix.size() && strategySource.compare(0, prefix.size(), prefix) == 0;
    }

    // 复活类动作（战复 / 普通复活）。按动作名判定，覆盖 DB boss-rule 与 SupportRules 两条来源。
    static bool IsResurrectionActionName(std::string const& action)
    {
        return action == "rebirth" || action == "resurrection"
            || action == "ancestral spirit" || action == "ancestral spirit on party";
    }

    static bool IsStunAction(Action* action)
    {        CastSpellAction* cast = dynamic_cast<CastSpellAction*>(action);
        SpellEntry const* spell = cast ? sSpellTemplate.LookupEntry<SpellEntry>(cast->GetSpellID()) : nullptr;
        if (spell)
            for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
                if (spell->Effect[i] == SPELL_EFFECT_APPLY_AURA
                    && spell->EffectApplyAuraName[i] == SPELL_AURA_MOD_STUN)
                    return true;
        return false;
    }

    static bool IsFsmSupportAction(Action* action)
    {
        CastSpellAction* cast = dynamic_cast<CastSpellAction*>(action);
        SpellEntry const* spell = cast ? sSpellTemplate.LookupEntry<SpellEntry>(cast->GetSpellID()) : nullptr;
        if (!spell) return false;
        // Mechanic self-clears (for example Escape Artist) still belong to survival.
        for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
            switch (spell->Effect[i])
            {
                case SPELL_EFFECT_INTERRUPT_CAST:
                case SPELL_EFFECT_DISPEL:
                case SPELL_EFFECT_STEAL_BENEFICIAL_BUFF:
                case SPELL_EFFECT_RESURRECT:
                case SPELL_EFFECT_RESURRECT_NEW:
                    return true;
                case SPELL_EFFECT_APPLY_AURA:
                    if (spell->EffectApplyAuraName[i] == SPELL_AURA_MOD_STUN
                        || spell->EffectApplyAuraName[i] == SPELL_AURA_MOD_SILENCE
                        || spell->EffectApplyAuraName[i] == SPELL_AURA_MOD_PACIFY_SILENCE)
                        return true;
                    break;
            }
        return false;
    }

    static bool TankCollectionDispelDeferred(Player* bot, Unit* target)
    {
        if (!target || !janalai::CollectingHatchlings(bot) || !sServerFacade.IsFriendlyTo(bot, target))
            return false;
        // The collector's GCDs establish the pack. Critical saves and removal of
        // control retain support priority; ordinary upkeep waits for collection.
        return target->GetHealthPercent() > sPlayerbotAIConfig.criticalHealth
            && !target->HasAuraType(SPELL_AURA_MOD_ROOT)
            && !target->HasAuraType(SPELL_AURA_MOD_STUN)
            && !target->HasAuraType(SPELL_AURA_MOD_FEAR)
            && !target->HasAuraType(SPELL_AURA_MOD_CONFUSE)
            && !target->HasAuraType(SPELL_AURA_MOD_SILENCE);
    }

    static bool IsCombatMaintenanceRoot(Engine* engine, const std::string& source,
        const std::string& trigger, const std::string& action)
    {
        if (source == "default")
        {
            bool const registered = (trigger == "often" && (action == "security check" || action == "check mail"))
                || (trigger == "lfg proposal active" && action == "lfg accept")
                || (trigger == "within area trigger" && action == "area trigger");
            return registered && dynamic_cast<WorldPacketHandlerStrategy*>(engine->GetStrategy(source));
        }
        return source == "ready check" && trigger == "timer" && action == "ready check"
            && dynamic_cast<ReadyCheckStrategy*>(engine->GetStrategy(source));
    }
}

bool ai::dpsfsm::TickBossStrategyActions(PlayerbotAI* ai)
{
    return detail::TickRegisteredActions(ai, StrategyActionPhase::Boss);
}

bool ai::dpsfsm::TickStrategyActions(PlayerbotAI* ai)
{
    return detail::TickRegisteredActions(ai, StrategyActionPhase::Support);
}

bool ai::dpsfsm::TickAutonomousReactions(PlayerbotAI* ai)
{
    return detail::TickRegisteredActions(ai, StrategyActionPhase::Autonomous);
}

bool ai::dpsfsm::detail::TickRegisteredActions(PlayerbotAI* ai, StrategyActionPhase phase)
{
    bool const autonomousReactions = phase == StrategyActionPhase::Autonomous;
    Player* bot = ai ? ai->GetBot() : nullptr;
    if (!bot || !bot->IsInWorld() || (!autonomousReactions && !bot->IsAlive()))
        return false;
    ReactionEngine* const reactions = autonomousReactions ? ai->reactionEngine : nullptr;
    Engine* const primaryEngine = autonomousReactions ? reactions : ai->engines[(uint8)BotState::BOT_STATE_COMBAT];
    if (!primaryEngine)
        return false;
    if (reactions && !reactions->PrepareAutonomous())
        return false;

    struct MechanicCandidate
    {
        std::string ruleName, ruleSource, actionName;
        Trigger* trigger;
        Event event;
        float relevance;
        bool bossRule;
        Engine* engine;
        bool maintenance;
    };
    std::vector<MechanicCandidate> candidates;
    // Check-window bookkeeping expires with this scan. Use a scoped arena,
    // retaining the upstream allocator for registrations larger than its buffer.
    char checkStorage[8192];
    std::pmr::monotonic_buffer_resource checkMemory(checkStorage, sizeof(checkStorage));
    std::pmr::list<std::pair<Trigger*, time_t> > consumedCheckWindows(&checkMemory);
    std::pmr::map<Trigger*, Event> checkedTriggers(&checkMemory);
    // Admission is rebuilt for every node. Reuse only its storage, without
    // caching target-dependent eligibility or delaying trigger observations.
    std::vector<NextAction*> admitted;

    auto observe = [&](Engine* engine, Trigger* trigger) -> Event
    {
        if (!trigger || ReactionEngine::IsEventTrigger(trigger)) return Event();
        auto checked = checkedTriggers.find(trigger);
        if (checked == checkedTriggers.end())
        {
            time_t const before = trigger->getLastCheckTime();
            if (!(engine->testMode || trigger->IsAlreadyTriggered() || trigger->needCheck())) return Event();
            if (trigger->getLastCheckTime() != before)
                consumedCheckWindows.push_back(std::make_pair(trigger, before));
            checked = checkedTriggers.emplace(trigger, trigger->Check()).first;
        }
        return checked->second;
    };

    // Copy provenance, never keep TriggerNode/Strategy pointers across Execute callbacks.
    // Action/Trigger objects are owned by AiObjectContext, not by Engine::Reset().
    std::vector<Engine*> sources{primaryEngine};
    if (autonomousReactions && bot->IsAlive() && ai->currentState == BotState::BOT_STATE_COMBAT)
        if (Engine* combat = ai->engines[(uint8)BotState::BOT_STATE_COMBAT])
            sources.push_back(combat);
    for (Engine* engine : sources)
    {
        bool const maintenance = autonomousReactions && engine != primaryEngine;
        std::lock_guard<std::recursive_mutex> strategiesLock(engine->strategiesMutex);
        for (TriggerNode* node : engine->triggers)
        {
            if (!node)
                continue;
            NextAction** handlers = node->peekHandlers();
            if (!handlers || !handlers[0])
                continue;
            const bool bossRule = IsBossRuleSource(node->getStrategySource());
            // Phase priority is structural, independent of ordinary numeric relevance.
            // A Boss root is evaluated only here, never retried in the support phase.
            if (!autonomousReactions && bossRule != (phase == StrategyActionPhase::Boss))
                continue;
            admitted.clear();
            for (int j = 0; handlers[j]; ++j)
            {
                // This executor admits only explicit encounter mechanics and
                // restricted support. Inactivity must not suppress interrupts.
                if (maintenance && !IsCombatMaintenanceRoot(engine, node->getStrategySource(),
                    node->getName(), handlers[j]->getName()))
                    continue;
                Action* action = engine->aiObjectContext->GetAction(handlers[j]->getName());
                // [2026-12-11 站长口径] **战复不交给坦克**：熊T/防战这类一旦起手 Rebirth 就放下仇恨、
                //   停手施法；实测一个熊德整场刷了 2462 次 rebirth 尝试（一次没成），战斗中等于发呆。
                //   这里按动作名拦，DB boss-rule 与下面的 SupportRules 两条来源都覆盖。
                if (PlayerbotAI::IsTank(bot) && IsResurrectionActionName(handlers[j]->getName()))
                    continue;
                // Ordinary Strategy rules cannot reintroduce a migrated capability.
                // Encounter roots and explicit event commands retain their own policy.
                if (!autonomousReactions && !bossRule && IsFsmSupportAction(action))
                    continue;
                // A stun trigger may discover a caster while current target is idle/friendly.
                // This grants trigger evaluation only; recheck support admission below.
                if (action && (autonomousReactions || bossRule || IsStunAction(action)
                    || engine->IsRestrictedSupportAction(action, handlers[j]->getRelevance())))
                    admitted.push_back(handlers[j]);
            }
            if (admitted.empty())
                continue;
            Trigger* trigger = node->getTrigger();
            if (!trigger)
            {
                trigger = engine->aiObjectContext->GetTrigger(node->getName());
                node->setTrigger(trigger);
            }
            Event const event = observe(engine, trigger);
            if (!event) continue;
            for (NextAction* handler : admitted)
            {
                Action* action = engine->aiObjectContext->GetAction(handler->getName());
                if (action && (autonomousReactions || bossRule || engine->IsRestrictedSupportAction(action, handler->getRelevance())))
                    candidates.push_back({node->getName(), node->getStrategySource(), handler->getName(),
                        trigger, event, handler->getRelevance(), bossRule, engine, maintenance});
            }
        }
    }
    if (phase == StrategyActionPhase::Support && !HasPendingEmergencyHeal(ai))
        for (detail::SupportRule const& rule : detail::SupportRules)
        {
            if (rule.playerClass != bot->getClass()
                || (!rule.resurrection && PlayerbotAI::IsHeal(bot))) continue;
            // Only explicitly released bears may leave tank form for Rebirth.
            if (rule.resurrection && PlayerbotAI::IsTank(bot)
                && !ai::hyjal::IdleRebirth(bot) && !ai::the_eye_kaelthas::IdleRebirth(bot)) continue;
            Action* action = primaryEngine->aiObjectContext->GetAction(rule.action);
            if (!action || !primaryEngine->IsRestrictedSupportAction(action, rule.relevance)) continue;
            Trigger* trigger = primaryEngine->aiObjectContext->GetTrigger(rule.trigger);
            Event const event = observe(primaryEngine, trigger);
            if (!event) continue;
            if (primaryEngine->IsRestrictedSupportAction(action, rule.relevance))
                candidates.push_back({rule.trigger, "fsm::support", rule.action, trigger, event,
                    rule.relevance, false, primaryEngine, false});
        }
    // Trigger::Check latches its result. The former ProcessTriggers cleared all
    // autonomous observations before execution, including rejected candidates.
    if (autonomousReactions)
        for (auto& checked : checkedTriggers)
            checked.first->Reset();
    std::stable_sort(candidates.begin(), candidates.end(),
        [](const MechanicCandidate& a, const MechanicCandidate& b)
        {
            // Ordinary combat maintenance previously followed the entire reaction phase.
            if (a.maintenance != b.maintenance) return !a.maintenance;
            return a.relevance > b.relevance;
        });

    for (MechanicCandidate& candidate : candidates)
    {
        Engine* const engine = candidate.engine;
        // Preserve the old shared reaction priority: an already queued command or
        // packet at this rank gets the event facility's turn before autonomous work.
        if (reactions)
            if (ActionBasket* event = reactions->queue.Peek())
                if (candidate.maintenance || event->getRelevance() >= candidate.relevance)
                    break;
        // A fresh budget per root ensures a broken/cyclic chain cannot starve later roots.
        unsigned remaining = 32;
        std::set<std::string> path;
        Action* executedAction = nullptr;
        float executedRelevance = 0;
        bool executedRoot = false;
        std::function<bool(const std::string&, unsigned, bool, Action*, float)> attempt;
        attempt = [&](const std::string& name, unsigned depth, bool root, Action* parent, float inheritedRelevance) -> bool
        {
            if (depth > 8 || !remaining || !path.insert(name).second)
                return false;
            --remaining;
            // All exit paths below remove the active-path entry; unique ownership frees nodes
            // and cloned NextAction arrays even when a prerequisite succeeds early.
            struct PathGuard
            {
                std::set<std::string>& path;
                const std::string& name;
                ~PathGuard() { path.erase(name); }
            } pathGuard{path, name};
            std::unique_ptr<ActionNode> node(engine->CreateActionNode(name));
            Action* action = engine->InitializeAction(node.get());
            if (!action)
                return false;
            // These native maintenance roots used to wait behind the ordinary
            // cast gate. Retain their exact registered source and child policy.
            if (candidate.maintenance && (bot->IsNonMeleeSpellCasted(false, false, true)
                || !IsCombatMaintenanceRoot(engine, candidate.ruleSource, candidate.ruleName, name)))
                return false;
            float const actionRelevance = autonomousReactions ? inheritedRelevance : candidate.relevance;
            bool interruptAction = false;
            bool const castingSelf = bot->IsNonMeleeSpellCasted(false, false, true);
            if (!autonomousReactions)
            {
                // This preparation belongs to the approved FSM support parent.
                // Recheck the duty before shifting. No standalone form permission.
                bool const preparation = candidate.ruleSource == "fsm::support" && parent
                    && IsFsmSupportAction(parent) && dynamic_cast<CastCasterFormAction*>(action)
                    && bot->getClass() == CLASS_DRUID
                    && (!ai->IsTank(bot) || (parent->getName() == "rebirth"
                        && (ai::hyjal::IdleRebirth(bot) || ai::the_eye_kaelthas::IdleRebirth(bot))))
                    && !HasPendingEmergencyHeal(ai);
                if ((encounteradds::PolicyBoss(ai->GetBot()) || ai::curator::FocusTarget(ai->GetBot()))
                    && !preparation && !engine->IsRestrictedSupportAction(action,candidate.relevance))
                    return false;

                // Only the explicit Boss ROOT has broad permission. Descendants must re-qualify
                // semantically, or be a reach prerequisite for this exact approved parent target.
                // In particular an interrupt -> damage alternative cannot inherit Boss permission.
                // The common FSM position dispatcher owns every party slot.
                if (name == "move to party slot") return false;
                const bool reach = parent && dynamic_cast<ReachTargetAction*>(action)
                    && parent->GetTarget() && action->GetTarget() == parent->GetTarget();
                if (!(root && candidate.bossRule) && !reach && !preparation
                    && !engine->IsRestrictedSupportAction(action, candidate.relevance))
                    return false;

                Unit* const actionTarget = action->GetTarget();
                if (ai::dpsfsm::HasPendingEmergencyHeal(ai)
                    || TankCollectionDispelDeferred(ai->GetBot(), actionTarget))
                    if (CastSpellAction* cast = dynamic_cast<CastSpellAction*>(action))
                        if (SpellEntry const* spell = sSpellTemplate.LookupEntry<SpellEntry>(cast->GetSpellID()))
                            for (uint8 effect = 0; effect < MAX_EFFECT_INDEX; ++effect)
                                if (spell->Effect[effect] == SPELL_EFFECT_DISPEL
                                    || spell->Effect[effect] == SPELL_EFFECT_DISPEL_MECHANIC
                                    || spell->Effect[effect] == SPELL_EFFECT_STEAL_BENEFICIAL_BUFF)
                                    return false;
                if (CastSpellAction* cast = dynamic_cast<CastSpellAction*>(action))
                    if (SpellEntry const* spell = sSpellTemplate.LookupEntry<SpellEntry>(cast->GetSpellID()))
                        for (uint8 effect = 0; effect < MAX_EFFECT_INDEX; ++effect)
                            interruptAction = interruptAction || spell->Effect[effect] == SPELL_EFFECT_INTERRUPT_CAST;
                interruptAction = (interruptAction || IsStunAction(action)) && actionTarget
                    && sServerFacade.IsHostileTo(ai->GetBot(), actionTarget)
                    && ai->IsInterruptableSpellCasting(actionTarget, action->getName());
                if ((engine->IsMechanicCastAction(action) || reach) && castingSelf && !interruptAction)
                    return false;
                if (interruptAction && castingSelf)
                {
                    CastSpellAction* cast = dynamic_cast<CastSpellAction*>(action);
                    uint32 const spell = cast->GetSpellID();
                    SpellCastResult check = SPELL_CAST_OK;
                    if (!actionTarget || !ai->IsInterruptableSpellCasting(actionTarget, action->getName())
                        || !ai->GetBot()->IsSpellReady(spell)
                        || !ai->GetBot()->IsWithinLOSInMap(actionTarget, true))
                        return false;
                    bool const canCast = ai->CanCastSpell(spell, actionTarget, 0, true, nullptr, false, false, false, &check);
                    if (!canCast && check != SPELL_FAILED_SPELL_IN_PROGRESS)
                        return false;
                }
                if (dynamic_cast<AttackAction*>(action))
                {
                    // Reasserting the same victim is not a mechanic. Unit::Attack reports
                    // success for it; consuming that success here would starve the FSM.
                    if (!actionTarget || actionTarget == ai->GetBot()->GetVictim())
                        return false;
                    if (AttackAction::WaitingForTankThreat(ai, ai->GetBot(), actionTarget))
                        return false;
                }
                if (engine->IsMechanicCastAction(action)
                    && !engine->IsRestrictedSupportAction(action, candidate.relevance))
                {
                    CastSpellAction* cast = dynamic_cast<CastSpellAction*>(action);
                    SpellEntry const* spell = cast ? sSpellTemplate.LookupEntry<SpellEntry>(cast->GetSpellID()) : nullptr;
                    Unit* const threatTarget = actionTarget && sServerFacade.IsHostileTo(ai->GetBot(), actionTarget)
                        ? actionTarget : ai->GetBot()->GetVictim();
                    if ((!spell || !IsPositiveSpell(spell))
                        && (AttackAction::IsDamageArea(spell)
                            ? !dpsfsm::CanStartDamageArea(ai->GetBot(), spell, threatTarget)
                            : AttackAction::WaitingForTankThreat(ai, ai->GetBot(), threatTarget, spell)))
                        return false;
                }
            }
            action->setRelevance(actionRelevance);
            if (!action->isUseful() || (autonomousReactions && bot->IsTaxiFlying() && !action->isUsefulWhenStunned()))
                return false;
            float relevance = actionRelevance;
            {
                // Reset() deletes engine->multipliers, so their traversal must not race it. Do NOT
                // hold this lock through action Execute (which can rebuild strategies).
                std::lock_guard<std::recursive_mutex> strategiesLock(engine->strategiesMutex);
                for (Multiplier* multiplier : engine->multipliers)
                {
                    relevance *= multiplier->GetValue(action);
                    action->setRelevance(relevance);
                    if (!(relevance > 0.0f))
                        break;
                }
            }
            if (!(relevance > 0.0f))
                return false;
            if (phase == StrategyActionPhase::Boss && ai->reactionEngine
                && !ai->reactionEngine->CanPreemptMaintainedControl(action, relevance))
                return false;
            if (reactions && !candidate.maintenance && !reactions->CanPreemptMaintainedControl(action, relevance))
                return false;

            auto tryLinks = [&](NextAction** links, bool prerequisite) -> bool
            {
                bool handled = false;
                if (links)
                {
                    for (int j = 0; links[j] && !handled && remaining; ++j)
                        handled = attempt(links[j]->getName(), depth + 1, false, prerequisite ? action : nullptr,
                            autonomousReactions ? relevance + (prerequisite ? 0.02f : 0.03f) : relevance);
                    NextAction::destroy(links);
                }
                return handled;
            };
            if (!autonomousReactions && interruptAction && castingSelf)
                bot->InterruptNonMeleeSpells(false);
            if (tryLinks(node->getPrerequisites(), true))
                return true; // A successful reach is handled too: never cast again this tick.
            if (action->isPossible())
            {
                bool realExecuted = false;
                // [BEHAVIOR-AUDIT 阶段1] DB 机制规则也是"写目标"的 owner 之一，只记录不改变行为。
                if (reactions && !candidate.maintenance)
                    reactions->ExecuteAutonomous(action, candidate.event, &realExecuted);
                else
                {
                    behavoraudit::Note(ai->GetBot(), behavoraudit::Kind::Target, "boss-rule", candidate.ruleName.c_str(), "");
                    engine->ListenAndExecute(action, candidate.event, &realExecuted);
                }
                if (realExecuted)
                {
                    executedAction = action;
                    executedRelevance = relevance;
                    executedRoot = root;
                    // Continuers deliberately NOT enqueued/persisted: they are not rooted in
                    // a fresh trigger on later ticks and may resume an old damage rotation.
                    return true;
                }
                if (autonomousReactions)
                    return false; // Original reactions only take alternatives when impossible.
            }
            return tryLinks(node->getAlternatives(), false);
        };

        if (!attempt(candidate.actionName, 0, true, nullptr, candidate.relevance))
            continue;
        engine->lastRelevance = executedRelevance;
        Player* receiptBot = ai->GetBot();
        if (receiptBot && !autonomousReactions)
        {
            Group* group = receiptBot->GetGroup();
            sLog.outError("[BOSS-MECHANIC] bot=%s guid=%u map=%u inst=%u grp=%u src=%s rule=%s action=%s",
                receiptBot->GetName(), receiptBot->GetGUIDLow(), receiptBot->GetMapId(),
                receiptBot->GetMap() ? receiptBot->GetMap()->GetInstanceId() : 0,
                group ? group->GetId() : 0, candidate.ruleSource.c_str(), candidate.ruleName.c_str(),
                executedAction->getName().c_str());
        }
        if (!autonomousReactions)
            candidate.trigger->Reset();
        for (auto& window : consumedCheckWindows)
            if (window.first != candidate.trigger || (autonomousReactions && !executedRoot))
                window.first->restoreLastCheckTime(window.second);
        return true; // Real Execute success, regardless of OverrideResult. At most ONE.
    }
    for (auto& window : consumedCheckWindows)
        window.first->restoreLastCheckTime(window.second);
    return false;
}
