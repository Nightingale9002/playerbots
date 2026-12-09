
#include "playerbot/playerbot.h"
#include "KarazhanDungeonActions.h"
#include "playerbot/strategy/generic/KarazhanDungeonStrategies.h"
#include "playerbot/strategy/Action.h"
#include "playerbot/EncounterSpread.h"
#include "playerbot/BigBadWolfKite.h"
#include "Movement/MoveSpline.h"
#include "playerbot/BotMovementPrimitives.h"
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
        uint32 loggedAt = 0;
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

    Creature* FindKiteWolf(PlayerbotAI* ai, Player* bot)
    {
        // 用 AI 的 "nearest npcs"（网格空间查询）找狼，不做全地图对象遍历。
        if (!ai || !ai->GetAiObjectContext()) return nullptr;
        std::list<ObjectGuid> guids = ai->GetAiObjectContext()
            ->GetValue<std::list<ObjectGuid>>("nearest npcs")->Get();
        Creature* wolf = nullptr;
        for (ObjectGuid const& guid : guids)
        {
            if (!guid.IsCreature() || guid.GetEntry() != ai::bigbadwolfkite::WOLF_ENTRY) continue;
            Creature* creature = bot->GetMap()->GetCreature(guid);
            if (!creature || !creature->IsAlive() || !creature->IsInWorld() || !creature->IsInCombat()) continue;
            if (!wolf || bot->GetDistance(creature) < bot->GetDistance(wolf)) wolf = creature;
        }
        return wolf;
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
    Creature* wolf = FindKiteWolf(ai, bot);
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
    // [2026-12-09 站长口径] 小红帽的路线就是绕着舞台的圆角矩形：**直接顺着轨道跑**。
    //   不逐段寻路、不做落点/危险区准入 —— 现场每 tick 都算不出路线，被点名的人一步不动。
    int const trackCount = int(TrackPoints);
    Point const here{bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()};
    int nearest = 0;
    float nearestDist = std::numeric_limits<float>::max();
    for (int i = 0; i < trackCount; ++i)
    {
        float const d = Distance(here, TrackPoint(i));
        if (d < nearestDist) { nearestDist = d; nearest = i; }
    }
    Point const wolfPt{wolf->GetPositionX(), wolf->GetPositionY(), wolf->GetPositionZ()};
    auto alongScore = [&](int step)
    {
        float total = 0.0f;
        for (int k = 1; k <= 6; ++k) total += Distance(TrackPoint(nearest + step * k), wolfPt);
        return total;
    };
    int sign = samePull && state.direction ? state.direction : 0;
    if (!sign) sign = alongScore(1) >= alongScore(-1) ? 1 : -1;
    else if (alongScore(-sign) > alongScore(sign) + 6.0f) sign = -sign;
    Movement::PointsArray path;
    for (int k = 1; k <= 8; ++k)
    {
        Point const p = TrackPoint(nearest + sign * k);
        G3D::Vector3 v(p.x, p.y, p.z);
        bot->UpdateGroundPositionZ(v.x, v.y, v.z);
        path.push_back(v);
    }
    bool const continuing = samePull && state.spline == bot->movespline->GetId()
        && !bot->movespline->Finalized();
    bot->InterruptNonMeleeSpells(false);
    botmove::PathOptions options;
    options.origin = Movement::PathOrigin::Unverified;
    char const* failure = nullptr;
    options.failure = &failure;
    if (!botmove::ExecutePath(bot, path, options))
    {
        // One diagnostic line per second when the spline itself is refused.
        uint32 const logAt = state.loggedAt;
        if (!logAt || WorldTimer::getMSTimeDiff(logAt, now) >= 1000)
        {
            state.loggedAt = now ? now : 1;
            sLog.outError("[WOLF-KITE] guid=%u wolf=%u reason=track-launch-failed gate=%s dist=%.2f bot=%.1f,%.1f,%.1f",
                guid, wolf->GetGUIDLow(), failure ? failure : "unknown", bot->GetDistance(wolf),
                bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
        }
        state.attemptedAt = now ? now : 1;
        state.wolf = wolf->GetObjectGuid();
        state.instance = bot->GetInstanceId();
        if (bot->movespline->Finalized() || state.spline != bot->movespline->GetId()) state.spline = 0;
        std::lock_guard<std::mutex> lock(WolfKiteMutex());
        WolfKiteStates()[guid] = state;
        return true;
    }
    state.wolf = wolf->GetObjectGuid();
    state.instance = bot->GetInstanceId();
    state.spline = bot->movespline->GetId();
    state.attemptedAt = 0;
    state.direction = sign;
    {
        std::lock_guard<std::mutex> lock(WolfKiteMutex());
        WolfKiteStates()[guid] = state;
    }
    sLog.outError("[WOLF-KITE] guid=%u wolf=%u reason=%s dist=%.2f dir=%+d from=%d points=%u duration=%u",
        guid, wolf->GetGUIDLow(), continuing ? "stage-renew" : "stage-run", bot->GetDistance(wolf),
        sign, nearest, unsigned(path.size()), bot->movespline->Duration());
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
