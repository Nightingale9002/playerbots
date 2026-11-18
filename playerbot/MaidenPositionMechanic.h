#pragma once
// ---------------------------------------------------------------------------
// [2026-11-19] 圣女（Maiden of Virtue）忏悔唤醒 —— 副本专用位置机制。
// 原实现：DpsFsm.cpp → MaidenTankWake()。抽出来的目的：
//   FSM 不再含任何 Boss 专用位置分支；Boss / 地图 / 光环的识别只留在本文件。
//
// 语义（与原来逐字一致）：
//   · 忏悔（Repentance）把身体冻住：基础分散执行层不得再给被冻住的人排移动
//     （BlocksBaseMovement），只有本机制能把坦克带去唤醒沉睡的治疗。
//   · 坦克先占住冻结前算出的 home 槽位，再去一名**非圣骑士**的沉睡治疗身边；
//   · 治疗一醒（不再带忏悔）立即返回 home；
//   · 机制只"预定位置"：坦克的仇恨循环与治疗的施法在移动过程中照常跑
//     （所以 Tick() 返回 true 不代表本 tick 的旋转被吃掉）。
// ---------------------------------------------------------------------------
#include "playerbot/playerbot.h"
#include "playerbot/EncounterSpread.h"
#include "playerbot/PullbackSafety.h"
#include "Movement/MoveSplineInit.h"
#include "Maps/Map.h"
#include "Entities/Creature.h"
#include <map>
#include <mutex>

namespace ai
{
    namespace encounterposition
    {
        namespace maiden
        {
            // Karazhan · Maiden of Virtue
            uint32 constexpr MAP_ID = 532;
            uint32 constexpr BOSS_ENTRY = 16457;
            uint32 constexpr REPENTANCE_AURA = 29511;

            // 忏悔期间身体被冻结：基础分散/站位修正不能再给它下发移动。
            inline bool BlocksBaseMovement(Player* bot)
            {
                return bot && bot->HasAura(REPENTANCE_AURA);
            }

            // true = 本 tick 该成员的位置由本机制拥有（FSM 让开 Boss 机制与基础站位，
            // 但不消耗旋转 tick：仇恨/治疗循环继续跑）。
            inline bool Tick(PlayerbotAI* ai)
            {
                Player* bot = ai ? ai->GetBot() : nullptr;
                if(!ai || !bot || !bot->IsInWorld() || bot->GetMapId()!=MAP_ID || !bot->GetGroup())return false;
                struct Trip
                {
                    ObjectGuid boss,driver,healer;
                    uint32 instance=0,started=0,moveAt=0;
                    bool phase=false,handled=false,returning=false,waiting=false;
                    ai::spread::Point visit,home;
                };
                static std::mutex tripMutex;
                static std::map<uint32,Trip> trips;
                Creature* maiden=nullptr;
                auto& store=bot->GetMap()->GetObjectsStore();
                for(auto it=store.begin<Creature>();it!=store.end<Creature>();++it)
                {
                    Creature* c=it->second;
                    if(c && c->GetEntry()==BOSS_ENTRY && partypos::EngagedByParty(bot,c)) {maiden=c;break;}
                }
                std::lock_guard<std::mutex> lock(tripMutex);
                Trip& trip=trips[bot->GetGroup()->GetId()];
                if(!maiden) {trip=Trip();return false;}
                if(trip.boss!=maiden->GetObjectGuid() || trip.instance!=bot->GetInstanceId())
                {
                    trip=Trip();trip.boss=maiden->GetObjectGuid();trip.instance=bot->GetInstanceId();
                }
                bool sleeping=false;
                for(GroupReference* ref=bot->GetGroup()->GetFirstMember();ref;ref=ref->next())
                {
                    Player* p=ref->getSource();
                    if(p && p->IsAlive() && p->IsInWorld() && p->IsInMap(bot) && p->HasAura(REPENTANCE_AURA))sleeping=true;
                }
                if(sleeping && !trip.phase)trip.handled=false;
                trip.phase=sleeping;
                uint32 const now=WorldTimer::getMSTime();
                bool const tank=PlayerbotAI::IsTank(bot);
                if(tank && trip.healer.IsEmpty() && sleeping && !trip.handled && maiden->GetVictim()==bot)
                {
                    Player* selected=nullptr;
                    for(GroupReference* ref=bot->GetGroup()->GetFirstMember();ref;ref=ref->next())
                    {
                        Player* p=ref->getSource();
                        if(!p || !p->IsAlive() || !p->IsInWorld() || !p->IsInMap(bot)
                            || !PlayerbotAI::IsHeal(p) || p->getClass()==CLASS_PALADIN || !p->HasAura(REPENTANCE_AURA))continue;
                        if(!selected || bot->GetDistance(p)<bot->GetDistance(selected)
                            || (bot->GetDistance(p)==bot->GetDistance(selected) && p->GetGUIDLow()<selected->GetGUIDLow()))selected=p;
                    }
                    ai::spread::Point home;ai::spread::Profile profile;
                    if(selected && ai::spread::Slot(bot,home,profile))
                    {
                        trip.driver=bot->GetObjectGuid();trip.healer=selected->GetObjectGuid();
                        trip.home=home;trip.visit=ai::spread::At(selected);trip.visit.footprint=bot->GetObjectBoundingRadius();
                        trip.started=now?now:1;trip.moveAt=0;trip.handled=true;trip.returning=false;trip.waiting=false;
                        sLog.outError("[MAIDEN-TANK-WAKE] tank=%u inst=%u phase=selected healer=%u class=%u x=%.3f y=%.3f z=%.3f homeX=%.3f homeY=%.3f homeZ=%.3f",
                            bot->GetGUIDLow(),bot->GetInstanceId(),selected->GetGUIDLow(),selected->getClass(),
                            trip.visit.x,trip.visit.y,trip.visit.z,home.x,home.y,home.z);
                    }
                }
                if(trip.healer.IsEmpty())return false;
                if(!tank)
                {
                    if(!PlayerbotAI::IsHeal(bot))return false;
                    if(bot->IsMoving())ai->StopMoving();
                    return true;
                }
                if(trip.driver!=bot->GetObjectGuid())return false;
                Unit* healer=ai->GetUnit(trip.healer);
                if(!trip.returning && (!healer || !healer->IsAlive() || !healer->IsInMap(bot) || !healer->HasAura(REPENTANCE_AURA)))
                {
                    trip.returning=true;trip.waiting=false;trip.moveAt=0;
                    sLog.outError("[MAIDEN-TANK-WAKE] tank=%u inst=%u phase=awake-return healer=%u elapsed=%u alive=%u",
                        bot->GetGUIDLow(),bot->GetInstanceId(),trip.healer.GetCounter(),
                        WorldTimer::getMSTimeDiff(trip.started,now),uint32(healer && healer->IsAlive()));
                }
                ai::spread::Point const& goal=trip.returning?trip.home:trip.visit;
                if(ai::spread::Distance(ai::spread::At(bot),goal)<=1.0f)
                {
                    if(bot->IsMoving())ai->StopMoving();
                    if(trip.returning)
                    {
                        sLog.outError("[MAIDEN-TANK-WAKE] tank=%u inst=%u phase=home healer=%u elapsed=%u",
                            bot->GetGUIDLow(),bot->GetInstanceId(),trip.healer.GetCounter(),WorldTimer::getMSTimeDiff(trip.started,now));
                        trip.healer.Clear();trip.driver.Clear();trip.returning=false;trip.waiting=false;
                        return false;
                    }
                    if(!trip.waiting)
                    {
                        trip.waiting=true;
                        sLog.outError("[MAIDEN-TANK-WAKE] tank=%u inst=%u phase=waiting healer=%u bossRange=%.2f",
                            bot->GetGUIDLow(),bot->GetInstanceId(),trip.healer.GetCounter(),healer?maiden->GetDistance(healer):0.0f);
                    }
                    return true;
                }
                if(!ai->CanMove() || bot->IsNonMeleeSpellCasted(false,false,true))return true;
                if(bot->IsMoving() && trip.moveAt && WorldTimer::getMSTimeDiff(trip.moveAt,now)<1000)return true;
                Movement::PointsArray path;float cost=0;
                if(!ai::spread::Route(bot,goal,path,cost,1.0f) || !ai::pullback::MoveAllowed(bot,goal.x,goal.y,goal.z))
                {
                    if(!trip.moveAt || WorldTimer::getMSTimeDiff(trip.moveAt,now)>=1000)
                    {
                        trip.moveAt=now?now:1;
                        sLog.outError("[MAIDEN-TANK-WAKE] tank=%u inst=%u phase=route-blocked healer=%u returning=%u",
                            bot->GetGUIDLow(),bot->GetInstanceId(),trip.healer.GetCounter(),uint32(trip.returning));
                    }
                    return true;
                }
                trip.moveAt=now?now:1;
                bot->GetMotionMaster()->Clear(false);
                bot->clearUnitState(UNIT_STAT_CHASE|UNIT_STAT_FOLLOW|UNIT_STAT_CHASE_MOVE|UNIT_STAT_FOLLOW_MOVE);
                Movement::MoveSplineInit movement(*bot);
                movement.MovebyPath(path);movement.SetFacing(maiden);movement.SetWalk(false);
                movement.Launch();
                return true;
            }
        }
    }
}
