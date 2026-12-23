#include "playerbot/EncounterCombat.h"
#include "playerbot/EncounterTactics.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/strategy/actions/AttackAction.h"
// Migrated from playerbot/KaelthasTactics.h (file-architecture move only).
#include "playerbot/encounters/kaelthas/kaelthas.h"

#include "playerbot/PlayerbotAI.h"
#include "playerbot/BotMovementPrimitives.h"
#include "playerbot/HazardModel.h"
#include "Entities/Creature.h"
#include "Entities/Pet.h"
#include "Maps/Map.h"
#include "MotionGenerators/MotionMaster.h"
#include "Movement/MoveSpline.h"
#include "Server/Opcodes.h"
#include "Server/WorldPacket.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <vector>

namespace ai { namespace kaelthas {

bool PhaseTwo(Unit const* boss) {
        // The native script disables combat movement only after entering P2,
        // and restores it on reset. This persists across gravity and feedback.
        return boss && boss->GetTypeId() == TYPEID_UNIT && boss->GetMapId() == 585
            && boss->GetEntry() == 24664 && boss->IsAlive() && boss->IsInWorld()
            && boss->IsInCombat() && boss->hasUnitState(UNIT_STAT_NO_COMBAT_MOVEMENT);
    }

bool MeleeDamage(Player* bot) {
        return bot && bot->GetPlayerbotAI() && !PlayerbotAI::IsTank(bot)
            && !PlayerbotAI::IsHeal(bot) && bot->GetPlayerbotAI()->IsMelee(bot);
    }

Creature* PhoenixBoss(Unit const* phoenix) {
        if (!phoenix || phoenix->GetMapId() != 585 || phoenix->GetEntry() != 24674
            || !phoenix->IsAlive() || !phoenix->IsInWorld()) return nullptr;
        Creature* boss = phoenix->GetMap()->GetCreature(phoenix->GetSpawnerGuid());
        return boss && boss->GetEntry() == 24664 && boss->IsAlive()
            && boss->IsInWorld() && boss->IsInCombat() ? boss : nullptr;
    }

bool MayFocusPhoenix(Player* bot, Unit const* target) {
        if (!bot || !target || !target->IsInMap(bot)) return true;
        Creature* boss = PhoenixBoss(target);
        return !boss || PlayerbotAI::IsTank(bot) || (!MeleeDamage(bot)
            && (boss->GetHealthPercent() <= BossCleanupHealth
                || target->GetHealthPercent() <= PhoenixFocusHealth));
    }

bool PhoenixOf(Unit const* actor, Unit const* boss) {
        if (!actor || !actor->IsInWorld() || !actor->IsAlive()) return false;
        if (actor->GetEntry() == 24674)
            return actor->GetSpawnerGuid() == boss->GetObjectGuid();
        if (actor->GetEntry() != 24675) return false;
        Creature const* parent = boss->GetMap()->GetCreature(actor->GetSpawnerGuid());
        return parent && parent->GetEntry() == 24674
            && parent->GetSpawnerGuid() == boss->GetObjectGuid();
    }

bool PhoenixCleanupRequired(Unit const* boss) {
        if (!boss || boss->GetMapId() != 585 || boss->GetEntry() != 24664
            || !boss->IsInWorld() || !boss->IsAlive() || !boss->IsInCombat()
            || boss->GetHealthPercent() > BossCleanupHealth) return false;
        auto& objects = boss->GetMap()->GetObjectsStore();
        for (auto it = objects.begin<Creature>(); it != objects.end<Creature>(); ++it)
            // Death prevention leaves the phoenix alive and unattackable for
            // one second before its egg appears. Keep the boss held throughout.
            if (PhoenixOf(it->second, boss)) return true;
        return false;
    }

Creature* TankPhoenix(Player* bot) {
        if (!bot || !PlayerbotAI::IsTank(bot) || !bot->IsAlive() || !bot->IsInWorld()
            || !bot->IsInCombat() || bot->GetMapId() != 585) return nullptr;
        Creature* selected = nullptr;
        auto& objects = bot->GetMap()->GetObjectsStore();
        for (auto it = objects.begin<Creature>(); it != objects.end<Creature>(); ++it)
        {
            Creature* phoenix = it->second;
            Creature* boss = PhoenixBoss(phoenix);
            if (!boss || !bot->IsWithinDistInMap(boss, 100.0f) || !bot->CanAttack(phoenix)) continue;
            // Pick up an unheld phoenix first, then keep generating real threat
            // on the held one. Its taunt immunity makes a taunt-only rescue futile.
            if (!selected || (selected->GetVictim() == bot && phoenix->GetVictim() != bot)
                || ((selected->GetVictim() == bot) == (phoenix->GetVictim() == bot)
                    && bot->GetDistance(phoenix) < bot->GetDistance(selected))) selected = phoenix;
        }
        return selected;
    }

bool AllowsTarget(Player const* bot, Unit const* target) {
        if (!bot || !target || !bot->IsInMap(target)) return true;
        if (PhoenixCleanupRequired(target)) return false;
        if (target->GetMapId() != 585 || target->GetEntry() != 24664
            || !MeleeDamage(const_cast<Player*>(bot))) return true;
        auto& objects = target->GetMap()->GetObjectsStore();
        for (auto it = objects.begin<Creature>(); it != objects.end<Creature>(); ++it)
            if (PhoenixOf(it->second, target))
            {
                // An egg remains an immediate damage target. While its parent
                // lives, never chase the boss through Burn: attack only from an
                // already-reachable safe position, otherwise wait for the egg.
                if (it->second->GetEntry() != 24674) continue;
                if (!bot->CanReachWithMeleeAttack(target)) return false;
                float const dx = bot->GetPositionX() - it->second->GetPositionX();
                float const dy = bot->GetPositionY() - it->second->GetPositionY();
                float const clear = 8.0f + hazard::HAZARD_MARGIN;
                if (dx * dx + dy * dy <= clear * clear) return false;
            }
        return true;
    }

bool GravityFlight(Player const* bot) {
        return bot && bot->IsAlive() && bot->GetMapId() == 585 && bot->HasAura(44227);
    }

bool MovingForCast(Player const* bot) {
        return GravityFlight(bot)
            ? bot->IsMovingIgnoreFlying() || !bot->movespline->Finalized()
            : bot->IsMoving();
    }

void TraceFlight(PlayerbotAI* ai, FlightState& state, char const* decision, Creature* sphere, float distance, G3D::Vector3 const* destination) {
        static bool const enabled = std::getenv("BOT_BEHAVIOR_AUDIT") != nullptr;
        if (!enabled) return;
        uint32 const now = WorldTimer::getMSTime();
        if (state.traceDecision == decision && state.traceAt && WorldTimer::getMSTimeDiff(state.traceAt, now) < 500) return;
        state.traceAt = now ? now : 1;
        state.traceDecision = decision;
        Player* bot = ai->GetBot();
        MotionMaster& motion = *bot->GetMotionMaster();
        G3D::Vector3 const end = destination ? *destination : bot->movespline->FinalDestination();
        uint32 activeOwner = uint32(MovementOwner::Native);
        for (uint32 value = uint32(MovementOwner::Ordinary); value <= uint32(MovementOwner::Escape); ++value)
            if (motion.OwnsBotMovement(MovementOwner(value))) { activeOwner = value; break; }
        sLog.outError("[KAELTHAS-FLIGHT] tick=%u guid=%u inst=%u decision=%s canMove=%u owner=%u motion=%u finalized=%u x=%.3f y=%.3f z=%.3f dx=%.3f dy=%.3f dz=%.3f nearest=%.3f sphere=%u sx=%.3f sy=%.3f sz=%.3f speed=%.3f sphereSpeed=%.3f activeOwner=%u locked=%u cannotMove=%u propelled=%u",
            now, bot->GetGUIDLow(), bot->GetInstanceId(), decision, uint32(ai->CanMove()),
            uint32(motion.OwnsBotMovement(MovementOwner::Mechanic)), uint32(motion.GetCurrentMovementGeneratorType()),
            uint32(bot->movespline->Finalized()), bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(),
            end.x, end.y, end.z, distance, sphere ? sphere->GetGUIDLow() : 0,
            sphere ? sphere->GetPositionX() : 0.f, sphere ? sphere->GetPositionY() : 0.f, sphere ? sphere->GetPositionZ() : 0.f,
            bot->GetSpeed(MOVE_FLIGHT), sphere ? sphere->GetSpeed(MOVE_RUN) : 0.f,
            activeOwner, uint32(motion.IsBotMovementLocked()), uint32(bot->hasUnitState(UNIT_STAT_CAN_NOT_MOVE)),
            uint32(bot->hasUnitState(UNIT_STAT_PROPELLED)));
    }

float DistanceSquared(G3D::Vector3 const& a, G3D::Vector3 const& b) {
        return (a - b).squaredLength();
    }

float FlightClearance(G3D::Vector3 const& start, G3D::Vector3 const& end, float speed, Creature* sphere) {
        G3D::Vector3 const origin(sphere->GetPositionX(), sphere->GetPositionY(), sphere->GetPositionZ());
        G3D::Vector3 velocity(0, 0, 0);
        if (!sphere->movespline->Finalized())
        {
            G3D::Vector3 const direction = sphere->movespline->FinalDestination() - origin;
            float const length = direction.length();
            if (length > 0.01f) velocity = direction * (sphere->GetSpeed(MOVE_RUN) / length);
        }
        float const duration = std::max(0.1f, (end - start).length() / std::max(1.f, speed));
        G3D::Vector3 const relative = start - origin;
        G3D::Vector3 const delta = end - start - velocity * duration;
        float const length2 = delta.squaredLength();
        float const t = length2 > 0.001f ? std::max(0.f, std::min(1.f, -relative.dot(delta) / length2)) : 0.f;
        return (relative + delta * t).length();
    }

bool TickGravity(PlayerbotAI* ai, FlightState& state, bool& moving) {
        Player* bot = ai->GetBot();
        MotionMaster& motion = *bot->GetMotionMaster();
        moving = false;
        bool const active = GravityFlight(bot);
        if (!active)
        {
            if (state.active)
            {
                motion.StopOwnedBotMovement(MovementOwner::Mechanic);
                bot->m_movementInfo.RemoveMovementFlag(MovementFlags(state.addedFlags));
                if (state.addedFlags & MOVEFLAG_FLYING)
                {
                    WorldPacket packet(SMSG_SPLINE_MOVE_UNSET_FLYING, 9);
                    packet << bot->GetPackGUID();
                    bot->SendMessageToSet(packet, true);
                }
                if (bot->IsAlive() && bot->IsInWorld() && !bot->IsBeingTeleported()
                    && !bot->IsFreeFlying() && bot->IsAboveGround(0.5f)
                    && !bot->hasUnitState(UNIT_STAT_PROPELLED)
                    && motion.GetCurrentMovementGeneratorType() != EFFECT_MOTION_TYPE
                    && motion.GetCurrentMovementGeneratorType() != FALL_MOTION_TYPE
                    && motion.GetCurrentMovementGeneratorType() != TAXI_MOTION_TYPE)
                    ai::botmove::Fall(bot);
                state = FlightState();
            }
            return false;
        }
        state.active = true;
        // Let native knockback, control loss and teleport finish first.
        if (!ai->CanMove() || !motion.ReserveBotMovement(MovementOwner::Mechanic))
        {
            TraceFlight(ai, state, "control");
            moving = true;
            return true;
        }
        MotionMaster::MovementScope owner(motion, MovementOwner::Mechanic);
        uint32 const flightFlags = MOVEFLAG_FLYING | MOVEFLAG_LEVITATING;
        state.addedFlags |= flightFlags & ~uint32(bot->m_movementInfo.GetMovementFlags());
        if (!bot->IsFlying())
        {
            bot->m_movementInfo.AddMovementFlag(MovementFlags(flightFlags));
            WorldPacket packet(SMSG_SPLINE_MOVE_SET_FLYING, 9);
            packet << bot->GetPackGUID();
            bot->SendMessageToSet(packet, true);
        }

        Creature* boss = nullptr;
        std::vector<Creature*> spheres;
        auto& objects = bot->GetMap()->GetObjectsStore();
        for (auto it = objects.begin<Creature>(); it != objects.end<Creature>(); ++it)
        {
            Creature* actor = it->second;
            if (!actor || !actor->IsInWorld() || !actor->IsAlive()) continue;
            if (actor->GetEntry() == 24664) boss = actor;
            if (actor->GetEntry() == 24708) spheres.push_back(actor);
        }
        // Spell 44265 creates guardian Pets, stored separately from Creature.
        if (boss)
            boss->CallForAllControlledUnits([&](Unit* controlled)
            {
                if (controlled->GetEntry() == 24708 && controlled->IsInWorld() && controlled->IsAlive())
                    spheres.push_back(static_cast<Creature*>(controlled));
            }, CONTROLLED_GUARDIANS);
        G3D::Vector3 const start(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
        float nearest = std::numeric_limits<float>::max();
        Creature* closest = nullptr;
        for (Creature* sphere : spheres)
        {
            float const distance = std::sqrt(DistanceSquared(start,
                G3D::Vector3(sphere->GetPositionX(), sphere->GetPositionY(), sphere->GetPositionZ())));
            if (distance < nearest) { nearest = distance; closest = sphere; }
        }
        float floor = bot->GetMap()->GetHeight(start.x, start.y, start.z);
        if (floor <= INVALID_HEIGHT) return true;
        // Missing room geometry can expose terrain over 100 yards below the
        // platform. Keep higher ramps, using the native boss floor as the lower bound.
        if (boss) floor = std::max(floor, boss->GetPositionZ());
        float const speed = bot->GetSpeed(MOVE_FLIGHT);
        if (start.z - floor > 5.f && nearest > SphereAvoidanceDistance)
        {
            // Finish a safe ascent/escape; do not turn it into ground pursuit.
            if (motion.OwnsBotMovement(MovementOwner::Mechanic) && !bot->movespline->Finalized())
            {
                G3D::Vector3 const end = bot->movespline->FinalDestination();
                bool safe = end.z - floor > 5.f;
                for (Creature* sphere : spheres)
                    safe &= FlightClearance(start, end, speed, sphere) > SphereClearance;
                if (safe) { TraceFlight(ai, state, "continue", closest, nearest); moving = true; return true; }
            }
            TraceFlight(ai, state, "hold", closest, nearest);
            motion.HoldBotPosition(MovementOwner::Mechanic);
            return true;
        }

        G3D::Vector3 destination = start;
        float best = -std::numeric_limits<float>::max();
        for (unsigned ring = 0; ring < 3; ++ring)
            for (unsigned direction = 0; direction < (ring ? 12u : 1u); ++direction)
                for (unsigned height = 0; height < 3; ++height)
                {
                    float const angle = float(direction) * 6.2831853f / 12.f;
                    float const radius = ring == 0 ? 0.f : (ring == 1 ? 8.f : 12.f);
                    G3D::Vector3 candidate(start.x + std::cos(angle) * radius,
                        start.y + std::sin(angle) * radius, floor + 6.5f + 3.f * height);
                    // An escape must leave this point; a zero-length route only
                    // predicts 0.1s and can outscore actually evading an inbound sphere.
                    float const travel = (candidate - start).length();
                    if (nearest <= SphereAvoidanceDistance && travel < 1.f) continue;
                    if (boss && std::hypot(candidate.x - boss->GetPositionX(), candidate.y - boss->GetPositionY()) > 28.f)
                        continue;
                    float const ground = bot->GetMap()->GetHeight(candidate.x, candidate.y, candidate.z);
                    if (ground <= INVALID_HEIGHT || candidate.z - ground < 5.5f
                        || !bot->GetMap()->IsInLineOfSight(start.x, start.y, start.z + 0.5f,
                            candidate.x, candidate.y, candidate.z + 0.5f, true)) continue;
                    float clearance = 20.f, pathClearance = 20.f;
                    for (Creature* sphere : spheres)
                    {
                        clearance = std::min(clearance, std::sqrt(DistanceSquared(candidate,
                            G3D::Vector3(sphere->GetPositionX(), sphere->GetPositionY(), sphere->GetPositionZ()))));
                        pathClearance = std::min(pathClearance, FlightClearance(start, candidate, speed, sphere));
                    }
                    if (nearest > SphereClearance && pathClearance < SphereClearance) continue;
                    float const score = clearance + 0.5f * pathClearance - 0.25f * travel;
                    if (score > best) { best = score; destination = candidate; }
                }
        if (best == -std::numeric_limits<float>::max())
        { TraceFlight(ai, state, "no-path", closest, nearest); return true; }
        TraceFlight(ai, state, "move", closest, nearest, &destination);
        bot->InterruptNonMeleeSpells(false);
        ai::botmove::MovePointTo(bot, Position(destination.x, destination.y, destination.z, bot->GetOrientation()),
            FORCED_MOVEMENT_FLIGHT, false, speed, 585);
        moving = !bot->movespline->Finalized();
        return true;
    }

} }

namespace ai::kaelthas { bool IsPhoenix(Unit const* unit) { return unit && unit->GetMapId() == 585 && unit->GetEntry() == 24674; } }

namespace ai::kaelthas
{
    static Creature* BurstEncounter(Player* bot)
    {
        if (!bot || !bot->GetPlayerbotAI() || !bot->IsAlive() || !bot->IsInWorld() || !bot->IsInCombat()
            || bot->GetMapId() != 585 || PlayerbotAI::IsHeal(bot) || PlayerbotAI::IsTank(bot))
            return nullptr;
        return encountertactics::FindCreature(bot, 24664, 120.0f);
    }
    static bool BurstTarget(Player* bot, Creature* boss, Unit* target)
    {
        if (!target || !target->IsAlive() || !target->IsInWorld() || kaelthas::GravityFlight(bot)) return false;
        bool const phoenix = target->GetTypeId() == TYPEID_UNIT && IsPhoenix(target)
            && kaelthas::PhoenixOf(static_cast<Creature*>(target), boss)
            && kaelthas::MayFocusPhoenix(bot, target);
        bool const feedback = target == boss && (boss->HasAura(44233) || boss->HasAura(47109));
        if ((!phoenix && !feedback) || !bot->CanAttack(target)
            || !PossibleAttackTargetsValue::AllowsTarget(target, bot) || !bot->IsWithinLOSInMap(target, true)) return false;
        if (bot->GetPlayerbotAI()->IsMelee(bot)) return bot->CanReachWithMeleeAttack(target);
        float const minimum = bot->getClass() == CLASS_HUNTER
            ? partypos::HunterMinimumShotCenterRange(bot, target) : 0.f;
        return bot->GetDistance(target, true, DIST_CALC_NONE) >= minimum * minimum
            && bot->GetDistance(target, true, DIST_CALC_COMBAT_REACH)
                <= partypos::UsableCombatRange(bot, target, partypos::ROLE_RANGED);
    }
    bossburst::Decision BurstDecision(Player* bot)
    {
        Creature* boss = BurstEncounter(bot);
        return !boss ? bossburst::Decision::Inherit : BurstTarget(bot, boss, bot->GetVictim())
            ? bossburst::Decision::Release : bossburst::Decision::Hold;
    }
    bool TryBurst(PlayerbotAI* ai, bossburst::Actions const& actions)
    {
        Player* bot = ai->GetBot();
        Creature* boss = BurstEncounter(bot);
        Unit* target = bot->GetVictim();
        if (!boss || !BurstTarget(bot, boss, target)
            || bot->IsNonMeleeSpellCasted(false, false, true)
            || kaelthas::MovingForCast(bot)
            || AttackAction::WaitingForTankThreat(ai, bot, target)) return false;
        for (std::string const& name : actions())
            if (ai->DoSpecificAction(name, Event("kaelthas burst"), true))
            {
                sLog.outError("[KAELTHAS-BURST] inst=%u bot=%u target=%u window=%s action=%s",
                    bot->GetInstanceId(), bot->GetGUIDLow(), target->GetEntry(),
                    target == boss ? "feedback" : "phoenix", name.c_str());
                return true;
            }
        return false;
    }
}
