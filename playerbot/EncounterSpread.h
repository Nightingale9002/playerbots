#pragma once
#include "playerbot/EncounterSpreadRules.h"
#include "playerbot/EncounterSpreadLifecycle.h"
#include "playerbot/GroundPacking.h"
#include "playerbot/SlotDistribution.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/CastAvoidance.h"
#include "playerbot/strategy/DpsFsm.h"
#include "MotionGenerators/PathFinder.h"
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
    inline bool ClearBody(Map* map,Point const& p)
    {
        float const radius=p.footprint+0.3f;
        for (int i=0;i<16;++i)
        {
            float const a=2*Pi*i/16;
            float const x=p.x+radius*std::cos(a),y=p.y+radius*std::sin(a);
            float const ground=map->GetHeight(x,y,p.z+1,true);
            if (std::fabs(ground-p.z)>0.75f) return false;
            for(float height:{0.3f,1.2f})
                if (!map->IsInLineOfSight(p.x,p.y,p.z+height,x,y,p.z+height,false)) return false;
        }
        return true;
    }
    inline bool Route(Player* member,Point const& p,Movement::PointsArray& path,float& cost,float tolerance,char const** failure=nullptr)
    {
        PathFinder finder(member);
        if (!finder.calculate(p.x,p.y,p.z) || (finder.getPathType()&(PATHFIND_NOPATH|PATHFIND_INCOMPLETE))) {if(failure)*failure="nav-incomplete";return false;}
        path=finder.getPath();
        if(path.size()<2){if(failure)*failure="nav-short";return false;}
        auto const delta=path.back()-G3D::Vector3(p.x,p.y,p.z);
        float const errorSq=delta.squaredLength();
        if(errorSq>tolerance*tolerance){if(failure)*failure="nav-projection";return false;}
        if(errorSq>0.0625f && std::getenv("BOT_KARA_AUDIT"))
        {
            static std::map<uint32,unsigned> samples;
            if(samples[member->GetGUIDLow()]++<8)sLog.outError("[SPREAD-NAV-PROJECTION] guid=%u dx=%.3f dy=%.3f dz=%.3f error=%.3f tolerance=%.3f",
                member->GetGUIDLow(),delta.x,delta.y,delta.z,std::sqrt(errorSq),tolerance);
        }
        if(!castavoid::RemainingPathSafe(member,path,failure)) return false;
        cost=0;
        for(std::size_t i=1;i<path.size();++i)cost+=(path[i]-path[i-1]).length();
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
    // Endpoint geometry, personal spell reach, and healer coverage are hard filters.
    // Returns 0 when accepted, otherwise the index of the filter that rejected the
    // point so candidate generation can be diagnosed instead of guessed at.
    // worldValidated skips the map checks a shared ground-packing pool already
    // proved for this exact point (terrain height, body clearance, centre LOS and
    // hazards); role radial/shape, spell reach and healer coverage always run.
    inline unsigned Endpoint(Player* member,Unit* boss,Point& p,Profile const& profile,std::vector<Player*> const& patients,bool worldValidated=false)
    {
        Map* map=member->GetMap();
        if(!worldValidated)
        {
            if(!partypos::TerrainOK(map,member->GetPositionZ(),p.x,p.y,p.z)) return 1;
            if(!ClearBody(map,p)) return 3;
            if(!map->IsInLineOfSight(p.x,p.y,p.z+1.5f,profile.center.x,profile.center.y,profile.center.z+1.5f,false)) return 4;
            if(!partypos::SafeFromHazards(member,p.x,p.y)) return 5;
        }
        uint8 const role=partypos::RoleOf(member,boss);
        bool const inner=profile.layout.IsInner(role);
        Rule radial=profile.geometry;
        if(inner)
        {
            radial.radiusMin=0;
            radial.radiusMax=member->GetCombinedCombatReach(boss,true)-0.1f;
        }
        if(!InRange(p,profile.center,radial)) return 2;
        auto reachable=[&](Unit* target,uint8 role)
        {
            Point position=profile.center;
            if(target!=boss)
            {
                float const reach=std::max(1.0f,boss->GetCombinedCombatReach(target));
                position.x+=reach*std::cos(profile.tankBearing);position.y+=reach*std::sin(profile.tankBearing);
            }
            return Distance(p,position)+profile.geometry.arrivalTolerance<=partypos::UsableCombatRange(member,target,role)
                && map->IsInLineOfSight(p.x,p.y,p.z+1.5f,position.x,position.y,position.z+1.5f,false);
        };
        if(role!=partypos::ROLE_HEALER)
        {
            float const d=Distance(p,profile.center);
            if(!inner && profile.dpsBossRangeMax>0 && d+profile.geometry.arrivalTolerance>=profile.dpsBossRangeMax)return 5;
            if(member->getClass()==CLASS_HUNTER && d-profile.geometry.arrivalTolerance<8)return 5;
            return reachable(boss,role) ? 0u : 5u;
        }
        for(Player* patient:patients)
        {
            uint8 const patientRole=partypos::RoleOf(patient,boss);
            bool const planned=(profile.moveMask&(1u<<patientRole)) && patient->GetPlayerbotAI()
                && !patient->GetPlayerbotAI()->HasRealPlayerMaster();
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
    inline std::vector<Candidate> Candidates(Player* member,Unit* boss,Profile const& profile,std::vector<Player*> const& patients,Reject* stats=nullptr)
    {
        Point const current=At(member),center=profile.center;
        std::vector<Candidate> result;
        auto add=[&](Point p)
        {
            p.footprint=current.footprint;p.tag=current.tag;
            if(stats)++stats->total;
            // Sample points carry the planned centre's height; snap them to the real
            // floor first. PathFinder is 3D, so an unsnapped Z makes every point look
            // unreachable and the whole ring set collapses to a handful.
            float ground=0.0f;
            if(!partypos::TerrainOK(member->GetMap(),center.z,p.x,p.y,ground))
            {
                if(stats)++stats->stage[1];
                return;
            }
            p.z=ground;
            unsigned const stage=Endpoint(member,boss,p,profile,patients);
            if(stage){if(stats)++stats->stage[stage];return;}
            // No pathfinding here: the caller routes only the slot it actually uses.
            float cost=Distance(p,current);
            // Local spread keeps legal current locations; ring spread also prefers
            // the configured radial band. Both minimize movement within that order.
            if(!profile.local)cost+=4*std::fabs(Distance(p,center)-profile.preferredRadius);
            if(!profile.local && partypos::RoleOf(member,boss)==partypos::ROLE_HEALER)
                cost+=50*Distance(p,center);
            result.push_back({p,cost});
        };
        uint8 const memberRole=partypos::RoleOf(member,boss);
        if(profile.layout.IsInner(memberRole))
        {
            std::vector<Player*> inner;
            for(Player* p:patients)
            {
                if(profile.layout.IsInner(partypos::RoleOf(p,boss)))inner.push_back(p);
            }
            std::sort(inner.begin(),inner.end(),[boss](Player* a,Player* b)
            {
                bool const at=partypos::RoleOf(a,boss)==partypos::ROLE_TANK;
                bool const bt=partypos::RoleOf(b,boss)==partypos::ROLE_TANK;
                return at!=bt ? at : a->GetGUIDLow()<b->GetGUIDLow();
            });
            // Keep three fixed anchors; excess melee may directly share a melee
            // anchor, subject to the rule's two-person occupancy limit.
            unsigned const capacity=profile.layout.innerCapacity;
            if(inner.empty() || !capacity)return result;
            auto const found=std::find(inner.begin(),inner.end(),member);
            if(found==inner.end())return result;
            // Keep every inner slot, including the tank, inside both the native
            // melee reach and its arrival disk. An anchor on the exact reach
            // boundary is rejected by Endpoint's radial tolerance.
            float reach=member->GetCombinedCombatReach(boss,true);
            for(Player* p:inner)reach=std::min(reach,p->GetCombinedCombatReach(boss,true));
            float const radius=std::max(0.0f,reach-profile.geometry.arrivalTolerance-0.15f);
            unsigned const index=unsigned(found-inner.begin());
            unsigned const seat=index==0?0:1+(index-1)%std::max(1u,capacity-1);
            add(InnerRingPoint(center,radius,profile.tankBearing,seat,capacity));
            if(memberRole!=partypos::ROLE_TANK)
                for(unsigned i=1;i<capacity;++i)
                    if(i!=seat)add(InnerRingPoint(center,radius,profile.tankBearing,i,capacity));
            return result;
        }
        add(current);
        std::vector<float> radii={profile.preferredRadius};
        for(float r=profile.geometry.radiusMin+profile.geometry.arrivalTolerance;
            r<=profile.geometry.radiusMax-profile.geometry.arrivalTolerance;r+=profile.sampleStep)radii.push_back(r);
        // Finite sampled candidate set; no fallback ever relaxes hard constraints.
        for(float radius:radii)
        {
            if(radius<profile.geometry.radiusMin || radius>profile.geometry.radiusMax)continue;
            for(unsigned i=0;i<48;++i)
            {
                float const angle=2*Pi*i/48;
                add({center.x+radius*std::cos(angle),center.y+radius*std::sin(angle),center.z,current.footprint});
            }
        }
        return result;
    }
    // Turns the shared ground-packing pool into one member's ordered domain.
    // Hard admission is the same Endpoint() as Candidates(), but the points are
    // already map-proved (terrain/body/centre-LOS/hazard) and shared by the group,
    // so the solver sees a small pool of real slots instead of ~700 samples.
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
            all.push_back(p);
            uint32 const mask=1u<<partypos::RoleOf(p,boss);
            if((profile.moveMask&mask) && p->GetPlayerbotAI() && !p->GetPlayerbotAI()->HasRealPlayerMaster())movable.push_back(p);
            else if(profile.countMask&mask)
            {
                Point point=At(p);
                if(!unified && preparedBoss && (PlayerbotAI::IsTank(p) || partypos::RoleOf(p,boss)==partypos::ROLE_MELEE))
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
        unsigned ringLayouts=0,ringRadii=0,ringCapacity=0,ringPhase=0;
        float ringRadius=0;
        std::vector<float> ringPoolRadius;
        std::vector<unsigned> ringPoolPhase;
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
        // Body clearance is proved once with the largest movable footprint, so a
        // smaller member disk at the same slot is already covered.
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
        cfg.spacing=PackSpacing(rule);
        cfg.phases=profile.layout.slotFirst?1u:3u;cfg.phaseStepDeg=20;
        cfg.translations=profile.layout.slotFirst?1u:4u;cfg.maxPoints=2048;
        audit.spacing=cfg.spacing;audit.phaseStepDeg=cfg.phaseStepDeg;
        auto admit=[&](Point& p)->bool
        {
            p.footprint=footprint;
            float ground=0;
            if(!partypos::TerrainOK(map,center.z,p.x,p.y,ground)){++audit.terrain;return false;}
            p.z=ground;
            if(!InRange(p,center,rule)){++audit.radius;return false;}
            if(!ClearBody(map,p)){++audit.body;return false;}
            if(!map->IsInLineOfSight(p.x,p.y,p.z+1.5f,center.x,center.y,center.z+1.5f,false)){++audit.losCenter;return false;}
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
    // Real standable ring formations for the split outer roster. One layout is
    // always one radius (finite radii inside the configured band, preferred
    // radius first) and one phase; admitted slots from different radii/phases are
    // never merged into one capacity number.
    inline RingResult BuildOuterRingLayouts(Player* bot,Unit* boss,Profile const& profile,
        std::vector<Player*> const& outerMovable,PackAudit& audit)
    {
        Map* map=bot->GetMap();
        Point const center=profile.center;
        Rule const& rule=profile.geometry;
        float footprint=0;
        for(Player* member:outerMovable)footprint=std::max(footprint,member->GetObjectBoundingRadius());
        RingConfig cfg;
        cfg.radiusMin=rule.radiusMin+rule.arrivalTolerance;
        cfg.radiusMax=rule.radiusMax-rule.arrivalTolerance;
        cfg.preferredRadius=profile.preferredRadius;
        cfg.spacing=PackSpacing(rule);
        cfg.phases=profile.layout.slotFirst?1u:3u;cfg.maxPoints=256;
        auto admit=[&](Point& p)->bool
        {
            p.footprint=footprint;
            float ground=0;
            if(!partypos::TerrainOK(map,center.z,p.x,p.y,ground)){++audit.terrain;return false;}
            p.z=ground;
            if(!InRange(p,center,rule)){++audit.radius;return false;}
            if(!ClearBody(map,p)){++audit.body;return false;}
            if(!map->IsInLineOfSight(p.x,p.y,p.z+1.5f,center.x,center.y,center.z+1.5f,false)){++audit.losCenter;return false;}
            if(!partypos::SafeFromHazards(bot,p.x,p.y)){++audit.hazard;return false;}
            return true;
        };
        RingResult const rings=BuildRingLayouts(center,cfg,admit);
        audit.generated=rings.generated;audit.admitted=rings.admitted;
        audit.ringLayouts=unsigned(rings.layouts.size());
        audit.ringRadii=unsigned(rings.radii.size());
        audit.ringCapacity=RingCapacity(rings);
        audit.ringRadius=rings.chosenRadius;audit.ringPhase=rings.chosenPhase;
        return rings;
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
            if(!SeparatedFromFixed(slot,fixed,rule)){++audit.fixedBlocked;continue;}
            routed.push_back(slot);
        }
        return routed;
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
        std::vector<std::vector<Candidate>> candidates;
        std::vector<Reject> rejects(movable.size());
        auto rejectedRoute=[&](Point const& point)
        {
            for(Point const& rejected:plan.rejectedRoutes)
                if(rejected.tag==point.tag && Distance(rejected,point)<0.001f)return true;
            return false;
        };
        // Local/distance profiles (Curator) use bounded ground-packed layouts.
        // Split profiles (Maiden 3+7) pack only the outer roster on real ground and
        // keep the inner tank/melee anchors from their own role-radius candidates.
        bool const groundPacked=profile.local && !profile.layout.unified;
        bool const splitPacked=profile.layout.unified;
        PackAudit pack;
        std::vector<std::vector<Point>> trialPools; // generated once, routed per attempt
        std::vector<Player*> outerMovable;
        std::vector<unsigned> rosterRoles;
        rosterRoles.reserve(movable.size());
        for(Player* member:movable)
        {
            unsigned const role=partypos::RoleOf(member,boss);
            rosterRoles.push_back(role);
            if(splitPacked && !profile.layout.IsInner(role))outerMovable.push_back(member);
        }
        unsigned const requiredInner=splitPacked?CountInner(rosterRoles,profile.layout):0;
        unsigned const requiredOuter=splitPacked?CountOuter(rosterRoles,profile.layout):0;
        // With no outer member there is nothing to pack; the normal per-member
        // candidate path (inner anchors included) stays in charge.
        bool const splitOuterPacked=splitPacked && !outerMovable.empty();
        // The inner ring is a hard roster bound: a fourth tank/melee member gets no
        // inner anchor and is never silently reseated on the outer ring.
        bool const innerRosterAllowed=true; // excess melee reuse the same inner seats
        if(groundPacked)
        {
            PackResult const packed=BuildGroundLayouts(bot,boss,profile,movable,pack);
            // The greedy union first keeps the previous single-pool behaviour and
            // its maximum constructed capacity; individual generated layouts
            // follow. The union can drop a legal slot because it conflicts with a
            // point from an earlier layout, so it is not a superset of every
            // layout and a match failure on it says nothing about the others.
            // Bounded pool count; SolveTrials() shares the one configured budget.
            trialPools=PackTrialPools(packed,4);
            pack.pools=unsigned(trialPools.size());
        }
        else if(splitOuterPacked)
        {
            // Maiden keeps its ring formation: finite single-radius rings at equal
            // angles and a few phases, each slot proved on the real floor. The
            // configured profile band/preferred radius is used as-is; operator
            // tunings are not overridden here.
            RingResult const rings=BuildOuterRingLayouts(bot,boss,profile,outerMovable,pack);
            std::vector<unsigned> ringIds;
            trialPools=RingTrialPools(rings,4,&ringIds);
            for(unsigned id:ringIds)
            {
                pack.ringPoolRadius.push_back(rings.layouts[id].radius);
                pack.ringPoolPhase.push_back(rings.layouts[id].phase);
            }
            pack.pools=unsigned(trialPools.size());
        }
        else
            for(std::size_t i=0;i<movable.size();++i)
            {
                auto domain=Candidates(movable[i],boss,profile,all,&rejects[i]);
                domain.erase(std::remove_if(domain.begin(),domain.end(),[&](Candidate const& c){return rejectedRoute(c.point);}),domain.end());
                candidates.push_back(std::move(domain));
            }
        std::map<unsigned,bool> healer;
        std::map<unsigned,Player*> players;
        for(Player* member:all)
        {
            healer[member->GetGUIDLow()]=partypos::RoleOf(member,boss)==partypos::ROLE_HEALER;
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
        auto pairAllowed=[&](Point const& a,Point const& b)
        {
            if(rejectedRoute(a) || rejectedRoute(b))return false;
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
            if(!profile.layout.RequiresMagicCoverage())return true;
            std::map<unsigned,Point> positions;
            for(auto const& player:players)positions[player.first]=At(player.second);
            for(auto const& p:assignment)positions[p.tag]=p;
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
            return true;
        };
        Rule solveRule=profile.geometry;
        if(profile.layout.unified)solveRule.radiusMin=0; // Endpoint enforces each role's own radial band.
        unsigned const attempts=profile.layout.slotFirst?1u:(groundPacked||splitOuterPacked)?unsigned(trialPools.size()):1u;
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
            if(groundPacked || splitOuterPacked)
            {
                std::vector<Player*> const& packedMovable=groundPacked?movable:outerMovable;
                // Inner anchors are assigned by the same solve. Their live seats are
                // not fixed constraints for the outer route prefilter; Solve() still
                // separates the outer slot from every assigned/fixed point.
                std::vector<Point> const routeFixed=groundPacked?fixed:std::vector<Point>{};
                routed=RouteGroundPool(bot,boss,profile,packedMovable,routeFixed,trialPools[pool],pack);
                support.assign(routed.size(),0);
                // Per-attempt admission histogram: only this pool's domain build
                // is reported, not a sum over layouts that were never solved.
                rejects.assign(movable.size(),Reject());
                candidates.assign(movable.size(),{});
                if(splitPacked && splitOuterPacked)
                {
                    for(std::size_t i=0;i<movable.size();++i)
                    {
                        if(profile.layout.IsInner(partypos::RoleOf(movable[i],boss)))
                        {
                            // Oversized inner roster keeps an empty domain: the role
                            // ring is a bound, not a preference.
                            if(!innerRosterAllowed)continue;
                            auto domain=Candidates(movable[i],boss,profile,all,&rejects[i]);
                            domain.erase(std::remove_if(domain.begin(),domain.end(),[&](Candidate const& c){return rejectedRoute(c.point);}),domain.end());
                            candidates[i]=std::move(domain);
                        }
                        else
                            candidates[i]=CandidatesFromPool(movable[i],boss,profile,all,routed,rejects[i],rejectedRoute,&support);
                    }
                }
                else
                    for(std::size_t i=0;i<movable.size();++i)
                        candidates[i]=CandidatesFromPool(movable[i],boss,profile,all,routed,rejects[i],rejectedRoute,&support);
                usable=0;
                for(unsigned count:support)if(count)++usable;
                pack.poolCapacity.push_back(routed.size());
                pack.poolUsable.push_back(usable);
                // Capacity evidence is the best pool actually tried, not the raw
                // lattice point count and not a union of overlapping phases.
                if(routed.size()>pack.constructed || (routed.size()==pack.constructed && usable>pack.usable))
                {
                    pack.constructed=routed.size();pack.usable=usable;
                    pack.pool=routed;pack.support=support;pack.chosenPool=pool;
                }
            }
            selectedRoutes.clear();
            Result r;
            if(!profile.layout.slotFirst)
                r=Solve(candidates,plan.anchor,solveRule,fixed,pairAllowed,budget,covered);
            else
            {
                // Construct a normal, mutually supportable set once. Every seat
                // may receive a healer later, so coverage is a property of the
                // frozen formation rather than a full-roster search condition.
                float supportRange=profile.healerMemberRangeMax>0?profile.healerMemberRangeMax:100.0f;
                for(auto const& edge:supportRanges)supportRange=std::min(supportRange,edge.second);
                if(!magicRanges.empty())
                {
                    float magicRange=0;
                    for(auto const& provider:magicRanges)magicRange=std::max(magicRange,provider.second);
                    supportRange=std::min(supportRange,magicRange);
                }
                auto normalPair=[&](Point const& a,Point const& b)
                {
                    return Distance(a,b)+2*solveRule.arrivalTolerance<supportRange
                        && bot->GetMap()->IsInLineOfSight(a.x,a.y,a.z+1.5f,b.x,b.y,b.z+1.5f,false);
                };
                std::vector<Point> innerPool,outerPool;
                std::vector<std::vector<Candidate>> innerDomains,outerDomains;
                std::vector<std::size_t> innerIds,outerIds;
                for(std::size_t i=0;i<candidates.size();++i)
                {
                    bool const inner=profile.layout.IsInner(partypos::RoleOf(movable[i],boss));
                    (inner?innerDomains:outerDomains).push_back(candidates[i]);
                    (inner?innerIds:outerIds).push_back(i);
                    auto& points=inner?innerPool:outerPool;
                    for(auto const& candidate:candidates[i])
                        if(std::none_of(points.begin(),points.end(),[&](Point const& p){return Distance(p,candidate.point)<=0.01f;}))points.push_back(candidate.point);
                }
                auto innerSeats=NormalSlots(innerPool,plan.anchor,solveRule,fixed,normalPair);
                auto outerFixed=fixed;outerFixed.insert(outerFixed.end(),innerSeats.begin(),innerSeats.end());
                auto outerSeats=NormalSlots(outerPool,plan.anchor,solveRule,outerFixed,normalPair);
                // Both sets are now frozen. Per-member route checks cannot add,
                // remove or rebuild a normal seat, and matching is run once.
                auto assign=[&](std::vector<std::vector<Candidate>> const& domains,std::vector<Point> const& seats,std::vector<std::size_t> const& ids)
                {
                    return DistributeSlots(domains,seats,solveRule.maxCoincident,[&](std::size_t member,Point const& p)
                    {
                        std::size_t const i=ids[member];
                        std::size_t index=0;
                        for(;index<candidates[i].size();++index)if(Distance(candidates[i][index].point,p)<=0.01f)break;
                        auto const key=std::make_tuple(attempt,p.tag,index);
                        auto found=routeResults.find(key);
                        if(found==routeResults.end())
                        {
                            Movement::PointsArray path;float cost=0;
                            bool const ok=Route(players.at(p.tag),p,path,cost,solveRule.arrivalTolerance);
                            found=routeResults.emplace(key,ok).first;
                            if(ok)validatedRoutes[key]=std::move(path);
                        }
                        return found->second;
                    });
                };
                std::size_t const edges=innerDomains.size()*innerSeats.size()+outerDomains.size()*outerSeats.size();
                if(edges>budget)
                {
                    Result limited;limited.status=Status::BudgetExceeded;
                    sLog.outError("[SPREAD-SLOT-FIRST] inst=%u entry=%u generation_runs=1 allocation_runs=0 required_edges=%u budget=%u status=%u",
                        bot->GetInstanceId(),plan.entry,unsigned(edges),unsigned(budget),unsigned(limited.status));
                    return limited;
                }
                Result const inner=assign(innerDomains,innerSeats,innerIds);
                Result const outer=assign(outerDomains,outerSeats,outerIds);
                r.visited=inner.visited+outer.visited;
                r.status=inner.status!=Status::Solved?inner.status:outer.status;
                if(r.status==Status::Solved)
                {
                    r.slots.resize(candidates.size());
                    for(std::size_t i=0;i<innerIds.size();++i)r.slots[innerIds[i]]=inner.slots[i];
                    for(std::size_t i=0;i<outerIds.size();++i)r.slots[outerIds[i]]=outer.slots[i];
                    bool valid=Compatible(r.slots,plan.anchor,solveRule);
                    for(std::size_t i=0;i<r.slots.size() && valid;++i)
                    {
                        for(Point const& p:fixed)if(!pairAllowed(r.slots[i],p))valid=false;
                        for(std::size_t j=0;j<i;++j)if(!pairAllowed(r.slots[i],r.slots[j]))valid=false;
                    }
                    if(!valid || !covered(r.slots)){r.status=Status::NoSolution;r.slots.clear();}
                }
                pack.constructed=outerSeats.size();pack.usable=outerSeats.size();pack.pool=outerSeats;pack.chosenPool=pool;
                sLog.outError("[SPREAD-SLOT-FIRST] inst=%u entry=%u generation_runs=1 allocation_runs=1 n=%u inner_members=%u inner_slots=%u outer_members=%u outer_slots=%u max_occupants=%u assignment_edges=%u status=%u",
                    bot->GetInstanceId(),plan.entry,profile.geometry.maxAffected,unsigned(innerIds.size()),unsigned(innerSeats.size()),
                    unsigned(outerIds.size()),unsigned(outerSeats.size()),solveRule.maxCoincident,unsigned(r.visited),unsigned(r.status));
            }
            if(r.status==Status::Solved && (groundPacked||splitOuterPacked) && !profile.layout.slotFirst)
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
        if(splitOuterPacked && pack.chosenPool<pack.ringPoolRadius.size())
        {
            pack.ringRadius=pack.ringPoolRadius[pack.chosenPool];
            pack.ringPhase=pack.ringPoolPhase[pack.chosenPool];
            pack.ringCapacity=uint32(trialPools[pack.chosenPool].size());
        }
        plan.status=result.status;
        if(groundPacked)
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
        else if(splitPacked)
        {
            // Split capacity is never a single number: the inner anchors and the
            // outer ground slots obey different spacing rules, so they are reported
            // separately and never added into one "total capacity".
            unsigned matchedInner=0,matchedOuter=0;
            if(result.status==Status::Solved)
                for(std::size_t i=0;i<movable.size();++i)
                {
                    if(profile.layout.IsInner(partypos::RoleOf(movable[i],boss)))++matchedInner;
                    else ++matchedOuter;
                }
            char const* reason="solved";
            if(result.status!=Status::Solved)
            {
                if(!innerRosterAllowed)reason="inner_capacity";
                else if(pack.constructed<requiredOuter)reason="capacity_outer_short";
                else if(pack.usable<requiredOuter)reason="usable_outer_short";
                else if(!MagicProvidersPresent(rosterRoles,profile.layout))reason="magic_coverage_absent";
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
            sLog.outError("[SPREAD-PACK-SPLIT] map=%u inst=%u entry=%u required_inner=%u required_outer=%u inner_capacity=%u inner_roster_ok=%u generated=%u layouts=%u admitted=%u terrain=%u radius=%u body=%u los_center=%u hazard=%u routed=%u route_rejected=%u fixed_blocked=%u capacity_outer=%u usable_outer=%u matched_inner=%u matched_outer=%u magic_provider=%u status=%u visited=%u budget=%u pools=%u attempts=%u chosenPool=%u reason=%s ring_radius=%.3f ring_phase=%u ring_layouts=%u ring_capacity=%u",
                plan.gate.scope.map,plan.gate.scope.instance,plan.entry,requiredInner,requiredOuter,
                profile.layout.innerCapacity,uint32(innerRosterAllowed),
                uint32(pack.generated),pack.ringLayouts,uint32(pack.admitted),uint32(pack.terrain),uint32(pack.radius),
                uint32(pack.body),uint32(pack.losCenter),uint32(pack.hazard),uint32(pack.routed),
                uint32(pack.routeRejected),uint32(pack.fixedBlocked),uint32(pack.constructed),uint32(pack.usable),
                matchedInner,matchedOuter,uint32(MagicProvidersPresent(rosterRoles,profile.layout)),
                uint32(result.status),uint32(result.visited),profile.budget,pack.pools,trial.attempts,
                pack.chosenPool,reason,pack.ringRadius,pack.ringPhase,pack.ringLayouts,pack.ringCapacity);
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
        if(splitPacked && result.status==Status::Solved)
        {
            std::vector<Point> unique;
            for(Point const& p:result.slots)
                if(std::none_of(unique.begin(),unique.end(),[&](Point const& q){return Distance(p,q)<=0.01f;}))unique.push_back(p);
            sLog.outError("[SPREAD-SHARED] inst=%u players=%u unique_slots=%u overlapping_members=%u free_points=0",
                bot->GetInstanceId(),uint32(result.slots.size()),uint32(unique.size()),uint32(result.slots.size()-unique.size()));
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
        Creature* boss=nullptr;
        auto& store=bot->GetMap()->GetObjectsStore();
        for(auto it=store.begin<Creature>();it!=store.end<Creature>();++it)
        {
            Creature* c=it->second;
            auto rule=rules.find({bot->GetMapId(),c->GetEntry()});
            if(rule==rules.end() || (c!=preparedBoss && !partypos::EngagedByParty(bot,c)))continue;
            if(preparedBoss && c!=preparedBoss)continue;
            if(!boss || c->GetObjectGuid()<boss->GetObjectGuid()){boss=c;profile=rule->second;}
        }
        return boss;
    }
    inline bool Slot(Player* bot,Point& destination,Profile& profile,Unit* preparedBoss=nullptr)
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
                admitted=ClearBody(bot->GetMap(),destination) && partypos::SafeFromHazards(bot,destination.x,destination.y);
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
        bool const sameScope=plan.gate.scope.SamePull(scope);
        PlanStep const step=NextStep(plan.gate,sameScope,plan.status==Status::Solved,plan.builtAt,now,plan.profile.layout.slotFirst);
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
        auto found=plan.slots.find(bot->GetGUIDLow());
        if(found==plan.slots.end())return false;
        // The solved destinations are immutable for this pull. Current position,
        // wounds and temporary LOS changes must never regenerate the group plan.
        // Mechanism movement temporarily leaves this slot and returns to it.
        destination=found->second;return true;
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
        auto team=existing?existing:TeamFor(bot);
        {
            std::lock_guard<std::mutex> lock(team->mutex);
            Plan& plan=team->plan;
            bool const sameScope=plan.gate.scope.SamePull(scope);
            PlanStep const step=NextStep(plan.gate,sameScope,plan.status==Status::Solved,plan.builtAt,WorldTimer::getMSTime(),plan.profile.layout.slotFirst);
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
        PlanStep const step=NextStep(plan.gate,sameScope,plan.status==Status::Solved,plan.builtAt,WorldTimer::getMSTime(),plan.profile.layout.slotFirst);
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
        {
            std::lock_guard<std::mutex> lock(team->mutex);
            Plan const& plan=team->plan;
            if(plan.gate.scope.map!=bot->GetMapId() || plan.gate.scope.instance!=bot->GetInstanceId())return false;
            auto const slot=plan.slots.find(bot->GetGUIDLow());
            auto const route=plan.routes.find(bot->GetGUIDLow());
            if(slot==plan.slots.end() || Distance(slot->second,destination)>0.001f
                || route==plan.routes.end() || route->second.size()<2)return false;
            cached=route->second;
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
} }
