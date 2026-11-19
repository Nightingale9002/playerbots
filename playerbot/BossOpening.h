#pragma once
#include "playerbot/EncounterSpread.h"
#include "playerbot/strategy/generic/PullStrategy.h"

// Preparation has its own wall-side destinations. Combat spread must not pull
// followers across an unengaged boss merely because their leader is the tank.
namespace bossopening
{
    struct Entry
    {
        ObjectGuid boss;
        uint32 instance = 0;
        std::map<uint32, ai::spread::Point> points;
        std::map<uint32, uint32> movedAt;
        uint32 attemptedAt = 0;
    };
    inline std::map<uint32, Entry>& Entries() { static std::map<uint32, Entry> entries; return entries; }
    inline bool SafeRoute(Player* member, Creature* boss, ai::spread::Point const& point,
        Movement::PointsArray& path, float& cost, bool* navigable=nullptr)
    {
        if (navigable) *navigable=false;
        if (!ai::spread::Route(member, point, path, cost, 1.5f)) return false;
        if (navigable) *navigable=true;
        // DetectOrAttack compares center distance (DIST_CALC_NONE) with
        // GetAttackDistance; adding bounding radii here double-counted clearance.
        float const clearance = boss->GetAttackDistance(member) + 3.0f;
        for (std::size_t i = 1; i < path.size(); ++i)
        {
            auto const a = path[i-1], b = path[i];
            float const vx = b.x-a.x, vy = b.y-a.y;
            float const length = vx*vx+vy*vy;
            float const t = length > 0.001f ? std::max(0.0f, std::min(1.0f,
                ((boss->GetPositionX()-a.x)*vx+(boss->GetPositionY()-a.y)*vy)/length)) : 0.0f;
            float const dx = a.x+t*vx-boss->GetPositionX(), dy = a.y+t*vy-boss->GetPositionY();
            if (dx*dx+dy*dy < clearance*clearance) return false;
        }
        return true;
    }
    inline bool EntryReady(PlayerbotAI* ai, Unit* target)
    {
        Player* tank = ai ? ai->GetBot() : nullptr;
        if (!tank || !target || target->GetTypeId()!=TYPEID_UNIT || !tank->GetGroup()
            || !PlayerbotAI::IsTank(tank) || tank->GetGroup()->GetLeaderGuid()!=tank->GetObjectGuid()
            || !partypos::IsBossLike(target) || target->IsInCombat()) return true;
        auto profiles = ai::spread::Profiles();
        auto rule = profiles.find({tank->GetMapId(),target->GetEntry()});
        if (rule==profiles.end()) return true;
        Creature* boss = static_cast<Creature*>(target);
        std::lock_guard<std::mutex> lock(ai::spread::Mutex());
        Entry& entry = Entries()[tank->GetGroup()->GetId()];
        if (entry.boss!=boss->GetObjectGuid() || entry.instance!=tank->GetInstanceId())
        {
            entry=Entry(); entry.boss=boss->GetObjectGuid(); entry.instance=tank->GetInstanceId();
        }
        uint32 const now=WorldTimer::getMSTime();
        if (entry.points.empty() && (!entry.attemptedAt || WorldTimer::getMSTimeDiff(entry.attemptedAt,now)>5000))
        {
            entry.attemptedAt=now ? now : 1;
            sLog.outError("[BOSS-ENTRY] phase=planning leader=%u group=%u inst=%u entry=%u",tank->GetGUIDLow(),tank->GetGroup()->GetId(),tank->GetInstanceId(),boss->GetEntry());
            auto const center=rule->second.center;
            float const approach=std::atan2(tank->GetPositionY()-center.y,tank->GetPositionX()-center.x);
            for (GroupReference* ref=tank->GetGroup()->GetFirstMember();ref;ref=ref->next())
            {
                Player* member=ref->getSource();
                if (!member || member==tank || !member->IsAlive() || !member->IsInWorld()
                    || !member->IsInMap(tank) || !member->GetPlayerbotAI()) continue;
                unsigned pass[6]={0,0,0,0,0,0};
                float best=1.0e9f; ai::spread::Point chosen; bool found=false;
                // Score both wall sides, favour the same side for the whole party.
                // Every candidate must be next to real collision and its entire
                // navmesh path must remain outside the boss's body-aggro radius.
                for (int side : {1,-1}) for (int a=4;a<=16;++a) for (int radius=26;radius<=42;radius+=2)
                {
                    float const angle=approach+side*(a*0.1f);
                    ai::spread::Point p=center;
                    p.x+=radius*std::cos(angle);p.y+=radius*std::sin(angle);
                    float const forward=(p.x-center.x)*std::cos(approach)+(p.y-center.y)*std::sin(approach);
                    float const entrance=std::hypot(tank->GetPositionX()-center.x,tank->GetPositionY()-center.y);
                    if (forward>entrance-6.0f || radius>rule->second.geometry.radiusMax+8.0f) continue;
                    ++pass[0];
                    p.footprint=member->GetObjectBoundingRadius();p.tag=member->GetGUIDLow();
                    float ground=p.z;
                    if (!partypos::TerrainOK(member->GetMap(),p.z,p.x,p.y,ground)) continue;
                    ++pass[1];
                    p.z=ground;
                    if (!ai::spread::ClearBody(member->GetMap(),p) || !partypos::SafeFromHazards(member,p.x,p.y)) continue;
                    ++pass[2];
                    bool wall=false;
                    for (unsigned direction=0;direction<8 && !wall;++direction)
                    {
                        float const ray=direction*ai::spread::Pi/4;
                        wall=!member->GetMap()->IsInLineOfSight(p.x,p.y,p.z+1,
                            p.x+3*std::cos(ray),p.y+3*std::sin(ray),p.z+1,false);
                    }
                    if (!wall) continue;
                    ++pass[3];
                    Movement::PointsArray path;float cost;bool navigable=false;
                    bool safe=SafeRoute(member,boss,p,path,cost,&navigable);
                    if (navigable) ++pass[4];
                    if (!safe) continue;
                    ++pass[5];
                    float crowd=0;
                    for(auto const& assigned:entry.points)
                        crowd+=std::max(0.0f,2.0f-ai::spread::Distance(p,assigned.second))*10.0f;
                    float const score=cost+float(side<0 ? 8 : 0)+std::fabs(float(a)-9)*2+crowd;
                    if (score<best) {best=score;chosen=p;found=true;}
                }
                if (found)
                {
                    entry.points[member->GetGUIDLow()]=chosen;
                    sLog.outError("[BOSS-ENTRY] phase=assigned inst=%u boss=%u guid=%u xyz=%.2f,%.2f,%.2f cost=%.2f",
                        tank->GetInstanceId(),boss->GetEntry(),member->GetGUIDLow(),chosen.x,chosen.y,chosen.z,best);
                }
                else sLog.outError("[BOSS-ENTRY] phase=no-safe-wall inst=%u boss=%u guid=%u geometry=%u terrain=%u body=%u wall=%u nav=%u safe=%u aggro=%.2f",tank->GetInstanceId(),boss->GetEntry(),member->GetGUIDLow(),pass[0],pass[1],pass[2],pass[3],pass[4],pass[5],boss->GetAttackDistance(member));
            }
        }
        bool ready=true;
        for (GroupReference* ref=tank->GetGroup()->GetFirstMember();ref;ref=ref->next())
        {
            Player* member=ref->getSource();
            if (!member || member==tank || !member->IsAlive() || !member->IsInWorld()
                || !member->IsInMap(tank) || !member->GetPlayerbotAI()) continue;
            auto point=entry.points.find(member->GetGUIDLow());
            if (point==entry.points.end() || ai::spread::Distance(ai::spread::At(member),point->second)>1.5f) ready=false;
        }
        return ready;
    }
    inline bool MoveEntry(PlayerbotAI* ai, bool& reserved)
    {
        reserved=false;
        Player* bot=ai ? ai->GetBot() : nullptr;
        if (!bot || !bot->GetGroup() || bot->IsInCombat()) return false;
        Player* leader=bot->GetMap()->GetPlayer(bot->GetGroup()->GetLeaderGuid());
        if (!leader || leader==bot || !PlayerbotAI::IsTank(leader) || !leader->GetPlayerbotAI()) return false;
        ai::PullStrategy* pull=ai::PullStrategy::Get(leader->GetPlayerbotAI());
        Unit* target=pull && pull->IsPullPendingToStart() ? pull->GetTarget() : nullptr;
        if (!target || target->IsInCombat()) return false;
        (void)EntryReady(leader->GetPlayerbotAI(),target);
        std::lock_guard<std::mutex> lock(ai::spread::Mutex());
        auto e=Entries().find(bot->GetGroup()->GetId());
        if (e==Entries().end() || e->second.boss!=target->GetObjectGuid()) return false;
        MotionMaster::MovementScope movementOwner(*bot->GetMotionMaster(), MovementOwner::Opening);
        if (!bot->GetMotionMaster()->ReserveBotMovement(MovementOwner::Opening)) return false;
        reserved=true;
        auto point=e->second.points.find(bot->GetGUIDLow());
        if (point==e->second.points.end())
        { bot->GetMotionMaster()->HoldBotPosition(MovementOwner::Opening); return true; } // no safe route: hold
        if (ai::spread::Distance(ai::spread::At(bot),point->second)<=1.5f)
        { if(bot->IsMoving())ai->StopMoving();return false; }
        if (!ai->CanMove() || bot->IsNonMeleeSpellCasted(false,false,true)) return true;
        uint32 const now=WorldTimer::getMSTime();uint32& moved=e->second.movedAt[bot->GetGUIDLow()];
        if (bot->IsMoving() && moved && WorldTimer::getMSTimeDiff(moved,now)<1500) return true;
        Movement::PointsArray path;float cost;
        if (!SafeRoute(bot,static_cast<Creature*>(target),point->second,path,cost)) return true;
        moved=now ? now : 1;
        bot->GetMotionMaster()->MovePath(path,FORCED_MOVEMENT_RUN,false,false);
        return true;
    }
}
