#pragma once
#include "playerbot/EncounterGroupRuntime.h"
#include "playerbot/encounters/akilzon/akilzon.h"
#include "playerbot/encounters/magtheridon/magtheridon.h"
#include "playerbot/TankPullOrders.h"

// ============================================================================
// [2026-11-20 站长口径·双坦分流] 双坦队伍里"一只目标归一名坦克"的**唯一判据**。
// ----------------------------------------------------------------------------
// 病根（云端实证：卡拉赞 map=532，午夜 16151 与 Attumen 15550 的 SWING victim 全是同一
//   名坦克 Elyndria，另一名坦克 Ceevea 整场 onme=0）：
//   三处坦克侧"选目标/嘲讽接手"都写了同一条**无条件**规则 —— "这只怪现在的 victim 是
//   另一名活着的坦克 ⇒ 我不碰"。它挡住了"两个坦抢同一只"，却没处理**反过来**的情况：
//   一名坦克先手把两只都拉住了，另一名坦克就被这条规则永远挡在外面 ⇒ 两只怪的 victim
//   始终是同一个人。缺的判据是"那名坦克手里已经有几只"：
//     · 队友坦只拉着 1 只 ⇒ 不碰（原行为，防互抢）；
//     · 队友坦已经拉着 >= kOverload 只 ⇒ 他超载，我**接一只**过来（这才是分流）；
//     · 我手里已经有 >= 1 只、而队里还有**空着的**坦克 ⇒ 新目标先让给他（最多
//       kGiveWayMs；他不动我再自己上，绝不把怪晾着）。
// 判据只用"队伍里别的坦克是否已经在拉这只 / 手里几只"，**没有任何 boss id 或地图 id**。
// 单坦（或队友坦不在附近）时 `HasPeerTankNear()` 为空 ⇒ 每条判据都返回"照旧"，行为不变。
// ============================================================================

#include "playerbot/playerbot.h"
#include "Groups/Group.h"
#include "Log/Log.h"
#include "Util/Timer.h"      // WorldTimer::getMSTime / getMSTimeDiff（[TANK-SPLIT] 节流）

#include <cstdint>
#include <algorithm>
#include <map>
#include <mutex>
#include <vector>

namespace tanksplit
{
    constexpr float kMinimumThreatLead = 1000.0f;
    constexpr float  kPeerRange     = 45.0f;     // "队友坦在附近"的半径（计数与让位用）
    constexpr int    kOverload      = 2;         // 一个坦同时拉着 >=2 只 ⇒ 该分一只出去
    constexpr uint32 kGiveWayMs     = 8000;      // 空着的队友坦最多等这么久，超时我自己上
    constexpr uint32 kLogIntervalMs = 10000;     // [TANK-SPLIT] 同一 (bot,target) 的节流

    struct PullPlan
    {
        ObjectGuid puller, holder, target, requester, healer;
        std::vector<ObjectGuid> oldPack;
        uint32 map = 0, instance = 0, at = 0;
        bool handoff = false, started = false, sharedHealer = false;
    };

    inline std::mutex& PullPlanMutex() { static std::mutex mutex; return mutex; }
    inline std::map<uint32, PullPlan>& PullPlans() { static std::map<uint32, PullPlan> plans; return plans; }

    inline PullPlan GetPullPlan(Player* bot, bool includeExpired = false)
    {
        if (!bot || !bot->IsInWorld() || bot->IsBeingTeleported() || !bot->FindMap() || !bot->GetGroup()) return {};
        std::lock_guard<std::mutex> lock(PullPlanMutex());
        auto& plans = PullPlans();
        auto it = plans.find(bot->GetGroup()->GetId());
        if (it == plans.end()) return {};
        PullPlan const& plan = it->second;
        if (!includeExpired && WorldTimer::getMSTimeDiff(plan.at, WorldTimer::getMSTime()) >= 45000) return {};
        if (plan.map != bot->GetMapId() || plan.instance != bot->GetInstanceId()) return {};
        return plan;
    }

    inline void SetPullPlan(Player* bot, PullPlan const& plan)
    {
        if (!bot || !bot->GetGroup()) return;
        std::lock_guard<std::mutex> lock(PullPlanMutex());
        auto& plans = PullPlans();
        uint32 const now = WorldTimer::getMSTime();
        for (auto it = plans.begin(); it != plans.end();)
            if (WorldTimer::getMSTimeDiff(it->second.at, now) >= 45000) it = plans.erase(it);
            else ++it;
        if (plan.target) plans[bot->GetGroup()->GetId()] = plan;
        else plans.erase(bot->GetGroup()->GetId());
    }

    // Explicit merge assignments supersede automatic load balancing. Otherwise
    // the newly freed tank immediately taunts its old enemies back again.
    inline Player* PullOwner(Player* bot, Unit* mob)
    {
        if (!bot || !mob) return nullptr;
        return ai::tankorders::Owner(bot, mob);
    }

    inline float ThreatLead(Unit const& mob, Unit const& tank)
    {
        float ownThreat = 0.0f;
        float rivalThreat = 0.0f;
        for (HostileReference const* ref : mob.getThreatManager().getThreatList())
        {
            if (ref->getUnitGuid() == tank.GetObjectGuid())
                ownThreat = ref->getThreat();
            else if (ref->getThreat() > rivalThreat)
                rivalThreat = ref->getThreat();
        }
        return ownThreat - rivalThreat;
    }

    inline bool HasSecuredMob(Unit const& mob, Unit const& tank, float lead)
    {
        return mob.GetVictim() == &tank && lead >= kMinimumThreatLead;
    }

    // 一只目标该不该由我去拉；以及"该由谁拉"。
    //   take  = true  ⇒ 我可以去拉 / 继续拉（why = assigned，owner = 我从谁手里接的，0 = 无）
    //   take  = false ⇒ 让给队友坦（why = taken-by-peer，owner = 那名坦克）
    //   why   = single-tank ⇒ 队里没有第二个在附近的活坦（行为与改动前完全一致）
    struct Verdict
    {
        bool    take  = true;
        Player* owner = nullptr;
        char const* why = "assigned";
    };

    inline bool UsableTank(Player* p)
    {
        return p && p->IsInWorld() && p->IsAlive() && PlayerbotAI::IsTank(p);
    }

    inline bool SameParty(Player* bot, Player* other)
    {
        if (!bot || !other)
            return false;
        Group* group = bot->GetGroup();
        return group && other->GetGroup() == group;
    }

    // 这只怪现在**被另一名活着的队友坦拉着** ⇒ 返回那名坦克；否则 nullptr。
    // 只看 victim（"正在拉"），不看威胁表：威胁最高但怪在打别人时那是"丢仇恨"，
    // 谁接都算救场（原逻辑也允许），不该被分流判据挡掉。
    inline Player* HeldByPeer(Player* bot, Unit* mob)
    {
        if (!bot || !bot->IsInWorld() || !mob)
            return nullptr;
        Unit* victim = mob->GetVictim();
        if (!victim || victim == bot || victim->GetTypeId() != TYPEID_PLAYER)
            return nullptr;
        Player* holder = static_cast<Player*>(victim);
        if (!UsableTank(holder) || !SameParty(bot, holder) || holder->GetMapId() != bot->GetMapId())
            return nullptr;
        return holder;
    }

    // 这名坦克"手里有几只"：正在打它的活怪数（附近 kPeerRange 内）。
    // 用 `Unit::getAttackers()`（= victim 指向它的单位集合），与
    // `DungeonTankEngageAction` 找"谁在砍队友"用的是同一份数据，不额外扫描地图。
    inline int HeldCount(Player* bot, Player* tank)
    {
        if (!bot || !tank || !bot->IsInWorld())
            return 0;
        int n = 0;
        for (Unit* u : tank->getAttackers())
        {
            if (!u || !u->IsAlive() || !u->IsInWorld())
                continue;
            if (u->GetTypeId() != TYPEID_UNIT || u->GetMapId() != bot->GetMapId())
                continue;
            if (!bot->IsWithinDistInMap(u, kPeerRange))
                continue;
            ++n;
        }
        return n;
    }

    // 队里是否有"在附近的、活着的另一名坦克"（单坦/队友坦不在 ⇒ false = 原行为）。
    inline bool HasPeerTankNear(Player* bot)
    {
        if (!bot || !bot->IsInWorld())
            return false;
        Group* group = bot->GetGroup();
        if (!group)
            return false;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || member == bot || !UsableTank(member))
                continue;
            if (member->GetMapId() != bot->GetMapId())
                continue;
            if (bot->GetDistance(member) > kPeerRange)
                continue;
            return true;
        }
        return false;
    }

    // 队里"现在手里一只都没有"的队友坦（最近的那名）。只作为**让位**目标。
    inline Player* IdlePeerTank(Player* bot)
    {
        if (!bot || !bot->IsInWorld())
            return nullptr;
        Group* group = bot->GetGroup();
        if (!group)
            return nullptr;
        Player* best = nullptr;
        float bestDist = kPeerRange + 1.0f;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || member == bot || !UsableTank(member))
                continue;
            if (member->GetMapId() != bot->GetMapId())
                continue;
            float const d = bot->GetDistance(member);
            if (d > kPeerRange || d >= bestDist)
                continue;
            if (HeldCount(bot, member) > 0)
                continue;
            bestDist = d;
            best = member;
        }
        return best;
    }

    // [TANK-SPLIT] 节流日志：同一 (bot,target) kLogIntervalMs 一条。
    //   why = assigned（我去拉 / 从 owner 手里接）/ taken-by-peer（让给 owner，包括
    //   "owner 空着、本 tick 把这只交给他"）/ single-tank（队里没有第二个近处活坦）。
    inline void LogSplit(Player* bot, Unit* mob, char const* why, Player* owner)
    {
        if (!bot || !mob)
            return;
        static thread_local std::map<uint64, uint32> lastAt;
        uint32 const raw = WorldTimer::getMSTime();
        uint32 const now = raw ? raw : 1;
        uint64 const key = (uint64(bot->GetGUIDLow()) << 32) | uint64(mob->GetGUIDLow());
        uint32& last = lastAt[key];
        if (last && WorldTimer::getMSTimeDiff(last, now) < kLogIntervalMs)
            return;
        last = now;
        sLog.outError("[TANK-SPLIT] tank=%u target=%u why=%s owner=%u",
            bot->GetGUIDLow(), mob->GetGUIDLow(), why, owner ? owner->GetGUIDLow() : 0u);
    }

    // 主判据：这只目标归不归我拉。
    inline Verdict Decide(Player* bot, Unit* mob)
    {
        Verdict v;
        if (!bot || !mob)
        {
            v.take = false;
            v.why  = "taken-by-peer";
            return v;
        }
        // [2026-12-10 站长口径] **无敌/不可攻击的召唤物不需要拉**：王子斧头（17650）
        //   和地狱火中继（17645）这类目标打不死，坦克应该正常打 boss，而不是被分去拉它们。
        if (!bot->CanAttack(mob) || mob->GetEntry() == 17650)
        {
            v.take = false;
            v.why  = "invincible-summon";
            return v;
        }
        // Combat duties (including co-owners) supersede the one-tank opening
        // order. Otherwise the puller's old claim suppresses assigned tanks.
        if (ai::encountergroup::HasAssignedOwner(bot, mob))
        {
            v.owner = ai::encountergroup::Owner(bot, mob);
            v.take = v.owner == bot;
            v.why = "encounter-group-assigned";
            return v;
        }
        // Magtheridon：指派坦克存活时由上方的 encounter-group 归属裁决（各坦只拉自己的
        // 导魔者/Boss）；指派坦克死亡或失效后任意存活坦克可接手，已被另一坦拉住时仍按
        // 负载上限判据避免来回换手（magtheridon::Tick → TakeoverAdd 负责分配剩余孤儿）。
        if (ai::magtheridon::Handles(mob) && !ai::magtheridon::IgnoresFlee(mob))
        {
            if (Player* holder = HeldByPeer(bot, mob))
            {
                v.owner = holder;
                int const holderLoad = HeldCount(bot, holder);
                int const myLoad = HeldCount(bot, bot);
                v.take = holderLoad >= kOverload && myLoad + 1 < holderLoad;
                v.why = v.take ? "assigned" : "taken-by-peer";
            }
            else
            {
                v.take = true;
                v.why = "assigned";
            }
            LogSplit(bot, mob, v.why, v.owner);
            return v;
        }
        if (Player* assigned = PullOwner(bot, mob))
        {
            // Transfer threat while the outgoing tank opens the next pack.
            v.take = assigned == bot;
            v.owner = assigned;
            v.why = v.take ? "manual-pull-assigned" : "manual-pull-peer";
            return v;
        }
        if (Player* assigned = ai::akilzon::GauntletAssignedTank(bot, mob))
        {
            v.take = assigned == bot;
            v.owner = assigned;
            v.why = "gauntlet-stage-assigned";
            LogSplit(bot, mob, v.why, v.owner);
            return v;
        }
        if (Player* holder = HeldByPeer(bot, mob))
        {
            v.owner = holder;
            // The gauntlet gathers in one Consecration. Do not split an
            // already held pack merely to balance the number of enemies.
            if (ai::akilzon::GauntletActive(bot))
            {
                v.take = false;
                v.why = "gauntlet-held";
                LogSplit(bot, mob, v.why, v.owner);
                return v;
            }
            int const holderLoad = HeldCount(bot, holder);
            int const myLoad = HeldCount(bot, bot);
            // 队友坦超载（同时拉着 >=2 只）**且分完一只后我仍不比他多** ⇒ 分一只过来。
            // 条件 `myLoad + 1 < holderLoad`（不是 `<`）是为了**不来回抢**：
            //   · 0 只 vs 2 只 ⇒ 1 < 2，接（卡拉赞双目标就是这个形态）；
            //   · 1 只 vs 2 只 ⇒ 2 < 2 不成立，不接（3 只怪分 2/1 本来就是对半，再抢就成
            //     你抢我一只、我抢你一只的无限换手）；
            //   · 1 只 vs 3 只 ⇒ 2 < 3，接 ⇒ 变 2/2 后自然停手。
            if (holderLoad < kOverload || myLoad + 1 >= holderLoad)
            {
                v.take = false;
                v.why  = "taken-by-peer";
            }
            LogSplit(bot, mob, v.why, v.owner);
            return v;
        }
        if (!HasPeerTankNear(bot))
            v.why = "single-tank";
        else if (ai::akilzon::GauntletActive(bot))
        {
            Player* assigned = ai::akilzon::GauntletTank(bot);
            if (!ai::akilzon::InsideConsecration(mob, ai::akilzon::GauntletConsecration(bot)))
                for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
                {
                    Player* tank = ref->getSource();
                    if (UsableTank(tank) && tank->IsInMap(bot)
                        && (!assigned || tank->GetDistance(mob) < assigned->GetDistance(mob))) assigned = tank;
                }
            v.take = assigned == bot;
            v.owner = assigned;
            v.why = "gauntlet-pickup";
        }
        LogSplit(bot, mob, v.why, v.owner);
        return v;
    }

    inline bool AllowsPullAttack(Player* bot, Unit* mob)
    {
        if (!bot || !PlayerbotAI::IsTank(bot)) return true;
        if (mob && ai::encountergroup::HasAssignedOwner(bot, mob))
            return ai::encountergroup::Owner(bot, mob) == bot;
        Player* owner = PullOwner(bot, mob);
        // [2026-12-09 站长口径] 拉怪分工只约束开怪：目标已经被人拉住（进战斗且有
        // 受害者）时，另一个坦克必须能继续攻击、建仇恨，否则会整场发呆。
        if (owner && owner != bot) return mob && mob->IsInCombat() && mob->GetVictim();
        return !owner || owner == bot;
    }

    // 让位：我手里已经有怪、而队里还有空着的队友坦 ⇒ 这个**新**目标先交给他。
    // 只在"我对它还没有任何威胁"的新目标上调用；我自己的当前目标永远不经过这里。
    // 队友坦 kGiveWayMs 内没动手 ⇒ 返回 false（我自己拉，不把怪晾着）。
    inline bool GiveWayToIdlePeer(Player* bot, Unit* mob)
    {
        if (!bot || !mob)
            return false;
        if (ai::encountergroup::HasAssignedOwner(bot, mob)) return false;
        if (ai::akilzon::GauntletActive(bot)) return false;
        static thread_local std::map<uint32, uint32> sinceAt;   // bot guid → 第一次让位的时刻
        uint32& since = sinceAt[bot->GetGUIDLow()];
        Player* idle = nullptr;
        bool active = false;
        if (bot->IsInWorld() && HeldCount(bot, bot) > 0)
        {
            idle = IdlePeerTank(bot);
            active = (idle != nullptr);
        }
        if (!active)
        {
            since = 0;
            return false;
        }
        uint32 const raw = WorldTimer::getMSTime();
        uint32 const now = raw ? raw : 1;
        if (!since)
            since = now;
        if (WorldTimer::getMSTimeDiff(since, now) >= kGiveWayMs)
            return false;          // 等够了：队友坦没接，我自己上
        LogSplit(bot, mob, "taken-by-peer", idle);
        return true;
    }
}
