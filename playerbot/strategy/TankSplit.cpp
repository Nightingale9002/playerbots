#include "playerbot/playerbot.h"
#include "playerbot/BotCombatRank.h"
#include "playerbot/EncounterCombat.h"
#include "playerbot/strategy/actions/AttackAction.h"
#include "playerbot/encounters/akilzon/akilzon.h"
#include "playerbot/encounters/magtheridon/magtheridon.h"
#include "playerbot/strategy/TankSplit.h"
#include "playerbot/strategy/generic/PullStrategy.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"

namespace tanksplit
{
    bool PickupSecured(Player* tank, Unit* mob, float lead)
    {
        if (mob->GetVictim() != tank) return false;
        using namespace ai::encountercombat;
        if (CommittedWaveTarget(tank, mob) || IsPackSeedTarget(tank, mob)
            || (waves::IsHatchling(mob) && waves::Active(tank)))
            return ai::AttackAction::CollectorHasLead(tank, mob);
        return HasSecuredMob(*mob, *tank, lead);
    }

    bool WaveHeldByParty(Player* member, Unit* mob)
    {
        Unit* victim = mob->GetVictim();
        Player* tank = victim && victim->IsPlayer() ? static_cast<Player*>(victim) : nullptr;
        return UsableTank(tank) && SameParty(member, tank) && ai::AttackAction::CollectorHasLead(tank, mob);
    }

    std::map<Unit*, Player*> OpeningShares(Player* bot, PullPlan const& plan)
    {
        std::map<Unit*, Player*> shares;
        if (!plan.started || plan.handoff || !bot->GetGroup() || plan.puller == bot->GetObjectGuid()
            || WorldTimer::getMSTimeDiff(plan.at, WorldTimer::getMSTime()) >= kGiveWayMs
            || ai::akilzon::GauntletActive(bot) || ai::encountergroup::Active(bot)) return shares;
        Player* puller = bot->GetMap()->GetPlayer(plan.puller);
        if (!UsableTank(puller) || !SameParty(bot, puller) || puller->getAttackers().size() < 2
            || !bot->IsWithinDistInMap(puller, kPeerRange)) return shares;
        std::vector<Unit*> pack;
        for (Unit* mob : puller->getAttackers())
        {
            if (!mob || !mob->IsAlive() || !mob->IsInWorld() || mob->GetTypeId() != TYPEID_UNIT
                || mob->GetVictim() != puller || !puller->IsWithinDistInMap(mob, kPeerRange)
                || mob->GetObjectGuid() == plan.target || PullOwner(puller, mob)
                || ai::encountergroup::HasAssignedOwner(puller, mob)
                || ai::combatrank::IsWorldBoss(static_cast<Creature*>(mob)) || ai::magtheridon::Handles(mob)
                || mob->HasBreakableByDamageCrowdControlAura()
                || ai::PossibleAttackTargetsValue::ShouldKeepCrowdControlDistance(mob, puller)) continue;
            pack.push_back(mob);
        }
        if (pack.empty()) return shares;
        // Use the same reference point and ordering for all tanks. Reserve one
        // pickup per peer, then recompute after the victims actually change.
        std::sort(pack.begin(), pack.end(), [](Unit* a, Unit* b) { return a->GetObjectGuid() < b->GetObjectGuid(); });
        std::vector<std::pair<int, Player*>> peers;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* peer = ref->getSource();
            if (!UsableTank(peer) || peer == puller || peer->isRealPlayer() || !peer->GetPlayerbotAI()
                || !puller->IsWithinDistInMap(peer, kPeerRange) || peer->HasCharmer()
                || peer->hasUnitState(UNIT_STAT_LOST_CONTROL) || peer->IsBeingTeleported()) continue;
            ai::PullStrategy* pull = ai::PullStrategy::Get(peer->GetPlayerbotAI());
            if (pull && (pull->HasPendingManualPull() || pull->IsPlayerPullback())) continue;
            peers.emplace_back(HeldCount(puller, peer), peer);
        }
        std::sort(peers.begin(), peers.end(), [](auto const& a, auto const& b)
        {
            return a.first != b.first ? a.first < b.first : a.second->GetGUIDLow() < b.second->GetGUIDLow();
        });
        int remaining = HeldCount(puller, puller);
        for (auto const& peer : peers)
        {
            if (peer.first + 1 >= remaining) break;
            for (Unit* mob : pack)
            {
                if (shares.count(mob) || !peer.second->CanAttack(mob)
                    || !ai::PossibleAttackTargetsValue::AllowsTarget(mob, peer.second)) continue;
                shares.emplace(mob, peer.second);
                --remaining;
                break;
            }
        }
        if (!shares.empty())
            for (Unit* mob : pack) shares.emplace(mob, puller);
        return shares;
    }

    Verdict Decide(Player* bot, Unit* mob)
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
            bool assist = false;
            v.owner = ai::encountergroup::Owner(bot, mob, &assist);
            v.take = v.owner == bot;
            v.why = assist ? "taken-by-peer" : "encounter-group-assigned";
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

    bool GiveWayToIdlePeer(Player* bot, Unit* mob)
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
