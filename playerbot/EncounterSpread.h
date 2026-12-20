#pragma once
#include "playerbot/EncounterSpreadRules.h"
#include "playerbot/EncounterSpreadLifecycle.h"
#include "playerbot/EncounterGroup.h"
#include "playerbot/GroundPacking.h"
#include "playerbot/KargathArena.h"
#include "playerbot/SlotDistribution.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/CastAvoidance.h"
#include "playerbot/strategy/DpsFsm.h"
#include "MotionGenerators/PathFinder.h"
#include "AI/ScriptDevAI/include/sc_grid_searchers.h"
#include <cstdlib>
#include <functional>
#include <memory>
#include <set>

namespace ai { namespace spread {
    inline Point At(Unit* u) { return {u->GetPositionX(),u->GetPositionY(),u->GetPositionZ(),u->GetObjectBoundingRadius(),u->GetGUIDLow()}; }
    struct Plan
    {
        // Pull identity plus latching. A plan created by BeginPull() is frozen for
        // the whole pull: Slot() only fills it once and never regenerates it.
        PlanGate gate;
        uint32 entry=0,builtAt=0;
        Profile profile;
        Point anchor;
        std::vector<uint32> roster;
        std::map<uint32,Point> slots;
        std::map<uint32,Movement::PointsArray> routes;
        std::set<uint32> temporarySlots;
        std::vector<Point> rejectedRoutes;
        Status status=Status::NoSolution;
    };
    // Non-unified profiles keep an independent tank anchor. It belongs to the same
    // pull, so it is reset by ResetPlan() and never drifts with the boss. The
    // anchor owns the tank only after Slot() actually admitted its endpoint
    // (terrain, body, line of sight and hazard checks all passed).
    struct PullAnchor
    {
        ObjectGuid boss;
        uint32 map=0,instance=0;
        Point center;
        float bearing=0;
        bool initialized=false;
        bool admitted=false;
    };
    struct Team
    {
        std::mutex mutex;
        Plan plan;
        PullAnchor anchor;
    };
    // The registry lock only hands out the per-group state; solving and pathfinding
    // run under the team's own mutex, so different groups never serialise on each
    // other. Queries (OwnsPosition) only read, they never solve.
    inline std::mutex& RegistryMutex() { static std::mutex mutex;return mutex; }
    inline std::map<uint32,std::shared_ptr<Team>>& Teams() { static std::map<uint32,std::shared_ptr<Team>> teams;return teams; }
    inline std::shared_ptr<Team> TeamFor(uint32 groupId)
    {
        std::lock_guard<std::mutex> lock(RegistryMutex());
        auto& team=Teams()[groupId];
        if(!team)team=std::make_shared<Team>();
        return team;
    }
    inline std::shared_ptr<Team> TeamFor(Player* bot) { return bot && bot->GetGroup() ? TeamFor(bot->GetGroup()->GetId()) : nullptr; }
    // Read-only lookup for queries. Unlike TeamFor(), this never creates a
    // permanent registry entry for a group that has no spread plan.
    inline std::shared_ptr<Team> FindTeam(uint32 groupId)
    {
        std::lock_guard<std::mutex> lock(RegistryMutex());
        auto const it=Teams().find(groupId);
        return it==Teams().end()?nullptr:it->second;
    }
    inline std::shared_ptr<Team> FindTeam(Player* bot) { return bot && bot->GetGroup() ? FindTeam(bot->GetGroup()->GetId()) : nullptr; }
    // Legacy lock kept for the independent wall-entry registry in BossOpening.h.
    // Encounter spread state no longer lives under this global mutex.
    inline std::mutex& Mutex() { static std::mutex mutex;return mutex; }
    inline bool OwnsPosition(Player* bot)
    {
        if (!bot || !bot->IsAlive() || !bot->IsInWorld() || !bot->IsInCombat() || !bot->GetGroup()) return false;
        // Query only: no Team may be created just to answer whether a member owns
        // a position. An unconfigured group has no plan and owns nothing.
        auto team=FindTeam(bot);
        if(!team)return false;
        ObjectGuid boss;
        bool owned=false;
        {
            std::lock_guard<std::mutex> lock(team->mutex);
            Plan const& plan=team->plan;
            PullAnchor const& anchor=team->anchor;
            // The independent tank anchor owns the tank only after Slot() admitted
            // its endpoint for this map/instance. Merely initialized is not enough.
            bool const anchorOwns=PlayerbotAI::IsTank(bot) && !plan.profile.layout.unified
                && anchor.initialized && anchor.admitted
                && anchor.map==bot->GetMapId() && anchor.instance==bot->GetInstanceId();
            bool const live=plan.gate.scope.map==bot->GetMapId() && plan.gate.scope.instance==bot->GetInstanceId();
            if(live && plan.status==Status::Solved)
            {
                if(plan.slots.count(bot->GetGUIDLow())) {owned=true;boss=ObjectGuid(plan.gate.scope.boss);}
                // The non-unified layout anchors its tank outside the shared
                // assignment; a solved group plan must not clear that ownership.
                else if(anchorOwns) {owned=true;boss=ObjectGuid(plan.gate.scope.boss);}
            }
            // A prepared pull can fail to assign every member; the independent tank
            // anchor still owns the tank, but only after its endpoint was admitted.
            // A unified plan never owns a member it failed to assign.
            if(!owned && anchorOwns) {owned=true;boss=anchor.boss;}
        }
        if(!owned)return false;
        Unit* enemy=bot->GetMap()->GetCreature(boss);
        return enemy && enemy->IsAlive() && partypos::EngagedByParty(bot,enemy);
    }
    enum class RouteEnd { Exact, Advance };

    inline bool Route(Player* member,Point const& p,Movement::PointsArray& path,float& cost,float tolerance,
        char const** failure=nullptr, RouteEnd end = RouteEnd::Exact, bool* complete=nullptr,
        bool allowHazardExit=false)
    {
        if (complete) *complete = false;
        PathFinder finder(member);
        // Let the core supply the reachable endpoint, including partial paths.
        // Failed-path shortcuts are not navmesh routes.
        if (!finder.calculate(p.x,p.y,p.z)
            || !finder.IsPathExecutable() || (end == RouteEnd::Exact && !finder.IsPathComplete()))
        {
            if (failure) *failure = "navmesh";
            return false;
        }
        path=finder.getPath();
        if(path.size()<2){if(failure)*failure="nav-short";return false;}
        auto const delta=path.back()-G3D::Vector3(p.x,p.y,p.z);
        float const errorSq=delta.squaredLength();
        if(errorSq>0.0625f && std::getenv("BOT_KARA_AUDIT"))
        {
            static std::map<uint32,unsigned> samples;
            if(samples[member->GetGUIDLow()]++<8)sLog.outError("[SPREAD-NAV-PROJECTION] guid=%u dx=%.3f dy=%.3f dz=%.3f error=%.3f tolerance=%.3f",
                member->GetGUIDLow(),delta.x,delta.y,delta.z,std::sqrt(errorSq),tolerance);
        }
        if(allowHazardExit)
        {
            // A new floor effect may cover a tank already carrying its boss.
            // Reuse the live exit gate: a safe endpoint and monotonic escape
            // from existing circles, without crossing any other hazard.
            std::vector<ai::pullback::Point> points;
            for(auto const& point:path)points.push_back({point.x,point.y,point.z});
            if(!ai::pullback::PlayerPullbackPathAllowed(member,points))
            {if(failure)*failure="hazard-route";return false;}
        }
        else if(!castavoid::RemainingPathSafe(member,path,failure)) return false;
        if(!partypos::SafeFromHazards(member,path.back().x,path.back().y))
        {if(failure)*failure="hazard-endpoint";return false;}
        cost=0;
        for(std::size_t i=1;i<path.size();++i)cost+=(path[i]-path[i-1]).length();
        if (complete) *complete = finder.IsPathComplete();
        return true;
    }
    inline float MagicDispelRange(Player* member)
    {
        PlayerbotAI* ai=member->GetPlayerbotAI();
        if(!ai)return 0;
        std::vector<std::string> spells;
        if(member->getClass()==CLASS_PRIEST)spells={"dispel magic"};
        if(member->getClass()==CLASS_PALADIN)spells={"cleanse"};
        float range=0;
        for(auto const& name:spells)
        {
            uint32 const id=ai->GetAiObjectContext()->GetValue<uint32>("spell id",name)->Get();
            float maximum=0;
            if(id && member->HasSpell(id) && ai->GetSpellRange(name,&maximum) && maximum>0)
                range=std::max(range,std::max(0.0f,maximum-0.75f));
        }
        return range;
    }
    inline bool InnerMember(uint8 role, Profile const& profile)
    {
        return profile.layout.IsInner(role);
    }
    // Endpoint geometry, personal spell reach, and healer coverage are hard filters.
    // Returns 0 when accepted, otherwise the index of the filter that rejected the
    // point so candidate generation can be diagnosed instead of guessed at.
    // worldValidated skips ground-height and hazard checks already performed by
    // the shared packing pool; role, spell reach and healer coverage still run.
    inline unsigned Endpoint(Player* member,Unit* boss,Point& p,Profile const& profile,std::vector<Player*> const& patients,bool worldValidated=false)
    {
        Map* map=member->GetMap();
        if (auto const bounds = kargath::Bounds(member))
            if (!bossarena::Inside(*bounds, p.x, p.y)) return 2;
        if(!worldValidated)
        {
            float const referenceZ=profile.layout.liveMelee?profile.center.z:member->GetPositionZ();
            if(!partypos::TerrainOK(map,referenceZ,p.x,p.y,p.z)) return 1;
            if(!partypos::SafeFromHazards(member,p.x,p.y)) return 5;
        }
        uint8 const role=partypos::RoleOf(member,boss);
        bool const inner=InnerMember(role,profile);
        Rule radial=profile.geometry;
        if(inner)
        {
            if(profile.layout.liveMelee && std::hypot(p.x-profile.center.x,p.y-profile.center.y)
                < boss->GetObjectBoundingRadius()+p.footprint+profile.geometry.arrivalTolerance)
                return 3;
            radial.radiusMin=0;
            radial.radiusMax=member->GetCombinedCombatReach(boss,true)-(profile.layout.liveMelee?0.0f:0.1f);
        }
        if(!InRange(p,profile.center,radial)) return 2;
        if(profile.layout.liveMelee && inner)return 0;
        if(role!=partypos::ROLE_HEALER)
        {
            Point const& center=profile.center;
            float const d=Distance(p,center);
            if(!inner && profile.dpsBossRangeMax>0 && d+profile.geometry.arrivalTolerance>=profile.dpsBossRangeMax)return 5;
            float const minimum=member->getClass()==CLASS_HUNTER
                ? partypos::HunterMinimumShotCenterRange(member,boss)+profile.geometry.arrivalTolerance : 0.0f;
            float const maximum=partypos::UsableCombatCenterRange(member,boss,role)-profile.geometry.arrivalTolerance;
            return encountertactics::InRangeOfAnchor(map,p.x,p.y,p.z,center,minimum,maximum) ? 0u : 5u;
        }
        if(profile.layout.liveMelee)return 0; // Validate shared coverage after placing healers.
        for(Player* patient:patients)
        {
            uint8 const patientRole=partypos::RoleOf(patient,boss);
            bool const planned=(profile.moveMask&(1u<<patientRole)) && patient->GetPlayerbotAI()
                && (profile.layout.liveMelee || !patient->GetPlayerbotAI()->HasRealPlayerMaster());
            if(planned)continue; // The pair predicate checks the assigned future slot.
            Point target=At(patient);
            if(!profile.layout.unified && (patientRole==partypos::ROLE_TANK || patientRole==partypos::ROLE_MELEE))
            {
                target=profile.center;
                float const reach=std::max(1.0f,boss->GetCombinedCombatReach(patient));
                target.x+=reach*std::cos(profile.tankBearing);target.y+=reach*std::sin(profile.tankBearing);
            }
            float range=std::min(partypos::UsableCombatRange(member,patient,role),ai::dpsfsm::HealingTargetRange(member));
            if(profile.healerMemberRangeMax>0)range=std::min(range,profile.healerMemberRangeMax);
            if(Distance(p,target)+profile.geometry.arrivalTolerance>=range
                || !map->IsInLineOfSight(p.x,p.y,p.z+1.5f,target.x,target.y,target.z+1.5f,false))return 6;
        }
        return 0;
    }
    // Rejection histogram for candidate generation. Stage indices follow Endpoint().
    struct Reject { unsigned total=0; unsigned stage[8]={0,0,0,0,0,0,0,0}; };
    inline char const* RejectName(unsigned stage)
    {
        switch(stage)
        {
            case 1: return "terrain";
            case 2: return "radius";
            case 3: return "body";
            case 4: return "los_center";
            case 5: return "spell_range";
            case 6: return "healer_coverage";
            case 7: return "route";
            case 8: return "path_safety";
            default: return "accepted";
        }
    }
    inline std::vector<Candidate> CandidatesFromPool(Player* member,Unit* boss,Profile const& profile,
        std::vector<Player*> const& all,std::vector<Point> const& pool,Reject& stats,
        std::function<bool(Point const&)> const& rejectedRoute,std::vector<unsigned>* support=nullptr)
    {
        Point const current=At(member);
        std::vector<Candidate> domain;
        for(std::size_t s=0;s<pool.size();++s)
        {
            Point p=pool[s];
            p.footprint=current.footprint;p.tag=current.tag;
            ++stats.total;
            if(rejectedRoute(p)){++stats.stage[7];continue;}
            unsigned const stage=Endpoint(member,boss,p,profile,all,true);
            if(stage){++stats.stage[stage];continue;}
            float cost=Distance(p,current);
            if(!profile.local)cost+=4*std::fabs(Distance(p,profile.center)-profile.preferredRadius);
            if(partypos::RoleOf(member,boss)==partypos::ROLE_HEALER)cost+=50*Distance(p,profile.center);
            domain.push_back({p,cost});
            if(support)++(*support)[s];
        }
        return domain;
    }
    // Groups the current party into movable members, fixed constraints and the
    // full roster. No locks and no plan mutation.
    inline void Gather(Player* bot,Unit* boss,Profile const& profile,Unit* preparedBoss,
        std::vector<Player*>& all,std::vector<Player*>& movable,std::vector<Point>& fixed,std::vector<uint32>& roster)
    {
        bool const unified=profile.layout.unified;
        for(GroupReference* ref=bot->GetGroup()->GetFirstMember();ref;ref=ref->next())
        {
            Player* p=ref->getSource();
            if(!p || !p->IsAlive() || !p->IsInWorld() || !p->IsInMap(bot))continue;
            if(profile.local && !partypos::IsBotSlotMember(p))continue;
            all.push_back(p);
            uint32 const mask=1u<<partypos::RoleOf(p,boss);
            // [2026-11-20] slotFirst（少女/馆长这类固定座位）必须把"真人带的 bot"也算可移动。
            //   原条件排除 HasRealPlayerMaster() 的 bot；真人带队时整队都是这种 bot ⇒ 可移动列表为空，
            //   内环取不到近战 reach（melee_radius=0.00、inner=0/0），外环算出 8 个座位也无人可分
            //   （outer=0/8），最终退回通用 plan=spread（云端 2026-11-20 02:22 实测）。
            //   真人带队的 bot 仍参与分槽；local 布局只为 bot 计算容量和间距。
            bool const seatable=profile.layout.slotFirst || profile.layout.liveMelee;
            if((profile.moveMask&mask) && p->GetPlayerbotAI()
                && (seatable || !p->GetPlayerbotAI()->HasRealPlayerMaster()))movable.push_back(p);
            else if(profile.countMask&mask)
            {
                Point point=At(p);
                if (p->GetPlayerbotAI() && PlayerbotAI::IsTank(p) && boss == kargath::ActiveBoss(p))
                    kargath::TankPoint(p, boss, point.x, point.y, point.z);
                else if(!unified && preparedBoss && (PlayerbotAI::IsTank(p) || partypos::RoleOf(p,boss)==partypos::ROLE_MELEE))
                {
                    float const reach=std::max(1.0f,boss->GetCombinedCombatReach(p));
                    point.x=profile.center.x+reach*std::cos(profile.tankBearing);
                    point.y=profile.center.y+reach*std::sin(profile.tankBearing);
                    point.z=profile.center.z;
                    p->UpdateGroundPositionZ(point.x,point.y,point.z);
                }
                fixed.push_back(point);
            }
        }
        std::sort(movable.begin(),movable.end(),[](Player* a,Player* b){return a->GetGUIDLow()<b->GetGUIDLow();});
        for(Player* p:all)roster.push_back(p->GetGUIDLow());
        std::sort(roster.begin(),roster.end());
    }
    // The non-unified tank anchor belongs to one pull: it is placed once and is not
    // moved by boss movement, damage or LOS changes.
    inline void AnchorLocked(Team& team,Player* bot,Unit* boss,Profile const& profile)
    {
        PullAnchor& anchor=team.anchor;
        if(!anchor.initialized || anchor.boss!=boss->GetObjectGuid() || anchor.map!=bot->GetMapId()
            || anchor.instance!=bot->GetInstanceId() || Distance(anchor.center,profile.center)>0.01f)
        {
            anchor.boss=boss->GetObjectGuid();anchor.map=bot->GetMapId();anchor.instance=bot->GetInstanceId();
            anchor.center=profile.center;anchor.bearing=profile.tankBearing;anchor.initialized=true;
            anchor.admitted=false; // Slot() must validate the endpoint again.
        }
    }
    // Audit for the shared ground-packing path. Every value is a real count:
    // constructed capacity is the number of slots that survived ground, body,
    // LOS, hazard and full-route admission and clear the fixed members' seats.
    // It is not an area estimate and not the number of sampled points.
    struct PackAudit
    {
        std::size_t generated=0,admitted=0,routed=0,routeRejected=0,fixedBlocked=0;
        std::size_t constructed=0,usable=0; // best pool actually tried (constructed)
        std::size_t terrain=0,radius=0,body=0,losCenter=0,hazard=0;
        unsigned phases=0,translations=0,layouts=0;
        unsigned chosenPhase=0,chosenTranslation=0; // best generated layout (audit)
        unsigned chosenPool=0,pools=0,attempts=0;   // solver trial bookkeeping
        // Ring formations (Maiden): the chosen construction is one radius + one
        // phase. Capacity is that single ring's admitted slot count.
        float chosenAngleDeg=0,spacing=0,phaseStepDeg=0;
        std::vector<std::size_t> phaseAdmitted,layoutAdmitted;
        std::vector<std::size_t> poolCapacity,poolUsable;
        std::vector<Point> pool;
        std::vector<unsigned> support;
    };
    // Generates the bounded rotation × translation layouts for the shared
    // ground-packing path and records the generation/admission audit. Routing is
    // deliberately not done here: a layout is only routed when the solver tries
    // its pool, so extra phases cost bounded generation, not extra pathfinding.
    inline PackResult BuildGroundLayouts(Player* bot,Unit* boss,Profile const& profile,
        std::vector<Player*> const& movable,PackAudit& audit)
    {
        Map* map=bot->GetMap();
        Point const center=profile.center;
        Rule const& rule=profile.geometry;
        // Use the largest movable footprint when packing the shared slots.
        float footprint=0;
        for(Player* member:movable)footprint=std::max(footprint,member->GetObjectBoundingRadius());
        LatticeConfig cfg;
        // LatticeConfig carries the valid band: InRange needs d-tol >= radiusMin
        // and d+tol <= radiusMax, so shrink by the arrival tolerance up front.
        cfg.radiusMin=rule.radiusMin+rule.arrivalTolerance;
        cfg.radiusMax=rule.radiusMax-rule.arrivalTolerance;
        // Bounded generation: 3 rotations × 4 sub-cell translations (product capped
        // by MaxLatticeLayouts), hex rows, <=2048 points per layout before any map
        // check. 0.5 spacing / 0.5 row-step translations put rows and columns into
        // narrow corridors and wall pockets that centre rotations leave empty.
        // [2026-12-10 站长口径] 实际连锁距离要算体积：两人身体半径之和也占距离。
        cfg.spacing=rule.distanceMode ? PackSpacing(rule)+2.0f*footprint : profile.sampleStep;
        cfg.phases=3;cfg.phaseStepDeg=20;
        cfg.translations=4;cfg.maxPoints=2048;
        audit.spacing=cfg.spacing;audit.phaseStepDeg=cfg.phaseStepDeg;
        auto admit=[&](Point& p)->bool
        {
            p.footprint=footprint;
            float ground=0;
            if(!partypos::TerrainOK(map,center.z,p.x,p.y,ground)){++audit.terrain;return false;}
            p.z=ground;
            if(!InRange(p,center,rule)){++audit.radius;return false;}
            // Ranged slots must see the boss where it actually stands: the tank
            // pulls it onto the fight point, so the live position is the target.
            if(!map->IsInLineOfSight(p.x,p.y,p.z+1.5f,boss->GetPositionX(),boss->GetPositionY(),boss->GetPositionZ()+1.5f,false))
            {++audit.losCenter;return false;}
            if(!partypos::SafeFromHazards(bot,p.x,p.y)){++audit.hazard;return false;}
            return true;
        };
        PackResult packed=BuildPackedSlots(center,cfg,admit);
        audit.generated=packed.generated;audit.admitted=packed.admitted;
        audit.phases=packed.phases;audit.translations=packed.translations;audit.layouts=packed.layouts;
        audit.chosenPhase=packed.chosenPhase;audit.chosenTranslation=packed.chosenTranslation;
        audit.chosenAngleDeg=packed.chosenAngleDeg;
        audit.phaseAdmitted=packed.phaseAdmitted;audit.layoutAdmitted=packed.layoutAdmitted;
        return packed;
    }
    // Routes each admitted slot once from its nearest movable member and drops
    // slots that collide with a fixed member's real seat. This is only the pool
    // prefilter: the original covered() predicate still re-routes the slot from
    // the member actually assigned to it. A route from the nearest member is not
    // treated as proof that every member can reach the slot.
    inline std::vector<Point> RouteGroundPool(Player* bot,Unit* boss,Profile const& profile,
        std::vector<Player*> const& movable,std::vector<Point> const& fixed,
        std::vector<Point> const& admitted,PackAudit& audit)
    {
        Rule const& rule=profile.geometry;
        std::vector<Point> routed;
        routed.reserve(admitted.size());
        for(Point const& slot:admitted)
        {
            Player* nearest=nullptr;float best=0;
            for(Player* member:movable)
            {
                float const d=Distance(At(member),slot);
                if(!nearest || d<best){nearest=member;best=d;}
            }
            if(!nearest)continue;
            Movement::PointsArray path;float cost=0;char const* failure=nullptr;
            if(!Route(nearest,slot,path,cost,rule.arrivalTolerance,&failure))
            {
                ++audit.routeRejected;
                if(std::getenv("BOT_KARA_AUDIT"))
                    sLog.outError("[SPREAD-PACK-ROUTE] inst=%u guid=%u x=%.3f y=%.3f z=%.3f reason=%s",
                        bot->GetInstanceId(),nearest->GetGUIDLow(),slot.x,slot.y,slot.z,failure?failure:"route");
                continue;
            }
            ++audit.routed;
            if(rule.distanceMode && !SeparatedFromFixed(slot,fixed,rule)){++audit.fixedBlocked;continue;}
            routed.push_back(slot);
        }
        return routed;
    }
    inline void BuildMeleeLatticePlan(Plan& plan,Unit* boss,std::vector<Player*> const& all,
        std::vector<Player*> const& movable,std::vector<Point> const& fixed,
        EncounterGroupMembership const& membership)
    {
        Profile const& profile=plan.profile;
        Rule rule=profile.geometry;
        if (boss->GetMapId() != 540 || boss->GetEntry() != NPC_KARGATH_BLADEFIST)
            rule.separation=rule.bounceDistance+0.05f;
        float const tolerance=rule.arrivalTolerance;
        std::vector<Player*> melee,healers,ranged;
        std::map<unsigned,Player*> players;
        for(Player* member:all)
            players.emplace(member->GetGUIDLow(),member);
        auto const inGroupRange=[&](Point const& a,Point const& b)
        {
            if(!WithinEncounterGroupRange(a,b,membership,tolerance))return false;
            if(boss->GetMapId()==540 && boss->GetEntry()==NPC_KARGATH_BLADEFIST
                && !InnerMember(partypos::RoleOf(players.at(a.tag),boss),profile)
                && !InnerMember(partypos::RoleOf(players.at(b.tag),boss),profile))
                return Distance(a,b)>=kargath::BacklineSeparation+2*tolerance;
            return true;
        };
        for(Player* member:movable)
        {
            uint8 const role=partypos::RoleOf(member,boss);
            if(InnerMember(role,profile))melee.push_back(member);
            else if(role==partypos::ROLE_HEALER)healers.push_back(member);
            else ranged.push_back(member);
        }
        partypos::OrderRangedSlotMembers(ranged.begin(),ranged.end(),[&](Player* member)
        {
            float const minimum=member->getClass()==CLASS_HUNTER
                ? partypos::HunterMinimumShotCenterRange(member,boss) : 0.0f;
            float maximum=partypos::UsableCombatCenterRange(member,boss,partypos::RoleOf(member,boss));
            if(profile.dpsBossRangeMax>0)maximum=std::min(maximum,profile.dpsBossRangeMax);
            return std::make_pair(minimum,maximum);
        });
        auto const mainTank=[&](Player* member){return member->GetGUIDLow()==profile.mainTank;};
        auto const frontPriority=[&](Player* member)
        {
            if(mainTank(member))return 0;
            return partypos::RoleOf(member,boss)==partypos::ROLE_MELEE?1:2;
        };
        std::stable_sort(melee.begin(),melee.end(),[&](Player* a,Player* b)
            {return frontPriority(a)<frontPriority(b);});
        auto const limit=std::min<std::size_t>(3,melee.size());

        Map* map=boss->GetMap();
        auto covers=[&](Point const& from,Point const& to)
        {
            if(from.tag==to.tag)return true;
            Player* healer=players.at(from.tag);
            float range=std::min(partypos::UsableCombatRange(healer,players.at(to.tag),partypos::ROLE_HEALER),
                ai::dpsfsm::HealingTargetRange(healer));
            if(profile.healerMemberRangeMax>0)range=std::min(range,profile.healerMemberRangeMax);
            return Distance(from,to)+2*tolerance<range
                && map->IsInLineOfSight(from.x,from.y,from.z+1.5f,to.x,to.y,to.z+1.5f,false);
        };
        LatticeConfig lattice;
        lattice.radiusMax=rule.radiusMax-tolerance;
        {
            float crewFootprint=0.0f;
            for(Player* member:movable)crewFootprint=std::max(crewFootprint,member->GetObjectBoundingRadius());
            lattice.spacing=PackSpacing(rule)+2.0f*crewFootprint;
        }
        float bodyRadius=boss->GetObjectBoundingRadius();
        float reach=std::numeric_limits<float>::max();
        for(std::size_t i=0;i<limit;++i)
        {
            bodyRadius=std::max(bodyRadius,boss->GetObjectBoundingRadius()+melee[i]->GetObjectBoundingRadius()+tolerance);
            reach=std::min(reach,melee[i]->GetCombinedCombatReach(boss,true));
        }
        float const radius=std::max(bodyRadius,lattice.spacing/std::sqrt(3.0f));
        float const frontX=std::cos(profile.tankBearing);
        float const frontY=std::sin(profile.tankBearing);
        auto preferredSide=[&](Player* member,Point const& point)
        {
            float const facing=(point.x-profile.center.x)*frontX+(point.y-profile.center.y)*frontY;
            return PlayerbotAI::IsTank(member)?facing>=0.0f:facing<0.0f;
        };
        unsigned bestInner=0;
        unsigned bestHealers=0;
        unsigned bestPreferred=0;
        unsigned generated=0;
        float bestGap=-1.0f;
        bool bestComplete=false;
        std::map<uint32,Reject> bestRejects;
        for(int turn:{0,1,-1,2,-2,3,-3,4,-4,5,-5,6})
        {
            float const bearing=profile.tankBearing+turn*Pi/18;
            std::map<uint32,Point> seats;
            std::map<uint32,Movement::PointsArray> routes;
            std::map<uint32,Reject> rejects;
            std::vector<Point> occupied=fixed,front,back,support;
            for(Point const& point:fixed)
            {
                uint8 const role=partypos::RoleOf(players.at(point.tag),boss);
                if(InnerMember(role,profile))front.push_back(point);
                else back.push_back(point);
                if(role==partypos::ROLE_HEALER)support.push_back(point);
            }

            auto fitsGroup=[&](Point const& point)
            {
                return std::all_of(occupied.begin(),occupied.end(),
                    [&](Point const& other){return inGroupRange(point,other);});
            };
            auto admit=[&](Player* member,Point& point)
            {
                point.tag=member->GetGUIDLow();
                point.footprint=member->GetObjectBoundingRadius();
                Reject& reject=rejects[point.tag];
                ++reject.total;
                unsigned const stage=Endpoint(member,boss,point,profile,all);
                if(stage){++reject.stage[stage];return false;}
                if(fitsGroup(point) && SeparatedFromFixed(point,occupied,rule))return true;
                ++reject.stage[0];
                return false;
            };
            auto pathTo=[&](Player* member,Point const& point,Movement::PointsArray& path)
            {
                float cost=0;
                if(Distance(At(member),point)<=tolerance || Route(member,point,path,cost,tolerance))return true;
                ++rejects[point.tag].stage[7];
                return false;
            };
            auto routeTo=[&](Player* member,Point const& point)
            {
                Movement::PointsArray path;
                if(!pathTo(member,point,path))return false;
                routes.emplace(point.tag,std::move(path));
                return true;
            };
            auto assign=[&](Point const& point,std::vector<Point>& row)
            {
                seats.emplace(point.tag,point);
                occupied.push_back(point);
                row.push_back(point);
            };
            auto covered=[&](Point const& point)
            {
                return std::any_of(support.begin(),support.end(),[&](Point const& healer){return covers(healer,point);});
            };
            auto gapFromFront=[&](Point const& point)
            {
                float distance=front.empty()?std::hypot(point.x-profile.center.x,point.y-profile.center.y):lattice.radiusMax*2;
                for(Point const& meleePoint:front)
                    distance=std::min(distance,std::hypot(point.x-meleePoint.x,point.y-meleePoint.y));
                return distance;
            };

            // Keep the three close positions on the triangle when their actual reach and spacing permit it.
            unsigned inner=0;
            bool tankInRange=true;
            for(std::size_t i=0;i<limit;++i)
            {
                Point point=InnerRingPoint(profile.center,radius,bearing,i,3);
                if(radius+tolerance<=reach && preferredSide(melee[i],point)
                    && admit(melee[i],point) && routeTo(melee[i],point))
                {
                    assign(point,front);
                    ++inner;
                }
                else if(mainTank(melee[i]))
                {
                    // The live boss is already in reach of the tank that established the anchor.
                    // Keep that point as the tank's actual slot when its triangle vertex
                    // collides with a fixed member. The tank must still own its position.
                    Point const actual=At(melee[i]);
                    if(!fitsGroup(actual)){tankInRange=false;break;}
                    assign(actual,front);
                    ++inner;
                }
            }
            if(!tankInRange)continue;
            auto const grid=LatticeAroundTriangle(profile.center,lattice,bearing);
            generated+=grid.size();
            std::vector<Point> distinctFront=front;
            std::map<uint32,unsigned> sharedLoads;
            auto shareMeleeSeat=[&](Player* member,bool preferred)
            {
                std::vector<Point> sharedSeats;
                std::vector<unsigned> loads;
                std::map<uint32,Movement::PointsArray> sharedRoutes;
                Point const current=At(member);
                for(Point const& existing:distinctFront)
                {
                    if(!seats.count(existing.tag) || preferredSide(member,existing)!=preferred)continue;
                    unsigned const load=1+sharedLoads[existing.tag];
                    if(load>=rule.maxOccupants)continue;
                    Point candidate=existing;
                    candidate.tag=current.tag;
                    candidate.footprint=current.footprint;
                    if(!fitsGroup(candidate) || Endpoint(member,boss,candidate,profile,all)!=0)continue;
                    Movement::PointsArray path;
                    if(!pathTo(member,candidate,path))continue;
                    candidate.tag=existing.tag;
                    sharedRoutes.emplace(existing.tag,std::move(path));
                    sharedSeats.push_back(candidate);
                    loads.push_back(load);
                }
                SeatAssignment const shared=AssignSeats({{current.tag,current}},sharedSeats,rule.maxOccupants,std::move(loads));
                if(shared.seats.empty())return false;
                Point point=shared.seats.begin()->second;
                ++sharedLoads[point.tag];
                routes.emplace(current.tag,std::move(sharedRoutes.at(point.tag)));
                point.tag=current.tag;
                assign(point,front);
                return true;
            };
            for(bool preferred:{true,false})
            {
                for(Player* member:melee)
                {
                    if(seats.count(member->GetGUIDLow()) || mainTank(member))continue;
                    for(Point point:grid)
                    {
                        if(preferredSide(member,point)!=preferred || !admit(member,point) || !routeTo(member,point))
                            continue;
                        assign(point,front);
                        distinctFront.push_back(point);
                        ++inner;
                        break;
                    }
                }
                for(Player* member:melee)
                    if(!seats.count(member->GetGUIDLow()) && !mainTank(member))
                        shareMeleeSeat(member,preferred);
            }
            struct HealSeat
            {
                std::size_t index;
                unsigned missed;
                float centerDistance;
                Point point;
                std::optional<Movement::PointsArray> path;
                bool routeRejected=false;
            };
            std::vector<std::vector<HealSeat>> healSeats(healers.size());
            for(std::size_t healer=0;healer<healers.size();++healer)
            {
                auto& candidates=healSeats[healer];
                for(std::size_t index=0;index<grid.size();++index)
                {
                    Point point=grid[index];
                    if(!admit(healers[healer],point))continue;
                    unsigned missed=0;
                    for(Point const& patient:occupied)
                        if(!covered(patient) && !covers(point,patient))++missed;
                    candidates.push_back({index,missed,Distance(point,profile.center),point,{}});
                }
                std::stable_sort(candidates.begin(),candidates.end(),[](HealSeat const& a,HealSeat const& b)
                {
                    if(a.missed!=b.missed)return a.missed<b.missed;
                    return a.centerDistance<b.centerDistance;
                });
            }
            std::vector<std::size_t> seatOwner(grid.size(),healers.size());
            std::vector<HealSeat*> healerSeat(healers.size(),nullptr);
            auto placeHealer=[&](auto const& place,std::size_t healer,std::vector<bool>& tried)->bool
            {
                auto& candidates=healSeats[healer];
                for(HealSeat& candidate:candidates)
                {
                    if(tried[candidate.index] || candidate.routeRejected)continue;
                    bool const inRange=std::all_of(healerSeat.begin(),healerSeat.end(),[&](HealSeat const* seat)
                    {
                        return !seat || seat==healerSeat[healer] || seat->index==candidate.index
                            || inGroupRange(candidate.point,seat->point);
                    });
                    if(!inRange)continue;
                    if(!candidate.path)
                    {
                        candidate.path.emplace();
                        if(!pathTo(healers[healer],candidate.point,*candidate.path))
                        {
                            candidate.routeRejected=true;
                            continue;
                        }
                    }
                    tried[candidate.index]=true;
                    std::size_t const owner=seatOwner[candidate.index];
                    if(owner!=healers.size() && !place(place,owner,tried))continue;
                    seatOwner[candidate.index]=healer;
                    healerSeat[healer]=&candidate;
                    return true;
                }
                return false;
            };
            unsigned assignedHealers=0;
            for(std::size_t healer=0;healer<healers.size();++healer)
            {
                std::vector<bool> tried(grid.size(),false);
                if(placeHealer(placeHealer,healer,tried))++assignedHealers;
            }
            for(HealSeat* seat:healerSeat)
                if(seat)
                {
                    assign(seat->point,back);
                    support.push_back(seat->point);
                    routes.emplace(seat->point.tag,std::move(*seat->path));
                }
            if(!support.empty() && !std::all_of(front.begin(),front.end(),covered))continue;

            auto ordered=grid;
            std::stable_sort(ordered.begin(),ordered.end(),[&](Point const& a,Point const& b)
                {return Distance(a,profile.center)<Distance(b,profile.center);});
            std::vector<std::map<std::size_t,std::optional<Movement::PointsArray>>> rangedRoutes(ranged.size());
            auto placeRanged=[&](std::size_t index,std::size_t const& remaining,auto const& advance)
            {
                Player* member=ranged[index];
                for(std::size_t seat=0;seat<ordered.size() && remaining;++seat)
                {
                    Point point=ordered[seat];
                    if(!admit(member,point) || !covered(point))continue;
                    auto [route,inserted]=rangedRoutes[index].try_emplace(seat);
                    if(inserted)
                    {
                        Movement::PointsArray path;
                        if(pathTo(member,point,path))route->second=std::move(path);
                    }
                    if(!route->second)continue;
                    routes.emplace(point.tag,*route->second);
                    assign(point,back);
                    if(advance())return true;
                    back.pop_back();
                    occupied.pop_back();
                    seats.erase(point.tag);
                    routes.erase(point.tag);
                }
                return false;
            };
            bool const rangedSolved=AssignGeneratedSlots(ranged.size(),64,placeRanged);
            if(!rangedSolved)
                for(std::size_t index=0;index<ranged.size();++index)
                    placeRanged(index,1,[](){return true;});

            std::vector<Point> positions=occupied;
            bool const complete=seats.size()==movable.size();
            if(complete)
                for(Player* member:all)
                    if(std::none_of(occupied.begin(),occupied.end(),
                        [&](Point const& point){return point.tag==member->GetGUIDLow();}))
                        positions.push_back(At(member));
            bool allInRange=true;
            for(std::size_t i=0;i<positions.size() && allInRange;++i)
                for(std::size_t j=0;j<i && allInRange;++j)
                    allInRange=inGroupRange(positions[i],positions[j]);
            if(!allInRange)continue;

            float gap=lattice.radiusMax*2;
            for(Point const& point:back)gap=std::min(gap,gapFromFront(point));
            unsigned preferred=0;
            for(Point const& point:front)
                if(seats.count(point.tag) && preferredSide(players.at(point.tag),point))++preferred;
            if(std::make_tuple(complete,seats.size(),preferred,inner,assignedHealers,gap)
                <=std::make_tuple(bestComplete,plan.slots.size(),bestPreferred,bestInner,bestHealers,bestGap))
                continue;
            plan.slots=std::move(seats);
            plan.routes=std::move(routes);
            bestComplete=complete;
            bestInner=inner;
            bestPreferred=preferred;
            bestHealers=assignedHealers;
            bestRejects=std::move(rejects);
            bestGap=gap;
        }

        if(!bestComplete)
        {
            std::vector<Point> occupied=fixed;
            for(auto const& [guid,point]:plan.slots)occupied.push_back(point);
            auto positionOf=[&](Player* member)
            {
                auto const slot=plan.slots.find(member->GetGUIDLow());
                return slot==plan.slots.end()?At(member):slot->second;
            };
            LatticeConfig temporary=lattice;
            temporary.spacing=std::max(1.0f,lattice.spacing/3.0f);
            auto const grid=LatticeAroundTriangle(profile.center,temporary,profile.tankBearing);
            float const preferredSpacing=PackSpacing(rule);
            struct TemporaryOption
            {
                Point point;
                float clearance;
                float travel;
            };
            auto addTemporarySeat=[&](Player* member)
            {
                uint32 const guid=member->GetGUIDLow();
                if(plan.slots.count(guid))return;
                Point const current=At(member);
                bool const isHealer=partypos::RoleOf(member,boss)==partypos::ROLE_HEALER;
                auto const tank=players.find(profile.mainTank);
                std::vector<TemporaryOption> options;
                auto consider=[&](Point point)
                {
                    point.tag=guid;
                    point.footprint=current.footprint;
                    if(Endpoint(member,boss,point,profile,all))return;
                    float gap=preferredSpacing;
                    for(Point const& other:occupied)
                    {
                        float const distance=Distance(point,other);
                        if(!inGroupRange(point,other) || distance<point.footprint+other.footprint)return;
                        gap=std::min(gap,distance);
                    }
                    if(isHealer)
                    {
                        if(tank==players.end() || !covers(point,positionOf(tank->second)))return;
                    }
                    else if(!std::any_of(all.begin(),all.end(),[&](Player* healer)
                    {
                        return partypos::RoleOf(healer,boss)==partypos::ROLE_HEALER
                            && covers(positionOf(healer),point);
                    }))return;
                    options.push_back({point,gap,Distance(current,point)});
                };
                consider(current);
                for(Point const& point:grid)consider(point);
                std::stable_sort(options.begin(),options.end(),[](TemporaryOption const& a,TemporaryOption const& b)
                {
                    if(a.clearance!=b.clearance)return a.clearance>b.clearance;
                    return a.travel<b.travel;
                });
                unsigned pathAttempts=0;
                for(TemporaryOption const& option:options)
                {
                    if(++pathAttempts>16)break;
                    Movement::PointsArray path;
                    float cost=0;
                    Point const& point=option.point;
                    if(Distance(current,point)>tolerance && !Route(member,point,path,cost,tolerance))continue;
                    plan.slots.emplace(guid,point);
                    plan.routes.emplace(guid,std::move(path));
                    plan.temporarySlots.insert(guid);
                    occupied.push_back(point);
                    return;
                }
            };
            for(Player* member:healers)addTemporarySeat(member);
            for(Player* member:melee)addTemporarySeat(member);
            for(Player* member:ranged)addTemporarySeat(member);
            sLog.outError("[SPREAD-FALLBACK] inst=%u entry=%u normal=%u temporary=%u unassigned=%u",
                boss->GetInstanceId(),plan.entry,uint32(plan.slots.size()-plan.temporarySlots.size()),
                uint32(plan.temporarySlots.size()),uint32(movable.size()-plan.slots.size()));
        }
        if(!plan.slots.empty())plan.status=Status::Solved;
        sLog.outError("[SPREAD-LATTICE] inst=%u entry=%u inner=%u points=%u slots=%u groupGap=%.2f spacing=%.2f preferred=%u bossRadius=%.2f meleeRadius=%.2f",
            boss->GetInstanceId(),plan.entry,bestInner,generated,uint32(plan.slots.size()),bestGap,lattice.spacing,
            bestPreferred,boss->GetObjectBoundingRadius(),radius);
        for(Player* member:movable)
        {
            uint32 const guid=member->GetGUIDLow();
            if(plan.slots.count(guid))continue;
            Reject const& rejected=bestRejects[guid];
            sLog.outError("[SPREAD-LATTICE-UNASSIGNED] inst=%u entry=%u guid=%u role=%u candidates=%u spacing=%u terrain=%u range=%u body=%u los=%u hazard=%u route=%u",
                boss->GetInstanceId(),plan.entry,guid,unsigned(partypos::RoleOf(member,boss)),rejected.total,
                rejected.stage[0],rejected.stage[1],rejected.stage[2],rejected.stage[3],rejected.stage[4],rejected.stage[5],rejected.stage[7]);
        }
    }

    // Produces one shared assignment. Movement is deliberately separate so hazard,
    // control and phase ownership can suspend a member without replanning everyone.
    // Caller holds team.mutex.
    inline void BuildPlanLocked(Team& team,Player* bot,Unit* boss,Profile const& profile,
        std::vector<Player*> const& all,std::vector<Player*> const& movable,
        std::vector<Point> const& fixed,std::vector<uint32> const& roster,bool preserveRejected)
    {
        Plan& plan=team.plan;
        PlanGate const gate=plan.gate;
        std::vector<Point> rejected=preserveRejected?std::move(plan.rejectedRoutes):std::vector<Point>{};
        plan=Plan();plan.gate=gate;plan.rejectedRoutes=std::move(rejected);
        plan.entry=boss->GetEntry();plan.anchor=profile.center;plan.profile=profile;plan.roster=roster;plan.builtAt=WorldTimer::getMSTime();
        EncounterGroupMembership membership;
        auto const specs=EncounterGroups(bot->GetMapId(),plan.entry);
        if(specs.empty())
        {
            // Single-target encounters have one fighting group.
            for(unsigned guid:roster)membership.emplace(guid,0);
        }
        else
        {
            std::vector<GroupMember> members;
            for(Player* member:all)
                members.push_back({member->GetGUIDLow(),member->getClass(),partypos::RoleOf(member,boss)==partypos::ROLE_HEALER});
            std::sort(members.begin(),members.end(),[](GroupMember const& a,GroupMember const& b){return a.guid<b.guid;});
            GroupAssignment const assignment=AssignByComposition(specs,members);
            if(!assignment.complete || !assignment.unassigned.empty())
            {
                MarkBuilt(plan.gate);
                return;
            }
            for(std::size_t i=0;i<assignment.membersPerGroup.size();++i)
                for(unsigned guid:assignment.membersPerGroup[i])membership.emplace(guid,specs[i].index);
        }
        if(profile.layout.liveMelee)
        {
            BuildMeleeLatticePlan(plan,boss,all,movable,fixed,membership);
            for(auto const& [guid,slot]:plan.slots)
                sLog.outError("[SPREAD-SLOT] map=%u inst=%u entry=%u guid=%u x=%.3f y=%.3f z=%.3f centerX=%.3f centerY=%.3f centerZ=%.3f temporary=%u",
                    plan.gate.scope.map,plan.gate.scope.instance,plan.entry,guid,slot.x,slot.y,slot.z,plan.anchor.x,plan.anchor.y,plan.anchor.z,
                    uint32(plan.temporarySlots.count(guid)));
            sLog.outError("[SPREAD-PLAN] map=%u inst=%u entry=%u group=%u status=%u slots=%u layout=melee_lattice",
                plan.gate.scope.map,plan.gate.scope.instance,plan.entry,bot->GetGroup()->GetId(),uint32(plan.status),uint32(plan.slots.size()));
            MarkBuilt(plan.gate);
            return;
        }
        std::vector<std::vector<Candidate>> candidates;
        std::vector<Reject> rejects(movable.size());
        auto rejectedRoute=[&](Point const& point)
        {
            for(Point const& rejected:plan.rejectedRoutes)
                if(rejected.tag==point.tag && Distance(rejected,point)<0.001f)return true;
            return false;
        };
        if(profile.layout.slotFirst)
        {
            // Seats come straight from the boss fight point and the standing rule:
            // an outer ring and a melee ring. No candidate pool, no routing, no
            // per-member domain and no final sweep - just the geometry, then the
            // nearest empty seat per member.
            float reach=0;
            bool haveReach=false;
            for(Player* member:movable)
                if(profile.layout.IsInner(partypos::RoleOf(member,boss)))
                {
                    float const r=member->GetCombinedCombatReach(boss,true);
                    reach=haveReach?std::min(reach,r):r;
                    haveReach=true;
                }
            float const meleeRadius=std::max(0.0f,reach-profile.geometry.arrivalTolerance-0.15f);
            // Every seat must still be legal: real floor, no body blocking it,
            // no hazard under it, and an outer seat must see the boss.
            auto legal=[&](Point& p,bool mustSeeBoss)->bool
            {
                float ground=0;
                if(!partypos::TerrainOK(bot->GetMap(),plan.anchor.z,p.x,p.y,ground))return false;
                p.z=ground;
                p.footprint=bot->GetObjectBoundingRadius();
                if(!partypos::SafeFromHazards(bot,p.x,p.y))return false;
                if(mustSeeBoss && !bot->GetMap()->IsInLineOfSight(p.x,p.y,p.z+1.5f,
                    boss->GetPositionX(),boss->GetPositionY(),boss->GetPositionZ()+1.5f,false))return false;
                return true;
            };
            std::vector<Point> innerSeats,outerSeats;
            unsigned rejectedInner=0,rejectedOuter=0;
            for(Point seat:RingSeats(plan.anchor,meleeRadius,profile.layout.innerCapacity,profile.tankBearing))
            {
                if(legal(seat,false))innerSeats.push_back(seat);
                else ++rejectedInner;
            }
            for(Point seat:RingSeats(plan.anchor,profile.layout.outerRadius,
                    profile.layout.outerSlots,profile.layout.outerAnchorRad))
            {
                if(legal(seat,true))outerSeats.push_back(seat);
                else ++rejectedOuter;
            }
            plan.rejectedRoutes.clear();
            sLog.outError("[SPREAD-SEATS-LEGAL] inst=%u inner_ok=%u inner_rejected=%u outer_ok=%u outer_rejected=%u",
                bot->GetInstanceId(),unsigned(innerSeats.size()),rejectedInner,
                unsigned(outerSeats.size()),rejectedOuter);
            std::vector<std::pair<unsigned,Point>> innerMembers,outerMembers;
            for(Player* member:movable)
                (profile.layout.IsInner(partypos::RoleOf(member,boss))?innerMembers:outerMembers)
                    .push_back({member->GetGUIDLow(),At(member)});
            Player* driver=nullptr;
            for(Player* member:movable)
                if(PlayerbotAI::IsTank(member))
                {
                    if(!driver || member==bot)driver=member;
                    if(boss->GetVictim()==member){driver=member;break;}
                }
            if(Player* assigned=encountergroup::PlannedOwner(bot,boss->GetEntry()))driver=assigned;
            plan.profile.mainTank=driver?driver->GetGUIDLow():0;
            SeatAssignment const inner=AssignSeats(innerMembers,innerSeats,profile.geometry.maxOccupants,{},plan.profile.mainTank);
            SeatAssignment const outer=AssignSeats(outerMembers,outerSeats,profile.geometry.maxOccupants);
            plan.slots=inner.seats;
            plan.slots.insert(outer.seats.begin(),outer.seats.end());
            plan.status=(inner.overflow||outer.overflow)?Status::NoSolution:Status::Solved;
            sLog.outError("[SPREAD-SEATS] inst=%u entry=%u point=(%.3f,%.3f,%.3f) inner=%u/%u outer=%u/%u melee_radius=%.2f ring_radius=%.2f overflow=%u status=%u",
                bot->GetInstanceId(),plan.entry,plan.anchor.x,plan.anchor.y,plan.anchor.z,
                unsigned(inner.seats.size()),unsigned(innerSeats.size()),
                unsigned(outer.seats.size()),unsigned(outerSeats.size()),
                meleeRadius,profile.layout.outerRadius,inner.overflow+outer.overflow,unsigned(plan.status));
            // Seats are frozen for the pull, so one route per assigned member is
            // enough: the non-tank movement path (PreparedRoute) requires a cached
            // path with at least two points and denies the member without one. The
            // route is measured from the member's position at plan time; the mover
            // later joins that path from wherever it is. A failed route is left out
            // and logged once - never fabricated and never used to deny the seat.
            // A retry rebuilds the route set from scratch; seats stay frozen.
            plan.routes.clear();
            std::map<unsigned,Player*> byGuid;
            for(Player* member:all)byGuid[member->GetGUIDLow()]=member;
            for(auto const& seat:plan.slots)
            {
                if (plan.entry == 23574 && std::getenv("BOT_KARA_AUDIT"))
                    sLog.outError("[SPREAD-SEAT] inst=%u entry=%u guid=%u x=%.3f y=%.3f z=%.3f",
                        bot->GetInstanceId(), plan.entry, seat.first, seat.second.x, seat.second.y, seat.second.z);
                auto const member=byGuid.find(seat.first);
                Movement::PointsArray path;float cost=0;char const* failure="route";
                bool const routed=member!=byGuid.end()
                    && Route(member->second,seat.second,path,cost,profile.geometry.arrivalTolerance,&failure);
                if(!routed || path.size()<2)
                {
                    // [2026-12-10 站长口径] 圣女大厅实测 8/8 座位 reason=navmesh：落点本身
                    //   走不到时**先退"能走多远走多远"**（RouteEnd::Advance），把成员朝座位
                    //   方向推过去，至少不会全员原地卡住；再失败才放弃并记录起点供定位。
                    Movement::PointsArray advance;float advanceCost=0;char const* advanceFailure="route";
                    bool const advanced=member!=byGuid.end()
                        && Route(member->second,seat.second,advance,advanceCost,
                            profile.geometry.arrivalTolerance,&advanceFailure,RouteEnd::Advance)
                        && advance.size()>=2;
                    if(advanced)
                    {
                        sLog.outError("[SPREAD-SEATS-ROUTE] inst=%u guid=%u accepted=1 partial=1 reason=%s x=%.3f y=%.3f z=%.3f",
                            bot->GetInstanceId(),seat.first,failure?failure:"route",seat.second.x,seat.second.y,seat.second.z);
                        plan.routes[seat.first]=std::move(advance);
                        continue;
                    }
                    sLog.outError("[SPREAD-SEATS-ROUTE] inst=%u guid=%u accepted=0 reason=%s x=%.3f y=%.3f z=%.3f from=%.3f,%.3f,%.3f advance=%s",
                        bot->GetInstanceId(),seat.first,failure?failure:"short",seat.second.x,seat.second.y,seat.second.z,
                        member!=byGuid.end()?member->second->GetPositionX():0.0f,
                        member!=byGuid.end()?member->second->GetPositionY():0.0f,
                        member!=byGuid.end()?member->second->GetPositionZ():0.0f,
                        advanceFailure?advanceFailure:"short");
                    continue;
                }
                plan.routes[seat.first]=std::move(path);
            }
            // 座位冻结，但"路线没凑齐"不是完成：记 routesIncomplete，交给 NextStep()
            //   按 PlanRetryMs 节流重算；人走到可达位置后下一轮就能补齐路线。
            plan.gate.routesIncomplete = plan.routes.size() < plan.slots.size();
            if (plan.gate.routesIncomplete)
                sLog.outError("[SPREAD-SEATS-RETRY] inst=%u entry=%u routed=%u seats=%u",
                    bot->GetInstanceId(), plan.entry, unsigned(plan.routes.size()), unsigned(plan.slots.size()));
            MarkBuilt(plan.gate);
            return;
        }
        PackAudit pack;
        PackResult const packed=BuildGroundLayouts(bot,boss,profile,movable,pack);
        auto const trialPools=PackTrialPools(packed,4);
        pack.pools=unsigned(trialPools.size());
        std::map<unsigned,bool> healer;
        std::map<unsigned,Player*> players;
        for(Player* member:all)
        {
            uint8 const role=partypos::RoleOf(member,boss);
            healer[member->GetGUIDLow()]=role==partypos::ROLE_HEALER;
            players[member->GetGUIDLow()]=member;
        }
        std::map<std::pair<unsigned,unsigned>,float> supportRanges;
        std::map<unsigned,float> magicRanges;
        for(auto const& h:players)
        {
            if(healer[h.first])
                for(auto const& patient:players)
                    if(patient.first!=h.first)supportRanges[{h.first,patient.first}]=std::min(partypos::UsableCombatRange(h.second,patient.second,partypos::ROLE_HEALER),ai::dpsfsm::HealingTargetRange(h.second));
            // Magic coverage has its own explicit provider mask. A healing edge
            // never implies that its healer supplies dispel coverage.
            if(profile.layout.magicProviderMask&(1u<<partypos::RoleOf(h.second,boss)))
            {
                float const range=MagicDispelRange(h.second);
                if(range>0)magicRanges[h.first]=range;
            }
        }
        // Group layer: the positioned single-boss encounters are the degenerate
        // case. A group is not a formation - it is only a gather point plus its
        // members, its healers and the boss entries it owns: no seats, no slots,
        // no ring and no hexagonal packing. The list always holds exactly one group
        // (the whole party, this boss), so the coverage it asks for is exactly the
        // party-wide coverage the encounter had before the group layer existed.
        // No database, no multi-group split and no new command.
        auto GroupList=[&]()
        {
            EncounterGroup group;
            group.name="raid";
            group.anchor=profile.center; // gather point only; not a seat layout
            group.members=roster;
            for(Player* member:all)
                if(partypos::RoleOf(member,boss)==partypos::ROLE_HEALER)
                    group.healers.push_back(member->GetGUIDLow());
            group.targets={plan.entry};
            return std::vector<EncounterGroup>{group};
        };
        std::vector<EncounterGroup> const groups=GroupList();
        auto pairAllowed=[&](Point const& a,Point const& b)
        {
            if(rejectedRoute(a) || rejectedRoute(b))return false;
            if(!WithinEncounterGroupRange(a,b,membership,profile.geometry.arrivalTolerance))return false;
            bool const healEdge=healer[a.tag] || healer[b.tag];
            if(healEdge)
            {
                float range=profile.healerMemberRangeMax>0?profile.healerMemberRangeMax:100.0f;
                if(healer[a.tag])range=std::min(range,supportRanges.at({a.tag,b.tag}));
                if(healer[b.tag])range=std::min(range,supportRanges.at({b.tag,a.tag}));
                if(Distance(a,b)+2*profile.geometry.arrivalTolerance>=range)return false;
            }
            return !(profile.pairLos || healEdge)
                || bot->GetMap()->IsInLineOfSight(a.x,a.y,a.z+1.5f,b.x,b.y,b.z+1.5f,false);
        };
        unsigned attempt=0; // trial pool currently being solved (route cache key)
        std::map<std::tuple<unsigned,unsigned,std::size_t>,bool> routeResults;
        std::map<std::tuple<unsigned,unsigned,std::size_t>,Movement::PointsArray> validatedRoutes;
        std::map<uint32,Movement::PointsArray> selectedRoutes;
        auto covered=[&](std::vector<Point> const& assignment)
        {
            for(std::size_t i=0;i<assignment.size();++i)
            {
                Point const& p=assignment[i];
                // Cache by exact candidate, not only by member/assignment index.
                // The attempt is part of the key: a later pool may reuse the same
                // index for a different point.
                std::size_t candidateIndex=0;
                for(;candidateIndex<candidates[i].size();++candidateIndex)
                {
                    Point const& c=candidates[i][candidateIndex].point;
                    if(c.x==p.x && c.y==p.y && c.z==p.z)break;
                }
                auto const cacheKey=std::make_tuple(attempt,p.tag,candidateIndex);
                auto found=routeResults.find(cacheKey);
                if(found==routeResults.end())
                {
                    Movement::PointsArray path;float cost=0;
                    bool const valid=Route(players.at(p.tag),p,path,cost,profile.geometry.arrivalTolerance);
                    found=routeResults.emplace(cacheKey,valid).first;
                    if(valid)validatedRoutes[cacheKey]=std::move(path);
                    if(!valid && !rejectedRoute(p))plan.rejectedRoutes.push_back(p);
                    if(!valid && std::getenv("BOT_KARA_AUDIT"))
                        sLog.outError("[SPREAD-PREP-ROUTE] inst=%u guid=%u accepted=0 x=%.3f y=%.3f z=%.3f",bot->GetInstanceId(),p.tag,p.x,p.y,p.z);
                }
                if(!found->second)return false;
                selectedRoutes[p.tag]=validatedRoutes.at(cacheKey);
            }
            std::map<unsigned,Point> positions;
            for(auto const& player:players)positions[player.first]=At(player.second);
            for(auto const& p:assignment)positions[p.tag]=p;
            // Magic coverage has its own explicit provider mask and is unchanged: a
            // healing edge never implies that its healer supplies dispel coverage.
            if(profile.layout.RequiresMagicCoverage())
            {
                for(auto const& patient:positions)
                {
                    bool magic=false;
                    for(auto const& h:magicRanges)
                    {
                        if(h.second<=0)continue;
                        Point const& a=positions.at(h.first);Point const& b=patient.second;
                        if(Distance(a,b)+2*profile.geometry.arrivalTolerance>=h.second)continue;
                        if(!bot->GetMap()->IsInLineOfSight(a.x,a.y,a.z+1.5f,b.x,b.y,b.z+1.5f,false))continue;
                        magic=true;break;
                    }
                    if(!magic)return false;
                }
            }
            // Group coverage for the ground-packed path. The single group holds the
            // whole party, and healerCovers() is exactly the heal-edge predicate
            // pairAllowed() already applied to every pair (support range, and LOS -
            // a heal edge always requires LOS). One group containing everyone is
            // therefore the party-wide result, not a new requirement.
            {
                auto healerCovers=[&](Point const& from,Point const& to)->bool
                {
                    float range=profile.healerMemberRangeMax>0?profile.healerMemberRangeMax:100.0f;
                    auto const support=supportRanges.find({from.tag,to.tag});
                    if(support!=supportRanges.end())range=std::min(range,support->second);
                    if(Distance(from,to)+2*profile.geometry.arrivalTolerance>=range)return false;
                    return bot->GetMap()->IsInLineOfSight(from.x,from.y,from.z+1.5f,to.x,to.y,to.z+1.5f,false);
                };
                CoverageState const coverage=EvaluateCoverage(groups.front(),positions,healerCovers);
                if(coverage.uncoveredMembers)return false;
            }
            for(auto const& p:fixed)positions[p.tag]=p;
            for(auto a=positions.begin();a!=positions.end();++a)
                for(auto b=positions.begin();b!=a;++b)
                    if(!WithinEncounterGroupRange(a->second,b->second,membership,profile.geometry.arrivalTolerance))return false;
            return true;
        };
        Rule solveRule=profile.geometry;
        if(profile.layout.unified)solveRule.radiusMin=0; // Endpoint enforces each role's own radial band.
        unsigned const attempts=unsigned(trialPools.size());
        // Routes one pool, builds its per-member domains, then runs the unchanged
        // Solve()/covered() pair. SolveTrials() invokes this in order with a share
        // of the single configured budget; the total is never multiplied by the
        // number of layouts.
        auto solvePool=[&](unsigned pool,std::size_t budget)->Result
        {
            attempt=pool;
            std::vector<Point> routed;
            std::vector<unsigned> support;
            std::size_t usable=0; // slots with at least one member domain (audit)
            routed=RouteGroundPool(bot,boss,profile,movable,fixed,trialPools[pool],pack);
            support.assign(routed.size(),0);
            rejects.assign(movable.size(),Reject());
            candidates.assign(movable.size(),{});
            for(std::size_t i=0;i<movable.size();++i)
                candidates[i]=CandidatesFromPool(movable[i],boss,profile,all,routed,rejects[i],rejectedRoute,&support);
            for(unsigned count:support)if(count)++usable;
            pack.poolCapacity.push_back(routed.size());
            pack.poolUsable.push_back(usable);
            if(routed.size()>pack.constructed || (routed.size()==pack.constructed && usable>pack.usable))
            {
                pack.constructed=routed.size();pack.usable=usable;
                pack.pool=routed;pack.support=support;pack.chosenPool=pool;
            }
            selectedRoutes.clear();
            // slotFirst already returned above, so every plan that reaches this
            // point is solved by the geometric solver over the built domains.
            Result const r=Solve(candidates,plan.anchor,solveRule,fixed,pairAllowed,budget,covered);
            if(r.status==Status::Solved)
            {
                // Audit the layout that actually produced the assignment; on a
                // solved plan capacity/usable describe that construction so
                // matched is never compared against a different pool's capacity.
                pack.constructed=routed.size();pack.usable=usable;
                pack.pool=routed;pack.support=support;pack.chosenPool=pool;
            }
            return r;
        };
        TrialOutcome const trial=SolveTrials(attempts,profile.budget,solvePool);
        Result const& result=trial.result;
        plan.status=result.status;
        {
            // Distinguish a genuinely short ground pack from role/coverage matching
            // failure: capacity/usable are constructed slot counts, not area math.
            // A match failure on every tried construction is reported as such; it
            // is not a global NoSolution claim. An attempt cut off by the shared
            // budget stays BudgetExceeded instead of being flattened into NoSolution.
            char const* reason="solved";
            if(result.status!=Status::Solved)
            {
                if(pack.constructed<movable.size())reason="capacity_short";
                else if(pack.usable<movable.size())reason="usable_short";
                else if(trial.budgetExhausted)reason="match_unresolved_budget";
                else reason="constructed_unmatched";
            }
            if(trial.attempts>1)
                for(unsigned a=0;a<trial.attempts;++a)
                    sLog.outError("[SPREAD-PACK-POOL] inst=%u entry=%u pool=%u points=%u usable=%u status=%u visited=%u budget=%u",
                        bot->GetInstanceId(),plan.entry,a,
                        a<pack.poolCapacity.size()?uint32(pack.poolCapacity[a]):0u,
                        a<pack.poolUsable.size()?uint32(pack.poolUsable[a]):0u,
                        uint32(trial.status[a]),uint32(trial.visitedPerPool[a]),uint32(trial.budgetPerPool[a]));
            sLog.outError("[SPREAD-PACK] map=%u inst=%u entry=%u layout=local required=%u fixed=%u generated=%u phases=%u translations=%u layouts=%u phaseStepDeg=%.1f chosenPhase=%u chosenTranslation=%u chosenAngleDeg=%.1f spacing=%.2f admitted=%u terrain=%u radius=%u body=%u los_center=%u hazard=%u routed=%u route_rejected=%u fixed_blocked=%u capacity=%u capacity_kind=constructed usable=%u matched=%u status=%u visited=%u budget=%u pools=%u attempts=%u chosenPool=%u reason=%s",
                plan.gate.scope.map,plan.gate.scope.instance,plan.entry,uint32(movable.size()),uint32(fixed.size()),
                uint32(pack.generated),pack.phases,pack.translations,pack.layouts,pack.phaseStepDeg,
                pack.chosenPhase,pack.chosenTranslation,pack.chosenAngleDeg,pack.spacing,
                uint32(pack.admitted),uint32(pack.terrain),uint32(pack.radius),uint32(pack.body),uint32(pack.losCenter),
                uint32(pack.hazard),uint32(pack.routed),uint32(pack.routeRejected),uint32(pack.fixedBlocked),
                uint32(pack.constructed),uint32(pack.usable),uint32(result.status==Status::Solved?result.slots.size():0),
                uint32(result.status),uint32(result.visited),profile.budget,pack.pools,trial.attempts,pack.chosenPool,reason);
            if(std::getenv("BOT_KARA_AUDIT"))
                for(std::size_t s=0;s<pack.pool.size();++s)
                    sLog.outError("[SPREAD-PACK-SLOT] inst=%u index=%u x=%.3f y=%.3f z=%.3f support=%u",
                        bot->GetInstanceId(),uint32(s),pack.pool[s].x,pack.pool[s].y,pack.pool[s].z,
                        s<pack.support.size()?pack.support[s]:0u);
        }
        if(result.status!=Status::Solved && std::getenv("BOT_KARA_AUDIT"))
        {
            static std::set<std::pair<uint32,uint32>> diagnosed;
            if(diagnosed.insert({bot->GetInstanceId(),boss->GetGUIDLow()}).second)
            {
                Rule noPairMax=solveRule;noPairMax.pairDistanceMax=0;
                Rule smallGap=solveRule;smallGap.separation=1.01f;smallGap.bounceDistance=0;
                auto allow=[](Point const&,Point const&){return true;};
                auto noLos=Solve(candidates,plan.anchor,solveRule,fixed,allow,profile.budget);
                auto noMax=Solve(candidates,plan.anchor,noPairMax,fixed,pairAllowed,profile.budget);
                auto noGap=Solve(candidates,plan.anchor,smallGap,fixed,pairAllowed,profile.budget);
                auto noFixed=Solve(candidates,plan.anchor,solveRule,{},pairAllowed,profile.budget);
                sLog.outError("[SPREAD-DIAG] inst=%u entry=%u fixed=%u members=%u normal=%u noLOS=%u noPairMax=%u smallGap=%u noFixed=%u center=%.3f,%.3f,%.3f tolerance=%.3f",
                    bot->GetInstanceId(),boss->GetEntry(),uint32(fixed.size()),uint32(movable.size()),uint32(result.status),
                    uint32(noLos.status),uint32(noMax.status),uint32(noGap.status),uint32(noFixed.status),
                    plan.anchor.x,plan.anchor.y,plan.anchor.z,profile.geometry.arrivalTolerance);
                for(std::size_t i=0;i<movable.size();++i)
                {
                    sLog.outError("[SPREAD-DOMAIN] inst=%u guid=%u role=%u candidates=%u footprint=%.3f",
                        bot->GetInstanceId(),movable[i]->GetGUIDLow(),partypos::RoleOf(movable[i],boss),uint32(candidates[i].size()),movable[i]->GetObjectBoundingRadius());
                    for(auto const& c:candidates[i])sLog.outError("[SPREAD-CANDIDATE] inst=%u guid=%u x=%.3f y=%.3f z=%.3f footprint=%.3f cost=%.3f",
                        bot->GetInstanceId(),movable[i]->GetGUIDLow(),c.point.x,c.point.y,c.point.z,c.point.footprint,c.cost);
                }
                for(auto const& p:fixed)sLog.outError("[SPREAD-FIXED] inst=%u x=%.3f y=%.3f z=%.3f footprint=%.3f",bot->GetInstanceId(),p.x,p.y,p.z,p.footprint);
            }
        }
        if(result.status==Status::Solved)
            for(std::size_t i=0;i<movable.size();++i)
            {
                Point const& slot=result.slots[i];
                uint32 const guid=movable[i]->GetGUIDLow();
                plan.slots[guid]=slot;
                plan.routes[guid]=std::move(selectedRoutes.at(guid));
                sLog.outError("[SPREAD-SLOT] map=%u inst=%u entry=%u guid=%u x=%.3f y=%.3f z=%.3f centerX=%.3f centerY=%.3f centerZ=%.3f",
                    plan.gate.scope.map,plan.gate.scope.instance,plan.entry,movable[i]->GetGUIDLow(),slot.x,slot.y,slot.z,plan.anchor.x,plan.anchor.y,plan.anchor.z);
            }
        if(std::getenv("BOT_KARA_AUDIT"))
            for(std::size_t i=0;i<movable.size();++i)
            {
                Reject const& r=rejects[i];
                sLog.outError("[SPREAD-ADMIT] inst=%u guid=%u accepted=%u sampled=%u terrain=%u radius=%u body=%u los_center=%u spell_range=%u healer_coverage=%u route=%u",
                    bot->GetInstanceId(),movable[i]->GetGUIDLow(),uint32(candidates[i].size()),r.total,
                    r.stage[1],r.stage[2],r.stage[3],r.stage[4],r.stage[5],r.stage[6],r.stage[7]);
            }
        sLog.outError("[SPREAD-PLAN] map=%u inst=%u entry=%u group=%u status=%u slots=%u visited=%u R=%.2f l=%.2f n=%u",
            plan.gate.scope.map,plan.gate.scope.instance,plan.entry,bot->GetGroup()->GetId(),uint32(result.status),uint32(plan.slots.size()),uint32(result.visited),
            profile.geometry.radiusMax,profile.geometry.separation,profile.geometry.maxAffected);
        MarkBuilt(plan.gate);
    }
    // The configured encounter actually live for this group. Read-only: picks the
    // lowest-GUID engaged/prepared boss and the rule row that describes it.
    inline Creature* EngagedBoss(Player* bot,std::map<std::pair<uint32,uint32>,Profile> const& rules,
        Unit* preparedBoss,Profile& profile)
    {
        if(preparedBoss)
        {
            auto const rule=rules.find({bot->GetMapId(),preparedBoss->GetEntry()});
            if(rule==rules.end() || !preparedBoss->IsAlive() || !preparedBoss->IsInMap(bot)
                || preparedBoss->GetTypeId()!=TYPEID_UNIT)return nullptr;
            profile=rule->second;
            return static_cast<Creature*>(preparedBoss);
        }
        Creature* boss=nullptr;
        for(auto const& rule:rules)
        {
            if(rule.first.first!=bot->GetMapId())continue;
            // An engaged member is at most across the configured arena from its
            // boss. Query that encounter's entries and extent, never the map store.
            float const range=std::max(40.0f,2.0f*rule.second.geometry.radiusMax+rule.second.bossTolerance);
            CreatureList nearby;
            GetCreatureListWithEntryInGrid(nearby,bot,rule.first.second,range);
            for(Creature* c:nearby)
                if(partypos::EngagedByParty(bot,c)
                    && (!boss || c->GetObjectGuid()<boss->GetObjectGuid()))
                {boss=c;profile=rule.second;}
        }
        return boss;
    }
    inline void UpdateSlotFirstTank(Plan& plan,Unit* boss,std::vector<Player*> const& movable)
    {
        if(!plan.profile.layout.slotFirst || !boss)return;
        if(!movable.empty() && encountergroup::PlannedOwner(movable.front(),boss->GetEntry()))return;
        Unit* victim=boss->GetVictim();
        Player* tank=victim && victim->GetTypeId()==TYPEID_PLAYER?static_cast<Player*>(victim):nullptr;
        if(!tank || !PlayerbotAI::IsTank(tank)
            || std::find(movable.begin(),movable.end(),tank)==movable.end())return;
        uint32 const previous=plan.profile.mainTank,current=tank->GetGUIDLow();
        if(!RebindDriverSeat(plan.slots,previous,current))return;
        plan.profile.mainTank=current;
        // Cached paths belong to their original member, not just to an endpoint.
        // Re-admit only the two exchanged seats; keep everyone else's plan frozen.
        for(Player* member:movable)
            if(member->GetGUIDLow()==previous || member->GetGUIDLow()==current)
            {
                uint32 const guid=member->GetGUIDLow();
                plan.routes.erase(guid);
                auto const seat=plan.slots.find(guid);
                Movement::PointsArray path;float cost=0;
                if(seat!=plan.slots.end() && Route(member,seat->second,path,cost,plan.profile.geometry.arrivalTolerance)
                    && path.size()>=2)plan.routes[guid]=std::move(path);
            }
        sLog.outError("[SPREAD-TANK-DRIVER] inst=%u entry=%u previous=%u current=%u",
            tank->GetInstanceId(),boss->GetEntry(),previous,current);
    }
    inline bool Slot(Player* bot,Point& destination,Profile& profile,Unit* preparedBoss=nullptr,Unit** liveBoss=nullptr)
    {
        if(!bot || !bot->IsAlive() || !bot->IsInWorld() || (!bot->IsInCombat() && !preparedBoss) || !bot->GetGroup())return false;
        auto const rules=Profiles();
        auto team=FindTeam(bot);
        Unit* boss=nullptr;
        if(team)
        {
            std::lock_guard<std::mutex> lock(team->mutex);
            Plan& plan=team->plan;
            bool const live=plan.gate.scope.map==bot->GetMapId() && plan.gate.scope.instance==bot->GetInstanceId();
            Creature* owner=live && plan.gate.scope.boss
                ? bot->GetMap()->GetCreature(ObjectGuid(plan.gate.scope.boss)) : nullptr;
            // Every successful plan for this scope owns its boss and its profile
            // snapshot, latched (BeginPull) or not (Slot built it during combat).
            // Only a gone/dead owner or a different map/instance releases it here;
            // leaving combat is the next-pull lifecycle's job (ResetPlan).
            PlanOwnerDecision const use=PlanOwnerUse(plan.gate,plan.status==Status::Solved,live,
                owner && owner->IsAlive(),
                owner && (owner==preparedBoss || partypos::EngagedByParty(bot,owner)));
            if(use.owner==PlanOwner::Reset)
            {
                // The pull is over: the boss is gone or dead, or the party left this
                // map/instance. A solved plan is never regenerated for the same pull,
                // but the next engagement must start from a clean context.
                plan=Plan();team->anchor=PullAnchor();
            }
            else if(use.owner==PlanOwner::Adopt)
            {
                // Never re-count a successful solve after a configuration refresh;
                // an unfinished plan may still follow the current configuration.
                boss=owner;
                if(use.snapshot)profile=plan.profile;
                else
                {
                    auto rule=rules.find({bot->GetMapId(),owner->GetEntry()});
                    if(rule!=rules.end())profile=rule->second;
                    else if(plan.gate.built)profile=plan.profile;
                    else return false;
                }
            }
            else if(use.owner==PlanOwner::Hold)
            {
                // Boss alive but this pull has not engaged yet: preparation keeps a
                // latched plan instead of clearing it. A plan that is not latched may
                // belong to a pull that already ended, so look for a different live
                // engagement before refusing to plan.
                if(plan.gate.latched)return false;
                boss=EngagedBoss(bot,rules,preparedBoss,profile);
                if(!boss)return false; // preparation: keep the plan untouched
                if(boss->GetObjectGuid().GetRawValue()==plan.gate.scope.boss)
                    profile=plan.profile; // same pull, engaged in the meantime
            }
        }
        if(!boss)boss=EngagedBoss(bot,rules,preparedBoss,profile);
        if(!boss)return false;
        // Only a configured encounter reaches this point; create the registry entry
        // after the rule/boss lookup so an unconfigured combat group never gains one.
        if(!team)team=TeamFor(bot);
        // Other encounter profiles retain their existing tank anchor behavior.
        if(PlayerbotAI::IsTank(bot) && !profile.layout.unified)
        {
            Point center;float bearing=0;
            {
                std::lock_guard<std::mutex> lock(team->mutex);
                AnchorLocked(*team,bot,boss,profile);
                center=team->anchor.center;bearing=team->anchor.bearing;
            }
            destination=center;destination.footprint=bot->GetObjectBoundingRadius();
            float const reach=std::max(1.0f,boss->GetCombinedCombatReach(bot));
            destination.x+=reach*std::cos(bearing);destination.y+=reach*std::sin(bearing);
            float ground=destination.z;
            bool admitted=partypos::TerrainOK(bot->GetMap(),destination.z,destination.x,destination.y,ground);
            if(admitted)
            {
                destination.z=ground;
                admitted=partypos::SafeFromHazards(bot,destination.x,destination.y);
            }
            {
                std::lock_guard<std::mutex> lock(team->mutex);
                // Ownership requires a successfully admitted endpoint, not merely a
                // computed anchor. A blocked endpoint must not suppress movement.
                team->anchor.admitted=admitted;
            }
            return admitted;
        }
        if(!(profile.moveMask&(1u<<partypos::RoleOf(bot,boss))))return false;
        std::vector<Player*> all,movable;std::vector<Point> fixed;std::vector<uint32> roster;
        Gather(bot,boss,profile,preparedBoss,all,movable,fixed,roster);
        uint32 const now=WorldTimer::getMSTime();
        std::lock_guard<std::mutex> lock(team->mutex);
        Plan& plan=team->plan;
        PlanScope scope;
        scope.map=bot->GetMapId();scope.instance=bot->GetInstanceId();
        scope.boss=boss->GetObjectGuid().GetRawValue();scope.request=plan.gate.scope.request;
        bool sameScope=plan.gate.scope.SamePull(scope);
        if(profile.layout.liveMelee && boss != kargath::ActiveBoss(bot))
        {
            if(!sameScope || plan.status!=Status::Solved)
            {
                Unit* victim=boss->GetVictim();
                Player* tank=victim && victim->GetTypeId()==TYPEID_PLAYER?static_cast<Player*>(victim):nullptr;
                if(!tank || tank->GetGroup()!=bot->GetGroup() || !PlayerbotAI::IsTank(tank)
                    || boss->IsMoving() || !tank->CanReachWithMeleeAttack(boss))return false;
                profile.center=At(boss);
                profile.mainTank=tank->GetGUIDLow();
                profile.tankBearing=boss->GetAngle(tank);
            }
        }
        PlanStep const step=NextStep(plan.gate,sameScope,plan.status==Status::Solved,plan.builtAt,now,plan.profile.layout.slotFirst,plan.gate.routesIncomplete);
        if(step==PlanStep::Build || step==PlanStep::Retry)
        {
            // Retrying one scope keeps its rejected-route pruning; a new pull starts
            // clean. The profile search budget is never raised for a retry.
            bool const preserve=plan.builtAt!=0 && plan.gate.scope.SamePull(scope);
            if(step==PlanStep::Build && plan.gate.latched && !plan.gate.scope.SamePull(scope))
            {
                // A latched plan for another boss/instance must not leak into this one.
                PlanGate gate;gate.scope=scope;
                plan=Plan();plan.gate=gate;team->anchor=PullAnchor();
            }
            else if(!plan.gate.latched)plan.gate.scope=scope;
            BuildPlanLocked(*team,bot,boss,profile,all,movable,fixed,roster,preserve);
        }
        UpdateSlotFirstTank(plan,boss,movable);
        if(plan.profile.layout.slotFirst)profile=plan.profile;
        if(liveBoss)*liveBoss=boss;
        auto found=plan.slots.find(bot->GetGUIDLow());
        if(found==plan.slots.end())return false;
        // The formation stays fixed; only the live tank inherits its driver seat.
        destination=found->second;
        return true;
    }
    // Starts (or reuses) the single spread plan for a pull. A solved plan is
    // frozen for the rest of the pull; a changed preparation token never re-counts
    // it. A failed solve is retried on the same scope after PlanRetryMs with the
    // same budget and rejected-route pruning. Damage, position, LOS, boss movement
    // and death never trigger a retry; ResetPlan() begins the next pull.
    inline bool BeginPull(Player* bot,Unit* boss,uint32 request)
    {
        if(!bot || !bot->IsAlive() || !bot->IsInWorld() || !bot->GetMap() || !bot->GetGroup())return false;
        if(!boss || !boss->IsAlive() || boss->GetMap()!=bot->GetMap())return false;
        if(!encountergroup::ReadyPullAllowed(bot,boss))return false;
        PlanScope scope;
        scope.map=bot->GetMapId();scope.instance=bot->GetInstanceId();
        scope.boss=boss->GetObjectGuid().GetRawValue();scope.request=request;
        // A solved pull needs no configuration lookup: it executes the profile
        // snapshot it was solved with for the rest of the pull. A successful
        // Slot-owned plan for the same scope is adopted instead of re-solved.
        auto existing=FindTeam(bot);
        if(existing)
        {
            std::lock_guard<std::mutex> lock(existing->mutex);
            Plan& plan=existing->plan;
            if(plan.gate.scope.SamePull(scope) && plan.status==Status::Solved)
            {
                plan.gate.latched=true;
                plan.gate.scope.request=request;
                return true;
            }
        }
        auto const rules=Profiles();
        auto const rule=rules.find({bot->GetMapId(),boss->GetEntry()});
        if(rule==rules.end())return false;
        Profile const profile=rule->second;
        // The live melee radius is only useful once the tank has stopped the boss.
        if(profile.layout.liveMelee)return true;
        auto team=existing?existing:TeamFor(bot);
        {
            std::lock_guard<std::mutex> lock(team->mutex);
            Plan& plan=team->plan;
            bool const sameScope=plan.gate.scope.SamePull(scope);
            PlanStep const step=NextStep(plan.gate,sameScope,plan.status==Status::Solved,plan.builtAt,WorldTimer::getMSTime(),plan.profile.layout.slotFirst,plan.gate.routesIncomplete);
            if(step==PlanStep::Frozen)
            {
                plan.gate.latched=true;
                plan.gate.scope.request=request;
                return true;
            }
            if(step==PlanStep::Wait)
            {
                // The pull now owns this failed plan, but its 2000 ms retry
                // throttle is still open; do not admit a pull without a solution.
                plan.gate.latched=true;
                plan.gate.scope.request=request;
                return false;
            }
        }
        std::vector<Player*> all,movable;std::vector<Point> fixed;std::vector<uint32> roster;
        Gather(bot,boss,profile,boss,all,movable,fixed,roster);
        std::lock_guard<std::mutex> lock(team->mutex);
        Plan& plan=team->plan;
        bool const sameScope=plan.gate.scope.SamePull(scope);
        PlanStep const step=NextStep(plan.gate,sameScope,plan.status==Status::Solved,plan.builtAt,WorldTimer::getMSTime(),plan.profile.layout.slotFirst,plan.gate.routesIncomplete);
        if(step==PlanStep::Frozen)
        {
            plan.gate.latched=true;
            plan.gate.scope.request=request;
            return true; // solved while this caller was gathering
        }
        if(step==PlanStep::Wait)
        {
            plan.gate.latched=true;
            plan.gate.scope.request=request;
            return false;
        }
        if(step==PlanStep::Build)
        {
            // A new pull discards the previous assignment and its rejected routes.
            PlanGate gate;gate.scope=scope;gate.latched=true;
            plan=Plan();plan.gate=gate;team->anchor=PullAnchor();
            if(!profile.layout.unified)AnchorLocked(*team,bot,boss,profile);
        }
        else
        {
            // Retry keeps the current pull scope and its rejected-route pruning.
            plan.gate.latched=true;
            plan.gate.scope.request=request;
        }
        BuildPlanLocked(*team,bot,boss,profile,all,movable,fixed,roster,step==PlanStep::Retry);
        return plan.status==Status::Solved;
    }
    inline void ResetPlan(Player* bot)
    {
        if(!bot || !bot->GetGroup())return;
        // Resetting a group without a plan must not create a registry entry.
        auto team=FindTeam(bot);
        if(!team)return;
        std::lock_guard<std::mutex> lock(team->mutex);
        team->plan=Plan();
        team->anchor=PullAnchor();
    }
    inline bool PreparedRoute(Player* bot,Point const& destination,Movement::PointsArray& path,float& cost,char const** failure=nullptr)
    {
        if(!bot || !bot->GetGroup())return false;
        // Read-only: route lookup must not create a Team for an unplanned group.
        auto team=FindTeam(bot);
        if(!team)return false;
        Movement::PointsArray cached;
        float tolerance = 0.5f;
        {
            std::lock_guard<std::mutex> lock(team->mutex);
            Plan const& plan=team->plan;
            if(plan.gate.scope.map!=bot->GetMapId() || plan.gate.scope.instance!=bot->GetInstanceId())return false;
            auto const slot=plan.slots.find(bot->GetGUIDLow());
            if(slot==plan.slots.end() || Distance(slot->second,destination)>0.001f)return false;
            tolerance=plan.profile.geometry.arrivalTolerance;
            auto const route=plan.routes.find(bot->GetGUIDLow());
            if(route!=plan.routes.end() && route->second.size()>=2)cached=route->second;
        }
        if(cached.size()<2)
        {
            // The pull-time route was rejected (a transient blocker or a hazard
            // over the start point). Re-plan once when the member actually moves
            // instead of freezing it on the spot for the whole pull; the fresh
            // route is cached so later kicks reuse it.
            char const* why="route";
            float fresh=0;
            if(!Route(bot,destination,cached,fresh,tolerance,&why) || cached.size()<2)
            {
                if(failure)*failure=why?why:"route-short";
                return false;
            }
            cost=fresh;
            std::lock_guard<std::mutex> lock(team->mutex);
            Plan& plan=team->plan;
            auto const slot=plan.slots.find(bot->GetGUIDLow());
            if(slot!=plan.slots.end() && Distance(slot->second,destination)<=0.001f)
                plan.routes[bot->GetGUIDLow()]=cached;
        }
        G3D::Vector3 const current(bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ());
        float nearest=std::numeric_limits<float>::max();std::size_t segment=1;
        G3D::Vector3 join=current;
        for(std::size_t i=1;i<cached.size();++i)
        {
            G3D::Vector3 const delta=cached[i]-cached[i-1];float const length=delta.squaredLength();
            float const fraction=length>0?std::max(0.0f,std::min(1.0f,(current-cached[i-1]).dot(delta)/length)):0;
            G3D::Vector3 const point=cached[i-1]+delta*fraction;
            float const distance=(current-point).squaredLength();
            if(distance<nearest){nearest=distance;segment=i;join=point;}
        }
        path.clear();path.push_back(current);
        if((join-current).squaredLength()>0.0001f)path.push_back(join);
        for(std::size_t i=segment;i<cached.size();++i)
            if((cached[i]-path.back()).squaredLength()>0.0001f)path.push_back(cached[i]);
        if(path.size()<2){if(failure)*failure="prepared-route-short";return false;}
        if(!castavoid::RemainingPathSafe(bot,path,failure))return false;
        cost=0;for(std::size_t i=1;i<path.size();++i)cost+=(path[i]-path[i-1]).length();
        return true;
    }
    // Read-only: the seat this bot was assigned for the cached pull, or false when
    // there is no plan/seat. Never builds a plan and never mutates one, so the
    // movement layer can measure "how far am I from my seat" without touching any
    // standing semantics. Used by the temporary add-avoidance retreat.
    inline bool PlannedSlot(Player* bot,Point& out)
    {
        if(!bot)return false;
        auto team=FindTeam(bot);
        if(!team)return false;
        std::lock_guard<std::mutex> lock(team->mutex);
        Plan const& plan=team->plan;
        if(plan.gate.scope.map!=bot->GetMapId() || plan.gate.scope.instance!=bot->GetInstanceId())return false;
        auto const found=plan.slots.find(bot->GetGUIDLow());
        if(found==plan.slots.end())return false;
        out=found->second;
        return true;
    }

    // ---- 座位槽位提供方（partypos::SlotFor 的优先级 3）---------------------
    // 座位只提供目标点，移动统一由 MoveToPartySlotAction → ExecuteSeatMove() 执行。
    inline bool SeatActive(Player* bot)
    {
        if (OwnsPosition(bot)) return true;
        // A boss engagement owns the fixed layout no matter what started it: the
        // pull command or a direct attack. Asking Slot() here builds the plan on
        // demand (it is cached once solved), so a fight without a pull order
        // still seats the raid instead of leaving everyone in place.
        Point seat;
        Profile profile;
        return Slot(bot, seat, profile);
    }

    inline bool SeatSlot(Player* bot, partypos::Slot& out)
    {
        ai::spread::Point point;
        ai::spread::Profile profile;
        if (!Slot(bot, point, profile)) return false;
        out.guid = bot->GetGUIDLow();
        out.role = partypos::ROLE_NONE;   // 座位移动不使用 role
        out.x = point.x;
        out.y = point.y;
        out.z = point.z;
        return true;
    }

    namespace
    {
        struct SeatProviderInit
        {
            SeatProviderInit() { partypos::SetSeatProviders(&SeatActive, &SeatSlot); }
        };
        static SeatProviderInit s_seatProviderInit;
    }
} }
