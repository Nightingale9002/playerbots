#include "playerbot/playerbot.h"
#include "playerbot/encounters/kargath/kargath.h"
#include "playerbot/EncounterSpread.h"

namespace ai::spread
{
    unsigned Endpoint(Player* member,Unit* boss,Point& p,Profile const& profile,std::vector<Player*> const& patients,bool worldValidated)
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

    void Gather(Player* bot,Unit* boss,Profile const& profile,Unit* preparedBoss,
        std::vector<Player*>& all,std::vector<Player*>& movable,std::vector<Point>& fixed,std::vector<uint32>& roster)
    {
        bool const unified=profile.layout.unified;
        // Maiden assigns seats to the entire raid. Only bots consume movement orders.
        bool const maiden=profile.layout.slotFirst && boss->GetMapId()==532 && boss->GetEntry()==16457;
        for(GroupReference* ref=bot->GetGroup()->GetFirstMember();ref;ref=ref->next())
        {
            Player* p=ref->getSource();
            if(!p || !p->IsAlive() || !p->IsInWorld() || !p->IsInMap(bot))continue;
            if(maiden ? p->IsGameMaster() : (profile.local && !partypos::IsBotSlotMember(p)))continue;
            all.push_back(p);
            uint32 const mask=1u<<partypos::RoleOf(p,boss);
            // [2026-11-20] slotFirst（少女/馆长这类固定座位）必须把"真人带的 bot"也算可移动。
            //   原条件排除 HasRealPlayerMaster() 的 bot；真人带队时整队都是这种 bot ⇒ 可移动列表为空，
            //   内环取不到近战 reach（melee_radius=0.00、inner=0/0），外环算出 8 个座位也无人可分
            //   （outer=0/8），最终退回通用 plan=spread（云端 2026-11-20 02:22 实测）。
            //   真人带队的 bot 仍参与分槽；local 布局只为 bot 计算容量和间距。
            bool const seatable=profile.layout.slotFirst || profile.layout.liveMelee;
            if((profile.moveMask&mask) && (maiden || (p->GetPlayerbotAI()
                && (seatable || !p->GetPlayerbotAI()->HasRealPlayerMaster()))))movable.push_back(p);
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

    void BuildMeleeLatticePlan(Plan& plan,Unit* boss,std::vector<Player*> const& all,
        std::vector<Player*> const& movable,std::vector<Point> const& fixed,
        EncounterGroupMembership const& membership)
    {
        Profile const& profile=plan.profile;
        Rule rule=profile.geometry;
        if (!kargath::Matches(boss->GetMapId(), boss->GetEntry()))
            rule.separation=rule.bounceDistance+0.05f;
        float const tolerance=rule.arrivalTolerance;
        std::vector<Player*> melee,healers,ranged;
        std::map<unsigned,Player*> players;
        for(Player* member:all)
            players.emplace(member->GetGUIDLow(),member);
        auto const inGroupRange=[&](Point const& a,Point const& b)
        {
            if(!WithinEncounterGroupRange(a,b,membership,tolerance))return false;
            if(kargath::Matches(boss->GetMapId(), boss->GetEntry())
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

    bool Slot(Player* bot,Point& destination,Profile& profile,Unit* preparedBoss,Unit** liveBoss)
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
}

namespace ai::spread
{
    std::map<std::pair<uint32,uint32>,Profile> Profiles()
    {
        static std::mutex mutex;
        static uint32 checked=0;
        static bool loaded=false, refreshing=false;
        // Akil'zon uses Maiden's fixed inner/outer seats on the native platform.
        static Profile const akilzon = []
        {
            Profile p;
            p.center = {376.353f, 1407.340f, 75.531f};
            p.centerSet = true;
            p.layout = SplitMeleeRing(3, 0);
            p.layout.outerSlots = 8;
            p.layout.outerRadius = 18.0f;
            p.geometry.arrivalTolerance = 0.5f;
            p.geometry.maxOccupants = 1;
            p.moveMask = p.countMask = 31u;
            return p;
        }();
        static std::map<std::pair<uint32,uint32>,Profile> snapshot{{{568, 23574}, akilzon}};
        std::unique_lock<std::mutex> lock(mutex);
        uint32 const now=WorldTimer::getMSTime();
        if (loaded && (refreshing || WorldTimer::getMSTimeDiff(checked,now)<5000)) return snapshot;
        checked=now;
        // Serialize initial load. On refresh, other map workers can read the
        // last published profiles while the sole writer reads the database.
        refreshing=true;
        if (loaded) lock.unlock();
        // The sentinel preserves the distinction between an empty configuration
        // and a failed query; no live rules is a valid explicit unbinding.
        auto rows=WorldDatabase.Query(
            "SELECT "
            "map,entry,params->>'$.layout',params->>'$.distance_mode',params->>'$.angular_mode',"
            "params->>'$.radius_min',params->>'$.radius_max',params->>'$.preferred_radius',"
            "params->>'$.min_separation',params->>'$.bounce_distance',params->>'$.cone_angle_deg',"
            "params->>'$.cone_range',params->>'$.max_affected',params->>'$.pair_distance_max',"
            "params->>'$.move_role_mask',params->>'$.count_role_mask',params->>'$.pair_los',"
            "params->>'$.arrival_tolerance',params->>'$.replan_distance',params->>'$.sample_step',"
            "params->>'$.search_budget',params->>'$.center_set',params->>'$.center_x',params->>'$.center_y',"
            "params->>'$.center_z',params->>'$.tank_bearing_deg',params->>'$.boss_tolerance',"
            "params->>'$.dps_boss_range_max',params->>'$.healer_member_range_max'"
            " FROM ai_playerbot_boss_position WHERE kind='spread' AND enabled=1 UNION ALL SELECT 0,0,'ring',1,0,0,40,20,10,8,0,0,1,0,28,28,0,0.5,3,2,200000,1,0,0,0,0,2,0,0");
        if (!rows)
        {
            if (!lock.owns_lock()) lock.lock();
            refreshing=false;
            loaded=true;
            return snapshot;
        }
        // Boss fight points come from ai_playerbot_boss_point and are written by
        // the `pullhere` command. A boss without a row is simply not a positioned
        // encounter: it keeps normal fighting and hexagonal in-place spread.
        std::map<BossPointKey,Point> bossPoints;
        if (auto pointRows=WorldDatabase.Query("SELECT map,boss_entry,x,y,z FROM ai_playerbot_boss_point"))
        {
            do
            {
                Field* s=pointRows->Fetch();
                Point p;
                p.x=s[2].GetFloat();p.y=s[3].GetFloat();p.z=s[4].GetFloat();
                bossPoints[BossPointKey{s[0].GetUInt32(),s[1].GetUInt32()}]=p;
            } while(pointRows->NextRow());
        }
        ReplaceBossPoints(bossPoints);
        // Encounter groups are cached independently of spread profiles. Combat
        // runtime validates the complete bot roster before acquiring duties.
        // A missing table is an empty set (normal fighting); an
        // invalid or duplicated row is skipped with one error each while the valid
        // rows of the same refresh are kept.
        std::map<EncounterGroupKey,std::vector<EncounterGroupSpec>> encounterGroups;
        if (auto groupRows=WorldDatabase.Query(
            "SELECT map,encounter_entry,group_index,name,point_x,point_y,point_z,targets,composition,healers "
            "FROM ai_playerbot_boss_group ORDER BY map,encounter_entry,group_index"))
        {
            do
            {
                Field* f=groupRows->Fetch();
                EncounterGroupSpec spec;
                spec.map=f[0].GetUInt32();spec.encounterEntry=f[1].GetUInt32();
                spec.index=f[2].GetUInt32();spec.name=f[3].GetCppString();
                spec.point={f[4].GetFloat(),f[5].GetFloat(),f[6].GetFloat(),0};
                std::string const targetText=f[7].GetCppString();
                std::string const compositionText=f[8].GetCppString();
                spec.healers=f[9].GetUInt32();
                if (!ParseTargets(targetText,spec.targets) || !ParseComposition(compositionText,spec.composition)
                    || !ValidGroupSpec(spec))
                {
                    sLog.outError("[ENCOUNTER-GROUP] invalid row map=%u encounter=%u index=%u name=%s targets=%s composition=%s healers=%u",
                        spec.map,spec.encounterEntry,spec.index,spec.name.c_str(),targetText.c_str(),compositionText.c_str(),spec.healers);
                    continue;
                }
                std::vector<EncounterGroupSpec>& groups=encounterGroups[EncounterGroupKey{spec.map,spec.encounterEntry}];
                bool duplicate=false;
                for(EncounterGroupSpec const& existing:groups)
                    if(existing.index==spec.index){duplicate=true;break;}
                if (duplicate)
                {
                    sLog.outError("[ENCOUNTER-GROUP] duplicate group index map=%u encounter=%u index=%u",
                        spec.map,spec.encounterEntry,spec.index);
                    continue;
                }
                groups.push_back(std::move(spec));
            } while(groupRows->NextRow());
        }
        // Deterministic order even if the query's ordering is ever changed.
        for (auto& entry:encounterGroups)
            std::stable_sort(entry.second.begin(),entry.second.end(),
                [](EncounterGroupSpec const& a,EncounterGroupSpec const& b){return a.index<b.index;});
        bool const groupsChanged=EncounterGroupSnapshot()!=encounterGroups;
        ReplaceEncounterGroups(encounterGroups);
        if (groupsChanged)
            for (auto const& entry:encounterGroups)
                sLog.outError("[ENCOUNTER-GROUP] map=%u encounter=%u groups=%u",
                    entry.first.first,entry.first.second,unsigned(entry.second.size()));
        std::map<std::pair<uint32,uint32>,Profile> next;
        do
        {
            Field* f=rows->Fetch();
            uint32 const map=f[0].GetUInt32(),entry=f[1].GetUInt32();
            if (!entry && !map) continue;
            auto const key=std::make_pair(map,entry);
            auto const retainProfile=[&]()
            {
                auto const old=snapshot.find(key);
                if(old!=snapshot.end()) next.emplace(key,old->second);
            };
            Profile p;Rule& g=p.geometry;
            std::string const layout=f[2].GetCppString();
            if (layout!="ring" && layout!="local")
            {
                sLog.outError("[SPREAD-CONFIG] invalid layout map=%u entry=%u",map,entry);
                retainProfile();
                continue;
            }
            p.local=layout=="local";g.distanceMode=f[3].GetBool();g.angularMode=f[4].GetBool();
            g.radiusMin=f[5].GetFloat();g.radiusMax=f[6].GetFloat();p.preferredRadius=f[7].GetFloat();
            // [2026-12-10 站长口径] 表里填**实际连锁距离**；代码 +1 作为阈值余量。
            g.separation=f[8].GetFloat()+1.0f;g.bounceDistance=f[9].GetFloat();
            g.coneAngle=f[10].GetFloat()*Pi/180;g.coneRange=f[11].GetFloat();g.maxAffected=f[12].GetUInt32();
            g.pairDistanceMax=f[13].GetFloat();p.moveMask=f[14].GetUInt32();p.countMask=f[15].GetUInt32();
            p.pairLos=f[16].GetBool();g.arrivalTolerance=f[17].GetFloat();p.replanDistance=f[18].GetFloat();
            p.sampleStep=f[19].GetFloat();p.budget=f[20].GetUInt32();
            p.centerSet=f[21].GetBool();p.center={f[22].GetFloat(),f[23].GetFloat(),f[24].GetFloat(),0};
            p.tankBearing=f[25].GetFloat()*Pi/180;p.bossTolerance=f[26].GetFloat();
            p.dpsBossRangeMax=f[27].GetFloat();p.healerMemberRangeMax=f[28].GetFloat();
            // The fight point, when present, is the formation centre.
            auto const point=bossPoints.find(BossPointKey{map,entry});
            if (point!=bossPoints.end()) { p.centerSet=true;p.center=point->second; }
            if (!ValidProfile(p))
            {
                sLog.outError("[SPREAD-CONFIG] invalid parameters map=%u entry=%u",map,entry);
                retainProfile();
                continue;
            }
            p.layout=EncounterLayout(map,entry);
            if (p.layout.slotFirst)
            {
                if (point==bossPoints.end())
                {
                    // No fight point: no forced formation, normal fighting.
                    p.layout=LayoutPolicy();
                    sLog.outDetail("[SPREAD-CONFIG] boss point missing, normal fighting map=%u entry=%u",map,entry);
                }
                else
                    g.separation=BossSlotSeparation;
            }
            g.maxOccupants=p.layout.slotFirst?p.layout.maxOccupants:1u;
            if(p.layout.liveMelee)
            {
                g.distanceMode=true;
                g.maxOccupants=2;
                g.bounceDistance=std::max(g.bounceDistance,AstralFlareJumpDistance);
                g.separation=std::max(g.separation,g.bounceDistance+1.05f);
            }
            p.budget=EncounterBudget(map,entry,p.budget);
            if(p.layout.controlledRoleMask)p.moveMask=p.countMask=p.layout.controlledRoleMask;
            next[key]=p;
        } while(rows->NextRow());

        next[{ai::kargath::MapId, ai::kargath::BossId}] = ai::kargath::Formation();
        next[{568, 23574}] = akilzon;
        if (!lock.owns_lock()) lock.lock();
        snapshot.swap(next);
        loaded=true;
        refreshing=false;
        return snapshot;
    }
}
