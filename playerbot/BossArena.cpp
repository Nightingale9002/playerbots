#include "playerbot/playerbot.h"
#include "playerbot/encounters/kargath/kargath.h"
#include "playerbot/BossArena.h"

namespace bossarena
{
    void Tick(PlayerbotAI* ai)
    {
        if (!ai)
            return;
        Player* bot = ai->GetBot();
        if (!bot || !bot->IsInWorld() || !bot->IsAlive() || !bot->IsInCombat())
            return;
        Map* map = bot->GetMap();
        if (!map || (!map->IsDungeon() && !map->IsRaid()))
            return;
        MotionMaster::MovementScope movementOwner(*bot->GetMotionMaster(), MovementOwner::Arena);
        if (!ai->CanMove() || !ai->CanMoveDuringFsmCast() || !bot->GetMotionMaster()->CanChangeMovement()) return;
        auto move = [&](float x, float y, float z)
        {
            std::vector<ai::pullback::Point> checked;
            if (!ai::pullback::MoveAllowed(bot, x, y, z, &checked)) return;
            Movement::PointsArray path;
            for (auto const& point : checked) path.emplace_back(point.x, point.y, point.z);
            if (path.size() >= 2) ai::botmove::MovePathTo(bot, path);
            else ai::botmove::MovePointTo(bot, x, y, z);
        };
        Unit* victim = bot->GetVictim();
        if (!victim)
            return;
        auto const a = Get(map->GetId(), victim->GetEntry());
        if (!a || (!a->hasHold && !a->hasBounds))
            return;

        float const px = bot->GetPositionX(), py = bot->GetPositionY(), pz = bot->GetPositionZ();

        if (a->hasBounds)
        {
            // 目标越界 ⇒ 不追
            if (!Inside(*a, victim->GetPositionX(), victim->GetPositionY())
                && !ai::kargath::Matches(map->GetId(), victim->GetEntry()))
            {
                bot->AttackStop();
                bot->SetSelectionGuid(ObjectGuid());
                return;
            }
            // 自己越界 ⇒ 拉回场地
            if (Dist2d(px, py, a->bx, a->by) > a->brad)
            {
                float const tx = a->hasHold ? a->hx : a->bx;
                float const ty = a->hasHold ? a->hy : a->by;
                float const tz = a->hasHold ? a->hz : a->bz;
                move(tx, ty, tz);
                return;
            }
        }

        auto const spreadRules = ai::spread::Profiles();
        if (spreadRules.count({map->GetId(), victim->GetEntry()})) return;
        if (!a->hasHold || !ai->IsTank(bot))
            return;

        // 坦克：偏离 hold 点就回去（允许朝向/微调：只在超容忍且未在移动时触发）
        if (Dist2d(px, py, a->hx, a->hy) > a->holdTol && !bot->IsMoving())
            move(a->hx, a->hy, a->hz);
    }
}
