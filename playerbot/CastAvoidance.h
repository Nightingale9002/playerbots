#include "playerbot/EscapePathSafety.h"
#pragma once

#include "playerbot/playerbot.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "Grids/GridNotifiers.h"
#include "Grids/GridNotifiersImpl.h"
#include "Grids/CellImpl.h"
#include "MotionGenerators/PathFinder.h"
#include "Movement/MoveSplineInit.h"
#include "Movement/MoveSpline.h"
#include <mutex>
#include <memory>
#include <limits>

// FSM-owned, data-driven defensive movement for an active enemy cast. No Boss IDs.
namespace castavoid
{
    struct Rule { uint32 spell = 0; float radius = 0; bool cover = false; };
    struct RuleCache { uint32 loadedAt = 0; std::vector<Rule> rules; };
    inline std::vector<Rule> Rules(uint32 map)
    {
        static std::mutex mutex;
        static std::map<uint32, RuleCache> cache;
        static int hasCoverColumn = -1;
        std::lock_guard<std::mutex> lock(mutex);
        RuleCache& c = cache[map];
        uint32 const now = WorldTimer::getMSTime();
        if (c.loadedAt && WorldTimer::getMSTimeDiff(c.loadedAt, now) < 300000) return c.rules;
        if (hasCoverColumn < 0)
        {
            std::unique_ptr<QueryResult> column = CharacterDatabase.Query("SHOW COLUMNS FROM `ai_playerbot_avoid_spell` LIKE 'break_los'");
            hasCoverColumn = column ? 1 : 0;
        }
        // Sentinel distinguishes a successful empty configuration from a query failure.
        std::unique_ptr<QueryResult> rows = hasCoverColumn ? CharacterDatabase.PQuery(
            "SELECT `spell_id`,`radius`,`break_los` FROM `ai_playerbot_avoid_spell` WHERE `map`='%u' UNION ALL SELECT 0,0,0", map) : CharacterDatabase.PQuery(
            "SELECT `spell_id`,`radius`,0 FROM `ai_playerbot_avoid_spell` WHERE `map`='%u' UNION ALL SELECT 0,0,0", map);
        if (!rows) return c.rules;
        std::vector<Rule> next;
        do
        {
            Field* f = rows->Fetch();
            Rule r; r.spell = f[0].GetUInt32(); r.radius = f[1].GetFloat(); r.cover = f[2].GetBool();
            if (r.spell && std::isfinite(r.radius) && r.radius > 0 && r.radius <= 120) next.push_back(r);
        } while (rows->NextRow());
        c.rules.swap(next); c.loadedAt = now ? now : 1;
        if (!c.rules.empty()) sLog.outError("[CAST-AVOID] map=%u loaded=%u coverColumn=%u", map, uint32(c.rules.size()), uint32(hasCoverColumn));
        return c.rules;
    }

    struct Threat { Unit* source; Rule rule; };
    struct State
    {
        uint32 spline = 0, lastSearch = 0, lastLog = 0;
        bool active = false;
        Movement::PointsArray path;
        std::vector<ObjectGuid> knownCasters;
    };
    inline std::shared_ptr<State> GetState(uint32 guid)
    {
        static std::mutex mutex;
        static std::map<uint32, std::shared_ptr<State>> states;
        std::lock_guard<std::mutex> lock(mutex);
        auto& state = states[guid];
        if (!state) state = std::make_shared<State>();
        return state;
    }

    // Match Spell::CheckTarget's LOS origin/height and ignore-M2 policy.
    // Source-area spells use the victim's collision height at BOTH ends;
    // caster-to-unit LOS can claim cover that their damage ray does not have.
    inline bool SpellCovered(Player* bot, Threat const& threat, float x, float y, float z)
    {
        Spell* cast = threat.source->GetCurrentSpell(CURRENT_GENERIC_SPELL);
        if (!cast) cast = threat.source->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
        if (!cast || cast->m_spellInfo->Id != threat.rule.spell) return false;
        bool checked = false;
        for (uint8 index = 0; index < MAX_EFFECT_INDEX; ++index)
        {
            if (!cast->m_spellInfo->Effect[index]) continue;
            SpellEffectIndex const effect = SpellEffectIndex(index);
            uint32 const targets[] = { cast->m_spellInfo->EffectImplicitTargetA[index],
                cast->m_spellInfo->EffectImplicitTargetB[index] };
            for (uint8 side = 0; side < 2; ++side)
            {
                if (targets[side] >= MAX_SPELL_TARGETS) return false;
                auto const& info = SpellTargetInfoTable[targets[side]];
                if (info.type != TARGET_TYPE_UNIT || info.filter != TARGET_HARMFUL) continue;
                if (IsIgnoreLosSpellEffect(cast->m_spellInfo, effect, side != 0)) return false;
                float sx, sy, sz;
                float const height = bot->GetCollisionHeight();
                switch (info.los)
                {
                    case TARGET_LOS_SRC:
                        // TARGET_LOCATION_CASTER_SRC is resolved by SetTargetMap
                        // at impact, not necessarily populated while casting.
                        if (targets[0] == TARGET_LOCATION_CASTER_SRC || targets[1] == TARGET_LOCATION_CASTER_SRC)
                        {
                            WorldObject* origin = cast->GetCastingObject();
                            if (!origin) return false;
                            origin->GetPosition(sx, sy, sz);
                        }
                        else
                        {
                            if (!(cast->m_targets.m_targetMask & TARGET_FLAG_SOURCE_LOCATION)) return false;
                            cast->m_targets.getSource(sx, sy, sz);
                        }
                        sz += height;
                        break;
                    case TARGET_LOS_DEST:
                        if (!(cast->m_targets.m_targetMask & TARGET_FLAG_DEST_LOCATION)) return false;
                        cast->m_targets.getDestination(sx, sy, sz); sz += height; break;
                    case TARGET_LOS_CASTER:
                        threat.source->GetPosition(sx, sy, sz);
                        sz += threat.source->GetCollisionHeight();
                        break;
                    default: return false;
                }
                if (bot->GetMap()->IsInLineOfSight(x, y, z + height, sx, sy, sz, true)) return false;
                checked = true;
            }
        }
        return checked;
    }

    inline bool SafeAt(Player* bot, std::vector<Threat> const& threats, float x, float y, float z)
    {
        for (Threat const& t : threats)
        {
            float const dx = x - t.source->GetPositionX(), dy = y - t.source->GetPositionY(), dz = z - t.source->GetPositionZ();
            float const radius = t.rule.radius + 1.0f;
            if (dx * dx + dy * dy + dz * dz >= radius * radius) continue;
            if (t.rule.cover && SpellCovered(bot, t, x, y, z)) continue;
            return false;
        }
        return true;
    }

    inline bool SegmentSafe(Player* bot, G3D::Vector3 const& a, G3D::Vector3 const& b, char const** failure = nullptr, std::list<Unit*> const* idle = nullptr)
    {
        if (idle)
            for (Unit* unit : *idle)
            {
                if (!unit || !unit->IsInWorld() || !unit->IsAlive() || unit->IsInCombat()) continue;
                if (!ai::pathsafety::NonIntrudingSegment2D(a.x, a.y, b.x, b.y,
                    unit->GetPositionX(), unit->GetPositionY(), unit->GetCombatReach() + partypos::IDLE_MOB_MARGIN))
                { if (failure) *failure = "idle-add"; return false; }
            }
        if (!partypos::PathSafeFromHazards(bot, a.x, a.y, a.z, b.x, b.y, b.z))
        { if (failure) *failure = "hazard"; return false; }
        float const bodyHeight = bot->GetCollisionHeight();
        if (!bot->GetMap()->IsInLineOfSight(a.x, a.y, a.z + bodyHeight, b.x, b.y, b.z + bodyHeight, false))
        { if (failure) *failure = "segment-los"; return false; }
        float const length = (b - a).length();
        uint32 const n = std::max(1u, uint32(std::ceil(length)));
        for (uint32 i = 1; i <= n; ++i)
        {
            float const f = float(i) / n;
            float ground;
            if (!partypos::TerrainOK(bot->GetMap(), a.z + (b.z - a.z) * f,
                a.x + (b.x - a.x) * f, a.y + (b.y - a.y) * f, ground))
            {
                if (failure)
                {
                    *failure = "terrain";
                    float const px = a.x + (b.x - a.x) * f;
                    float const py = a.y + (b.y - a.y) * f;
                    float const pz = a.z + (b.z - a.z) * f;
                    sLog.outError("[CAST-AVOID-TERRAIN] bot=%s probe=%.3f,%.3f,%.3f ground=%.3f jumping=%u falling=%u",
                        bot->GetName(), px, py, pz, bot->GetMap()->GetHeight(px, py, pz, true),
                        uint32(bot->GetPlayerbotAI()->IsJumping()), uint32(bot->IsFalling()));
                }
                return false;
            }
        }
        return true;
    }

    inline bool RemainingPathSafe(Player* bot, Movement::PointsArray const& path, char const** failure = nullptr, std::list<Unit*> const* idle = nullptr)
    {
        if (path.size() < 2) return false;
        G3D::Vector3 current(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
        size_t segment = 0;
        float nearest = std::numeric_limits<float>::max();
        for (size_t i = 1; i < path.size(); ++i)
        {
            G3D::Vector3 const v = path[i] - path[i - 1];
            float const vv = v.squaredLength();
            float const f = vv > 0 ? std::max(0.0f, std::min(1.0f, (current - path[i - 1]).dot(v) / vv)) : 0;
            float const d = (current - (path[i - 1] + v * f)).squaredLength();
            if (d < nearest) { nearest = d; segment = i; }
        }
        G3D::Vector3 from = current;
        for (size_t i = segment; i < path.size(); ++i)
        {
            if (!SegmentSafe(bot, from, path[i], failure, idle))
            {
                if (failure)
                    sLog.outError("[CAST-AVOID-SEGMENT] bot=%s reason=%s segment=%u from=%.3f,%.3f,%.3f to=%.3f,%.3f,%.3f aiJump=%u motionJump=%u falling=%u",
                        bot->GetName(), *failure, uint32(i), from.x, from.y, from.z,
                        path[i].x, path[i].y, path[i].z, uint32(bot->GetPlayerbotAI()->IsJumping()),
                        uint32(bot->GetPlayerbotAI()->IsJumping()), uint32(bot->IsFalling()));
                return false;
            }
            from = path[i];
        }
        return true;
    }

    inline bool FindPath(Player* bot, std::vector<Threat> const& threats, Movement::PointsArray& best, float& bestLength, std::list<Unit*> const* idle = nullptr)
    {
        best.clear(); bestLength = std::numeric_limits<float>::max();
        float maxRadius = 0;
        for (Threat const& t : threats) maxRadius = std::max(maxRadius, t.rule.radius + 2.0f);
        maxRadius = std::min(60.0f, maxRadius);
        float const away = std::atan2(bot->GetPositionY() - threats.front().source->GetPositionY(), bot->GetPositionX() - threats.front().source->GetPositionX());
        for (float r = 0.75f; r <= maxRadius && r <= bestLength + 0.1f; r += 0.75f)
        {
            for (uint32 i = 0; i < 32; ++i)
            {
                float const angle = away + float(i) * float(2.0 * M_PI / 32.0);
                float const x = bot->GetPositionX() + r * std::cos(angle), y = bot->GetPositionY() + r * std::sin(angle);
                float z;
                if (!partypos::TerrainOK(bot->GetMap(), bot->GetPositionZ(), x, y, z)
                    || !SafeAt(bot, threats, x, y, z) || !partypos::SafeFromHazards(bot, x, y)
                    || (idle && !partypos::SafeFromIdleHostiles(bot, x, y, *idle))) continue;
                PathFinder pf(bot);
                if (!pf.calculate(x, y, z) || (pf.getPathType() & (PATHFIND_NOPATH | PATHFIND_INCOMPLETE))) continue;
                Movement::PointsArray const& path = pf.getPath();
                if (path.size() < 2 || (path.back() - G3D::Vector3(x, y, z)).squaredLength() > 1.0f
                    || !RemainingPathSafe(bot, path, nullptr, idle)) continue;
                G3D::Vector3 const& endpoint = path.back();
                if (!SafeAt(bot, threats, endpoint.x, endpoint.y, endpoint.z)
                    || !partypos::SafeFromHazards(bot, endpoint.x, endpoint.y)
                    || (idle && !partypos::SafeFromIdleHostiles(bot, endpoint.x, endpoint.y, *idle))) continue;
                float length = 0;
                for (size_t j = 1; j < path.size(); ++j) length += (path[j] - path[j - 1]).length();
                if (length < bestLength) { bestLength = length; best = path; }
            }
        }
        return !best.empty();
    }

    // true reserves movement/rotation for this cast, even after reaching cover.
    // This prevents ordinary chase/formation from bringing the bot straight back.
    inline bool Tick(PlayerbotAI* ai)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot || !bot->IsInWorld() || !bot->IsAlive()) return false;
        std::shared_ptr<State> state = GetState(bot->GetGUIDLow());
        std::vector<Threat> threats;
        if (bot->IsInCombat())
        {
            auto const rules = Rules(bot->GetMapId());
            if (!rules.empty())
            {
                std::set<ObjectGuid> seen;
                auto addSource = [&](Unit* source)
                {
                    if (!source || !source->IsInWorld() || !source->IsAlive() || !source->IsInMap(bot)
                        || !source->IsWithinDistInMap(bot, 80.0f) || !sServerFacade.IsHostileTo(bot, source)
                        || !seen.insert(source->GetObjectGuid()).second) return;
                    Spell* spell = source->GetCurrentSpell(CURRENT_GENERIC_SPELL);
                    if (!spell) spell = source->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
                    if (!spell) return;
                    for (Rule const& rule : rules)
                        if (spell->m_spellInfo->Id == rule.spell) threats.push_back({ source, rule });
                };
                // Keep an observed/engaged cast while behind its pillar; a fresh
                // LOS-only scan would release cover and immediately chase back out.
                for (ObjectGuid const& guid : state->knownCasters) addSource(ai->GetUnit(guid));
                addSource(bot->GetVictim());
                if (bot->GetGroup())
                    for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
                    {
                        Player* member = ref->getSource();
                        if (member && member->IsAlive() && member->IsInMap(bot)) addSource(member->GetVictim());
                    }
                std::list<Unit*> units;
                MaNGOS::AnyUnfriendlyUnitInObjectRangeCheck check(bot, 80.0f);
                MaNGOS::UnitListSearcher<MaNGOS::AnyUnfriendlyUnitInObjectRangeCheck> searcher(units, check);
                Cell::VisitAllObjects(bot, searcher, 80.0f);
                for (Unit* source : units) addSource(source);
            }
        }
        if (threats.empty())
        {
            if (state->active && state->spline && !bot->movespline->Finalized() && bot->movespline->GetId() == state->spline)
                ai->StopMoving();
            *state = State();
            return false;
        }
        std::list<Unit*> const idle = partypos::ScanHostiles(bot, 80.0f);
        state->active = true;
        state->knownCasters.clear();
        for (Threat const& threat : threats) state->knownCasters.push_back(threat.source->GetObjectGuid());
        if (SafeAt(bot, threats, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ())
            && partypos::SafeFromIdleHostiles(bot, bot->GetPositionX(), bot->GetPositionY(), idle))
        {
            if (bot->IsMoving()) ai->StopMoving();
            return true;
        }
        bot->InterruptNonMeleeSpells(false);
        uint32 const now = WorldTimer::getMSTime();
        uint32 const priorSpline = state->spline, actualSpline = bot->movespline->GetId();
        bool const priorFinished = bot->movespline->Finalized();
        uint32 const priorMotion = bot->GetMotionMaster()->GetCurrentMovementGeneratorType();
        bool endSafe = false, routeSafe = false;
        char const* routeFailure = "not-checked";
        if (priorSpline && actualSpline == priorSpline && !priorFinished && !state->path.empty())
        {
            G3D::Vector3 const& end = state->path.back();
            endSafe = SafeAt(bot, threats, end.x, end.y, end.z)
                && partypos::SafeFromIdleHostiles(bot, end.x, end.y, idle);
            routeSafe = RemainingPathSafe(bot, state->path, &routeFailure, &idle);
            if (endSafe && routeSafe) return true;
        }
        if (bot->IsMoving()) ai->StopMoving();
        if (state->lastSearch && WorldTimer::getMSTimeDiff(state->lastSearch, now) < 200) return true;
        state->lastSearch = now ? now : 1;
        Movement::PointsArray path;
        float length;
        bool const found = FindPath(bot, threats, path, length, &idle);
        if (found)
        {
            // A spline is not a movement generator. Keep the core idle base and
            // install FixedPathMovementGenerator through MotionMaster::MovePath;
            // clearing every generator then launching a raw spline empties the stack.
            bot->GetMotionMaster()->Clear(true, true);
            // Escape is one-shot; cyclic paths reconnect to the unsafe origin.
            bot->GetMotionMaster()->MovePath(path, FORCED_MOVEMENT_RUN, false, false);
            state->path = path;
            state->spline = bot->movespline->GetId();
        }
        if (!state->lastLog || WorldTimer::getMSTimeDiff(state->lastLog, now) >= 1000)
        {
            state->lastLog = now ? now : 1;
            sLog.outError("[CAST-AVOID-OWNER] bot=%s expectedSpline=%u actualSpline=%u finished=%u motion=%u cachedPoints=%u endSafe=%u routeSafe=%u speed=%.2f reason=%s",
                bot->GetName(), priorSpline, actualSpline, uint32(priorFinished), priorMotion, uint32(state->path.size()), uint32(endSafe), uint32(routeSafe), bot->GetSpeed(MOVE_RUN), routeFailure);
            sLog.outError("[CAST-AVOID] bot=%s spell=%u map=%u inst=%u cover=%u found=%u path=%.2f",
                bot->GetName(), threats.front().rule.spell, bot->GetMapId(), bot->GetInstanceId(), uint32(threats.front().rule.cover), uint32(found), found ? length : 0.0f);
        }
        return true;
    }
}
