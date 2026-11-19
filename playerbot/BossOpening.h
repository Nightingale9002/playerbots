#pragma once
#include "playerbot/EncounterSpread.h"
#include "playerbot/strategy/generic/PullStrategy.h"

#include <set>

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
        // [2026-11-19] 补规划状态。原实现只在 points 为空时规划，规划产出**任何一个点**
        //   之后 points 就永久非空 ⇒ 不完整的入口计划再也不会重算：少女 kara02 实测
        //   2 名治疗停在分配点 16.0 码外、moving=0，EntryReady() 恒假，叠加拉泵每 ~2 s
        //   重置 pullStartTime ⇒ CanExecutePreparedPull() 永远为假 ⇒ 整队不入战。
        std::set<uint32> stale;              // 移动下发失败（读条中 / 无安全路线）的成员
        std::map<uint32, uint32> notReadySince; // 未到位计时（在走但很久没到 ⇒ 补规划）
        std::map<uint32, uint32> holdLogAt;  // [BOSS-ENTRY] phase=hold 日志节流（1 s/人）
        uint32 replans = 0;                  // 已发生的补规划轮数（日志用）
    };
    // 补规划周期：仍缺入口点 / 未到位 / 下发失败的成员每 5 s 重算一次（只重算这些成员，
    // 已就位成员的点保持不变；成功条件仍是"每人距其点 ≤ 1.5 码"，不跳过任何人）。
    constexpr uint32 EntryReplanMs = 5000;
    // 一直在走却迟迟不到（绕圈 / 样条被别人反复清掉）⇒ 超过这个时长也补规划。
    constexpr uint32 EntryStuckMs = 20000;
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
        // 入口点状态：与最终成功条件同一口径（每人距其点 ≤ 1.5 码）。
        auto entryPoint=[&](Player* member) -> ai::spread::Point const*
        {
            auto it=entry.points.find(member->GetGUIDLow());
            return it==entry.points.end() ? nullptr : &it->second;
        };
        // 需要（重新）规划：没点 / 没到位且停在半路 / 上一轮移动下发失败。
        //   正在走向自己的点（IsMoving）的成员不重算，避免每 5 s 把在途样条换成新点；
        //   但一直在走、超过 EntryStuckMs 还没到（绕圈 / 样条被反复清掉）同样补规划。
        auto pendingReplan=[&](Player* member)
        {
            ai::spread::Point const* point=entryPoint(member);
            if (!point) return true;
            uint32 const guid=member->GetGUIDLow();
            if (ai::spread::Distance(ai::spread::At(member),*point)<=1.5f)
            {
                entry.notReadySince.erase(guid);
                return false;
            }
            if (entry.stale.count(guid)) return true;
            if (!member->IsMoving()) return true;
            uint32& since=entry.notReadySince[guid];
            if (!since) since=now ? now : 1;
            return WorldTimer::getMSTimeDiff(since,now)>EntryStuckMs;
        };
        bool pending=false;
        uint32 pendingCount=0;
        for (GroupReference* ref=tank->GetGroup()->GetFirstMember();ref;ref=ref->next())
        {
            Player* member=ref->getSource();
            if (!member || member==tank || !member->IsAlive() || !member->IsInWorld()
                || !member->IsInMap(tank) || !member->GetPlayerbotAI()) continue;
            if (!pendingReplan(member)) continue;
            ++pendingCount;
            pending=true;
        }
        bool const initial=entry.points.empty();
        if (pending && (!entry.attemptedAt || WorldTimer::getMSTimeDiff(entry.attemptedAt,now)>EntryReplanMs))
        {
            entry.attemptedAt=now ? now : 1;
            if (!initial) ++entry.replans;
            sLog.outError("[BOSS-ENTRY] phase=%s leader=%u group=%u inst=%u entry=%u pending=%u stale=%u replans=%u",
                initial ? "planning" : "replan",tank->GetGUIDLow(),tank->GetGroup()->GetId(),
                tank->GetInstanceId(),boss->GetEntry(),pendingCount,uint32(entry.stale.size()),entry.replans);
            auto const center=rule->second.center;
            float const approach=std::atan2(tank->GetPositionY()-center.y,tank->GetPositionX()-center.x);
            for (GroupReference* ref=tank->GetGroup()->GetFirstMember();ref;ref=ref->next())
            {
                Player* member=ref->getSource();
                if (!member || member==tank || !member->IsAlive() || !member->IsInWorld()
                    || !member->IsInMap(tank) || !member->GetPlayerbotAI()) continue;
                // 补规划只重算"还没解决"的成员；已就位的人保持原来的点（不抖动）。
                if (!initial && !pendingReplan(member)) continue;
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
                    entry.stale.erase(member->GetGUIDLow());
                    entry.notReadySince.erase(member->GetGUIDLow());
                    // 新点立即下发，不受旧点 1.5 s 的"在途"节流影响。
                    entry.movedAt.erase(member->GetGUIDLow());
                    sLog.outError("[BOSS-ENTRY] phase=assigned inst=%u boss=%u guid=%u xyz=%.2f,%.2f,%.2f cost=%.2f replan=%u",
                        tank->GetInstanceId(),boss->GetEntry(),member->GetGUIDLow(),chosen.x,chosen.y,chosen.z,best,uint32(!initial));
                }
                else
                {
                    // 找不到安全点：保留旧点（不删），登记 stale 让下一轮 5 s 后重算；
                    // 绝不因此跳过该成员（否则坦克会在队伍没贴墙时开拉）。
                    entry.stale.insert(member->GetGUIDLow());
                    sLog.outError("[BOSS-ENTRY] phase=no-safe-wall inst=%u boss=%u guid=%u geometry=%u terrain=%u body=%u wall=%u nav=%u safe=%u aggro=%.2f replan=%u",tank->GetInstanceId(),boss->GetEntry(),member->GetGUIDLow(),pass[0],pass[1],pass[2],pass[3],pass[4],pass[5],boss->GetAttackDistance(member),uint32(!initial));
                }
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
        // [2026-11-19] 下发失败不再"占 tick 就完事"：
        //   ① 登记 stale ⇒ EntryReady() 在 5 s 内会从成员**当前位置**重新规划一个可达入口点
        //      （旧点只在找到新点后才覆盖，找不到就保留并继续重试）；
        //   ② 每 tick 仍会重走本函数（没有放弃标记），读条结束 / 路线恢复后自动继续；
        //   ③ 按 1 s/人 节流打 [BOSS-ENTRY] phase=hold，下一轮能直接看出卡在哪一步。
        auto hold=[&](char const* reason)
        {
            e->second.stale.insert(bot->GetGUIDLow());
            uint32& at=e->second.holdLogAt[bot->GetGUIDLow()];
            uint32 const holdNow=WorldTimer::getMSTime();
            if (!at || WorldTimer::getMSTimeDiff(at,holdNow)>=1000)
            {
                at=holdNow ? holdNow : 1;
                sLog.outError("[BOSS-ENTRY] phase=hold inst=%u entry=%u guid=%u reason=%s dist=%.2f moving=%u stale=%u",
                    bot->GetInstanceId(),target->GetEntry(),bot->GetGUIDLow(),reason,
                    ai::spread::Distance(ai::spread::At(bot),point->second),uint32(bot->IsMoving()),uint32(e->second.stale.size()));
            }
            return true;
        };
        if (!ai->CanMove()) return hold("nomove");
        if (bot->IsNonMeleeSpellCasted(false,false,true)) return hold("cast");
        uint32 const now=WorldTimer::getMSTime();uint32& moved=e->second.movedAt[bot->GetGUIDLow()];
        if (bot->IsMoving() && moved && WorldTimer::getMSTimeDiff(moved,now)<1500) return true;
        Movement::PointsArray path;float cost;
        if (!SafeRoute(bot,static_cast<Creature*>(target),point->second,path,cost)) return hold("route");
        moved=now ? now : 1;
        bot->GetMotionMaster()->MovePath(path,FORCED_MOVEMENT_RUN,false,false);
        return true;
    }
}
