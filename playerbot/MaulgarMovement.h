#pragma once
#include "playerbot/EncounterGroupRuntime.h"
#include "playerbot/EncounterGroupPlan.h"
#include "playerbot/strategy/generic/PullStrategy.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "Movement/MoveSplineInit.h"
#include <cmath>
#include <limits>
#include <set>

#include "playerbot/MaulgarStateStore.h"

namespace ai::maulgaropening { struct Opening; }

namespace ai::maulgarmovement
{
    using Point = G3D::Vector3;
    inline bool Preparing(Player* bot);
    inline bool Opening(Player* bot);
    struct Hazard
    {
        Point center;
        float radius, fx, fy;
        bool front;
        bool Inside(Point const& p) const
        {
            float const x=p.x-center.x,y=p.y-center.y;
            return x*x+y*y<radius*radius && (!front || x*fx+y*fy>0.0f);
        }
        bool Intersects(Point const& a,Point const& b) const
        {
            float const x=a.x-center.x,y=a.y-center.y,dx=b.x-a.x,dy=b.y-a.y;
            float const length=dx*dx+dy*dy;
            if(length<0.000001f)return Inside(a);
            float const dot=x*dx+y*dy,disc=dot*dot-length*(x*x+y*y-radius*radius);
            if(disc<=0.0f)return false;
            float const root=std::sqrt(disc);
            float const lo=std::max(0.0f,(-dot-root)/length),hi=std::min(1.0f,(-dot+root)/length);
            return lo<hi && (!front || std::max((x+lo*dx)*fx+(y+lo*dy)*fy,
                (x+hi*dx)*fx+(y+hi*dy)*fy)>0.0f);
        }
    };
    inline Creature* Boss(Player* bot,uint32 entry)
    {
        if(!bot || bot->GetMapId()!=565 || !bot->IsInWorld())return nullptr;
        auto& objects=bot->GetMap()->GetObjectsStore();
        for(auto it=objects.begin<Creature>();it!=objects.end<Creature>();++it)
            if(Creature* boss=it->second; boss && boss->GetEntry()==entry && boss->IsInWorld()
                && boss->IsAlive() && boss->IsInMap(bot) && bot->IsWithinDistInMap(boss,120.0f))return boss;
        return nullptr;
    }
    inline float Radius(Player* bot,uint32 spell)
    {
        SpellEntry const* entry=sServerFacade.LookupSpellInfo(spell);
        return entry?GetSpellRadius(sSpellRadiusStore.LookupEntry(entry->EffectRadiusIndex[EFFECT_INDEX_0]))
            +bot->GetCombatReach()+2.0f:0.0f;
    }
    inline std::vector<Hazard> IdleHazards(Player* bot)
    {
        std::vector<Hazard> hazards;
        auto& objects=bot->GetMap()->GetObjectsStore();
        for(auto it=objects.begin<Creature>();it!=objects.end<Creature>();++it)
            if(Creature* actor=it->second; actor && actor->IsInWorld() && actor->IsAlive()
                && actor->IsInMap(bot) && bot->CanAttack(actor) && actor->CanInitiateAttack()
                && !actor->IsNoAggroOnSight() && bot->IsWithinDistInMap(actor,120.0f))
                hazards.push_back({Point(actor->GetPositionX(),actor->GetPositionY(),actor->GetPositionZ()),
                    actor->GetAttackDistance(bot)+actor->GetObjectBoundingRadius()+bot->GetObjectBoundingRadius()+2.0f,0,0,false});
        return hazards;
    }
    inline std::vector<Hazard> CombatHazards(Player* bot)
    {
        std::vector<Hazard> hazards;
        if(!bot || !bot->IsAlive() || !bot->GetPlayerbotAI() || bot->isRealPlayer()
            || bot->GetMapId()!=565 || !bot->GetGroup())return hazards;
        Player* tank=encountergroup::PlannedOwner(bot,18831);
        if(!tank && !encountergroup::Active(bot))return hazards;
        if(Creature* boss=Boss(bot,18831); boss && tank!=bot)
            hazards.push_back({Point(boss->GetPositionX(),boss->GetPositionY(),boss->GetPositionZ()),
                Radius(bot,39144),std::cos(boss->GetOrientation()),std::sin(boss->GetOrientation()),true});
        if(Creature* boss=Boss(bot,18831); boss && boss->HasAura(33238))
            hazards.push_back({Point(boss->GetPositionX(),boss->GetPositionY(),boss->GetPositionZ()),
                Radius(bot,33239),0,0,false});
        if(Creature* boss=Boss(bot,18832))
            hazards.push_back({Point(boss->GetPositionX(),boss->GetPositionY(),boss->GetPositionZ()),Radius(bot,33061),0,0,false});
        return hazards;
    }
    inline std::vector<Hazard> Hazards(Player* bot)
    {
        if(bot && Preparing(bot) && !Opening(bot))return IdleHazards(bot);
        return CombatHazards(bot);
    }
    inline bool Safe(std::vector<Hazard> const& hazards,Movement::PointsArray const& path)
    {
        if(path.empty())return false;
        for(Hazard const& hazard:hazards)
        {
            bool outside=!hazard.Inside(path.front());
            for(size_t i=1;i<path.size();++i)
            {
                Point const& a=path[i-1]; Point const& b=path[i];
                bool const inside=hazard.Inside(b);
                if(outside && hazard.Intersects(a,b))return false;
                if(!outside && hazard.Intersects(a,b))
                {
                    float const x=a.x-hazard.center.x,y=a.y-hazard.center.y;
                    float const dx=b.x-a.x,dy=b.y-a.y;
                    // An actor already caught by a turn may only leave the
                    // hazard, never travel deeper or reenter it later.
                    if(x*dx+y*dy<-0.001f && (!hazard.front || dx*hazard.fx+dy*hazard.fy>=0.0f))return false;
                }
                outside|=!inside;
            }
            if(!outside || hazard.Inside(path.back()))return false;
        }
        return true;
    }
    inline Movement::PointsArray Remaining(Player* bot)
    {
        Point const current(bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ());
        Movement::PointsArray remaining{current};
        if(bot->movespline->Finalized())return remaining;
        auto const& spline=bot->movespline->_Spline();
        auto const& path=spline.getPoints();
        int32 const next=bot->movespline->_currentSplineIdx()+1;
        for(int32 i=next;i<=spline.last();++i)remaining.push_back(path[i]);
        return remaining;
    }
    inline void TraceRoute(Player* bot,char const* phase)
    {
        static thread_local std::map<uint32,uint32> last;
        uint32 const now=WorldTimer::getMSTime();
        uint32& at=last[bot->GetGUIDLow()];
        if(at && WorldTimer::getMSTimeDiff(at,now)<1000)return;
        at=now?now:1;
        sLog.outError("[MAULGAR-ROUTE] bot=%u phase=%s",bot->GetGUIDLow(),phase);
    }
    inline bool RouteAroundHazards(Player* bot,std::vector<Hazard> const& hazards,Movement::PointsArray& path)
    {
        if(path.size()<2)return false;
        if(hazards.empty() || Safe(hazards,path))return true;
        for(Hazard const& hazard:hazards)
            if(hazard.Inside(path.back()))return false;
        // A visibility graph supplies detour waypoints; every selected edge is
        // then generated by the native navmesh and rechecked as a full polyline.
        Movement::PointsArray nodes{path.front(),path.back()};
        for(Hazard const& hazard:hazards)
            for(unsigned i=0;i<16;++i)
            {
                float const angle=float(i)*2.0f*M_PI_F/16.0f;
                float const radius=(hazard.radius+0.5f)/std::cos(M_PI_F/16.0f);
                Point point(hazard.center.x+radius*std::cos(angle),hazard.center.y+radius*std::sin(angle),hazard.center.z);
                if(!partypos::TerrainOK(bot->GetMap(),point.z,point.x,point.y,point.z))continue;
                bool safe=true; for(auto const& other:hazards)if(other.Inside(point))safe=false;
                if(safe)nodes.push_back(point);
            }
        std::set<std::pair<size_t,size_t>> blocked;
        for(unsigned attempt=0;attempt<3;++attempt)
        {
            std::vector<float> costs(nodes.size(),std::numeric_limits<float>::max());
            std::vector<size_t> previous(nodes.size(),nodes.size()); std::vector<bool> used(nodes.size(),false);
            costs[0]=0.0f;
            for(size_t step=0;step<nodes.size();++step)
            {
                size_t pick=nodes.size();
                for(size_t i=0;i<nodes.size();++i)if(!used[i] && (pick==nodes.size() || costs[i]<costs[pick]))pick=i;
                if(pick==nodes.size() || costs[pick]==std::numeric_limits<float>::max() || pick==1)break;
                used[pick]=true;
                for(size_t next=1;next<nodes.size();++next)
                {
                    if(used[next] || next==pick || blocked.count({pick,next}) || !Safe(hazards,{nodes[pick],nodes[next]}))continue;
                    float const cost=costs[pick]+(nodes[next]-nodes[pick]).length();
                    if(cost<costs[next]){costs[next]=cost;previous[next]=pick;}
                }
            }
            if(previous[1]==nodes.size())break;
            std::vector<size_t> order{1};
            while(order.back()!=0)order.push_back(previous[order.back()]);
            std::reverse(order.begin(),order.end());
            Movement::PointsArray route{nodes[0]}; bool valid=true;
            for(size_t i=1;i<order.size();++i)
            {
                PathFinder finder(bot,true);
                bool const calculated=finder.calculate(route.back(),nodes[order[i]],false);
                if(!calculated || !finder.IsPathExecutable() || !finder.IsPathComplete() || !Safe(hazards,finder.getPath()))
                {blocked.insert({order[i-1],order[i]});valid=false;break;}
                auto const& leg=finder.getPath(); route.insert(route.end(),leg.begin()+1,leg.end());
            }
            if(!valid || !Safe(hazards,route))continue;
            path=std::move(route);return true;
        }
        return false;
    }
    inline bool PlanGroundRoute(Unit& unit,Movement::MoveSplineInitArgs& args)
    {
        Player* bot=unit.IsPlayer()?static_cast<Player*>(&unit):nullptr;
        if(!bot || bot->GetMapId()!=565 || bot->hasUnitState(UNIT_STAT_CONFUSED|UNIT_STAT_FLEEING|UNIT_STAT_PROPELLED)
            || args.path.size()<2 || (args.path.back()-args.path.front()).squaredLength()<0.0001f)return true;
        auto const hazards=Hazards(bot);
        if(hazards.empty() || Safe(hazards,args.path))return true;
        for(Hazard const& hazard:hazards)
            if(hazard.Inside(args.path.back())){TraceRoute(bot,"reject-endpoint");return false;}
        if(!RouteAroundHazards(bot,hazards,args.path)){TraceRoute(bot,"reject-route");return false;}
        args.pathOrigin=Movement::PathOrigin::Navmesh;
        args.pathPointIds.clear(); args.pathCycleSize=0; args.cyclicPathStart=1;
        args.flags.cyclic=false; args.flags.enter_cycle=false;
        TraceRoute(bot,"detour");return true;
    }
    inline bool PreparationRoute(Player* bot,Point const& goal,std::vector<Hazard> const& hazards,Movement::PointsArray& route)
    {
        Point const current(bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ());
        if((current-goal).length()<=1.0f)
        {route={current};return Safe(hazards,route);}
        PathFinder finder(bot,true);
        if(!finder.calculate(current,goal,false) || !finder.IsPathExecutable() || !finder.IsPathComplete())return false;
        route=finder.getPath();
        // A complete native path can still finish at a snapped endpoint. It
        // must satisfy the same arrival tolerance as the preparation mover.
        return RouteAroundHazards(bot,hazards,route) && (route.back()-goal).length()<=1.0f;
    }

    struct RangedStaging
    {
        float maximum=0,minimum=0,mdMaximum=0,mdMinimum=0;
        uint32 spell=0,followSpell=0;
    };
    inline bool MisdirectionRanges(Player* hunter,Creature* target,Player* receiver,RangedStaging& ranges)
    {
        PlayerbotAI* ai=hunter?hunter->GetPlayerbotAI():nullptr;
        if(!ai || !target || !receiver)return false;
        ranges.spell=ai->GetAiObjectContext()->GetValue<uint32>("spell id","arcane shot")->Get();
        ranges.followSpell=ai->GetAiObjectContext()->GetValue<uint32>("spell id","steady shot")->Get();
        float followMaximum=0,followMinimum=0;
        if(!ranges.spell || !ranges.followSpell || !hunter->HasSpell(ranges.spell) || !hunter->HasSpell(ranges.followSpell)
            || !ai->GetSpellRange("arcane shot",&ranges.maximum,&ranges.minimum,target)
            || !ai->GetSpellRange("steady shot",&followMaximum,&followMinimum,target)
            || !ai->GetSpellRange("misdirection",&ranges.mdMaximum,&ranges.mdMinimum,receiver))return false;
        ranges.maximum=std::min(ranges.maximum,followMaximum);
        ranges.minimum=std::max(ranges.minimum,followMinimum);
        return true;
    }
    // Receiving anchors and the timed opener must prove the same firing point,
    // full boss approach coverage and complete route before anyone precasts.
    inline bool RangedStagingRoute(Player* bot,Creature* target,RangedStaging const& ranges,
        Player* receiver,Point const& tankPoint,Movement::PointsArray& bestPath,bool stationary=false)
    {
        Point const start(bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ());
        Point const center(target->GetPositionX(),target->GetPositionY(),target->GetPositionZ());
        float const maximum=ranges.maximum,minimum=ranges.minimum;
        float const radius=maximum-CONTACT_DISTANCE-1.0f;
        if(radius<=minimum+CONTACT_DISTANCE)return false;
        if(receiver && (tankPoint-center).length()>2.0f*(maximum-CONTACT_DISTANCE))return false;
        Movement::PointsArray candidates{start};
        float const base=std::atan2(start.y-center.y,start.x-center.x);
        for(unsigned i=0;!stationary && i<32;++i)
        {
            float const angle=base+float(i)*2*M_PI_F/32;
            candidates.push_back(center+Point(radius*std::cos(angle),radius*std::sin(angle),0));
        }
        auto hazards=IdleHazards(bot);
        auto const combat=CombatHazards(bot);
        hazards.insert(hazards.end(),combat.begin(),combat.end());
        float best=std::numeric_limits<float>::max();
        for(Point point:candidates)
        {
            if(!partypos::TerrainOK(bot->GetMap(),point.z,point.x,point.y,point.z))continue;
            float const distance=(point-center).length();
            if(distance>maximum-CONTACT_DISTANCE || distance<minimum+CONTACT_DISTANCE
                || !bot->GetMap()->IsInLineOfSight(point.x,point.y,point.z+bot->GetCollisionHeight(),
                    center.x,center.y,center.z+target->GetCollisionHeight(),true))continue;
            if(receiver)
            {
                float const mdDistance=(point-tankPoint).length();
                if(mdDistance>ranges.mdMaximum-CONTACT_DISTANCE || mdDistance<ranges.mdMinimum
                    || mdDistance>maximum-CONTACT_DISTANCE
                    || !bot->GetMap()->IsInLineOfSight(point.x,point.y,point.z+bot->GetCollisionHeight(),
                        tankPoint.x,tankPoint.y,tankPoint.z+receiver->GetCollisionHeight(),true))continue;
                Point const approach=tankPoint-center,offset=point-center;
                float const length2=approach.squaredLength();
                float const along=length2>0?std::clamp((offset.x*approach.x+offset.y*approach.y+offset.z*approach.z)/length2,0.0f,1.0f):0;
                if((point-(center+approach*along)).length()<minimum+CONTACT_DISTANCE+1.0f)continue;
                bool visible=true;
                for(unsigned sample=1;sample<=4 && visible;++sample)
                {
                    Point const contact=center+approach*(float(sample)/4);
                    visible=bot->GetMap()->IsInLineOfSight(point.x,point.y,point.z+bot->GetCollisionHeight(),
                        contact.x,contact.y,contact.z+target->GetCollisionHeight(),true);
                }
                if(!visible)continue;
            }
            Movement::PointsArray path{start};
            if(stationary)
            {if(!Safe(hazards,path))continue;}
            else if(!PreparationRoute(bot,point,hazards,path))continue;
            float length=0;
            for(size_t i=1;i<path.size();++i)length+=(path[i]-path[i-1]).length();
            if(length>=best)continue;
            best=length;bestPath=std::move(path);
        }
        return best!=std::numeric_limits<float>::max();
    }

    // Only complete native paths (including navmesh-generated detours) reach
    // this helper. MovePath's waypoint generator drops that provenance and
    // navigates every segment again, which can truncate an admitted route.
    inline bool LaunchStagingRoute(Player* bot,Movement::PointsArray const& route)
    {
        if(route.size()<2)return false;
        auto& motion=*bot->GetMotionMaster();
        MotionMaster::MovementScope owner(motion,MovementOwner::TrackedCone);
        if(!motion.CanChangeMovement())return false;
        motion.Clear(false,true);
        motion.MoveIdle();
        bot->clearUnitState(UNIT_STAT_CHASE|UNIT_STAT_FOLLOW|UNIT_STAT_CHASE_MOVE|UNIT_STAT_FOLLOW_MOVE);
        Movement::MoveSplineInit movement(*bot);
        movement.MovebyPath(route,Movement::PathOrigin::Navmesh,true);
        movement.SetWalk(false);
        // Launch still validates the full route against current hazards.
        if(!movement.Launch())return false;
        motion.AdoptBotSpline();
        return motion.OwnsBotMovement(MovementOwner::TrackedCone);
    }

    struct Preparation
    {
        encountergroup::Plan plan;
        std::map<unsigned,Point> goals;
        std::map<unsigned,Point> firingGoals;
        Point raidAnchor;
        ObjectGuid target,driver;
        uint32 refreshed=0;
        std::uint64_t generation=0;
        bool solved=false,pendingObserved=false,opening=false;
        std::shared_ptr<maulgaropening::Opening> coordinator;
        std::uint64_t dutyGeneration=0;
    };
    using PreparationAccess=maulgarstate::Store<Preparation>::Access;
    inline maulgarstate::Store<Preparation>& Preparations()
    {
        return maulgarstate::SharedStore<Preparation>();
    }
    inline maulgarstate::Key PreparationScope(Player* bot)
    {return {reinterpret_cast<std::uintptr_t>(bot->GetMap()),bot->GetInstanceId(),bot->GetGroup()->GetId()};}
    inline PreparationAccess FindPreparation(Player* bot)
    {
        if(!bot || bot->GetMapId()!=565 || !bot->IsInWorld() || !bot->GetGroup())return {};
        return Preparations().Find(PreparationScope(bot),WorldTimer::getMSTime());
    }
    inline bool PreparationTarget(Unit* target)
    {
        return target && target->GetMapId()==565 && target->GetEntry()==18831;
    }
    inline PreparationAccess CurrentPreparation(Player* bot)
    {
        auto access=FindPreparation(bot);if(!access)return {};
        Preparation& state=*access;
        if(!state.refreshed || WorldTimer::getMSTimeDiff(state.refreshed,WorldTimer::getMSTime())>=30000)return {};
        Creature* boss=bot->GetMap()->GetCreature(state.target);
        Player* driver=bot->GetMap()->GetPlayer(state.driver);
        encountergroup::Plan locked;
        std::uint64_t dutyGeneration=0;
        if(!encountergroup::ReadyPlan(bot,locked,nullptr,nullptr,&dutyGeneration)
            || dutyGeneration!=state.dutyGeneration)
        {state.refreshed=0;return {};}
        if(!boss || !boss->IsAlive() || !driver || !driver->IsInWorld()
            || driver->GetGroup()!=bot->GetGroup()
            || (!state.opening && (boss->IsInCombat() || driver->IsInCombat())))
        {state.refreshed=0;return {};}
        if(state.opening)return access;
        PullStrategy* pull=PullStrategy::Get(driver->GetPlayerbotAI());
        bool const pending=pull && pull->IsPullPendingToStart() && pull->GetTarget()==boss;
        if(pending)state.pendingObserved=true;
        else if(state.pendingObserved){state.refreshed=0;return {};}
        return access;
    }
    inline bool Preparing(Player* bot) { return bool(CurrentPreparation(bot)); }
    inline bool Opening(Player* bot)
    { auto state=CurrentPreparation(bot);return state && state->opening; }
    inline bool Prepare(Player* driver,Unit* target)
    {
        if(!PreparationTarget(target))return true;
        if(!driver->GetGroup() || target->IsInCombat() || driver->IsInCombat())return false;
        encountergroup::Plan plan;
        std::map<unsigned,unsigned> misdirection;
        bool automatic=false;
        std::uint64_t dutyGeneration=0;
        if(!encountergroup::ReadyPlan(driver,plan,&misdirection,&automatic,&dutyGeneration,true))return false;
        auto access=Preparations().Get(PreparationScope(driver),WorldTimer::getMSTime());
        Preparation& state=*access;
        auto const specs=plan.specs;
        std::vector<spread::GroupMember> roster;
        for(auto const& member:plan.membership)
        {
            Player* player=driver->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,member.first));
            if(!player || !player->IsInWorld() || !player->IsInMap(driver) || player->IsBeingTeleported())return false;
            roster.push_back({member.first,player->getClass(),bool(plan.healers.count(member.first)),false});
        }
        bool const changed=!state.refreshed || state.target!=target->GetObjectGuid()
            || state.driver!=driver->GetObjectGuid() || state.dutyGeneration!=dutyGeneration
            || state.plan.membership!=plan.membership
            || state.plan.healers!=plan.healers || state.plan.owners!=plan.owners
            || state.plan.coOwners!=plan.coOwners || state.plan.specs!=plan.specs;
        state.refreshed=WorldTimer::getMSTime(); if(!state.refreshed)state.refreshed=1;
        if(changed)
        {
            state.plan=std::move(plan);state.goals.clear();state.firingGoals.clear();state.coordinator.reset();
            state.solved=state.pendingObserved=state.opening=false;
        }
        state.target=target->GetObjectGuid();state.driver=driver->GetObjectGuid();
        state.dutyGeneration=dutyGeneration;
        if(!state.plan.valid)return false;
        if(!state.solved)
        {
            state.generation=Preparations().NextToken();
            state.goals.clear();
            state.firingGoals.clear();
            std::map<unsigned,std::vector<Hazard>> obstacles;
            std::vector<Point> groupPoints(specs.size());
            for(auto const& member:roster)
                if(Player* player=driver->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,member.guid)))
                    obstacles.emplace(member.guid,IdleHazards(player));
            // Keep the configured group points as the desired locations. If a
            // point is unsafe or unreachable for any member, choose the nearest
            // safe staging point with a complete safe native route for everyone.
            for(unsigned g=0;g<specs.size();++g)
            {
                struct Redirect
                {Player* hunter;Player* receiver;Creature* target;RangedStaging ranges;};
                std::vector<Redirect> redirects;
                if(automatic)for(auto const& md:misdirection)
                {
                    if(state.plan.membership.at(md.second)!=g)continue;
                    Player* hunter=driver->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,md.first));
                    Player* receiver=driver->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,md.second));
                    uint32 entry=0;
                    for(auto const& owner:state.plan.owners)if(owner.second==md.second)entry=owner.first;
                    Creature* actor=Boss(driver,entry);RangedStaging ranges;
                    if(!MisdirectionRanges(hunter,actor,receiver,ranges))return false;
                    redirects.push_back({hunter,receiver,actor,ranges});
                }
                Point const desired(specs[g].point.x,specs[g].point.y,specs[g].point.z);
                Movement::PointsArray candidates{desired};
                for(float radius:{4.0f,8.0f,12.0f,18.0f,24.0f,30.0f})
                    for(unsigned i=0;i<16;++i)
                    {
                        float const angle=float(i)*2.0f*M_PI_F/16.0f;
                        candidates.push_back(desired+Point(radius*std::cos(angle),radius*std::sin(angle),0));
                    }
                bool const mageGroup=std::find(specs[g].targets.begin(),specs[g].targets.end(),18832u)!=specs[g].targets.end();
                Creature* krosh=mageGroup?Boss(driver,18832):nullptr;
                if(mageGroup && !krosh)return false;
                if(krosh)
                {
                    float stagingRadius=0.0f;
                    for(unsigned guid:state.plan.assignment.membersPerGroup[g])
                    {
                        Player* member=driver->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,guid));
                        if(!member)return false;
                        stagingRadius=std::max(stagingRadius,krosh->GetAttackDistance(member)
                            +krosh->GetObjectBoundingRadius()+member->GetObjectBoundingRadius()+3.0f);
                    }
                    for(unsigned i=0;i<32;++i)
                    {
                        float const angle=float(i)*2.0f*M_PI_F/32.0f;
                        candidates.emplace_back(krosh->GetPositionX()+stagingRadius*std::cos(angle),
                            krosh->GetPositionY()+stagingRadius*std::sin(angle),krosh->GetPositionZ());
                    }
                }
                float bestCost=std::numeric_limits<float>::max();Point best;
                for(Point point:candidates)
                {
                    if(!partypos::TerrainOK(driver->GetMap(),point.z,point.x,point.y,point.z))continue;
                    float const cost=(point-desired).squaredLength(); if(cost>=bestCost)continue;
                    bool valid=true;
                    std::map<unsigned,Point> candidateFiring;
                    for(auto const& redirect:redirects)
                    {
                        Movement::PointsArray firingRoute;
                        if(!RangedStagingRoute(redirect.hunter,redirect.target,redirect.ranges,redirect.receiver,point,firingRoute))
                        {valid=false;break;}
                        candidateFiring[redirect.hunter->GetGUIDLow()]=firingRoute.back();
                    }
                    if(!valid)continue;
                    // Keep the original whole-group checks for receiving anchors;
                    // healers get their separate raid-side goals below.
                    for(unsigned guid:state.plan.assignment.membersPerGroup[g])
                    {
                        Player* member=driver->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,guid));
                        if(!member || !member->IsAlive() || !Safe(obstacles.at(guid),{point})){valid=false;break;}
                        if(krosh)
                        {
                            float const distance=std::hypot(point.x-krosh->GetPositionX(),point.y-krosh->GetPositionY());
                            // The combat hold range is inside native aggro range;
                            // preparation only needs a safe point with line of sight.
                            if(distance<Radius(member,33061)+1.5f
                                || !driver->GetMap()->IsInLineOfSight(point.x,point.y,point.z+member->GetCollisionHeight(),
                                    krosh->GetPositionX(),krosh->GetPositionY(),krosh->GetPositionZ()+krosh->GetCollisionHeight(),true))
                            {valid=false;break;}
                        }
                        Movement::PointsArray route;
                        if(!PreparationRoute(member,point,obstacles.at(guid),route)){valid=false;break;}
                    }
                    if(valid)
                    {
                        best=point;bestCost=cost;
                        for(auto const& goal:candidateFiring)state.firingGoals[goal.first]=goal.second;
                    }
                }
                if(bestCost==std::numeric_limits<float>::max())return false;
                groupPoints[g]=best;
                for(unsigned guid:state.plan.assignment.membersPerGroup[g])
                    if(!state.plan.healers.count(guid))state.goals[guid]=best;
                sLog.outString("[MAULGAR-PREP] raid=%u group=%u point=%.3f,%.3f,%.3f instance=%u plan=%llu",
                    driver->GetGroup()->GetId(),specs[g].index,best.x,best.y,best.z,driver->GetInstanceId(),
                    static_cast<unsigned long long>(state.generation));
            }
            // Keep the jointly admitted firing points through preparation. The
            // opening can revalidate them in place instead of choosing new seats.
            for(auto const& goal:state.firingGoals)state.goals[goal.first]=goal.second;
            // Healers keep their patients, but stage on the main raid's side
            // instead of sharing the tank's receiving point.
            unsigned raidGroup=0;
            for(unsigned g=1;g<specs.size();++g)
                if(state.plan.assignment.membersPerGroup[g].size()
                    >state.plan.assignment.membersPerGroup[raidGroup].size())raidGroup=g;
            state.raidAnchor=groupPoints[raidGroup];
            unsigned const maulgarTank=state.plan.owners.at(18831);
            for(unsigned guid:state.plan.healers)
            {
                Player* healer=driver->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,guid));
                if(!healer || !healer->IsAlive())return false;
                std::set<unsigned> patients;
                for(uint32 entry:state.plan.specs[state.plan.membership.at(guid)].targets)
                {
                    patients.insert(state.plan.owners.at(entry));
                    auto const shared=state.plan.coOwners.find(entry);
                    if(shared!=state.plan.coOwners.end())patients.insert(shared->second.begin(),shared->second.end());
                }
                Movement::PointsArray candidates{state.raidAnchor};
                for(float radius:{4.0f,8.0f,12.0f,16.0f,20.0f,24.0f})
                    for(unsigned i=0;i<32;++i)
                    {
                        float const angle=float(i)*2.0f*M_PI_F/32.0f;
                        candidates.push_back(state.raidAnchor+Point(radius*std::cos(angle),radius*std::sin(angle),0));
                    }
                Point best;float bestCost=std::numeric_limits<float>::max();
                for(Point point:candidates)
                {
                    if(!partypos::TerrainOK(driver->GetMap(),point.z,point.x,point.y,point.z)
                        || !Safe(obstacles.at(guid),{point})
                        || (point-state.goals.at(maulgarTank)).length()<20.0f)continue;
                    float const cost=(point-state.raidAnchor).squaredLength();
                    if(cost>=bestCost)continue;
                    bool covered=!patients.empty();
                    for(unsigned patient:patients)
                    {
                        Player* tank=driver->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,patient));
                        auto const goal=state.goals.find(patient);
                        if(!tank || goal==state.goals.end()){covered=false;break;}
                        float const range=std::min(32.0f,partypos::UsableCombatRange(healer,tank,partypos::ROLE_HEALER)-3.0f);
                        if((point-goal->second).length()>range
                            || !driver->GetMap()->IsInLineOfSight(point.x,point.y,point.z+healer->GetCollisionHeight(),
                                goal->second.x,goal->second.y,goal->second.z+tank->GetCollisionHeight(),true))
                        {covered=false;break;}
                    }
                    Movement::PointsArray route;
                    if(!covered || !PreparationRoute(healer,point,obstacles.at(guid),route))continue;
                    best=point;bestCost=cost;
                }
                if(bestCost==std::numeric_limits<float>::max())return false;
                state.goals[guid]=best;
                sLog.outString("[MAULGAR-PREP] raid=%u phase=healer-point bot=%u group=%u point=%.3f,%.3f,%.3f raid_distance=%.3f patients=%zu plan=%llu",
                    driver->GetGroup()->GetId(),guid,state.plan.membership.at(guid),best.x,best.y,best.z,
                    (best-state.raidAnchor).length(),patients.size(),static_cast<unsigned long long>(state.generation));
            }
            state.solved=true;
            for(auto const& goal:state.goals)
                if(Player* member=driver->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,goal.first)))
                    encountergroup::AnnouncePreparationPoint(driver,member,goal.second.x,goal.second.y,goal.second.z);
            sLog.outString("[MAULGAR-PREP] raid=%u phase=planned members=%zu instance=%u plan=%llu",
                driver->GetGroup()->GetId(),state.goals.size(),driver->GetInstanceId(),
                static_cast<unsigned long long>(state.generation));
        }
        for(auto const& goal:state.goals)
        {
            Player* member=driver->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,goal.first));
            if(!member || !member->IsAlive() || member->IsInCombat() || member->IsBeingTeleported()
                || !member->IsInMap(driver) || !member->movespline->Finalized()
                || (Point(member->GetPositionX(),member->GetPositionY(),member->GetPositionZ())-goal.second).length()>1.5f
                || !Safe(IdleHazards(member),{Point(member->GetPositionX(),member->GetPositionY(),member->GetPositionZ())}))return false;
            if(state.plan.healers.count(goal.first))
                for(uint32 entry:state.plan.specs[state.plan.membership.at(goal.first)].targets)
                {
                    Player* tank=driver->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,state.plan.owners.at(entry)));
                    if(!tank || member->GetDistance(tank)>std::min(32.0f,partypos::UsableCombatRange(member,tank,partypos::ROLE_HEALER)-3.0f)
                        || !member->IsWithinLOSInMap(tank,true))return false;
                }
        }
        return true;
    }
    inline bool TickPreparation(PlayerbotAI* ai,bool& moving)
    {
        Player* bot=ai->GetBot();
        if(bot->isRealPlayer())return false;
        auto state=CurrentPreparation(bot);
        if(!state || state->opening || bot->IsInCombat() || !bot->IsAlive())return false;
        auto& motion=*bot->GetMotionMaster();
        MotionMaster::MovementScope owner(motion,MovementOwner::TrackedCone);
        auto const goal=state->goals.find(bot->GetGUIDLow());
        if(!state->solved || goal==state->goals.end())
        {motion.HoldBotPosition(MovementOwner::TrackedCone);return true;}
        auto obstacles=IdleHazards(bot);
        if(state->firingGoals.count(bot->GetGUIDLow()))
        {
            auto const combat=CombatHazards(bot);
            obstacles.insert(obstacles.end(),combat.begin(),combat.end());
        }
        Point const current(bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ());
        if((current-goal->second).length()<=1.0f && Safe(obstacles,{current}))
        {motion.HoldBotPosition(MovementOwner::TrackedCone);return true;}
        moving=true;
        if(!bot->movespline->Finalized() && motion.OwnsBotMovement(MovementOwner::TrackedCone)
            && (bot->movespline->FinalDestination()-goal->second).length()<=1.0f
            && Safe(obstacles,Remaining(bot)))return true;
        motion.HoldBotPosition(MovementOwner::TrackedCone);
        if(!ai->CanMove() || !motion.CanChangeMovement())
        {TraceRoute(bot,"prepare-cannot-move");return true;}
        if(bot->IsNonMeleeSpellCasted(false))
        {TraceRoute(bot,"prepare-casting");return true;}
        Movement::PointsArray route;
        if(PreparationRoute(bot,goal->second,obstacles,route))
        {
            TraceRoute(bot,LaunchStagingRoute(bot,route)?"prepare-position":"prepare-move-rejected");
        }
        else
        {
            // Do not keep an endpoint whose route became unavailable after
            // selection; the next preparation pass must choose reachable goals.
            state->solved=false;
            TraceRoute(bot,"prepare-no-route");
        }
        return true;
    }
}
