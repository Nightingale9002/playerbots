#pragma once

#include "playerbot/DungeonRoute.h"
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
            { return order.returnToRally && SameMap(order, bot); });
    }

    // Called only while Mutex is held. GUIDs keep the registry independent of
    // player object lifetime, including groups whose members change maps.
    inline void Prune(uint32 now)
    {
        for (auto group = Orders().begin(); group != Orders().end();)
        {
            auto& orders = group->second;
            orders.erase(std::remove_if(orders.begin(), orders.end(), [&](Order const& order)
            {
                if (WorldTimer::getMSTimeDiff(order.at, now) >= 45000) return true;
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
    }

    inline Rally Seed(Player* requester, float radius = 4)
    {
        return {true, requester->GetPositionX(), requester->GetPositionY(), requester->GetPositionZ(), radius};
    }

    inline bool Busy(Player* tank, std::vector<Order> const& orders, uint32 now)
    {
        PullStrategy* pull = PullStrategy::Get(tank->GetPlayerbotAI());
        auto const& state = dungeonroute::StateOf(tank);
        return (pull && (pull->HasPendingManualPull() || pull->IsPlayerPullback()
                || (pull->GetOpeningMode() != PullStrategy::OpeningMode::Automatic && pull->HasTarget())))
            || state.combatPushTarget || state.manualPullbackUntil
            || std::any_of(orders.begin(), orders.end(), [&](Order const& order)
                { return order.owner == tank->GetObjectGuid() && WorldTimer::getMSTimeDiff(order.at, now) < 500; });
    }

    inline unsigned HeldCount(Player* tank)
    {
        unsigned held = 0;
        for (Unit* mob : tank->getAttackers())
            if (mob && mob->IsAlive() && mob->IsInWorld() && mob->IsInMap(tank) && mob->GetVictim() == tank)
                ++held;
        return held;
    }

    inline Assignment Assign(Player* bot, Player* requester, ObjectGuid target,
        std::string const& kind, bool returnToRally = false)
    {
        if (!bot || !bot->GetGroup() || !bot->IsInWorld() || !bot->FindMap()
            || !InContext(requester, bot->GetGroup()->GetId(), bot->GetMapId(), bot->GetInstanceId())) return {};
        uint32 const groupId = bot->GetGroup()->GetId(), now = WorldTimer::getMSTime();
        std::lock_guard<std::mutex> lock(Mutex());
        Prune(now);
        auto& orders = Orders()[groupId];
        for (Order const& order : orders)
            if (SameMap(order, bot) && order.requester == requester->GetObjectGuid() && order.target == target && order.kind == kind)
                return {ObjectAccessor::FindPlayer(order.owner), false,
                    order.returnToRally ? Rallies()[groupId].point : Rally{}};

        if (target)
        {
            Unit* mob = bot->GetMap()->GetUnit(target);
            if (!mob || !mob->IsAlive() || !mob->IsInWorld() || !mob->IsInMap(bot)) return {};
        }
        ObjectGuid previousOwner;
        if (target)
            for (Order const& order : orders)
                if (SameMap(order, bot) && order.target == target) { previousOwner = order.owner; break; }
        if (!previousOwner && target && (kind == "pullback" || kind == "pullback go"))
            if (Unit* mob = bot->GetMap()->GetUnit(target))
                if (Unit* victim = mob->GetVictim())
                    if (victim->GetTypeId() == TYPEID_PLAYER)
                    {
                        Player* holder = static_cast<Player*>(victim);
                        if (InContext(holder, groupId, bot->GetMapId(), bot->GetInstanceId())
                            && !holder->isRealPlayer() && PlayerbotAI::IsTank(holder))
                            previousOwner = holder->GetObjectGuid();
                    }
        Player* selected = nullptr;
        unsigned leastHeld = 0;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* tank = ref->getSource();
            if (!InContext(tank, groupId, bot->GetMapId(), bot->GetInstanceId()) || tank->isRealPlayer()
                || !PlayerbotAI::IsTank(tank) || !Authorized(tank, requester)
                || !tank->IsWithinDistInMap(requester, 60.0f) || tank->hasUnitState(UNIT_STAT_STUNNED)) continue;
            PlayerbotAI* ai = tank->GetPlayerbotAI();
            if (ai->HasStrategy("stay", ai->GetState())) continue;
            if (kind == "pullback go" && !tank->IsInCombat()) continue;
            if (previousOwner && tank->GetObjectGuid() == previousOwner) { selected = tank; break; }
            if (Busy(tank, orders, now)) continue;
            unsigned const held = HeldCount(tank);
            if (!selected || held < leastHeld || (held == leastHeld && tank->GetGUIDLow() < selected->GetGUIDLow()))
            {
                selected = tank;
                leastHeld = held;
            }
        }
        // An existing target assignment cannot be handed to a competing tank
        // just because its owner is temporarily unavailable for another command.
        if (!selected || (previousOwner && selected->GetObjectGuid() != previousOwner)) return {};

        bool const returning = ActiveReturn(orders, bot);
        orders.push_back({selected->GetObjectGuid(), requester->GetObjectGuid(), target, kind,
            bot->GetMapId(), bot->GetInstanceId(), now, returnToRally || returning, Seed(requester)});
        bool const sharedPull = kind == "pull" && std::count_if(orders.begin(), orders.end(),
            [&](Order const& order) { return order.kind == "pull" && SameMap(order, bot); }) >= 2;
        if (sharedPull)
            for (Order& order : orders)
                if (order.kind == "pull" && SameMap(order, bot)) order.returnToRally = true;
        if (ActiveReturn(orders, bot))
        {
            auto& rally = Rallies()[groupId];
            if (!rally.point.set || rally.map != bot->GetMapId() || rally.instance != bot->GetInstanceId())
            {
                Rally seed = orders.back().seed;
                if (sharedPull)
                    for (Order const& order : orders)
                        if (order.kind == "pull" && SameMap(order, bot)) { seed = order.seed; break; }
                rally = {seed, bot->GetMapId(), bot->GetInstanceId(), false, {}};
            }
        }
        return {selected, true, orders.back().returnToRally ? Rallies()[groupId].point : Rally{}};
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
        for (Order const& order : group->second)
            if (SameMap(order, bot))
            {
                Player* tank = ObjectAccessor::FindPlayer(order.owner);
                if (tank->GetVictim() == mob || tank->getAttackers().count(mob)) return tank;
            }
        return nullptr;
    }

    inline Rally GetRally(Player* bot)
    {
        if (!bot || !bot->GetGroup()) return {};
        std::lock_guard<std::mutex> lock(Mutex());
        Prune(WorldTimer::getMSTime());
        auto rally = Rallies().find(bot->GetGroup()->GetId());
        return rally != Rallies().end() && rally->second.map == bot->GetMapId()
            && rally->second.instance == bot->GetInstanceId() ? rally->second.point : Rally{};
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
