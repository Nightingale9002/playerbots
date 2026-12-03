#include "playerbot/playerbot.h"
#include "playerbot/GruulStrategy.h"
#include "playerbot/GruulScatter.h"
#include "playerbot/EncounterReadyPlan.h"
#include "playerbot/EncounterGroupRuntime.h"
#include "playerbot/EncounterPositioning.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/ServerFacade.h"
#include "Combat/HostileRefManager.h"
#include "Combat/ThreatManager.h"
#include "Entities/DynamicObject.h"
#include "Groups/Group.h"
#include "Maps/Map.h"
#include "MotionGenerators/PathFinder.h"
#include "Movement/MoveSpline.h"
#include "Movement/MoveSplineInit.h"
#include "Spells/SpellAuras.h"
#include "Spells/SpellMgr.h"
#include "Util/Timer.h"
#include <chrono>
#include <mutex>
#include <tuple>

namespace ai::gruul
{
    namespace
    {
        using Point=scatter::Point;
        using Key=std::tuple<uint32,uint32>; // instance, raid
        struct Goal { Point point;Movement::PointsArray path;bool valid=false;uint32 spell=0;unsigned healer=0;Point healerAt;Point destination; };
        struct Member
        {
            encountergroup::ReadyMember role;
            Point normal;
            Goal goal;
            scatter::Budget budget;
            unsigned stack=99;
            float speed=-1;
            uint32 skill=0;
            uint32 carryAt=0,carryLogAt=0;
        };
        struct Circle {Point point;float radius;};
        struct State
        {
            ObjectGuid boss;
            encountergroup::ReadyDuties duties;
            std::vector<Member> members;
            Point center;
            std::vector<Circle> hazards;
            std::uint64_t generation=0;
            uint32 updated=0,logAt=0,phaseAt=0,combatAt=0,silenceAt=0,coverLogAt=0,routeLogAt=0;
            unsigned cursor=0;
            bool scatter=false,resolved=false,started=false,invalid=false;
            std::map<unsigned,unsigned> charges;
            uint64 batches=0,geometry=0,paths=0,los=0,micros=0,maxMicros=0,denied=0;
        };
        std::recursive_mutex mutex;
        std::map<Key,State> states;
        uint32 pathFrame=0;
        unsigned pathCount=0,losCount=0;
        void ProbeFrame()
        {
            uint32 frame=WorldTimer::getMSTime()/50;
            if(frame!=pathFrame){pathFrame=frame;pathCount=losCount=0;}
        }
        bool Eligible(Player* p)
        {return p && p->IsInWorld() && !p->IsBeingTeleported() && p->GetMapId()==565 && p->GetGroup();}
        Key Scope(Player* p){return {p->GetInstanceId(),p->GetGroup()->GetId()};}
        Player* Resolve(Player* p,unsigned guid)
        {
            Player* member=p->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,guid));
            return Eligible(member) && member->IsInMap(p) && member->GetGroup()==p->GetGroup()?member:nullptr;
        }
        Point Position(Unit* u){return {u->GetPositionX(),u->GetPositionY(),u->GetPositionZ()};}
        State* Find(Player* p)
        {
            if(!Eligible(p))return nullptr;
            auto it=states.find(Scope(p));
            if(it==states.end() || it->second.invalid || !it->second.duties.plan.membership.count(p->GetGUIDLow()))return nullptr;
            return &it->second;
        }
        Player* Main(Player* scope,State const& state)
        {
            for(unsigned slot:{0u,2u,1u})
                if(Player* p=Resolve(scope,state.duties.gruulTanks[slot]);p && p->IsAlive())return p;
            return nullptr;
        }
        Player* Off(Player* scope,State const& state,Player* main)
        {
            for(unsigned slot:{1u,2u,0u})
                if(Player* p=Resolve(scope,state.duties.gruulTanks[slot]);p && p!=main && p->IsAlive())return p;
            return nullptr;
        }
        bool Controlled(Player* p)
        {
            return !p->IsAlive() || p->hasUnitState(UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL|UNIT_STAT_ROOT|UNIT_STAT_PROPELLED)
                || p->GetMotionMaster()->GetCurrentMovementGeneratorType()==EFFECT_MOTION_TYPE
                || p->movespline->IsFalling() || p->m_movementInfo.HasMovementFlag(MovementFlags(MOVEFLAG_FALLING|MOVEFLAG_FALLINGFAR));
        }
        bool Inside(Point p,Circle c,float reach)
        {return scatter::Distance(p,c.point)<c.radius+reach;}
        bool InHazard(Player* p,State const& s)
        {
            for(auto const& c:s.hazards)if(Inside(Position(p),c,p->GetCombatReach()))return true;
            return false;
        }
        // Complete polylines: allow an actor caught inside a new cave-in to exit,
        // but never move deeper, re-enter, or traverse another cave-in.
        bool Safe(Movement::PointsArray const& path,std::vector<Circle> const& hazards,float reach)
        {
            if(path.empty())return false;
            for(auto c:hazards)
            {
                bool outside=!Inside({path.front().x,path.front().y,path.front().z},c,reach);
                for(size_t i=1;i<path.size();++i)
                {
                    Point a{path[i-1].x,path[i-1].y,path[i-1].z},b{path[i].x,path[i].y,path[i].z};
                    float x=a.x-c.point.x,y=a.y-c.point.y,dx=b.x-a.x,dy=b.y-a.y;
                    float d=dx*dx+dy*dy,t=d>0?std::clamp(-(x*dx+y*dy)/d,0.0f,1.0f):0;
                    Point nearest{a.x+t*dx,a.y+t*dy,a.z+t*(b.z-a.z)};
                    if(outside && Inside(nearest,c,reach))return false;
                    if(!outside && x*dx+y*dy<0)return false;
                    outside=outside || !Inside(b,c,reach);
                }
                if(!outside)return false;
            }
            return true;
        }
        bool Route(Player* bot,Point& point,State& state,float maxLength,Goal& goal,bool shortStep=false)
        {
            ProbeFrame();
            auto reject=[&](char const* reason)
            {
                uint32 const now=WorldTimer::getMSTime();
                if(!state.routeLogAt || now-state.routeLogAt>=1000)
                {
                    state.routeLogAt=now?now:1;
                    sLog.outString("[GRUUL-ROUTE] inst=%u member=%u scatter=%u reason=%s from=%.3f,%.3f,%.3f goal=%.3f,%.3f,%.3f budget=%.3f",
                        bot->GetInstanceId(),bot->GetGUIDLow(),unsigned(state.scatter),reason,
                        bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ(),point.x,point.y,point.z,maxLength);
                }
                return false;
            };
            if(pathCount>=4){++state.denied;return reject("probe-budget");}
            ++pathCount;++state.paths;
            if(!MaNGOS::IsValidMapCoord(point.x,point.y,point.z))return reject("coordinate");
            float z=bot->GetMap()->GetHeight(point.x,point.y,point.z,true);
            if(!std::isfinite(z) || z<=INVALID_HEIGHT || std::fabs(z-point.z)>5)return reject("height");
            point.z=z;PathFinder finder(bot,true);
            if(!finder.calculate(G3D::Vector3(bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ()),
                G3D::Vector3(point.x,point.y,point.z),false) || !finder.IsPathExecutable())return reject("no-path");
            if(!finder.IsPathComplete())return reject("incomplete");
            auto path=finder.getPath();
            if(path.empty() || (path.back()-G3D::Vector3(point.x,point.y,point.z)).length()>0.75f)return reject("endpoint");
            if(!Safe(path,state.hazards,bot->GetCombatReach()))return reject("hazard");
            float length=0;for(size_t i=1;i<path.size();++i)length+=(path[i]-path[i-1]).length();
            if(shortStep)
            {
                Movement::PointsArray step{path.front()};float left=maxLength;
                for(size_t i=1;i<path.size() && left>0;++i)
                {
                    auto const delta=path[i]-step.back();float const d=delta.length();
                    if(d>left){step.push_back(step.back()+delta*(left/d));break;}
                    step.push_back(path[i]);left-=d;
                }
                if(step.size()<2)return reject("empty-step");
                path=std::move(step);
                auto const end=path.back();point={end.x,end.y,end.z};
                length=0;for(size_t i=1;i<path.size();++i)length+=(path[i]-path[i-1]).length();
            }
            if(length>maxLength+0.001f)return reject("distance-budget");
            goal={point,path,true};goal.destination=point;return true;
        }
        float NormalRadius(Player* p,Unit* boss)
        {
            uint8 const role=partypos::RoleOf(p,boss);
            float const range=role==partypos::ROLE_HEALER?dpsfsm::HealingTargetRange(p)
                :partypos::UsableCombatCenterRange(p,boss,role,false);
            return std::max(1.0f,range-(role==partypos::ROLE_HEALER?2.0f:1.0f));
        }
        Point NormalTarget(Player* p,Unit* boss,Point center,Point normal)
        {
            Point const current=Position(boss);
            float const angle=std::atan2(normal.y-center.y,normal.x-center.x);
            float const radius=NormalRadius(p,boss);
            return {current.x+radius*std::cos(angle),current.y+radius*std::sin(angle),current.z};
        }
        bool AcquiringMain(Player* bot,Creature* boss,State const& s)
        {
            if(bot!=Main(bot,s))return false;
            auto const& carry=dungeonroute::StateOf(bot).bossCarry;
            return boss->GetVictim()!=bot || (!bot->CanReachWithMeleeAttack(boss) && !carry.spline && !carry.needsThreat);
        }
        void DriveMain(PlayerbotAI* ai,Creature* boss,State& s,Member& member)
        {
            Player* bot=ai->GetBot();member.goal.valid=false;
            if(AcquiringMain(bot,boss,s))
            {
                tankcarry::Stop(bot,dungeonroute::StateOf(bot).bossCarry,MovementOwner::Mechanic);
                bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::Mechanic);
                return;
            }
            encounterposition::FixedBossPoint point;
            point.boss=boss;point.center={s.center.x,s.center.y,s.center.z};
            point.seat={s.center.x-7,s.center.y,s.center.z};
            encounterposition::DriveBossToPoint(ai,bot,point,MovementOwner::Mechanic,member.carryAt,member.carryLogAt);
        }
        bool KeepsPatients(Player* healer,Goal const& goal,State& state)
        {
            if(!state.duties.plan.healers.count(healer->GetGUIDLow()))return true;
            for(auto const& hazard:state.hazards)
                if(Inside(Position(healer),hazard,healer->GetCombatReach()))return true;
            float range=std::max(0.0f,dpsfsm::HealingTargetRange(healer)-2.0f);
            for(auto const& member:state.members)if(member.goal.healer==healer->GetGUIDLow())
                if(Player* patient=Resolve(healer,member.role.member.guid);patient && patient!=healer && patient->IsAlive())
                {
                    Point at=Position(patient);float before=scatter::Distance(Position(healer),at);
                    for(auto const& point:goal.path)
                        if(scatter::Distance({point.x,point.y,point.z},at)>std::max(range,before)+0.05f)return false;
                    if(losCount+goal.path.size()>24){++state.denied;return false;}
                    for(auto const& point:goal.path)
                    {
                        ++losCount;++state.los;
                        if(!healer->GetMap()->IsInLineOfSight(point.x,point.y,point.z+1,at.x,at.y,at.z+1,true))return false;
                    }
                }
            return true;
        }
        bool Covered(Player* bot,Goal& goal,State& state)
        {
            ProbeFrame();
            if(!KeepsPatients(bot,goal,state))return false;
            // A single living healer must cover every short path segment. Range
            // is checked at all vertices (convex sphere); LOS also at midpoints.
            // The shared ray budget defers work instead of skipping verification.
            std::vector<Player*> healers;
            for(auto const& m:state.members)if(m.role.member.healer)
                if(Player* h=Resolve(bot,m.role.member.guid);h && h->IsAlive())healers.push_back(h);
            auto weight=[&](Player* h)
            {
                unsigned patients=0;for(auto const& m:state.members)patients+=m.goal.healer==h->GetGUIDLow();
                return scatter::Distance(Position(h),goal.point)+float(patients)*2;
            };
            std::stable_sort(healers.begin(),healers.end(),[&](Player* a,Player* b){return weight(a)<weight(b);});
            for(Player* h:healers)
                {
                    float range=std::max(0.0f,dpsfsm::HealingTargetRange(h)-2.0f);
                    bool ranged=std::all_of(goal.path.begin(),goal.path.end(),[&](auto const& p){return scatter::Distance(Position(h),{p.x,p.y,p.z})<=range;});
                    if(!ranged)
                    {
                        // An already uncovered player must be allowed to close
                        // the gap. Every point must remain no farther away, and
                        // the verified short leg must make strict progress.
                        float before=scatter::Distance(Position(h),Position(bot));
                        if(before<=range || scatter::Distance(Position(h),goal.point)>=before-0.1f
                            || !std::all_of(goal.path.begin(),goal.path.end(),[&](auto const& p){return scatter::Distance(Position(h),{p.x,p.y,p.z})<=before+0.05f;}))continue;
                    }
                    if(h==bot){goal.healer=h->GetGUIDLow();goal.healerAt=Position(h);return true;}
                    unsigned checks=unsigned(goal.path.size()*2-1);
                    if(losCount+checks>24){++state.denied;return false;}
                    bool visible=true;
                    for(size_t k=0;k<goal.path.size();++k)
                    {
                        auto p=goal.path[k];++losCount;++state.los;
                        if(!h->IsWithinLOS(p.x,p.y,p.z+1.0f)){visible=false;break;}
                        if(k)
                        {
                            p=(p+goal.path[k-1])*0.5f;++losCount;++state.los;
                            if(!h->IsWithinLOS(p.x,p.y,p.z+1.0f)){visible=false;break;}
                        }
                    }
                    if(visible)
                    {
                        goal.healer=h->GetGUIDLow();goal.healerAt=Position(h);
                        uint32 now=WorldTimer::getMSTime();
                        if(!ranged && (!state.coverLogAt || now-state.coverLogAt>=5000))
                        {state.coverLogAt=now;sLog.outString("[GRUUL-COVER] phase=closing-gap member=%u healer=%u",bot->GetGUIDLow(),h->GetGUIDLow());}
                        return true;
                    }
                }
            return false;
        }
        bool CoverCurrent(Player* bot,Goal& goal,State& state)
        {
            Player* h=Resolve(bot,goal.healer);
            if(h && h->IsAlive() && scatter::Distance(Position(h),goal.healerAt)<0.5f)return true;
            return Covered(bot,goal,state);
        }
        void Hazards(PlayerbotAI* ai,State& state)
        {
            state.hazards.clear();
            auto* value=ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid>>("nearest dynamic objects no los");
            if(value)for(ObjectGuid guid:value->Get())
                if(DynamicObject* d=ai->GetBot()->GetMap()->GetDynamicObject(guid);
                    d && d->GetSpellId()==36240 && d->GetDuration()>0)
                    state.hazards.push_back({{d->GetPositionX(),d->GetPositionY(),d->GetPositionZ()},d->GetRadius()});
        }
        void Report(State& s,Player* bot,char const* phase)
        {
            sLog.outString("[GRUUL-PLAN] inst=%u raid=%u phase=%s generation=%llu batches=%llu geometry=%llu paths=%llu los=%llu denied=%llu cpu_us=%llu max_us=%llu",
                bot->GetInstanceId(),bot->GetGroup()->GetId(),phase,(unsigned long long)s.generation,
                (unsigned long long)s.batches,(unsigned long long)s.geometry,(unsigned long long)s.paths,
                (unsigned long long)s.los,(unsigned long long)s.denied,(unsigned long long)s.micros,(unsigned long long)s.maxMicros);
        }
        bool Cast(PlayerbotAI* ai,uint32 id,Unit* target)
        {
            Player* bot=ai->GetBot();SpellCastResult result=SPELL_CAST_OK;
            sServerFacade.SetFacingTo(bot,target);
            return bot->HasSpell(id) && bot->IsSpellReady(id) && !bot->HasGCD(nullptr)
                && ai->CanCastSpell(id,target,EFFECT_MASK_ALL,true,nullptr,false,false,false,&result)
                && ai->CastSpell(id,target);
        }
        bool SupportThreat(PlayerbotAI* ai,State& state,Creature* boss)
        {
            Player* bot=ai->GetBot();
            auto duty=state.duties.misdirection.find(bot->GetGUIDLow());
            if(!boss->IsInCombat() || duty==state.duties.misdirection.end())return false;
            Player* tank=Resolve(bot,duty->second);
            if(!tank || !tank->IsAlive())return false;
            uint32 shot=ai->GetAiObjectContext()->GetValue<uint32>("spell id","arcane shot")->Get();
            if(auto* aura=bot->GetSpellAuraHolder(34477))
            {
                if(bot->getHostileRefManager().GetThreatRedirectionTarget()!=tank)return false;
                unsigned charges=aura->GetAuraCharges();
                if(state.charges[bot->GetGUIDLow()]!=charges)
                {
                    state.charges[bot->GetGUIDLow()]=charges;
                    sLog.outString("[GRUUL-MD] hunter=%u receiver=%u remaining=%u",bot->GetGUIDLow(),duty->second,charges);
                }
                // Native shots consume the charges. Keep the normal rotation
                // from spending the short redirection window on other actions.
                if(!bot->IsMoving() && !bot->IsNonMeleeSpellCasted(false))
                {
                    if(!bot->IsSpellReady(shot))shot=ai->GetAiObjectContext()->GetValue<uint32>("spell id","steady shot")->Get();
                    Cast(ai,shot,boss);
                }
                return true;
            }
            // The tank opens. Approach first, then cast MD only when the next
            // native shot is ready and in range/LOS; never wait on raid formation.
            if(bot->IsMoving() || bot->IsNonMeleeSpellCasted(false) || !bot->HasSpell(34477)
                || !bot->IsSpellReady(34477) || bot->HasGCD(nullptr)
                || !bot->HasSpell(shot) || !bot->IsSpellReady(shot))return false;
            SpellCastResult result=SPELL_CAST_OK;
            sServerFacade.SetFacingTo(bot,boss);
            if(!ai->CanCastSpell(shot,boss,EFFECT_MASK_ALL,true,nullptr,false,false,false,&result))return false;
            if(!Cast(ai,34477,tank))return false;
            sLog.outString("[GRUUL-MD] phase=cast hunter=%u receiver=%u",bot->GetGUIDLow(),duty->second);
            return true;
        }
        bool SkillGoal(Player* p,Creature* boss,State& state,float seconds,Goal& goal)
        {
            PlayerbotAI* ai=p->GetPlayerbotAI();
            if(!ai || p->getClass()!=CLASS_WARRIOR || seconds<=0 || p->HasGCD(nullptr))return false;
            for(char const* name:{"charge","intercept"})
            {
                uint32 id=ai->GetAiObjectContext()->GetValue<uint32>("spell id",name)->Get();
                SpellEntry const* spell=sSpellTemplate.LookupEntry<SpellEntry>(id);
                bool charge=false;if(spell)for(unsigned k=0;k<MAX_EFFECT_INDEX;++k)charge|=spell->Effect[k]==SPELL_EFFECT_CHARGE;
                SpellCastResult result=SPELL_CAST_OK;
                if(!charge || !p->HasSpell(id) || !p->IsSpellReady(id)
                    || !ai->CanCastSpell(id,boss,EFFECT_MASK_ALL,true,nullptr,false,false,false,&result))continue;
                // Match MotionMaster::MoveCharge(Unit&): collision endpoint and
                // native navmesh route, never a manufactured leap to the center.
                ::Position landing;boss->GetFirstCollisionPosition(landing,boss->GetCombatReach(),boss->GetAngle(p));
                Point point{landing.x,landing.y,landing.z+1};Goal candidate;
                float speed=spell->speed>0?spell->speed:BASE_CHARGE_SPEED;
                float cast=float(GetSpellCastTime(spell,p))*0.001f;
                if(seconds<=cast || !Route(p,point,state,(seconds-cast)*speed,candidate))continue;
                candidate.spell=id;goal=std::move(candidate);return true;
            }
            return false;
        }
        void Solve(PlayerbotAI* ai,State& s,Creature* boss,uint32 now)
        {
            auto start=std::chrono::steady_clock::now();
            uint64 const pathsBefore=s.paths;
            Hazards(ai,s);
            Player* scope=ai->GetBot();Player* main=Main(scope,s);Player* off=Off(scope,s,main);
            std::array<Player*,25> players{};std::array<Goal,25> skillGoals{},pending{};scatter::Plan plan;
            unsigned memberIndex=0;
            for(auto& member:s.members)
            {
                unsigned ordinal=memberIndex++;
                Player* p=Resolve(scope,member.role.member.guid);
                if(!p || !p->IsAlive()){member.goal.valid=false;continue;}
                unsigned i=plan.count++;players[i]=p;
                auto& actor=plan.actors[i];actor.point=Position(p);actor.health=float(p->GetHealth());actor.reach=p->GetCombatReach();
                actor.movable=!member.role.human && !Controlled(p);
                // All living players may acquire Stoned before the cast. A missing
                // current stone aura is not permission to ignore their future blast.
                actor.emitter=true;
                for(Aura* aura:p->GetAurasByType(SPELL_AURA_SCHOOL_ABSORB))
                    if(aura->GetModifier()->m_miscvalue&SPELL_SCHOOL_MASK_NORMAL)
                        actor.absorb+=std::max(0,aura->GetModifier()->m_amount);
                if(s.scatter)
                {
                    auto* aura=p->GetSpellAuraHolder(33572);unsigned stack=aura?aura->GetStackAmount():0;
                    float speed=p->GetSpeed(MOVE_RUN);
                    if(member.stack!=stack || std::fabs(member.speed-speed)>0.01f)
                    {
                        member.stack=stack;member.speed=speed;
                        member.budget.Build(now,stack<5?speed/std::max(0.2f,1.0f-0.2f*stack):0,stack);
                        member.goal.valid=false;
                    }
                    actor.distance=member.budget.Remaining(now);
                    if(member.goal.valid && actor.movable
                        && (member.goal.spell || scatter::Distance(Position(p),member.goal.point)<=actor.distance)
                        && Safe(member.goal.path,s.hazards,p->GetCombatReach()))
                    {
                        actor.point=member.goal.point;
                        actor.movable=scatter::Distance(Position(p),member.goal.point)<=0.75f;
                    }
                    if(p==main || p==off)
                    {
                        actor.reserve=Unit::CalcArmorReducedDamage(boss,p,boss->GetFloatValue(UNIT_FIELD_MAXDAMAGE));
                        if(actor.movable && s.paths-pathsBefore<4
                            && SkillGoal(p,boss,s,member.budget.SecondsRemaining(now),skillGoals[i]))
                        {actor.skill=true;actor.skillPoint=skillGoals[i].point;}
                    }
                }
                if(!s.scatter)
                {
                    // Rotate the work slice even when the first actor's route
                    // fails; no member can monopolize the four-path budget.
                    if((ordinal+s.members.size()-s.cursor)%s.members.size()>=4)continue;
                    float const radius=NormalRadius(p,boss);
                    Point target=NormalTarget(p,boss,s.center,member.normal);
                    bool danger=false;for(auto c:s.hazards)danger|=Inside(actor.point,c,p->GetCombatReach());
                    if(p==main && !danger){member.goal.valid=false;continue;}
                    if(danger)
                    {
                        // A bounded sidestep is preferred over standing in a cave-in.
                        float a=std::atan2(actor.point.y-s.center.y,actor.point.x-s.center.x);
                        target={actor.point.x+12*std::cos(a+1.57f),actor.point.y+12*std::sin(a+1.57f),actor.point.z};
                    }
                    if(!danger && p==off)
                    {
                        Point center=Position(boss);float angle=std::atan2(actor.point.y-center.y,actor.point.x-center.x);
                        target={center.x+radius*std::cos(angle),center.y+radius*std::sin(angle),center.z};
                    }
                    if(!danger && boss->IsInCombat() && p!=main && p!=off && !member.role.member.healer)
                    {
                        float ceiling=off && boss->CanReachWithMeleeAttack(off)?boss->getThreatManager().getThreat(off):0;
                        bool meleePost=scatter::Distance(member.normal,s.center)<=boss->GetCombinedCombatReach(p,true)+0.5f;
                        if(ceiling<=boss->getThreatManager().getThreat(p)*1.08f+200
                            && (meleePost || boss->CanReachWithMeleeAttack(p)))
                        {
                            member.goal.valid=false;target=Position(p);
                            if(boss->CanReachWithMeleeAttack(p))
                            {
                                Point center=Position(boss);float angle=std::atan2(target.y-center.y,target.x-center.x);
                                float radius=boss->GetCombinedCombatReach(p,true)+3;
                                target={center.x+radius*std::cos(angle),center.y+radius*std::sin(angle),center.z};
                            }
                        }
                    }
                    auto duty=s.duties.gruulHealers.find(p->GetGUIDLow());
                    if(!danger && boss->IsInCombat() && duty!=s.duties.gruulHealers.end() && duty->second)
                        if(Player* tank=Resolve(p,duty->second);tank && tank->IsAlive())
                        {
                            Point patient=Position(tank);float d=scatter::Distance(actor.point,patient);
                            float range=std::max(1.0f,dpsfsm::HealingTargetRange(p)-6.0f);
                            if(d>range)
                            {
                                float t=std::min(1.0f,(d-range+3.0f)/d);
                                target={actor.point.x+(patient.x-actor.point.x)*t,actor.point.y+(patient.y-actor.point.y)*t,actor.point.z};
                            }
                        }
                    if(scatter::Distance(actor.point,target)<=1 && !danger){member.goal.valid=false;continue;}
                    if(member.goal.valid && !member.goal.spell && scatter::Distance(actor.point,member.goal.point)>0.75f
                        && scatter::Distance(member.goal.destination,target)<=1.0f
                        && Safe(member.goal.path,s.hazards,p->GetCombatReach())
                        && (!boss->IsInCombat() || CoverCurrent(p,member.goal,s)))continue;
                    member.goal.valid=false;
                    if(actor.movable && scatter::Distance(actor.point,target)>1
                        && s.paths-pathsBefore<4 && (pathFrame!=now/50 || pathCount<4))
                    {
                        Goal next;
                        if(Route(p,target,s,200,next))
                        {
                            {
                                // Publish only a short, covered leg of a complete
                                // safe route. The next leg is rechecked on arrival.
                                Movement::PointsArray leg{next.path.front()};float left=8;
                                for(size_t k=1;k<next.path.size();++k)
                                {
                                    auto delta=next.path[k]-leg.back();float length=delta.length();
                                    if(length>left){leg.push_back(leg.back()+delta*(left/length));break;}
                                    leg.push_back(next.path[k]);left-=length;if(left<=0)break;
                                }
                                next.path=std::move(leg);auto end=next.path.back();next.point={end.x,end.y,end.z};
                            }
                            if(Covered(p,next,s))member.goal=std::move(next);
                        }
                    }
                    continue;
                }
            }
            if(s.scatter)
            {
                SpellEntry const* spell=sSpellTemplate.LookupEntry<SpellEntry>(33671);
                if(!spell){s.invalid=true;return;}
                float raw=float(spell->CalculateSimpleValue(EFFECT_INDEX_0));
                for(unsigned i=0;i<plan.count;++i)for(unsigned j=0;j<plan.count;++j)if(i!=j)
                {
                    float damage=raw;
                    damage=players[i]->SpellDamageBonusDone(players[j],SPELL_SCHOOL_MASK_NORMAL,spell,EFFECT_INDEX_0,damage,SPELL_DIRECT_DAMAGE);
                    damage=players[j]->SpellDamageBonusTaken(players[i],SPELL_SCHOOL_MASK_NORMAL,spell,EFFECT_INDEX_0,damage,SPELL_DIRECT_DAMAGE);
                    plan.base[i][j]=Unit::CalcArmorReducedDamage(players[i],players[j],damage);
                }
                plan.Snapshot();
                plan.Improve([&](unsigned i){
                    std::array<Point,6> points{};Point p=plan.actors[i].point;
                    float distance=std::min(12.0f,plan.actors[i].distance);
                    float a=std::atan2(p.y-s.center.y,p.x-s.center.x);
                    for(unsigned k=0;k<6;++k)
                        points[k]={p.x+distance*std::cos(a+k*float(M_PI)/3),p.y+distance*std::sin(a+k*float(M_PI)/3),p.z};
                    if(players[i]==main || players[i]==off)
                    {
                        Point center{s.center.x+(players[i]==main?-7.0f:7.0f),s.center.y,s.center.z};
                        float d=scatter::Distance(p,center);
                        if(d>0){float t=std::min(1.0f,distance/d);points[0]={p.x+(center.x-p.x)*t,p.y+(center.y-p.y)*t,p.z};}
                    }
                    if(plan.actors[i].skill)points[1]=plan.actors[i].skillPoint;
                    return points;
                },[&](unsigned i,Point& goal){
                    Goal next;
                    if(plan.actors[i].skill && scatter::Distance(goal,plan.actors[i].skillPoint)<0.01f)
                    {pending[i]=skillGoals[i];return true;}
                    if(s.paths-pathsBefore>=4)return false;
                    if(!Route(players[i],goal,s,plan.actors[i].distance,next,true))return false;
                    pending[i]=std::move(next);return true;
                });
                for(unsigned i=0;i<plan.count;++i)if(plan.moved[i])
                    for(auto& member:s.members)if(member.role.member.guid==players[i]->GetGUIDLow())member.goal=std::move(pending[i]);
                s.geometry+=plan.pairs;
                if(!s.logAt || now-s.logAt>=1000)
                {
                    s.logAt=now;auto risk=plan.Risk(plan.damage);
                    sLog.outString("[GRUUL-SCATTER] inst=%u raid=%u actors=%u pairs=%u candidates=%u accepted=%u deaths=%u worst=%.3f",
                        scope->GetInstanceId(),scope->GetGroup()->GetId(),plan.count,plan.pairs,plan.candidates,plan.accepted,risk.deaths,risk.worst);
                }
            }
            else if(!s.members.empty())s.cursor=(s.cursor+4)%s.members.size();
            uint64 us=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count();
            ++s.batches;s.micros+=us;s.maxMicros=std::max(s.maxMicros,us);
        }
    }
    void Bind(Player* scope,Unit* boss,encountergroup::ReadyDuties const& duties,
        std::vector<encountergroup::ReadyMember> const& roster,std::uint64_t generation)
    {
        if(!Eligible(scope) || !boss || boss->GetEntry()!=19044)return;
        std::lock_guard<std::recursive_mutex> lock(mutex);
        State s;s.boss=boss->GetObjectGuid();s.duties=duties;s.generation=generation;s.center=Position(boss);
        unsigned index[8]{};
        for(auto const& role:roster)
        {
            Member m;m.role=role;unsigned group=std::min(7u,role.subgroup),n=index[group]++;
            float const offsets[]={0,-24,12,-12,28};
            float angle=float(group%5)*2*float(M_PI)/5+offsets[n%5]*float(M_PI)/180;
            Player* p=Resolve(scope,role.member.guid);
            float const radius=p?NormalRadius(p,boss):1.0f;
            m.normal={s.center.x+radius*std::cos(angle),s.center.y+radius*std::sin(angle),s.center.z};
            // Keep subgroup sectors, then reduce avoidable <8 yd overlaps once
            // at ready check. Runtime cave-in/coverage checks retain precedence.
            auto crowding=[&](Point candidate)
            {
                float score=0;
                for(auto const& other:s.members)
                {float overlap=std::max(0.0f,8.0f-scatter::Distance(candidate,other.normal));score+=overlap*overlap;}
                return score;
            };
            Point nominal=m.normal;float best=crowding(nominal);
            for(unsigned k=0;k<6;++k)
            {
                float direction=angle+(int(k)-3)*float(M_PI)/18;
                Point candidate{s.center.x+radius*std::cos(direction),s.center.y+radius*std::sin(direction),nominal.z};
                float score=crowding(candidate);
                if(score+0.01f<best){best=score;m.normal=candidate;}
            }
            s.members.push_back(m);
        }
        states[Scope(scope)]=std::move(s);Report(states[Scope(scope)],scope,"ready");
    }
    void NativeSpellLaunched(Unit* caster,SpellEntry const* spell,Unit*)
    {
        if(!caster || caster->GetMapId()!=565 || caster->GetEntry()!=19044 || !spell
            || (spell->Id!=33525 && spell->Id!=33654 && spell->Id!=36297))return;
        std::lock_guard<std::recursive_mutex> lock(mutex);
        for(auto& item:states)if(std::get<0>(item.first)==caster->GetInstanceId() && item.second.boss==caster->GetObjectGuid())
        {
            State& s=item.second;
            if(spell->Id==36297){s.silenceAt=WorldTimer::getMSTime();continue;}
            if(spell->Id==33525)
            {
                s.scatter=true;s.resolved=false;s.phaseAt=WorldTimer::getMSTime();s.updated=0;
                for(auto& member:s.members){member.goal.valid=false;member.stack=99;}
            }
            else s.resolved=true;
            sLog.outString("[GRUUL-PHASE] inst=%u raid=%u spell=%u scatter=%u",caster->GetInstanceId(),std::get<1>(item.first),spell->Id,unsigned(s.scatter));
        }
    }
    bool OwnsPosition(Player* bot)
    {
        std::lock_guard<std::recursive_mutex> lock(mutex);State* s=Find(bot);
        Creature* boss=s?bot->GetMap()->GetCreature(s->boss):nullptr;
        return boss && boss->IsAlive() && boss->IsInCombat() && (s->scatter || !AcquiringMain(bot,boss,*s));
    }
    bool OwnsMisdirection(Player* bot)
    {
        std::lock_guard<std::recursive_mutex> lock(mutex);State* s=Find(bot);
        Creature* boss=s?bot->GetMap()->GetCreature(s->boss):nullptr;
        return boss && boss->IsAlive() && s->duties.misdirection.count(bot->GetGUIDLow());
    }
    bool TankThreat(Player* bot,Unit* target,unsigned rank,float& threat)
    {
        if(!Eligible(bot) || !target || target->GetEntry()!=19044 || !target->IsInMap(bot))return false;
        std::lock_guard<std::recursive_mutex> lock(mutex);State* s=Find(bot);
        if(!s || s->boss!=target->GetObjectGuid())return false;
        Player* main=Main(bot,*s);Player* off=Off(bot,*s,main);
        Player* tank=rank==1 || bot==off || !target->CanReachWithMeleeAttack(bot)?main:off;
        threat=tank && tank->IsAlive() && (tank==main || target->CanReachWithMeleeAttack(tank))
            ?target->getThreatManager().getThreat(tank):0;
        return true;
    }
    bool AllowsTaunt(Player* bot,Unit* target)
    {
        if(!Eligible(bot) || !target || target->GetEntry()!=19044)return true;
        std::lock_guard<std::recursive_mutex> lock(mutex);State* s=Find(bot);
        return !s || target->GetObjectGuid()!=s->boss || Main(bot,*s)==bot;
    }
    bool ThreatHold(Player* bot,Unit* target,bool& hold,bool* control)
    {
        if(!Eligible(bot) || !target || target->GetEntry()!=19044 || !target->IsInMap(bot))return false;
        std::lock_guard<std::recursive_mutex> lock(mutex);State* s=Find(bot);
        if(!s || target->GetObjectGuid()!=s->boss)return false;
        hold=false;if(control)*control=false;
        if(PlayerbotAI::IsHeal(bot))return true;
        if(bot->getClass()==CLASS_HUNTER && bot->HasAura(34477))
            if(Unit* receiver=bot->getHostileRefManager().GetThreatRedirectionTarget();receiver && receiver->IsAlive()
                && receiver->IsInMap(bot) && std::find(s->duties.gruulTanks.begin(),s->duties.gruulTanks.end(),receiver->GetGUIDLow())!=s->duties.gruulTanks.end())return true;
        Player* main=Main(bot,*s);Player* off=Off(bot,*s,main);
        if(bot==main)return true;
        if(control)*control=true;
        float self=target->getThreatManager().getThreat(bot),mt=main?target->getThreatManager().getThreat(main):0;
        if(bot==off){hold=mt<=self*1.08f+200;return true;}
        bool melee=target->CanReachWithMeleeAttack(bot);
        float ceiling=melee?(off && target->CanReachWithMeleeAttack(off)?target->getThreatManager().getThreat(off):0):mt;
        hold=mt<=self*1.08f+200 || ceiling<=self*(melee?1.08f:1.2f)+200;
        return true;
    }
    Player* FullHealthPatient(Player* bot)
    {
        std::lock_guard<std::recursive_mutex> lock(mutex);State* s=Find(bot);
        if(!s || !s->started || !s->duties.plan.healers.count(bot->GetGUIDLow()))return nullptr;
        Player* main=Main(bot,*s);Player* off=Off(bot,*s,main);
        auto duty=s->duties.gruulHealers.find(bot->GetGUIDLow());
        Player* primary=duty==s->duties.gruulHealers.end()?nullptr:Resolve(bot,duty->second);
        Player* urgent=nullptr;
        for(Player* p:{main,off})if(p && p->IsAlive() && (!urgent || p->GetHealthPercent()<urgent->GetHealthPercent()))urgent=p;
        if(urgent && urgent->GetHealthPercent()<70)return urgent;
        if(primary && primary->IsAlive())return primary;
        return urgent && urgent->GetHealthPercent()<95?urgent:nullptr;
    }
    bool PreSilence(Player* bot)
    {
        std::lock_guard<std::recursive_mutex> lock(mutex);State* s=Find(bot);
        if(!s || !s->started || s->scatter)return false;
        // Native boss_gruulAI: first at 115 s, later at 35--45 s. Start
        // maintenance 8 s before the earliest possible cast; actual casts
        // reset this window, including any delay caused by Ground Slam.
        uint32 elapsed=WorldTimer::getMSTimeDiff(s->silenceAt?s->silenceAt:s->combatAt,WorldTimer::getMSTime());
        return elapsed>=(s->silenceAt?27000u:107000u);
    }
    bool Tick(PlayerbotAI* ai)
    {
        Player* bot=ai?ai->GetBot():nullptr;
        if(!Eligible(bot) || bot->isRealPlayer())return false;
        // Validate the advertised generation outside our mutex (ready check binds
        // in the opposite direction). No bot independently assigns duties.
        encountergroup::Plan ready;std::uint64_t generation=0;
        if(!encountergroup::ReadyPlan(bot,ready,nullptr,nullptr,&generation))
        {
            std::lock_guard<std::recursive_mutex> lock(mutex);
            if(State* old=Find(bot))old->invalid=true;
            return false;
        }
        std::lock_guard<std::recursive_mutex> lock(mutex);State* s=Find(bot);
        if(!s || s->generation!=generation){if(s)s->invalid=true;return false;}
        Creature* boss=bot->GetMap()->GetCreature(s->boss);
        if(!boss || !boss->IsAlive())return false;
        if(s->started && !boss->IsInCombat())
        {Report(*s,bot,"ended");s->invalid=true;return false;}
        // Ready check freezes combat duties, not pre-pull positions. Leave the
        // native tank pull and out-of-combat preparation free to run.
        if(!boss->IsInCombat())return false;
        if(boss->IsInCombat() && !s->started)
        {s->started=true;s->combatAt=WorldTimer::getMSTime();}
        uint32 now=WorldTimer::getMSTime();
        if(s->scatter && s->resolved)
        {
            bool pending=false;
            for(auto const& m:s->members)if(Player* p=Resolve(bot,m.role.member.guid))
                pending|=p->HasAura(33652) || p->HasAura(33572);
            if(!pending)
            {
                s->scatter=false;s->updated=0;for(auto& m:s->members)m.goal.valid=false;
                Report(*s,bot,"shatter-settled");
            }
        }
        if(!s->updated || now-s->updated>=200)
        {s->updated=now?now:1;Solve(ai,*s,boss,now);}
        auto member=std::find_if(s->members.begin(),s->members.end(),[&](auto const& m){return m.role.member.guid==bot->GetGUIDLow();});
        if(member==s->members.end())return false;
        if(std::find(s->duties.gruulTanks.begin(),s->duties.gruulTanks.end(),bot->GetGUIDLow())!=s->duties.gruulTanks.end())
        {
            std::vector<uint32> remove;
            for(auto const& item:bot->GetSpellAuraHolderMap())
            {
                SpellEntry const* spell=item.second->GetSpellProto();
                if(spell->SpellFamilyName!=SPELLFAMILY_PALADIN)continue;
                for(unsigned i=0;i<MAX_EFFECT_INDEX;++i)
                    if(spell->EffectApplyAuraName[i]==SPELL_AURA_MOD_THREAT && spell->EffectBasePoints[i]<0)
                    {remove.push_back(item.first);break;}
            }
            for(uint32 id:remove)
            {
                bot->RemoveAurasDueToSpell(id);
                sLog.outString("[GRUUL-BUFF] phase=cancel-salvation tank=%u spell=%u",bot->GetGUIDLow(),id);
            }
        }
        if(Controlled(bot))return s->scatter;
        auto& motion=*bot->GetMotionMaster();
        if(!s->scatter)
        {
            motion.StopOwnedBotMovement(MovementOwner::BossMechanic);
            if(bot==Main(bot,*s) && !InHazard(bot,*s)){DriveMain(ai,boss,*s,*member);return false;}
        }
        // A previous native charge retains its movement until the effect ends.
        if(member->skill)
        {
            if(bot->GetMotionMaster()->GetCurrentMovementGeneratorType()==EFFECT_MOTION_TYPE)return true;
            member->skill=0;member->goal.valid=false;
        }
        MovementOwner owner=s->scatter?MovementOwner::BossMechanic:MovementOwner::Mechanic;
        MotionMaster::MovementScope movementOwner(motion,owner);
        if(!motion.ReserveBotMovement(owner))return s->scatter;
        Goal& goal=member->goal;
        if(goal.valid && boss->IsInCombat() && !s->scatter && !CoverCurrent(bot,goal,*s))goal.valid=false;
        if(!goal.valid && bot->IsMoving() && (s->scatter || motion.OwnsBotMovement(owner)))
        {ai->StopMoving();motion.Clear(false,true);motion.MoveIdle();}
        if(goal.valid && scatter::Distance(Position(bot),goal.point)>0.75f)
        {
            if(goal.spell)
            {
                uint32 spell=goal.spell;
                if(Safe(goal.path,s->hazards,bot->GetCombatReach()) && Cast(ai,spell,boss))
                {
                    member->skill=spell;
                    sLog.outString("[GRUUL-RETURN-SKILL] inst=%u guid=%u spell=%u",bot->GetInstanceId(),bot->GetGUIDLow(),spell);
                }
                else goal.valid=false;
                return true;
            }
            bool same=!bot->movespline->Finalized()
                && (bot->movespline->FinalDestination()-G3D::Vector3(goal.point.x,goal.point.y,goal.point.z)).length()<0.75f;
            if(!same && (!bot->IsNonMeleeSpellCasted(false) || s->scatter))
            {
                if(s->scatter)bot->InterruptNonMeleeSpells(false);
                // Revalidate the stored route from the current point when launching.
                if(scatter::Distance(Position(bot),{goal.path.front().x,goal.path.front().y,goal.path.front().z})>1
                    || !Safe(goal.path,s->hazards,bot->GetCombatReach()))
                {goal.valid=false;ai->StopMoving();motion.Clear(false,true);motion.MoveIdle();return s->scatter;}
                motion.Clear(false,true);motion.MoveIdle();
                Movement::MoveSplineInit move(*bot);move.MovebyPath(goal.path,Movement::PathOrigin::Navmesh,true);move.SetWalk(false);
                if(move.Launch())motion.AdoptBotSpline();
            }
        }
        else if(!bot->IsMoving())motion.HoldBotPosition(owner);
        if(s->scatter)
        {
            bot->AttackStop();
            // Use the existing native emergency/instant executor without giving
            // ordinary chase/formation actions ownership of the survival window.
            (void)dpsfsm::TickEmergencyInstants(ai);
            return true;
        }
        return SupportThreat(ai,*s,boss);
    }
}
