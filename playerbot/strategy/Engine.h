#pragma once

#include <map>
#include <mutex>
#include <cstddef>

#include "Action.h"
#include "Queue.h"
#include "Trigger.h"
#include "Multiplier.h"
#include "AiObjectContext.h"
#include "Strategy.h"
#include "playerbot/BotState.h"

namespace ai
{
    class ActionExecutionListener
    {
    public:
        virtual bool Before(Action* action, const Event& event) = 0;
        virtual bool AllowExecution(Action* action, const Event& event) = 0;
        virtual void After(Action* action, bool executed, const Event& event) = 0;
        virtual bool OverrideResult(Action* action, bool executed, const Event& event) = 0;
        virtual ~ActionExecutionListener() {};
    };

    // -----------------------------------------------------------------------------------------------------------------------

    class ActionExecutionListeners : public ActionExecutionListener
    {
    public:
        virtual ~ActionExecutionListeners() override;

    // ActionExecutionListener
    public:
        virtual bool Before(Action* action, const Event& event) override;
        virtual bool AllowExecution(Action* action, const Event& event) override;
        virtual void After(Action* action, bool executed, const Event& event) override;
        virtual bool OverrideResult(Action* action, bool executed, const Event& event) override;

    public:
        void Add(ActionExecutionListener* listener)
        {
            listeners.push_back(listener);
        }
        void Remove(ActionExecutionListener* listener)
        {
            listeners.remove(listener);
        }

    private:
        std::list<ActionExecutionListener*> listeners;
    };

    // -----------------------------------------------------------------------------------------------------------------------

    enum ActionResult
    {
        ACTION_RESULT_UNKNOWN,
        ACTION_RESULT_OK,
        ACTION_RESULT_IMPOSSIBLE,
        ACTION_RESULT_USELESS,
        ACTION_RESULT_FAILED
    };

    class Engine : public PlayerbotAIAware
    {
    public:
        Engine(PlayerbotAI* ai, AiObjectContext *factory, BotState state);

	    void Init();
        void addStrategy(const std::string& name);
		void addStrategies(std::string first, ...);
        bool removeStrategy(const std::string& name, bool init = true);
        bool HasStrategy(const std::string& name);
        Strategy* GetStrategy(const std::string& name) const;
        void removeAllStrategies();
        void toggleStrategy(const std::string& name);
        std::string ListStrategies();
        std::list<std::string_view> GetStrategies();
		bool ContainsStrategy(StrategyType type);
		void ChangeStrategy(const std::string& names);
		void PrintStrategies(Player* requester, const std::string& engineType);
        std::string GetLastAction() { return lastAction; }
        const Action* GetLastExecutedAction() const { return lastExecutedAction; }

    public:
	    virtual bool DoNextAction(Unit*, int depth, bool minimal, bool isStunned);
	    ActionResult ExecuteAction(const std::string& name, Event& event);
        bool CanExecuteAction(const std::string& name, bool isUseful = true, bool isPossible = true);

        // Restricted mechanism/support executor; call BEFORE the FSM on every eligible tick.
        // Mounted custom::boss_* explicit roots admit cast AND non-cast actions. Other roots
        // admit effect-classified interrupts/dispels/resurrection and critical friendly rescue,
        // never ordinary damage or the healer's normal healing rotation. No global GCD veto.
        // Prerequisites/alternatives are bounded and re-filtered; reach prerequisites must match
        // the approved parent's target. One real Execute success (INCLUDING reach) returns true:
        // caller must yield the entire tick, even if a listener overrides the result to false.
        // Failed/skipped candidates do not block later roots; unused trigger windows are returned.
        // Does NOT enqueue defaults, continuers, or retries. Continuers are intentionally unsupported
        // here: a later tick must acquire fresh trigger provenance instead of resuming a damage chain.
        bool TryBossMechanicAction(bool minimal = false);

    public:
        void AddActionExecutionListener(ActionExecutionListener* listener)
        {
            actionExecutionListeners.Add(listener);
        }
        void removeActionExecutionListener(ActionExecutionListener* listener)
        {
            actionExecutionListeners.Remove(listener);
        }

    public:
	    virtual ~Engine(void);

    protected:
        bool MultiplyAndPush(NextAction** actions, float forceRelevance, bool skipPrerequisites, const Event& event, const char* pushType);
        void Reset();
        void ProcessTriggers(bool minimal);
        void PushDefaultActions();
        void PushAgain(ActionNode* actionNode, float relevance, const Event& event);
        ActionNode* CreateActionNode(const std::string& name);
        virtual Action* InitializeAction(ActionNode* actionNode);
        virtual bool ListenAndExecute(Action* action, Event& event);
        // [2026-11-07 站长口径·机制预通道] 同一套监听器协议（Before/AllowExecution/OverrideResult/After
        //   的调用顺序与聚合方式都不变），另外把**真实** `action->Execute(event)` 的返回值单独带出来：
        //     · nullptr ⇒ 行为与老两参数重载完全一致（老调用点原样转发到这里）；
        //     · Before 拒绝 或 AllowExecution 拒绝 ⇒ `*outRealExecuted = false`（监听器跳过执行时，
        //       老协议仍返回 true，但那不是"放出去了"）；
        //     · 只有 `action->Execute()` 真的返回 true 才写 true —— **与 OverrideResult 无关**。
        //   存在的理由：机制预通道不能用老返回值判断有没有出手。
        //     ① "监听器跳过但报成功"会被误当机制出手 ⇒ 压掉普通轮转、白吃一个 tick；
        //     ② "真实成功但 OverrideResult=false"会被误当没出手 ⇒ 同一 tick 再放第二发。
        bool ListenAndExecute(Action* action, Event& event, bool* outRealExecuted);
        // Hands an external (packet) trigger back once its action has had its turn.
        void ReleaseExternalEvent(const std::string& source);
        // Drops armed entries whose TriggerNode is gone, so they cannot suppress later packets of the
        // same opcode forever. Called from Init() once the trigger list has been rebuilt.
        void PruneUnhandledExternalEvents();
        // [registry-audit 2026-11-01] D2：策略注册期校验。只读注册表 + 只写日志，不改解析结果。
        //   ValidateStrategyTriggers(): 只校验 InitTriggers() 新追加的那一段 TriggerNode
        //   ValidateNextActionNames(): 校验一份 NextAction[] 里的每个动作名是否有 creator
        void ValidateStrategyTriggers(Strategy* strategy, std::size_t triggerFromIndex);
        void ValidateNextActionNames(Strategy* strategy, NextAction** actions, const char* origin);
        // [2026-11-07 站长口径] 把 InitTriggers() 新追加的那一段 TriggerNode 标上实际来源策略名。
        //   不改变选择顺序 / relevance / 注册顺序；只写 TriggerNode::setStrategySource()。
        void TagStrategyTriggerSource(Strategy* strategy, std::size_t triggerFromIndex);
        // 来源判定：只认 `custom::boss_` 前缀（= CustomStrategy::getName() 的返回值形态）。
        static bool IsBossRuleSource(const std::string& strategySource);
        // Cast classification is only a self-interruption guard, not the admission whitelist.
        static bool IsMechanicCastAction(Action* action);
        bool IsRestrictedSupportAction(Action* action, float relevance);

    private:
        void LogAction(const char* format, ...);
        void LogValues();

    protected:
	    Queue queue;
	    std::list<TriggerNode*> triggers;
        std::list<Multiplier*> multipliers;
        AiObjectContext* aiObjectContext;
        std::map<std::string, Strategy*> strategies;
        // [2026-10-22 崩溃修] ResetStrategies()（World 线程）与 map 线程的触发器检查并发访问 strategies 表，
        //   实测 `Engine::ContainsStrategy` 迭代到被 clear 的节点直接 SIGSEGV。递归锁保护读写。
        mutable std::recursive_mutex strategiesMutex;
        float lastRelevance;
        std::string lastAction;
        ActionExecutionListeners actionExecutionListeners;
        BotState state;
        Action* lastExecutedAction;

        // External (packet) triggers whose event has been queued but not yet handed to its action,
        // keyed by trigger name (= the event source). They are exempt from the end-of-tick trigger
        // reset, so a request that loses the tick (the engine runs one action per tick) or whose
        // basket is dropped from the queue is re-pushed instead of silently lost. Entries are removed
        // by ReleaseExternalEvent() as soon as the action has had its turn.
        std::map<std::string, Trigger*> unhandledExternalEvents;

    public:
		bool testMode;
        bool initMode = true;
    };
}
