#include "playerbot/encounters/ikiss/ikiss.h"
#include "playerbot/BotMovement.h"
#include <cstring>

#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/PullbackSafety.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "MotionGenerators/MotionMaster.h"
#include "Movement/MoveSpline.h"
#include <cmath>

namespace ai::ikiss
{
    namespace
    {
        struct CacheEntry
        {
            std::vector<Pillar> pillars;
            uint32 scannedAt = 0;
        };

        std::mutex& Mutex()
        {
            static std::mutex m;
            return m;
        }

        std::map<uint64, CacheEntry>& Cache()
        {
            static std::map<uint64, CacheEntry> c;
            return c;
        }

        std::map<uint32, BotState>& States()
        {
            static std::map<uint32, BotState> s;
            return s;
        }

        uint64 CacheKey(Player* bot, Creature* boss)
        {
            return (uint64(bot->GetMapId()) << 48) ^ (uint64(bot->GetInstanceId()) << 24) ^ uint64(boss->GetGUIDLow());
        }

        float Dist2d(Point const& a, Point const& b)
        {
            float const dx = a.x - b.x, dy = a.y - b.y;
            return std::sqrt(dx * dx + dy * dy);
        }

        bool VisibleTo(Unit* viewer, Point const& p)
        {
            if (!viewer)
                return false;
            return viewer->IsWithinLOS(p.x, p.y, p.z + 1.0f, true);
        }

        bool Walkable(Player* bot, Point const& p)
        {
            std::vector<ai::pullback::Point> checked;
            return ai::pullback::MoveAllowed(bot, p.x, p.y, p.z, &checked) && !checked.empty();
        }

        // [2026-12-11 站长口径] 治疗等角色战斗中常常没有敌对 victim，柱位准入不能只认自己的
        //   目标。按"自己 → 队伍成员的 victim/攻击者"查 Boss，和 `BossStrategyHook` 同一口径，
        //   不做全场遍历。队伍里只要有人在打这个 Boss 就算进场。
        Creature* FindBoss(Player* bot)
        {
            auto asBoss = [](Unit* unit) -> Creature*
            {
                if (!unit || !unit->IsAlive() || !unit->IsInWorld()
                    || unit->GetTypeId() != TYPEID_UNIT || unit->GetEntry() != Boss)
                    return nullptr;
                return dynamic_cast<Creature*>(unit);
            };
            if (Creature* const boss = asBoss(bot->GetVictim()))
                return boss;
            for (Unit* attacker : bot->getAttackers())
                if (Creature* const boss = asBoss(attacker))
                    return boss;
            if (Group* const group = bot->GetGroup())
            {
                for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                {
                    Player* const member = ref->getSource();
                    if (!member || !member->IsAlive() || !member->IsInWorld() || !member->IsInMap(bot))
                        continue;
                    if (Creature* const boss = asBoss(member->GetVictim()))
                        return boss;
                    for (Unit* attacker : member->getAttackers())
                        if (Creature* const boss = asBoss(attacker))
                            return boss;
                }
            }
            return nullptr;
        }

        // 队员在战斗里 ⇒ 这个 bot 也按"战斗中"处理（治疗自己掉血前可能还没进 combat 标记）。
        bool PartyEngaged(Player* bot)
        {
            if (bot->IsInCombat())
                return true;
            Group* const group = bot->GetGroup();
            if (!group)
                return false;
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* const member = ref->getSource();
                if (member && member != bot && member->IsAlive() && member->IsInWorld()
                    && member->IsInMap(bot) && member->IsInCombat())
                    return true;
            }
            return false;
        }

        // 把一个候选点推到柱子外面：如果 F 到候选之间被挡，就顺着方向挪到撞击点外侧。
        Point PushOutside(Player* bot, Point const& from, Point const& dir, float wantDist)
        {
            Map* map = bot->GetMap();
            Point p{from.x + dir.x * wantDist, from.y + dir.y * wantDist, from.z};
            float x = p.x, y = p.y, z = p.z;
            if (map->GetHitPosition(from.x, from.y, from.z + 1.0f, x, y, z, 0.5f))
            {
                // 命中：把点放到撞击点外侧 0.6 码
                float const dx = x - from.x, dy = y - from.y;
                float const len = std::sqrt(dx * dx + dy * dy);
                if (len > 0.05f)
                {
                    p.x = x + dx / len * 0.6f;
                    p.y = y + dy / len * 0.6f;
                }
            }
            if (!map->GetHeightInRange(p.x, p.y, p.z, 4.0f) || p.z < from.z - 6.0f || p.z > from.z + 6.0f)
                p.z = from.z;
            return p;
        }

        // [2026-12-11 站长口径] 柱子硬编码：4 根柱子的圆心/半径（由掩护点圆拟合得出），
        //   槽位在运行时按 8 等分生成（半径 r+1.5），只保留可走且不在几何内的点。
        struct PillarDef { float x, y, z, r; };
        PillarDef const sPillars[] =
        {
            { 22.95f, 308.31f, 25.93f, 6.88f },   // P1 西北
            { 23.86f, 265.77f, 25.66f, 7.81f },   // P2 西南
            { 66.49f, 308.31f, 25.15f, 6.88f },   // P3 东北
            { 65.58f, 265.77f, 25.15f, 7.81f },   // P4 东南
        };

        void ScanPillars(Player* bot, Creature* /*boss*/, std::vector<Pillar>& out)
        {
            if (!bot)
                return;
            for (auto const& def : sPillars)
            {
                Pillar p;
                p.front = {def.x, def.y, def.z};
                p.radius = def.r;
                float const ring = def.r + 1.5f;
                for (int k = 0; k < 8; ++k)
                {
                    float const a = float(k) * (2.f * float(M_PI)) / 8.f;
                    Point const slot{def.x + std::cos(a) * ring,
                                     def.y + std::sin(a) * ring, def.z};
                    if (!Walkable(bot, slot))
                        continue;
                    p.slots.push_back(slot);
                }
                if (p.slots.size() >= 4)
                    out.push_back(p);
            }
        }
    }

    void EnsurePillars(Player* bot, Creature* boss)
    {
        if (!bot || !boss)
            return;
        uint64 const key = CacheKey(bot, boss);
        uint32 const now = WorldTimer::getMSTime();
        std::scoped_lock lock(Mutex());
        CacheEntry& e = Cache()[key];
        if (!e.pillars.empty() && now - e.scannedAt < 60000)
            return;
        e.pillars.clear();
        ScanPillars(bot, boss, e.pillars);
        e.scannedAt = now;
        if (!e.pillars.empty() && sLog.HasLogLevelOrHigher(LOG_LVL_DEBUG))
        {
            sLog.outDebug("[IKISS] scanned %u pillars boss=%u map=%u inst=%u",
                unsigned(e.pillars.size()), boss->GetGUIDLow(), bot->GetMapId(), bot->GetInstanceId());
            for (auto const& p : e.pillars)
                sLog.outDebug("[IKISS] pillar c=(%.2f,%.2f,%.2f) r=%.2f slots=%u",
                    p.front.x, p.front.y, p.front.z, p.radius, unsigned(p.slots.size()));
        }
    }

    void Forget(uint32 botGuid)
    {
        std::scoped_lock lock(Mutex());
        States().erase(botGuid);
    }

    bool Tick(PlayerbotAI* ai)
    {
        if (!ai)
            return false;
        Player* bot = ai->GetBot();
        if (!bot || !bot->IsInWorld() || !bot->IsAlive())
            return false;
        if (bot->GetMapId() != MapId)
            return false;
        Map* map = bot->GetMap();
        if (!map || !map->IsDungeon())
            return false;

        // 治疗在战斗里常态没有敌对 victim，准入不能只认 bot 自己的目标。
        Creature* boss = FindBoss(bot);
        if (!boss || !boss->IsAlive() || !PartyEngaged(bot))
            return false;

        EnsurePillars(bot, boss);

        uint64 const key = CacheKey(bot, boss);
        uint32 const now = WorldTimer::getMSTime();
        BotState st;
        {
            std::scoped_lock lock(Mutex());
            auto it = States().find(bot->GetGUIDLow());
            if (it != States().end())
                st = it->second;
        }

        std::vector<Pillar> pillars;
        {
            std::scoped_lock lock(Mutex());
            auto it = Cache().find(key);
            if (it == Cache().end() || it->second.pillars.empty())
                return false;
            pillars = it->second.pillars;
        }

        Point const me{bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()};
        if (!st.hasStand)
        {
            // 开怪后：选离自己最近的柱子
            unsigned best = 0;
            float bestDist = -1.f;
            for (unsigned i = 0; i < pillars.size(); ++i)
            {
                float const d = Dist2d(me, pillars[i].front);
                if (bestDist < 0.f || d < bestDist)
                {
                    bestDist = d;
                    best = i;
                }
            }
            st.pillar = best;
            st.hasStand = false;
        }
        if (st.pillar >= pillars.size())
            st.pillar = 0;
        Pillar const& pillar = pillars[st.pillar];

        bool const explosion = partypos::LiveMechanicCast(boss, ArcaneExplosion)
            || partypos::LiveMechanicCast(boss, ArcaneExplosionHeroic);

        // 每 400ms 或机制状态切换时重算一次可见性
        bool const refresh = (now - st.lastCheck) >= 400 || explosion != st.hiding;
        auto pickSlot = [&](Point const* skip) -> Point const*
        {
            Point const* best = nullptr;
            float bestDist = -1.f;
            for (auto const& slot : pillar.slots)
            {
                if ((skip && slot.x == skip->x && slot.y == skip->y)
                    || VisibleTo(boss, slot) == explosion || !partypos::SafeFromHazards(bot, slot.x, slot.y))
                    continue;
                float const d = Dist2d(me, slot);
                if (bestDist < 0.f || d < bestDist)
                {
                    bestDist = d;
                    best = &slot;
                }
            }
            return best;
        };

        if (refresh || !st.hasStand || (!explosion && !VisibleTo(boss, me)))
        {
            st.lastCheck = now;
            st.hiding = explosion;
            Point const* slot = pickSlot(nullptr);
            st.hasStand = slot != nullptr;
            if (slot) st.stand = *slot;
        }

        bool moved = false;
        if (st.hasStand && (now - st.lastMove) >= 800
            && !partypos::ReachedPoint2d(bot, st.stand.x, st.stand.y, 1.2f))
        {
            MotionMaster::MovementScope scope(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
            for (unsigned attempt = 0; attempt < 2; ++attempt)
            {
                char const* reason = nullptr;
                auto const& p = st.stand;
                moved = encounterposition::MoveToPoint(bot, {p.x, p.y, p.z}, {}, nullptr, 1.2f,
                    false, &reason, spread::RouteEnd::Exact, nullptr, false);
                if (!moved && reason && (std::strcmp(reason, "movement-owner") == 0
                    || std::strcmp(reason, "planning-deferred") == 0)) break;
                st.lastMove = now;
                if (moved || attempt || !reason || (std::strcmp(reason, "hazard-route") != 0
                    && std::strcmp(reason, "hazard-endpoint") != 0 && std::strcmp(reason, "navmesh") != 0))
                    break;
                // Only a rejected route merits another slot on this pillar.
                Point const* next = pickSlot(&p);
                if (!next) break;
                st.stand = *next;
                if (partypos::ReachedPoint2d(bot, next->x, next->y, 1.2f)) break;
            }
        }

        {
            std::scoped_lock lock(Mutex());
            States()[bot->GetGUIDLow()] = st;
        }

        if (moved && (now - st.lastLog) >= 5000)
        {
            DEBUG_LOG("[IKISS] bot=%u pillar=%u hide=%u stand=(%.1f,%.1f,%.1f) boss=(%.1f,%.1f,%.1f)",
                bot->GetGUIDLow(), st.pillar, unsigned(explosion),
                st.stand.x, st.stand.y, st.stand.z,
                boss->GetPositionX(), boss->GetPositionY(), boss->GetPositionZ());
        }
        // [2026-12-11 站长口径] 躲藏期间停手：奥爆读条窗口内整 tick 都不施法/不输出，
        //   即使已经到位（没产生移动）也要占住这个 tick。
        return moved || explosion;
    }
}
