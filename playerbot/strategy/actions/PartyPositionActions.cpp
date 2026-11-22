#include "playerbot/playerbot.h"
#include "PartyPositionActions.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/EncounterSpread.h"
#include "playerbot/EncounterPositioning.h"
#include "Movement/MoveSpline.h"

using namespace ai;

bool MoveToPartySlotAction::isPossible()
{
    partypos::Slot slot;
    char const* reason = nullptr;
    if (!partypos::SlotFor(bot, slot, &reason)) return false;
    // 座位：到达容差/读条门/坦克步进都在 ExecuteSeatMove() 内判定（原 Spread 语义）。
    if (reason && std::strcmp(reason, "seats") == 0) return true;
    partypos::MechanicActiveFn active = partypos::MechanicActiveProvider();
    if (active && active(bot))
    {
        // 机制槽位：inside_safe 的微调不打断读条；音爆窗口（保命移动）允许打断。
        partypos::MechanicInterruptFn mayCast = partypos::MechanicInterruptProvider();
        if (!(mayCast && mayCast(bot)) && bot->IsNonMeleeSpellCasted(false, false, true))
            return false;
        return std::sqrt(bot->GetDistance(slot.x, slot.y, slot.z, DIST_CALC_NONE)) > 0.5f;
    }
    return ((partypos::TankWallAssigned(bot) || partypos::TacticalSpreadAssigned(bot))
            ? std::sqrt(bot->GetDistance(slot.x, slot.y, slot.z, DIST_CALC_NONE)) > 0.25f
            : bot->GetDistance(slot.x, slot.y, slot.z) > 0.5f);
}

bool MoveToPartySlotAction::Execute(Event& event)
{
    if (bot->HasAura(29768)) return false;
    partypos::Slot slot;
    char const* reason = nullptr;
    if (!partypos::SlotFor(bot, slot, &reason))
        return false;

    bool const mechanicOwner = partypos::MechanicOwnsPosition(bot);
    MovementOwner const owner = reason && std::strcmp(reason, "seats") == 0 ? MovementOwner::Seat
        : mechanicOwner ? MovementOwner::Mechanic : MovementOwner::Formation;
    MotionMaster::MovementScope movementOwner(*bot->GetMotionMaster(), owner);
    if (!bot->GetMotionMaster()->ReserveBotMovement(owner)) return false;

    // 座位：单一执行入口，语义与旧 EncounterPositioning::Spread() 逐条一致
    // （到达容差/读条门/PreparedRoute/坦克步进/Route/MoveAllowed/[SPREAD-MOVE]）。
    if (reason && std::strcmp(reason, "seats") == 0)
        return encounterposition::ExecuteSeatMove(ai, bot);

    partypos::MechanicActiveFn active = partypos::MechanicActiveProvider();
    bool const mechanic = active && active(bot);
    if ((partypos::TankWallAssigned(bot) || partypos::TacticalSpreadAssigned(bot)))
    {
        if (!ai->CanMove() || bot->hasUnitState(UNIT_STAT_PROPELLED) || bot->movespline->IsFalling() || ai->IsJumping()) return false;
        G3D::Vector3 const destination(slot.x, slot.y, slot.z);
        if ((destination - G3D::Vector3(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ())).squaredLength() <= 0.0625f)
        { bot->GetMotionMaster()->HoldBotPosition(owner); return false; }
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
        bot->GetMotionMaster()->MovePath(path, FORCED_MOVEMENT_RUN, false, false);
        return !bot->movespline->Finalized();
    }

    // 已到安全点（对机制槽位用 3D 中心距；其它保持原 bounding-radius 口径）。
    if (mechanic)
    {
        partypos::MechanicInterruptFn mayCast = partypos::MechanicInterruptProvider();
        if (!(mayCast && mayCast(bot)) && bot->IsNonMeleeSpellCasted(false, false, true)) return false;
        if (std::sqrt(bot->GetDistance(slot.x, slot.y, slot.z, DIST_CALC_NONE)) <= 0.5f)
        { bot->GetMotionMaster()->HoldBotPosition(owner); return false; }
        if (!ai->CanMove()) return false;
        G3D::Vector3 const destination(slot.x,slot.y,slot.z);
        if (!bot->movespline->Finalized()
            && (bot->movespline->FinalDestination()-destination).squaredLength()<=0.25f) return true;
        // Mechanic planners validate mmap routes. Execute the shared route
        // directly instead of sending the point through ordinary travel logic.
        ai::spread::Point goal;
        goal.x=slot.x; goal.y=slot.y; goal.z=slot.z;
        Unit* prince = encounterposition::mechanics::PrinceTankWallTarget(bot);
        bool const moved = encounterposition::mechanics::MoveToPoint(bot, goal, prince, 0.5f, prince != nullptr);
        if (moved && bot->GetMapId() == 568 && mayCast && mayCast(bot))
        {
            auto const fight = encounterposition::mechanics::FindZulAmanFight(bot);
            if (fight.boss && fight.boss->GetEntry() == NPC_AKILZON)
            {
                for (auto const type : {CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL})
                    if (Spell* cast = bot->GetCurrentSpell(type); cast && cast->CanBeInterrupted())
                    {
                        uint32 const spell = cast->m_spellInfo->Id;
                        bot->InterruptSpell(type);
                        ai->SpellInterrupted(spell);
                    }
            }
        }
        return moved;
    }
    else if (bot->GetDistance(slot.x, slot.y, slot.z) <= 0.5f)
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
