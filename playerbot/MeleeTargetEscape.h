#pragma once

#include "playerbot/playerbot.h"
#include "playerbot/BotMovementState.h"
#include "playerbot/EncounterPositioning.h"
#include "playerbot/PartyControl.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/PullbackSafety.h"
#include "playerbot/FleeTargetPolicy.h"
#include "playerbot/FleeManager.h"
#include "playerbot/encounters/delrissa/delrissa.h"
#include "playerbot/TargetCastAdmission.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "MotionGenerators/MotionMaster.h"
#include "Movement/MoveSpline.h"
#include <algorithm>
#include <cmath>

namespace ai::meleeescape
{
    constexpr float Clearance = 8.0f;
    // Keep the original trigger and the shared 8-yard route checks. Only
    // our preventive side-step aims farther out, so a small correction by
    // the enemy does not immediately start a new movement.
    constexpr float ExitClearance = Clearance + 2.0f;

    inline bool Pursuing(Player* bot, Unit* enemy)
    {
        // The attacker's live victim is authoritative; no health, threat, LOS,
        // boss-rule or current offensive-target admission is involved.
        // [2026-12-10 站长口径] 被恐惧/自己正在逃跑的怪会跑开，不算追兵。
        return enemy && enemy->IsAlive() && enemy->IsInWorld() && enemy->IsInMap(bot)
            && enemy->GetVictim() == bot && sServerFacade.IsHostileTo(bot, enemy)
            && PossibleAttackTargetsValue::IsMeleeAttacker(enemy, true)
            && !fleerules::FleeingAway(enemy);
    }

    inline bool ThreatensHealer(Player* bot, Unit* enemy)
    {
        return enemy && enemy->IsAlive() && enemy->IsInWorld() && enemy->IsInMap(bot)
            && sServerFacade.IsHostileTo(bot, enemy) && partypos::EngagedByParty(bot, enemy)
            && PossibleAttackTargetsValue::IsMeleeAttacker(enemy, true)
            && !fleerules::FleeingAway(enemy)
            // Only an active long control suppresses preventive clearance.
            // A reservation or a pending cast cannot stop an enemy from kicking.
            && !partycontrol::HasLongControl(enemy);
    }

    inline Unit* HealingAnchor(Player* bot)
    {
        if (!PlayerbotAI::IsHeal(bot)) return nullptr;
        if (Group* group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (member && member != bot && member->IsAlive() && member->IsInWorld() && member->IsInMap(bot)
                    && PlayerbotAI::IsTank(member)) return member;
            }
        return nullptr;
    }

    inline bool HealingPositionUsable(Player* bot, Unit* anchor, G3D::Vector3 const& point)
    {
        if (!anchor) return true;
        float const dx=point.x-anchor->GetPositionX(), dy=point.y-anchor->GetPositionY();
        float const dz=point.z-anchor->GetPositionZ();
        float const range=partypos::UsableCombatRange(bot,anchor,partypos::ROLE_HEALER);
        return dx*dx+dy*dy+dz*dz <= range*range
            && partypos::SlotHasLosTo(anchor,bot,point.x,point.y,point.z);
    }

    inline float Radius(Player* bot, Unit* enemy, float gap = Clearance)
    {
        // Match Unit::GetDistance's default bounding-radius distance.
        return gap + bot->GetObjectBoundingRadius() + enemy->GetObjectBoundingRadius();
    }

    inline bool ClearAt(Player* bot, std::vector<Unit*> const& threats, G3D::Vector3 const& point, float gap = Clearance)
    {
        for (Unit* enemy : threats)
        {
            float const dx = point.x - enemy->GetPositionX(), dy = point.y - enemy->GetPositionY();
            float const dz = point.z - enemy->GetPositionZ(), radius = Radius(bot, enemy, gap);
            if (dx*dx + dy*dy + dz*dz < radius*radius) return false;
        }
        return true;
    }

    inline bool RouteClear(Player* bot, std::vector<Unit*> const& threats,
        std::vector<G3D::Vector3> const& path, float gap = Clearance)
    {
        return path.size() >= 2 && ClearAt(bot, threats, path.back(), gap);
    }

    inline void Release(Player* bot, BotMeleeEscapeMovement& state)
    {
        // A stale controller must never stop a different spline or a native effect.
        if (state.spline && bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::MeleeEscape)
            && state.spline == bot->movespline->GetId())
            bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::MeleeEscape);
        state = BotMeleeEscapeMovement();
    }

    inline bool Tick(PlayerbotAI* ai, BotMeleeEscapeMovement& state)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot || !bot->IsInWorld() || bot->IsBeingTeleported())
        { state = BotMeleeEscapeMovement(); return false; }
        fleerules::StopObsolete(ai);
        if (state.map != bot->GetMapId() || state.instance != bot->GetInstanceId())
            state = BotMeleeEscapeMovement();
        if (!bot->IsAlive() || bot->isRealPlayer() || bot->HasCharmer() || PlayerbotAI::IsTank(bot)
            || (!PlayerbotAI::IsHeal(bot) && !ai->IsRanged(bot)))
        { Release(bot, state); return false; }

        bool const healer = PlayerbotAI::IsHeal(bot);
        // A stationary assigned slot still owns the position. Yield before
        // cancelling a cast or revalidating/renewing our previous escape path.
        auto const seatActive = partypos::SeatActiveProvider();
        if (partypos::MechanicOwnsPosition(bot) || (seatActive && seatActive(bot)))
        { Release(bot, state); return false; }
        Unit* anchor = HealingAnchor(bot);
        std::vector<Unit*> threats;
        Unit* closest = nullptr;
        bool const continuing = state.spline && state.spline == bot->movespline->GetId()
            && !bot->movespline->Finalized() && bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::MeleeEscape);
        float distance = continuing ? ExitClearance : Clearance;
        for (Unit* enemy : bot->getAttackers())
            if (Pursuing(bot, enemy) && (!fleerules::Ignored(bot, enemy)
                || delrissa::PursuitClearance(bot, enemy, continuing)))
            {
                threats.push_back(enemy);
                float const gap = bot->GetDistance(enemy);
                if (gap < distance) { distance = gap; closest = enemy; }
            }
        // A melee enemy can kick a nearby healer while its live victim is the tank.
        // Only already-engaged enemies count; idle packs never drive this movement.
        if (healer)
            for (Unit* enemy : partypos::ScanHostiles(bot, 30.0f))
                if (ThreatensHealer(bot, enemy) && !fleerules::Ignored(bot, enemy))
                {
                    if (std::find(threats.begin(), threats.end(), enemy) == threats.end()) threats.push_back(enemy);
                    float const gap = bot->GetDistance(enemy);
                    if (gap < distance) { distance = gap; closest = enemy; }
                }
        if (!closest) { Release(bot, state); return false; }
        if (!ai->CanMove()) { Release(bot, state); return false; }

        // Normally preserve a stationary cast until an actual melee threat can hit.
        // Check every threat: the nearest one need not have the longest reach.
        if (bot->movespline->Finalized() && bot->IsNonMeleeSpellCasted(false, false, true)
            && std::none_of(threats.begin(), threats.end(),
                [bot, healer](Unit* enemy)
                {
                    if (enemy->CanReachWithMeleeAttack(bot)) return true;
                    // A slowed companion can still close the entire gap during
                    // a long heal. Use the head start while it is targeting us.
                    return healer && enemy->GetVictim() == bot && !enemy->IsImmobilizedState()
                        && enemy->GetDistance(bot) < Clearance && delrissa::PursuitClearance(bot, enemy, false);
                }))
        { Release(bot, state); return false; }

        // Let an assigned Malacrass control land before ordinary melee clearance.
        // Survival and encounter movement keep their own earlier checks.
        if (Spell* cast = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL);
            bot->GetMapId() == encounterposition::mechanics::ZulAmanMapId
            && cast && cast->getState() == SPELL_STATE_CASTING && targetadmission::MaintainingControlCast(bot)
            && targetadmission::AssignedControl(bot, bot, cast->m_spellInfo, cast->m_targets.getUnitTarget()))
        { Release(bot, state); return false; }

        auto& motion = *bot->GetMotionMaster();
        MotionMaster::MovementScope owner(motion, MovementOwner::MeleeEscape);
        if (!motion.CanChangeMovement()) return false;
        Unit* pursuer = fleerules::Source(bot, nullptr);
        if (pursuer)
        {
            auto const bounds = fleerules::Bounds(ai, pursuer);
            // Receiving the pursuer at the tank is the end of this escape,
            // even when the attacker is still inside ordinary melee clearance.
            if (bounds.tank && bounds.Distance(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()) <= bounds.radius)
            { Release(bot, state); return false; }
        }
        auto holdEscape = [&]()
        {
            // A request for clearance does not own a cast until the spline is moving.
            if (!motion.OwnsBotMovement(MovementOwner::MeleeEscape)
                || bot->movespline->Finalized()) return false;
            if (bot->IsNonMeleeSpellCasted(false, false, true))
                bot->InterruptNonMeleeSpells(false);
            state.map = bot->GetMapId(); state.instance = bot->GetInstanceId();
            motion.ReserveBotMovement(MovementOwner::MeleeEscape);
            return true;
        };
        bool const holding = holdEscape();
        if (!ai::movementplanning::Frame::Allowed()) return holding;
        // Actual pursuit must bring the mob back to a receiving tank rather
        // than repeatedly moving the melee-clearance circle farther outward.
        if (pursuer)
        {
            std::vector<pullback::Point> checked;
            bool complete = false;
            if (!FleeManager::CalculatePursuitPath(ai, pursuer, checked, complete))
            { Release(bot, state); return holdEscape(); }
            uint32 const previousSpline = bot->movespline->GetId();
            if (!pullback::ExecuteCheckedMove(bot, checked, complete)) return holdEscape();
            holdEscape();
            std::vector<G3D::Vector3> path;
            for (auto const& point : checked) path.emplace_back(point.x,point.y,point.z);
            if (!motion.OwnsBotMovement(MovementOwner::MeleeEscape) || bot->movespline->Finalized()) return holdEscape();
            state.map=bot->GetMapId(); state.instance=bot->GetInstanceId();
            state.spline=bot->movespline->GetId(); state.path=std::move(path);
            fleerules::Track(ai, pursuer, previousSpline);
            return true;
        }
        // Revalidate from the current position, not a cached target position.
        if (continuing)
        {
            bool complete = false;
            std::vector<pullback::Point> checked;
            auto const& end = state.path.back();
            if (pullback::MoveAllowed(bot, end.x, end.y, end.z, &checked, false, nullptr, nullptr, &complete) && checked.size() >= 2)
            {
                std::vector<G3D::Vector3> path;
                for (auto const& point : checked) path.emplace_back(point.x, point.y, point.z);
                if (RouteClear(bot, threats, path) && HealingPositionUsable(bot, anchor, path.back()))
                {
                    // Execute the path just checked, rather than assuming that a
                    // newly checked route validates our old spline. MotionMaster
                    // deduplicates an unchanged destination/path request.
                    if (!pullback::ExecuteCheckedMove(bot, checked, complete)) return holdEscape();
                    if (!motion.OwnsBotMovement(MovementOwner::MeleeEscape) || bot->movespline->Finalized()) return holdEscape();
                    state.spline=bot->movespline->GetId(); state.path=std::move(path);
                    motion.ReserveBotMovement(MovementOwner::MeleeEscape);
                    return true;
                }
            }
            Release(bot, state);
        }

        float const away = std::atan2(bot->GetPositionY()-closest->GetPositionY(),
            bot->GetPositionX()-closest->GetPositionX());
        for (float step = 1.0f; step <= 18.0f; step += 1.0f)
            for (int direction = 0; direction < 24; ++direction)
            {
                float const angle = away + float(direction) * float(M_PI) / 12.0f;
                float const x = bot->GetPositionX()+step*std::cos(angle);
                float const y = bot->GetPositionY()+step*std::sin(angle);
                float z;
                if (!partypos::TerrainOK(bot->GetMap(),bot->GetPositionZ(),x,y,z)
                    || !ClearAt(bot, threats, {x,y,z}, ExitClearance) || !HealingPositionUsable(bot, anchor, {x,y,z})) continue;
                bool complete = false;
                std::vector<pullback::Point> checked;
                if (!pullback::MoveAllowed(bot,x,y,z,&checked, false, nullptr, nullptr, &complete) || checked.size()<2) continue;
                std::vector<G3D::Vector3> path;
                for (auto const& point : checked) path.emplace_back(point.x,point.y,point.z);
                if (!RouteClear(bot, threats, path, ExitClearance)) continue;
                if (!pullback::ExecuteCheckedMove(bot, checked, complete)) return holdEscape();
                if (!motion.OwnsBotMovement(MovementOwner::MeleeEscape) || bot->movespline->Finalized()) return holdEscape();
                holdEscape();
                state.spline=bot->movespline->GetId(); state.path=std::move(path);
                uint32 const now=WorldTimer::getMSTime();
                if (!state.lastIssuedLog || WorldTimer::getMSTimeDiff(state.lastIssuedLog,now)>=1000)
                {
                    state.lastIssuedLog=now?now:1;
                    sLog.outError("[MELEE-ESCAPE] bot=%u enemy=%u gap=%.2f trigger=8.0 clearance=10.0 threats=%u",
                        bot->GetGUIDLow(),closest->GetGUIDLow(),distance,uint32(threats.size()));
                }
                return true;
            }
        return holdEscape();
    }
}
