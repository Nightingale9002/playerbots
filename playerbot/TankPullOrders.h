#pragma once

#include "playerbot/EncounterGroupRuntime.h"
#include "playerbot/strategy/generic/PullStrategy.h"
#include "Globals/ObjectAccessor.h"
#include "Groups/Group.h"
#include <algorithm>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace ai::tankorders
{
    struct Rally
    {
        bool set = false;
        float x = 0, y = 0, z = 0, radius = 4;
    };

    struct Assignment
    {
        Player* tank = nullptr;
        bool fresh = false;
        Rally rally;
    };

    struct Order
    {
        ObjectGuid owner, requester, target;
        std::string kind;
        uint32 map = 0, instance = 0, at = 0;
        bool returnToRally = false;
        Rally seed;
        bool returnStarted = false;
    };

    struct RallyState
    {
        Rally point;
        uint32 map = 0, instance = 0;
        bool configured = false;
        ObjectGuid requester;
    };

    inline std::mutex& Mutex() { static std::mutex mutex; return mutex; }
    inline std::map<uint32, std::vector<Order>>& Orders()
    {
        static std::map<uint32, std::vector<Order>> orders;
        return orders;
    }
    // [2026-12-09 站长口径] 每个坦克最近一次"到达开怪距离、开始施法"的坐标：
    //   pull 不回原位，但后续 pullback 要回到这个开怪点，所以单独持久化。
    struct PullOrigin { Rally point; uint32 map = 0, instance = 0, at = 0; };
    inline std::map<std::pair<uint32, ObjectGuid>, PullOrigin>& Origins()
    {
        static std::map<std::pair<uint32, ObjectGuid>, PullOrigin> origins;
        return origins;
    }
    inline std::map<uint32, RallyState>& Rallies()
    {
        static std::map<uint32, RallyState> rallies;
        return rallies;
    }

    inline bool InContext(Player* player, uint32 group, uint32 map, uint32 instance)
    {
        return player && player->IsInWorld() && player->IsAlive() && !player->IsBeingTeleported()
            && player->FindMap() && player->GetGroup() && player->GetGroup()->GetId() == group
            && player->GetMapId() == map && player->GetInstanceId() == instance;
    }

    inline bool Authorized(Player* tank, Player* requester)
    {
        PlayerbotAI* ai = tank ? tank->GetPlayerbotAI() : nullptr;
        return ai && (ai->GetMaster() == requester
            || tank->GetGroup()->GetLeaderGuid() == requester->GetObjectGuid());
    }

    inline bool SameMap(Order const& order, Player* bot)
    {
        return order.map == bot->GetMapId() && order.instance == bot->GetInstanceId();
    }

    inline bool ActiveReturn(std::vector<Order> const& orders, Player* bot)
    {
        return std::any_of(orders.begin(), orders.end(), [&](Order const& order)
            { return order.owner == bot->GetObjectGuid() && order.returnToRally && SameMap(order, bot); });
    }

    // Called only while Mutex is held. GUIDs keep the registry independent of
    // player object lifetime, including groups whose members change maps.
    inline void Prune(uint32 /*now*/)
    {
        for (auto group = Orders().begin(); group != Orders().end();)
        {
            auto& orders = group->second;
            orders.erase(std::remove_if(orders.begin(), orders.end(), [&](Order const& order)
            {
                Player* owner = ObjectAccessor::FindPlayer(order.owner);
                Player* requester = ObjectAccessor::FindPlayer(order.requester);
                if (!InContext(owner, group->first, order.map, order.instance)
                    || !InContext(requester, group->first, order.map, order.instance)
                    || owner->isRealPlayer() || !owner->GetPlayerbotAI() || !PlayerbotAI::IsTank(owner)) return true;
                if (!order.target) return false;
                Unit* target = owner->GetMap()->GetUnit(order.target);
                return !target || !target->IsAlive() || !target->IsInWorld() || !target->IsInMap(owner);
            }), orders.end());
            auto rally = Rallies().find(group->first);
            if (rally != Rallies().end() && !rally->second.configured)
                if (std::none_of(orders.begin(), orders.end(), [&](Order const& order)
                    { return order.returnToRally && order.map == rally->second.map && order.instance == rally->second.instance; }))
                    Rallies().erase(rally);
            if (orders.empty()) group = Orders().erase(group);
            else ++group;
        }
        for (auto rally = Rallies().begin(); rally != Rallies().end();)
            if (rally->second.configured && !InContext(ObjectAccessor::FindPlayer(rally->second.requester),
                rally->first, rally->second.map, rally->second.instance)) rally = Rallies().erase(rally);
            else ++rally;
        // 开怪点只在该坦仍在本实例内、且不超过 20 分钟时保留。
        for (auto origin = Origins().begin(); origin != Origins().end();)
        {
            Player* tank = ObjectAccessor::FindPlayer(origin->first.second);
            if (!tank || !InContext(tank, origin->first.first, origin->second.map, origin->second.instance)
                || WorldTimer::getMSTimeDiff(origin->second.at, WorldTimer::getMSTime()) > 20 * 60 * 1000)
                origin = Origins().erase(origin);
            else ++origin;
        }
    }

    inline Rally Seed(Player* requester, float radius = 4)
    {
        return {true, requester->GetPositionX(), requester->GetPositionY(), requester->GetPositionZ(), radius};
    }

    // [2026-12-09 站长口径] 自动集结点取**目标怪当时的位置**，不是下命令者或坦克自己
    //   站的位置：拉完把怪带回它自己的位置，不再把怪拖到大团/玩家脚下。
    inline Rally Seed(Unit* at, Player* requester, float radius = 4)
    {
        if (!at) return Seed(requester, radius);
        return {true, at->GetPositionX(), at->GetPositionY(), at->GetPositionZ(), radius};
    }

    struct Claim
    {
        uint64 commandId = 0;
        uint32 commandPart = 0;
        ObjectGuid owner;
    };

    inline std::map<uint32, std::map<ObjectGuid, Claim>>& Claims()
    {
        static std::map<uint32, std::map<ObjectGuid, Claim>> claims;
        return claims;
    }

    inline Assignment Assign(Player* bot, Player* requester, ObjectGuid target,
        std::string const& kind, uint64 commandId, uint32 commandPart = 0, bool returnToRally = false)
    {
        if (!bot || !bot->GetGroup() || !bot->IsInWorld() || !bot->FindMap()
            || !InContext(requester, bot->GetGroup()->GetId(), bot->GetMapId(), bot->GetInstanceId())) return {};
        uint32 const groupId = bot->GetGroup()->GetId(), now = WorldTimer::getMSTime();
        Unit* assignedTarget = target ? bot->GetMap()->GetUnit(target) : nullptr;
        // Encounter duties take precedence over proximity, including before
        // combat has created an active group runtime. Resolve before the
        // order mutex: encounter queries may consult the order registry.
        Player* planned = assignedTarget
            ? encountergroup::PlannedOwner(bot, assignedTarget->GetEntry()) : nullptr;
        std::lock_guard<std::mutex> lock(Mutex());
        Prune(now);
        Claim& claim = Claims()[groupId][requester->GetObjectGuid()];
        // Only copies of this chat delivery (or an older superseded delivery)
        // are ignored. A new command never waits for the previous fight/order.
        if (commandId < claim.commandId || (commandId == claim.commandId && commandPart <= claim.commandPart))
            return {ObjectAccessor::FindPlayer(claim.owner), false, {}};

        Unit* mob = target ? bot->GetMap()->GetUnit(target) : nullptr;
        if (target && (!mob || !mob->IsAlive() || !mob->IsInWorld() || !mob->IsInMap(bot)))
        {
            claim = {commandId, commandPart, {}};
            return {nullptr, true, {}};
        }
        auto& orders = Orders()[groupId];
        ObjectGuid previousOwner;
        if (planned) previousOwner = planned->GetObjectGuid();
        if (target)
            for (Order const& order : orders)
                if (!previousOwner && SameMap(order, bot) && order.target == target) { previousOwner = order.owner; break; }
        if (!previousOwner && mob && (kind == "pullback" || kind == "pullback go"))
            if (Unit* victim = mob->GetVictim())
                if (victim->GetTypeId() == TYPEID_PLAYER)
                {
                    Player* holder = static_cast<Player*>(victim);
                    if (InContext(holder, groupId, bot->GetMapId(), bot->GetInstanceId())
                        && !holder->isRealPlayer() && PlayerbotAI::IsTank(holder))
                        previousOwner = holder->GetObjectGuid();
                }
        Player* selected = nullptr;
        float nearest = 0;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* tank = ref->getSource();
            if (!InContext(tank, groupId, bot->GetMapId(), bot->GetInstanceId()) || tank->isRealPlayer()
                || !PlayerbotAI::IsTank(tank) || !Authorized(tank, requester)
                || !tank->IsWithinDistInMap(requester, 60.0f) || tank->hasUnitState(UNIT_STAT_STUNNED)) continue;
            if (kind == "pullback go" && !tank->IsInCombat()) continue;
            if (previousOwner && tank->GetObjectGuid() == previousOwner) { selected = tank; break; }
            float const distance = tank->GetDistance(mob ? mob : requester);
            if (!selected || distance < nearest || (distance == nearest && tank->GetGUIDLow() < selected->GetGUIDLow()))
            {
                selected = tank;
                nearest = distance;
            }
        }
        if (previousOwner && selected && selected->GetObjectGuid() != previousOwner) selected = nullptr;
        claim = {commandId, commandPart, selected ? selected->GetObjectGuid() : ObjectGuid()};
        if (!selected) return {nullptr, true, {}};

        orders.erase(std::remove_if(orders.begin(), orders.end(), [&](Order const& order)
            { return order.owner == selected->GetObjectGuid() || (target && order.target == target); }), orders.end());
        // [2026-12-06 站长口径] 两个坦克都在拉、又没有特殊职责时，把怪**拉到同一个点**，
        //   并且集结点取**最新一次拉怪命令**的位置（不是第一个）：新订单的位置覆盖旧点，
        //   仍在回位路上的坦克在下次 Sync 时读到新点。显式配置的 rally（SetRally 写 configured=true）优先。
        //   自动集结点用 configured=false 存进 Rallies()，最后一个回位订单清掉时由 Prune() 一并删除。
        // [2026-12-09 站长口径 v4] pull 与 pullback 区分：
        //   * pull / push 只是开怪，**不回原位**（pull 保持原地，push 冲进怪堆），都不产生回位订单/集结点。
        //   * pullback（回位命令）才回位，集结点 = 该坦最近一次"到达开怪距离开始施法"的位置
        //     （MarkPullOrigin 在 OnPullStarted 记录；没有记录时退回它当前坐标）。
        bool const pushOrder = (kind == "push");
        bool const pullbackOrder = (kind == "pullback" || kind == "pullback go");
        bool const returnOrder = returnToRally && pullbackOrder;
        Rally gather{};
        if (returnOrder)
        {
            PullOrigin const* origin = nullptr;
            auto it = Origins().find({groupId, selected->GetObjectGuid()});
            if (it != Origins().end() && it->second.map == bot->GetMapId()
                && it->second.instance == bot->GetInstanceId()) origin = &it->second;
            gather = origin ? origin->point : Seed(selected, 4);
        }
        else if (pushOrder)
            gather = Seed(mob, requester);
        else
            gather = Seed(selected, 4);   // pull：占位值，不回位也不建集结点
        if (returnOrder)
        {
            auto const existing = Rallies().find(groupId);
            bool const configured = existing != Rallies().end() && existing->second.configured
                && existing->second.map == bot->GetMapId() && existing->second.instance == bot->GetInstanceId();
            if (!configured)
                Rallies()[groupId] = {gather, bot->GetMapId(), bot->GetInstanceId(), false,
                    requester->GetObjectGuid()};
        }
        orders.push_back({selected->GetObjectGuid(), requester->GetObjectGuid(), target, kind,
            bot->GetMapId(), bot->GetInstanceId(), now, returnOrder, gather});
        auto const configured = Rallies().find(groupId);
        Rally const rally = configured != Rallies().end() && configured->second.configured
            && configured->second.map == bot->GetMapId() && configured->second.instance == bot->GetInstanceId()
            ? configured->second.point : orders.back().seed;
        return {selected, true, returnOrder ? rally : Rally{}};
    }

    // [2026-12-09 站长口径 v3/v4] 开怪位置 = 坦克**到达开怪距离、真正开始施法那一刻**的坐标，不是下令位置。
    //   PullStrategy::OnPullStarted() 调用：先持久化该坦的开怪点（供后续 pullback 使用），
    //   再刷新它身上已有的回位订单 seed 与未配置的共享 rally（pull 本身不回位，所以通常没有回位订单）。
    inline void MarkPullOrigin(Player* tank)
    {
        if (!tank || !tank->GetGroup() || !tank->IsInWorld() || !tank->FindMap()
            || tank->IsBeingTeleported()) return;
        uint32 const groupId = tank->GetGroup()->GetId();
        std::lock_guard<std::mutex> lock(Mutex());
        uint32 const now = WorldTimer::getMSTime();
        Prune(now);
        Rally const origin = Seed(tank, 4);
        Origins()[{groupId, tank->GetObjectGuid()}] =
            {origin, tank->GetMapId(), tank->GetInstanceId(), now};
        auto orders = Orders().find(groupId);
        if (orders == Orders().end()) return;
        bool returning = false;
        for (Order& order : orders->second)
        {
            if (order.owner != tank->GetObjectGuid() || !order.returnToRally || !SameMap(order, tank)) continue;
            order.seed = origin;
            returning = true;
        }
        if (!returning) return;
        auto rally = Rallies().find(groupId);
        if (rally == Rallies().end())
            Rallies()[groupId] = {origin, tank->GetMapId(), tank->GetInstanceId(), false,
                tank->GetObjectGuid()};
        else if (!rally->second.configured && rally->second.map == tank->GetMapId()
            && rally->second.instance == tank->GetInstanceId())
            rally->second.point = origin;
    }

    inline Player* Owner(Player* bot, Unit* mob)
    {
        if (!bot || !bot->GetGroup() || !mob || !mob->IsInMap(bot)) return nullptr;
        if (Unit* victim = mob->GetVictim())
            if (victim->GetTypeId() == TYPEID_PLAYER)
            {
                Player* player = static_cast<Player*>(victim);
                if (player->GetGroup() == bot->GetGroup() && !PlayerbotAI::IsTank(player)) return nullptr;
            }
        std::lock_guard<std::mutex> lock(Mutex());
        Prune(WorldTimer::getMSTime());
        auto group = Orders().find(bot->GetGroup()->GetId());
        if (group == Orders().end()) return nullptr;
        for (Order const& order : group->second)
            if (SameMap(order, bot) && order.target == mob->GetObjectGuid()) return ObjectAccessor::FindPlayer(order.owner);
        return nullptr;
    }

    inline Rally GetRally(Player* bot)
    {
        if (!bot || !bot->GetGroup()) return {};
        std::lock_guard<std::mutex> lock(Mutex());
        Prune(WorldTimer::getMSTime());
        uint32 const groupId = bot->GetGroup()->GetId();
        auto const rally = Rallies().find(groupId);
        if (rally != Rallies().end() && rally->second.map == bot->GetMapId()
            && rally->second.instance == bot->GetInstanceId())
        {
            // [2026-12-06 站长口径] 自动集结点始终保存**最新**一次拉怪命令的位置：
            //   只要该坦还有回位订单（哪怕已经开始回位），就用最新点，便于把几包怪收拢到一起。
            if (rally->second.configured) return rally->second.point;
            auto const group = Orders().find(groupId);
            if (group != Orders().end() && std::any_of(group->second.begin(), group->second.end(),
                [&](Order const& order)
                {
                    return order.owner == bot->GetObjectGuid() && order.returnToRally && SameMap(order, bot);
                })) return rally->second.point;
        }
        auto const group = Orders().find(groupId);
        if (group != Orders().end())
            for (Order const& order : group->second)
                if (order.owner == bot->GetObjectGuid() && order.returnToRally && SameMap(order, bot)) return order.seed;
        return {};
    }

    inline void SetRally(Player* bot, Player* requester, float radius)
    {
        if (!bot || !bot->GetGroup() || !InContext(requester, bot->GetGroup()->GetId(), bot->GetMapId(), bot->GetInstanceId())
            || !Authorized(bot, requester) || !bot->IsWithinDistInMap(requester, 60.0f)) return;
        std::lock_guard<std::mutex> lock(Mutex());
        Prune(WorldTimer::getMSTime());
        Rallies()[bot->GetGroup()->GetId()] = {Seed(requester, radius), bot->GetMapId(), bot->GetInstanceId(), true,
            requester->GetObjectGuid()};
    }

    inline void Release(Player* bot, ObjectGuid target)
    {
        if (!bot || !bot->GetGroup()) return;
        std::lock_guard<std::mutex> lock(Mutex());
        auto group = Orders().find(bot->GetGroup()->GetId());
        if (group != Orders().end())
        {
            auto& orders = group->second;
            orders.erase(std::remove_if(orders.begin(), orders.end(), [&](Order const& order)
                { return order.owner == bot->GetObjectGuid() && order.target == target; }), orders.end());
        }
        Prune(WorldTimer::getMSTime());
    }

    inline void Cancel(Player* bot)
    {
        if (!bot || !bot->GetGroup()) return;
        std::lock_guard<std::mutex> lock(Mutex());
        auto group = Orders().find(bot->GetGroup()->GetId());
        if (group != Orders().end())
        {
            auto& orders = group->second;
            orders.erase(std::remove_if(orders.begin(), orders.end(), [&](Order const& order)
                { return order.owner == bot->GetObjectGuid(); }), orders.end());
        }
        Prune(WorldTimer::getMSTime());
    }

    inline bool HasActiveReturn(Player* bot)
    {
        if (!bot || !bot->GetGroup()) return false;
        std::lock_guard<std::mutex> lock(Mutex());
        Prune(WorldTimer::getMSTime());
        auto group = Orders().find(bot->GetGroup()->GetId());
        return group != Orders().end() && ActiveReturn(group->second, bot);
    }

    inline void MarkReturning(Player* bot)
    {
        if (!bot || !bot->GetGroup()) return;
        std::lock_guard<std::mutex> lock(Mutex());
        Prune(WorldTimer::getMSTime());
        auto group = Orders().find(bot->GetGroup()->GetId());
        if (group != Orders().end())
            for (Order& order : group->second)
                if (order.owner == bot->GetObjectGuid() && order.returnToRally && SameMap(order, bot)) order.returnStarted = true;
    }

    inline bool ShouldReturn(Player* bot)
    {
        if (!bot || !bot->GetGroup()) return false;
        std::lock_guard<std::mutex> lock(Mutex());
        Prune(WorldTimer::getMSTime());
        auto group = Orders().find(bot->GetGroup()->GetId());
        return group != Orders().end() && std::any_of(group->second.begin(), group->second.end(),
            [&](Order const& order) { return order.owner == bot->GetObjectGuid() && order.returnToRally && !order.returnStarted && SameMap(order, bot); });
    }

    inline Player* Requester(Player* bot)
    {
        if (!bot || !bot->GetGroup() || !bot->FindMap()) return nullptr;
        std::lock_guard<std::mutex> lock(Mutex());
        Prune(WorldTimer::getMSTime());
        auto group = Orders().find(bot->GetGroup()->GetId());
        if (group != Orders().end())
            for (auto order = group->second.rbegin(); order != group->second.rend(); ++order)
                if (order->owner == bot->GetObjectGuid() && order->returnToRally && SameMap(*order, bot))
                    return bot->GetMap()->GetPlayer(order->requester);
        return nullptr;
    }
}
