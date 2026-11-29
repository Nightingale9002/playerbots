
#include "playerbot/playerbot.h"
#include "KarazhanDungeonActions.h"
#include "playerbot/strategy/generic/KarazhanDungeonStrategies.h"
#include "playerbot/strategy/Action.h"
#include "playerbot/EncounterSpread.h"
#include "playerbot/BigBadWolfKite.h"
#include "Movement/MoveSpline.h"
#include "Movement/MoveSplineInit.h"
#include "playerbot/EncounterPositioning.h"
#include "playerbot/strategy/actions/PartyPositionActions.h"
#include <cmath>
#include <map>
#include <mutex>

using namespace ai;

bool RemoveNetherPortalBuffsFromNetherspiteAction::Execute(Event& event)
{
	NetherspiteFightStrategy* strategy = NetherspiteFightStrategy::Get(ai);
	if (strategy)
	{
		Unit* target = ai->GetUnit(strategy->GetBossGuid());
		if (target && ai->HasAura(30466, target))
			target->RemoveAurasDueToSpell(30466);

		if (target && ai->HasAura(30467, target))
			target->RemoveAurasDueToSpell(30467);

		if (target && ai->HasAura(30468, target))
			target->RemoveAurasDueToSpell(30468);
	}


	return true;
}

bool ShadeOfAranMoveAwayAction::Execute(Event& event)
{
    ai::encounterposition::TickMechanic(ai);
    if (!partypos::MechanicOwnsPosition(bot)) return false;
    MoveToPartySlotAction move(ai);
    return move.isPossible() && move.Execute(event);
}

bool ShadeOfAranFirePhaseStartedAction::Execute(Event&)
{
	ShadeOfAranFightStrategy* aranStrategy = ShadeOfAranFightStrategy::Get(ai);
	if (aranStrategy && aranStrategy->GetPhase() != AranPhase::PHASE_FIRE)
	{
		aranStrategy->SetPhase(AranPhase::PHASE_FIRE);
        // The shared movement lock covers every voluntary movement source and
        // expires with the actual wreaths; a persistent stay strategy cannot.
		if (aranStrategy->GetRangedBot())
		{
			ai->ChangeStrategy("+ranged,-close", BotState::BOT_STATE_COMBAT);
		}
		return true;
	}
	else
		return false;
}

bool ShadeOfAranFrostPhaseStartedAction::Execute(Event&)
{
	ShadeOfAranFightStrategy* aranStrategy = ShadeOfAranFightStrategy::Get(ai);
	if (aranStrategy && aranStrategy->GetPhase() != AranPhase::PHASE_FROST)
	{
		aranStrategy->SetPhase(AranPhase::PHASE_FROST);
		ai->Reset();
		ai->ChangeStrategy("-stay", BotState::BOT_STATE_COMBAT);
		if (aranStrategy->GetRangedBot())
		{
			ai->ChangeStrategy("-ranged,+close", BotState::BOT_STATE_COMBAT);
		}
		return true;
	}
	else
		return false;
}

bool ShadeOfAranArcanePhaseStartedAction::Execute(Event&)
{
	ShadeOfAranFightStrategy* aranStrategy = ShadeOfAranFightStrategy::Get(ai);
	if (aranStrategy && aranStrategy->GetPhase() != AranPhase::PHASE_ARCANE)
	{
		aranStrategy->SetPhase(AranPhase::PHASE_ARCANE);
		ai->Reset();
		ai->ChangeStrategy("-stay", BotState::BOT_STATE_COMBAT);
		if (aranStrategy->GetRangedBot())
		{
			ai->ChangeStrategy("+ranged,-close", BotState::BOT_STATE_COMBAT);
		}
		return true;
	}
	else
		return false;
}

bool ShadeOfAranArcanePhaseEndedAction::Execute(Event&)
{
	ShadeOfAranFightStrategy* aranStrategy = ShadeOfAranFightStrategy::Get(ai);
	if (aranStrategy && aranStrategy->GetPhase() == AranPhase::PHASE_ARCANE)
	{
		aranStrategy->SetPhase(AranPhase::PHASE_NONE);
		ai->Reset();
		ai->ChangeStrategy("-stay", BotState::BOT_STATE_COMBAT);
		if (aranStrategy->GetRangedBot())
		{
			ai->ChangeStrategy("+ranged,-close", BotState::BOT_STATE_COMBAT);
		}
		return true;
	}
	else
		return false;
}

bool ShadeOfAranElementalsAction::Execute(Event&)
{
	ShadeOfAranFightStrategy* aranStrategy = ShadeOfAranFightStrategy::Get(ai);
	if (aranStrategy && !aranStrategy->GetElementals())
	{
		aranStrategy->SetElementals(true);
		ai->Reset();
        SET_AI_VALUE2(float,"range", "flee", 4.0f);
		if (aranStrategy->GetPhase() != AranPhase::PHASE_FIRE)
			ai->ChangeStrategy("-stay", BotState::BOT_STATE_COMBAT);
		if (aranStrategy->GetRangedBot())
		{
			ai->ChangeStrategy("+ranged,-close", BotState::BOT_STATE_COMBAT);
		}
		return true;
	}
	else
		return false;
}

bool NetherspiteInfernalMoveAwayAction::Execute(Event& event)
{
	Unit* target = ai->GetUnit(AI_VALUE(ObjectGuid, "current target"));
	if (target && target->GetEntry() == 15690)
	{
		Unit* tot = target->GetVictim();
		if (tot && tot == bot)
		{
			healersSafe = false;
		}
	}

	return MoveAwayFromCreature::Execute(event);
}

namespace
{
    using ai::bigbadwolfkite::Point;
    struct WolfKiteState
    {
        ObjectGuid wolf;
        uint32 instance = 0;
        uint32 spline = 0;
        uint32 attemptedAt = 0;
        int direction = 0;
    };

    std::mutex& WolfKiteMutex()
    {
        static std::mutex mutex;
        return mutex;
    }

    std::map<uint32, WolfKiteState>& WolfKiteStates()
    {
        static std::map<uint32, WolfKiteState> states;
        return states;
    }

    void ForgetWolfKite(Player* bot)
    {
        WolfKiteState state;
        {
            std::lock_guard<std::mutex> lock(WolfKiteMutex());
            auto& states = WolfKiteStates();
            auto it = states.find(bot->GetGUIDLow());
            if (it == states.end()) return;
            state = it->second;
            states.erase(it);
        }
        // Never stop fear, a new encounter, or another caller's movement.
        auto& motion = *bot->GetMotionMaster();
        MotionMaster::MovementScope owner(motion, MovementOwner::Mechanic);
        if (bot->GetMapId() == 532 && state.instance == bot->GetInstanceId()
            && state.spline && state.spline == bot->movespline->GetId()
            && motion.OwnsBotMovement(MovementOwner::Mechanic) && motion.CanChangeMovement())
            motion.StopOwnedBotMovement(MovementOwner::Mechanic);
    }

    Creature* FindKiteWolf(Player* bot)
    {
        Creature* wolf = nullptr;
        auto& store = bot->GetMap()->GetObjectsStore();
        for (auto it = store.begin<Creature>(); it != store.end<Creature>(); ++it)
        {
            Creature* creature = it->second;
            if (!creature || !creature->IsAlive() || !creature->IsInWorld() || !creature->IsInCombat()
                || creature->GetEntry() != ai::bigbadwolfkite::WOLF_ENTRY) continue;
            if (!wolf || bot->GetDistance(creature) < bot->GetDistance(wolf)) wolf = creature;
        }
        return wolf;
    }

    bool AppendKiteSegment(Player* bot, G3D::Vector3 const& from, G3D::Vector3 const& to,
        Movement::PointsArray& route, bool entering = false)
    {
        PathFinder finder(bot);
        if (!finder.calculate(from, to)
            || !finder.IsPathExecutable() || !finder.IsPathComplete()) return false;
        auto const& path = finder.getPath();
        if (path.size() < 2 || (path.front()-from).length() > 0.5f || (path.back()-to).length() > 0.5f)
            return false;
        // The envelope is convex, so admitting every navigation vertex also
        // admits the complete linear segments, including obstacle detours.
        float outside = ai::bigbadwolfkite::OutsideDistance({from.x,from.y,from.z});
        for (auto const& point : path)
        {
            Point const p{point.x,point.y,point.z};
            if (!ai::bigbadwolfkite::Inside(p))
            {
                // A marked member near a wall may start outside the inset box.
                // Its entry must stay on the stage floor and only move inward.
                float const next = ai::bigbadwolfkite::OutsideDistance(p);
                if (!entering || outside <= 0 || next > outside+0.01f || p.z < 89.5f || p.z > 91.5f)
                    return false;
                outside = next;
            }
            else outside = 0;
        }
        if (!ai::bigbadwolfkite::Inside({path.back().x,path.back().y,path.back().z})) return false;
        if (route.empty()) route.push_back(from);
        for (size_t i = 1; i < path.size(); ++i)
        {
            if (!castavoid::SegmentSafe(bot, route.back(), path[i])) return false;
            if ((route.back()-path[i]).squaredLength() > 0.0f) route.push_back(path[i]);
        }
        return true;
    }

    float KiteLength(Movement::PointsArray const& route)
    {
        float length = 0;
        for (size_t i = 1; i < route.size(); ++i) length += (route[i]-route[i-1]).length();
        return length;
    }
}

bool ai::bigbadwolfkite::Tick(PlayerbotAI* ai)
{
    Player* bot = ai ? ai->GetBot() : nullptr;
    if (!bot || !bot->IsInWorld() || !bot->GetMap()) return false;
    if (bot->GetMapId() != 532 || !bot->IsAlive() || !bot->IsInCombat()
        || !bot->HasAura(MARKED_AURA) || bot->HasCharmer() || bot->IsBeingTeleported())
    {
        ForgetWolfKite(bot);
        return false;
    }
    // Native fear/root/stun owns control. Resume from its actual endpoint.
    if (bot->hasUnitState(UNIT_STAT_CAN_NOT_MOVE | UNIT_STAT_LOST_CONTROL)) return true;
    Creature* wolf = FindKiteWolf(bot);
    if (!wolf)
    {
        ForgetWolfKite(bot);
        return false;
    }
    auto& motion = *bot->GetMotionMaster();
    MotionMaster::MovementScope owner(motion, MovementOwner::Mechanic);
    if (!motion.CanChangeMovement()) return true;
    motion.ReserveBotMovement(MovementOwner::Mechanic);
    uint32 const guid = bot->GetGUIDLow();
    uint32 const now = WorldTimer::getMSTime();
    WolfKiteState state;
    {
        std::lock_guard<std::mutex> lock(WolfKiteMutex());
        state = WolfKiteStates()[guid];
    }
    bool const samePull = state.wolf == wolf->GetObjectGuid() && state.instance == bot->GetInstanceId();
    float const remaining = bot->movespline->Initialized() && bot->movespline->Duration()
        ? bot->movespline->Duration() * (1.0f-bot->movespline->GetElapsedValue()) / 1000.0f : 0;
    if (samePull && KeepRunning(state.spline, bot->movespline->GetId(), bot->movespline->Finalized(), remaining))
        return true;
    // Only failed planning is throttled. A stopped/replaced spline is repaired
    // immediately, even if the last successful launch was less than 500 ms ago.
    if (samePull && state.attemptedAt
        && WorldTimer::getMSTimeDiff(state.attemptedAt, now) < 250) return true;

    if (!bot->movespline->Finalized()) bot->UpdateSplinePosition();
    G3D::Vector3 const origin(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
    float const speed = bot->GetSpeed(MOVE_RUN);
    Movement::PointsArray best;
    Movement::PathOrigin bestOrigin = Movement::PathOrigin::Unverified;
    float bestScore = -std::numeric_limits<float>::infinity();
    int direction = samePull ? state.direction : 0;
    // Find both directions in this tick instead of spending two failed ticks
    // standing still before trying the other direction.
    for (int sign : {1, -1})
    {
        if (direction && direction != sign) continue;
        std::vector<Movement::PointsArray> legs(TrackPoints);
        bool valid = true;
        for (unsigned i = 0; i < TrackPoints; ++i)
        {
            Point const a = TrackPoint(int(i));
            Point const b = TrackPoint(int(i)+sign);
            G3D::Vector3 from(a.x,a.y,a.z), to(b.x,b.y,b.z);
            bot->UpdateGroundPositionZ(from.x,from.y,from.z);
            bot->UpdateGroundPositionZ(to.x,to.y,to.z);
            if (!AppendKiteSegment(bot, from, to, legs[i])) { valid = false; break; }
        }
        if (!valid) continue;
        for (unsigned entry = 0; entry < TrackPoints; ++entry)
        {
            Movement::PointsArray route;
            Movement::PathOrigin routeOrigin = Movement::PathOrigin::Navmesh;
            if (!AppendKiteSegment(bot, origin, legs[entry].front(), route, true)) continue;
            float const entryLength = KiteLength(route);
            float length = entryLength;
            int index = int(entry);
            bool joined = true;
            // Cover the full twenty-second mark plus a two-second margin, independent of the
            // wolf's changing position. No shortened emergency endpoint.
            for (unsigned count = 0; length < speed*PlanSeconds && count < TrackPoints*4; ++count)
            {
                auto const& leg = legs[index];
                // Do not turn the endpoint projection tolerance into a lateral
                // shortcut when joining two independently calculated segments.
                if (std::hypot(route.back().x-leg.front().x, route.back().y-leg.front().y) > 0.01f
                    || !castavoid::SegmentSafe(bot, route.back(), leg[1]))
                { joined = false; break; }
                // A tolerated projection seam changes the next generated segment.
                // Preserve raw-path collision admission for that assembled route.
                if ((route.back()-leg.front()).squaredLength() > 0.0f)
                    routeOrigin = Movement::PathOrigin::Unverified;
                route.insert(route.end(), leg.begin()+1, leg.end());
                length += KiteLength(leg);
                index = (index+sign+int(TrackPoints)) % int(TrackPoints);
            }
            if (!joined) continue;
            std::vector<Point> points;
            for (auto const& p : route) points.push_back({p.x,p.y,p.z});
            float const score = EntryScore(points, {wolf->GetPositionX(),wolf->GetPositionY(),wolf->GetPositionZ()}, speed, entryLength);
            if (score > bestScore)
            {
                bestScore = score;
                best = std::move(route);
                bestOrigin = routeOrigin;
                state.direction = sign;
            }
        }
    }
    if (best.empty())
    {
        sLog.outError("[WOLF-KITE] guid=%u wolf=%u reason=stage-route-blocked dist=%.2f",
            guid, wolf->GetGUIDLow(), bot->GetDistance(wolf));
        // Leave any still-running checked route intact while retrying.
        state.attemptedAt = now ? now : 1;
        state.wolf = wolf->GetObjectGuid();
        state.instance = bot->GetInstanceId();
        if (bot->movespline->Finalized() || state.spline != bot->movespline->GetId()) state.spline = 0;
        std::lock_guard<std::mutex> lock(WolfKiteMutex());
        WolfKiteStates()[guid] = state;
        return true;
    }
    bool const continuing = samePull && state.spline == bot->movespline->GetId()
        && !bot->movespline->Finalized();
    if (!continuing)
    {
        motion.Clear(false, true);
        motion.MoveIdle();
        bot->clearUnitState(UNIT_STAT_CHASE | UNIT_STAT_FOLLOW | UNIT_STAT_CHASE_MOVE | UNIT_STAT_FOLLOW_MOVE);
    }
    bot->InterruptNonMeleeSpells(false);
    Movement::MoveSplineInit movement(*bot);
    movement.MovebyPath(best, bestOrigin, true);
    movement.SetWalk(false);
    if (!movement.Launch()) return true;
    motion.AdoptBotSpline();
    state.wolf = wolf->GetObjectGuid();
    state.instance = bot->GetInstanceId();
    state.spline = bot->movespline->GetId();
    state.attemptedAt = 0;
    {
        std::lock_guard<std::mutex> lock(WolfKiteMutex());
        WolfKiteStates()[guid] = state;
    }
    sLog.outError("[WOLF-KITE] guid=%u wolf=%u reason=%s dist=%.2f dir=%+d points=%u duration=%u",
        guid, wolf->GetGUIDLow(), continuing ? "stage-renew" : "stage-run", bot->GetDistance(wolf),
        state.direction, unsigned(best.size()), bot->movespline->Duration());
    return true;
}

bool BigBadWolfKiteAction::isPossible()
{
    return MovementAction::isPossible();
}

bool BigBadWolfKiteAction::Execute(Event&)
{
    return ai::bigbadwolfkite::Tick(ai);
}
