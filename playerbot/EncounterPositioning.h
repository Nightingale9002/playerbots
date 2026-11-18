#pragma once
// ---------------------------------------------------------------------------
// [2026-11-19] 遭遇位置（encounter positioning）通用执行层。
// 从 DpsFsm.cpp 抽出的两段位置代码：
//   · ApplyEncounterSpread()  -> 本文件 → Spread()（通用分散执行，逐字保留）
//   · MaidenTankWake()        -> playerbot/MaidenPositionMechanic.h（副本专用识别）
//
// FSM 只认这里的通用接口（Result / TickMechanic / TickBase），不再有 Boss 专用分支；
// 节流时间戳从 BotMem 解耦成 uint32&（存储仍由调用方的 BotMem 提供，
// 这样执行层不需要知道 FSM 的记忆结构）。
//
// Result 语义：
//   ownsPosition —— 本 tick 这个人的站位已由"机制"或"基础分散"决定
//                   （FSM 跳过 TryBossMechanicDecision 与后续站位修正）；
//   consumesTick —— 本 tick 的施法/旋转让位（FSM 直接 hold 并 return true）。
// ---------------------------------------------------------------------------
#include "playerbot/playerbot.h"
#include "playerbot/EncounterSpread.h"
#include "playerbot/PullbackSafety.h"
#include "playerbot/MaidenPositionMechanic.h"
#include "Movement/MoveSplineInit.h"
#include "Movement/MoveSpline.h"
#include "Maps/Map.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace ai
{
    namespace encounterposition
    {
        struct Result
        {
            bool ownsPosition = false;
            bool consumesTick = false;
        };

        // 通用分散执行：原 DpsFsm.cpp → ApplyEncounterSpread()，行为逐字保留。
        //   assigned  —— 是否真的拿到槽位（对应原出参 assigned）；
        //   返回值    —— 本 tick 的移动/旋转是否已被占用（对应原 bool 返回）。
        //   adjustAt  —— 上一次挪位的节流时间戳（原 BotMem::spreadAdjustAt）；
        //   logAt     —— [SPREAD-MOVE] 审计日志节流（原 BotMem::spreadLogAt）。
        // 忏悔导致的"身体冻结"不走这里的硬编码光环：统一问圣女机制
        // （maiden::BlocksBaseMovement），Boss/光环识别只留在副本专用文件里。
        inline bool Spread(PlayerbotAI* ai, Player* bot, uint32& adjustAt, uint32& logAt, bool& assigned)
        {
            assigned = false;
            if (!bot || !ai || !ai->CanMove() || maiden::BlocksBaseMovement(bot)) return false;
            uint32 const now = WorldTimer::getMSTime();
            ai::spread::Point destination;
            ai::spread::Profile profile;
            if (!ai::spread::Slot(bot,destination,profile)) return false;
            assigned = true;
            float const distance = ai::spread::Distance(ai::spread::At(bot),destination);
            auto trace=[&](char const* reason)
            {
                if(!std::getenv("BOT_KARA_AUDIT") || !bot)return;
                uint32 const stamp=WorldTimer::getMSTime();uint32& at=logAt;
                if(at && WorldTimer::getMSTimeDiff(at,stamp)<2000)return;
                at=stamp?stamp:1;
                G3D::Vector3 const end=bot->movespline->FinalDestination();
                sLog.outError("[SPREAD-MOVE] bot=%u tick=%u reason=%s distance=%.2f x=%.3f y=%.3f z=%.3f goalX=%.3f goalY=%.3f goalZ=%.3f endX=%.3f endY=%.3f endZ=%.3f moving=%u casting=%u",
                    bot->GetGUIDLow(),stamp,reason,distance,bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ(),
                    destination.x,destination.y,destination.z,end.x,end.y,end.z,uint32(bot->IsMoving()),uint32(bot->IsNonMeleeSpellCasted(false,false,true)));
            };
            if (distance <= profile.geometry.arrivalTolerance)
            {
                trace("arrived");
                if (bot->IsMoving()) ai->StopMoving();
                return false;
            }
            if (bot->IsNonMeleeSpellCasted(false,false,true)) {trace("casting");return false;}
            if(!PlayerbotAI::IsTank(bot) && bot->IsMoving() && !bot->movespline->Finalized()
                && (bot->movespline->FinalDestination()-G3D::Vector3(destination.x,destination.y,destination.z)).squaredLength()
                    <=profile.geometry.arrivalTolerance*profile.geometry.arrivalTolerance)
            {trace("prepared-in-flight");return true;}
            if (bot->IsMoving() && adjustAt && WorldTimer::getMSTimeDiff(adjustAt,now)<1000) {trace("in-flight");return !PlayerbotAI::IsTank(bot);}
            bool const tank = PlayerbotAI::IsTank(bot);
            Unit* tankTarget = bot->GetVictim();
            if (tank)
            {
                if (!tankTarget || tankTarget->GetVictim() != bot || !bot->CanReachWithMeleeAttack(tankTarget)) return false;
                // DPS threat admission does not own the tank's planned movement.
                // Keep tank rotation active below while bringing the boss to center.
                // Keep the next endpoint in melee reach: threat skills continue during positioning.
                float const step = std::min(1.5f, distance);
                float const dx = destination.x - bot->GetPositionX(), dy = destination.y - bot->GetPositionY();
                float const length = std::hypot(dx,dy);
                if (length < 0.1f) return false;
                destination.x = bot->GetPositionX() + dx / length * step;
                destination.y = bot->GetPositionY() + dy / length * step;
                bot->UpdateGroundPositionZ(destination.x,destination.y,destination.z);
                // A tank at the current melee boundary must cross that boundary to
                // make the boss follow. Only take this single short step; the current
                // CanReachWithMeleeAttack gate above waits for the boss before another.
                // Returning false below keeps the threat rotation running throughout.
            }
            Movement::PointsArray path; float cost;char const* routeFailure="route-denied";
            bool const routed=tank
                ? ai::spread::Route(bot,destination,path,cost,profile.geometry.arrivalTolerance,&routeFailure)
                : ai::spread::PreparedRoute(bot,destination,path,cost,&routeFailure);
            if (!routed) {trace(routeFailure);return false;}
            if (!ai::pullback::MoveAllowed(bot,destination.x,destination.y,destination.z)) {trace("pullback-denied");return false;}
            trace("launch");
            adjustAt = now ? now : 1;
            bot->GetMotionMaster()->Clear(false);
            if (tank)
            {
                Movement::MoveSplineInit movement(*bot);
                movement.MovebyPath(path);
                movement.SetFacing(tankTarget);
                movement.SetWalk(true);
                movement.SetVelocity(bot->GetSpeed(MOVE_RUN_BACK));
                movement.Launch();
            }
            else bot->GetMotionMaster()->MovePath(path,FORCED_MOVEMENT_RUN,false,false);
            return !tank;
        }

        // 副本专用临时机制（当前只有圣女唤醒）。机制只"预定位置"：真正的目标/
        // 施法循环照常跑，所以不消耗旋转 tick（与原 FSM 行为一致）。
        inline Result TickMechanic(PlayerbotAI* ai)
        {
            Result result;
            result.ownsPosition = maiden::Tick(ai);
            result.consumesTick = false;
            return result;
        }

        // 基础分散执行。ownsPosition = 已分配到槽位；
        // consumesTick = 本 tick 的移动/旋转已占用。
        inline Result TickBase(PlayerbotAI* ai, uint32& adjustAt, uint32& logAt)
        {
            Result result;
            if (!ai || !ai->GetBot()) return result;
            result.consumesTick = Spread(ai, ai->GetBot(), adjustAt, logAt, result.ownsPosition);
            return result;
        }
    }
}
