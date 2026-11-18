#include "playerbot/playerbot.h"
#include "PartyPositionActions.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/EncounterSpread.h"
#include "Movement/MoveSpline.h"

using namespace ai;

bool MoveToPartySlotAction::isPossible()
{
    if (spread::OwnsPosition(bot)) return false;
    partypos::Slot slot;
    return partypos::SlotFor(bot, slot)
        && ((partypos::TankWallAssigned(bot) || partypos::TacticalSpreadAssigned(bot))
            ? std::sqrt(bot->GetDistance(slot.x, slot.y, slot.z, DIST_CALC_NONE)) > 0.25f
            : bot->GetDistance(slot.x, slot.y, slot.z) > 0.5f);
}

bool MoveToPartySlotAction::Execute(Event& event)
{
    if (spread::OwnsPosition(bot) || bot->HasAura(29768)) return false;
    partypos::Slot slot;
    if (!partypos::SlotFor(bot, slot))
        return false;

    if ((partypos::TankWallAssigned(bot) || partypos::TacticalSpreadAssigned(bot)))
    {
        if (!ai->CanMove() || bot->hasUnitState(UNIT_STAT_PROPELLED) || bot->movespline->IsFalling() || ai->IsJumping()) return false;
        G3D::Vector3 const destination(slot.x, slot.y, slot.z);
        if ((destination - G3D::Vector3(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ())).squaredLength() <= 0.0625f) return false;
        if (!bot->movespline->Finalized() && (bot->movespline->FinalDestination() - destination).squaredLength() <= 0.0625f) return true;
        PathFinder finder(bot);
        if (!finder.calculate(slot.x, slot.y, slot.z) || (finder.getPathType() & (PATHFIND_NOPATH | PATHFIND_INCOMPLETE))) return false;
        auto path = finder.getPath();
        if (path.size() < 2 || (path.back() - destination).squaredLength() > 0.0625f) return false;
        auto const hostiles = partypos::ScanHostiles(bot, 80.0f);
        for (size_t i = 1; i < path.size(); ++i)
        {
            if (!partypos::PathSafeFromHazards(bot, path[i-1].x, path[i-1].y, path[i-1].z, path[i].x, path[i].y, path[i].z)) return false;
            uint32 const samples = std::max(1u, uint32(std::ceil((path[i] - path[i-1]).length() / 0.5f)));
            for (uint32 j = 0; j <= samples; ++j)
            {
                auto const point = path[i-1] + (path[i] - path[i-1]) * (float(j) / float(samples));
                if (!partypos::SafeFromIdleHostiles(bot, point.x, point.y, hostiles)) return false;
            }
        }
        bot->GetMotionMaster()->Clear(false);
        bot->GetMotionMaster()->MovePath(path, FORCED_MOVEMENT_RUN, false, false);
        return !bot->movespline->Finalized();
    }

    // 已到安全点（0.5码内）后停止位置调整。
    if (bot->GetDistance(slot.x, slot.y, slot.z) <= 0.5f)
        return false;

    // [跑位 2026-10-18] 决策层已经保证"槽位"安全；这里对**走过去的路**再用服务端地形数据兜一次：
    //   ① 直线可走（逐段地形高度 + vmap 遮挡；穿墙/跳崖 ⇒ 不走）；
    //   ② 路上不贴近"还没参战的怪"（避免路过引怪）。
    Map* map = bot->GetMap();
    if (!map)
        return false;

    if (!partypos::PathLooksWalkable(map, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(),
                                     slot.x, slot.y, slot.z))
    {
        sLog.outDebug("[POSITION] path blocked by terrain (bot=%s) -> skip move", bot->GetName());
        return false;
    }

    std::list<Unit*> hostiles = partypos::ScanHostiles(bot, 40.0f);
    if (!hostiles.empty())
    {
        const int steps = 8;
        for (int i = 1; i <= steps; ++i)
        {
            float t = float(i) / float(steps);
            float x = bot->GetPositionX() + (slot.x - bot->GetPositionX()) * t;
            float y = bot->GetPositionY() + (slot.y - bot->GetPositionY()) * t;
            if (!partypos::SafeFromIdleHostiles(bot, x, y, hostiles))
            {
                sLog.outDebug("[POSITION] path too close to idle hostiles (bot=%s) -> skip move", bot->GetName());
                return false;
            }
        }
    }
    if (!partypos::PathSafeFromHazards(bot, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(),
                                       slot.x, slot.y, slot.z))
    {
        sLog.outDebug("[POSITION] path crosses hazard (bot=%s) -> skip move", bot->GetName());
        return false;
    }


    return MoveTo(bot->GetMapId(), slot.x, slot.y, slot.z, false, IsReaction());
}
