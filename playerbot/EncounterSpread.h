#pragma once
#include "playerbot/EncounterSpreadRules.h"
#include "playerbot/EncounterSpreadLifecycle.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/CastAvoidance.h"
#include "playerbot/strategy/DpsFsm.h"
#include "MotionGenerators/PathFinder.h"
#include <cstdlib>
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
    inline unsigned Endpoint(Player* member,Unit* boss,Point& p,Profile const& profile,std::vector<Player*> const& patients)
    {
        Map* map=member->GetMap();
        if(!partypos::TerrainOK(map,member->GetPositionZ(),p.x,p.y,p.z)) return 1;
        uint8 const role=partypos::RoleOf(member,boss);
        bool const inner=profile.layout.IsInner(role);
        Rule radial=profile.geometry;
        if(inner)
        {
            radial.radiusMin=0;
            radial.radiusMax=member->GetCombinedCombatReach(boss,true)-0.1f;
        }
        if(!InRange(p,profile.center,radial)) return 2;
        if(!ClearBody(map,p)) return 3;
        if(!map->IsInLineOfSight(p.x,p.y,p.z+1.5f,profile.center.x,profile.center.y,profile.center.z+1.5f,false)) return 4;
        if(!partypos::SafeFromHazards(member,p.x,p.y)) return 5;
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
            // The policy bounds the inner roster (tank plus melee). A larger
            // roster must not silently reuse overlapping anchors.
            unsigned const capacity=profile.layout.innerCapacity;
            if(inner.empty() || !capacity || inner.size()>capacity)return result;
            auto const found=std::find(inner.begin(),inner.end(),member);
            if(found==inner.end())return result;
            float const radius=memberRole==partypos::ROLE_TANK
                ? boss->GetCombinedCombatReach(member)
                : member->GetCombinedCombatReach(boss,true)-profile.geometry.arrivalTolerance-0.15f;
            Point p=InnerRingPoint(center,radius,profile.tankBearing,unsigned(found-inner.begin()),unsigned(inner.size()));
            add(p);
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
        std::map<std::pair<unsigned,std::size_t>,bool> routeResults;
        std::map<std::pair<unsigned,std::size_t>,Movement::PointsArray> validatedRoutes;
        std::map<uint32,Movement::PointsArray> selectedRoutes;
        auto covered=[&](std::vector<Point> const& assignment)
        {
            for(std::size_t i=0;i<assignment.size();++i)
            {
                Point const& p=assignment[i];
                // Cache by exact candidate, not only by member/assignment index.
                std::size_t candidateIndex=0;
                for(;candidateIndex<candidates[i].size();++candidateIndex)
                {
                    Point const& c=candidates[i][candidateIndex].point;
                    if(c.x==p.x && c.y==p.y && c.z==p.z)break;
                }
                auto const cacheKey=std::make_pair(p.tag,candidateIndex);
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
        Result const result=Solve(candidates,plan.anchor,solveRule,fixed,pairAllowed,profile.budget,covered);
        plan.status=result.status;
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
        PlanStep const step=NextStep(plan.gate,sameScope,plan.status==Status::Solved,plan.builtAt,now);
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
            PlanStep const step=NextStep(plan.gate,sameScope,plan.status==Status::Solved,plan.builtAt,WorldTimer::getMSTime());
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
        PlanStep const step=NextStep(plan.gate,sameScope,plan.status==Status::Solved,plan.builtAt,WorldTimer::getMSTime());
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
