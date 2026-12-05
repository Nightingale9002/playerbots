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
    struct Point { float x, y, z; bool safe = true, checked = false, terrainSafe = true; };
    struct Circle { float x, y, radius; };

    // The grid is shared by the encounter, without occupancy reservations.
    inline void Exclude(std::vector<Point>& points, Circle const& danger)
    {
        for (auto& point : points)
        {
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
    struct Member { std::set<size_t> rejected; size_t goal = size_t(-1); uint32 spline = 0; };
    struct State
    {
        std::vector<Point> points;
        std::set<ObjectGuid> seen;
        std::map<ObjectGuid, Member> members;
        uint32 tick = 0, touched = 0;
        size_t cursor = 0;
        bool active = false, throwing = false;
        float x = 0, y = 0, z = 0, margin = 2.0f;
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
        state = State{};
        state.points = std::move(points);
        state.active = true;
        Center(bot, state.x, state.y, state.z);
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            if (Player* member = ref->getSource(); member && member->IsInMap(bot))
                state.margin = std::max(state.margin, 2.0f + member->GetObjectBoundingRadius());
        if (state.points.empty())
        {
            constexpr float spacing = 3.0f;
            for (float x = -56.0f; x <= -9.0f; x += spacing)
                for (float y = state.y - 30.0f; y <= state.y + 30.0f; y += spacing)
                    state.points.push_back({x, y, state.z});
        }
        else for (auto& point : state.points) point.safe = true;
    }
    inline void Update(Player* bot, Creature* boss, State& state, bool throwing)
    {
        uint32 const tick = WorldTimer::tickTime();
        if (state.tick == tick && state.touched) return;
        state.tick = tick;
        state.touched = WorldTimer::getMSTime();
        for (uint32 entry : {23920u, 21252u})
        {
            CreatureList objects;
            GetCreatureListWithEntryInGrid(objects, boss, entry, 60.0f);
            float const radius = Radius(entry == 23920 ? 42630 : 43114) + state.margin;
            for (Creature* object : objects)
                if (object->IsAlive() && object->IsInWorld() && state.seen.insert(object->GetObjectGuid()).second)
                    Exclude(state.points, {object->GetPositionX(), object->GetPositionY(), radius});
            if (entry == 21252)
            {
                std::vector<Creature*> walls(objects.begin(), objects.end());
                auto const bounds = FirewallBounds(bot, walls, radius);
                for (auto& point : state.points)
                    if (!Inside(bounds, point.x, point.y)) point.safe = false;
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
            // Every member releases its own route after the shared snapshot ends.
            bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::BossMechanic);
            return false;
        }
        bool const throwing = boss->HasAura(42621);
        if (!state.active || (throwing && !state.throwing)) Begin(bot, state);
        Update(bot, boss, state, throwing);
        auto& motion = *bot->GetMotionMaster();
        MotionMaster::MovementScope scope(motion, MovementOwner::BossMechanic);
        if (!ai->CanMove() || !motion.CanChangeMovement()) return true;
        if (throwing) { motion.HoldBotPosition(MovementOwner::BossMechanic); return true; }
        Member& member = state.members[bot->GetObjectGuid()];
        if (member.goal < state.points.size() && state.points[member.goal].safe)
        {
            Point const& point = state.points[member.goal];
            if (std::hypot(bot->GetPositionX() - point.x, bot->GetPositionY() - point.y) <= 0.5f)
            { motion.HoldBotPosition(MovementOwner::BossMechanic); return true; }
            if (member.spline == bot->movespline->GetId() && !bot->movespline->Finalized()
                && motion.OwnsBotMovement(MovementOwner::BossMechanic)) return true;
        }
        bot->InterruptNonMeleeSpells(false);
        // Reachability is individual: a failure for one player never removes a
        // point for the rest of the raid. There is deliberately no occupancy test.
        for (unsigned budget = 0; budget < 2; ++budget)
        {
            size_t const index = Nearest(state.points, bot->GetPositionX(), bot->GetPositionY(), member.rejected);
            if (index == state.points.size()) break;
            Point const& point = state.points[index];
            PathFinder finder(bot, true);
            if (!finder.calculate(point.x, point.y, point.z, false) || !finder.IsPathExecutable() || !finder.IsPathComplete())
            { member.rejected.insert(index); continue; }
            auto const& end = finder.getPath().back();
            if (std::hypot(end.x - point.x, end.y - point.y) > 0.5f)
            { member.rejected.insert(index); continue; }
            if (botmove::ExecutePath(bot, finder.getPath(), {}))
            { member.goal = index; member.spline = bot->movespline->GetId(); return true; }
            member.rejected.insert(index);
        }
        motion.HoldBotPosition(MovementOwner::BossMechanic);
        return true;
    }
}
