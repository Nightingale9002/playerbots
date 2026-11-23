#include "playerbot/EscapePathSafety.h"
#pragma once

#include "playerbot/playerbot.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/HazardModel.h"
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

    // [统一危险模型 2026-11-20] "一个候选源是否构成 CastAoe 危险"的唯一定义。
    //   castavoid::Tick 与 hazard::BuildHazards() 共用，避免两份判据漂移。
    inline bool AddCastSource(Player* bot, Unit* source, std::vector<Rule> const& rules,
        std::set<ObjectGuid>& seen, std::vector<Threat>& threats)
    {
        if (!bot || !source || !source->IsInWorld() || !source->IsAlive() || !source->IsInMap(bot)
            || !source->IsWithinDistInMap(bot, 80.0f) || !sServerFacade.IsHostileTo(bot, source)
            || !partypos::EngagedByParty(bot, source)
            || !seen.insert(source->GetObjectGuid()).second) return false;
        bool added = false;
        for (Rule const& rule : rules)
        {
            hazard::Hazard model;
            if (partypos::LiveMechanicCast(source, rule.spell)
                && hazard::CastHazard(bot, source, rule.spell, rule.radius, model))
            {
                threats.push_back({ source, rule });
                added = true;
            }
        }
        return added;
    }

    // Match Spell::CheckTarget's LOS origin/height and ignore-M2 policy.
    // Source-area spells use the victim's collision height at BOTH ends;
    // caster-to-unit LOS can claim cover that their damage ray does not have.
    inline bool SpellCovered(Player* bot, Threat const& threat, float x, float y, float z)
    {
        Spell* cast = partypos::LiveMechanicCast(threat.source, threat.rule.spell);
        if (!cast) return false;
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

    // 半径口径统一在 hazard 模型里（CastHazard 建半径 + Reach 补 2 码余量），
    //   与原 HazardAvoidanceRadius(bot, rule.radius + leeway + bot 身位) 逐值相等。
    inline float AvoidanceRadius(Player* bot, Threat const& threat)
    {
        hazard::Hazard model;
        if (!hazard::CastHazard(bot, threat.source, threat.rule.spell, threat.rule.radius, model))
            return threat.rule.radius;
        return hazard::Reach(model);
    }

    inline bool SafeAt(Player* bot, std::vector<Threat> const& threats, float x, float y, float z)
    {
        for (Threat const& t : threats)
        {
            hazard::Hazard model;
            if (!hazard::CastHazard(bot, t.source, t.rule.spell, t.rule.radius, model)) continue;
            if (!hazard::HazardBlocks(bot, model, x, y, z)) continue;
            // 断视线（break_los）豁免需要活的 Spell 目标解析，只能留在 castavoid 内；
            //   它是"覆盖 = 安全"的负向豁免，与几何/角色判定正交。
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
                if (!unit || !unit->IsInWorld() || !unit->IsAlive() || unit->IsInCombat()
                    || !ai::pullback::NeedsAggroClearance(unit)) continue;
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
        for (Threat const& t : threats) maxRadius = std::max(maxRadius, AvoidanceRadius(bot, t) + 0.75f);
        maxRadius = std::min(hazard::MaxEscapeRange, maxRadius);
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
                if (length <= hazard::MaxEscapeRange && length < bestLength) { bestLength = length; best = path; }
            }
        }
        return !best.empty();
    }

    struct CoverPlan
    {
        uint32 map = 0, instance = 0, at = 0;
        std::map<uint32, G3D::Vector3> destinations;
    };

    // All movable members use one actual safe patch. Human positions remain fixed
    // constraints. Every bot endpoint must retain real healer range and mutual LOS.
    inline bool SharedCoverDestination(Player* bot, std::vector<Threat> const& threats, G3D::Vector3& destination)
    {
        Group* group = bot->GetGroup();
        if (!group) return false;
        struct SharedPlan { std::mutex mutex; CoverPlan plan; };
        static std::mutex registryMutex;
        static std::map<uint32, std::shared_ptr<SharedPlan>> plans;
        std::shared_ptr<SharedPlan> shared;
        {
            std::lock_guard<std::mutex> lock(registryMutex);
            auto& entry=plans[group->GetId()];
            if(!entry)entry=std::make_shared<SharedPlan>();
            shared=entry;
        }
        std::lock_guard<std::mutex> planLock(shared->mutex);
        CoverPlan& plan = shared->plan;
        uint32 const now = WorldTimer::getMSTime();
        std::vector<Player*> members, healers;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || !member->IsAlive() || !member->IsInWorld() || !member->IsInMap(bot) || member->IsBeingTeleported()) continue;
            members.push_back(member);
            if (PlayerbotAI::IsHeal(member)) healers.push_back(member);
        }
        auto pointFor = [&](Player* member, G3D::Vector3 const& patch)
        { return member->GetPlayerbotAI() ? patch : G3D::Vector3(member->GetPositionX(),member->GetPositionY(),member->GetPositionZ()); };
        auto healingLinks = [&](G3D::Vector3 const& patch)
        {
            for (Player* healer : healers)
            {
                auto const h=pointFor(healer,patch);
                for (Player* member : members)
                {
                    auto const p=pointFor(member,patch);
                    float const range=partypos::UsableCombatRange(healer,member,partypos::ROLE_HEALER,false);
                    if ((p-h).squaredLength()>range*range || !bot->GetMap()->IsInLineOfSight(
                        h.x,h.y,h.z+healer->GetCollisionHeight(),p.x,p.y,p.z+member->GetCollisionHeight(),true)) return false;
                }
            }
            return true;
        };
        auto endpointValid = [&](Player* member,G3D::Vector3 const& p)
        {
            float z;
            return member->GetDistance(p.x, p.y, p.z, DIST_CALC_NONE) <= hazard::MaxEscapeRange * hazard::MaxEscapeRange
                && partypos::TerrainOK(member->GetMap(),member->GetPositionZ(),p.x,p.y,z)
                && fabsf(z-p.z)<=0.75f && SafeAt(member,threats,p.x,p.y,p.z)
                && partypos::SafeFromHazards(member,p.x,p.y)
                && partypos::SafeFromIdleHostiles(member,p.x,p.y,partypos::ScanHostiles(member,80.0f));
        };
        if (plan.map==bot->GetMapId() && plan.instance==bot->GetInstanceId() && !plan.destinations.empty())
        {
            auto const patch=plan.destinations.begin()->second;
            bool valid=healingLinks(patch);
            for (Player* member:members)
            {
                auto const p=pointFor(member,patch);
                valid=valid && endpointValid(member,p);
                if(!valid)break;
                G3D::Vector3 const current(member->GetPositionX(),member->GetPositionY(),member->GetPositionZ());
                if(member->GetPlayerbotAI() && (p-current).squaredLength()>0.0625f)
                {
                    PathFinder finder(member);
                    auto const idle=partypos::ScanHostiles(member,80.0f);
                    if(!finder.calculate(p.x,p.y,p.z)||(finder.getPathType()&(PATHFIND_NOPATH|PATHFIND_INCOMPLETE))) {valid=false;break;}
                    auto const& path=finder.getPath();
                    if(path.size()<2 || (path.back()-p).squaredLength()>0.25f || !endpointValid(member,path.back()) || !RemainingPathSafe(member,path,nullptr,&idle)) {valid=false;break;}
                }
            }
            auto const own=plan.destinations.find(bot->GetGUIDLow());
            if (valid && own!=plan.destinations.end()) { destination=own->second;return true; }
        }
        if (plan.at && WorldTimer::getMSTimeDiff(plan.at,now)<200) return false;
        plan=CoverPlan();plan.at=now;plan.map=bot->GetMapId();plan.instance=bot->GetInstanceId();
        if (members.empty()) return false;
        std::stable_sort(members.begin(),members.end(),[](Player* a,Player* b){return a->GetGUIDLow()<b->GetGUIDLow();});
        Player* anchor=healers.empty()?members.front():healers.front();
        float const ax=anchor->GetPositionX(),ay=anchor->GetPositionY(),az=anchor->GetPositionZ();
        float maxRadius=0;
        for(auto const& t:threats) maxRadius=std::max(maxRadius,AvoidanceRadius(bot,t)+0.75f);
        maxRadius=std::min(hazard::MaxEscapeRange,maxRadius);
        G3D::Vector3 best;
        float bestCost=std::numeric_limits<float>::max();bool found=false;
        for(float radius=0;radius<=maxRadius;radius+=1.5f)
            for(uint32 direction=0;direction<(radius==0?1u:32u);++direction)
            {
                float const angle=float(direction)*2.0f*float(M_PI)/32.0f;
                float const x=ax+radius*cosf(angle),y=ay+radius*sinf(angle);float z;
                if(!partypos::TerrainOK(bot->GetMap(),az,x,y,z))continue;
                G3D::Vector3 patch(x,y,z);
                if(!healingLinks(patch))continue;
                bool valid=true;float cost=0,worst=0;
                for(Player* member:members)
                {
                    auto const p=pointFor(member,patch);
                    if(!endpointValid(member,p)){valid=false;break;}
                    if(!member->GetPlayerbotAI())continue;
                    G3D::Vector3 const current(member->GetPositionX(),member->GetPositionY(),member->GetPositionZ());
                    if((p-current).squaredLength()<=0.0625f)continue;
                    PathFinder finder(member);
                    if(!finder.calculate(p.x,p.y,p.z)||(finder.getPathType()&(PATHFIND_NOPATH|PATHFIND_INCOMPLETE))){valid=false;break;}
                    auto const& path=finder.getPath();
                    auto const idle=partypos::ScanHostiles(member,80.0f);
                    if(path.size()<2||(path.back()-p).squaredLength()>0.25f||!endpointValid(member,path.back())||!RemainingPathSafe(member,path,nullptr,&idle)){valid=false;break;}
                    float length=0;
                    for(size_t i=1;i<path.size();++i)length+=(path[i]-path[i-1]).length();
                    cost+=length;worst=std::max(worst,length);
                }
                float const score=worst+0.01f*cost;
                if(valid && score<bestCost){bestCost=score;best=patch;found=true;}
            }
        if(!found)return false;
        for(Player* member:members)if(member->GetPlayerbotAI())plan.destinations[member->GetGUIDLow()]=best;
        auto const own=plan.destinations.find(bot->GetGUIDLow());
        if(own==plan.destinations.end())return false;
        destination=own->second;
        sLog.outError("[CAST-COVER-PARTY] group=%u map=%u inst=%u members=%u healers=%u cost=%.2f patch=%.2f,%.2f,%.2f",
            group->GetId(),bot->GetMapId(),bot->GetInstanceId(),uint32(members.size()),uint32(healers.size()),bestCost,best.x,best.y,best.z);
        return true;
    }

    // Movement is reserved only while actually escaping. At safe cover the
    // rotation/healing can run; CastCoverActive blocks ordinary chase separately.
    // This prevents ordinary chase/formation from bringing the bot straight back.
    inline bool Tick(PlayerbotAI* ai)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot || !bot->IsInWorld() || !bot->IsAlive()) return false;
        MotionMaster::MovementScope movementOwner(*bot->GetMotionMaster(), MovementOwner::CastAvoidance);
        if (!bot->GetMotionMaster()->CanChangeMovement()) return false;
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
                    AddCastSource(bot, source, rules, seen, threats);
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
            partypos::SetCastCover(bot,nullptr,0);
            return false;
        }
        bool const groupCover = bot->GetGroup() && std::any_of(threats.begin(), threats.end(), [](Threat const& t){ return t.rule.cover; });
        auto const coverThreat=std::find_if(threats.begin(),threats.end(),[](Threat const& t){return t.rule.cover;});
        if (groupCover) partypos::SetCastCover(bot,coverThreat->source,coverThreat->rule.spell);
        else partypos::SetCastCover(bot,nullptr,0);
        G3D::Vector3 groupDestination;
        bool const haveGroupDestination = groupCover && SharedCoverDestination(bot,threats,groupDestination);
        std::list<Unit*> const idle = partypos::ScanHostiles(bot, 80.0f);
        state->active = true;
        state->knownCasters.clear();
        for (Threat const& threat : threats) state->knownCasters.push_back(threat.source->GetObjectGuid());
        bool const safeHere = SafeAt(bot, threats, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ())
            && partypos::SafeFromIdleHostiles(bot, bot->GetPositionX(), bot->GetPositionY(), idle);
        bool const atGroupPatch = haveGroupDestination && (groupDestination-G3D::Vector3(bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ())).squaredLength()<=1.0f;
        if (safeHere && (!groupCover || atGroupPatch))
        {
            bot->GetMotionMaster()->HoldBotPosition(MovementOwner::CastAvoidance);
            if (state->spline && state->spline == bot->movespline->GetId() && !bot->movespline->Finalized()
                && bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::CastAvoidance))
            {
                ai->StopMoving(); bot->GetMotionMaster()->Clear(false);
            }
            state->spline=0; state->path.clear();
            return groupCover ? false : true;
        }
        if (groupCover && !haveGroupDestination)
        {
            if(state->spline && state->spline==bot->movespline->GetId() && !bot->movespline->Finalized())
            {
                ai->StopMoving();bot->GetMotionMaster()->Clear(false);
            }
            state->spline=0;state->path.clear();
            return false;
        }
        if (bot->IsFalling() || bot->hasUnitState(UNIT_STAT_PROPELLED) || ai->IsJumping()) return false;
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
            if (endSafe && routeSafe && (!groupCover || (end-groupDestination).squaredLength()<=0.0625f)) return true;
        }
        bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::CastAvoidance);
        if (state->lastSearch && WorldTimer::getMSTimeDiff(state->lastSearch, now) < 200) return false;
        state->lastSearch = now ? now : 1;
        Movement::PointsArray path;
        float length;
        bool found = false;
        if (groupCover)
        {
            PathFinder finder(bot);
            if (finder.calculate(groupDestination.x,groupDestination.y,groupDestination.z)
                && !(finder.getPathType()&(PATHFIND_NOPATH|PATHFIND_INCOMPLETE)))
            {
                path=finder.getPath();
                found=path.size()>=2 && (path.back()-groupDestination).squaredLength()<=0.25f
                    && SafeAt(bot,threats,path.back().x,path.back().y,path.back().z)
                    && partypos::SafeFromHazards(bot,path.back().x,path.back().y)
                    && RemainingPathSafe(bot,path,nullptr,&idle);
                length=0;
                for(size_t i=1;i<path.size();++i)length+=(path[i]-path[i-1]).length();
            }
        }
        else found=FindPath(bot, threats, path, length, &idle);
        found = found && length <= hazard::MaxEscapeRange;
        if (found)
        {
            bot->InterruptNonMeleeSpells(false);
            // A spline is not a movement generator. Keep the core idle base and
            // install FixedPathMovementGenerator through MotionMaster::MovePath;
            // clearing every generator then launching a raw spline empties the stack.
            // Escape is one-shot; cyclic paths reconnect to the unsafe origin.
            bot->GetMotionMaster()->MovePath(path, FORCED_MOVEMENT_RUN, false, false);
            if (!bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::CastAvoidance)) return false;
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
        return found;
    }
}
