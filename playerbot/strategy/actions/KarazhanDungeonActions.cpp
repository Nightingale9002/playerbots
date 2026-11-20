
#include "playerbot/playerbot.h"
#include "KarazhanDungeonActions.h"
#include "playerbot/strategy/generic/KarazhanDungeonStrategies.h"
#include "playerbot/strategy/Action.h"
#include "playerbot/EncounterSpread.h"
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

bool ShadeOfAranFirePhaseStartedAction::Execute(Event& event)
{
	ShadeOfAranFightStrategy* aranStrategy = ShadeOfAranFightStrategy::Get(ai);
	if (aranStrategy && aranStrategy->GetPhase() != AranPhase::PHASE_FIRE)
	{
		aranStrategy->SetPhase(AranPhase::PHASE_FIRE);
		Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
        // The shared movement lock covers every voluntary movement source and
        // expires with the actual wreaths; a persistent stay strategy cannot.
		if (aranStrategy->GetRangedBot())
		{
			ai->ChangeStrategy("+ranged,-close", BotState::BOT_STATE_COMBAT);
		}
		ai->TellPlayerNoFacing(requester,BOT_TEXT("Fire phase"), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
		return true;
	}
	else
		return false;
}

bool ShadeOfAranFrostPhaseStartedAction::Execute(Event& event)
{
	ShadeOfAranFightStrategy* aranStrategy = ShadeOfAranFightStrategy::Get(ai);
	if (aranStrategy && aranStrategy->GetPhase() != AranPhase::PHASE_FROST)
	{
		aranStrategy->SetPhase(AranPhase::PHASE_FROST);
		Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
		ai->Reset();
		ai->ChangeStrategy("-stay", BotState::BOT_STATE_COMBAT);
		if (aranStrategy->GetRangedBot())
		{
			ai->ChangeStrategy("-ranged,+close", BotState::BOT_STATE_COMBAT);
		}
		ai->TellPlayerNoFacing(requester,BOT_TEXT("Blizzard phase"), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
		return true;
	}
	else
		return false;
}

bool ShadeOfAranArcanePhaseStartedAction::Execute(Event& event)
{
	ShadeOfAranFightStrategy* aranStrategy = ShadeOfAranFightStrategy::Get(ai);
	if (aranStrategy && aranStrategy->GetPhase() != AranPhase::PHASE_ARCANE)
	{
		aranStrategy->SetPhase(AranPhase::PHASE_ARCANE);
		Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
		ai->Reset();
		ai->ChangeStrategy("-stay", BotState::BOT_STATE_COMBAT);
		if (aranStrategy->GetRangedBot())
		{
			ai->ChangeStrategy("+ranged,-close", BotState::BOT_STATE_COMBAT);
		}
		ai->TellPlayerNoFacing(requester,BOT_TEXT("Arcane phase"), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
		return true;
	}
	else
		return false;
}

bool ShadeOfAranArcanePhaseEndedAction::Execute(Event& event)
{
	ShadeOfAranFightStrategy* aranStrategy = ShadeOfAranFightStrategy::Get(ai);
	if (aranStrategy && aranStrategy->GetPhase() == AranPhase::PHASE_ARCANE)
	{
		aranStrategy->SetPhase(AranPhase::PHASE_NONE);
		Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
		ai->Reset();
		ai->ChangeStrategy("-stay", BotState::BOT_STATE_COMBAT);
		if (aranStrategy->GetRangedBot())
		{
			ai->ChangeStrategy("+ranged,-close", BotState::BOT_STATE_COMBAT);
		}
		ai->TellPlayerNoFacing(requester,BOT_TEXT("Arcane phase ended"), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
		return true;
	}
	else
		return false;
}

bool ShadeOfAranElementalsAction::Execute(Event& event)
{
	ShadeOfAranFightStrategy* aranStrategy = ShadeOfAranFightStrategy::Get(ai);
	if (aranStrategy && !aranStrategy->GetElementals())
	{
		aranStrategy->SetElementals(true);
		Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
		ai->Reset();
        SET_AI_VALUE2(float,"range", "flee", 4.0f);
		if (aranStrategy->GetPhase() != AranPhase::PHASE_FIRE)
			ai->ChangeStrategy("-stay", BotState::BOT_STATE_COMBAT);
		if (aranStrategy->GetRangedBot())
		{
			ai->ChangeStrategy("+ranged,-close", BotState::BOT_STATE_COMBAT);
		}
		ai->TellPlayerNoFacing(requester,BOT_TEXT("Elementals are out"), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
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
	struct WolfKiteState
	{
		ObjectGuid wolf;
		uint32 repathAt = 0;
		uint32 reverseCooldownUntil = 0;
		unsigned failures = 0;
		int direction = ai::bigbadwolfkite::KITE_ROTATE_DIR;
		bool hasTarget = false;
		ai::spread::Point target;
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

	void ForgetWolfKite(uint32 guid)
	{
		std::lock_guard<std::mutex> lock(WolfKiteMutex());
		WolfKiteStates().erase(guid);
	}

	// The live wolf on the bot's map; a fixated pull always has exactly one.
	Creature* FindKiteWolf(Player* bot)
	{
		if (!bot || !bot->GetMap())
			return nullptr;
		Creature* wolf = nullptr;
		auto& store = bot->GetMap()->GetObjectsStore();
		for (auto it = store.begin<Creature>(); it != store.end<Creature>(); ++it)
		{
			Creature* creature = it->second;
			if (!creature || !creature->IsAlive() || !creature->IsInWorld())
				continue;
			if (creature->GetEntry() != ai::bigbadwolfkite::WOLF_ENTRY)
				continue;
			if (!wolf || bot->GetDistance(creature) < bot->GetDistance(wolf))
				wolf = creature;
		}
		return wolf;
	}

	// One unreachable waypoint event. Two consecutive failures flip the orbit
	// direction; a flip is blocked for 2 s. Returns true when the direction flipped.
	bool NoteKiteFailure(uint32 guid, uint32 now, int& direction)
	{
		std::lock_guard<std::mutex> lock(WolfKiteMutex());
		WolfKiteState& state = WolfKiteStates()[guid];
		state.repathAt = now;
		if (++state.failures < 2)
			return false;
		if (state.reverseCooldownUntil && now < state.reverseCooldownUntil)
			return false;
		state.direction = -state.direction;
		state.failures = 0;
		state.reverseCooldownUntil = now + 2000;
		direction = state.direction;
		return true;
	}
}

bool BigBadWolfKiteAction::isPossible()
{
	return MovementAction::isPossible();
}

bool BigBadWolfKiteAction::Execute(Event& event)
{
	using namespace ai::bigbadwolfkite;

	Player* bot = ai->GetBot();
	if (!bot || !bot->IsInWorld() || !bot->IsAlive() || !bot->GetMap() || !bot->IsInCombat())
		return false;

	uint32 const guid = bot->GetGUIDLow();
	if (!bot->HasAura(MARKED_AURA))
	{
		ForgetWolfKite(guid);
		return false;
	}
	// Fear from Terrifying Howl (or any other loss of control) owns the movement.
	if (bot->hasUnitState(UNIT_STAT_LOST_CONTROL))
		return false;

	Creature* wolf = FindKiteWolf(bot);
	if (!wolf)
	{
		ForgetWolfKite(guid);
		return false;
	}

	uint32 const now = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
	WolfKiteState state;
	{
		std::lock_guard<std::mutex> lock(WolfKiteMutex());
		state = WolfKiteStates()[guid];
		// MoveTo()/MovePath() clear the spline; do not re-issue every tick.
		if (state.repathAt && WorldTimer::getMSTimeDiff(state.repathAt, now) < KITE_REPATH_MS)
			return true;
	}

	int direction = state.direction;
	float const distance = bot->GetDistance(wolf);
	if (!(distance >= 0.0f))
		return true;

	bool const emergency = distance < KITE_EMERGENCY_DIST;
	bool const tooFar = distance > KITE_RADIUS_OUTER + KITE_RADIUS_TOLERANCE;
	float const targetRadius = tooFar ? KITE_RADIUS : KITE_RADIUS_OUTER;
	float const bearing = std::atan2(bot->GetPositionY() - wolf->GetPositionY(),
									 bot->GetPositionX() - wolf->GetPositionX());
	unsigned const samples = emergency ? 1u : KITE_ARC_POINTS;
	float const step = emergency ? 0.0f : KITE_ANGLE_STEP;

	// Arc samples at +1..+KITE_ARC_POINTS angle steps: the polyline between them
	// is the rounded corner, not a straight radial escape.
	Movement::PointsArray arc;
	float targetAngle = bearing;
	bool reachable = true;
	for (unsigned sample = 1; sample <= samples; ++sample)
	{
		targetAngle = bearing + direction * step * float(sample);
		float x = wolf->GetPositionX() + targetRadius * std::cos(targetAngle);
		float y = wolf->GetPositionY() + targetRadius * std::sin(targetAngle);
		// Stage clamp: stay inside the Opera arena around the stage centre so a
		// chase cannot drag the orbit into the audience or behind the backdrop.
		float const awayX = x - KITE_ARENA_CENTER_X;
		float const awayY = y - KITE_ARENA_CENTER_Y;
		float const away = std::hypot(awayX, awayY);
		if (away > KITE_ARENA_RADIUS)
		{
			x = KITE_ARENA_CENTER_X + awayX / away * KITE_ARENA_RADIUS;
			y = KITE_ARENA_CENTER_Y + awayY / away * KITE_ARENA_RADIUS;
		}
		// The stage (z ~90.5) and the hall (z ~92) differ by a step: snap every
		// waypoint to the real floor before validating it.
		float z = wolf->GetPositionZ();
		bot->UpdateGroundPositionZ(x, y, z);
		WorldPosition const point(bot->GetMapId(), x, y, z);
		if (!WorldPosition(bot).canPathTo(point, bot))
		{
			reachable = false;
			break;
		}
		arc.push_back(point.getVector3());
	}

	ai::spread::Point destination;
	char const* failure = "route";
	Movement::PointsArray route;
	float cost = 0;
	if (reachable && !arc.empty())
	{
		destination.x = arc.back().x;
		destination.y = arc.back().y;
		destination.z = arc.back().z;
		if (!ai::spread::Route(bot, destination, route, cost, 1.0f, &failure))
			reachable = false;
	}
	else
		reachable = false;

	if (!reachable)
	{
		bool const reversed = NoteKiteFailure(guid, now, direction);
		sLog.outError("[WOLF-KITE] guid=%u wolf=%u dist=%.2f radius=%.2f angle=%.2f dir=%+d step=%.2f reason=%s",
			guid, wolf->GetGUIDLow(), distance, targetRadius, targetAngle, direction, 0.0f,
			reversed ? "reverse" : "route-blocked");
		return true;
	}

	bool const targetMoved = !state.hasTarget
		|| std::hypot(destination.x - state.target.x, destination.y - state.target.y) >= KITE_TARGET_DRIFT;
	bool const stopped = !bot->IsMoving();
	{
		std::lock_guard<std::mutex> lock(WolfKiteMutex());
		WolfKiteState& next = WolfKiteStates()[guid];
		next.wolf = wolf->GetObjectGuid();
		next.repathAt = now;
		next.failures = 0;
		next.direction = direction;
		next.hasTarget = true;
		next.target = destination;
	}
	if (!targetMoved && !stopped)
		return true;

	bot->GetMotionMaster()->Clear(false);
	bot->GetMotionMaster()->MovePath(arc, FORCED_MOVEMENT_RUN, false, false);

	char const* const reason = emergency ? "emergency" : (tooFar ? "radius" : "arc");
	sLog.outError("[WOLF-KITE] guid=%u wolf=%u dist=%.2f radius=%.2f angle=%.2f dir=%+d step=%.2f reason=%s",
		guid, wolf->GetGUIDLow(), distance, targetRadius, targetAngle, direction, step, reason);
	return true;
}