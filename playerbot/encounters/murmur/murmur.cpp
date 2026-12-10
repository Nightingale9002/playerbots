#include "playerbot/encounters/murmur/murmur.h"

#include "playerbot/PullbackSafety.h"
#include "Spells/SpellMgr.h"
#include "Spells/Spell.h"
#include "Entities/Creature.h"
#include "Maps/Map.h"
#include <cmath>

namespace ai::murmur
{
    namespace
    {
        // 33666 普通 / 38795 英雄：音爆的实际伤害法术（半径从这里读）
        uint32 const sBoomDamage[] = { 33666u, 38795u };

        float RawBoomRadius()
        {
            for (uint32 id : sBoomDamage)
            {
                SpellEntry const* info = sSpellTemplate.LookupEntry<SpellEntry>(id);
                if (!info)
                    continue;
                float const radius = GetSpellRadius(sSpellRadiusStore.LookupEntry(info->EffectRadiusIndex[0]));
                if (radius > 0.0f)
                    return radius;
            }
            return 30.0f;   // DBC 缺失兜底（DBC 本值 30）
        }

        bool Walkable(Player* bot, float x, float y, float z)
        {
            std::vector<ai::pullback::Point> checked;
            return ai::pullback::MoveAllowed(bot, x, y, z, &checked) && !checked.empty();
        }
    }

    float BoomEscapeRadius(Player* bot, Creature* boss)
    {
        float r = RawBoomRadius();
        if (boss)
            r += boss->GetObjectBoundingRadius();
        if (bot)
            r += bot->GetObjectBoundingRadius();
        return r + 0.75f;      // 余量
    }

    namespace
    {
        bool GroupCentroid(Player* bot, float& cx, float& cy)
        {
            float sx = 0.0f, sy = 0.0f;
            unsigned members = 0;
            if (Group* group = bot->GetGroup())
                for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                {
                    Player* member = ref->getSource();
                    if (!member || member == bot || !member->IsAlive() || !member->IsInWorld()
                        || !member->IsInMap(bot)) continue;
                    sx += member->GetPositionX();
                    sy += member->GetPositionY();
                    ++members;
                }
            if (!members)
                return false;
            cx = sx / float(members);
            cy = sy / float(members);
            return true;
        }

        // 沿给定方位角取点：先原地，再在同方位角内微调 ±10°/±20°（不换大方向）
        bool PointOnBearing(Player* bot, Creature* boss, float angle, float radius,
            float& x, float& y, float& z)
        {
            float const bx = boss->GetPositionX(), by = boss->GetPositionY();
            for (int k = 0; k <= 4; ++k)
            {
                float const nudge = (k == 0) ? 0.0f
                    : ((k % 2) ? 1.0f : -1.0f) * float((k + 1) / 2) * (float(M_PI) / 18.0f);
                float const a = angle + nudge;
                float const tx = bx + radius * std::cos(a);
                float const ty = by + radius * std::sin(a);
                float tz = bot->GetPositionZ();
                bot->UpdateGroundPositionZ(tx, ty, tz);
                if (!Walkable(bot, tx, ty, tz))
                    continue;
                float hx = tx, hy = ty, hz = tz;
                if (bot->GetMap()->GetHitPosition(bot->GetPositionX(), bot->GetPositionY(),
                    bot->GetPositionZ() + 1.0f, hx, hy, hz, 0.5f))
                    continue;
                x = tx; y = ty; z = tz;
                return true;
            }
            return false;
        }
    }

    float GroupBearing(Player* bot, Creature* boss)
    {
        if (!bot || !boss)
            return 0.0f;
        float cx = 0.0f, cy = 0.0f;
        if (!GroupCentroid(bot, cx, cy))
        {
            cx = bot->GetPositionX();
            cy = bot->GetPositionY();
        }
        float dx = cx - boss->GetPositionX(), dy = cy - boss->GetPositionY();
        if (std::hypot(dx, dy) < 0.5f)
        {
            dx = bot->GetPositionX() - boss->GetPositionX();
            dy = bot->GetPositionY() - boss->GetPositionY();
        }
        return std::atan2(dy, dx);
    }

    bool StationPoint(Player* bot, Creature* boss, float radius, float& x, float& y, float& z)
    {
        if (!bot || !boss)
            return false;
        return PointOnBearing(bot, boss, GroupBearing(bot, boss), radius, x, y, z);
    }

    bool BoomDodgePoint(Player* bot, Creature* boss, float& x, float& y, float& z)
    {
        if (!bot || !boss)
            return false;
        // [2026-12-11 站长口径] 音爆读条：直接远离 Boss（Boss→自己 的径向方位角）
        float dx = bot->GetPositionX() - boss->GetPositionX();
        float dy = bot->GetPositionY() - boss->GetPositionY();
        float const len = std::hypot(dx, dy);
        if (len < 0.1f)
        {
            float const a = GroupBearing(bot, boss);
            dx = std::cos(a);
            dy = std::sin(a);
        }
        else
        {
            dx /= len;
            dy /= len;
        }
        float const bearing = std::atan2(dy, dx);
        float const needed = BoomEscapeRadius(bot, boss);
        for (float extra = 0.0f; extra <= 10.0f; extra += 2.0f)
            if (PointOnBearing(bot, boss, bearing, needed + extra, x, y, z))
                return true;
        return false;
    }
}
