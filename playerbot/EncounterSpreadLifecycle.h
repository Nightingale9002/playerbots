#pragma once
#include <cstdint>

// Request-scoped identity and latching for encounter spread plans.
//
// Pure state: no game, database, pathfinding or logging types, so the semantics
// below are unit-testable offline. EncounterSpread.h owns the world-facing
// wrapper (BeginPull / ResetPlan / Slot).
//
// A solved plan is frozen for the rest of its pull: damage, position, LOS, boss
// movement or a configuration refresh never ask for another solve. A failed
// solve is retried on the same pull, at most once per PlanRetryMs, with the same
// candidate budget and the rejected-route pruning accumulated for that scope.
// The preparation timer may extend its request token while the pull stays
// pending; the token is diagnostic only and never splits a pull or bypasses the
// failure throttle.
namespace ai { namespace spread {
    struct PlanScope
    {
        uint32_t map = 0;
        uint32_t instance = 0;
        uint64_t boss = 0;
        uint32_t request = 0;
        bool SamePull(PlanScope const& other) const
        {
            return map == other.map && instance == other.instance && boss == other.boss;
        }
    };
    struct PlanGate
    {
        PlanScope scope;
        bool latched = false; // a pull owns this plan; it must never replan itself
        bool built = false;   // a solve attempt for this scope completed
        // [2026-12-10 站长口径] 座位解出来了、但有人拿不到路线：这不是"解完"，
        //   要按节流重算，等成员走进可达位置后补上路线（圣女实测 8/8 route 失败后冻结）。
        bool routesIncomplete = false;
    };
    // Original spread-plan solve throttle: a failed plan is not retried faster
    // than this. Retrying never raises the profile's search budget.
    constexpr uint32_t PlanRetryMs = 2000;
    enum class PlanStep
    {
        Build,  // no plan for this identity yet (or none at all): solve now
        Retry,  // same scope, previous solve failed, throttle elapsed: solve again
        Wait,   // same scope, previous solve failed, throttle still open
        Frozen  // same scope, solved: never solve this pull again
    };
    // Pure retry decision shared by BeginPull() and Slot().
    //
    // sameScope is the pull identity check: map, instance and boss GUID. A
    // preparation request-token change, a configuration refresh, a moved anchor
    // or a changed party are not new scopes. solved reports whether the last
    // attempt produced Status::Solved; builtAt is when that attempt finished.
    // Other profiles retry a failed plan after PlanRetryMs. An explicit
    // singleAttempt policy keeps a failed result until a new pull/reset.
    inline PlanStep NextStep(PlanGate const& gate, bool sameScope, bool solved,
        uint32_t builtAt, uint32_t now,bool singleAttempt=false,bool routesIncomplete=false)
    {
        // Seats solved but routes missing: retry on the same 2000 ms throttle even
        // for singleAttempt slotFirst plans (their geometry is frozen, routes are not).
        if (routesIncomplete && gate.built && uint32_t(now - builtAt) >= PlanRetryMs)
            return PlanStep::Retry;
        if (!sameScope) return PlanStep::Build;
        if (solved && !routesIncomplete) return PlanStep::Frozen;
        if (!gate.built) return PlanStep::Build;
        if (singleAttempt && !routesIncomplete) return PlanStep::Wait;
        return uint32_t(now - builtAt) >= PlanRetryMs ? PlanStep::Retry : PlanStep::Wait;
    }
    // How a cached plan relates to the current world context. Pure so the ownership
    // boundary is testable without a Map/Unit; EncounterSpread.h feeds it the live
    // flags and only then touches the plan.
    enum class PlanOwner
    {
        None,   // no cached plan owns this group: normal world lookup
        Adopt,  // the pull's owner is live: execute its saved profile/slots
        Hold,   // owner alive but not engaged yet: keep the plan, never clear it
        Reset   // the pull is over (left map/instance, owner gone or dead)
    };
    struct PlanOwnerDecision
    {
        PlanOwner owner = PlanOwner::None;
        bool snapshot = false; // true: adopt the solved profile, not the current config
    };
    // A successful plan is frozen for its scope no matter who built it. A plan
    // created by BeginPull() is latched; a plan Slot() built for a normal pull is
    // not, yet it is exactly as final once solved. Without this, a configuration
    // refresh could change arrivalTolerance/moveMask while a frozen solution is
    // already executing. An unfinished plan may follow the current configuration
    // on retry. A live owner that has not been engaged yet is a preparation
    // window, not the end of a pull: the caller must keep the plan.
    inline PlanOwnerDecision PlanOwnerUse(PlanGate const& gate, bool solved, bool live,
        bool ownerAlive, bool engaged)
    {
        PlanOwnerDecision decision;
        if (!gate.scope.boss) return decision;
        if (!live || !ownerAlive) { decision.owner = PlanOwner::Reset; return decision; }
        bool const frozen = gate.latched || (gate.built && solved);
        if (!frozen) return decision;
        if (!engaged) { decision.owner = PlanOwner::Hold; return decision; }
        decision.owner = PlanOwner::Adopt;
        decision.snapshot = gate.built && solved;
        return decision;
    }
    inline void MarkBuilt(PlanGate& gate) { gate.built = true; }
    inline void ResetGate(PlanGate& gate) { gate = PlanGate(); }
} }
