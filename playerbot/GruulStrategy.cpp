#include "playerbot/playerbot.h"
#include "playerbot/GruulStrategy.h"
#include "playerbot/GruulScatter.h"
#include "playerbot/GruulFormation.h"
#include "playerbot/EncounterReadyPlan.h"
#include "playerbot/EncounterGroupRuntime.h"
#include "playerbot/EncounterPositioning.h"
#include "playerbot/BotMovement.h"
#include "playerbot/HazardModel.h"
#include "playerbot/BotHazardPath.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/PullbackSafety.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/strategy/actions/PullActions.h"
#include "playerbot/strategy/generic/PullStrategy.h"
#include "playerbot/ServerFacade.h"
#include "Combat/HostileRefManager.h"
#include "Combat/ThreatManager.h"
#include "Entities/DynamicObject.h"
#include "Entities/GameObject.h"
#include "Groups/Group.h"
#include "Maps/Map.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/ScriptDevAI/scripts/outland/gruuls_lair/gruuls_lair.h"
#include "MotionGenerators/PathFinder.h"
#include "Movement/MoveSpline.h"
#include "Movement/MoveSplineInit.h"
#include "Spells/SpellAuras.h"
#include "Spells/SpellMgr.h"
#include "Util/Timer.h"
#include <chrono>
#include <array>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <tuple>

namespace ai::gruul
{
    namespace
    {
        using Point=scatter::Point;
        using Key=std::tuple<uint32,uint32>; // instance, raid
        struct Goal { Point point;Movement::PointsArray path;bool valid=false;uint32 spell=0;bool repair=false; };
        struct Member
        {
            encountergroup::ReadyMember role;
            Goal goal;
            scatter::Budget budget;
            unsigned stack=99;
            float speed=-1;
            uint32 skill=0;
            bool returnChargePending=false,knockbackSeen=false;
            uint32 carryAt=0,carryLogAt=0;
            uint32 meleeTryAt=0;
            uint32 jumpTryAt=0;
            bool navigationFailed=false,jumpFailed=false;
            bool scatterMove=false;
            Point proposalPoint;
            bool proposalMade=false,proposalValid=false;
            unsigned scatterCandidate=0;
            Point scatterCandidateOrigin;
            uint32 routeRejectAt=0,proposalRetryAt=0,goalLogAt=0,recenterLogAt=0;
            uint64 routeRejects=0,proposalRetries=0,goalInvalids=0,prefixContinues=0;
            char const* routeRejectReason=nullptr;char const* proposalRetryReason=nullptr;char const* goalReason=nullptr;
            unsigned healthBand=0;
            Goal normalGoal;
            Point normalPlanPoint;
            bool normalPlanned=false;
            unsigned requestedSector=5,sector=0,seatRank=0,seatCount=0,normalCandidate=0;
            bool inner=false,normalActive=false,normalArrived=false;
            uint32 normalRetryAt=0,normalCheckAt=0;
        };
        struct HumanSample { Point point;unsigned healthBand; };
        struct State
        {
            ObjectGuid boss;
            encountergroup::ReadyDuties duties;
            std::vector<Member> members;
            std::map<unsigned,HumanSample> humans;
            Point center;
            bool stageEntrance=false;
            // [统一危险模型] 与莫加尔一致：来源/半径/判定都走 hazard::，不再自建 Circle。
            std::vector<hazard::Hazard> hazards;
            std::uint64_t generation=0;
            uint32 updated=0,logAt=0,phaseAt=0,combatAt=0,silenceAt=0,coeffAt=0,hazardsAt=0;
            std::array<float,625> coeffs{};
            std::array<unsigned,25> coeffGuids{};
            unsigned coeffCount=0;
            bool coeffValid=false;
            uint32 normalPathAt=0,auditAt=0,normalLayoutTryAt=0;
            bool normalLayoutReady=false;
            std::vector<formation::LayoutMember> failedLayout;
            uint32 layoutGroundFailedAt=0;
            formation::RouteSearchBudget normalSearchBudget;
            unsigned cursor=0,repairsLeft=4,repairCandidates=0,normalCursor=0;
            unsigned mainTank=0,offTank=0;
            bool jointMade=false;
            bool repairPending=true;
            bool scatter=false,resolved=false,started=false,invalid=false,initialPositioned=false;
            std::map<unsigned,unsigned> charges;
            uint64 batches=0,geometry=0,paths=0,los=0,micros=0,maxMicros=0,denied=0;
            unsigned normalSearches=0,normalDeferred=0,layoutSearches=0,layoutCached=0;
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
        void TraceMemberRoute(State& state,Player* bot,char const* stage,char const* reason,
            Point const* goal=nullptr,float budget=-1.0f)
        {
            if(!bot)return;
            Member* member=nullptr;
            for(auto& item:state.members)
                if(item.role.member.guid==bot->GetGUIDLow()){member=&item;break;}
            if(!member)return;
            uint32 now=WorldTimer::getMSTime();
            uint32* last=nullptr;char const** lastReason=nullptr;
            if(std::strcmp(stage,"route-reject")==0)
            {++member->routeRejects;last=&member->routeRejectAt;lastReason=&member->routeRejectReason;}
            else if(std::strcmp(stage,"proposal-retry")==0)
            {++member->proposalRetries;last=&member->proposalRetryAt;lastReason=&member->proposalRetryReason;}
            else
            {
                if(std::strcmp(stage,"continue-prefix")==0)++member->prefixContinues;
                else ++member->goalInvalids;
                last=&member->goalLogAt;lastReason=&member->goalReason;
            }
            bool const changed=!*lastReason || std::strcmp(*lastReason,reason)!=0;
            *lastReason=reason;
            if(changed || !*last || now-*last>=1000)
            {
                *last=now;
                if(goal)
                    sLog.outString("[GRUUL-ROUTE] inst=%u member=%u scatter=%u stage=%s reason=%s from=%.3f,%.3f,%.3f goal=%.3f,%.3f,%.3f budget=%.3f",
                        bot->GetInstanceId(),bot->GetGUIDLow(),unsigned(state.scatter),stage,reason,
                        bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ(),goal->x,goal->y,goal->z,budget);
                else
                    sLog.outString("[GRUUL-ROUTE] inst=%u member=%u scatter=%u stage=%s reason=%s from=%.3f,%.3f,%.3f",
                        bot->GetInstanceId(),bot->GetGUIDLow(),unsigned(state.scatter),stage,reason,
                        bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ());
            }
        }
        bool Eligible(Player* p)
        {return p && p->IsInWorld() && !p->IsBeingTeleported() && p->GetMapId()==565 && p->GetGroup();}
        Key Scope(Player* p){return {p->GetInstanceId(),p->GetGroup()->GetId()};}
        Player* Resolve(Player* p,unsigned guid)
        {
            Player* member=p->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,guid));
            return Eligible(member) && member->IsInMap(p) && member->GetGroup()==p->GetGroup()?member:nullptr;
        }
        bool InProgress(InstanceData const* instance)
        {return instance && instance->GetData(TYPE_GRUUL_EVENT)==IN_PROGRESS;}
        GameObject const* EntranceGate(Player* scope)
        {
            auto const* instance=dynamic_cast<instance_gruuls_lair const*>(scope->GetMap()->GetInstanceData());
            return instance?instance->GetSingleGameObjectFromStorage(GO_PORT_GRONN_2,true):nullptr;
        }
        GameObject const* ClosedGate(Player* scope)
        {
            if(!InProgress(scope->GetMap()->GetInstanceData()))return nullptr;
            GameObject const* gate=EntranceGate(scope);
            return gate && gate->GetGoState()==GO_STATE_READY?gate:nullptr;
        }
        bool OutsideGate(Player const* player,GameObject const* gate)
        {
            // Portcullis 184662 spans the Y axis. Gruul's room is on its higher-X side.
            return gate && player->GetPositionX()<gate->GetPositionX();
        }
        bool ClearOfGate(Player const* player,GameObject const* gate)
        {
            return player->GetPositionX()>=gate->GetPositionX()+5.0f;
        }
        bool RaidInside(Player* scope,GameObject const* gate)
        {
            if(!gate || gate->GetGoState()!=GO_STATE_ACTIVE)return false;
            for(auto const& slot:scope->GetGroup()->GetMemberSlots())
            {
                Player* player=Resolve(scope,slot.guid.GetCounter());
                if(!player || (!player->IsGameMaster() && (!player->IsAlive() || !ClearOfGate(player,gate))))return false;
            }
            return true;
        }
        Player* ResolveInRoom(Player* scope,unsigned guid,GameObject const* gate)
        {
            Player* member=Resolve(scope,guid);
            return member && !OutsideGate(member,gate)?member:nullptr;
        }
        Point Position(Unit* u){return {u->GetPositionX(),u->GetPositionY(),u->GetPositionZ()};}
        State* Find(Player* p)
        {
            if(!Eligible(p))return nullptr;
            auto it=states.find(Scope(p));
            if(it==states.end() || it->second.invalid || !it->second.duties.plan.membership.count(p->GetGUIDLow()))return nullptr;
            return &it->second;
        }
        bool BindCenter(Unit* boss,Point& center,State* previous)
        {
            center=Position(boss);
            if(partypos::TerrainOK(boss->GetMap(),center.z,center.x,center.y,center.z))return true;
            if(previous)previous->invalid=true;
            return false;
        }
        Player* Main(Player* scope,State const& state)
        {
            GameObject const* gate=ClosedGate(scope);
            // An explicit raid MT keeps the agreed duty across temporary aggro
            // changes. A dead/absent MT releases it to the existing live tank pool.
            if(Player* tank=ResolveInRoom(scope,state.duties.manualMainTank,gate);tank && tank->IsAlive())return tank;
            // Without an explicit MT, preserve the native holder preference.
            if(Creature* boss=scope->GetMap()->GetCreature(state.boss);boss && boss->IsAlive())
                if(Unit* victim=boss->GetVictim();victim && victim->IsAlive())
                    for(unsigned guid:state.duties.gruulTanks)
                        if(Player* tank=ResolveInRoom(scope,guid,gate);tank==victim)return tank;
            for(unsigned slot:{0u,1u,2u})
                if(Player* p=ResolveInRoom(scope,state.duties.gruulTanks[slot],gate);p && p->IsAlive())return p;
            return nullptr;
        }
        Player* Off(Player* scope,State const& state,Player* main)
        {
            GameObject const* gate=ClosedGate(scope);
            for(unsigned slot:{0u,1u,2u})
                if(Player* p=ResolveInRoom(scope,state.duties.gruulTanks[slot],gate);p && p!=main && p->IsAlive())return p;
            return nullptr;
        }
        bool ManualOpening(Player* bot,Unit* boss)
        {
            PullStrategy* pull=bot && bot->GetPlayerbotAI()?PullStrategy::Get(bot->GetPlayerbotAI()):nullptr;
            return pull && pull->GetTarget()==boss && pull->HasPendingManualPull();
        }
        bool EntrancePathSafe(Player* bot,Creature* boss,Movement::PointsArray const& path)
        {
            pullback::Point const center{boss->GetPositionX(),boss->GetPositionY(),boss->GetPositionZ()};
            float const radius=boss->GetAttackDistance(bot)+2.0f;
            for(size_t i=1;i<path.size();++i)
            {
                auto const& a=path[i-1];
                auto const& b=path[i];
                if(pullback::SegmentDistance(center,{a.x,a.y,a.z},{b.x,b.y,b.z})<=radius)return false;
            }
            return true;
        }
        void StageEntrance(PlayerbotAI* ai,State& state,Creature* boss)
        {
            Player* bot=ai->GetBot();
            if(bot->IsInCombat())return;
            GameObject const* gate=EntranceGate(bot);
            if(ManualOpening(Main(bot,state),boss) && RaidInside(bot,gate))
            {
                state.stageEntrance=false;
                botmove::StopOwned(bot,MovementOwner::BossMechanic);
                return;
            }
            if(!gate || gate->GetGoState()!=GO_STATE_ACTIVE || ClearOfGate(bot,gate))
            {
                botmove::Hold(bot,MovementOwner::BossMechanic);
                return;
            }
            MotionMaster& motion=*bot->GetMotionMaster();
            MotionMaster::MovementScope owner(motion,MovementOwner::BossMechanic);
            if(!motion.ReserveBotMovement(MovementOwner::BossMechanic) || !ai->CanMove())return;
            // Walk to the entry terrace using the native route, staying beyond
            // Gruul's detection radius on every leg of that route.
            spread::Point const entrance{178.031f,373.566f,0.628656f};
            if(!encounterposition::MoveToPoint(bot,entrance,
                [bot,boss](Movement::PointsArray const& path){return EntrancePathSafe(bot,boss,path);}))
                botmove::Hold(bot,MovementOwner::BossMechanic);
        }
        void FinishOpening(PlayerbotAI* ai,Unit* boss)
        {
            PullStrategy* pull=PullStrategy::Get(ai);
            if(!boss || !boss->IsInCombat() || !pull || pull->GetTarget()!=boss)return;
            // The bound encounter now owns the carry destination. Retire the
            // ranged opener's return through its public cleanup path so its old
            // rally point cannot hold every DPS until the 30-second timeout.
            PullEndAction finish(ai);Event event("Gruul combat positioning");
            finish.Execute(event);
        }
        void AssignNormalSectors(Player* scope,State& s)
        {
            Player* main=Main(scope,s);Player* off=Off(scope,s,main);
            std::vector<formation::Seat> seats;
            for(auto const& m:s.members)
            {
                formation::Seat seat;seat.guid=m.role.member.guid;seat.subgroup=m.role.subgroup;
                seat.inner=m.inner;seat.healer=m.role.member.healer;seat.requestedSector=m.requestedSector;seats.push_back(seat);
            }
            // Native aggro may exchange the two bear duties after ready check.
            // Move the GUIDs between their occupied inner sectors as a pair so
            // the new carry owner and the complete board share the -7 yd seat.
            auto anchor=[&](Player* actor,unsigned sector)
            {
                if(!actor)return;
                auto actorSeat=std::find_if(seats.begin(),seats.end(),[&](auto const& seat){return seat.guid==actor->GetGUIDLow();});
                auto oldSeat=std::find_if(seats.begin(),seats.end(),[&](auto const& seat){return seat.inner && seat.requestedSector==sector;});
                if(actorSeat!=seats.end() && oldSeat!=seats.end())std::swap(actorSeat->requestedSector,oldSeat->requestedSector);
            };
            anchor(main,formation::MainSector);anchor(off,formation::OffSector);
            for(auto const& seat:formation::Assign(seats,main?main->GetGUIDLow():0,off?off->GetGUIDLow():0))
                for(auto& m:s.members)if(m.role.member.guid==seat.guid)
                {
                    if(m.sector!=seat.sector || m.seatRank!=seat.rank || m.seatCount!=seat.count)
                    {
                        s.normalLayoutReady=false;s.normalLayoutTryAt=0;
                        for(auto& other:s.members)other.normalPlanned=false;
                        m.normalGoal.valid=m.normalActive=m.normalArrived=false;m.normalRetryAt=0;m.normalCandidate=0;
                        if(Player* p=Resolve(scope,seat.guid))botmove::StopOwned(p,MovementOwner::Seat);
                    }
                    m.sector=seat.sector;m.seatRank=seat.rank;m.seatCount=seat.count;break;
                }
        }
        void RefreshTankRoles(Player* scope,State& state)
        {
            Player* main=Main(scope,state);Player* off=Off(scope,state,main);
            unsigned mainGuid=main?main->GetGUIDLow():0,offGuid=off?off->GetGUIDLow():0;
            if(state.mainTank==mainGuid && state.offTank==offGuid)return;
            if(state.mainTank!=mainGuid && !state.scatter)
                if(Player* previous=Resolve(scope,state.mainTank))
                {
                    tankcarry::Stop(previous,ai::combatmovement::StateOf(previous).bossCarry,MovementOwner::BossMechanic);
                    botmove::StopOwned(previous,MovementOwner::BossMechanic);
                }
            sLog.outString("[GRUUL-TANK] inst=%u raid=%u main=%u off=%u previous=%u",
                scope->GetInstanceId(),scope->GetGroup()->GetId(),mainGuid,offGuid,state.mainTank);
            state.mainTank=mainGuid;state.offTank=offGuid;
            AssignNormalSectors(scope,state);
        }
        bool Controlled(Player* p)
        {
            return !p->IsAlive() || p->hasUnitState(UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL|UNIT_STAT_ROOT|UNIT_STAT_PROPELLED)
                || p->GetMotionMaster()->GetCurrentMovementGeneratorType()==EFFECT_MOTION_TYPE
                || p->movespline->IsFalling() || p->m_movementInfo.HasMovementFlag(MovementFlags(MOVEFLAG_FALLING|MOVEFLAG_FALLINGFAR));
        }
        bool InHazard(Player* p,State const& s)
        {
            for(auto const& h:s.hazards)
                if(hazard::HazardBlocks(p,h,p->GetPositionX(),p->GetPositionY(),p->GetPositionZ()))return true;
            return false;
        }
        // Shared tactical admission checks the destination of the native route.
        bool Safe(Player* bot,Movement::PointsArray const& path,std::vector<hazard::Hazard> const& hazards)
        {return botmove::HazardPathSafe(bot,hazards,path);}
        bool AssignedTank(Player* bot,State const& s)
        {return std::find(s.duties.gruulTanks.begin(),s.duties.gruulTanks.end(),bot->GetGUIDLow())!=s.duties.gruulTanks.end();}
        bool TankMeleePath(Player* bot,State const& s,Movement::PointsArray const& path)
        {
            if(!AssignedTank(bot,s))return true;
            Creature* boss=bot->GetMap()->GetCreature(s.boss);
            if(!boss || path.empty())return false;
            float const reach=std::max(0.0f,bot->GetCombinedCombatReach(boss,true)-0.5f);
            float const limit=std::max(reach,scatter::Distance(Position(bot),Position(boss)));
            auto const& end=path.back();
            float const distance=scatter::Distance({end.x,end.y,end.z},Position(boss));
            return std::isfinite(distance) && distance<=limit+0.05f;
        }
        bool RecoverTankMelee(PlayerbotAI* ai,Creature* boss,State& s,Member& m,uint32 now)
        {
            Player* bot=ai->GetBot();
            if(!AssignedTank(bot,s) || bot->CanReachWithMeleeAttack(boss))return false;
            // Landing outside melee is recovery, before either formation or
            // Shatter spacing. Native charge has already had its first chance.
            if(m.meleeTryAt && now-m.meleeTryAt<500)return true;
            m.meleeTryAt=now?now:1;
            botmove::StopOwned(bot,MovementOwner::Seat);
            auto& motion=*bot->GetMotionMaster();
            MotionMaster::MovementScope owner(motion,MovementOwner::BossMechanic);
            if(!motion.CanChangeMovement())return true;
            PathFinder finder(bot,true);
            if(!finder.calculate(boss->GetPositionX(),boss->GetPositionY(),boss->GetPositionZ())
                || !finder.IsPathExecutable() || !finder.IsPathComplete())
            {m.navigationFailed=true;return true;}
            auto path=finder.getPath();
            float const reach=bot->GetCombinedCombatReach(boss,true)*0.8f;
            for(size_t i=1;i<path.size();++i)
                if(scatter::Distance({path[i].x,path[i].y,path[i].z},Position(boss))<reach)
                {path.resize(i+1);break;}
            if(path.size()<2 || !botmove::RouteAroundHazards(bot,s.hazards,path)
                || !TankMeleePath(bot,s,path))return true;
            m.navigationFailed=false;
            botmove::PathOptions options;
            options.admits=[&](Movement::PointsArray const& p){return TankMeleePath(bot,s,p) && Safe(bot,p,s.hazards);};
            botmove::MoveAlongPath(bot,path,options);
            return true;
        }
        bool RecoverNavigation(PlayerbotAI* ai,Creature* boss,State& s,Member& member,uint32 now)
        {
            if(!member.navigationFailed)return false;
            Player* bot=ai->GetBot();
            if(ai->IsJumping())return true;
            if(!bot->movespline->Finalized())return false;
            if(member.jumpFailed && member.jumpTryAt && now-member.jumpTryAt<1000)return false;
            MotionMaster::MovementScope owner(*bot->GetMotionMaster(),MovementOwner::Escape);
            ProbeFrame();if(pathCount>=4)return false;
            ++pathCount;++s.paths;
            PathFinder finder(bot,true);
            if(finder.calculate(boss->GetPositionX(),boss->GetPositionY(),boss->GetPositionZ(),false)
                && finder.IsPathExecutable() && finder.IsPathComplete())
            {member.navigationFailed=member.jumpFailed=false;return false;}
            member.jumpTryAt=now?now:1;
            G3D::Vector3 const start(bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ());
            // Reuse the ordinary bot jump. A landing may still be off mesh:
            // retry ground navigation at every landing, otherwise jump toward
            // the Boss again. Native jump failure alone is rate limited.
            bool const jumped=botmove::JumpTo(bot,boss->GetPositionX(),boss->GetPositionY(),boss->GetPositionZ(),false,
                [&](WorldPosition const& landing,std::vector<WorldPosition> const& arc)
                {
                    Movement::PointsArray path{start};
                    for(auto const& point:arc)path.emplace_back(point.getX(),point.getY(),point.getZ());
                    path.emplace_back(landing.getX(),landing.getY(),landing.getZ());
                    return Safe(bot,path,s.hazards) && TankMeleePath(bot,s,path);
                });
            member.jumpFailed=!jumped;
            if(jumped)
            {
                member.goal.valid=member.normalGoal.valid=member.normalActive=member.normalArrived=false;
                member.proposalMade=member.proposalValid=false;
                sLog.outString("[GRUUL-RECOVERY-JUMP] guid=%u from=%.3f,%.3f,%.3f boss=%.3f,%.3f,%.3f",
                    bot->GetGUIDLow(),start.x,start.y,start.z,boss->GetPositionX(),boss->GetPositionY(),boss->GetPositionZ());
            }
            return jumped;
        }
        bool SafeNativePrefix(Player* bot,State const& state,Movement::PointsArray* remaining=nullptr)
        {
            if(Controlled(bot) || bot->movespline->Finalized() || !bot->movespline->HasNavmeshPath()
                || !bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::BossMechanic))return false;
            auto const& spline=bot->movespline->_Spline();
            Movement::PointsArray suffix{bot->movespline->ComputePosition()};
            for(int32 i=bot->movespline->GetRawPathIndex()+1;i<=spline.last();++i)
                suffix.push_back(spline.getPoint(i));
            if(suffix.size()<2 || !Safe(bot,suffix,state.hazards) || !TankMeleePath(bot,state,suffix))return false;
            if(remaining)*remaining=std::move(suffix);
            return true;
        }
        bool ContinueNativePrefix(Player* bot,State& state,char const* reason)
        {
            if(SafeNativePrefix(bot,state))
            {TraceMemberRoute(state,bot,"continue-prefix",reason);return true;}
            if(Controlled(bot) || bot->movespline->Finalized() || !bot->movespline->HasNavmeshPath()
                || !bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::BossMechanic))return false;
            // A new cave-in may invalidate only a later segment. Keep the
            // collision-checked native prefix up to its first unsafe segment.
            auto const& spline=bot->movespline->_Spline();
            Movement::PointsArray prefix{bot->movespline->ComputePosition()},accepted;
            for(int32 i=bot->movespline->GetRawPathIndex()+1;i<=spline.last();++i)
            {
                auto const begin=prefix.back(),end=spline.getPoint(i);
                prefix.push_back(end);
                if(Safe(bot,prefix,state.hazards)){accepted=prefix;continue;}
                // While starting inside a cave-in, Safe only accepts a path
                // once it has actually exited; keep checking that native exit.
                if(accepted.empty())
                {
                    Movement::PointsArray stationary{prefix.front(),prefix.front()};
                    if(!Safe(bot,stationary,state.hazards))continue;
                }
                prefix.pop_back();float lo=0,hi=1;
                for(unsigned n=0;n<8;++n)
                {
                    float mid=(lo+hi)*0.5f;auto candidate=prefix;
                    candidate.push_back(begin+(end-begin)*mid);
                    if(Safe(bot,candidate,state.hazards))lo=mid;else hi=mid;
                }
                // Stop short of the unsafe boundary, never on/in the cave-in.
                float const length=(end-begin).length();
                lo=std::max(0.0f,lo-(length>0?0.05f/length:0.0f));
                prefix.push_back(begin+(end-begin)*lo);
                if(Safe(bot,prefix,state.hazards))accepted=std::move(prefix);
                break;
            }
            float length=0;for(size_t i=1;i<accepted.size();++i)length+=(accepted[i]-accepted[i-1]).length();
            if(length<=0.1f || !TankMeleePath(bot,state,accepted))return false;
            botmove::PathOptions options;
            options.complete=false;
            options.admits=[bot,&state](Movement::PointsArray const& path){return Safe(bot,path,state.hazards) && TankMeleePath(bot,state,path);};
            if(!botmove::MoveAlongPath(bot,accepted,options))return false;
            TraceMemberRoute(state,bot,"continue-prefix","trim-before-new-hazard");return true;
        }
        bool Route(Player* bot,Point& point,State& state,float maxLength,Goal& goal,bool shortStep=false,bool repair=false)
        {
            if(!ai::movementplanning::Frame::Allowed())return false;
            ProbeFrame();
            auto reject=[&](char const* reason)
            {
                if(std::strcmp(reason,"no-path")==0)
                    for(auto& member:state.members)if(member.role.member.guid==bot->GetGUIDLow())member.navigationFailed=true;
                TraceMemberRoute(state,bot,"route-reject",reason,&point,maxLength);
                return false;
            };
            if(repair && !state.repairsLeft)return reject("repair-budget");
            if(repair && state.repairCandidates>=state.repairsLeft)return reject("repair-batch-reserved");
            if(pathCount>=4){++state.denied;return reject("probe-budget");}
            ++pathCount;++state.paths;
            if(!MaNGOS::IsValidMapCoord(point.x,point.y,point.z))return reject("coordinate");
            float z=bot->GetMap()->GetHeight(point.x,point.y,point.z,true);
            if(!std::isfinite(z) || z<=INVALID_HEIGHT || (!shortStep && std::fabs(z-point.z)>5))return reject("height");
            point.z=z;PathFinder finder(bot,true);
            if(!finder.calculate(G3D::Vector3(bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ()),
                G3D::Vector3(point.x,point.y,point.z),false) || !finder.IsPathExecutable())return reject("no-path");
            if(!shortStep && !finder.IsPathComplete())return reject("incomplete");
            auto path=finder.getPath();
            if(path.size()<2 || (!shortStep && (path.back()-G3D::Vector3(point.x,point.y,point.z)).length()>0.75f))return reject("endpoint");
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
            // Judge only the executable native prefix that will actually be
            // walked. The projected endpoint is rescored by the scatter plan.
            auto const query=[&](G3D::Vector3 const& start,G3D::Vector3 const& end,Movement::PointsArray& leg)
            {
                if(pathCount>=4){++state.denied;return false;}
                ++pathCount;++state.paths;
                PathFinder detour(bot,true);
                if(!detour.calculate(start,end,false) || !detour.IsPathExecutable() || !detour.IsPathComplete())return false;
                leg=detour.getPath();return true;
            };
            if(!botmove::RouteAroundHazards(bot,state.hazards,path,false,query))return reject("hazard");
            if(!TankMeleePath(bot,state,path))return reject("tank-melee-range");
            length=0;for(size_t i=1;i<path.size();++i)length+=(path[i]-path[i-1]).length();
            if(length>maxLength+0.001f)return reject("detour-distance-budget");
            goal={point,path,true};goal.repair=repair;
            for(auto& member:state.members)if(member.role.member.guid==bot->GetGUIDLow())member.navigationFailed=false;
            if(repair)++state.repairCandidates;
            // The budget pays when Solve commits this candidate, not for a
            // rejected probe or a safe candidate rejected by the joint score.
            return true;
        }
        bool AcquiringMain(Player* bot,Creature* boss,State const& s)
        {
            Player* main=Main(bot,s);
            if(bot!=main)return false;
            auto const& carry=ai::combatmovement::StateOf(bot).bossCarry;
            // A live carry may open a melee gap. Once paused for actual threat,
            // allow normal approach again instead of waiting out of skill range.
            return boss->GetVictim()!=bot || (!bot->CanReachWithMeleeAttack(boss) && !carry.spline);
        }
        void DriveMain(PlayerbotAI* ai,Creature* boss,State& s,Member& member)
        {
            Player* bot=ai->GetBot();member.goal.valid=false;
            Player* main=Main(bot,s);
            if(bot!=main || AcquiringMain(bot,boss,s))
            {
                tankcarry::Stop(bot,ai::combatmovement::StateOf(bot).bossCarry,MovementOwner::BossMechanic);
                botmove::StopOwned(bot,MovementOwner::BossMechanic);
                return;
            }
            // Boss 被带离开怪中心后，由当前持怪坦克带回 center-7；中心本身不改。
            float const offset=std::hypot(boss->GetPositionX()-s.center.x,boss->GetPositionY()-s.center.y);
            uint32 const now=WorldTimer::getMSTime();
            if(offset>5.0f && (!member.recenterLogAt || now-member.recenterLogAt>=2000))
            {
                member.recenterLogAt=now?now:1;
                sLog.outString("[GRUUL-RECENTER] inst=%u tank=%u offset=%.2f boss=%.3f,%.3f,%.3f center=%.3f,%.3f,%.3f",
                    bot->GetInstanceId(),bot->GetGUIDLow(),offset,boss->GetPositionX(),boss->GetPositionY(),boss->GetPositionZ(),
                    s.center.x,s.center.y,s.center.z);
            }
            encounterposition::FixedBossPoint point;
            point.boss=boss;point.center={s.center.x,s.center.y,s.center.z};
            point.seat={s.center.x-7,s.center.y,s.center.z};
            point.tolerance=4.0f;point.arrivalTolerance=2.0f;
            // The shared driver keeps carrying while the Boss targets this
            // tank; DPS admission owns the numeric threat margin.
            point.requireThreatLead=false;point.steerHazards=true;
            if(encounterposition::DriveBossToPoint(ai,bot,point,MovementOwner::BossMechanic,member.carryAt,member.carryLogAt))
                s.initialPositioned=true;
        }
        void Hazards(PlayerbotAI* ai,State& state)
        {
            uint32 const now=WorldTimer::getMSTime();
            // 50ms 的 Solve 不需要每帧重扫危险；150ms 足够覆盖落石预警。
            if(state.hazardsAt && now-state.hazardsAt<150)return;
            state.hazardsAt=now?now:1;
            auto previous=state.hazards;
            state.hazards.clear();
            Player* bot=ai?ai->GetBot():nullptr;
            if(!bot||!bot->IsInWorld())return;
            // [统一危险模型] 地面/读条/自光环/脚本点/敌方增益地面/点名光环统一取；
            // 36240（Ground Slam 落石）即使暂时没覆盖队友也保留整圈，保持原绕行语义。
            std::list<hazard::Hazard> list;
            hazard::BuildHazards(bot,list,
                hazard::KindBit(hazard::HazardKind::GroundAoe)
                |hazard::KindBit(hazard::HazardKind::SelfAuraAoe)
                |hazard::KindBit(hazard::HazardKind::CastAoe)
                |hazard::KindBit(hazard::HazardKind::ScriptPoint)
                |hazard::KindBit(hazard::HazardKind::EnemyBuffGround)
                |hazard::KindBit(hazard::HazardKind::PlayerAura));
            auto* value=ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid>>("nearest dynamic objects no los");
            if(value)for(ObjectGuid guid:value->Get())
                if(DynamicObject* d=bot->GetMap()->GetDynamicObject(guid);
                    d && d->GetSpellId()==36240 && d->GetDuration()>0)
                {
                    hazard::Hazard zone;
                    zone.kind=hazard::HazardKind::GroundAoe;
                    zone.spell=36240;
                    zone.x=d->GetPositionX();zone.y=d->GetPositionY();zone.z=d->GetPositionZ();
                    zone.radius=d->GetRadius();
                    list.push_back(zone);
                }
            state.hazards.assign(list.begin(),list.end());
            if(previous.size()!=state.hazards.size()){state.repairPending=true;return;}
            for(size_t i=0;i<state.hazards.size();++i)
                if(std::hypot(previous[i].x-state.hazards[i].x,previous[i].y-state.hazards[i].y)>0.1f
                    ||previous[i].radius!=state.hazards[i].radius
                    ||previous[i].kind!=state.hazards[i].kind)
                {state.repairPending=true;break;}
        }
        void Report(State& s,Player* bot,char const* phase)
        {
            sLog.outString("[GRUUL-PLAN] inst=%u raid=%u phase=%s generation=%llu batches=%llu geometry=%llu paths=%llu los=%llu denied=%llu cpu_us=%llu max_us=%llu normal_searches=%u normal_deferred=%u layout_searches=%u layout_cached=%u",
                bot->GetInstanceId(),bot->GetGroup()->GetId(),phase,(unsigned long long)s.generation,
                (unsigned long long)s.batches,(unsigned long long)s.geometry,(unsigned long long)s.paths,
                (unsigned long long)s.los,(unsigned long long)s.denied,(unsigned long long)s.micros,(unsigned long long)s.maxMicros,
                s.normalSearches,s.normalDeferred,s.layoutSearches,s.layoutCached);
        }
        Point NormalPoint(Player* p,Member const& member,Creature* boss,State const& s);
        bool NormalArrived(Player* bot,Member const& member,State const& s)
        {
            return member.normalGoal.valid && scatter::Distance(Position(bot),member.normalGoal.point)<=formation::ArrivalTolerance;
        }
        bool NormalSectorAllowed(Point point,State const& s,Creature* boss,Member const& member)
        {
            Point const base=member.inner&&boss?Position(boss):s.center;
            return formation::SectorAt(std::atan2(point.y-base.y,point.x-base.x))==member.sector;
        }
        float HurtfulClearance(Player* p,Creature* boss)
        {
            // Hurtful Strike uses the boss's native horizontal melee reach,
            // including movement leeway. Keep arrival error outside that reach.
            return boss->GetCombinedCombatReach(p,true,MELEE_LEEWAY)+formation::ArrivalTolerance;
        }
        std::vector<hazard::Hazard> NormalHazards(Player* p,Creature* boss,State const& s,Member const& member)
        {
            auto zones=s.hazards;
            if(!member.inner)
            {
                hazard::Hazard zone;
                zone.kind=hazard::HazardKind::ScriptPoint;
                zone.x=boss->GetPositionX();zone.y=boss->GetPositionY();zone.z=boss->GetPositionZ();
                zone.radius=HurtfulClearance(p,boss)-hazard::HAZARD_MARGIN;
                zones.push_back(zone);
            }
            return zones;
        }
        bool NormalRangeAllowed(Player* p,Point const& point,Creature* boss,Member const& member,Point const* expectedBoss=nullptr)
        {
            if(!boss)return false;
            Point const reference=expectedBoss?*expectedBoss:Position(boss);
            float const distance=scatter::Distance(point,reference);
            if(member.inner)return distance+0.5f<p->GetCombinedCombatReach(boss,true);
            if(std::hypot(point.x-boss->GetPositionX(),point.y-boss->GetPositionY())<=HurtfulClearance(p,boss))return false;
            if(std::hypot(point.x-reference.x,point.y-reference.y)<=HurtfulClearance(p,boss))return false;
            if(member.role.member.healer)return true;
            if(distance+0.5f>=partypos::UsableCombatCenterRange(p,boss,partypos::RoleOf(p,boss)))return false;
            return p->getClass()!=CLASS_HUNTER || distance-0.5f>=partypos::HunterMinimumShotCenterRange(p,boss);
        }
        void AuditState(State& s,Player* scope,Creature* boss,uint32 now)
        {
            if(!std::getenv("BOT_KARA_AUDIT") || (s.auditAt && now-s.auditAt<1000))return;
            s.auditAt=now?now:1;
            auto const wall=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
            sLog.outString("[GRUUL-STATE] inst=%u raid=%u now=%u wall_ms=%llu combat_ms=%u scatter=%u boss=%.3f,%.3f,%.3f center=%.3f,%.3f,%.3f",
                scope->GetInstanceId(),scope->GetGroup()->GetId(),now,(unsigned long long)wall,now-s.combatAt,unsigned(s.scatter),
                boss->GetPositionX(),boss->GetPositionY(),boss->GetPositionZ(),s.center.x,s.center.y,s.center.z);
            std::vector<Point> living;
            for(auto const& m:s.members)if(Player* p=Resolve(scope,m.role.member.guid))
            {
                sLog.outString("[GRUUL-STATE-MEMBER] inst=%u raid=%u now=%u wall_ms=%llu combat_ms=%u scatter=%u guid=%u pos=%.3f,%.3f,%.3f hp=%.2f moving=%u sector=%u inner=%u active=%u arrived=%u",
                    scope->GetInstanceId(),scope->GetGroup()->GetId(),now,(unsigned long long)wall,now-s.combatAt,unsigned(s.scatter),p->GetGUIDLow(),
                    p->GetPositionX(),p->GetPositionY(),p->GetPositionZ(),p->GetHealthPercent(),unsigned(p->IsMoving()),
                    m.sector,unsigned(m.inner),unsigned(m.normalActive),unsigned(m.normalArrived && NormalArrived(p,m,s)));
                if(p->IsAlive())living.push_back(Position(p));
                sLog.outString("[GRUUL-HURTFUL-RANGE] wall_ms=%llu scatter=%u guid=%u alive=%u inner=%u distance_2d=%.3f clearance=%.3f native_melee=%u off=%u threat=%.1f",
                    (unsigned long long)wall,unsigned(s.scatter),p->GetGUIDLow(),unsigned(p->IsAlive()),unsigned(m.inner),
                    std::hypot(p->GetPositionX()-boss->GetPositionX(),p->GetPositionY()-boss->GetPositionY()),
                    HurtfulClearance(p,boss),unsigned(boss->CanReachWithMeleeAttack(p)),unsigned(p==Off(scope,s,Main(scope,s))),
                    boss->getThreatManager().getThreat(p));
            }
            float nearest=-1;unsigned closePairs=0;
            for(unsigned i=0;i<living.size();++i)for(unsigned j=i+1;j<living.size();++j)
            {
                float const distance=std::hypot(living[i].x-living[j].x,living[i].y-living[j].y);
                if(nearest<0 || distance<nearest)nearest=distance;
                if(distance<formation::MinimumSpacing)++closePairs;
            }
            sLog.outString("[GRUUL-SPACING] inst=%u raid=%u wall_ms=%llu scatter=%u alive=%u minimum_2d=%.3f required=%.3f close_pairs=%u",
                scope->GetInstanceId(),scope->GetGroup()->GetId(),(unsigned long long)wall,unsigned(s.scatter),
                unsigned(living.size()),nearest,formation::MinimumSpacing,closePairs);
        }
        float NormalRadius(Player* p,Member const& member,Creature* boss,State const& s,float angle)
        {
            uint8 const role=partypos::RoleOf(p,boss);
            float maximum=partypos::UsableCombatCenterRange(p,boss,role);
            if(member.role.member.healer)
            {
                maximum=std::min(maximum,dpsfsm::HealingTargetRange(p));
                auto duty=s.duties.gruulHealers.find(p->GetGUIDLow());
                if(duty!=s.duties.gruulHealers.end() && duty->second)
                    if(Player* primary=Resolve(p,duty->second);primary && primary->IsAlive())
                    {
                        float const range=std::min(partypos::UsableCombatRange(p,primary,partypos::ROLE_HEALER),dpsfsm::HealingTargetRange(p));
                        Point target=Position(primary);
                        for(auto const& other:s.members)if(other.role.member.guid==primary->GetGUIDLow() && !other.role.human)
                        {
                            if(other.normalGoal.valid)target=other.normalGoal.point;
                            else if(other.normalPlanned)target=NormalPoint(primary,other,boss,s);
                            break;
                        }
                        maximum=std::min(maximum,formation::PatientRadius(target.x-s.center.x,
                            target.y-s.center.y,target.z-s.center.z,angle,range));
                    }
            }
            float const radius=formation::Radius(member.inner,member.role.member.healer,maximum);
            return radius;
        }
        // 本组（近战内圈 / 远程外圈）全部槽位；近战槽位以 boss 位置为圆心。
        std::vector<Point> NormalSlots(Player* p,Creature* boss,State const& s,Member const& member)
        {
            std::vector<Point> out;
            bool const inner=member.inner;
            if(p==Off(p,s,Main(p,s)))return {NormalPoint(p,member,boss,s)};
            for(auto const& m:s.members)if(m.inner==inner && m.normalPlanned)
            {
                Point point=m.normalPlanPoint;
                if(inner && boss)
                {point.x+=boss->GetPositionX()-s.center.x;point.y+=boss->GetPositionY()-s.center.y;point.z+=boss->GetPositionZ()-s.center.z;}
                Point const* expectedBoss=!inner && !s.initialPositioned && !s.scatter?&s.center:nullptr;
                if(NormalRangeAllowed(p,point,boss,member,expectedBoss))out.push_back(point);
            }
            return out;
        }
        Point NormalPoint(Player* p,Member const& member,Creature* boss,State const& s)
        {
            if(boss && p==Off(p,s,Main(p,s)))return {boss->GetPositionX()+7,boss->GetPositionY(),boss->GetPositionZ()};
            // 近战阵型随 boss 实时位置平移；远程/治疗固定用开怪中心 s.center。
            Point const center=member.inner&&boss?Position(boss):s.center;
            if(member.normalPlanned)
            {
                if(!member.inner || !boss)return member.normalPlanPoint;
                return {center.x+(member.normalPlanPoint.x-s.center.x),
                        center.y+(member.normalPlanPoint.y-s.center.y),
                        center.z+(member.normalPlanPoint.z-s.center.z)};
            }
            float angle=formation::Angle(member.sector,member.seatRank,member.seatCount);
            float const radius=NormalRadius(p,member,boss,s,angle);
            return {center.x+radius*std::cos(angle),center.y+radius*std::sin(angle),center.z};
        }
        bool NormalCovered(Player* scope,Player* healer,Point seat,State const& s,Creature* boss,Member const& member)
        {
            auto duty=s.duties.gruulHealers.find(healer->GetGUIDLow());
            for(auto const& other:s.members)if(Player* patient=Resolve(scope,other.role.member.guid);patient && patient->IsAlive())
            {
                if(patient==healer)continue;
                bool const primary=duty!=s.duties.gruulHealers.end() && duty->second==patient->GetGUIDLow();
                if(!primary && other.sector!=member.sector)continue;
                Point target=other.role.human?Position(patient)
                    :other.normalGoal.valid?other.normalGoal.point:NormalPoint(patient,other,boss,s);
                float range=std::min(partypos::UsableCombatRange(healer,patient,partypos::ROLE_HEALER),dpsfsm::HealingTargetRange(healer));
                if(scatter::Distance(seat,target)+0.75f>=range
                    || !scope->GetMap()->IsInLineOfSight(seat.x,seat.y,seat.z+1.5f,target.x,target.y,target.z+1.5f,false))return false;
            }
            return true;
        }
        bool NormalEndpoint(Player* p,Point& point,State const& s,Creature* boss,Member const& member)
        {
            // 近战以 boss 实时位置为圆心；远程/治疗固定用开怪中心。
            Point const base=member.inner&&boss?Position(boss):s.center;
            // Start the fixed outer formation as soon as combat begins. The
            // opening destination need not already reach the travelling boss;
            // native spell admission still checks the actual target at cast time.
            Point const sight=boss && (member.inner || s.initialPositioned || s.scatter)?Position(boss):s.center;
            if(boss && p==Off(p,s,Main(p,s))
                && std::hypot(point.x-(sight.x+7),point.y-sight.y)>formation::ArrivalTolerance)return false;
            if(!partypos::TerrainOK(p->GetMap(),base.z,point.x,point.y,point.z)
                || !partypos::SafeFromHazards(p,point.x,point.y))return false;
            if(!NormalRangeAllowed(p,point,boss,member,&sight))return false;
            for(auto const& zone:s.hazards)
                if(hazard::HazardBlocks(p,zone,point.x,point.y,point.z))return false;
            if(!p->GetMap()->IsInLineOfSight(point.x,point.y,point.z+1.5f,
                sight.x,sight.y,sight.z+1.5f,false))return false;
            if(member.role.member.healer)return NormalCovered(p,p,point,s,boss,member);
            for(auto const& other:s.members)if(other.role.member.healer)
                if(Player* healer=Resolve(p,other.role.member.guid);healer && healer->IsAlive())
                {
                    Point const seat=other.normalGoal.valid?other.normalGoal.point:NormalPoint(healer,other,boss,s);
                    float range=std::min(partypos::UsableCombatRange(healer,p,partypos::ROLE_HEALER),dpsfsm::HealingTargetRange(healer));
                    if(scatter::Distance(point,seat)+0.75f<range
                        && p->GetMap()->IsInLineOfSight(point.x,point.y,point.z+1.5f,seat.x,seat.y,seat.z+1.5f,false))return true;
                }
            return false;
        }
        bool BuildNormalLayout(Player* scope,Creature* boss,State& s,uint32 now)
        {
            if(s.normalLayoutTryAt && now-s.normalLayoutTryAt<1000)return s.normalLayoutReady;
            s.normalLayoutTryAt=now?now:1;
            std::vector<formation::LayoutMember> roster;
            for(auto const& m:s.members)
            {
                Player* p=Resolve(scope,m.role.member.guid);if(!p)return false;
                uint8 const role=partypos::RoleOf(p,boss);
                float maximum=partypos::UsableCombatCenterRange(p,boss,role)-formation::ArrivalTolerance;
                if(m.role.member.healer)maximum=std::min(maximum,dpsfsm::HealingTargetRange(p)-formation::ArrivalTolerance);
                float minimum=0;
                if(!m.inner)minimum=HurtfulClearance(p,boss)+formation::ArrivalTolerance;
                if(p->getClass()==CLASS_HUNTER)minimum=std::max(minimum,
                    partypos::HunterMinimumShotCenterRange(p,boss)+formation::ArrivalTolerance);
                roster.push_back({m.role.member.guid,m.sector,m.inner,m.role.member.healer,minimum,maximum});
            }
            if(s.normalLayoutReady)
            {
                bool usable=true;
                for(size_t i=0;i<roster.size();++i)
                {
                    auto const& m=s.members[i];auto const& r=roster[i];
                    float const radius=std::hypot(m.normalPlanPoint.x-s.center.x,m.normalPlanPoint.y-s.center.y);
                    usable=usable && m.normalPlanned && radius>=r.minimum && radius<=r.maximum;
                }
                if(usable)return true;
                s.normalLayoutReady=false;
            }
            // A range-capacity failure is deterministic for this roster. Ground
            // can change with dynamic collision, so retry it at a lower cadence.
            if(roster==s.failedLayout && (!s.layoutGroundFailedAt || now-s.layoutGroundFailedAt<10000))
            {
                ++s.layoutCached;
                return false;
            }
            ++s.layoutSearches;
            auto const board=formation::Layout(roster);
            if(board.size()!=s.members.size())
            {
                s.failedLayout=std::move(roster);
                s.layoutGroundFailedAt=0;
                sLog.outString("[GRUUL-LAYOUT] inst=%u raid=%u phase=blocked reason=role-range-capacity members=%u planned=%u",
                    scope->GetInstanceId(),scope->GetGroup()->GetId(),unsigned(s.members.size()),unsigned(board.size()));
                return false;
            }
            std::vector<Point> ground;
            for(auto const& seat:board)
            {
                Point point{s.center.x+seat.x,s.center.y+seat.y,s.center.z};
                if(!partypos::TerrainOK(scope->GetMap(),s.center.z,point.x,point.y,point.z))
                {
                    s.failedLayout=std::move(roster);
                    s.layoutGroundFailedAt=now?now:1;
                    sLog.outString("[GRUUL-LAYOUT] inst=%u raid=%u phase=blocked reason=terrain guid=%u point=%.3f,%.3f,%.3f",
                        scope->GetInstanceId(),scope->GetGroup()->GetId(),seat.guid,point.x,point.y,point.z);
                    return false;
                }
                ground.push_back(point);
            }
            for(unsigned i=0;i<board.size();++i)for(auto& m:s.members)if(m.role.member.guid==board[i].guid)
            {m.normalPlanPoint=ground[i];m.normalPlanned=true;}
            s.normalLayoutReady=true;
            s.failedLayout.clear();
            s.layoutGroundFailedAt=0;
            float nearest=std::numeric_limits<float>::max();
            for(unsigned i=0;i<board.size();++i)for(unsigned j=i+1;j<board.size();++j)
                nearest=std::min(nearest,std::hypot(board[i].x-board[j].x,board[i].y-board[j].y));
            sLog.outString("[GRUUL-LAYOUT] inst=%u raid=%u phase=complete members=%u minimum_2d=%.3f required=%.3f",
                scope->GetInstanceId(),scope->GetGroup()->GetId(),unsigned(board.size()),nearest,
                formation::MinimumSpacing+2*formation::ArrivalTolerance);
            for(unsigned i=0;i<board.size();++i)
                sLog.outString("[GRUUL-LAYOUT-MEMBER] inst=%u guid=%u sector=%u slot=%u point=%.3f,%.3f,%.3f",
                    scope->GetInstanceId(),board[i].guid,board[i].sector,board[i].slot,ground[i].x,ground[i].y,ground[i].z);
            return true;
        }
        // 碎裂结束后“全部就近”重排：内圈（近战，随 boss）与外圈（远程/治疗，
        // 固定中心）分别按当前距离贪心分配最近槽，避免绕回已远离的原槽。
        void ReassignNearestSlots(Player* scope,Creature* boss,State& s)
        {
            if(!s.normalLayoutReady||!boss)return;
            struct Slot {Point point;Point planned;unsigned sector,rank,count;bool inner,healer;};
            std::vector<Slot> innerSlots,outerSlots;
            Player* main=Main(scope,s);Player* off=Off(scope,s,main);
            for(auto& m:s.members)
            {
                Player* p=Resolve(scope,m.role.member.guid);
                m.normalGoal.valid=false;m.normalActive=m.normalArrived=false;
                // Keep both tank anchors fixed; copy every published outer seat,
                // including the fifth seat in sectors without a melee member.
                if(p==main || p==off)continue;
                Point const point=NormalPoint(p,m,boss,s);
                (m.inner?innerSlots:outerSlots).push_back({point,m.normalPlanPoint,m.sector,m.seatRank,m.seatCount,m.inner,m.role.member.healer});
            }
            auto assign=[&](std::vector<Slot>& slots,std::vector<Member*> members)
            {
                if(members.empty())return;
                std::vector<std::pair<float,size_t>> order;
                for(size_t i=0;i<members.size();++i)
                {
                    Player* p=Resolve(scope,members[i]->role.member.guid);
                    float best=1.0e9f;
                    if(p)for(auto const& slot:slots)best=std::min(best,scatter::Distance(Position(p),slot.point));
                    order.push_back({best,i});
                }
                std::sort(order.begin(),order.end(),[](auto const& a,auto const& b){return a.first<b.first;});
                // Match only usable slots. Augmenting an earlier assignment
                // lets a short-range caster retain a seat even when a longer-
                // range actor initially chose it as its nearest destination.
                std::vector<std::vector<size_t>> choices(members.size());
                for(size_t i=0;i<members.size();++i)
                {
                    Player* p=Resolve(scope,members[i]->role.member.guid);
                    if(!p)continue;
                    for(size_t k=0;k<slots.size();++k)
                        if(slots[k].healer==members[i]->role.member.healer && NormalRangeAllowed(p,slots[k].point,boss,*members[i]))choices[i].push_back(k);
                    std::stable_sort(choices[i].begin(),choices[i].end(),[&](size_t a,size_t b)
                        {return scatter::Distance(Position(p),slots[a].point)<scatter::Distance(Position(p),slots[b].point);});
                }
                std::vector<int> occupied(slots.size(),-1),assigned(members.size(),-1);
                std::function<bool(size_t,std::vector<bool>&)> match=[&](size_t i,std::vector<bool>& visited)
                {
                    for(size_t k:choices[i])if(!visited[k])
                    {
                        visited[k]=true;
                        if(occupied[k]<0 || match(size_t(occupied[k]),visited))
                        {occupied[k]=int(i);assigned[i]=int(k);return true;}
                    }
                    return false;
                };
                for(auto const& item:order)
                {
                    std::vector<bool> visited(slots.size(),false);
                    if(!match(item.second,visited))return; // Retain the previous complete board.
                }
                for(size_t i=0;i<members.size();++i)
                {
                    size_t const best=size_t(assigned[i]);Member& m=*members[i];
                    m.sector=slots[best].sector;m.seatRank=slots[best].rank;m.seatCount=slots[best].count;
                    m.normalPlanPoint=slots[best].planned;m.normalPlanned=true;
                    m.normalGoal.valid=false;m.normalActive=m.normalArrived=false;
                }
            };
            std::vector<Member*> inner,outer;
            for(auto& m:s.members)
            {
                Player* p=Resolve(scope,m.role.member.guid);
                if(p!=main && p!=off)(m.inner?inner:outer).push_back(&m);
            }
            assign(innerSlots,inner);
            assign(outerSlots,outer);
            sLog.outString("[GRUUL-NEAREST] inst=%u raid=%u inner=%u outer=%u boss=%.3f,%.3f,%.3f",
                scope->GetInstanceId(),scope->GetGroup()->GetId(),unsigned(inner.size()),unsigned(outer.size()),
                boss->GetPositionX(),boss->GetPositionY(),boss->GetPositionZ());
        }
        bool NormalPositionAllowed(Player* bot,State const& s)
        {
            // Only the holding tank drives the boss. The off tank follows its
            // live boss-relative anchor through the ordinary Seat route.
            Player* main=Main(bot,s);
            return bot!=main && !Controlled(bot) && !InHazard(bot,s)
                && partypos::SafeFromHazards(bot,bot->GetPositionX(),bot->GetPositionY());
        }
        bool NormalPositionActive(Player* bot,State const& s)
        {
            if(!NormalPositionAllowed(bot,s))return false;
            for(auto const& m:s.members)if(m.role.member.guid==bot->GetGUIDLow())return m.normalActive;
            return false;
        }
        void DriveNormal(PlayerbotAI* ai,Creature* boss,State& s,Member& member,uint32 now)
        {
            Player* bot=ai->GetBot();auto& motion=*bot->GetMotionMaster();
            auto release=[&]()
            {member.normalActive=member.normalArrived=false;member.normalGoal.valid=false;botmove::StopOwned(bot,MovementOwner::Seat);};
            if(!NormalPositionAllowed(bot,s))
            {release();return;}
            auto const zones=NormalHazards(bot,boss,s,member);
            if(!botmove::OutsideHazards(bot,zones,G3D::Vector3(bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ())))
            {
                release();
                if(botmove::EscapeFromHazards(bot,zones)==botmove::HazardEscape::Blocked)member.navigationFailed=true;
                member.normalActive=true;
                return;
            }
            // Normal combat needs an eligible sector and effective spell range,
            // not eight yards between every pair. Slam/Shatter owns its own plan.
            Point current=Position(bot);
            if(NormalSectorAllowed(current,s,boss,member) && NormalEndpoint(bot,current,s,boss,member))
            {
                if(!botmove::Reserve(bot,MovementOwner::Seat))return;
                botmove::Hold(bot,MovementOwner::Seat);
                member.normalGoal={Position(bot),{},true};
                member.navigationFailed=false;
                member.normalActive=member.normalArrived=true;
                return;
            }
            if(member.normalGoal.valid && member.normalGoal.path.empty())release();
            // A complete board is a preference. Its capacity must not prevent
            // finding a usable point inside this actor's assigned sector.
            BuildNormalLayout(bot,boss,s,now);
            Goal& goal=member.normalGoal;
            if(goal.valid && (!member.normalCheckAt || now-member.normalCheckAt>=1000))
            {
                member.normalCheckAt=now?now:1;Point checked=goal.point;
                if(!NormalEndpoint(bot,checked,s,boss,member) || !Safe(bot,goal.path,zones) || !TankMeleePath(bot,s,goal.path))release();
            }
            MotionMaster::MovementScope owner(motion,MovementOwner::Seat);
            if(!motion.CanChangeMovement())return;
            if(!goal.valid)
            {
                member.normalActive=false;
                // Use the start of the world update so a slow path cannot reopen
                // the budget while the rest of the raid is still being updated.
                uint32 const worldTick=WorldTimer::tickTime();
                if(!s.normalSearchBudget.Available(worldTick))
                {
                    ++s.normalDeferred;
                    // Keep the ordinary slot planner from searching a second
                    // path while this member waits for the raid budget.
                    member.normalActive=botmove::Reserve(bot,MovementOwner::Seat);
                    return;
                }
                GameObject const* gate=ClosedGate(bot);
                // First routes share the search budget. They can proceed without
                // waiting for a member at the head of the retry rotation.
                if(member.normalRetryAt)
                {
                    if(!movementplanning::Frame::Allowed())return;
                    // Normal formation has its own raid-wide throttle. It never
                    // spends the Ground Slam geometry/path/repair budgets.
                    if(!formation::RouteRetryDue(now,member.normalRetryAt) || (s.normalPathAt && now-s.normalPathAt<100))return;
                    // Rotate failed admissions as well as successful ones: the first
                    // few blocked GUIDs must not monopolize every throttle window.
                    for(unsigned n=0;n<s.members.size();++n)
                    {
                        Member const& next=s.members[s.normalCursor];Player* p=ResolveInRoom(bot,next.role.member.guid,gate);
                        if(p && p->IsAlive() && !next.role.human && p!=Main(bot,s) && !Controlled(p) && !InHazard(p,s)
                            && partypos::SafeFromHazards(p,p->GetPositionX(),p->GetPositionY()) && !next.normalGoal.valid
                            && formation::RouteRetryDue(now,next.normalRetryAt))break;
                        s.normalCursor=(s.normalCursor+1)%s.members.size();
                    }
                    if(s.members[s.normalCursor].role.member.guid!=bot->GetGUIDLow())return;
                    s.normalCursor=(s.normalCursor+1)%s.members.size();
                }
                s.normalSearchBudget.Record(worldTick);
                ++s.normalSearches;
                member.normalRetryAt=formation::RouteRetryDeadline(now,false);
                s.normalPathAt=now?now:1;
                auto blocked=[&](char const* reason)
                {
                    if(std::getenv("BOT_KARA_AUDIT"))sLog.outString("[GRUUL-SECTOR] inst=%u guid=%u phase=blocked sector=%u reason=%s",
                        bot->GetInstanceId(),bot->GetGUIDLow(),member.sector,reason);
                };
                std::vector<Point> candidates,references;
                // 碎裂/回位后就近找本组槽位：按当前位置排序，最多试 2 个；
                // 找到即用，避免绕回已经远离的原槽。
                bool assigned=false;
                auto slots=NormalSlots(bot,boss,s,member);
                slots.erase(std::remove_if(slots.begin(),slots.end(),[&](Point const& point)
                    {return !NormalSectorAllowed(point,s,boss,member);}),slots.end());
                std::sort(slots.begin(),slots.end(),[&](Point const& a,Point const& b)
                    {return scatter::Distance(a,Position(bot))<scatter::Distance(b,Position(bot));});
                unsigned const slotLimit=std::min<unsigned>(2,unsigned(slots.size()));
                for(unsigned i=0;i<slotLimit && !assigned;++i)
                {
                    Point point=slots[i];
                    if(!NormalEndpoint(bot,point,s,boss,member))continue;
                    PathFinder finder(bot,true);
                    if(!finder.calculate(G3D::Vector3(bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ()),
                        G3D::Vector3(point.x,point.y,point.z),false)
                        || !finder.IsPathExecutable() || !finder.IsPathComplete())
                    {member.navigationFailed=true;continue;}
                    auto path=finder.getPath();
                    if(path.size()<2 || (path.back()-G3D::Vector3(point.x,point.y,point.z)).length()>0.75f
                        || !botmove::RouteAroundHazards(bot,zones,path) || !TankMeleePath(bot,s,path))continue;
                    goal={point,path,true};assigned=true;member.navigationFailed=false;
                    sLog.outString("[GRUUL-SECTOR] inst=%u guid=%u phase=near-slot sector=%u inner=%u point=%.3f,%.3f,%.3f distance=%.2f",
                        bot->GetInstanceId(),bot->GetGUIDLow(),member.sector,unsigned(member.inner),
                        point.x,point.y,point.z,scatter::Distance(Position(bot),point));
                }
                if(!assigned)
                {
                    Point planned=NormalPoint(bot,member,boss,s);
                    bool const plannedAdmitted=NormalEndpoint(bot,planned,s,boss,member);
                    bool const off=bot==Off(bot,s,Main(bot,s));
                    if(plannedAdmitted && (off || member.normalCandidate%7==0))candidates.push_back(planned);
                    else if(!off)
                    for(auto const& polar:formation::Candidates(member.sector,bot==Off(bot,s,Main(bot,s)),0))
                    {
                        float const radius=NormalRadius(bot,member,boss,s,polar.angle)*polar.fraction;
                        Point const base=member.inner?Position(boss):s.center;
                        candidates.push_back({base.x+radius*std::cos(polar.angle),base.y+radius*std::sin(polar.angle),base.z});
                    }
                    for(auto const& other:s.members)if(other.role.member.guid!=bot->GetGUIDLow())
                        if(Player* p=ResolveInRoom(bot,other.role.member.guid,gate);p && p->IsAlive())
                        {
                            Point reference=other.role.human?Position(p)
                                :other.normalGoal.valid?other.normalGoal.point:NormalPoint(p,other,boss,s);
                            // Use terrain Z for nominal references too; rejected
                            // nominal terrain falls back to the actor's real point.
                            if(!other.normalGoal.valid && !other.role.human && p!=Main(bot,s)
                                && !partypos::TerrainOK(bot->GetMap(),s.center.z,reference.x,reference.y,reference.z))reference=Position(p);
                            references.push_back(reference);
                        }
                    auto ranked=formation::RankCandidates(candidates,references,[&](Point& point){return NormalEndpoint(bot,point,s,boss,member);});
                    if(ranked.empty())
                    {
                        member.normalRetryAt=formation::RouteRetryDeadline(now,true);
                        blocked("endpoint-domain");
                        return;
                    }
                    unsigned const limit=std::min(6u,unsigned(ranked.size()));
                    unsigned const attempt=member.normalCandidate++%limit;
                    char const* reason="native-route";
                    int const chosen=formation::Choose(ranked,attempt,1,[&](Point point)
                    {
                        PathFinder finder(bot,true);
                        if(!finder.calculate(G3D::Vector3(bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ()),
                            G3D::Vector3(point.x,point.y,point.z),false) || !finder.IsPathExecutable() || !finder.IsPathComplete())
                        {member.navigationFailed=true;return false;}
                        auto path=finder.getPath();
                        if(path.size()<2 || (path.back()-G3D::Vector3(point.x,point.y,point.z)).length()>0.75f
                            || !botmove::RouteAroundHazards(bot,zones,path) || !TankMeleePath(bot,s,path)){reason="route-safety";return false;}
                        goal={point,path,true};member.navigationFailed=false;return true;
                    });
                    if(chosen<0)
                    {
                        member.normalRetryAt=formation::RouteRetryDeadline(now,true);
                        if(std::getenv("BOT_KARA_AUDIT"))sLog.outString("[GRUUL-SECTOR] inst=%u guid=%u phase=blocked sector=%u reason=%s attempt=%u ranked=%u cycle_complete=%u",
                            bot->GetInstanceId(),bot->GetGUIDLow(),member.sector,reason,attempt+1,unsigned(ranked.size()),unsigned(attempt+1==limit));
                        return;
                    }
                    member.normalActive=true;member.normalArrived=false;
                    auto const& spacing=ranked[unsigned(chosen)].spacing;
                    sLog.outString("[GRUUL-SECTOR] inst=%u guid=%u phase=assigned sector=%u inner=%u point=%.3f,%.3f,%.3f nearest=%.3f total=%.3f attempt=%u",
                        bot->GetInstanceId(),bot->GetGUIDLow(),member.sector,unsigned(member.inner),goal.point.x,goal.point.y,goal.point.z,
                        spacing.nearest.empty()?0:spacing.nearest.front(),spacing.total,attempt+1);
                }
                else member.normalActive=true,member.normalArrived=false;
            }
            if(!botmove::Reserve(bot,MovementOwner::Seat))return;
            float const distance=scatter::Distance(Position(bot),goal.point);
            if(distance<=formation::ArrivalTolerance)
            {
                botmove::Hold(bot,MovementOwner::Seat);
                bool const arrived=NormalArrived(bot,member,s);
                if(arrived && !member.normalArrived)
                    sLog.outString("[GRUUL-SECTOR] inst=%u guid=%u phase=arrived sector=%u actual=%.3f,%.3f,%.3f",
                        bot->GetInstanceId(),bot->GetGUIDLow(),member.sector,bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ());
                member.normalArrived=arrived;return;
            }
            member.normalArrived=false;
            bool const same=!bot->movespline->Finalized()
                && (bot->movespline->FinalDestination()-G3D::Vector3(goal.point.x,goal.point.y,goal.point.z)).length()<0.75f;
            bool const interruptCast=encounterposition::SlotMayInterruptCast(ai);
            if(same || (bot->IsNonMeleeSpellCasted(false,false,true) && !interruptCast))return;
            // A replaced route is re-admitted from the actor's actual position.
            if(scatter::Distance(Position(bot),{goal.path.front().x,goal.path.front().y,goal.path.front().z})>1)
            {release();return;}
            botmove::PathOptions options;
            options.admits=[bot,&zones,&s](Movement::PointsArray const& path){return Safe(bot,path,zones) && TankMeleePath(bot,s,path);};
            if(botmove::MoveAlongPath(bot,goal.path,options))
            {
                if(interruptCast && !bot->movespline->Finalized())encounterposition::InterruptSlotCast(ai,bot);
            }
        }
        bool Cast(PlayerbotAI* ai,uint32 id,Unit* target)
        {
            Player* bot=ai->GetBot();SpellCastResult result=SPELL_CAST_OK;
            botmove::Face(bot,target);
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
            botmove::Face(bot,boss);
            if(!ai->CanCastSpell(shot,boss,EFFECT_MASK_ALL,true,nullptr,false,false,false,&result))return false;
            if(!Cast(ai,34477,tank))return false;
            sLog.outString("[GRUUL-MD] phase=cast hunter=%u receiver=%u",bot->GetGUIDLow(),duty->second);
            return true;
        }
        bool ChargeGoal(Player* p,Creature* boss,State& state,char const* name,float seconds,Goal& goal)
        {
            PlayerbotAI* ai=p->GetPlayerbotAI();
            if(!ai || p->HasGCD(nullptr))return false;
            uint32 id=ai->GetAiObjectContext()->GetValue<uint32>("spell id",name)->Get();
            SpellEntry const* spell=sSpellTemplate.LookupEntry<SpellEntry>(id);
            bool charge=false;if(spell)for(unsigned k=0;k<MAX_EFFECT_INDEX;++k)charge|=spell->Effect[k]==SPELL_EFFECT_CHARGE;
            SpellCastResult result=SPELL_CAST_OK;
            if(!charge || !p->HasSpell(id) || !p->IsSpellReady(id)
                || !ai->CanCastSpell(id,boss,EFFECT_MASK_ALL,true,nullptr,false,false,false,&result))return false;
            // Match MotionMaster::MoveCharge(Unit&): collision endpoint and
            // native navmesh route, never a manufactured leap to the center.
            ::Position landing;boss->GetFirstCollisionPosition(landing,boss->GetCombatReach(),boss->GetAngle(p));
            Point point{landing.x,landing.y,landing.z+1};Goal candidate;
            float speed=spell->speed>0?spell->speed:BASE_CHARGE_SPEED;
            float cast=float(GetSpellCastTime(spell,p))*0.001f;
            if(seconds>=0 && seconds<=cast)return false;
            // Direct return uses native charge travel; scatter proposals keep
            // their existing deadline rather than borrowing a walking budget.
            float budget=seconds<0?std::numeric_limits<float>::max():(seconds-cast)*speed;
            if(!Route(p,point,state,budget,candidate,false,seconds>=0))return false;
            candidate.spell=id;goal=std::move(candidate);return true;
        }
        bool SkillGoal(Player* p,Creature* boss,State& state,float seconds,Goal& goal)
        {
            if(p->getClass()!=CLASS_WARRIOR || seconds<=0)return false;
            for(char const* name:{"charge","intercept"})
                if(ChargeGoal(p,boss,state,name,seconds,goal))return true;
            return false;
        }
        bool BearReturnCharge(PlayerbotAI* ai,Creature* boss,State& state,Member& member)
        {
            Player* bot=ai->GetBot();
            if(!member.returnChargePending || !member.knockbackSeen || bot->getClass()!=CLASS_DRUID
                || !PlayerbotAI::IsTank(bot)
                || (bot->GetShapeshiftForm()!=FORM_BEAR && bot->GetShapeshiftForm()!=FORM_DIREBEAR))return false;
            // Knockback return is a native skill request, kept immediate.
            movementplanning::Frame chargePlanning(true);
            Goal goal;
#ifdef MANGOSBOT_TWO
            char const* name="feral charge - bear";
#else
            char const* name="feral charge";
#endif
            Hazards(ai,state);
            if(!ChargeGoal(bot,boss,state,name,-1.0f,goal))return false;
            auto& motion=*bot->GetMotionMaster();
            MotionMaster::MovementScope owner(motion,MovementOwner::BossMechanic);
            if(!motion.CanChangeMovement())return false;
            tankcarry::Stop(bot,ai::combatmovement::StateOf(bot).bossCarry,MovementOwner::BossMechanic);
            botmove::StopOwned(bot,MovementOwner::Seat);
            if(!botmove::Reserve(bot,MovementOwner::BossMechanic))return false;
            // Keep this knockback intent until a native launch succeeds. Every
            // retry still passes readiness, policy and safe-route admission.
            if(!Cast(ai,goal.spell,boss))return false;
            member.returnChargePending=false;
            member.skill=goal.spell;member.goal.valid=false;
            member.proposalMade=member.proposalValid=false;member.scatterCandidate=0;
            state.repairPending=true;state.updated=0;
            sLog.outString("[GRUUL-RETURN-SKILL] inst=%u guid=%u spell=%u phase=knockback-return",
                bot->GetInstanceId(),bot->GetGUIDLow(),goal.spell);
            return true;
        }
        void Solve(PlayerbotAI* ai,State& s,Creature* boss,uint32 now)
        {
            auto start=std::chrono::steady_clock::now();
            uint64 const pathsBefore=s.paths;
            s.repairCandidates=0;
            Hazards(ai,s);
            Player* scope=ai->GetBot();Player* main=Main(scope,s);Player* off=Off(scope,s,main);
            std::array<Player*,25> players{};std::array<Goal,25> skillGoals{},pending{};scatter::Plan plan;
            std::array<Member*,25> members{};
            std::array<float,25> seconds{};
            GameObject const* gate=ClosedGate(scope);
            auto addActor=[&](Player* p)
            {
                unsigned const i=plan.count++;
                players[i]=p;
                auto& actor=plan.actors[i];
                actor.point=Position(p);actor.health=float(p->GetHealth());actor.reach=p->GetCombatReach();
                // All living players on this side of the gate can acquire Stoned before the cast.
                for(Aura* aura:p->GetAurasByType(SPELL_AURA_SCHOOL_ABSORB))
                    if(aura->GetModifier()->m_miscvalue&SPELL_SCHOOL_MASK_NORMAL)
                        actor.absorb+=std::max(0,aura->GetModifier()->m_amount);
                if(p==main || p==off)
                    actor.reserve=Unit::CalcArmorReducedDamage(boss,p,boss->GetFloatValue(UNIT_FIELD_MAXDAMAGE));
                return i;
            };
            // Read the live raid, including humans who joined after the duties were locked.
            // A human contributes both incoming and outgoing damage at their real position.
            std::map<unsigned,HumanSample> humans;
            for(GroupReference* ref=scope->GetGroup()->GetFirstMember();ref;ref=ref->next())
            {
                Player* p=ref->getSource();
                if(!Eligible(p) || !p->IsInMap(scope) || !p->IsAlive() || !p->isRealPlayer() || p->IsGameMaster() || OutsideGate(p,gate))continue;
                if(plan.count>=scatter::Limit)break;
                unsigned const i=addActor(p);
                unsigned const band=1+unsigned(p->GetHealthPercent()/10);
                Point const point=plan.actors[i].point;
                auto previous=s.humans.find(p->GetGUIDLow());
                bool const moved=previous==s.humans.end() || scatter::Distance(point,previous->second.point)>1.0f;
                if(moved || previous->second.healthBand!=band)s.repairPending=true;
                humans.emplace(p->GetGUIDLow(),HumanSample{moved?point:previous->second.point,band});
            }
            if(humans.size()!=s.humans.size())s.repairPending=true;
            s.humans=std::move(humans);
            for(auto& member:s.members)
            {
                if(member.role.human)continue;
                Player* p=ResolveInRoom(scope,member.role.member.guid,gate);
                if(!p || !p->IsAlive())
                {if(member.healthBand)s.repairPending=true;member.healthBand=0;member.goal.valid=false;continue;}
                if(p->isRealPlayer() || p->IsGameMaster())continue;
                // The core advances this native spline before the bot AI, but
                // ordinary monster-move positions may otherwise be cached for
                // 400 ms. Plan and pathfind from its already-advanced position.
                if(s.scatter && !Controlled(p) && !p->movespline->Finalized()
                    && p->GetMotionMaster()->OwnsBotMovement(MovementOwner::BossMechanic))p->UpdateSplinePosition();
                unsigned band=1+unsigned(p->GetHealthPercent()/10);
                if(band!=member.healthBand){s.repairPending=true;member.healthBand=band;}
                if(plan.count>=scatter::Limit)break;
                unsigned const i=addActor(p);
                members[i]=&member;
                auto& actor=plan.actors[i];
                actor.preferred=s.duties.plan.healers.count(p->GetGUIDLow())?3.0f:0.0f;
                actor.movable=!Controlled(p)
                    && partypos::SafeFromHazards(p,p->GetPositionX(),p->GetPositionY());
                if(s.scatter)
                {
                    auto* aura=p->GetSpellAuraHolder(33572);unsigned stack=aura?aura->GetStackAmount():0;
                    float speed=p->GetSpeed(MOVE_RUN);
                    if(member.stack!=stack || std::fabs(member.speed-speed)>0.01f)
                    {
                        member.stack=stack;member.speed=speed;
                        member.budget.Build(now,stack<5?speed/std::max(0.2f,1.0f-0.2f*stack):0,stack);
                    }
                    actor.distance=member.budget.Remaining(now);
                    seconds[i]=member.budget.SecondsRemaining(now);
                    if(member.scatterCandidate>=13 && scatter::Distance(Position(p),member.scatterCandidateOrigin)>1)
                    {member.scatterCandidate=0;member.proposalValid=false;}
                    bool const movingPrefix=SafeNativePrefix(p,s);
                    bool const routeSafe=member.goal.valid &&
                        (movingPrefix || Safe(p,member.goal.path,s.hazards));
                    bool const withinBudget=member.goal.spell
                        || scatter::Distance(Position(p),member.goal.point)<=actor.distance;
                    if(member.goal.valid && actor.movable && routeSafe && (movingPrefix || withinBudget))
                    {
                        actor.point=member.goal.point;
                        actor.movable=scatter::Distance(Position(p),member.goal.point)<=0.75f;
                    }
                    else
                    {
                        if(member.goal.valid && movingPrefix && routeSafe && !withinBudget)
                        {
                            // The cached position can lag the live spline while its
                            // time budget keeps shrinking. Keep the already-issued
                            // safe native prefix and replan after the next position
                            // sample instead of stopping it as "unreachable".
                            TraceMemberRoute(s,p,"continue-prefix","cached-position-budget");
                            // Keep the issued route; it is only the complete
                            // target estimate that needs another proposal.
                            member.proposalMade=member.proposalValid=false;
                            s.repairPending=true;
                        }
                        else
                        {
                            if(member.goal.valid)
                            {
                                s.repairPending=true;
                                TraceMemberRoute(s,p,"goal-invalid",routeSafe?"budget-or-position":"unsafe-route");
                            }
                            member.goal.valid=false;member.proposalMade=false;member.proposalValid=false;
                        }
                    }
                }

            }
            // Goals already being walked are reservations, not new work. Do
            // not recalculate 600 native damage coefficients every 50 ms when
            // everyone is moving to an accepted goal or unable to move.
            bool queued=false;
            for(unsigned i=0;i<plan.count;++i)
                queued|=plan.actors[i].movable && plan.actors[i].distance>0.1f
                    && ((!members[i]->proposalMade && members[i]->scatterCandidate<13) || members[i]->proposalValid);
            if(s.scatter && plan.HasWork() && (queued || (s.repairsLeft && s.repairPending)))
            {
                SpellEntry const* spell=sSpellTemplate.LookupEntry<SpellEntry>(33671);
                if(!spell){s.invalid=true;return;}
                // 伤害系数只随阵容/属性变化；缓存 500ms，避免每 50ms 重算 600 组。
                bool const sameRoster=s.coeffValid && s.coeffCount==plan.count && [&]()
                {
                    for(unsigned i=0;i<plan.count;++i)
                        if(s.coeffGuids[i]!=players[i]->GetGUIDLow())return false;
                    return true;
                }();
                if(!sameRoster || !s.coeffAt || now-s.coeffAt>=500)
                {
                    float raw=float(spell->CalculateSimpleValue(EFFECT_INDEX_0));
                    for(unsigned i=0;i<plan.count;++i)
                    {
                        s.coeffGuids[i]=players[i]->GetGUIDLow();
                        for(unsigned j=0;j<plan.count;++j)if(i!=j)
                        {
                            float damage=raw;
                            damage=players[i]->SpellDamageBonusDone(players[j],SPELL_SCHOOL_MASK_NORMAL,spell,EFFECT_INDEX_0,damage,SPELL_DIRECT_DAMAGE);
                            damage=players[j]->SpellDamageBonusTaken(players[i],SPELL_SCHOOL_MASK_NORMAL,spell,EFFECT_INDEX_0,damage,SPELL_DIRECT_DAMAGE);
                            s.coeffs[i*25+j]=Unit::CalcArmorReducedDamage(players[i],players[j],damage);
                        }
                    }
                    s.coeffCount=plan.count;s.coeffValid=true;s.coeffAt=now?now:1;
                }
                for(unsigned i=0;i<plan.count;++i)for(unsigned j=0;j<plan.count;++j)if(i!=j)
                    plan.base[i][j]=s.coeffs[i*25+j];
                plan.Snapshot();
                // Reuse the refinement planner's six directions. The persistent
                // member cursor tries each full/half step once after its initial
                // joint proposal fails, without a phase-wide success cap.
                auto choices=[&](unsigned i,float fraction,bool allowSkill){
                    std::array<Point,6> points{};Point p=plan.actors[i].point;
                    float distance=plan.actors[i].distance*fraction;
                    float a=std::atan2(p.y-s.center.y,p.x-s.center.x)+float(i)*2.39996323f;
                    for(unsigned k=0;k<6;++k)
                        points[k]={p.x+distance*std::cos(a+k*float(M_PI)/3),p.y+distance*std::sin(a+k*float(M_PI)/3),p.z};
                    if(players[i]==main || players[i]==off)
                    {
                        Point center{s.center.x+(players[i]==main?-7.0f:7.0f),s.center.y,s.center.z};
                        float d=scatter::Distance(p,center);
                        if(d>0){float t=std::min(1.0f,distance/d);points[0]={p.x+(center.x-p.x)*t,p.y+(center.y-p.y)*t,p.z};}
                        if(allowSkill && members[i]->proposalMade && s.repairsLeft && s.paths-pathsBefore<4 && pathCount<4
                            && SkillGoal(players[i],boss,s,seconds[i],skillGoals[i]))
                        {plan.actors[i].skill=true;plan.actors[i].skillPoint=skillGoals[i].point;}
                    }
                    if(allowSkill && plan.actors[i].skill)points[1]=plan.actors[i].skillPoint;
                    return points;
                };
                // One joint expansion per phase. Late landings get only cheap
                // coordinate refinement, once per actor, without waiting for
                // the rest of the raid. Existing native goals are reservations.
                scatter::Plan fresh=plan;bool propose=false;
                for(unsigned i=0;i<plan.count;++i)
                {
                    fresh.actors[i].movable=plan.actors[i].movable && plan.actors[i].distance>0.1f
                        && !members[i]->proposalMade && !members[i]->proposalValid && !members[i]->scatterCandidate;
                    propose|=fresh.actors[i].movable;
                }
                if(propose)
                {
                    auto joint=fresh.Propose(!s.jointMade);s.jointMade=true;s.repairPending=true;s.geometry+=joint.pairs;
                    for(unsigned i=0;i<plan.count;++i)if(fresh.actors[i].movable)
                    {
                        // proposalMade means an executable route was accepted;
                        // a geometric proposal remains retryable until Route()
                        // validates and Plan::CommitBatch selects it.
                        members[i]->proposalValid=joint.moved[i];
                        if(!joint.moved[i])TraceMemberRoute(s,players[i],"proposal-retry","no-safe-proposal");
                        members[i]->proposalPoint=joint.actors[i].point;
                    }
                }
                std::array<unsigned,4> batchIds{};std::array<Point,4> batchGoals{};
                unsigned batchSize=0,tried=0;
                ProbeFrame();
                for(unsigned offset=0;offset<plan.count && tried<4 && pathCount<4;++offset)
                {
                    unsigned i=(s.cursor+offset)%plan.count;
                    if(!plan.actors[i].movable || plan.actors[i].distance<=0.1f
                        || members[i]->proposalMade || members[i]->scatterCandidate>=13)continue;
                    ++tried;
                    unsigned candidate=members[i]->scatterCandidate++;
                    if(!candidate)members[i]->scatterCandidateOrigin=Position(players[i]);
                    Point goal;
                    if(!candidate && members[i]->proposalValid)goal=members[i]->proposalPoint;
                    else
                    {
                        if(!candidate){candidate=members[i]->scatterCandidate++;}
                        unsigned choice=candidate-1;
                        auto points=choices(i,choice<6?1.0f:0.5f,false);
                        goal=points[choice%6];
                    }
                    members[i]->proposalValid=false;
                    s.repairPending=true;
                    Goal next;
                    float distance=plan.actors[i].distance;
                    if(plan.actors[i].preferred>0 && scatter::Distance(Position(players[i]),goal)<=plan.actors[i].preferred+0.001f)
                        distance=std::min(distance,plan.actors[i].preferred);
                    if(candidate)TraceMemberRoute(s,players[i],"proposal-retry",
                        candidate<=6?"finite-full-step":"finite-half-step",&goal,distance);
                    if(!Route(players[i],goal,s,distance,next,true))
                    {TraceMemberRoute(s,players[i],"proposal-retry","route-reject");continue;}
                    batchIds[batchSize]=i;batchGoals[batchSize++]=goal;pending[i]=std::move(next);
                }
                // Only validated actual endpoints enter the subset search.
                // The chosen <=4 members can start now; no wait for all 25.
                plan.CommitBatch(batchIds,batchGoals,batchSize);
                if(s.repairPending && s.repairsLeft && s.paths-pathsBefore<4 && pathCount<4)
                {
                s.repairPending=false;
                plan.Improve([&](unsigned i){return choices(i,1.0f,true);},[&](unsigned i,Point& goal){
                    if(!members[i]->proposalMade || members[i]->scatterCandidate>=13)return false;
                    Goal next;
                    if(plan.actors[i].skill && scatter::Distance(goal,plan.actors[i].skillPoint)<0.01f)
                    {pending[i]=skillGoals[i];return true;}
                    if(s.paths-pathsBefore>=4)return false;
                    if(!Route(players[i],goal,s,plan.actors[i].distance,next,true,true))
                    {TraceMemberRoute(s,players[i],"proposal-retry","improve-route-reject");return false;}
                    pending[i]=std::move(next);return true;
                },s.cursor);
                }
                if(plan.count)s.cursor=(s.cursor+4)%plan.count;
                for(unsigned i=0;i<plan.count;++i)if(plan.moved[i])
                    for(auto& member:s.members)if(member.role.member.guid==players[i]->GetGUIDLow())
                    {
                        member.goal=std::move(pending[i]);
                        if(member.goal.repair && s.repairsLeft)--s.repairsLeft;
                        member.proposalMade=true;member.proposalValid=false;
                    }
                s.geometry+=plan.pairs;
                if(!s.logAt || now-s.logAt>=1000)
                {
                    s.logAt=now;auto risk=plan.Risk(plan.damage);
                    sLog.outString("[GRUUL-SCATTER] inst=%u raid=%u actors=%u humans=%u pairs=%u candidates=%u accepted=%u deaths=%u worst=%.3f damage=%.1f",
                        scope->GetInstanceId(),scope->GetGroup()->GetId(),plan.count,unsigned(s.humans.size()),plan.pairs,plan.candidates,plan.accepted,risk.deaths,risk.worst,risk.total);
                }
            }
            uint64 us=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count();
            ++s.batches;s.micros+=us;s.maxMicros=std::max(s.maxMicros,us);
        }
    }
    void Bind(Player* scope,Unit* boss,encountergroup::ReadyDuties const& duties,
        std::vector<encountergroup::ReadyMember> const& roster,std::uint64_t generation,bool stageEntrance)
    {
        if(!Eligible(scope) || !boss || boss->GetEntry()!=19044)return;
        std::lock_guard<std::recursive_mutex> lock(mutex);
        State s;s.boss=boss->GetObjectGuid();s.duties=duties;s.generation=generation;s.stageEntrance=stageEntrance;
        auto previous=states.find(Scope(scope));
        if(!BindCenter(boss,s.center,previous!=states.end()?&previous->second:nullptr))
        {
            sLog.outError("[GRUUL-BIND] inst=%u raid=%u phase=rejected reason=no-ground spawn=%.3f,%.3f,%.3f",
                scope->GetInstanceId(),scope->GetGroup()->GetId(),boss->GetPositionX(),boss->GetPositionY(),boss->GetPositionZ());
            return;
        }
        for(auto const& role:roster)
        {
            Member member;member.role=role;
            auto configured=duties.gruulFormationSector.find(role.member.guid);
            if(configured!=duties.gruulFormationSector.end())member.requestedSector=configured->second;
            s.members.push_back(member);
        }
        std::sort(s.members.begin(),s.members.end(),[](Member const& a,Member const& b){
            return a.role.subgroup!=b.role.subgroup?a.role.subgroup<b.role.subgroup:a.role.member.guid<b.role.member.guid;
        });
        for(auto& m:s.members)
        {
            if(Player* p=Resolve(scope,m.role.member.guid))
            {uint8 role=partypos::RoleOf(p,boss);m.inner=role==partypos::ROLE_TANK || role==partypos::ROLE_MELEE;}
        }
        AssignNormalSectors(scope,s);
        BuildNormalLayout(scope,static_cast<Creature*>(boss),s,WorldTimer::getMSTime());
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
                s.jointMade=false;s.repairsLeft=4;s.repairPending=true;s.humans.clear();
                for(auto& member:s.members)
                {member.goal.valid=false;member.normalGoal.valid=false;member.normalActive=member.normalArrived=false;
                    member.returnChargePending=std::find(s.duties.gruulTanks.begin(),s.duties.gruulTanks.end(),member.role.member.guid)!=s.duties.gruulTanks.end();
                    member.knockbackSeen=false;
                    member.stack=99;member.proposalMade=member.proposalValid=false;member.scatterCandidate=0;}
            }
            else s.resolved=true;
            sLog.outString("[GRUUL-PHASE] inst=%u raid=%u spell=%u scatter=%u",caster->GetInstanceId(),std::get<1>(item.first),spell->Id,unsigned(s.scatter));
        }
    }
    bool FormationReady(Player* scope)
    {
        std::lock_guard<std::recursive_mutex> lock(mutex);State* s=Find(scope);
        return s && s->normalLayoutReady && std::all_of(s->members.begin(),s->members.end(),
            [](Member const& m){return m.normalPlanned;});
    }
    bool OwnsFormation(Player* member,Unit* boss)
    {
        if(!Eligible(member) || !boss || boss->GetEntry()!=19044 || !boss->IsInMap(member)
            || !boss->IsAlive() || !boss->IsInCombat())return false;
        std::lock_guard<std::recursive_mutex> lock(mutex);
        State const* state=Find(member);
        return state && state->boss==boss->GetObjectGuid();
    }
    bool OwnsPosition(Player* bot)
    {
        std::lock_guard<std::recursive_mutex> lock(mutex);State* s=Find(bot);
        Creature* boss=s?bot->GetMap()->GetCreature(s->boss):nullptr;
        return boss && boss->IsAlive() && boss->IsInCombat()
            && partypos::SafeFromHazards(bot,bot->GetPositionX(),bot->GetPositionY())
            && (s->scatter || NormalPositionActive(bot,*s));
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
        return !s || target->GetObjectGuid()!=s->boss || (Main(bot,*s)==bot
            && (!s->stageEntrance || target->IsInCombat() || ManualOpening(bot,target)));
    }
    bool ThreatHold(Player* bot,Unit* target,bool& hold,bool* control)
    {
        if(!Eligible(bot) || !target || target->GetEntry()!=19044 || !target->IsInMap(bot))return false;
        std::lock_guard<std::recursive_mutex> lock(mutex);State* s=Find(bot);
        if(!s || target->GetObjectGuid()!=s->boss)return false;
        hold=false;if(control)*control=false;
        if(s->stageEntrance && !target->IsInCombat() && !ManualOpening(bot,target))
        {hold=true;return true;}
        if(PlayerbotAI::IsHeal(bot))return true;
        Player* main=Main(bot,*s);Player* off=Off(bot,*s,main);
        Player* actor=bot;
        if(bot->getClass()==CLASS_HUNTER && bot->HasAura(34477))
            if(Unit* receiver=bot->getHostileRefManager().GetThreatRedirectionTarget();receiver && receiver->IsAlive()
                && receiver->IsInMap(bot) && std::find(s->duties.gruulTanks.begin(),s->duties.gruulTanks.end(),receiver->GetGUIDLow())!=s->duties.gruulTanks.end())
                actor=Resolve(bot,receiver->GetGUIDLow());
        if(actor==main && main)return true;
        if(control)*control=true;
        float self=actor?target->getThreatManager().getThreat(actor):0,mt=main?target->getThreatManager().getThreat(main):0;
        // Protect the native holder's lead while the other tank builds second.
        // MD is governed by the receiving tank's threat, not the hunter's.
        if(actor==off && off){hold=target->GetVictim()!=main || mt<=self*1.08f+200;return true;}
        if(actor!=bot){hold=!main || target->GetVictim()!=main || mt<=self*1.08f+200;return true;}
        // Keep MD above this gate: its damage belongs to the receiving tank.
        // Only the initial carry can hold damage for position. Cave-in escapes
        // and later recentering keep the ordinary threat gates below.
        if (!PlayerbotAI::IsTank(bot) && !s->initialPositioned && !s->scatter
            && spread::BossDamagePending({target->GetPositionX(),target->GetPositionY(),target->GetPositionZ()},
                {s->center.x,s->center.y,s->center.z}))
        {hold=true;return true;}
        // [2026-12-11 站长口径] **不给单独 boss 做额外仇恨门限**：Gruul 的伤害准入交回通用门
        //   （`AttackAction::WaitingForTankThreat()`：起手 lead 阶梯 / 100% 停手 / 90% 继续）。
        //   这里返回 false = "本策略不接管"，只保留上面的角色职责（主副坦、MD 接收者）、
        //   `control` 输出，以及上面已经处理过的初始带位位移 hold。
        return false;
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
    bool PreparingShatter(Player* bot)
    {
        std::lock_guard<std::recursive_mutex> lock(mutex);State* s=Find(bot);
        if(!s || !s->started)return false;
        if(s->scatter)return true;
        // Native first Slam 35--40 s, subsequent Slams 70--80 s from launch.
        uint32 elapsed=WorldTimer::getMSTimeDiff(s->phaseAt?s->phaseAt:s->combatAt,WorldTimer::getMSTime());
        return elapsed>=(s->phaseAt?62000u:27000u);
    }
    float HealthGoal(Player* healer,Unit* patient)
    {
        std::lock_guard<std::recursive_mutex> lock(mutex);State* s=Find(healer);
        if(!s || !s->started || !patient || !patient->IsPlayer() || !patient->IsAlive()
            || !patient->IsInMap(healer) || !s->duties.plan.healers.count(healer->GetGUIDLow())
            || !s->duties.plan.membership.count(patient->GetGUIDLow()))return 0;
        // Hurtful Strike must land on a topped-up off tank between Shatters too.
        if(patient==Off(healer,*s,Main(healer,*s)))return 100.0f;
        return PreparingShatter(healer)?100.0f:90.0f;
    }
    bool EncounterInProgress(Player const* scope)
    {
        return scope && scope->IsInWorld() && scope->GetMapId()==565 && InProgress(scope->GetMap()->GetInstanceData());
    }
    bool EntranceReady(Player* scope,Unit* boss)
    {
        return !boss || boss->GetEntry()!=19044 || boss->IsInCombat() || !Eligible(scope)
            || RaidInside(scope,EntranceGate(scope));
    }
    bool WaitAtClosedGate(PlayerbotAI* ai)
    {
        Player* bot=ai->GetBot();
        if(!Eligible(bot) || bot->isRealPlayer() || !bot->IsAlive() || !OutsideGate(bot,ClosedGate(bot)))return false;
        dpsfsm::SuspendOffense(bot);
        botmove::Hold(bot,MovementOwner::BossMechanic);
        return true;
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
        if(s->started && !boss->IsInCombat() && !EncounterInProgress(bot))
        {Report(*s,bot,"ended");s->invalid=true;return false;}
        // Ready check freezes combat duties, not pre-pull positions. Leave the
        // native tank pull and out-of-combat preparation free to run.
        if(!boss->IsInCombat() && s->stageEntrance)StageEntrance(ai,*s,boss);
        if(!boss->IsInCombat())return false;
        FinishOpening(ai,boss);
        RefreshTankRoles(bot,*s);
        if(boss->IsInCombat() && !s->started)
        {s->started=true;s->combatAt=WorldTimer::getMSTime();}
        uint32 now=WorldTimer::getMSTime();
        // A real player may be the active tank. Record the Boss's first arrival
        // independently of whether a bot ran the carry executor.
        if(!s->initialPositioned && scatter::Distance(Position(boss),s->center)<=4.0f)s->initialPositioned=true;
        AuditState(*s,bot,boss,now);
        if(s->scatter && s->resolved)
        {
            bool pending=false;
            GameObject const* gate=ClosedGate(bot);
            for(auto const& m:s->members)if(Player* p=ResolveInRoom(bot,m.role.member.guid,gate))
                pending|=p->HasAura(33652) || p->HasAura(33572);
            if(!pending)
            {
                s->scatter=false;s->updated=0;
                for(auto& m:s->members)
                {
                    m.goal.valid=false;
                    // The knockback changed the route starts. Admit fresh searches
                    // under the raid-wide budget as soon as normal movement resumes.
                    m.normalRetryAt=0;
                }
                // 碎裂结束：全团按当前位置一次性重排最近槽位（近战随 boss、远程固定中心）。
                ReassignNearestSlots(bot,boss,*s);
                Report(*s,bot,"shatter-settled");
            }
        }
        auto member=std::find_if(s->members.begin(),s->members.end(),[&](auto const& m){return m.role.member.guid==bot->GetGUIDLow();});
        if(member==s->members.end())return false;
        // [2026-12-04] 格鲁尔战斗中输出职业不得因没有 victim 空转：
        // FSM 的 no-victim 会让整轮让路（实测 1459 次）。治疗不强制攻击。
        if(boss->IsAlive() && bot->IsAlive() && !PlayerbotAI::IsHeal(bot) && !bot->GetVictim())
            bot->Attack(boss, true);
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
        if(member->returnChargePending && s->scatter
            && (bot->hasUnitState(UNIT_STAT_PROPELLED) || bot->movespline->IsFalling()
                || bot->m_movementInfo.HasMovementFlag(MovementFlags(MOVEFLAG_FALLING|MOVEFLAG_FALLINGFAR))))
            member->knockbackSeen=true;
        // Native charge movement keeps ownership until the effect has ended.
        if(member->skill)
        {
            if(bot->GetMotionMaster()->GetCurrentMovementGeneratorType()==EFFECT_MOTION_TYPE)return true;
            member->skill=0;member->goal.valid=false;
            member->proposalMade=member->proposalValid=false;
            TraceMemberRoute(*s,bot,"proposal-retry","native-skill-ended");
        }
        if(Controlled(bot))return s->scatter;
        auto& motion=*bot->GetMotionMaster();
        if(BearReturnCharge(ai,boss,*s,*member))return true;
        Hazards(ai,*s);
        if(RecoverNavigation(ai,boss,*s,*member,now))return true;
        if(RecoverTankMelee(ai,boss,*s,*member,now))return true;
        if(AssignedTank(bot,*s) && (!partypos::SafeFromHazards(bot,bot->GetPositionX(),bot->GetPositionY()) || InHazard(bot,*s)))
        {
            tankcarry::Stop(bot,ai::combatmovement::StateOf(bot).bossCarry,MovementOwner::BossMechanic);
            botmove::StopOwned(bot,MovementOwner::BossMechanic);
            botmove::StopOwned(bot,MovementOwner::Seat);
            if(botmove::EscapeFromHazards(bot,s->hazards,[&](Movement::PointsArray const& path){return TankMeleePath(bot,*s,path);})==botmove::HazardEscape::Blocked)
                member->navigationFailed=true;
            member->goal.valid=member->normalGoal.valid=false;
            member->normalActive=member->normalArrived=false;
            return true;
        }
        if(!partypos::SafeFromHazards(bot,bot->GetPositionX(),bot->GetPositionY()))
        {
            // Generic hazard escape owns this tick regardless of formation or
            // shatter distances. Drop both reservations before its lower-priority
            // controller runs; never keep the tank carry's stale spline state.
            tankcarry::Stop(bot,ai::combatmovement::StateOf(bot).bossCarry,MovementOwner::BossMechanic);
            botmove::StopOwned(bot,MovementOwner::BossMechanic);
            botmove::StopOwned(bot,MovementOwner::Seat);
            member->scatterMove=false;member->goal.valid=false;
            member->normalGoal.valid=member->normalActive=member->normalArrived=false;
            member->proposalMade=member->proposalValid=false;member->scatterCandidate=0;
            TraceMemberRoute(*s,bot,"goal-invalid","generic-hazard-yield");
            auto const escape=botmove::EscapeFromHazards(bot,s->hazards);
            if(escape==botmove::HazardEscape::Blocked)member->navigationFailed=true;
            return escape==botmove::HazardEscape::Moving || escape==botmove::HazardEscape::Deferred;
        }
        if((!s->scatter || movementplanning::Frame::Allowed())
            && (!s->updated || now-s->updated>=(s->scatter?50u:200u)))
        {s->updated=now?now:1;if(s->scatter)Solve(ai,*s,boss,now);else Hazards(ai,*s);}
        if(!s->scatter)
        {
            if(member->scatterMove)
            {botmove::StopOwned(bot,MovementOwner::BossMechanic);member->scatterMove=false;}
            Player* mainTank=Main(bot,*s);
            if(bot==mainTank && !InHazard(bot,*s))DriveMain(ai,boss,*s,*member);
            else botmove::StopOwned(bot,MovementOwner::BossMechanic);
            DriveNormal(ai,boss,*s,*member,now);
            return SupportThreat(ai,*s,boss);
        }
        member->scatterMove=true;
        MovementOwner owner=s->scatter?MovementOwner::BossMechanic:MovementOwner::Mechanic;
        MotionMaster::MovementScope movementOwner(motion,owner);
        if(!botmove::Reserve(bot,owner))return s->scatter;
        Goal& goal=member->goal;
        if(!goal.valid && bot->IsMoving() && (s->scatter || motion.OwnsBotMovement(owner)))
        {
            if(!ContinueNativePrefix(bot,*s,"goal-needs-replan"))
            {
                TraceMemberRoute(*s,bot,"goal-invalid","no-safe-native-prefix");
                botmove::Stop(bot);
            }
        }
        if(goal.valid && scatter::Distance(Position(bot),goal.point)>0.75f)
        {
            if(goal.spell)
            {
                uint32 spell=goal.spell;
                if(Safe(bot,goal.path,s->hazards) && Cast(ai,spell,boss))
                {
                    member->skill=spell;
                    sLog.outString("[GRUUL-RETURN-SKILL] inst=%u guid=%u spell=%u",bot->GetInstanceId(),bot->GetGUIDLow(),spell);
                }
                else
                {
                    goal.valid=false;member->proposalMade=member->proposalValid=false;
                    TraceMemberRoute(*s,bot,"proposal-retry","native-skill-rejected");
                }
                return true;
            }
            bool same=!bot->movespline->Finalized()
                && (bot->movespline->FinalDestination()-G3D::Vector3(goal.point.x,goal.point.y,goal.point.z)).length()<0.75f;
            if(!same && (!bot->IsNonMeleeSpellCasted(false) || s->scatter))
            {
                if(s->scatter)bot->InterruptNonMeleeSpells(false);
                // Revalidate the stored route from the current point when launching.
                bool const staleStart=goal.path.empty()
                    || scatter::Distance(Position(bot),{goal.path.front().x,goal.path.front().y,goal.path.front().z})>1;
                if(staleStart || !Safe(bot,goal.path,s->hazards) || !TankMeleePath(bot,*s,goal.path))
                {
                    bool const continuePrefix=ContinueNativePrefix(bot,*s,
                        staleStart?"stored-start-moved":"stored-route-unsafe");
                    goal.valid=false;member->proposalMade=member->proposalValid=false;s->repairPending=true;
                    TraceMemberRoute(*s,bot,continuePrefix?"continue-prefix":"goal-invalid",
                        staleStart?"stored-start-moved":"stored-route-unsafe");
                    if(!continuePrefix){botmove::Stop(bot);}
                    return s->scatter;
                }
                bool const continueOnReject=SafeNativePrefix(bot,*s);
                botmove::PathOptions options;
                options.admits=[bot,s](Movement::PointsArray const& path){return Safe(bot,path,s->hazards) && TankMeleePath(bot,*s,path);};
                if(!botmove::MoveAlongPath(bot,goal.path,options))
                {
                    // Launch can reject without replacing the old spline. Its
                    // ownership was cleared above, so retain that safe prefix.
                    if(continueOnReject && !bot->movespline->Finalized())botmove::AdoptActivePath(bot);
                    goal.valid=false;member->proposalMade=member->proposalValid=false;s->repairPending=true;
                    TraceMemberRoute(*s,bot,"proposal-retry","native-launch-rejected");
                }
            }
        }
        else if(!bot->IsMoving())botmove::Hold(bot,owner);
        if(s->scatter)
        {
            dpsfsm::SuspendOffense(bot);
            // Keep BossMechanic ownership even while normal healing runs.
            // No ordinary chase/follow/formation update is admitted here.
            bool const settled=!bot->IsMoving() && !InHazard(bot,*s)
                && (!goal.valid || scatter::Distance(Position(bot),goal.point)<=0.75f);
            if(!settled || !dpsfsm::TickStationaryEncounterHealing(ai))
                (void)dpsfsm::TickEmergencyInstants(ai);
            return true;
        }
        return SupportThreat(ai,*s,boss);
    }
}
