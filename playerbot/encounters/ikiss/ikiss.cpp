#include "playerbot/encounters/ikiss/ikiss.h"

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

        void MoveTo(PlayerbotAI* ai, Point const& p)
        {
            Player* bot = ai->GetBot();
            if (!bot)
                return;
            MotionMaster::MovementScope scope(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
            if (!bot->GetMotionMaster()->CanChangeMovement())
                return;
            std::vector<ai::pullback::Point> checked;
            if (!ai::pullback::MoveAllowed(bot, p.x, p.y, p.z, &checked) || checked.empty())
                return;
            if (checked.size() >= 2)
            {
                Movement::PointsArray path;
                for (auto const& pt : checked)
                    path.emplace_back(pt.x, pt.y, pt.z);
                ai::botmove::MovePathTo(bot, path);
            }
            else
                ai::botmove::MovePointTo(bot, p.x, p.y, p.z);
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

        void ScanPillars(Player* bot, Creature* boss, std::vector<Pillar>& out)
        {
            Map* map = bot->GetMap();
            if (!map)
                return;
            float const bx = boss->GetPositionX(), by = boss->GetPositionY(), bz = boss->GetPositionZ();

            struct Hit { float x, y, z, dist, angle; };
            std::vector<Hit> hits;
            for (int i = 0; i < 144; ++i)
            {
                float const a = float(i) * (2.f * float(M_PI)) / 144.f;
                float x = bx + std::cos(a) * 34.f;
                float y = by + std::sin(a) * 34.f;
                float z = bz + 1.5f;
                if (!map->GetHitPosition(bx, by, bz + 1.5f, x, y, z, 0.5f))
                    continue;
                float const d = std::sqrt((x - bx) * (x - bx) + (y - by) * (y - by));
                if (d < 3.f || d > 30.f)
                    continue;
                hits.push_back({x, y, z, d, a});
            }
            if (hits.empty())
                return;

            // 按角度间隔聚类（相邻射线命中距离也接近才算同一根柱子）
            std::vector<std::vector<Hit>> groups;
            for (auto const& h : hits)
            {
                bool placed = false;
                for (auto& g : groups)
                {
                    Hit const& last = g.back();
                    float const dd = std::fabs(h.dist - last.dist);
                    float const ad = std::fabs(h.angle - last.angle);
                    if (dd <= 3.5f && ad <= 0.16f)
                    {
                        g.push_back(h);
                        placed = true;
                        break;
                    }
                }
                if (!placed)
                    groups.push_back({h});
            }

            // 只保留至少 3 条射线命中的簇（墙角/柱子），并取距离最短的点作为正面点
            for (auto& g : groups)
            {
                if (g.size() < 3)
                    continue;
                Hit const* best = &g.front();
                for (auto const& h : g)
                    if (h.dist < best->dist)
                        best = &h;
                Pillar p;
                p.front = {best->x, best->y, best->z};
                // 8 个槽位：绕正面点每 45°，初始 2.0 码，被挡则外推
                for (int k = 0; k < 8; ++k)
                {
                    float const a = float(k) * (2.f * float(M_PI)) / 8.f;
                    Point dir{std::cos(a), std::sin(a), 0.f};
                    Point slot = PushOutside(bot, p.front, dir, 2.0f);
                    if (Dist2d(slot, p.front) > 6.0f)
                        continue;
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
        if (!e.pillars.empty())
            sLog.outString("[IKISS] scanned %u pillars boss=%u map=%u inst=%u",
                unsigned(e.pillars.size()), boss->GetGUIDLow(), bot->GetMapId(), bot->GetInstanceId());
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
        if (!bot || !bot->IsInWorld() || !bot->IsAlive() || !bot->IsInCombat())
            return false;
        if (bot->GetMapId() != MapId)
            return false;
        Map* map = bot->GetMap();
        if (!map || !map->IsDungeon())
            return false;

        Unit* victim = bot->GetVictim();
        if (!victim || victim->GetEntry() != Boss)
            return false;
        Creature* boss = dynamic_cast<Creature*>(victim);
        if (!boss || !boss->IsAlive())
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
        auto pickSlot = [&](bool wantVisible, Point const& from) -> Point const*
        {
            Point const* best = nullptr;
            float bestDist = -1.f;
            for (auto const& slot : pillar.slots)
            {
                bool const visible = VisibleTo(boss, slot);
                if (visible != wantVisible)
                    continue;
                float const d = Dist2d(from, slot);
                if (bestDist < 0.f || d < bestDist)
                {
                    bestDist = d;
                    best = &slot;
                }
            }
            return best;
        };

        if (refresh)
        {
            st.lastCheck = now;
            st.hiding = explosion;
            if (explosion)
            {
                if (Point const* hide = pickSlot(false, me))
                    st.stand = *hide;        // 临时把目标记在 stand，读完后再选可见点
            }
            else
            {
                if (Point const* vis = pickSlot(true, me))
                    st.stand = *vis;
            }
            st.hasStand = true;
        }

        // 自己站的位置已经卡住视线（Boss 闪现等）→ 临时找一次可见槽
        if (!explosion && !VisibleTo(boss, me))
        {
            if (Point const* vis = pickSlot(true, me))
                st.stand = *vis;
        }

        bool moved = false;
        if (st.hasStand && (now - st.lastMove) >= 800)
        {
            Point const target = st.stand;
            bool const needMove = Dist2d(me, target) > 1.2f;
            if (needMove && Walkable(bot, target))
            {
                MoveTo(ai, target);
                st.lastMove = now;
                moved = true;
            }
        }

        {
            std::scoped_lock lock(Mutex());
            States()[bot->GetGUIDLow()] = st;
        }

        if (moved && (now - st.lastLog) >= 5000)
        {
            sLog.outString("[IKISS] bot=%u pillar=%u hide=%u stand=(%.1f,%.1f,%.1f) boss=(%.1f,%.1f,%.1f)",
                bot->GetGUIDLow(), st.pillar, unsigned(explosion),
                st.stand.x, st.stand.y, st.stand.z,
                boss->GetPositionX(), boss->GetPositionY(), boss->GetPositionZ());
        }
        return moved;
    }
}
