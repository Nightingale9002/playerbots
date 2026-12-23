#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/EncounterTerrainGrid.h"
#include "playerbot/PullbackSafety.h"

#include <chrono>
#include <memory>
#include <tuple>

namespace
{
    struct TacticalRouteSweep
    {
        struct MemberRoutes
        {
            float x = 0, y = 0, z = 0;
            std::map<std::tuple<float, float, float>, bool> checked;
        };
        uint32 lastUsed = 0;
        std::map<uint32, MemberRoutes> members;
        size_t firstMember = 0;
        std::map<uint32, partypos::Slot> assigned;
        // Complete per-member domains survive a budget yield, never a solve.
        std::map<uint32, std::vector<partypos::Slot>> prepared;
    };

    // Geometry belongs to a room. A role assignment only belongs to one group.
    struct TacticalGrid
    {
        uint32 lastUsed = 0;
        std::vector<ai::spread::Point> lattice;
        std::vector<ai::spread::Point> reachable;
        ai::spread::Point origin{}, center{};
        size_t nextPoint = 0;
        float spacing = 0.0f;
        std::map<uint32, TacticalRouteSweep> groups;
    };
}

namespace partypos
{
    bool OutsideTacticalTankSpace(Player const* tank, encountertactics::FormationGeometry const& formation,
        float separation, float x, float y)
    {
        auto const& destination = formation.tankDestination;
        // A moving tank is not a new anchor. Reserve the full planned route up front.
        if (!formation.meleeCorridors.empty())
            return formation.OutsideMeleeCorridors(x, y, separation)
                && Dist2d(x, y, destination.x, destination.y) >= separation;
        return Dist2d(x, y, tank->GetPositionX(), tank->GetPositionY()) >= separation
            && Dist2d(x, y, destination.x, destination.y) >= separation;
    }

    bool ApplyTacticalSpread(Player* leader, Unit* boss, Player* tank,
        std::vector<Player*> members, Plan& plan, encountertactics::Rule const& rule,
        ai::spread::Point const& center, encountertactics::FormationGeometry const* formation)
    {
        if (rule.separation <= 0.0f) return true;
        Plan previous;
        {
            std::scoped_lock lock(PlanMutex());
            auto const it = Plans().find(plan.groupId);
            if (it != Plans().end() && it->second.tacticalSpread && it->second.mapId == plan.mapId
                && it->second.instanceId == plan.instanceId && it->second.bossEntry == plan.bossEntry)
                previous = it->second;
        }
        Map* map = leader->GetMap();
        auto const hostiles = ScanHostiles(leader, 80.0f);
        std::vector<Player*> movable;
        std::set<uint32> pending;
        for (Player* member : members)
        {
            uint8 const role = RoleOf(member,boss);
            if (!member->HasCharmer() && member->GetPlayerbotAI()
                && (role == ROLE_MID || role == ROLE_RANGED || role == ROLE_HEALER))
            { movable.push_back(member); pending.insert(member->GetGUIDLow()); }
        }
        // Reserve healer coverage first. Existing tank-wall slots remain anchors.
        auto const rangedBegin = std::stable_partition(movable.begin(), movable.end(), [&](Player* member)
        {
            return RoleOf(member, boss) == ROLE_HEALER;
        });
        auto rangedTarget = [&](Player* member) { return formation ? boss : CombatRangeTarget(member, boss); };
        auto rangedMinimum = [&](Player* member, Unit* target)
        {
            return formation && member->getClass() == CLASS_HUNTER
                ? HunterMinimumShotCenterRange(member, target) : 0.0f;
        };
        OrderRangedSlotMembers(rangedBegin, movable.end(), [&](Player* member)
        {
            Unit* target = rangedTarget(member);
            return std::make_pair(rangedMinimum(member, target), UsableCombatCenterRange(member, target, RoleOf(member, boss)));
        });
        plan.slots.erase(std::remove_if(plan.slots.begin(),plan.slots.end(),[&](Slot const& s)
            { return pending.count(s.guid) != 0; }),plan.slots.end());
        auto position = [&](Player* member) -> Slot
        {
            if (formation && member == tank)
            {
                Slot slot;
                slot.role = ROLE_TANK;
                auto const& destination = formation->tankDestination;
                slot.x = destination.x; slot.y = destination.y; slot.z = destination.z;
                return slot;
            }
            for (Slot const& slot : plan.slots)
                if (slot.guid == member->GetGUIDLow()) return slot;
            Slot slot; slot.guid = member->GetGUIDLow(); slot.role = RoleOf(member, boss);
            slot.x = member->GetPositionX(); slot.y = member->GetPositionY(); slot.z = member->GetPositionZ();
            return slot;
        };
        ai::spread::LatticeConfig lattice;
        lattice.radiusMax = LEASH_DIST;
        lattice.spacing = rule.separation+0.1f;
        bool const collectiveHealing = formation && !formation->healerTankAnchors.empty();
        std::vector<ai::spread::Point> grid;
        if (!collectiveHealing) grid = ai::spread::LatticePhase(center,lattice,boss->GetOrientation());
        using Clock = std::chrono::steady_clock;
        // The world loop targets 50 ms. Share the remaining frame with other
        // maps and services, and resume incomplete screening on the next update.
        auto const started = Clock::now();
        uint32 const elapsed = WorldTimer::getMSTimeDiff(map->GetCurrentMSTime(), WorldTimer::getMSTime());
        uint32 const available = elapsed < 50 ? 50 - elapsed : 0;
        auto const routeDeadline = started + std::chrono::milliseconds(std::max(1u, available / 2));
        // Map updates are serialized per instance but can migrate across
        // workers. Only the registry is shared across simultaneous map updates.
        using GridKey = std::tuple<uint32,uint32,uint32>;
        static std::map<GridKey, std::shared_ptr<TacticalGrid>> grids;
        static std::mutex gridMutex;
        std::shared_ptr<TacticalGrid> room;
        TacticalRouteSweep* sweep = nullptr;
        if (formation)
        {
            uint32 const now = WorldTimer::getMSTime();
            {
                std::lock_guard<std::mutex> lock(gridMutex);
                for (auto it = grids.begin(); it != grids.end();)
                    if (it->second.use_count() == 1 && WorldTimer::getMSTimeDiff(it->second->lastUsed, now) > 60000)
                        it = grids.erase(it);
                    else
                        ++it;
                auto& entry = grids[{plan.mapId, plan.instanceId, plan.bossEntry}];
                if (!entry) entry = std::make_shared<TacticalGrid>();
                room = entry;
                room->lastUsed = now;
            }
            // A tank may hold the boss elsewhere without changing the terrain lattice.
            auto const* stored = collectiveHealing ? encountertactics::FindTerrainGrid(
                plan.mapId, plan.bossEntry, lattice.spacing, lattice.radiusMax) : nullptr;
            auto const mid = stored ? stored->center : formation->RangedGridCenter();
            if (room->spacing != lattice.spacing || room->center.x != mid.x
                || room->center.y != mid.y || room->center.z != mid.z)
            {
                room->spacing = lattice.spacing;
                room->center = mid;
                room->nextPoint = 0;
                room->reachable.clear();
                room->groups.clear();
                if (stored)
                {
                    room->origin = stored->origin;
                    room->lattice.clear();
                    room->reachable.reserve(stored->count);
                    for (size_t i = 0; i < stored->count; ++i)
                    {
                        auto point = stored->points[i];
                        if (TerrainOK(map, point.z, point.x, point.y, point.z))
                            room->reachable.push_back(point);
                    }
                    if (std::getenv("PB_TACTIC_TRACE"))
                        sLog.outString("[TACTICAL-GRID] boss=%u instance=%u source=header reachable=%u",
                            plan.bossEntry,plan.instanceId,uint32(room->reachable.size()));
                }
                else room->lattice = ai::spread::LatticePhase(mid,lattice,0.0f);
            }
            for (auto it = room->groups.begin(); it != room->groups.end();)
                if (WorldTimer::getMSTimeDiff(it->second.lastUsed, now) > 10000)
                    it = room->groups.erase(it);
                else ++it;
            sweep = &room->groups[plan.groupId];
            sweep->lastUsed = now;
        }
        bool routesDeferred = false;
        auto pairRejection = [&](Player* member, uint8 role, ai::spread::Point const& p,
            Player* other, Slot const& s) -> uint32
        {
            float const x = p.x, y = p.y, z = p.z;
            if (collectiveHealing && (s.role == ROLE_MELEE || s.role == ROLE_TANK)) return 0;
            if (Dist2d(x,y,s.x,s.y) < rule.separation) return 3;
            float const dx=x-s.x,dy=y-s.y,dz=z-s.z;
            if (rule.subgroupRange > 0.0f
                && member->GetGroup()->GetMemberGroup(member->GetObjectGuid())
                    == other->GetGroup()->GetMemberGroup(other->GetObjectGuid())
                && dx*dx+dy*dy+dz*dz > rule.subgroupRange*rule.subgroupRange) return 4;
            if (collectiveHealing) return 0;
            // Every candidate preserves actual healing coverage, including
            // both final support slots and still-unmoved party members.
            Player* healer = role == ROLE_HEALER ? member : (PlayerbotAI::IsHeal(other) ? other : nullptr);
            if (!healer) return 0;
            // A cohesive raid party retains its own healing coverage;
            // requiring every healer to cover all 25 players makes a
            // nearest-position raid packing needlessly infeasible.
            if (rule.subgroupRange > 0.0f
                && member->GetGroup()->GetMemberGroup(member->GetObjectGuid())
                    != other->GetGroup()->GetMemberGroup(other->GetObjectGuid())) return 0;
            float const hr = UsableCombatRange(healer, role == ROLE_HEALER ? other : member, ROLE_HEALER);
            float const hx = x-s.x, hy = y-s.y, hz = z-s.z;
            if (hx*hx+hy*hy+hz*hz > hr*hr
                || !map->IsInLineOfSight(x,y,z+1.5f,s.x,s.y,s.z+1.5f,false)) return 4;
            return 0;
        };
        auto routeAllowed = [&](Player* member, float x, float y, float z, ai::spread::Point const* from = nullptr)
        {
            float const cx = member->GetPositionX(), cy = member->GetPositionY(), cz = member->GetPositionZ();
            if (!formation && (!PathLooksWalkable(map, cx, cy, cz, x, y, z)
                || !PathSafeFromHazards(member, cx, cy, cz, x, y, z))) return false;
            if (!from && ReachedPoint2d(member, x, y, 0.1f)) return true;
            ai::updateperf::Scope::PositionRoute();
            PathFinder path(member);
            bool const found = from ? path.calculate(G3D::Vector3(from->x,from->y,from->z), G3D::Vector3(x,y,z))
                : path.calculate(x, y, z);
            if (!found || (path.getPathType() & (PATHFIND_NOPATH | PATHFIND_INCOMPLETE))) return false;
            if (formation && !path.IsPathComplete()) return false;
            auto const& points = path.getPath();
            if (points.size() < 2 || (points.back() - G3D::Vector3(x, y, z)).squaredLength() > 0.0625f) return false;
            if (formation) return true; // Destination safety is checked on each enumeration.
            auto const& end = points.back();
            return SafeFromHazards(member, end.x, end.y) && SafeFromIdleHostiles(leader, end.x, end.y, hostiles);
        };
        if (collectiveHealing && !movable.empty())
        {
            // Prove connectivity before assigning any seats. A shared walkable
            // origin lets each player check one connection instead of N routes.
            // It is a navigation query only, never an intermediate waypoint.
            if (room->nextPoint == 0 && !room->lattice.empty())
            {
                Player* first = movable.front();
                room->origin = {first->GetPositionX(), first->GetPositionY(), first->GetPositionZ()};
            }
            size_t const startPoint = room->nextPoint;
            bool const screening = startPoint < room->lattice.size();
            while (room->nextPoint < room->lattice.size())
            {
                if (Clock::now() >= routeDeadline)
                {
                    if (std::getenv("PB_TACTIC_TRACE") && (startPoint == 0 || startPoint / 32 != room->nextPoint / 32))
                        sLog.outString("[TACTICAL-GRID] boss=%u instance=%u screened=%u/%u reachable=%u",
                            plan.bossEntry,plan.instanceId,uint32(room->nextPoint),uint32(room->lattice.size()),uint32(room->reachable.size()));
                    return false;
                }
                auto point = room->lattice[room->nextPoint++];
                if (!TerrainOK(map, room->center.z, point.x, point.y, point.z)
                    || !routeAllowed(movable.front(), point.x, point.y, point.z, &room->origin)) continue;
                room->reachable.push_back(point);
            }
            if (screening && std::getenv("PB_TACTIC_TRACE"))
                sLog.outString("[TACTICAL-GRID] boss=%u instance=%u checked=%u reachable=%u",
                    plan.bossEntry,plan.instanceId,uint32(room->nextPoint),uint32(room->reachable.size()));
        }
        auto const& sharedGrid = !formation ? grid : collectiveHealing ? room->reachable : room->lattice;
        size_t retained = 0;
        constexpr size_t branchLimit = 64;
        auto enumerate = [&](size_t index, size_t const& remaining, auto const& tryCandidate,
            Slot const* verify = nullptr) -> bool
        {
            Player* member = movable[index];
            uint8 const role = RoleOf(member,boss);
            bool const preferFar = formation && role != ROLE_HEALER;
            bool const useTankAnchors = collectiveHealing && role == ROLE_HEALER;
            float const clearance = formation ? encountertactics::FormationMeleeClearance(member, boss) : 0.0f;
            Unit* target = role == ROLE_HEALER ? static_cast<Unit*>(tank) : rangedTarget(member);
            float const range = target ? UsableCombatCenterRange(member, target, role) : 0.0f;
            float const minimum = preferFar ? rangedMinimum(member, target) : 0.0f;
            float const cx = member->GetPositionX(), cy = member->GetPositionY(), cz = member->GetPositionZ();
            auto* memberRoutes = sweep ? &sweep->members[member->GetGUIDLow()] : nullptr;
            if (memberRoutes && (memberRoutes->x != cx || memberRoutes->y != cy || memberRoutes->z != cz))
                *memberRoutes = {cx, cy, cz, {}};
            if (collectiveHealing && !verify)
            {
                auto const& origin = room->origin;
                auto const key = std::make_tuple(origin.x,origin.y,origin.z);
                auto it = memberRoutes->checked.find(key);
                if (it == memberRoutes->checked.end())
                {
                    // The origin identifies a connected floor, not a movement
                    // destination. Require a complete navmesh path to that floor.
                    ai::updateperf::Scope::PositionRoute();
                    bool const connected = ReachedPoint2d(member, origin.x, origin.y, 0.1f)
                        || PathLooksWalkable(map, cx, cy, cz, origin.x, origin.y, origin.z, true);
                    it = memberRoutes->checked.emplace(key, connected).first;
                    if (!connected && std::getenv("PB_TACTIC_TRACE"))
                        sLog.outError("[TACTICAL-GRID] disconnected guid=%u from=%.2f,%.2f,%.2f origin=%.2f,%.2f,%.2f",
                            member->GetGUIDLow(),cx,cy,cz,origin.x,origin.y,origin.z);
                }
                if (!it->second) return false;
            }
            // The spatial scan and predicted patrol paths depend on the member,
            // not on the candidate. Keep final slot validation live.
            std::function<bool(float,float)> idleCheck;
            auto clearOfIdle = [&](float x,float y)
            {
                if (verify || !collectiveHealing) return SafeFromIdleHostiles(member,x,y,hostiles);
                if (!idleCheck) idleCheck=ai::pullback::IdlePositionCheck(member,hostiles);
                return idleCheck(x,y);
            };
            bool checkedNewRoute = false, stopSampling = false;
            uint32 rejected[6] = {};
            auto reject = [&](uint32 reason) -> bool { ++rejected[reason]; return false; };
            auto valid = [&](float x, float y, float& z) -> bool
            {
                // Apply the same horizontal limits at every planned boss position.
                // Spell range may exceed the leash, even with both anchors in range.
                auto outsideBand = [&](ai::spread::Point const& anchor)
                {
                    float const distance = Dist2d(x, y, anchor.x, anchor.y);
                    return distance < rule.rangedBossDistance || distance > LEASH_DIST;
                };
                if (preferFar)
                {
                    if (std::any_of(formation->rangedAnchors.begin(), formation->rangedAnchors.end(), outsideBand)
                        || (!collectiveHealing && !formation->OutsideMeleeCorridors(x, y, clearance))) return reject(0);
                }
                else if (!useTankAnchors && outsideBand(center)) return reject(0);
                // Healers and ranged DPS must both stay outside melee along the entire route.
                if (collectiveHealing && !OutsideTacticalTankSpace(tank, *formation, std::max(rule.separation, clearance), x, y))
                    return reject(3);
                if (!target) return reject(2);
                if ((!collectiveHealing && !TerrainOK(map, cz, x, y, z))
                    || !clearOfIdle(x,y) || !SafeFromHazards(member, x, y)) return reject(1);
                ai::spread::Point anchor{target->GetPositionX(), target->GetPositionY(), target->GetPositionZ()};
                if (formation)
                    anchor = center;
                else if (role == ROLE_HEALER && tank)
                { Slot const s = position(tank); anchor = {s.x, s.y, s.z}; }
                if (useTankAnchors)
                {
                    for (auto const& tankAnchor : formation->healerTankAnchors)
                        if (!encountertactics::InRangeOfAnchor(map, x, y, z, tankAnchor, 0.0f, range))
                            return reject(2);
                }
                else if (preferFar ? !formation->InRangeOfAnchors(map, x, y, z, minimum, range)
                    : !encountertactics::InRangeOfAnchor(map, x, y, z, anchor, 0.0f, range)) return reject(2);
                for (Player* other : members)
                {
                    if (other == member || pending.count(other->GetGUIDLow())) continue;
                    Slot const s = position(other);
                    if (uint32 const reason = pairRejection(member, role, {x, y, z}, other, s))
                        return reject(reason);
                }
                if (!formation && !routeAllowed(member, x, y, z)) return reject(5);
                return true;
            };
            if (verify)
            {
                float z = verify->z;
                return verify->guid == member->GetGUIDLow() && verify->role == role
                    && valid(verify->x,verify->y,z);
            }
            std::vector<Slot> candidates;
            auto add = [&](float x,float y,float z)
            {
                if (!remaining || stopSampling) return;
                if (memberRoutes && Clock::now() >= routeDeadline)
                { routesDeferred = stopSampling = true; return; }
                if (!valid(x,y,z)) return;
                Slot slot; slot.guid=member->GetGUIDLow(); slot.role=role; slot.x=x; slot.y=y; slot.z=z;
                for (Slot const& old : candidates)
                    if (formation ? (x == old.x && y == old.y && z == old.z) : Dist2d(x,y,old.x,old.y) < 2.0f)
                        return;
                if (memberRoutes && !collectiveHealing)
                {
                    auto const key = std::make_tuple(x, y, z);
                    auto it = memberRoutes->checked.find(key);
                    if (it == memberRoutes->checked.end())
                    {
                        if (checkedNewRoute || Clock::now() >= routeDeadline)
                        { routesDeferred = stopSampling = true; return; }
                        if (memberRoutes->checked.size() >= 512) memberRoutes->checked.clear();
                        it = memberRoutes->checked.emplace(key, routeAllowed(member, x, y, z)).first;
                        checkedNewRoute = true;
                    }
                    if (!it->second) { reject(5); return; }
                }
                candidates.push_back(slot);
            };
            if (!preferFar && !collectiveHealing)
            {
                add(cx,cy,cz);
                if (!candidates.empty() && tryCandidate(candidates.back())) return true;
            }
            size_t const currentCount = candidates.size();
            if (!collectiveHealing)
                for (Slot const& old : previous.slots)
                    if (old.guid == member->GetGUIDLow()) { add(old.x,old.y,old.z); break; }
            if (candidates.size() > currentCount && tryCandidate(candidates.back())) return true;
            size_t const checked = candidates.size();
            if (preferFar && !collectiveHealing) add(cx,cy,cz);
            auto preferred = [&](auto const& a, auto const& b)
            {
                if (preferFar)
                {
                    auto const band = [&](auto const& point)
                    {
                        return std::floor(formation->ClosestRangedAnchor(point.x, point.y) / 2.0f);
                    };
                    float const bandA = band(a), bandB = band(b);
                    if (bandA != bandB) return bandA > bandB;
                }
                if (collectiveHealing)
                {
                    auto const& mid = room->center;
                    return Dist2d(mid.x,mid.y,a.x,a.y) < Dist2d(mid.x,mid.y,b.x,b.y);
                }
                return Dist2d(cx,cy,a.x,a.y) < Dist2d(cx,cy,b.x,b.y);
            };
            auto nearest = preferFar || useTankAnchors ? sharedGrid : grid;
            std::stable_sort(nearest.begin(),nearest.end(),preferred);
            for (auto const& point : nearest)
            {
                add(point.x,point.y,point.z);
                if (stopSampling || (!formation && candidates.size() >= 12)) break;
            }
            if (preferFar)
                std::stable_sort(candidates.begin() + checked, candidates.end(), preferred);
            else if (rule.preferWall)
                std::stable_sort(candidates.begin()+checked,candidates.end(),[&](Slot const& a,Slot const& b)
                {
                    auto backed=[&](Slot const& s)
                    {
                        float const d=std::max(0.1f,Dist2d(s.x,s.y,center.x,center.y));
                        return WallAt(map,s.x,s.y,s.z,(s.x-center.x)/d,(s.y-center.y)/d);
                    };
                    return backed(a) && !backed(b);
                });
            for (size_t i=checked;i<candidates.size();++i)
            {
                if (!remaining) break;
                if (tryCandidate(candidates[i])) return true;
            }
            if (!stopSampling && std::getenv("PB_TACTIC_TRACE") && (!formation || candidates.empty()))
                sLog.outError("[TACTICAL-SPREAD] bot=%s guid=%u role=%u found=0 candidates=%u branches=%u reject=%u/%u/%u/%u/%u/%u",
                    member->GetName(),member->GetGUIDLow(),uint32(role),uint32(candidates.size()),uint32(branchLimit-remaining),
                    rejected[0],rejected[1],rejected[2],rejected[3],rejected[4],rejected[5]);
            return false;
        };
        bool solved;
        if (formation)
        {
            namespace spread = ai::spread;
            std::vector<std::vector<spread::Candidate>> domains(movable.size());
            std::vector<Slot> seats;
            std::vector<size_t> owners;
            size_t const first = sweep->firstMember;
            auto record = [&](size_t index, Slot const& slot)
            {
                domains[index].push_back({{slot.x, slot.y, slot.z, 0.0f, uint32(seats.size())}});
                seats.push_back(slot);
                owners.push_back(index);
                return false;
            };
            for (size_t offset = 0; offset < movable.size(); ++offset)
            {
                size_t const index = (first + offset) % movable.size();
                uint32 const guid = movable[index]->GetGUIDLow();
                if (collectiveHealing)
                {
                    // A valid previous seat is the member's only candidate. A vacancy,
                    // death or failed check cannot move the rest of the group.
                    auto const old = sweep->assigned.find(guid);
                    if (old != sweep->assigned.end()
                        && enumerate(index, branchLimit, [](Slot const&) { return false; }, &old->second))
                    {
                        record(index, old->second);
                        ++retained;
                        continue;
                    }
                    auto it = sweep->prepared.find(guid);
                    if (it != sweep->prepared.end())
                    {
                        for (auto const& slot : it->second) record(index,slot);
                        continue;
                    }
                }
                if (Clock::now() >= routeDeadline)
                {
                    routesDeferred = true;
                    sweep->firstMember = index;
                    break;
                }
                std::vector<Slot> batch;
                enumerate(index, branchLimit, [&](Slot const& slot)
                {
                    if (collectiveHealing) batch.push_back(slot);
                    return record(index,slot);
                });
                if (collectiveHealing)
                {
                    if (routesDeferred)
                    {
                        sweep->firstMember = index;
                        break;
                    }
                    if (!batch.empty()) sweep->prepared[guid] = std::move(batch);
                }
            }
            if (collectiveHealing && routesDeferred) return false;
            bool const reuse = collectiveHealing && retained == movable.size();
            sweep->prepared.clear();
            auto const solveDeadline = Clock::now() + std::chrono::milliseconds(
                collectiveHealing ? std::max(2u, available / 4) : 2u);
            std::vector<Player*> fixedMembers;
            if (collectiveHealing)
                // Keep the same roster as slot assignment. An observer outside
                // healing range must not veto every complete assignment.
                for (Player* member : members)
                    if (!pending.count(member->GetGUIDLow()))
                        fixedMembers.push_back(member);
            auto covered = [&](Player* member, Slot const& destination, std::vector<spread::Point> const& assignment)
            {
                auto healerCovers = [&](Player* healer, Slot const& source)
                {
                    return healer == member || encountertactics::InRangeOfAnchor(map, source.x, source.y, source.z,
                        {destination.x, destination.y, destination.z}, 0.0f,
                        UsableCombatRange(healer, member, ROLE_HEALER));
                };
                for (auto const& point : assignment)
                    if (seats[point.tag].role == ROLE_HEALER
                        && healerCovers(movable[owners[point.tag]], seats[point.tag])) return true;
                for (Player* healer : fixedMembers)
                    if (PlayerbotAI::IsHeal(healer) && healerCovers(healer, position(healer))) return true;
                return false;
            };
            // Try healer seats covering fixed members before permuting unrelated DPS.
            // Only reorder flexible domains. The final coverage check remains authoritative.
            if (collectiveHealing && !reuse)
            {
                std::vector<spread::Point> preferred;
                size_t const healers = size_t(rangedBegin - movable.begin());
                for (size_t i = 0; i < healers; ++i)
                    if (domains[i].size() == 1) preferred.push_back(domains[i].front().point);
                size_t next = 0;
                for (Player* member : fixedMembers)
                {
                    if (member == tank || Clock::now() >= solveDeadline) continue;
                    Slot const destination = position(member);
                    if (covered(member, destination, preferred)) continue;
                    while (next < healers && domains[next].size() <= 1) ++next;
                    if (next == healers) break;
                    auto& domain = domains[next];
                    auto best = std::find_if(domain.begin(), domain.end(), [&](spread::Candidate const& candidate)
                    {
                        if (Clock::now() >= solveDeadline) return false;
                        preferred.push_back(candidate.point);
                        bool const reaches = covered(member, destination, preferred);
                        preferred.pop_back();
                        return reaches;
                    });
                    if (best == domain.end()) continue;
                    preferred.push_back(best->point);
                    std::rotate(domain.begin(), best, best + 1);
                    ++next;
                }
            }
            auto const result = spread::SolveCandidateDomains(domains, {},
                [&](spread::Point const& p, std::vector<spread::Point> const& chosen)
                {
                    if (collectiveHealing)
                        return std::none_of(chosen.begin(), chosen.end(), [&](spread::Point const& q)
                        {
                            return Dist2d(p.x, p.y, q.x, q.y) < rule.separation;
                        });
                    for (spread::Point const& q : chosen)
                    {
                        spread::Point const* later = &p;
                        spread::Point const* earlier = &q;
                        if (owners[p.tag] < owners[q.tag]) std::swap(later, earlier);
                        Slot const& a = seats[later->tag];
                        if (pairRejection(movable[owners[later->tag]], a.role, *later,
                            movable[owners[earlier->tag]], seats[earlier->tag])) return false;
                    }
                    return true;
                }, spread::DefaultBudget, [&](std::vector<spread::Point> const& assignment)
                {
                    if (!collectiveHealing) return true;
                    for (spread::Point const& p : assignment)
                        if (Clock::now() >= solveDeadline
                            || !covered(movable[owners[p.tag]], seats[p.tag], assignment)) return false;
                    // The generated healer slots already cover both tank positions.
                    // With only fixed healers, check their coverage explicitly.
                    if (rangedBegin == movable.begin())
                        for (auto const& point : formation->healerTankAnchors)
                        {
                            Slot destination;
                            destination.x = point.x; destination.y = point.y; destination.z = point.z;
                            if (!covered(tank, destination, assignment)) return false;
                        }
                    for (Player* member : fixedMembers)
                        if (member != tank && (Clock::now() >= solveDeadline
                            || !covered(member, position(member), assignment))) return false;
                    return true;
                }, [&] { return Clock::now() < solveDeadline; });
            solved = result.status == spread::Status::Solved;
            if (solved && collectiveHealing && !reuse)
            {
                // Previously screened points may have become unsafe during a
                // multi-update solve. Revalidate only the final live constraints.
                for (auto const& point : result.slots)
                {
                    auto const& slot = seats[point.tag];
                    if (!enumerate(owners[point.tag], branchLimit, [](Slot const&) { return false; }, &slot))
                    { solved = false; break; }
                }
            }
            if (solved)
            {
                if (collectiveHealing && !reuse && std::getenv("PB_TACTIC_TRACE"))
                    sLog.outString("[TACTICAL-ASSIGN] boss=%u members=%u retained=%u probes=%u elapsed_us=%u frame_ms=%u",
                        plan.bossEntry,uint32(movable.size()),uint32(retained),uint32(result.visited),
                        uint32(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-started).count()),
                        WorldTimer::getMSTimeDiff(map->GetCurrentMSTime(),WorldTimer::getMSTime()));
                if (collectiveHealing) sweep->assigned.clear();
                for (spread::Point const& point : result.slots)
                {
                    Slot const& slot = seats[point.tag];
                    plan.slots.push_back(slot);
                    if (collectiveHealing) sweep->assigned.emplace(slot.guid,slot);
                }
            }
            else
            {
                if (std::getenv("PB_TACTIC_TRACE"))
                    sLog.outError("[TACTICAL-SPREAD] boss=%u members=%u status=%u probes=%u reachable=%u domains=%u deferred=%u reuse=%u",
                        boss->GetEntry(), uint32(movable.size()), uint32(result.status), uint32(result.visited),
                        uint32(sharedGrid.size()), uint32(std::count_if(domains.begin(), domains.end(),
                            [](auto const& domain) { return !domain.empty(); })), uint32(routesDeferred), uint32(reuse));
            }
        }
        else
            solved = ai::spread::AssignGeneratedSlots(movable.size(), branchLimit,
                [&](size_t index, size_t const& remaining, auto const& advance)
                {
                    Player* member = movable[index];
                    return enumerate(index, remaining, [&](Slot const& candidate)
                    {
                        pending.erase(member->GetGUIDLow());
                        plan.slots.push_back(candidate);
                        if (advance()) return true;
                        plan.slots.pop_back();
                        pending.insert(member->GetGUIDLow());
                        return false;
                    });
                });
        // A melee-only remainder is never a completed spread plan.
        if (!solved) return false;
        if (rule.subgroupRange > 0.0f)
            for (size_t i=0;i<members.size();++i)for (size_t j=i+1;j<members.size();++j)
                if (leader->GetGroup()->GetMemberGroup(members[i]->GetObjectGuid())
                    == leader->GetGroup()->GetMemberGroup(members[j]->GetObjectGuid()))
                {
                    Slot const a=position(members[i]),b=position(members[j]);
                    float const dx=a.x-b.x,dy=a.y-b.y,dz=a.z-b.z;
                    if (dx*dx+dy*dy+dz*dz > rule.subgroupRange*rule.subgroupRange) return false;
                }
        plan.tacticalSpread = true;
        return true;
    }
}
