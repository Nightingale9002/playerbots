#pragma once

#include "playerbot/playerbot.h"
#include "playerbot/NalorakkPolicy.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/ScriptDevAI/scripts/eastern_kingdoms/zulaman/zulaman.h"
#include <algorithm>
#include <cstdlib>
#include <map>
#include <mutex>

namespace ai::nalorakk
{
    // 42389 is the attack; its triggered 44955 aura increases bleed damage.
    constexpr uint32 MangleAura = 44955;

    inline Creature* ActiveBoss(Player* bot)
    {
        if (!bot || !bot->IsInWorld() || bot->GetMapId() != 568 || !bot->GetGroup()) return nullptr;
        auto* instance = dynamic_cast<instance_zulaman*>(bot->GetMap()->GetInstanceData());
        if (!instance || instance->GetData(TYPE_NALORAKK) != IN_PROGRESS) return nullptr;
        Creature* boss = instance->GetSingleCreatureFromStorage(NPC_NALORAKK, true);
        return boss && boss->IsAlive() && boss->IsInCombat() ? boss : nullptr;
    }

    inline Player* AssignedTank(Player* bot, Creature* boss)
    {
        std::vector<Player*> tanks;
        Group* group = bot->GetGroup();
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (member && member->IsInWorld() && member->IsAlive() && member->IsInMap(bot)
                && PlayerbotAI::IsTank(member)) tanks.push_back(member);
        }
        std::sort(tanks.begin(), tanks.end(), [group](Player* a, Player* b)
        {
            bool const al = group->IsLeader(a->GetObjectGuid()), bl = group->IsLeader(b->GetObjectGuid());
            if (al != bl) return al;
            bool const ap = a->getClass() == CLASS_PALADIN, bp = b->getClass() == CLASS_PALADIN;
            if (ap != bp) return !ap;
            return a->GetGUIDLow() < b->GetGUIDLow();
        });
        if (tanks.empty()) return nullptr;
        if (tanks.size() == 1) return tanks.front();
        auto debuffs = [](Player* tank)
        {
            return TankDebuffs{tank->HasAura(MangleAura), tank->HasAura(42395) || tank->HasAura(42397)};
        };
        int const chosen = SelectTank(boss->HasAura(42377), debuffs(tanks[0]), debuffs(tanks[1]));
        return chosen < 0 ? nullptr : tanks[chosen];
    }

    inline bool SurgeReturning(Creature* boss)
    {
        if (boss->HasAura(42377)) return false;
        auto* instance = static_cast<instance_zulaman*>(boss->GetInstanceData());
        auto const& charge = instance->GetBearCharge();
        if (charge.path.size() < 2) return boss->HasAura(44960);
        struct ReturnState { uint32 started = 0; bool returned = false; };
        static std::mutex mutex;
        static std::map<uint32, ReturnState> states;
        std::lock_guard<std::mutex> lock(mutex);
        auto& state = states[boss->GetInstanceId()];
        if (state.started != charge.started) state = {charge.started, false};
        if (state.returned) return false;
        if (boss->HasAura(44960)
            || WorldTimer::getMSTimeDiff(charge.started, WorldTimer::getMSTime()) <= charge.duration)
            return true;
        // Native chase stops at melee reach, not at the charge's old origin.
        // Latch the completed return so that the old charge cannot block the
        // next form's tank swap.
        Unit* victim = boss->GetVictim();
        if (!victim || victim->GetTypeId() != TYPEID_PLAYER
            || !PlayerbotAI::IsTank(static_cast<Player*>(victim))
            || !boss->CanReachWithMeleeAttack(victim))
            return true;
        state.returned = true;
        return false;
    }

    inline bool DeferPickup(Player* bot, Unit* target)
    {
        if (!target || target->GetEntry() != NPC_NALORAKK || target->GetMapId() != 568) return false;
        Creature* boss = ActiveBoss(bot);
        if (boss != target) return false;
        bool const returning = SurgeReturning(boss);
        Player* assigned = AssignedTank(bot, boss);
        if (std::getenv("BOT_NALORAKK_TRACE") && PlayerbotAI::IsTank(bot))
        {
            static std::mutex mutex;
            static std::map<uint32, uint32> sampled;
            std::lock_guard<std::mutex> lock(mutex);
            uint32 const now = WorldTimer::getMSTime();
            auto& last = sampled[bot->GetGUIDLow()];
            if (!last || WorldTimer::getMSTimeDiff(last, now) >= 500)
            {
                last = now;
                sLog.outError("[NALORAKK-STATE] inst=%u tick=%u bot=%u assigned=%u bear=%u mangle=%u bleed=%u returning=%u victim=%u x=%.3f y=%.3f bossX=%.3f bossY=%.3f",
                    bot->GetInstanceId(), now, bot->GetGUIDLow(), assigned ? assigned->GetGUIDLow() : 0,
                    uint32(boss->HasAura(42377)), uint32(bot->HasAura(MangleAura)),
                    uint32(bot->HasAura(42395) || bot->HasAura(42397)), uint32(returning),
                    boss->GetVictim() ? boss->GetVictim()->GetGUIDLow() : 0,
                    bot->GetPositionX(), bot->GetPositionY(), boss->GetPositionX(), boss->GetPositionY());
            }
        }
        return returning || assigned != bot;
    }

    inline bool AllowsDamage(Player* bot, Unit* target)
    {
        if (!target || target->GetMapId() != 568 || target->GetEntry() != NPC_NALORAKK
            || !PlayerbotAI::IsTank(bot)) return true;
        Creature* boss = ActiveBoss(bot);
        if (boss != target) return true;
        Player* assigned = AssignedTank(bot, boss);
        if (assigned == bot) return true;
        if (!assigned) return false;
        // Taunt changes the victim, but does not remove the previous tank's
        // threat. Keep the waiting tank below the assigned tank's threat.
        return boss->getThreatManager().getThreat(bot) * 1.1f + 1000.0f
            < boss->getThreatManager().getThreat(assigned);
    }
}
