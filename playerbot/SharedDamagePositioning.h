#pragma once

#include "playerbot/SharedDamagePolicy.h"
#include "playerbot/EncounterSpread.h"
#include "Spells/Spell.h"
#include "Spells/SpellAuras.h"
#include "Movement/MoveSpline.h"
#include <limits>
#include <map>
#include <mutex>
#include <tuple>

namespace ai::shareddamage
{
    struct Choice
    {
        partypos::Slot slot;
        ObjectGuid source;
        Phase phase = Phase::Preparing;
    };

    struct SourcePlan
    {
        MaNGOS::unique_weak_ptr<Spell> cast;
        bool casting = false;
        Phase phase = Phase::Preparing;
        Area area;
        spread::Point anchor;
        spread::Point sourceAt;
        bool anchored = false;
        uint32 remainingMs = 0;
        std::map<ObjectGuid, partypos::Slot> slots;
    };

    struct Plan
    {
        uint32 updatedAt = 0;
        std::map<ObjectGuid, SourcePlan> sources;
    };

    inline bool Melee(Player* member)
    {
        return !PlayerbotAI::IsTank(member) && member->GetPlayerbotAI()->IsMelee(member);
    }

    inline float ArrivalTolerance(Player* member)
    {
        return Melee(member) ? 0.05f : 0.5f;
    }

    inline float SpellRadius(SpellEntry const* spell)
    {
        float radius = 0;
        if (spell)
            for (uint8 effect = 0; effect < MAX_EFFECT_INDEX; ++effect)
                if (spell->Effect[effect] == SPELL_EFFECT_SCHOOL_DAMAGE)
                    if (SpellRadiusEntry const* entry = sSpellRadiusStore.LookupEntry(spell->EffectRadiusIndex[effect]))
                        radius = std::max(radius, GetSpellRadius(entry));
        return radius;
    }

    inline float StandOff(Player* member, Rule const& rule)
    {
        uint32 const auraId = member->GetMap()->IsRegularDifficulty() ? rule.aura : rule.heroicAura;
        SpellEntry const* aura = sSpellTemplate.LookupEntry<SpellEntry>(auraId);
        float radius = 0;
        if (aura)
            for (uint8 effect = 0; effect < MAX_EFFECT_INDEX; ++effect)
                radius = std::max(radius, SpellRadius(sSpellTemplate.LookupEntry<SpellEntry>(aura->EffectTriggerSpell[effect])));
        return Melee(member) ? radius + 0.15f
            : radius + member->GetObjectBoundingRadius() + hazard::HAZARD_MARGIN + 0.75f;
    }

    inline Area CastArea(Spell* cast, Rule const& rule)
    {
        Area area;
        area.radius = SpellRadius(cast->m_spellInfo);
        Unit* source = cast->GetCaster();
        Unit* target = cast->m_targets.getUnitTarget();
        if (rule.center == Center::Destination && (cast->m_targets.m_targetMask & TARGET_FLAG_DEST_LOCATION))
            cast->m_targets.getDestination(area.x, area.y, area.z);
        else
        {
            Unit* center = rule.center == Center::Caster ? source : target;
            if (!center) return {};
            area.x = center->GetPositionX(); area.y = center->GetPositionY(); area.z = center->GetPositionZ();
        }
        return area;
    }

    inline bool PendingDamage(Spell* cast, ObjectGuid member = ObjectGuid())
    {
        uint8 mask = 0;
        for (uint8 effect = 0; effect < MAX_EFFECT_INDEX; ++effect)
            if (cast->m_spellInfo->Effect[effect] == SPELL_EFFECT_SCHOOL_DAMAGE) mask |= 1u << effect;
        for (Spell::TargetInfo const& target : cast->GetTargetList())
            if ((!member || target.targetGUID == member) && !target.processed
                && (target.effectMask & mask & ~target.effectMaskProcessed)) return true;
        return false;
    }

    inline std::vector<Player*> Members(Player* bot)
    {
        std::vector<Player*> members;
        auto add = [&](Player* member)
        {
            if (member && member->IsAlive() && member->IsInWorld() && member->IsInMap(bot)
                && !member->IsBeingTeleported() && member->GetPlayerbotAI()) members.push_back(member);
        };
        if (Group* group = bot->GetGroup())
        {
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next()) add(ref->getSource());
        }
        else add(bot);
        std::sort(members.begin(), members.end(), [](Player* left, Player* right)
            { return left->GetObjectGuid() < right->GetObjectGuid(); });
        return members;
    }

    inline bool SafePoint(Player* member, Unit* source, spread::Point& point,
        std::list<Unit*> const& hostiles)
    {
        Rule const* rule = FindRule(source->GetMapId(), source->GetEntry());
        if (!PlayerbotAI::IsTank(member) && std::hypot(point.x - source->GetPositionX(), point.y - source->GetPositionY())
            < StandOff(member, *rule) - 0.05f) return false;
        if (!partypos::TerrainOK(member->GetMap(), member->GetPositionZ(), point.x, point.y, point.z)
            || !partypos::SafeFromHazards(member, point.x, point.y)
            || !partypos::SafeFromIdleHostiles(member, point.x, point.y, hostiles)) return false;
        float const height = member->GetCollisionHeight();
        return member->GetMap()->IsInLineOfSight(point.x, point.y, point.z + height,
            source->GetPositionX(), source->GetPositionY(), source->GetPositionZ() + source->GetCollisionHeight(), false);
    }

    inline bool Route(Player* member, Unit* source, spread::Point const& goal,
        Movement::PointsArray& path, float& length, std::list<Unit*> const& hostiles)
    {
        float const tolerance = ArrivalTolerance(member) * 0.5f;
        if (spread::Route(member, goal, path, length, tolerance)
            && castavoid::RemainingPathSafe(member, path, nullptr, &hostiles)) return true;
        Rule const* rule = source ? FindRule(source->GetMapId(), source->GetEntry()) : nullptr;
        if (!rule) return false;
        Movement::PointsArray best;
        float shortest = std::numeric_limits<float>::max();
        float const radius = StandOff(member, *rule) + 1.0f;
        for (int direction : { -1, 1 })
        {
            auto const points = DetourPoints(spread::At(source), spread::At(member), goal, radius, direction);
            Movement::PointsArray candidate{ G3D::Vector3(member->GetPositionX(), member->GetPositionY(), member->GetPositionZ()) };
            float cost = 0;
            bool valid = true;
            for (spread::Point const& point : points)
            {
                G3D::Vector3 const destination(point.x, point.y, point.z);
                if ((candidate.back() - destination).squaredLength() <= 0.01f) continue;
                PathFinder finder(member);
                if (!finder.calculate(candidate.back(), destination)
                    || !finder.IsPathExecutable() || !finder.IsPathComplete()) { valid = false; break; }
                auto const& segment = finder.getPath();
                if (segment.size() < 2 || (segment.back() - destination).squaredLength() > tolerance * tolerance)
                { valid = false; break; }
                for (size_t index = 1; index < segment.size(); ++index)
                {
                    if (!castavoid::SegmentSafe(member, candidate.back(), segment[index], nullptr, &hostiles))
                    { valid = false; break; }
                    cost += (segment[index] - candidate.back()).length();
                    candidate.push_back(segment[index]);
                }
                if (!valid) break;
            }
            if (valid && cost < shortest) { best = std::move(candidate); shortest = cost; }
        }
        if (best.empty()) return false;
        path = std::move(best); length = shortest;
        return true;
    }

    inline bool FindPoint(Player* member, Unit* source, SourcePlan const& state, Spell* cast,
        std::list<Unit*> const& hostiles, partypos::Slot& slot)
    {
        auto accept = [&](spread::Point point, bool route)
        {
            if (!SafePoint(member, source, point, hostiles)
                || (cast && !Contains(state.area, point.x, point.y, point.z))) return false;
            if (!cast && Melee(member))
            {
                float const reach = member->GetCombinedCombatReach(source, true) - 0.05f;
                if (source->GetDistance(point.x, point.y, point.z, DIST_CALC_NONE) > reach * reach) return false;
            }
            if (route)
            {
                Movement::PointsArray path;
                float length = 0;
                if (!Route(member, source, point, path, length, hostiles)) return false;
                if (cast && !CanArrive(length, member->GetSpeed(MOVE_RUN), cast->GetCastedTime())) return false;
            }
            slot.guid = member->GetGUIDLow(); slot.role = partypos::ROLE_NONE;
            slot.x = point.x; slot.y = point.y; slot.z = point.z;
            return true;
        };
        auto const old = state.slots.find(member->GetObjectGuid());
        spread::Point anchor = state.anchor;
        if (Melee(member))
        {
            float const angle = std::atan2(anchor.y - source->GetPositionY(), anchor.x - source->GetPositionX());
            float const radius = StandOff(member, *FindRule(source->GetMapId(), source->GetEntry()));
            anchor.x = source->GetPositionX() + radius * std::cos(angle);
            anchor.y = source->GetPositionY() + radius * std::sin(angle);
        }
        if (old != state.slots.end())
        {
            spread::Point point{ old->second.x, old->second.y, old->second.z };
            if ((cast || spread::Distance(point, anchor) <= 2.5f)
                && accept(point, spread::Distance(spread::At(member), point) > ArrivalTolerance(member))) return true;
        }
        if (cast && accept(spread::At(member), false)) return true;
        if (cast && cast->getState() != SPELL_STATE_CASTING) return false;
        if (cast)
        {
            float const dx = member->GetPositionX() - state.area.x, dy = member->GetPositionY() - state.area.y;
            float const dz = member->GetPositionZ() - state.area.z;
            float const distance = std::sqrt(dx * dx + dy * dy + dz * dz);
            float const fraction = distance > 0 ? std::min(1.0f, (state.area.radius - 1.0f) / distance) : 0;
            spread::Point nearest{ state.area.x + dx * fraction, state.area.y + dy * fraction, state.area.z + dz * fraction };
            if (accept(nearest, true)) return true;
        }
        spread::Point center = cast ? spread::Point{ state.area.x, state.area.y, state.area.z } : anchor;
        if (cast)
        {
            float const dx = center.x - source->GetPositionX(), dy = center.y - source->GetPositionY();
            float const distance = std::hypot(dx, dy);
            Rule const* rule = FindRule(source->GetMapId(), source->GetEntry());
            float const outside = StandOff(member, *rule);
            if (distance < outside)
            {
                float const angle = distance > 0.1f ? std::atan2(dy, dx)
                    : std::atan2(state.anchor.y - source->GetPositionY(), state.anchor.x - source->GetPositionX());
                center.x = source->GetPositionX() + outside * std::cos(angle);
                center.y = source->GetPositionY() + outside * std::sin(angle);
            }
        }
        if (accept(center, true)) return true;
        for (float radius : { 0.75f, 1.5f, 2.25f })
            for (uint32 sample = 0; sample < 16; ++sample)
            {
                float const angle = float(sample) * spread::Pi / 8.0f;
                spread::Point point{ center.x + radius * std::cos(angle), center.y + radius * std::sin(angle), center.z };
                if (accept(point, true)) return true;
            }
        return false;
    }

    inline void Update(Player* bot, Plan& plan)
    {
        auto const members = Members(bot);
        auto const hostiles = partypos::ScanHostiles(bot, 80.0f);
        for (Unit* source : hostiles)
            if (FindRule(source->GetMapId(), source->GetEntry()) && source->IsAlive()
                && partypos::EngagedByParty(bot, source)) plan.sources.try_emplace(source->GetObjectGuid());
        for (auto entry = plan.sources.begin(); entry != plan.sources.end();)
        {
            Unit* source = bot->GetPlayerbotAI()->GetUnit(entry->first);
            if (!source || !source->IsInWorld() || !source->IsInMap(bot))
            { entry = plan.sources.erase(entry); continue; }
            SourcePlan& state = entry->second;
            Rule const* rule = FindRule(source->GetMapId(), source->GetEntry());
            Spell* live = partypos::LiveMechanicCast(source, rule->spell);
            if (!live) live = partypos::LiveMechanicCast(source, rule->heroicSpell);
            {
                auto previous = state.cast.lock();
                if (live && (!previous || previous.get() != live))
                {
                    state.cast = live->GetWeakPtr();
                    state.casting = true;
                    sLog.outDetail("[SHARED-DAMAGE] begin source=%s spell=%u instance=%u", source->GetGuidStr().c_str(),
                        live->m_spellInfo->Id, source->GetInstanceId());
                }
            }
            auto held = state.cast.lock();
            bool const casting = held && held->getState() == SPELL_STATE_CASTING;
            bool const impact = held && HoldsImpact(true, held->getState() == SPELL_STATE_FINISHED, PendingDamage(held.get()));
            if (state.casting && !casting && !impact)
            {
                sLog.outDetail("[SHARED-DAMAGE] release source=%s instance=%u", source->GetGuidStr().c_str(), source->GetInstanceId());
                state.cast = MaNGOS::unique_weak_ptr<Spell>();
                state.casting = false;
            }
            if ((!source->IsAlive() && !impact) || (!state.casting && !partypos::EngagedByParty(bot, source)))
            { entry = plan.sources.erase(entry); continue; }
            Phase const previousPhase = state.phase;
            state.phase = casting ? Phase::Casting : impact ? Phase::Impact : Phase::Preparing;
            if (state.phase == Phase::Impact && previousPhase != Phase::Impact)
                sLog.outDetail("[SHARED-DAMAGE] flight source=%s spell=%u instance=%u targets=%u", source->GetGuidStr().c_str(),
                    held->m_spellInfo->Id, source->GetInstanceId(), uint32(held->GetTargetList().size()));
            state.remainingMs = casting ? held->GetCastedTime() : 0;
            Spell* cast = state.casting ? held.get() : nullptr;
            if (cast) state.area = CastArea(cast, *rule);
            if (!state.casting && (!source->GetVictim() || !source->CanReachWithMeleeAttack(source->GetVictim())))
            { state.slots.clear(); ++entry; continue; }
            if (!state.anchored || spread::Distance(state.sourceAt, spread::At(source)) > 1.0f)
            {
                Unit* tank = source->GetVictim();
                if (!tank) { entry = plan.sources.erase(entry); continue; }
                float const angle = std::atan2(tank->GetPositionY() - source->GetPositionY(), tank->GetPositionX() - source->GetPositionX());
                float radius = 0;
                for (Player* member : members)
                {
                    float minimum = 0;
                    if (member->getClass() == CLASS_HUNTER)
                        member->GetPlayerbotAI()->GetSpellRange("auto shot", nullptr, &minimum, source);
                    radius = std::max(radius, std::max(StandOff(member, *rule), minimum + 0.25f));
                }
                state.anchor = { source->GetPositionX() + radius * std::cos(angle),
                    source->GetPositionY() + radius * std::sin(angle), source->GetPositionZ() };
                state.sourceAt = spread::At(source);
                state.anchored = true;
            }
            std::map<ObjectGuid, partypos::Slot> slots;
            for (Player* member : members)
            {
                if (!member->IsWithinDistInMap(source, 80.0f)) continue;
                if (state.phase == Phase::Impact)
                {
                    if (!PendingDamage(held.get(), member->GetObjectGuid())) continue;
                    auto const previous = state.slots.find(member->GetObjectGuid());
                    partypos::Slot slot;
                    if (previous != state.slots.end()) slot = previous->second;
                    else { slot.guid = member->GetGUIDLow(); slot.x = member->GetPositionX(); slot.y = member->GetPositionY(); slot.z = member->GetPositionZ(); }
                    slots.emplace(member->GetObjectGuid(), slot);
                    continue;
                }
                if (PlayerbotAI::IsTank(member) && source->GetVictim() == member)
                {
                    if (casting && Contains(state.area, member->GetPositionX(), member->GetPositionY(), member->GetPositionZ()))
                    {
                        partypos::Slot slot;
                        slot.guid = member->GetGUIDLow(); slot.role = partypos::ROLE_TANK;
                        slot.x = member->GetPositionX(); slot.y = member->GetPositionY(); slot.z = member->GetPositionZ();
                        slots.emplace(member->GetObjectGuid(), slot);
                    }
                    continue;
                }
                partypos::Slot slot;
                if (FindPoint(member, source, state, cast, hostiles, slot)) slots.emplace(member->GetObjectGuid(), slot);
            }
            state.slots.swap(slots);
            ++entry;
        }
    }

    inline bool GetChoice(Player* bot, Choice& choice)
    {
        if (!bot || !bot->IsInWorld() || !bot->IsAlive() || bot->IsBeingTeleported()
            || !bot->GetPlayerbotAI() || !EnabledMap(bot->GetMapId())) return false;
        using Key = std::tuple<uint32, uint32, ObjectGuid>;
        static std::mutex mutex;
        static std::map<Key, Plan> plans;
        uint32 const now = WorldTimer::getMSTime();
        Key const key{ bot->GetMapId(), bot->GetInstanceId(), bot->GetGroup() ? bot->GetGroup()->GetObjectGuid() : bot->GetObjectGuid() };
        std::lock_guard<std::mutex> lock(mutex);
        for (auto entry = plans.begin(); entry != plans.end();)
            if (WorldTimer::getMSTimeDiff(entry->second.updatedAt, now) > 60000) entry = plans.erase(entry);
            else ++entry;
        Plan& plan = plans[key];
        if (!plan.updatedAt || WorldTimer::getMSTimeDiff(plan.updatedAt, now) >= 100)
        { Update(bot, plan); plan.updatedAt = now ? now : 1; }
        int priority = -1;
        uint32 earliest = std::numeric_limits<uint32>::max();
        bool found = false;
        for (auto const& entry : plan.sources)
        {
            auto const slot = entry.second.slots.find(bot->GetObjectGuid());
            if (slot == entry.second.slots.end()) continue;
            int const nextPriority = int(entry.second.phase);
            uint32 const remaining = entry.second.remainingMs;
            if (nextPriority < priority || (nextPriority == priority && remaining >= earliest)) continue;
            priority = nextPriority; earliest = remaining; found = true;
            choice = { slot->second, entry.first, entry.second.phase };
        }
        return found;
    }

    struct Motion
    {
        spread::Point goal;
        Movement::PointsArray path;
        uint32 spline = 0;
    };

    inline std::mutex& MotionMutex() { static std::mutex mutex; return mutex; }
    inline std::map<ObjectGuid, Motion>& Motions() { static std::map<ObjectGuid, Motion> motions; return motions; }

    inline void TrackRoute(Player* bot, Movement::PointsArray const& path)
    {
        std::lock_guard<std::mutex> lock(MotionMutex());
        Motion& motion = Motions()[bot->GetObjectGuid()];
        motion.path = path;
        motion.spline = bot->movespline->GetId();
    }

    inline bool RouteSafe(Player* bot, std::list<Unit*> const& hostiles)
    {
        Movement::PointsArray path;
        {
            std::lock_guard<std::mutex> lock(MotionMutex());
            auto const motion = Motions().find(bot->GetObjectGuid());
            if (motion == Motions().end() || motion->second.spline != bot->movespline->GetId()) return false;
            path = motion->second.path;
        }
        return castavoid::RemainingPathSafe(bot, path, nullptr, &hostiles);
    }

    inline bool Maintain(Player* bot, Choice& choice)
    {
        bool const active = GetChoice(bot, choice);
        std::lock_guard<std::mutex> lock(MotionMutex());
        auto old = Motions().find(bot->GetObjectGuid());
        if (!active)
        {
            if (old != Motions().end())
            {
                G3D::Vector3 const goal(old->second.goal.x, old->second.goal.y, old->second.goal.z);
                if (bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::BossMechanic)
                    && (bot->movespline->FinalDestination() - goal).squaredLength() <= 0.25f)
                    bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::BossMechanic);
                Motions().erase(old);
            }
            return false;
        }
        Motions()[bot->GetObjectGuid()].goal = { choice.slot.x, choice.slot.y, choice.slot.z };
        float const tolerance = ArrivalTolerance(bot);
        if (!bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::BossMechanic)
            || bot->GetDistance(choice.slot.x, choice.slot.y, choice.slot.z, DIST_CALC_NONE) <= tolerance * tolerance)
            bot->GetMotionMaster()->HoldBotPosition(MovementOwner::BossMechanic);
        return true;
    }
}
