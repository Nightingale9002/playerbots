#pragma once

#include "playerbot/JanalaiTactics.h"
#include "playerbot/BotMovementPrimitives.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "MotionGenerators/PathFinder.h"
#include "AI/ScriptDevAI/include/sc_grid_searchers.h"
#include <map>
#include <mutex>
#include <set>

namespace ai::janalai::bombgrid
{
    struct Point { float x, y, z; bool safe = true, checked = false, terrainSafe = true, arenaSafe = true; };
    struct Circle { float x, y, radius; };

    // The grid is shared by the encounter, without occupancy reservations.
    inline void Exclude(std::vector<Point>& points, Circle const& danger)
    {
        for (auto& point : points)
        {
            if (!point.safe) continue;
            float const dx = point.x - danger.x, dy = point.y - danger.y;
            if (dx * dx + dy * dy <= danger.radius * danger.radius) point.safe = false;
        }
    }
    inline size_t Nearest(std::vector<Point> const& points, float x, float y, std::set<size_t> const& rejected)
    {
        size_t best = points.size();
        float distance = std::numeric_limits<float>::infinity();
        for (size_t i = 0; i < points.size(); ++i)
        {
            if (!points[i].safe || !points[i].checked || rejected.count(i)) continue;
            float const dx = points[i].x - x, dy = points[i].y - y;
            if (dx * dx + dy * dy < distance) { best = i; distance = dx * dx + dy * dy; }
        }
        return best;
    }
    inline float PathLength(Movement::PointsArray const& path)
    {
        float length = 0;
        for (size_t i = 1; i < path.size(); ++i)
        {
            float const dx = path[i].x - path[i - 1].x, dy = path[i].y - path[i - 1].y, dz = path[i].z - path[i - 1].z;
            length += std::sqrt(dx * dx + dy * dy + dz * dz);
        }
        return length;
    }
    inline bool CanArrive(float length, float speed, uint32 remaining)
    {
        return std::isfinite(length) && length >= 0 && std::isfinite(speed) && speed > 0
            && std::ceil(double(length) * 1000.0 / speed) < remaining;
    }
    struct Member
    {
        std::set<size_t> rejected, late;
        size_t goal = size_t(-1);
        uint32 spline = 0;
        float speed = 0;
        bool blockedLogged = false, controlled = false;
    };
    struct State
    {
        std::vector<Point> points;
        std::set<ObjectGuid> seen;
        std::map<ObjectGuid, Member> members;
        uint32 tick = 0, touched = 0;
        size_t cursor = 0;
        bool active = false, throwing = false;
        bool firewallReady = false;
        float x = 0, y = 0, z = 0, margin = 1.0f;
        float bombRadius = 0, wallRadius = 0;
    };
    inline float Radius(uint32 spell)
    {
        float radius = 0;
        if (SpellEntry const* info = sSpellTemplate.LookupEntry<SpellEntry>(spell))
            for (uint8 e = 0; e < MAX_EFFECT_INDEX; ++e)
                if (SpellRadiusEntry const* entry = sSpellRadiusStore.LookupEntry(info->EffectRadiusIndex[e]))
                    radius = std::max(radius, GetSpellRadius(entry));
        return radius;
    }
    inline void Begin(Player* bot, State& state)
    {
        auto points = std::move(state.points);
        bool const firewallReady = state.firewallReady;
        float const previousWallRadius = state.wallRadius;
        state = State{};
        state.points = std::move(points);
        state.active = true;
        Center(bot, state.x, state.y, state.z);
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            if (Player* member = ref->getSource(); member && member->IsInMap(bot))
                state.margin = std::max(state.margin, 1.0f + member->GetObjectBoundingRadius());
        state.bombRadius = Radius(42630) + state.margin;
        state.wallRadius = Radius(43114) + state.margin;
        state.firewallReady = firewallReady && state.wallRadius <= previousWallRadius;
        if (state.points.empty())
        {
            constexpr float spacing = 3.0f;
            for (float x = -56.0f; x <= -9.0f; x += spacing)
                for (float y = state.y - 30.0f; y <= state.y + 30.0f; y += spacing)
                    state.points.push_back({x, y, state.z});
        }
        else for (auto& point : state.points)
            point.safe = (!point.checked || point.terrainSafe) && point.arenaSafe;
    }
    inline void Update(Player* bot, Creature* boss, State& state, bool throwing)
    {
        uint32 const tick = WorldTimer::tickTime();
        if (state.tick == tick && state.touched) return;
        state.tick = tick;
        state.touched = WorldTimer::getMSTime();
        for (uint32 entry : {23920u, 21252u})
        {
            if (entry == 21252 && state.firewallReady) continue;
            CreatureList objects;
            GetCreatureListWithEntryInGrid(objects, boss, entry, 60.0f);
            float const radius = entry == 23920 ? state.bombRadius : state.wallRadius;
            for (Creature* object : objects)
                if (object->IsAlive() && object->IsInWorld() && state.seen.insert(object->GetObjectGuid()).second)
                {
                    Exclude(state.points, {object->GetPositionX(), object->GetPositionY(), radius});
                }
            // Firewall triggers are permanent fixed spawns, not wave summons.
            // Cache their exclusion mask once, including across bomb waves.
            if (entry == 21252 && !objects.empty())
            {
                state.firewallReady = true;
                std::vector<Creature*> walls(objects.begin(), objects.end());
                auto const bounds = FirewallBounds(bot, walls, radius);
                for (auto& point : state.points)
                {
                    point.arenaSafe = Inside(bounds, point.x, point.y);
                    for (Creature* wall : walls)
                        if (std::hypot(point.x-wall->GetPositionX(),point.y-wall->GetPositionY()) <= radius)
                            point.arenaSafe = false;
                    if (!point.arenaSafe) point.safe = false;
                }
            }
        }
        // Bound navigation work across the throw ticks, once per map update,
        // rather than rebuilding a hazard graph for every player every tick.
        unsigned budget = 4;
        while (state.cursor < state.points.size() && budget)
        {
            Point& point = state.points[state.cursor++];
            if (!point.safe) continue;
            if (point.checked) { point.safe = point.terrainSafe; continue; }
            point.checked = true;
            --budget;
            if (!partypos::TerrainOK(bot->GetMap(), state.z, point.x, point.y, point.z))
            { point.safe = point.terrainSafe = false; continue; }
            PathFinder finder(bot, true);
            if (!finder.calculate(G3D::Vector3(state.x, state.y, state.z), G3D::Vector3(point.x, point.y, point.z), false)
                || !finder.IsPathExecutable() || !finder.IsPathComplete()) point.safe = point.terrainSafe = false;
        }
        if (state.throwing && !throwing)
        {
            size_t safe = 0;
            for (auto const& point : state.points) if (point.safe && point.checked) ++safe;
            sLog.outError("[JANALAI-GRID] inst=%u phase=ready points=%u safe=%u checked=%u sources=%u",
                bot->GetInstanceId(), uint32(state.points.size()), uint32(safe), uint32(state.cursor), uint32(state.seen.size()));
        }
        state.throwing = throwing;
    }
    inline bool Tick(PlayerbotAI* ai)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        auto* instance = ActiveInstance(bot);
        if (!instance) return false;
        Creature* boss = instance->GetSingleCreatureFromStorage(NPC_JANALAI, true);
        if (!boss) return false;
        uint32 remaining = 0;
        auto* script = boss ? dynamic_cast<ScriptedAI*>(boss->AI()) : nullptr;
        bool const active = script && script->GetSpellCastForecast(42630, remaining);
        static std::mutex mutex;
        static std::map<uint32, State> states;
        std::lock_guard<std::mutex> lock(mutex);
        uint32 const now = WorldTimer::getMSTime();
        for (auto it = states.begin(); it != states.end(); )
            if (WorldTimer::getMSTimeDiff(it->second.touched, now) > 120000) it = states.erase(it);
            else ++it;
        State& state = states[bot->GetInstanceId()];
        if (!active)
        {
            // Prepare the static grid before the next throw, spreading the
            // native navigation work over the ordinary encounter ticks.
            if (state.points.empty()) Begin(bot, state);
            state.active = false;
            Update(bot, boss, state, false);
            // BossMechanic is shared with ordinary encounter positioning. Release
            // only this member's grid route, preserving a newer mechanic spline.
            auto const member = state.members.find(bot->GetObjectGuid());
            if (member != state.members.end())
            {
                if (member->second.controlled && member->second.spline == bot->movespline->GetId())
                    bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::BossMechanic);
                state.members.erase(member);
            }
            return false;
        }
        bool const throwing = boss->HasAura(42621);
        if (!state.active || (throwing && !state.throwing)) Begin(bot, state);
        Update(bot, boss, state, throwing);
        auto& motion = *bot->GetMotionMaster();
        MotionMaster::MovementScope scope(motion, MovementOwner::BossMechanic);
        if (!ai->CanMove() || !motion.CanChangeMovement()) return true;
        Member& member = state.members[bot->GetObjectGuid()];
        auto const hold = [&]()
        {
            if (motion.HoldBotPosition(MovementOwner::BossMechanic))
            {
                member.controlled = true;
                member.spline = bot->movespline->GetId();
            }
        };
        if (throwing) { hold(); return true; }
        float const speed = bot->GetSpeed(MOVE_RUN);
        if (std::abs(speed - member.speed) > 0.01f)
        {
            for (size_t index : member.late) member.rejected.erase(index);
            member.late.clear();
            member.speed = speed;
            member.blockedLogged = false;
        }
        if (member.goal < state.points.size() && state.points[member.goal].safe)
        {
            Point const& point = state.points[member.goal];
            if (std::hypot(bot->GetPositionX() - point.x, bot->GetPositionY() - point.y) <= 0.5f)
            { hold(); return true; }
            if (member.spline == bot->movespline->GetId() && !bot->movespline->Finalized()
                && motion.OwnsBotMovement(MovementOwner::BossMechanic))
            {
                auto const& spline = bot->movespline->_Spline();
                Movement::PointsArray path{bot->movespline->ComputePosition()};
                for (int32 i = bot->movespline->GetRawPathIndex() + 1; i <= spline.last(); ++i) path.push_back(spline.getPoint(i));
                if (script->GetSpellCastForecast(42630, remaining) && CanArrive(PathLength(path), speed, remaining)) return true;
                member.rejected.insert(member.goal);
                member.late.insert(member.goal);
                motion.StopOwnedBotMovement(MovementOwner::BossMechanic);
                member.controlled = false;
                member.goal = size_t(-1);
            }
        }
        bot->InterruptNonMeleeSpells(false);
        // Reachability is individual: a failure for one player never removes a
        // point for the rest of the raid. There is deliberately no occupancy test.
        for (unsigned budget = 0; budget < 2; ++budget)
        {
            size_t const index = Nearest(state.points, bot->GetPositionX(), bot->GetPositionY(), member.rejected);
            if (index == state.points.size()) break;
            Point const& point = state.points[index];
            if (std::hypot(point.x - bot->GetPositionX(), point.y - bot->GetPositionY()) <= 0.5f)
            {
                member.goal = index;
                hold();
                return true;
            }
            // Native forecast already charges this map update and all planning
            // time spent in it. Refresh it after navigation as well.
            if (!script->GetSpellCastForecast(42630, remaining)
                || !CanArrive(std::hypot(point.x - bot->GetPositionX(), point.y - bot->GetPositionY()), speed, remaining)) break;
            PathFinder finder(bot, true);
            if (!finder.calculate(point.x, point.y, point.z, false) || !finder.IsPathExecutable() || !finder.IsPathComplete())
            { member.rejected.insert(index); continue; }
            auto const& end = finder.getPath().back();
            if (std::hypot(end.x - point.x, end.y - point.y) > 0.5f)
            { member.rejected.insert(index); continue; }
            float const length = PathLength(finder.getPath());
            if (!script->GetSpellCastForecast(42630, remaining) || !CanArrive(length, speed, remaining))
            { member.rejected.insert(index); member.late.insert(index); continue; }
            if (botmove::ExecutePath(bot, finder.getPath(), {}))
            {
                member.goal = index;
                member.spline = bot->movespline->GetId();
                member.controlled = true;
                member.blockedLogged = false;
                sLog.outError("[JANALAI-GRID] inst=%u bot=%u phase=move speed=%.3f length=%.3f travel_ms=%.0f remaining_ms=%u",
                    bot->GetInstanceId(), bot->GetGUIDLow(), speed, length, std::ceil(double(length) * 1000.0 / speed), remaining);
                return true;
            }
            member.rejected.insert(index);
        }
        hold();
        if (!member.blockedLogged)
        {
            member.blockedLogged = true;
            script->GetSpellCastForecast(42630, remaining);
            sLog.outError("[JANALAI-GRID] inst=%u bot=%u phase=blocked speed=%.3f remaining_ms=%u rejected=%u",
                bot->GetInstanceId(), bot->GetGUIDLow(), speed, remaining, uint32(member.rejected.size()));
        }
        return true;
    }
}
