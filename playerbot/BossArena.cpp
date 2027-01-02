#include "playerbot/playerbot.h"
#include "playerbot/encounters/kargath/kargath.h"
#include "playerbot/BossArena.h"
#include "playerbot/encounters/maiden/maiden.h"
#include "playerbot/EncounterSpread.h"
#include "AI/ScriptDevAI/include/sc_common.h"
#include "AI/ScriptDevAI/scripts/eastern_kingdoms/karazhan/karazhan.h"

namespace bossarena
{
    std::optional<Arena> Get(uint32 mapId, uint32 bossEntry)
    {
        if (mapId == ai::maiden::MapId && bossEntry == ai::maiden::BossId)
            return ai::maiden::Room();
        if (ai::kargath::Matches(mapId, bossEntry))
            return ai::kargath::Room();
        return std::nullopt;
    }

    std::optional<Arena> OccupiedBounds(Player const* bot)
    {
        if (!bot || !bot->IsInWorld()) return std::nullopt;
        auto bounds = ai::kargath::Bounds(bot);
        if (bot->GetMapId() == ai::maiden::MapId)
        {
            auto const* instance = bot->GetMap()->GetInstanceData();
            if (instance && instance->GetData(TYPE_MAIDEN) == IN_PROGRESS)
                bounds = ai::maiden::Room();
        }
        if (bounds && bounds->hasBounds && Inside(*bounds, bot->GetPositionX(), bot->GetPositionY()))
            return bounds;
        return std::nullopt;
    }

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
            bool complete = false;
            if (ai::pullback::MoveAllowed(bot, x, y, z, &checked, false, nullptr, nullptr, &complete))
                ai::pullback::ExecuteCheckedMove(bot, checked, complete);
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
                // A valid Maiden seat already leads back inside. Let the seat
                // executor own the approach instead of overwriting it with the tank hold.
                if (map->GetId()==532 && victim->GetEntry()==16457)
                {
                    ai::spread::Point seat;
                    ai::spread::Profile profile;
                    if (ai::spread::Slot(bot,seat,profile,nullptr) && Inside(*a,seat.x,seat.y)) return;
                }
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
