#pragma once
#include "playerbot/strategy/Strategy.h"
#include "playerbot/strategy/Multiplier.h"
#include "playerbot/PullbackSafety.h"
#include "playerbot/PullbackTrail.h"

namespace ai
{
    // Attack() can assign a victim and attacker links before combat starts.
    // Require core combat state as well as an enemy; a stale combat flag alone
    // must not divert a pending pull into the pickup path either.
    inline bool HasCombatEnemy(Unit* unit)
    {
        if (!unit || !unit->IsInCombat())
            return false;
        if (unit->GetVictim())
            return true;
        return !unit->getAttackers().empty();
    }

    // [2026-11-25 站长口径] **进战斗 / 准备开怪 ⇒ 立刻停止吃喝**（不是"不再触发"）。
    //   光靠触发器不亮不够：人还坐着就会继续回蓝，开怪第一手慢半拍。
    //   只要**站起来**就行 —— 食物/饮水光环自带"站起即取消"标记，核心会自己摘掉，
    //   不需要我们手动 RemoveAuras（站长 2026-11-25 口径）。
    //   调用方：拉怪被接受时（`PullRequestAction`）；FSM 每 tick 检测到进战斗或拉怪
    //   pending/started 时（兜住"先喝后被打"）。幂等，已站着时零开销。
    inline void StopFoodDrink(Player* bot)
    {
        if (!bot || !bot->IsInWorld() || !bot->IsAlive())
            return;
        if (!bot->IsStandState())
            bot->SetStandState(UNIT_STAND_STATE_STAND);
    }

    // Clears only stale combat flags (in combat, no victim, no attacker) for the bot
    // and its group; real combat is never touched. Called while a pull is pending so a
    // leftover flag cannot keep every attempt in "waiting-existing-party-combat".
    inline void ClearStalePartyCombat(Player* bot)
    {
        if (!bot || !bot->IsInWorld())
            return;
        auto clearOne = [](Player* member)
        {
            if (!member || !member->IsAlive() || !member->IsInWorld())
                return;
            if (!member->IsInCombat() || HasCombatEnemy(member))
                return;
            member->ClearInCombat();
        };
        clearOne(bot);
        if (Group* group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                if (Player* member = ref->getSource())
                    if (member->IsInMap(bot))
                        clearOne(member);
    }

    class PullStrategy : public Strategy
    {
    public:
        PullStrategy(PlayerbotAI* ai, std::string pullAction, std::string prePullAction = "");

    public:
        std::string getName() override { return "pull"; }

        static PullStrategy* Get(PlayerbotAI* ai);
        static uint8 GetMaxPullTime() { return 15; }
        const time_t& GetPullStartTime() const { return pullStartTime; }
        
        bool CanDoPullAction(Unit* target);
        bool CanCastPullAction(Unit* target);

        Unit* GetTarget() const;
        bool HasTarget() const { return GetTarget() != nullptr; }

        bool IsCloseBossPull(Unit* target = nullptr) const;
        bool IsBossOpening(Unit* target = nullptr) const;
        enum class OpeningMode { Automatic, Ranged, Push };
        OpeningMode GetOpeningMode() const { return openingMode; }
        std::string GetPullActionName() const;
        std::string GetSpellName() const;
        float GetRange() const;
        bool UsesMeleeFallback(Unit* target) const;

        std::string GetPreActionName() const;

        void RequestPull(Unit* target, bool resetTime = true);
        bool IsPullPendingToStart() const { return pendingToStart; }
        bool HasPullStarted() const { return pullStartTime > 0; }
        void OnPullStarted();
        void OnPullEnded();
        void AllowManualPull(Unit* target, Player* requester = nullptr,
            OpeningMode mode = OpeningMode::Automatic);
        void ClearManualPull();
        bool IsManualPullTarget(Unit* target) const;
        bool IsPlayerRangedPullTarget(Unit* target) const
        {
            return openingMode == OpeningMode::Ranged && manualPullRequester && IsManualPullTarget(target);
        }
        bool IsPlayerPushTarget(Unit* target) const
        {
            return openingMode == OpeningMode::Push && manualPullRequester && IsManualPullTarget(target);
        }
        bool HasPendingManualPull() const { return pendingToStart && !manualPullRequester.IsEmpty(); }
        bool HasPendingPlayerOpening() const
        {
            return HasPendingManualPull() && openingMode != OpeningMode::Automatic;
        }
        bool HasAcceptedPlayerPull() const;
        uint64 GetPlayerPullCommandId() const { return playerPullCommandId; }
        void RequestPlayerPullback();
        bool IsPlayerPullback() const { return playerPullback; }
        void RecordPlayerPullbackPath();
        bool GetPlayerPullbackReturnPath(std::vector<pullback::Point>& route);
        char const* GetManualPullFailure() const;
        // True: current opener can continue. False: GetManualPullFailure explains cancellation.
        bool RefreshManualPullOpener();
        void ReportManualPullSpellFailure(std::string const& spell, Unit* target, SpellCastResult result, int area,
            char const* waitReason = nullptr);
        void ReportManualPullFailure(char const* reason) const;
        void SetManualPullMovement(uint32 spline) { manualPullSpline = spline; }
        bool IsManualPullMoving() const;
        // Collect the current command's reason for a single reply at the end of the request.
        void BeginFeedback(Player* requester, Unit* target);
        void ClearFeedback();
        std::string TakeFeedback();
        void ReportStatus(std::string const& text);
        void ReportPreparationWait(Unit* target, char const* reason, std::string const& member = "");
        // Diagnostic slots are per strategy/bot; no target pointers or unbounded maps.
        enum PullTracePhase { TRACE_REQUEST, TRACE_STARTED, TRACE_START_ACTION, TRACE_POSSIBLE,
            TRACE_EXECUTE, TRACE_ACTION, TRACE_FALLBACK, TRACE_EXIT, TRACE_FALLBACK_POSSIBLE, TRACE_COUNT };
        void TracePull(PullTracePhase phase, Unit* target, int result = -1, int detail = -1,
            int resetTime = -1, bool pendingBefore = false, time_t startBefore = 0);
        ReactStates GetPetReactState() const { return petReactState; }
        bool HasSavedPetReactState() const { return petReactStateSaved; }
        void SetPetReactState(ReactStates reactState) { petReactState = reactState; petReactStateSaved = true; }

    private:
        void SetTarget(Unit* target);

        void InitCombatTriggers(std::list<TriggerNode*>& triggers) override;
        void InitNonCombatTriggers(std::list<TriggerNode*>& triggers) override;
        void InitCombatMultipliers(std::list<Multiplier*>& multipliers) override;
        void InitNonCombatMultipliers(std::list<Multiplier*>& multipliers) override;

    private:
        std::string pullActionName; //shoot
        std::string preActionName;
        bool pendingToStart;
        time_t pullStartTime;
        ReactStates petReactState;
        bool petReactStateSaved;
        struct PullTraceSlot { uint32 at = 0; uint64 target = 0; int state = 0; };
        PullTraceSlot pullTrace[TRACE_COUNT];
        ObjectGuid feedbackRequester;
        ObjectGuid feedbackTarget;
        std::string feedbackText;
        ObjectGuid manualPullTarget;
        time_t manualPullAt = 0;
        ObjectGuid manualPullRequester;
        bool acceptedPlayerPull = false;
        uint64 playerPullCommandId = 0;
        bool playerPullback = false;
        bool playerPullbackReturning = false;
        uint32 playerPullbackMap = 0, playerPullbackInstance = 0;
        PullbackTrail<pullback::Point> playerPullbackTrail;
        uint32 manualPullSpline = 0;
        uint32 manualPullDiagnosticAt = 0, manualPullNoticeAt = 0;
        OpeningMode openingMode = OpeningMode::Automatic;
        std::string openingSpell;
        ObjectGuid openingSpellTarget;
    };

    class PullMultiplier : public Multiplier
    {
    public:
        PullMultiplier(PlayerbotAI* ai) : Multiplier(ai, "pull") {}

    public:
        float GetValue(Action* action) override;
    };

    // [dead-rule 2026-10-19] PossibleAdsStrategy（注册名 "ads"）已删除：
    //   它绑的触发器 "possible ads" 在全模块**从未注册**（只有这一处引用），
    //   所以这条 flee with pet 永远不执行；而 "flee from adds" 策略已经用
    //   现成的 "has nearest adds" 做同样的事。留着只会误导调参。
    //   —— 由 _agent_tmp/extract_strategy_inventory.ps1 自动发现。

    class PullBackStrategy : public Strategy
    {
    public:
        PullBackStrategy(PlayerbotAI* ai) : Strategy(ai) {}
        std::string getName() override { return "pull back"; }

        void InitCombatTriggers(std::list<TriggerNode*>& triggers) override;
        void InitNonCombatTriggers(std::list<TriggerNode*>& triggers) override;
    };
}
