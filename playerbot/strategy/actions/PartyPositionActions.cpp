#include "playerbot/GruulStrategy.h"
#include "playerbot/playerbot.h"
#include "PartyPositionActions.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/EncounterSpread.h"
#include "playerbot/EncounterPositioning.h"
#include "playerbot/BotMovement.h"
#include "Movement/MoveSpline.h"

using namespace ai;

namespace
{
    void TraceMurmurMove(Player* bot, char const* reason)
    {
        using namespace encounterposition::mechanics;
        if (!bot || bot->GetMapId() != 555 || !MurmurActive(bot)) return;
        std::lock_guard<std::mutex> lock(Mutex());
        auto it = States().find(bot->GetGUIDLow());
        if (it == States().end()) return;
        uint32 const now = WorldTimer::getMSTime();
        if (it->second.moveAt && WorldTimer::getMSTimeDiff(it->second.moveAt, now) < 2000) return;
        it->second.moveAt = now ? now : 1;
        sLog.outError("[MURMUR-MOVE] guid=%u inst=%u result=%s moving=%u casting=%u x=%.3f y=%.3f z=%.3f",
            bot->GetGUIDLow(), bot->GetInstanceId(), reason, uint32(bot->IsMoving()),
            uint32(bot->IsNonMeleeSpellCasted(false, false, true)),
            bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
    }
}

bool MoveToPartySlotAction::isPossible()
{
    if(gruul::OwnsPosition(bot))return false;
    partypos::Slot slot;
    char const* reason = nullptr;
    if (!partypos::SlotFor(bot, slot, &reason))
    { TraceMurmurMove(bot, reason ? reason : "no-slot"); return false; }
    // 座位：到达容差/读条门/坦克步进都在 ExecuteSeatMove() 内判定（原 Spread 语义）。
    if (reason && std::strcmp(reason, "seats") == 0) return true;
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
                || bot->GetDistance(slot.x, slot.y, slot.z, DIST_CALC_NONE) > 0.25f * 0.25f;
        float const tolerance = ai::shareddamage::GetChoice(bot, shared)
            ? ai::shareddamage::ArrivalTolerance(bot) : akilzon::GauntletPositionActive(bot)
                ? ai::botmove::MoveOptions{}.tolerance : 0.5f;
        return bot->GetDistance(slot.x, slot.y, slot.z, DIST_CALC_NONE) > tolerance * tolerance;
    }
    if ((partypos::TankWallAssigned(bot) || partypos::TacticalSpreadAssigned(bot))
        && bot->IsNonMeleeSpellCasted(false, false, true) && !encounterposition::SlotMayInterruptCast(ai))
        return false;
    return ((partypos::TankWallAssigned(bot) || partypos::TacticalSpreadAssigned(bot))
            ? std::sqrt(bot->GetDistance(slot.x, slot.y, slot.z, DIST_CALC_NONE)) > 0.25f
            : bot->GetDistance(slot.x, slot.y, slot.z) > 0.5f);
}

bool MoveToPartySlotAction::Execute(Event& event)
{
    positionReserved = false;
    if (bot->HasAura(29768)) return false;
    using namespace encounterposition::mechanics;
    auto const fight = FindZulAmanFight(bot);
    bool const akilzon = fight.boss && fight.boss->GetEntry() == NPC_AKILZON;
    Player* stormTarget = akilzon ? AkilzonStormTarget(fight.boss) : nullptr;
    bool const storm = stormTarget || (akilzon && fight.instance->HasAkilzonRain());
    bool const murmur = bot->GetMapId() == 555 && MurmurActive(bot);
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
        if (murmur) TraceMurmurMove(bot, reason);
        if (storm && traceStorm)
            sLog.outError("[AKILZON-STACK] inst=%u tick=%u bot=%u target=%u result=%s x=%.3f y=%.3f",
                bot->GetInstanceId(), WorldTimer::getMSTime(), bot->GetGUIDLow(),
                stormTarget ? stormTarget->GetGUIDLow() : 0, reason, bot->GetPositionX(), bot->GetPositionY());
    };
    char const* reason = nullptr;
    if (storm && !ZulAmanSlot(bot, fight, slot, traceStorm ? &reason : nullptr))
    {
        if (reason) trace(reason);
        return false;
    }
    if (!storm && !partypos::SlotFor(bot, slot, &reason))
    {
        TraceMurmurMove(bot, reason ? reason : "no-slot");
        return false;
    }

    bool const seats = reason && std::strcmp(reason, "seats") == 0;
    // [2026-12-10 站长口径] **boss 策略规定的跑位就是 boss 策略移动**：座位由战斗方案（
    //   EncounterSpreadRules 的 PositionRules/座位表）指定，统一用 BossMechanic 所有权，
    //   不再被跟随/阵型/仇恨等待等更低优先级意图挡住。
    bool const gauntletTravel = akilzon::GauntletRideOf(bot) == akilzon::GauntletRide::Riding;
    MovementOwner const owner = storm || seats || gauntletTravel ? MovementOwner::BossMechanic
        : partypos::MechanicOwnsPosition(bot) ? encounterposition::MechanicMovementOwner(bot) : MovementOwner::Formation;
    MotionMaster::MovementScope movementOwner(*bot->GetMotionMaster(), owner);
    if (!bot->GetMotionMaster()->ReserveBotMovement(owner))
    {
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
        if ((destination - G3D::Vector3(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ())).squaredLength() <= 0.0625f)
        { bot->GetMotionMaster()->HoldBotPosition(owner); return false; }
        if (!bot->movespline->Finalized() && (bot->movespline->FinalDestination() - destination).squaredLength() <= 0.0625f) return true;
        Movement::PointsArray path;
        float cost = 0.0f;
        ai::spread::Point goal;
        goal.x = slot.x; goal.y = slot.y; goal.z = slot.z;
        if (!ai::spread::Route(bot, goal, path, cost, 0.25f)) return false;
        auto const hostiles = partypos::ScanHostiles(bot, 80.0f);
        if (!partypos::SafeFromIdleHostiles(bot, path.back().x, path.back().y, hostiles)) return false;
        bot->GetMotionMaster()->MovePath(path, FORCED_MOVEMENT_RUN, false, false);
        if (!bot->movespline->Finalized() && encounterposition::SlotMayInterruptCast(ai))
            encounterposition::InterruptSlotCast(ai, bot);
        return !bot->movespline->Finalized();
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
        partypos::Slot advance;
        bool const movementOnly = akilzon::GauntletAdvanceSlot(bot, advance)
            && std::abs(slot.x - advance.x) < 0.01f && std::abs(slot.y - advance.y) < 0.01f
            && std::abs(slot.z - advance.z) < 0.01f;
        bool const rallying = akilzon::GauntletRideOf(bot) == akilzon::GauntletRide::Riding;
        bool const rallyingOnFoot = rallying && !bot->IsMounted();
        partypos::MechanicInterruptFn mayCast = partypos::MechanicInterruptProvider();
        bool const interruptCast = storm || (!rallyingOnFoot
            && ((mayCast && mayCast(bot)) || encounterposition::SlotMayInterruptCast(ai)));
        if (!interruptCast && bot->IsNonMeleeSpellCasted(false, false, true)) return false;
        ai::shareddamage::Choice shared;
        float const tolerance = storm ? AkilzonStormArrival : ai::shareddamage::GetChoice(bot, shared)
            ? ai::shareddamage::ArrivalTolerance(bot) : akilzon::GauntletPositionActive(bot)
                ? ai::botmove::MoveOptions{}.tolerance : 0.5f;
        float const distanceSq = bot->GetDistance(slot.x, slot.y, storm ? bot->GetPositionZ() : slot.z, DIST_CALC_NONE);
        if (distanceSq <= tolerance * tolerance)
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
        if (rallying || akilzon::GauntletRangedPosition(bot))
        {
            auto const enemies = akilzon::GauntletEnemies(bot);
            bool const pursued = std::any_of(enemies.begin(), enemies.end(),
                [&](Unit* enemy) { return enemy->GetVictim() == bot; });
            if (rallying || !pursued)
            {
                std::vector<pullback::Point> checked;
                if (!akilzon::GauntletRouteAllowed(bot, slot, &checked)) return false;
                if (rallying && !bot->movespline->Finalized() && !checked.empty())
                {
                    auto const& end = checked.back();
                    G3D::Vector3 const routeEnd(end.x, end.y, end.z);
                    if ((bot->movespline->FinalDestination() - routeEnd).squaredLength() <= tolerance * tolerance)
                        return !rallyingOnFoot;
                }
                G3D::Vector3 const destination(slot.x, slot.y, slot.z);
                if (!bot->movespline->Finalized()
                    && (bot->movespline->FinalDestination() - destination).squaredLength() <= tolerance * tolerance)
                    return !rallyingOnFoot;
                Movement::PointsArray path;
                for (auto const& point : checked) path.emplace_back(point.x, point.y, point.z);
                if (rallying)
                {
                    // GauntletRouteAllowed already admitted this navmesh route.
                    if (!botmove::ExecutePath(bot, path, botmove::PathOptions{})) return false;
                }
                else
                    bot->GetMotionMaster()->MovePath(path, FORCED_MOVEMENT_RUN, false, false);
                if (!bot->movespline->Finalized() && interruptCast) encounterposition::InterruptSlotCast(ai, bot);
                return !rallyingOnFoot && !bot->movespline->Finalized();
            }
        }
        G3D::Vector3 const destination(slot.x,slot.y,slot.z);
        // Murmur revalidates its combined evacuation constraints below.
        if (!murmur && !bot->movespline->Finalized()
            && (bot->movespline->FinalDestination()-destination).squaredLength() <= tolerance * tolerance)
        {
            if (zuljin::Eagle(bot))
            {
                Movement::PointsArray remaining{{bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()}};
                for (int32 i = bot->movespline->_currentSplineIdx() + 1; i <= bot->movespline->_Spline().last(); ++i)
                    remaining.push_back(bot->movespline->_Spline().getPoint(i));
                if (zuljin::EagleReturnSafe(bot, remaining)) return true;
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
            (murmur || (storm && traceStorm) || sampleSlot) ? &result : nullptr,
            storm ? ai::spread::RouteEnd::Advance : ai::spread::RouteEnd::Exact);
        if (!result || std::strcmp(result, "continuing") != 0)
            trace(result ? result : moved ? "launched" : "route");
        if (moved && interruptCast) encounterposition::InterruptSlotCast(ai, bot);
        return moved;
    }
    else if (bot->GetDistance(slot.x, slot.y, slot.z) <= 0.5f)
        return false;

    // Check encounter hazards and idle aggro along the actual navmesh route.
    ai::spread::Point goal;
    goal.x = slot.x; goal.y = slot.y; goal.z = slot.z;
    Movement::PointsArray path;
    float cost = 0.0f;
    if (!ai::spread::Route(bot, goal, path, cost, 0.5f)) return false;
    std::list<Unit*> hostiles = partypos::ScanHostiles(bot, 40.0f);
    if (!castavoid::RemainingPathSafe(bot, path, nullptr, &hostiles)) return false;
    bot->GetMotionMaster()->MovePath(path, FORCED_MOVEMENT_RUN, false, false);
    return !bot->movespline->Finalized();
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
