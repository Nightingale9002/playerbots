
#include "playerbot/playerbot.h"
#include <stdarg.h>
#include <iomanip>
#include <map>

#include "playerbot/EncounterSpreadRules.h"
#include "playerbot/EncounterAddRange.h"
#include "playerbot/JanalaiTactics.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/BehaviorAudit.h"
#include "Engine.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/PerformanceMonitor.h"
// The restricted pre-FSM executor uses real action types/effects, not action-name heuristics.
#include "playerbot/strategy/actions/GenericSpellActions.h"
#include "playerbot/strategy/actions/CastCustomSpellAction.h"
#include "playerbot/strategy/actions/ReachTargetActions.h"
#include "playerbot/strategy/actions/AttackAction.h"
#include "playerbot/ServerFacade.h"
#include "Spells/SpellMgr.h"
#include <functional>
#include <memory>

#include <set>
#include <cstdlib>
#include <algorithm>
#include <vector>
#include <utility>

#ifdef BUILD_ELUNA
#include "LuaEngine/LuaEngine.h"
#endif

using namespace ai;

// -----------------------------------------------------------------------------------------------
// [registry-audit 2026-11-01] D2：策略注册期校验（"动作无出处 / 触发器漏注册"的静默失败）。
//
// 背景：Strategy::InitTriggers() 里的 TriggerNode("xxx", ...) 和 NextAction[] 里的名字，如果注册表
// 里没有对应 creator，ProcessTriggers() 只是 continue（或 DoNextAction 打一行 UNKNOWN）—— 一个
// 触发器可能从上线以来就没生效过，没人发现。
//
// 这里在 Engine::Init() 里，围绕每个策略的 InitTriggers() 记下 triggers 容器的下标区间，只校验这
// 一段**新加入**的节点：
//   1. 触发器名没有 creator          -> [REGISTRY] strategy=<策略> trigger=<名> MISSING
//   2. TriggerNode 的 NextAction 名没有 creator -> [REGISTRY] strategy=<策略> action=<名> MISSING
//
// 硬约束（零行为变化）：
//   * 只读注册表（AiObjectContext::Has*Creator 不 Create 对象）与只写日志；选择顺序、relevance、
//     注册顺序一律不动。
//   * 需要 TriggerNode 的 handler 名字时，先按原有方式把 Trigger 解析出来并挂回节点（这正是
//     ProcessTriggers() 第一个 tick 会做的事），再 getHandlers()；拿到的数组是 clone，用完销毁。
//   * Engine::Init() 每个 bot（以及每次增删策略）都会跑 -> 全局去重 + 每类最多 N 条，之后只累计。
// -----------------------------------------------------------------------------------------------
namespace
{
    const size_t kRegistryAuditGapLogCap = 200;

    struct StrategyRegistryAudit
    {
        std::mutex mutex;
        std::set<std::string> seen;      // 去重键："策略|trigger|名字" / "策略|action|名字"
        size_t triggerLogged = 0;
        size_t actionLogged = 0;
        size_t triggerMissing = 0;
        size_t actionMissing = 0;
        size_t triggerSuppressed = 0;
        size_t actionSuppressed = 0;
        bool summaryReported = false;
    };

    StrategyRegistryAudit& StrategyAudit()
    {
        static StrategyRegistryAudit audit;
        return audit;
    }

    // 需要临时关掉整套注册表自省（例如怀疑它影响启动时序/耗时）时：环境变量 BOT_REGISTRY_AUDIT=0。
    // 关掉后 Validate* 直接返回，也就不会在 Init 里提前解析 Trigger（回到改动前的惰性解析）。
    bool RegistryAuditEnabled()
    {
        static const bool enabled = []() -> bool
        {
            const char* value = std::getenv("BOT_REGISTRY_AUDIT");
            return !(value && std::string(value) == "0");
        }();

        return enabled;
    }

    // 返回 true = "这条是新告警，且还没到上限"，调用方照常 sLog.outError；否则只累计计数。
    bool ClaimRegistryGap(const std::string& key, bool isTrigger)
    {
        StrategyRegistryAudit& audit = StrategyAudit();
        std::lock_guard<std::mutex> lock(audit.mutex);

        if (!audit.seen.insert(key).second)
            return false;

        size_t& missing = isTrigger ? audit.triggerMissing : audit.actionMissing;
        size_t& logged = isTrigger ? audit.triggerLogged : audit.actionLogged;
        size_t& suppressed = isTrigger ? audit.triggerSuppressed : audit.actionSuppressed;

        ++missing;

        if (logged >= kRegistryAuditGapLogCap)
        {
            ++suppressed;
            return false;
        }

        ++logged;
        return true;
    }

    void ReportRegistryGapSummary()
    {
        StrategyRegistryAudit& audit = StrategyAudit();
        std::lock_guard<std::mutex> lock(audit.mutex);

        if (audit.summaryReported || (!audit.triggerSuppressed && !audit.actionSuppressed))
            return;

        audit.summaryReported = true;
        sLog.outError("[REGISTRY] MISSING summary: trigger=%u (suppressed %u), action=%u (suppressed %u), cap=%u",
            (uint32)audit.triggerMissing, (uint32)audit.triggerSuppressed,
            (uint32)audit.actionMissing, (uint32)audit.actionSuppressed, (uint32)kRegistryAuditGapLogCap);
    }
}

Engine::Engine(PlayerbotAI* ai, AiObjectContext *factory, BotState state) : PlayerbotAIAware(ai), aiObjectContext(factory), state(state)
{
    lastRelevance = 0.0f;
    testMode = false;
    lastExecutedAction = nullptr;
}

bool ActionExecutionListeners::Before(Action* action, const Event& event)
{
    bool result = true;
    for (std::list<ActionExecutionListener*>::iterator i = listeners.begin(); i!=listeners.end(); i++)
    {
        result &= (*i)->Before(action, event);
    }
    return result;
}

void ActionExecutionListeners::After(Action* action, bool executed, const Event& event)
{
    for (std::list<ActionExecutionListener*>::iterator i = listeners.begin(); i!=listeners.end(); i++)
    {
        (*i)->After(action, executed, event);
    }
}

bool ActionExecutionListeners::OverrideResult(Action* action, bool executed, const Event& event)
{
    bool result = executed;
    for (std::list<ActionExecutionListener*>::iterator i = listeners.begin(); i!=listeners.end(); i++)
    {
        result = (*i)->OverrideResult(action, result, event);
    }
    return result;
}

bool ActionExecutionListeners::AllowExecution(Action* action, const Event& event)
{
    bool result = true;
    for (std::list<ActionExecutionListener*>::iterator i = listeners.begin(); i!=listeners.end(); i++)
    {
        result &= (*i)->AllowExecution(action, event);
    }
    return result;
}

ActionExecutionListeners::~ActionExecutionListeners()
{
    for (std::list<ActionExecutionListener*>::iterator i = listeners.begin(); i!=listeners.end(); i++)
    {
        delete *i;
    }
    listeners.clear();
}


Engine::~Engine(void)
{
    Reset();

    strategies.clear();
}

void Engine::Reset()
{
    ActionNode* action = NULL;
    do
    {
        action = queue.Pop();
        if (!action) break;
        delete action;
    } while (true);

    for (std::list<TriggerNode*>::iterator i = triggers.begin(); i != triggers.end(); i++)
    {
        TriggerNode* trigger = *i;
        delete trigger;
    }
    triggers.clear();

    for (std::list<Multiplier*>::iterator i = multipliers.begin(); i != multipliers.end(); i++)
    {
        Multiplier* multiplier = *i;
        delete multiplier;
    }
    multipliers.clear();
}

void Engine::Init()
{    std::lock_guard<std::recursive_mutex> strategiesLock(strategiesMutex);

    Reset();

    for (std::map<std::string, Strategy*>::iterator i = strategies.begin(); i != strategies.end(); i++)
    {
        Strategy* strategy = i->second;
        strategy->InitMultipliers(multipliers, state);

        // [registry-audit 2026-11-01] D2：只校验 InitTriggers() 新追加的这一段。
        const std::size_t triggerFromIndex = triggers.size();
        strategy->InitTriggers(triggers, state);
        TagStrategyTriggerSource(strategy, triggerFromIndex);
        ValidateStrategyTriggers(strategy, triggerFromIndex);

        // 默认动作列表只取一次，校验用的就是即将交给 MultiplyAndPush() 的同一份指针。
        NextAction** defaultActions = strategy->getDefaultActions(state);
        ValidateNextActionNames(strategy, defaultActions, "default");

        MultiplyAndPush(defaultActions, 0.0f, false, Event(), "default");
    }

    ReportRegistryGapSummary();

    PruneUnhandledExternalEvents();

	if (testMode)
	{
        FILE* file = fopen("test.log", "w");
        fprintf(file, "\n");
        fclose(file);
	}
}

void Engine::ValidateStrategyTriggers(Strategy* strategy, std::size_t triggerFromIndex)
{
    if (!strategy || !aiObjectContext || !RegistryAuditEnabled())
        return;

    const std::string strategyName = strategy->getName();

    // std::list 没有随机访问：从头部走 triggerFromIndex 步，只校验这之后新加入的节点。
    std::size_t index = 0;
    std::list<TriggerNode*>::iterator i = triggers.begin();
    while (i != triggers.end() && index < triggerFromIndex)
    {
        ++i;
        ++index;
    }

    for (; i != triggers.end(); ++i)
    {
        TriggerNode* node = *i;
        if (!node)
            continue;

        const std::string triggerName = node->getName();

        if (!aiObjectContext->HasTriggerCreator(triggerName))
        {
            if (ClaimRegistryGap(strategyName + "|trigger|" + triggerName, true))
                sLog.outError("[REGISTRY] strategy=%s trigger=%s MISSING", strategyName.c_str(), triggerName.c_str());
            continue;
        }

        // [2026-11-01 修] 只窥视节点上已挂的数组，**不实例化 Trigger**：
        //   TriggerNode::getHandlers() 会 clone+merge 并且要求 trigger 非空 —— 那会把 Trigger 的
        //   实例化时机从"第一次 ProcessTriggers"提前到每个 bot 的 Engine::Init，属于行为变化
        //   （dead/reaction 引擎的部分 Trigger 原本可能永远不实例化）。自检只需要"名字"，
        //   所以用 peekHandlers()：有显式数组的节点校验动作名，没有的交给 getDefaultActions() 那条。
        NextAction** handlers = node->peekHandlers();
        if (!handlers)
            continue;

        ValidateNextActionNames(strategy, handlers, "trigger");
    }
}

void Engine::ValidateNextActionNames(Strategy* strategy, NextAction** actions, const char* origin)
{
    if (!strategy || !aiObjectContext || !actions || !RegistryAuditEnabled())
        return;

    const std::string strategyName = strategy->getName();

    for (int j = 0; actions[j]; j++)
    {
        const std::string actionName = actions[j]->getName();
        if (aiObjectContext->HasActionCreator(actionName))
            continue;

        if (ClaimRegistryGap(strategyName + "|action|" + actionName, false))
            sLog.outError("[REGISTRY] strategy=%s action=%s MISSING (%s)",
                strategyName.c_str(), actionName.c_str(), origin);
    }
}

// [2026-11-07 站长口径] 只给 InitTriggers() **新追加的那一段** 写来源策略名。
//   与 ValidateStrategyTriggers() 的定位方式相同（std::list 无随机访问 ⇒ 从头部走 triggerFromIndex 步），
//   刻意不复用它：注册表自检可以被 BOT_REGISTRY_AUDIT=0 关掉，而来源标记是行为需要的，必须无条件执行。
void Engine::TagStrategyTriggerSource(Strategy* strategy, std::size_t triggerFromIndex)
{
    if (!strategy)
        return;

    const std::string strategyName = strategy->getName();

    std::size_t index = 0;
    std::list<TriggerNode*>::iterator i = triggers.begin();
    while (i != triggers.end() && index < triggerFromIndex)
    {
        ++i;
        ++index;
    }

    for (; i != triggers.end(); ++i)
    {
        if (*i)
            (*i)->setStrategySource(strategyName);
    }
}

bool Engine::DoNextAction(Unit* unit, int depth, bool minimal, bool isStunned)
{
    LogAction("--- AI Tick ---");
    if (sPlayerbotAIConfig.logValuesPerTick)
        LogValues();

    bool actionExecuted = false;
    ActionBasket* basket = NULL;

    time_t currentTime = time(0);
    aiObjectContext->Update();
    ProcessTriggers(minimal);
    PushDefaultActions();

    std::vector<Action*> modifiedActions;

    int iterations = 0;
    int iterationsPerTick = queue.Size() * (minimal ? (uint32)(sPlayerbotAIConfig.iterationsPerTick / 2) : sPlayerbotAIConfig.iterationsPerTick);
    do 
    {
        basket = queue.Peek();
        if (basket) 
        {
            float relevance = basket->getRelevance(), oldRelevance = relevance; // just for reference
            bool skipPrerequisites = basket->isSkipPrerequisites();
            Event event = basket->getEvent();
            if (minimal && (relevance < 100))
                continue;
            // NOTE: queue.Pop() deletes basket
            ActionNode* actionNode = queue.Pop();

            // The event has had its turn now, so the trigger can be handed back - even if the action
            // turns out to be unknown/useless/impossible, or deliberately does nothing with the
            // packet (e.g. an already-alive bot declining a resurrect). Leaving it armed would have
            // the same packet re-queued on every subsequent tick.
            ReleaseExternalEvent(event.getSource());

            Action* action = InitializeAction(actionNode);

            std::string actionName = (action ? action->getName() : "unknown");
            if (!event.getSource().empty())
                actionName += " <" + event.getSource() + ">";
            
            auto pmo1 = sPerformanceMonitor.start(PERF_MON_ACTION, actionName, ai);

            if(action)
                action->setRelevance(relevance);

            if (!action)
            {
                if (sPlayerbotAIConfig.CanLogAction(ai, actionNode->getName(), false, ""))
                {
                    std::ostringstream out;
                    out << "try: ";
                    out << actionNode->getName();
                    out << " unknown (";

                    out << std::fixed << std::setprecision(3);
                    out << relevance << ")";

                    if (!event.getSource().empty())
                        out << " [" << event.getSource() << "]";

                    ai->TellPlayerNoFacing(ai->GetMaster() ? ai->GetMaster() : ai->GetBot(), out, PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, true, false);

                    if (sPlayerbotAIConfig.hasLog("bot_events.csv"))
                        sPlayerbotAIConfig.logEvent(ai, "try", actionNode->getName(), "unknown r=" + std::to_string(relevance));
                }
                LogAction("A:%s - UNKNOWN", actionNode->getName().c_str());
            }
            else
            {
                bool isUseful = false;
                if (!isStunned || action->isUsefulWhenStunned())
                {
                    auto pmo2 = sPerformanceMonitor.start(PERF_MON_ACTION, "isUseful", ai);
                    isUseful = action->isUseful();
                    pmo2.reset();
                }

                if (isUseful)
                {
                    if (std::find(modifiedActions.begin(), modifiedActions.end(), action) == modifiedActions.end())
                    {
                        for (std::list<Multiplier*>::iterator i = multipliers.begin(); i != multipliers.end(); i++)
                        {
                            Multiplier* multiplier = *i;
                            relevance *= multiplier->GetValue(action);

                            action->setRelevance(relevance);
                            if (!relevance)
                            {
                                LogAction("Multiplier %s made action %s useless", multiplier->getName().c_str(), action->getName().c_str());
                                break;
                            }
                        }
                    }

                    ActionBasket* peekAction = queue.Peek();
                    if (relevance < oldRelevance && peekAction && peekAction->getRelevance() > relevance) //Relevance changed. Try again.
                    {
                        modifiedActions.push_back(action);
                        PushAgain(actionNode, relevance, event);
                        continue;
                    }

                    if (!skipPrerequisites)
                    {
                        LogAction("A:%s - PREREQ", action->getName().c_str());
                        if (MultiplyAndPush(actionNode->getPrerequisites(), relevance + 0.02, false, event, "prereq"))
                        {
                            PushAgain(actionNode, relevance + 0.01, event);
                            continue;
                        }
                    }

                    auto pmo3 = sPerformanceMonitor.start(PERF_MON_ACTION, "isPossible", ai);
                    bool isPossible = action->isPossible();
                    pmo3.reset();

                    if (isPossible && relevance)
                    {
                        auto pmo4 = sPerformanceMonitor.start(PERF_MON_ACTION, "Execute", ai);
                        uint32 reactionStart = WorldTimer::getMSTime();
                        actionExecuted = ListenAndExecute(action, event);
                        uint32 reactionElapsed = WorldTimer::getMSTimeDiff(reactionStart, WorldTimer::getMSTime());
                        pmo4.reset();

                        if (actionExecuted && sPlayerbotAIConfig.hasLog("bot_reactions.csv") && ai->HasStrategy("debug reactions", BotState::BOT_STATE_NON_COMBAT))
                        {
                            std::ostringstream out;
                            out << sPlayerbotAIConfig.GetTimestampStr() << "+00,";
                            out << ai->GetBot()->GetName() << ",";
                            out << (event.getSource().empty() ? "default" : event.getSource()) << ",";
                            out << std::fixed << std::setprecision(2) << relevance << ",";
                            out << actionName << ",";
                            out << reactionElapsed << ",";
                            out << (ai->GetBot()->IsInCombat() ? "combat" : "non-combat") << ",";
                            WorldPosition(ai->GetBot()).printWKT(out);

                            sPlayerbotAIConfig.log("bot_reactions.csv", out.str().c_str());
                        }

#ifdef PLAYERBOT_ELUNA
                        // used by eluna    
                        if (Eluna* e = ai->GetBot()->GetEluna())
                            e->OnActionExecute(ai, action->getName(), actionExecuted);
#endif

                        if (actionExecuted)
                        {
                            LogAction("A:%s - OK", action->getName().c_str());
                            MultiplyAndPush(actionNode->getContinuers(), 0, false, event, "cont");
                            lastRelevance = relevance;
                            delete actionNode;
                            break;
                        }
                        else
                        {
                            LogAction("A:%s - FAILED", action->getName().c_str());
                            MultiplyAndPush(actionNode->getAlternatives(), relevance + 0.03, false, event, "alt");
                        }
                    }
                    else
                    {
                        if (sPlayerbotAIConfig.CanLogAction(ai, actionNode->getName(), false, ""))
                        {
                            std::ostringstream out;
                            out << "try: ";
                            out << action->getName();
                            out << " impossible (";

                            out << std::fixed << std::setprecision(3);
                            out << action->getRelevance() << ")";

                            if (!event.getSource().empty())
                                out << " [" << event.getSource() << "]";

                            ai->TellPlayerNoFacing(ai->GetMaster() ? ai->GetMaster() : ai->GetBot(), out, PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, true, false);

                            if (sPlayerbotAIConfig.hasLog("bot_events.csv"))
                                sPlayerbotAIConfig.logEvent(ai, "try", action->getName(), "impossible r=" + std::to_string(action->getRelevance()));
                        }
                        LogAction("A:%s - IMPOSSIBLE", action->getName().c_str());
                        MultiplyAndPush(actionNode->getAlternatives(), relevance + 0.03, false, event, "alt");
                    }
                }
                else
                {
                    if (sPlayerbotAIConfig.CanLogAction(ai, actionNode->getName(), false, ""))
                    {
                        std::ostringstream out;
                        out << "try: ";
                        out << action->getName();
                        out << " useless (";

                        out << std::fixed << std::setprecision(3);
                        out << action->getRelevance() << ")";

                        if (!event.getSource().empty())
                            out << " [" << event.getSource() << "]";

                        ai->TellPlayerNoFacing(ai->GetMaster() ? ai->GetMaster() : ai->GetBot(), out, PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, true, false);

                        if (sPlayerbotAIConfig.hasLog("bot_events.csv"))
                            sPlayerbotAIConfig.logEvent(ai, "try", action->getName(), "useless r=" + std::to_string(action->getRelevance()));
                    }
                    lastRelevance = relevance;
                    LogAction("A:%s - USELESS", action->getName().c_str());
                }
            }
            delete actionNode;
        }
    }
    while (basket && ++iterations <= iterationsPerTick);

    /*
    if (!basket)
    {
        lastRelevance = 0.0f;
        PushDefaultActions();
        if (queue.Peek() && depth < 2)
            return DoNextAction(unit, depth + 1, minimal, isStunned);
    }
    */

    // MEMORY FIX TEST
 /*   do {
        basket = queue.Peek();
        if (basket) {
            // NOTE: queue.Pop() deletes basket
            delete queue.Pop();
        }
    } while (basket);*/

    if (time(0) - currentTime > 1) {
        LogAction("too long execution");
    }

    if (!actionExecuted)
        LogAction("no actions executed");

    queue.RemoveExpired();
    return actionExecuted;
}

void Engine::ReleaseExternalEvent(const std::string& source)
{
    auto it = unhandledExternalEvents.find(source);
    if (it == unhandledExternalEvents.end())
        return;

    it->second->Reset();
    unhandledExternalEvents.erase(it);
}

void Engine::PruneUnhandledExternalEvents()
{
    for (auto it = unhandledExternalEvents.begin(); it != unhandledExternalEvents.end();)
    {
        bool held = false;
        for (std::list<TriggerNode*>::iterator i = triggers.begin(); i != triggers.end(); i++)
        {
            if ((*i)->getName() == it->first)
            {
                held = true;
                break;
            }
        }

        // Its node is gone (strategy teardown), so nothing can ever release it again - hand the
        // trigger back rather than let the armed state suppress later packets of the same opcode.
        if (!held)
        {
            it->second->Reset();
            it = unhandledExternalEvents.erase(it);
        }
        else
            ++it;
    }
}

ActionNode* Engine::CreateActionNode(const std::string& name)
{    std::lock_guard<std::recursive_mutex> strategiesLock(strategiesMutex);

    ActionNode* actionNode = nullptr;
    for (std::map<std::string, Strategy*>::iterator i = strategies.begin(); i != strategies.end(); i++)
    {
        Strategy* strategy = i->second;
        actionNode = strategy->GetAction(name);
        if (actionNode)
        {
            break;
        }
    }

    if (!actionNode)
    {
        actionNode = new ActionNode(name);
    }

    return actionNode;
}

bool Engine::MultiplyAndPush(NextAction** actions, float forceRelevance, bool skipPrerequisites, const Event& event, const char* pushType)
{
    bool pushed = false;
    if (actions)
    {
        for (int j=0; actions[j]; j++)
        {
            NextAction* nextAction = actions[j];
            if (nextAction)
            {
                ActionNode* actionNode = CreateActionNode(nextAction->getName());
                InitializeAction(actionNode);

                bool shouldPush = false;
                float k = nextAction->getRelevance();
                if (forceRelevance > 0.0f)
                {
                    k = forceRelevance;
                }
                else if (strcmp(pushType, "default") == 0)
                {
                    k -= 200.0f;
                    shouldPush = true;
                }
                else if (strcmp(pushType, "prereq") == 0 || strcmp(pushType, "alt") == 0 || strcmp(pushType, "again") == 0)
                {
                    k = forceRelevance;
                    shouldPush = true;
                }

                if (!shouldPush)
                {
                    shouldPush = k > 0.0f;
                }

                if (shouldPush)
                {
                    LogAction("PUSH:%s - %f (%s)", actionNode->getName().c_str(), k, pushType);
                    queue.Push(new ActionBasket(actionNode, k, skipPrerequisites, event));
                    pushed = true;
                }
                else
                {
                    delete actionNode;
                }

                delete nextAction;
            }
            else
                break;
        }
        delete[] actions;
    }
    return pushed;
}

ActionResult Engine::ExecuteAction(const std::string& name, Event& event)
{
    ActionResult actionResult = ACTION_RESULT_UNKNOWN;
    ActionNode* actionNode = CreateActionNode(name);
    if (actionNode)
    {
        auto pmo1 = sPerformanceMonitor.start(PERF_MON_ACTION, name, ai);
        Action* action = InitializeAction(actionNode);
        if (action)
        {
            auto pmo2 = sPerformanceMonitor.start(PERF_MON_ACTION, "isUseful", ai);
            bool isUseful = action->isUseful();
            pmo2.reset();
            
            if (isUseful)
            {
                auto pmo3 = sPerformanceMonitor.start(PERF_MON_ACTION, "isPossible", ai);
                bool isPossible = action->isPossible();
                pmo3.reset();

                if (isPossible)
                {
                    action->MakeVerbose(event.getOwner() != nullptr);
                    auto pmo4 = sPerformanceMonitor.start(PERF_MON_ACTION, "Execute", ai);
                    bool executionResult = ListenAndExecute(action, event);
                    pmo4.reset();

                    MultiplyAndPush(action->getContinuers(), 0.0f, false, event, "default");
                    actionResult = executionResult ? ACTION_RESULT_OK : ACTION_RESULT_FAILED;
                }
                else
                {
                    actionResult = ACTION_RESULT_IMPOSSIBLE;
                }
            }
            else
            {
                actionResult = ACTION_RESULT_USELESS;
            }
        }
        delete actionNode;
    }

    return actionResult;
}

bool Engine::CanExecuteAction(const std::string& name, bool isUseful, bool isPossible)
{
    bool result = true;
    ActionNode* actionNode = CreateActionNode(name);
    if (actionNode)
    {
        Action* action = InitializeAction(actionNode);
        if (action)
        {
            if (isUseful)
            {
                result &= action->isUseful();
            }

            if (isPossible)
            {
                result &= action->isPossible();
            }
        }

        delete actionNode;
    }

    return result;
}

void Engine::addStrategy(const std::string& name)
{    std::lock_guard<std::recursive_mutex> strategiesLock(strategiesMutex);

    removeStrategy(name, initMode);

    Strategy* strategy = aiObjectContext->GetStrategy(name);
    if (strategy)
    {
        std::set<std::string> siblings = aiObjectContext->GetSiblingStrategy(name);
        for (std::set<std::string>::iterator i = siblings.begin(); i != siblings.end(); i++)
        {
            removeStrategy(*i, initMode);
        }

        LogAction("S:+%s", strategy->getName().c_str());
        strategies[strategy->getName()] = strategy;
        strategy->OnStrategyAdded(state);
    }

    if(!initMode)
    {
        Init();
    }
}

void Engine::addStrategies(std::string first, ...)
{
	addStrategy(first);

	va_list vl;
	va_start(vl, first);

	const char* cur;
	do
	{
		cur = va_arg(vl, const char*);
		if (cur)
			addStrategy(cur);
	}
	while (cur);

	va_end(vl);
}

bool Engine::removeStrategy(const std::string& name, bool init)
{    std::lock_guard<std::recursive_mutex> strategiesLock(strategiesMutex);

    std::map<std::string, Strategy*>::iterator i = strategies.find(name);
    if (i == strategies.end())
        return false;

    LogAction("S:-%s", name.c_str());
    i->second->OnStrategyRemoved(state);
    strategies.erase(i);

    if (init)
    {
        Init();
    }
    
    return true;
}

void Engine::removeAllStrategies()
{    std::lock_guard<std::recursive_mutex> strategiesLock(strategiesMutex);

    strategies.clear();
    Init();
}

void Engine::toggleStrategy(const std::string& name)
{
    if (!removeStrategy(name))
        addStrategy(name);
}

bool Engine::HasStrategy(const std::string& name)
{    std::lock_guard<std::recursive_mutex> strategiesLock(strategiesMutex);

    return strategies.find(name) != strategies.end();
}

Strategy* Engine::GetStrategy(const std::string& name) const
{    std::lock_guard<std::recursive_mutex> strategiesLock(strategiesMutex);

    auto i = strategies.find(name);
    if (i != strategies.end())
    {
        return i->second;
    }

    return nullptr;
}

void Engine::ProcessTriggers(bool minimal)
{
    for (std::list<TriggerNode*>::iterator i = triggers.begin(); i != triggers.end(); i++)
    {
        TriggerNode* node = *i;
        if (!node)
            continue;

        Trigger* trigger = node->getTrigger();
        if (!trigger)
        {
            trigger = aiObjectContext->GetTrigger(node->getName());
            node->setTrigger(trigger);
        }
        if (!trigger)
            continue;

        if (testMode || trigger->IsAlreadyTriggered() || trigger->needCheck())
        {
            if (minimal && node->getFirstRelevance() < 100)
                continue;
            auto pmo = sPerformanceMonitor.start(PERF_MON_TRIGGER, trigger->getName(), ai);
            Event event = trigger->Check();

#ifdef PLAYERBOT_ELUNA
            // used by eluna    
            if (Eluna* e = ai->GetBot()->GetEluna())
                e->OnTriggerCheck(ai, trigger->getName(), !event ? false : true);
#endif

            if (!event)
                continue;

            // An external (packet) event is a one-shot obligation: keep the trigger armed until its
            // action has had its turn, so a basket that loses this tick or is dropped from the queue
            // is re-pushed instead of being silently lost. Only arm it when the event actually made
            // it into the queue - a handler list with nothing pushable must not leave it armed.
            if (MultiplyAndPush(node->getHandlers(), 0.0f, false, event, "trigger") && trigger->IsExternalEvent())
                unhandledExternalEvents[trigger->getName()] = trigger;

            LogAction("T:%s - %f", trigger->getName().c_str(), node->getFirstRelevance());
        }
    }

    for (std::list<TriggerNode*>::iterator i = triggers.begin(); i != triggers.end(); i++)
    {
        Trigger* trigger = (*i)->getTrigger();
        if (!trigger)
            continue;

        // Deliberately left armed: its event has not reached an action yet (see above).
        if (unhandledExternalEvents.find(trigger->getName()) != unhandledExternalEvents.end())
            continue;

        trigger->Reset();
    }
}

void Engine::PushDefaultActions()
{    std::lock_guard<std::recursive_mutex> strategiesLock(strategiesMutex);

    for (std::map<std::string, Strategy*>::iterator i = strategies.begin(); i != strategies.end(); i++)
    {
        Strategy* strategy = i->second;
        MultiplyAndPush(strategy->getDefaultActions(state), 0.0f, false, Event(), "default");
    }
}

std::string Engine::ListStrategies()
{   
    std::lock_guard<std::recursive_mutex> strategiesLock(strategiesMutex);
    std::string s;
    if (strategies.empty())
        return s;

    for (std::map<std::string, Strategy*>::iterator i = strategies.begin(); i != strategies.end(); i++)
    {
        s.append(i->first);
        s.append(", ");
    }
    return s.substr(0, s.length() - 2);
}

std::list<std::string_view> Engine::GetStrategies()
{    std::lock_guard<std::recursive_mutex> strategiesLock(strategiesMutex);

    std::list<std::string_view> result;
    for (const auto& strategy : strategies)
    {
        result.push_back(strategy.first);
    }
    return result;
}

void Engine::PushAgain(ActionNode* actionNode, float relevance, const Event& event)
{
    NextAction** nextAction = new NextAction*[2];
    nextAction[0] = new NextAction(actionNode->getName(), relevance);
    nextAction[1] = NULL;
    MultiplyAndPush(nextAction, relevance, true, event, "again");
    delete actionNode;
}

bool Engine::ContainsStrategy(StrategyType type)
{    std::lock_guard<std::recursive_mutex> strategiesLock(strategiesMutex);

	for (std::map<std::string, Strategy*>::iterator i = strategies.begin(); i != strategies.end(); i++)
	{
		Strategy* strategy = i->second;
		if (strategy->GetType() & type)
			return true;
	}
	return false;
}

Action* Engine::InitializeAction(ActionNode* actionNode)
{
    Action* action = actionNode->getAction();
    if (!action)
    {
        action = aiObjectContext->GetAction(actionNode->getName());
        actionNode->setAction(action);
    }

    if (action)
    {
        action->SetReaction(false);
    }

    return action;
}

bool Engine::ListenAndExecute(Action* action, Event& event)
{
    // [2026-11-07 站长口径·机制预通道] 老两参数调用点**原样**走同一条实现，返回语义逐字不变：
    //   AllowExecution 拒绝时仍算处理成功，Before 拒绝时初始结果为 false；结果仍可被
    //   OverrideResult 改写。真实出手信息由下面带 out 参数的重载提供。
    return ListenAndExecute(action, event, nullptr);
}

bool Engine::ListenAndExecute(Action* action, Event& event, bool* outRealExecuted)
{
    bool actionExecuted = false;
    bool realExecuted = false;      // 只有 action->Execute() 真的返回 true 才是 true
    Action* prevExecutedAction = lastExecutedAction;
    if (actionExecutionListeners.Before(action, event))
    {
        ai->SetLastEvent(event);
        // 监听器协议保持逐字等价：AllowExecution 只问一次；它拒绝时老协议算"处理过了"(true)，
        // 但**真实出手**是 false（根本没人调 Execute）。
        const bool allowed = actionExecutionListeners.AllowExecution(action, event);
        realExecuted = allowed ? action->Execute(event) : false;
        actionExecuted = allowed ? realExecuted : true;
        if (actionExecuted)
        {
            ai->SetActionDuration(action);
            lastExecutedAction = action;
        }
    }

    // 真实出手立刻带出，早于下面所有日志/BOT_METRICS/OverrideResult —— 调用方要的是
    // "Execute 到底返回了什么"，不是监听器最后把结果改成了什么。
    if (outRealExecuted)
        *outRealExecuted = realExecuted;

    // [rule-hit 2026-10-19] 规则命中遥测（只在 BOT_METRICS=1 且**动作真的换了**时记一行）：
    //   用途：① 找出"从不触发"的死规则（调参之前必须先知道哪些规则是死的）；
    //        ② 找出"每 tick 抖动"的规则（同一动作被反复选中/取消）；
    //        ③ 用相邻两行的时间差算每个动作的实际持续时长（= 行为序列）。
    //   刻意只记"换动作"的时刻，避免每 tick 写一行把 CSV 撑爆。
    if (actionExecuted && std::getenv("BOT_METRICS"))
    {
        // [2026-10-22 崩溃修] 所有 map 线程共享 → 并发 insert 写坏红黑树；这里只是"本线程上一次动作"的增量状态
        thread_local std::map<ObjectGuid, std::string> lastRuleAction;
        Player* hitBot = ai->GetBot();
        if (hitBot)
        {
            std::string const actionName = action->getName();
            std::string& last = lastRuleAction[hitBot->GetObjectGuid()];
            if (last != actionName)
            {
                last = actionName;
                std::ostringstream info;
                info << "r=" << std::fixed << std::setprecision(2) << action->getRelevance();
                sPlayerbotAIConfig.logEvent(ai, "bm_rule", actionName, info.str());
            }
        }
    }

    std::string lastActionName = prevExecutedAction ? prevExecutedAction->getName() : "";
    if (sPlayerbotAIConfig.CanLogAction(ai, action->getName(), true, lastActionName))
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

        if(!event.getSource().empty())
            out << " [" << event.getSource() << "]";

        if (actionExecuted)
        {
            const uint32 actionDuration = action->GetDuration();
            if (actionDuration > 0)
            {
                out << " (duration: " << ((float)actionDuration / static_cast<float>(IN_MILLISECONDS)) << "s)";
            }
        }

        ai->TellPlayerNoFacing(ai->GetMaster() ? ai->GetMaster() : ai->GetBot(), out, PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, true, false);

        if (sPlayerbotAIConfig.hasLog("bot_events.csv"))
        {
            std::ostringstream info;
            info << "r=" << std::fixed << std::setprecision(2) << action->getRelevance();
            if (!event.getSource().empty())
                info << " [" << event.getSource() << "]";
            const uint32 actionDuration = action->GetDuration();
            if (actionDuration > 0)
                info << " dur=" << ((float)actionDuration / static_cast<float>(IN_MILLISECONDS)) << "s";
            if (!actionExecuted)
                info << " (not executed)";

            sPlayerbotAIConfig.logEvent(ai, "do", action->getName(), info.str());
        }
    }

    if (ai->HasStrategy("debug threat", BotState::BOT_STATE_NON_COMBAT))
    {
        std::ostringstream out;
        AiObjectContext* context = ai->GetAiObjectContext();

        float deltaThreat = LOG_AI_VALUE(float, "my threat::current target")->GetDelta(5.0f);

        float currentThreat = AI_VALUE2(float, "my threat", "current target");
        float tankThreat = AI_VALUE2(float, "tank threat", "current target");
        float relThreat = AI_VALUE2(uint8, "threat", "current target");

        out << "threat: " << int32(currentThreat)<< "+" << int32(deltaThreat) << " / " << int32(tankThreat) << " ||| " << relThreat;

        ai->TellPlayerNoFacing(ai->GetMaster() ? ai->GetMaster() : ai->GetBot(), out);
    }

    actionExecuted = actionExecutionListeners.OverrideResult(action, actionExecuted, event);
    actionExecutionListeners.After(action, actionExecuted, event);
    return actionExecuted;
}

// Restricted pre-FSM executor. No default actions or ordinary queue entries are admitted.
bool Engine::IsBossRuleSource(const std::string& strategySource)
{
    static const std::string prefix = "custom::boss_";
    return strategySource.size() > prefix.size() && strategySource.compare(0, prefix.size(), prefix) == 0;
}

bool Engine::IsMechanicCastAction(Action* action)
{
    return dynamic_cast<CastSpellAction*>(action) != nullptr
        || dynamic_cast<CastCustomSpellAction*>(action) != nullptr;
}

// Structural discovery only; execution still requires IsRestrictedSupportAction.
static bool IsStunAction(Action* action)
{
    CastSpellAction* cast = dynamic_cast<CastSpellAction*>(action);
    SpellEntry const* spell = cast ? sSpellTemplate.LookupEntry<SpellEntry>(cast->GetSpellID()) : nullptr;
    if (spell)
        for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
            if (spell->Effect[i] == SPELL_EFFECT_APPLY_AURA
                && spell->EffectApplyAuraName[i] == SPELL_AURA_MOD_STUN)
                return true;
    return false;
}

bool Engine::IsRestrictedSupportAction(Action* action, float relevance)
{
    CastSpellAction* cast = dynamic_cast<CastSpellAction*>(action);
    if (!cast)
        return false;

    const SpellEntry* spell = sSpellTemplate.LookupEntry<SpellEntry>(cast->GetSpellID());
    if (!spell)
        return false;

    bool heal = false, protection = false, emergencyFullHeal = false;
    for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
    {
        switch (spell->Effect[i])
        {
            case SPELL_EFFECT_INTERRUPT_CAST:
            {
                Unit* target = action->GetTarget();
                if (target && sServerFacade.IsHostileTo(ai->GetBot(), target)
                    && ai->IsInterruptableSpellCasting(target, action->getName()))
                    return true;
                break;
            }
            case SPELL_EFFECT_DISPEL:
            case SPELL_EFFECT_DISPEL_MECHANIC:
            case SPELL_EFFECT_STEAL_BENEFICIAL_BUFF:
            case SPELL_EFFECT_RESURRECT:
            case SPELL_EFFECT_RESURRECT_NEW:
                return true;
            case SPELL_EFFECT_HEAL_MAX_HEALTH:
                emergencyFullHeal = true;
                heal = true;
                break;
            case SPELL_EFFECT_HEAL:
            case SPELL_EFFECT_HEAL_MECHANICAL:
            case SPELL_EFFECT_HEAL_PCT:
                heal = true;
                break;
            case SPELL_EFFECT_APPLY_AURA:
            case SPELL_EFFECT_APPLY_AREA_AURA_FRIEND:
            case SPELL_EFFECT_APPLY_AREA_AURA_PARTY:
            case SPELL_EFFECT_APPLY_AREA_AURA_PET:
                switch (spell->EffectApplyAuraName[i])
                {
                    case SPELL_AURA_MOD_STUN:
                    {
                        Unit* target = action->GetTarget();
                        if (target && sServerFacade.IsHostileTo(ai->GetBot(), target)
                            && ai->IsInterruptableSpellCasting(target, action->getName()))
                            return true;
                        break;
                    }
                    case SPELL_AURA_PERIODIC_HEAL:
                        heal = true;
                        break;
                    case SPELL_AURA_SCHOOL_ABSORB:
                    case SPELL_AURA_SCHOOL_IMMUNITY:
                    case SPELL_AURA_DAMAGE_IMMUNITY:
                        protection = true;
                        break;
                }
                break;
        }
    }

    // Relevance is a necessary emergency threshold, NEVER a damage-action admission rule.
    // Healing roles keep their normal healing entirely in the FSM. Shields/immunities are
    // restricted to an actually injured friendly target, not ordinary buff maintenance.
    if (relevance < ACTION_CRITICAL_HEAL || (!heal && !protection)
        || (heal && ai->IsHeal(ai->GetBot()) && !emergencyFullHeal))
        return false;
    Unit* target = action->GetTarget();
    if (!target || !sServerFacade.IsFriendlyTo(ai->GetBot(), target) || !target->GetMaxHealth())
        return false;
    return target->GetHealth() < target->GetMaxHealth()
        && (!(protection || emergencyFullHeal) || float(target->GetHealth()) * 100.0f / target->GetMaxHealth() <= sPlayerbotAIConfig.lowHealth);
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

bool Engine::TryBossMechanicAction(bool minimal)
{
    struct MechanicCandidate
    {
        std::string ruleName, ruleSource, actionName;
        Trigger* trigger;
        Event event;
        float relevance;
        bool bossRule;
    };
    std::vector<MechanicCandidate> candidates;
    std::list<std::pair<Trigger*, time_t> > consumedCheckWindows;
    std::map<Trigger*, Event> checkedTriggers;

    // Copy provenance, never keep TriggerNode/Strategy pointers across Execute callbacks.
    // Action/Trigger objects are owned by AiObjectContext, not by Engine::Reset().
    {
        std::lock_guard<std::recursive_mutex> strategiesLock(strategiesMutex);
        for (TriggerNode* node : triggers)
        {
            if (!node)
                continue;
            NextAction** handlers = node->peekHandlers();
            if (!handlers || !handlers[0])
                continue;
            const bool bossRule = IsBossRuleSource(node->getStrategySource());
            std::vector<NextAction*> admitted;
            for (int j = 0; handlers[j]; ++j)
            {
                // This executor admits only explicit encounter mechanics and
                // restricted support. Inactivity must not suppress interrupts.
                Action* action = aiObjectContext->GetAction(handlers[j]->getName());
                // A stun trigger may discover a caster while current target is idle/friendly.
                // This grants trigger evaluation only; recheck support admission below.
                if (action && (bossRule || IsStunAction(action)
                    || IsRestrictedSupportAction(action, handlers[j]->getRelevance())))
                    admitted.push_back(handlers[j]);
            }
            if (admitted.empty())
                continue;
            Trigger* trigger = node->getTrigger();
            if (!trigger)
            {
                trigger = aiObjectContext->GetTrigger(node->getName());
                node->setTrigger(trigger);
            }
            if (!trigger || trigger->IsExternalEvent())
                continue; // Packet obligations retain the existing ordinary-engine protocol.

            auto checked = checkedTriggers.find(trigger);
            if (checked == checkedTriggers.end())
            {
                const time_t before = trigger->getLastCheckTime();
                if (!(testMode || trigger->IsAlreadyTriggered() || trigger->needCheck()))
                    continue;
                if (trigger->getLastCheckTime() != before)
                    consumedCheckWindows.push_back(std::make_pair(trigger, before));
                checked = checkedTriggers.emplace(trigger, trigger->Check()).first;
            }
            if (!checked->second)
                continue;
            for (NextAction* handler : admitted)
            {
                Action* action = aiObjectContext->GetAction(handler->getName());
                if (action && (bossRule || IsRestrictedSupportAction(action, handler->getRelevance())))
                    candidates.push_back({node->getName(), node->getStrategySource(), handler->getName(),
                        trigger, checked->second, handler->getRelevance(), bossRule});
            }
        }
    }
    std::stable_sort(candidates.begin(), candidates.end(),
        [](const MechanicCandidate& a, const MechanicCandidate& b) { return a.relevance > b.relevance; });

    for (MechanicCandidate& candidate : candidates)
    {
        // A fresh budget per root ensures a broken/cyclic chain cannot starve later roots.
        unsigned remaining = 32;
        std::set<std::string> path;
        Action* executedAction = nullptr;
        float executedRelevance = 0;
        std::function<bool(const std::string&, unsigned, bool, Action*)> attempt;
        attempt = [&](const std::string& name, unsigned depth, bool root, Action* parent) -> bool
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
            std::unique_ptr<ActionNode> node(CreateActionNode(name));
            Action* action = InitializeAction(node.get());
            if (!action)
                return false;
            if ((encounteradds::PolicyBoss(ai->GetBot()) || ai::dpsfsm::CuratorFocusTarget(ai->GetBot()))
                && !IsRestrictedSupportAction(action,candidate.relevance))
                return false;

            // Only the explicit Boss ROOT has broad permission. Descendants must re-qualify
            // semantically, or be a reach prerequisite for this exact approved parent target.
            // In particular an interrupt -> damage alternative cannot inherit Boss permission.
            if (name == "move to party slot" && ai->IsTank(ai->GetBot()))
            {
                Unit* target=ai->GetBot()->GetVictim();
                if (target)
                {
                    auto profiles=ai::spread::Profiles();
                    if (profiles.find({target->GetMapId(),target->GetEntry()})!=profiles.end())
                        return false; // ApplyEncounterSpread owns tank steps without consuming rotation.
                }
            }
            const bool reach = parent && dynamic_cast<ReachTargetAction*>(action)
                && parent->GetTarget() && action->GetTarget() == parent->GetTarget();
            if (!(root && candidate.bossRule) && !reach
                && !IsRestrictedSupportAction(action, candidate.relevance))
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
            bool interruptAction = false;
            if (CastSpellAction* cast = dynamic_cast<CastSpellAction*>(action))
                if (SpellEntry const* spell = sSpellTemplate.LookupEntry<SpellEntry>(cast->GetSpellID()))
                    for (uint8 effect = 0; effect < MAX_EFFECT_INDEX; ++effect)
                        interruptAction = interruptAction || spell->Effect[effect] == SPELL_EFFECT_INTERRUPT_CAST;
            interruptAction = (interruptAction || IsStunAction(action)) && actionTarget
                && sServerFacade.IsHostileTo(ai->GetBot(), actionTarget)
                && ai->IsInterruptableSpellCasting(actionTarget, action->getName());
            bool const castingSelf = ai->GetBot()->IsNonMeleeSpellCasted(false, false, true);
            if ((IsMechanicCastAction(action) || reach) && castingSelf && !interruptAction)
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
            if (IsMechanicCastAction(action)
                && !IsRestrictedSupportAction(action, candidate.relevance))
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
            action->setRelevance(candidate.relevance);
            if (!action->isUseful())
                return false;
            float relevance = candidate.relevance;
            {
                // Reset() deletes multipliers, so their traversal must not race it. Do NOT
                // hold this lock through action Execute (which can rebuild strategies).
                std::lock_guard<std::recursive_mutex> strategiesLock(strategiesMutex);
                for (Multiplier* multiplier : multipliers)
                {
                    relevance *= multiplier->GetValue(action);
                    action->setRelevance(relevance);
                    if (!(relevance > 0.0f))
                        break;
                }
            }
            if (!(relevance > 0.0f))
                return false;

            auto tryLinks = [&](NextAction** links, bool prerequisite) -> bool
            {
                bool handled = false;
                if (links)
                {
                    for (int j = 0; links[j] && !handled && remaining; ++j)
                        handled = attempt(links[j]->getName(), depth + 1, false, prerequisite ? action : nullptr);
                    NextAction::destroy(links);
                }
                return handled;
            };
            if (interruptAction && castingSelf)
                ai->GetBot()->InterruptNonMeleeSpells(false);
            if (tryLinks(node->getPrerequisites(), true))
                return true; // A successful reach is handled too: never cast again this tick.
            if (action->isPossible())
            {
                bool realExecuted = false;
                // [BEHAVIOR-AUDIT 阶段1] DB 机制规则也是"写目标"的 owner 之一，只记录不改变行为。
                behavoraudit::Note(ai->GetBot(), behavoraudit::Kind::Target, "boss-rule", candidate.ruleName.c_str(), "");
                ListenAndExecute(action, candidate.event, &realExecuted);
                if (realExecuted)
                {
                    executedAction = action;
                    executedRelevance = relevance;
                    // Continuers deliberately NOT enqueued/persisted: they are not rooted in
                    // a fresh trigger on later ticks and may resume an old damage rotation.
                    return true;
                }
            }
            return tryLinks(node->getAlternatives(), false);
        };

        if (!attempt(candidate.actionName, 0, true, nullptr))
            continue;
        lastRelevance = executedRelevance;
        Player* receiptBot = ai->GetBot();
        if (receiptBot)
        {
            Group* group = receiptBot->GetGroup();
            sLog.outError("[BOSS-MECHANIC] bot=%s guid=%u map=%u inst=%u grp=%u src=%s rule=%s action=%s",
                receiptBot->GetName(), receiptBot->GetGUIDLow(), receiptBot->GetMapId(),
                receiptBot->GetMap() ? receiptBot->GetMap()->GetInstanceId() : 0,
                group ? group->GetId() : 0, candidate.ruleSource.c_str(), candidate.ruleName.c_str(),
                executedAction->getName().c_str());
        }
        candidate.trigger->Reset();
        for (auto& window : consumedCheckWindows)
            if (window.first != candidate.trigger)
                window.first->restoreLastCheckTime(window.second);
        return true; // Real Execute success, regardless of OverrideResult. At most ONE.
    }
    for (auto& window : consumedCheckWindows)
        window.first->restoreLastCheckTime(window.second);
    return false;
}

void Engine::LogAction(const char* format, ...)
{
    char buf[1024];

    va_list ap;
    va_start(ap, format);
    vsprintf(buf, format, ap);
    va_end(ap);
    lastAction += "|";
    lastAction += buf;
    if (lastAction.size() > 512)
    {
        lastAction = lastAction.substr(512);
        size_t pos = lastAction.find("|");
        lastAction = (pos == std::string::npos ? "" : lastAction.substr(pos));
    }

    if (testMode)
    {
        FILE* file = fopen("test.log", "a");
        fprintf(file, "%s",buf);
        fprintf(file, "\n");
        fclose(file);
    }
    else
    {
        Player* bot = ai->GetBot();
        if (sPlayerbotAIConfig.logInGroupOnly && !bot->GetGroup())
            return;

        sLog.outDetail( "%s %s", bot->GetName(), buf);
    }
}

void Engine::ChangeStrategy(const std::string& names)
{
    std::vector<std::string> splitted = split(names, ',');
    for (std::vector<std::string>::iterator i = splitted.begin(); i != splitted.end(); i++)
    {
        const char* name = i->c_str();
        switch (name[0])
        {
            case '+':
            {
                addStrategy(name+1);
                break;
            }
            case '-':
            {
                removeStrategy(name+1);
                break;
            }
            case '~':
            {
                toggleStrategy(name+1);
                break;
            }
        }
    }
}

void Engine::PrintStrategies(Player* requester, const std::string& engineType)
{
    std::string engineStrategies = engineType;
    engineStrategies.append(" Strategies: ");
    engineStrategies.append(ListStrategies());
    ai->TellPlayer(requester, engineStrategies, PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, true, true);
}

void Engine::LogValues()
{
    if (testMode)
        return;

    Player* bot = ai->GetBot();
    if (sPlayerbotAIConfig.logInGroupOnly && !bot->GetGroup())
        return;

    std::string text = ai->GetAiObjectContext()->FormatValues();
    sLog.outDebug( "Values for %s: %s", bot->GetName(), text.c_str());
}
