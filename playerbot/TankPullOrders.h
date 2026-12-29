#pragma once

#include "playerbot/EncounterGroupRuntime.h"
#include "playerbot/encounters/alar/alar.h"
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
        uint64 commandId = 0;
        uint32 commandPart = 0;
        std::vector<ObjectGuid> gathering;
        Rally party, gatherPoint;
        bool gatherAccepted = false;
    };

    struct GatherOrder
    {
        ObjectGuid owner, target;
        uint64 commandId = 0;
        uint32 commandPart = 0;
        Rally party, point;
        bool push = false;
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
    inline void Prune(uint32 now)
    {
        for (auto group = Orders().begin(); group != Orders().end();)
        {
            auto& orders = group->second;
            orders.erase(std::remove_if(orders.begin(), orders.end(), [&](Order& order)
            {
                Player* owner = ObjectAccessor::FindPlayer(order.owner);
                Player* requester = ObjectAccessor::FindPlayer(order.requester);
                if (!InContext(owner, group->first, order.map, order.instance)
                    || !InContext(requester, group->first, order.map, order.instance)
                    || owner->isRealPlayer() || !owner->GetPlayerbotAI() || !PlayerbotAI::IsTank(owner)) return true;
                if (!order.target) return order.returnToRally && WorldTimer::getMSTimeDiff(order.at, now) >= 30000;
                if (!order.gathering.empty() && order.gatherPoint.set
                    && WorldTimer::getMSTimeDiff(order.at, now) < 45000) return false;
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
            ? encountergroup::PlannedOwner(bot, assignedTarget) : nullptr;
        // [2026-12-12 站长口径] 玩家主T：议会 18831 的职责坦克是真人时，真人不在 bot 的
        //   pull 队列里；这条命令仍然交给最近的 bot 坦克，由 MaulgarOpening 的读秒把
        //   法师坦先手、猎人误导（接收者=真人）整条链跑起来。只放这一个遭遇、且战斗未开始。
        // [2026-12-25 站长口径] 真人主坦时 pull 也要进入倒数：计划坦克是真人
        // （不限于议会）时，由最近的 bot 坦克代持这条命令启动公共倒数，
        // 不让 pull 因为"真人不在 bot 队列"而静默失效。
        bool const humanCouncilPull = (assignedTarget
            && encountergroup::HumanMainTankCouncilPull(bot, assignedTarget))
            || (planned && planned->isRealPlayer());
        // Al'ar's assigned opener is on the upper gallery after ready check.
        // Keep the floor raid's distance filter for every other candidate.
        bool const galleryPull = kind == "pull" && planned && !humanCouncilPull
            && assignedTarget && assignedTarget->GetEntry() == 19514 && bot->GetMapId() == 550
            && !assignedTarget->IsInCombat() && alar::ReadyForCheck(planned, assignedTarget, false);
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
        if (planned && !humanCouncilPull) previousOwner = planned->GetObjectGuid();
        bool const groupOpening = mob && (kind == "pull" || kind == "push")
            && (!planned || humanCouncilPull);
        if (target && !groupOpening)
            for (Order const& order : orders)
                if (!previousOwner && SameMap(order, bot) && order.target == target) { previousOwner = order.owner; break; }
        if (!previousOwner && mob && (groupOpening || kind == "pullback" || kind == "pullback go"))
            if (Unit* victim = mob->GetVictim())
                if (victim->GetTypeId() == TYPEID_PLAYER)
                {
                    Player* holder = static_cast<Player*>(victim);
                    if (InContext(holder, groupId, bot->GetMapId(), bot->GetInstanceId())
                        && !holder->isRealPlayer() && PlayerbotAI::IsTank(holder)
                        && (!groupOpening || (Authorized(holder, requester)
                            && holder->IsWithinDistInMap(requester, 60.0f) && !holder->hasUnitState(UNIT_STAT_STUNNED))))
                        previousOwner = holder->GetObjectGuid();
                }
        Player* selected = nullptr;
        float nearest = 0;
        std::vector<ObjectGuid> gathering;
        Rally party = Seed(requester);
        float partyX = 0.0f, partyY = 0.0f;
        uint32 partyMembers = 0;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* tank = ref->getSource();
            if (!InContext(tank, groupId, bot->GetMapId(), bot->GetInstanceId())
                || (!returnToRally && !(galleryPull && tank == planned)
                    && !tank->IsWithinDistInMap(requester, 60.0f))) continue;
            if (!PlayerbotAI::IsTank(tank))
            {
                if (groupOpening)
                {
                    partyX += tank->GetPositionX();
                    partyY += tank->GetPositionY();
                    ++partyMembers;
                }
                continue;
            }
            if (tank->isRealPlayer() || !Authorized(tank, requester) || tank->hasUnitState(UNIT_STAT_STUNNED)) continue;
            if (kind == "pullback go" && !tank->IsInCombat()) continue;
            if (groupOpening) gathering.push_back(tank->GetObjectGuid());
            if (previousOwner)
            {
                if (tank->GetObjectGuid() == previousOwner) selected = tank;
                continue;
            }
            float const distance = tank->GetDistance(mob ? mob : requester);
            bool const preferIdle = groupOpening && !mob->IsInCombat() && selected
                && tank->IsInCombat() != selected->IsInCombat();
            if (!selected || (preferIdle ? !tank->IsInCombat()
                : distance < nearest || (distance == nearest && tank->GetGUIDLow() < selected->GetGUIDLow())))
            {
                selected = tank;
                nearest = distance;
            }
        }
        claim = {commandId, commandPart, selected ? selected->GetObjectGuid() : ObjectGuid()};
        if (!selected) return {nullptr, true, {}};

        orders.erase(std::remove_if(orders.begin(), orders.end(), [&](Order const& order)
            { return order.owner == selected->GetObjectGuid() || (target && order.target == target); }), orders.end());
        // [2026-12-06 站长口径] 两个坦克都在拉、又没有特殊职责时，把怪**拉到同一个点**，
        //   并且集结点取**最新一次拉怪命令**的位置（不是第一个）：新订单的位置覆盖旧点，
        //   仍在回位路上的坦克在下次 Sync 时读到新点。显式配置的 rally（SetRally 写 configured=true）优先。
        //   自动集结点用 configured=false 存进 Rallies()，最后一个回位订单清掉时由 Prune() 一并删除。
        // [2026-12-09 站长口径 v4]
        //   * pull / push 在目标附近接怪和合怪，只有 pullback 创建回位订单。
        // [2026-12-10 站长口径 v5] pullback 的集结点 = **下令者当时站的位置**（发送命令的位置），
        //   与 pull 是两回事：pull 开新怪就地接，不需要"回到坦克开怪点"。
        bool const pushOrder = (kind == "push");
        bool const pullbackOrder = (kind == "pullback" || kind == "pullback go");
        bool const returnOrder = returnToRally && pullbackOrder;
        Rally gather{};
        if (returnOrder)
            gather = Seed(requester, 4);          // 拉到下令位置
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
        if (partyMembers)
        {
            party.x = partyX / partyMembers;
            party.y = partyY / partyMembers;
        }
        orders.push_back({selected->GetObjectGuid(), requester->GetObjectGuid(), target, kind,
            bot->GetMapId(), bot->GetInstanceId(), now, returnOrder, gather, false,
            commandId, commandPart, std::move(gathering), party});
        auto const configured = Rallies().find(groupId);
        Rally const rally = configured != Rallies().end() && configured->second.configured
            && configured->second.map == bot->GetMapId() && configured->second.instance == bot->GetInstanceId()
            ? configured->second.point : orders.back().seed;
        return {selected, true, returnOrder ? rally : Rally{}};
    }

    inline void AcceptGather(Player* tank, ObjectGuid target, uint64 commandId, uint32 commandPart)
    {
        if (!tank->GetGroup()) return;
        std::lock_guard<std::mutex> lock(Mutex());
        auto group = Orders().find(tank->GetGroup()->GetId());
        if (group == Orders().end()) return;
        auto& orders = group->second;
        auto const accepted = std::find_if(orders.begin(), orders.end(), [&](Order const& order)
        {
            return SameMap(order, tank) && order.owner == tank->GetObjectGuid() && order.target == target
                && order.commandId == commandId && order.commandPart == commandPart && !order.gathering.empty();
        });
        if (accepted == orders.end()) return;
        if (std::any_of(orders.begin(), orders.end(), [&](Order const& order)
            { return SameMap(order, tank) && order.gatherAccepted
                && std::make_pair(order.commandId, order.commandPart) > std::make_pair(commandId, commandPart); })) return;
        auto const gathering = accepted->gathering;
        accepted->gatherAccepted = true;
        for (Order& order : orders)
            if (&order != &*accepted && SameMap(order, tank)
                && std::make_pair(order.commandId, order.commandPart) < std::make_pair(commandId, commandPart))
                order.gathering.clear();
        orders.erase(std::remove_if(orders.begin(), orders.end(), [&](Order const& order)
        {
            return SameMap(order, tank) && order.returnToRally
                && std::make_pair(order.commandId, order.commandPart) < std::make_pair(commandId, commandPart)
                && std::find(gathering.begin(), gathering.end(), order.owner) != gathering.end();
        }), orders.end());
    }

    inline GatherOrder GatherFor(Player* tank)
    {
        if (!tank->GetGroup()) return {};
        uint32 const groupId = tank->GetGroup()->GetId();
        std::lock_guard<std::mutex> lock(Mutex());
        auto group = Orders().find(groupId);
        if (group == Orders().end() || ActiveReturn(group->second, tank)) return {};
        for (Order const& order : group->second)
        {
            if (!order.gatherAccepted || !SameMap(order, tank)
                || std::find(order.gathering.begin(), order.gathering.end(), tank->GetObjectGuid()) == order.gathering.end()
                || WorldTimer::getMSTimeDiff(order.at, WorldTimer::getMSTime()) >= 45000) continue;
            Player* owner = ObjectAccessor::FindPlayer(order.owner);
            Player* requester = ObjectAccessor::FindPlayer(order.requester);
            if (!InContext(owner, groupId, order.map, order.instance)
                || !InContext(requester, groupId, order.map, order.instance) || !Authorized(tank, requester)) return {};
            return {order.owner, order.target, order.commandId, order.commandPart, order.party, order.gatherPoint,
                order.kind == "push"};
        }
        return {};
    }

    inline void UpdateGather(Player* tank, GatherOrder const& gather, Rally const& point = {})
    {
        if (!tank->GetGroup()) return;
        std::lock_guard<std::mutex> lock(Mutex());
        auto group = Orders().find(tank->GetGroup()->GetId());
        if (group == Orders().end()) return;
        for (Order& order : group->second)
            if (SameMap(order, tank) && order.owner == gather.owner && order.target == gather.target
                && order.commandId == gather.commandId && order.commandPart == gather.commandPart)
            {
                if (point.set)
                {
                    if (!order.gatherPoint.set) order.gatherPoint = point;
                }
                else
                    order.gathering.erase(std::remove(order.gathering.begin(), order.gathering.end(),
                        tank->GetObjectGuid()), order.gathering.end());
                return;
            }
    }

    // [2026-12-10 站长口径 v5] 开怪点只做记录（诊断/以后可能用），**不再改写 pullback 集结点**：
    //   pullback 的返回位置 = 下令者当时站的位置（见 Assign()），与坦克的开怪施法点无关。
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
            for (Order& order : orders)
                order.gathering.erase(std::remove(order.gathering.begin(), order.gathering.end(),
                    bot->GetObjectGuid()), order.gathering.end());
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

    // Fan out only after the opener accepted the order. Peers receive a
    // destination without an attack target, so none can start another pull.
    inline void ShareReturn(Player* bot, Player* requester)
    {
        if (!bot || !bot->GetGroup() || !requester) return;
        uint32 const group = bot->GetGroup()->GetId();
        std::lock_guard<std::mutex> lock(Mutex());
        auto& orders = Orders()[group];
        auto const it = std::find_if(orders.begin(), orders.end(), [&](Order const& order)
            { return order.owner == bot->GetObjectGuid() && order.returnToRally && SameMap(order, bot); });
        if (it == orders.end()) return;
        Order peer = *it;
        peer.kind = "pullback peer";
        peer.target.Clear();
        peer.returnStarted = false;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* tank = ref->getSource();
            if (!InContext(tank, group, peer.map, peer.instance) || tank == bot || tank->isRealPlayer()
                || !PlayerbotAI::IsTank(tank) || !Authorized(tank, requester)) continue;
            peer.owner = tank->GetObjectGuid();
            orders.erase(std::remove_if(orders.begin(), orders.end(), [&](Order const& other)
                { return other.owner == peer.owner; }), orders.end());
            orders.push_back(peer);
            tank->GetPlayerbotAI()->WakeForManualCommand();
        }
    }

    inline bool ShouldReturn(Player* bot, bool& peer)
    {
        if (!bot || !bot->GetGroup()) return false;
        std::lock_guard<std::mutex> lock(Mutex());
        Prune(WorldTimer::getMSTime());
        auto group = Orders().find(bot->GetGroup()->GetId());
        if (group == Orders().end()) return false;
        for (Order const& order : group->second)
            if (order.owner == bot->GetObjectGuid() && order.returnToRally && !order.returnStarted && SameMap(order, bot))
            {
                peer = order.kind == "pullback peer";
                return true;
            }
        return false;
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
