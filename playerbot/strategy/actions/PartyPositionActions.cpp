#include "playerbot/EncounterCombat.h"
#include "playerbot/playerbot.h"
#include "PartyPositionActions.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/EncounterSpread.h"
#include "playerbot/EncounterPositioning.h"
#include "playerbot/SharedDamagePositioning.h"
#include "playerbot/TankCarryMovement.h"
#include "playerbot/BotMovement.h"
#include "Movement/MoveSpline.h"

using namespace ai;

namespace ai::eleaudit
{
    bool Point(Player* bot, char const* source, float x, float y, float z, float tolerance, char const* phase);
}

namespace
{
    float SlotArrivalTolerance(Player* bot)
    {
        // Use ordinary point tolerance for spread slots. Tank wall alignment
        // keeps its tighter horizontal tolerance.
        return partypos::TankWallAssigned(bot) ? 0.25f : 0.5f;
    }
}

bool MoveToPartySlotAction::isPossible()
{
    if(encountercombat::OwnsPosition(bot))return false;
    partypos::Slot slot;
    char const* reason = nullptr;
    if (!partypos::SlotFor(bot, slot, &reason))
    { encounterposition::mechanics::TraceMurmurMove(bot, reason ? reason : "no-slot"); return false; }
    // 座位：到达容差/读条门/坦克步进都在 ExecuteSeatMove() 内判定（原 Spread 语义）。
    if (reason && std::strcmp(reason, "seats") == 0) return true;
    auto pending = [&](float tolerance)
    {
        if (!partypos::ReachedPoint2d(bot, slot.x, slot.y, tolerance)) return true;
        eleaudit::Point(bot, "slot-check", slot.x, slot.y, slot.z, tolerance, "arrived");
        return false;
    };
    partypos::MechanicActiveFn active = partypos::MechanicActiveProvider();
    if (active && active(bot))
    {
        // Combat slots take precedence over ordinary casts; urgent mechanics
        // retain their existing permission to preempt emergency support.
        partypos::MechanicInterruptFn mayCast = partypos::MechanicInterruptProvider();
        if (!(mayCast && mayCast(bot)) && !encounterposition::SlotMayInterruptCast(ai)
            && bot->IsNonMeleeSpellCasted(false, false, true))
            return false;
        ai::shareddamage::Choice shared;
        encounterposition::FixedBossPoint fixed;
        if (encounterposition::MechanicFixedBossPoint(bot, slot, fixed))
            return encounterposition::FixedBossPointPending(fixed)
                || pending(0.25f);
        float const tolerance = ai::shareddamage::GetChoice(bot, shared)
            ? ai::shareddamage::ArrivalTolerance(bot) : encounterposition::AdvanceActive(bot)
                ? ai::botmove::MoveOptions{}.tolerance : 0.5f;
        return pending(tolerance);
    }
    if ((partypos::TankWallAssigned(bot) || partypos::TacticalSpreadAssigned(bot))
        && bot->IsNonMeleeSpellCasted(false, false, true) && !encounterposition::SlotMayInterruptCast(ai))
        return false;
    return pending(SlotArrivalTolerance(bot));
}

bool MoveToPartySlotAction::Execute(Event& event)
{
    positionReserved = false;
    using namespace encounterposition::mechanics;
    if (SlotMovementHeld(bot)) return false;
    SlotContext const context(bot);
    bool const storm = context.storm;
    Player* stormTarget = context.stormTarget;
    bool const murmur = context.murmur;
    static bool const traceStorm = std::getenv("BOT_AKILZON_STORM_TRACE") != nullptr;
    static bool const traceSlots = std::getenv("BOT_KARA_AUDIT") != nullptr;
    static thread_local std::map<uint32, uint32> slotTraceAt;
    uint32 const tick = WorldTimer::getMSTime();
    bool const sampleSlot = traceSlots && (!slotTraceAt[bot->GetGUIDLow()]
        || WorldTimer::getMSTimeDiff(slotTraceAt[bot->GetGUIDLow()], tick) >= 2000);
    partypos::Slot slot{};
    auto trace = [&](char const* reason)
    {
        if (sampleSlot)
        {
            slotTraceAt[bot->GetGUIDLow()] = tick ? tick : 1;
            sLog.outError("[PARTY-SLOT-MOVE] map=%u inst=%u tick=%u guid=%u result=%s from=%.3f,%.3f,%.3f goal=%.3f,%.3f,%.3f moving=%u casting=%u",
                bot->GetMapId(), bot->GetInstanceId(), tick, bot->GetGUIDLow(), reason,
                bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), slot.x, slot.y, slot.z,
                uint32(bot->IsMoving()), uint32(bot->IsNonMeleeSpellCasted(false, false, true)));
        }
        if (murmur) encounterposition::mechanics::TraceMurmurMove(bot, reason);
        if (storm && traceStorm)
            sLog.outError("[AKILZON-STACK] inst=%u tick=%u bot=%u target=%u result=%s x=%.3f y=%.3f",
                bot->GetInstanceId(), WorldTimer::getMSTime(), bot->GetGUIDLow(),
                stormTarget ? stormTarget->GetGUIDLow() : 0, reason, bot->GetPositionX(), bot->GetPositionY());
    };
    char const* reason = nullptr;
    if (storm && !context.StormSlot(bot, slot, traceStorm ? &reason : nullptr))
    {
        if (reason) trace(reason);
        return false;
    }
    if (!storm && !partypos::SlotFor(bot, slot, &reason))
    {
        encounterposition::mechanics::TraceMurmurMove(bot, reason ? reason : "no-slot");
        return false;
    }

    bool const seats = reason && std::strcmp(reason, "seats") == 0;
    // [2026-12-10 站长口径] **boss 策略规定的跑位就是 boss 策略移动**：座位由战斗方案（
    //   EncounterSpreadRules 的 PositionRules/座位表）指定，统一用 BossMechanic 所有权，
    //   不再被跟随/阵型/仇恨等待等更低优先级意图挡住。
    bool const gauntletTravel = encountercombat::gauntlet::Travel(bot) == encountercombat::gauntlet::Ride::Riding;
    MovementOwner const owner = storm || seats || gauntletTravel ? MovementOwner::BossMechanic
        : partypos::MechanicOwnsPosition(bot) ? encounterposition::MechanicMovementOwner(bot) : MovementOwner::Formation;
    MotionMaster::MovementScope movementOwner(*bot->GetMotionMaster(), owner);
    if (!bot->GetMotionMaster()->ReserveBotMovement(owner))
    {
        eleaudit::Point(bot, "slot", slot.x, slot.y, slot.z, -1.0f, "reserve-denied");
        trace("reserve");
        return false;
    }
    positionReserved = true;

    // 座位：单一执行入口，语义与旧 EncounterPositioning::Spread() 逐条一致
    // （到达容差/读条门/PreparedRoute/坦克步进/Route/MoveAllowed/[SPREAD-MOVE]）。
    if (seats)
        return encounterposition::ExecuteSeatMove(ai, bot, owner);

    partypos::MechanicActiveFn active = partypos::MechanicActiveProvider();
    bool const mechanic = storm || (active && active(bot));
    if (!mechanic && (partypos::TankWallAssigned(bot) || partypos::TacticalSpreadAssigned(bot)))
    {
        if (bot->IsNonMeleeSpellCasted(false, false, true) && !encounterposition::SlotMayInterruptCast(ai)) return false;
        if (!ai->CanMove() || bot->hasUnitState(UNIT_STAT_PROPELLED) || bot->movespline->IsFalling() || ai->IsJumping()) return false;
        G3D::Vector3 const destination(slot.x, slot.y, slot.z);
        float const arrival = SlotArrivalTolerance(bot);
        eleaudit::Point(bot, "spread", slot.x, slot.y, slot.z, arrival, "request");
        if (partypos::ReachedPoint2d(bot, slot.x, slot.y, arrival))
        { bot->GetMotionMaster()->HoldBotPosition(owner); return false; }
        if (!bot->movespline->Finalized() && (bot->movespline->FinalDestination() - destination).squaredLength() <= 0.0625f) return true;
        Movement::PointsArray path;
        float cost = 0.0f;
        ai::spread::Point goal;
        goal.x = slot.x; goal.y = slot.y; goal.z = slot.z;
        if (!ai::spread::Route(bot, goal, path, cost, 0.25f)) return false;
        auto const hostiles = partypos::ScanHostiles(bot, 80.0f);
        if (!partypos::SafeFromIdleHostiles(bot, path.back().x, path.back().y, hostiles)) return false;
        if (!encounterposition::ExecuteSlotRoute(bot, path, SlotArrivalTolerance(bot), Movement::PathOrigin::Navmesh))
            return false;
        if (encounterposition::SlotMayInterruptCast(ai)) encounterposition::InterruptSlotCast(ai, bot);
        return true;
    }

    // 已到安全点（对机制槽位用 3D 中心距；其它保持原 bounding-radius 口径）。
    if (mechanic)
    {
        encounterposition::FixedBossPoint fixed;
        if (!storm && encounterposition::MechanicFixedBossPoint(bot, slot, fixed))
        {
            // The movement reservation protects this slot while the tank keeps
            // its threat rotation, including the next carry step's admission.
            // Per-thread throttles: map updates run on several threads, so a
            // shared map keyed by guid would be a data race.
            static thread_local std::map<uint32, uint32> moveAt, logAt;
            encounterposition::DriveBossToPoint(ai, bot, fixed, owner,
                moveAt[bot->GetGUIDLow()], logAt[bot->GetGUIDLow()]);
            return false;
        }
        // Collection must keep its threat rotation while the movement lease
        // prevents ordinary chase from replacing the planned gauntlet route.
        bool const movementOnly = encounterposition::IsAdvanceSlot(bot, slot);
        bool const rallying = encountercombat::gauntlet::Travel(bot) == encountercombat::gauntlet::Ride::Riding;
        bool const rallyingOnFoot = rallying && !bot->IsMounted();
        partypos::MechanicInterruptFn mayCast = partypos::MechanicInterruptProvider();
        bool const interruptCast = storm || (!rallyingOnFoot
            && ((mayCast && mayCast(bot)) || encounterposition::SlotMayInterruptCast(ai)));
        if (!interruptCast && bot->IsNonMeleeSpellCasted(false, false, true)) return false;
        ai::shareddamage::Choice shared;
        float const tolerance = storm ? context.StormArrival : ai::shareddamage::GetChoice(bot, shared)
            ? ai::shareddamage::ArrivalTolerance(bot) : encounterposition::AdvanceActive(bot)
                ? ai::botmove::MoveOptions{}.tolerance : 0.5f;
        bool const auditSlot = eleaudit::Point(bot, "mechanic", slot.x, slot.y, slot.z, tolerance, "request");
        if (partypos::ReachedPoint2d(bot, slot.x, slot.y, tolerance))
        { bot->GetMotionMaster()->HoldBotPosition(owner); return false; }
        if (!ai->CanMove())
        {
            trace("controlled");
            return false;
        }
        if (movementOnly && !rallying)
        {
            // Reuse manual pullback: an admitted short path, native facing
            // while carrying melee enemies, and no consumption of the cast tick.
            if (bot->IsNonMeleeSpellCasted(false, false, true)
                || bot->movespline->IsFalling() || ai->IsJumping()) return false;
            if (!bot->movespline->Finalized() && bot->GetMotionMaster()->OwnsBotMovement(owner)) return false;
            std::vector<pullback::Point> path;
            if (!pullback::MoveAllowed(bot, slot.x, slot.y, slot.z, &path)) return false;
            path = tankcarry::ShortPrefix(path);
            if (!pullback::PathAllowed(bot, path)) return false;
            pullback::MoveFacingEnemy(bot, path, bot->GetVictim(), true, Movement::PathOrigin::Navmesh, false);
            return false;
        }
        Movement::PointsArray path;
        auto const route = encounterposition::PlanAdvance(bot, slot, rallying, path);
        if (route == encounterposition::SlotRoute::Blocked) return false;
        if (route == encounterposition::SlotRoute::Ready)
        {
            if (rallying && !bot->movespline->Finalized() && !path.empty())
            {
                auto const& routeEnd = path.back();
                if ((bot->movespline->FinalDestination() - routeEnd).squaredLength() <= tolerance * tolerance)
                    return !rallyingOnFoot;
            }
            G3D::Vector3 const destination(slot.x, slot.y, slot.z);
            if (!bot->movespline->Finalized()
                && (bot->movespline->FinalDestination() - destination).squaredLength() <= tolerance * tolerance)
                return !rallyingOnFoot;
            if (!encounterposition::ExecuteSlotRoute(bot, path, tolerance,
                rallying ? Movement::PathOrigin::Navmesh : Movement::PathOrigin::Unverified))
                return false;
            if (!bot->movespline->Finalized() && interruptCast) encounterposition::InterruptSlotCast(ai, bot);
            return !rallyingOnFoot && !bot->movespline->Finalized();
        }
        G3D::Vector3 const destination(slot.x,slot.y,slot.z);
        // Murmur revalidates its combined evacuation constraints below.
        if (!murmur && !bot->movespline->Finalized()
            && (bot->movespline->FinalDestination()-destination).squaredLength() <= tolerance * tolerance)
        {
            auto const remaining = encounterposition::CheckReturn(bot);
            if (remaining == encounterposition::SlotRoute::Ready) return true;
            if (remaining == encounterposition::SlotRoute::Blocked)
            {
                bot->GetMotionMaster()->StopOwnedBotMovement(owner);
                trace("zuljin-vortex-route");
                return false;
            }
            if (!ai::shareddamage::GetChoice(bot, shared)) return true;
            auto const hostiles = partypos::ScanHostiles(bot, 80.0f);
            if (ai::shareddamage::RouteSafe(bot, hostiles)) return true;
            bot->GetMotionMaster()->StopOwnedBotMovement(owner);
        }
        // Mechanic planners validate mmap routes. Execute the shared route
        // directly instead of sending the point through ordinary travel logic.
        ai::spread::Point goal;
        goal.x=slot.x; goal.y=slot.y; goal.z=slot.z;
        Unit* prince = storm ? nullptr : PrinceTankWallTarget(bot);
        char const* result = nullptr;
        bool const moved = MoveToPoint(bot, goal, prince, tolerance, prince != nullptr,
            (auditSlot || murmur || (storm && traceStorm) || sampleSlot) ? &result : nullptr,
            storm ? ai::spread::RouteEnd::Advance : ai::spread::RouteEnd::Exact);
        if (!result || std::strcmp(result, "continuing") != 0)
            trace(result ? result : moved ? "launched" : "route");
        if (auditSlot)
            eleaudit::Point(bot, "mechanic", slot.x, slot.y, slot.z, tolerance,
                result ? result : moved ? "launched" : "route-denied");
        if (moved && interruptCast) encounterposition::InterruptSlotCast(ai, bot);
        return moved;
    }
    eleaudit::Point(bot, "formation", slot.x, slot.y, slot.z, 0.5f, "request");
    if (partypos::ReachedPoint2d(bot, slot.x, slot.y, 0.5f))
        return false;

    // Check encounter hazards and idle aggro along the actual navmesh route.
    ai::spread::Point goal;
    goal.x = slot.x; goal.y = slot.y; goal.z = slot.z;
    Movement::PointsArray path;
    float cost = 0.0f;
    if (!ai::spread::Route(bot, goal, path, cost, 0.5f)) return false;
    std::list<Unit*> hostiles = partypos::ScanHostiles(bot, 40.0f);
    if (!castavoid::RemainingPathSafe(bot, path, nullptr, &hostiles)) return false;
    return encounterposition::ExecuteSlotRoute(bot, path, 0.5f, Movement::PathOrigin::Navmesh);
}

PartySlotMoveResult MoveToPartySlotAction::ExecuteForFsm(Event& event, bool urgent)
{
    // isPossible() may decline because an assigned slot is already reached or
    // because a useful cast must finish. Its provider's stationary ownership is
    // separate from the receipt of this attempted action.
    positionReserved = false;
    if (!urgent && !isPossible())
        return PartySlotMoveResult::NotOwned;
    bool const holdRotation = Execute(event);
    if (!positionReserved)
        return PartySlotMoveResult::NotOwned;
    return holdRotation ? PartySlotMoveResult::HoldRotation
        : PartySlotMoveResult::ContinueRotation;
}
