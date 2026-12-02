#pragma once

#include "playerbot/playerbot.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/DebuffRecovery.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "Groups/Group.h"
#include "Maps/Map.h"
#include "Spells/SpellAuras.h"
#include <algorithm>
#include <cstdlib>
#include <map>
#include <mutex>
#include <set>
#include <tuple>

namespace ai::vexallus
{
    constexpr uint32 MapId = 585;
    constexpr uint32 Boss = 24744;
    constexpr uint32 PureEnergy = 24745;
    constexpr uint32 OverloadAura = 44352;
    constexpr uint32 OverloadDamage = 44353;
    constexpr uint32 Feedback = 44335;

    struct Task
    {
        ObjectGuid owner, target;
        bool operator==(Task const& other) const { return owner == other.owner && target == other.target; }
    };
    struct Plan
    {
        ObjectGuid boss, collector;
        std::vector<Task> tasks;
        std::vector<ObjectGuid> energyPair;
        bool active = false, overload = false;
    };

    inline Creature* Leader(Unit const* energy)
    {
        if (!energy || energy->GetMapId() != MapId || energy->GetEntry() != PureEnergy) return nullptr;
        Creature* boss = energy->GetMap()->GetCreature(energy->GetSpawnerGuid());
        return boss && boss->GetEntry() == Boss ? boss : nullptr;
    }
    inline bool LiveEnergy(Unit const* energy)
    {
        return energy && energy->IsInWorld() && energy->IsAlive()
            && !energy->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_UNINTERACTIBLE | UNIT_FLAG_IMMUNE_TO_PLAYER);
    }
    inline bool EnergyThreatIrrelevant(Unit* energy)
    {
        Creature* boss = Leader(energy);
        // Native sparks begin with a million threat on a random player, not on the tank.
        return boss && boss->IsAlive()
            && boss->IsInCombat() && LiveEnergy(energy);
    }
    inline unsigned Stacks(Player* member)
    {
        SpellAuraHolder* aura = member->GetSpellAuraHolder(Feedback);
        return aura ? aura->GetStackAmount() : 0;
    }
    inline bool Collector(Player* member, Player* bot, Creature* boss)
    {
        return member && member->GetPlayerbotAI() && member->IsAlive() && member->IsInWorld()
            && !member->IsBeingTeleported() && member->IsInMap(bot) && member->GetGroup() == bot->GetGroup()
            && member->IsWithinDistInMap(boss, 100.0f)
            && !PlayerbotAI::IsTank(member) && !PlayerbotAI::IsHeal(member);
    }
    // Cast admission also needs the live phase while Build probes collectors.
    // Keep this lookup independent of Current's mutex and cached assignment.
    inline Creature* ActiveBoss(Player* bot)
    {
        if (!bot || !bot->IsInWorld() || !bot->GetMap() || bot->GetMapId() != MapId
            || !bot->GetGroup()) return nullptr;
        Creature* boss = nullptr;
        auto& objects = bot->GetMap()->GetObjectsStore();
        for (auto it = objects.begin<Creature>(); it != objects.end<Creature>(); ++it)
        {
            Creature* actor = it->second;
            if (actor && actor->GetEntry() == Boss && actor->IsAlive() && actor->IsInWorld()
                && actor->IsInCombat() && actor->IsInMap(bot) && bot->IsWithinDistInMap(actor, 120.0f))
            { boss = actor; break; }
        }
        if (!boss) return nullptr;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (member && member->IsAlive() && member->IsInWorld() && member->IsInMap(bot)
                && (boss->GetVictim() == member || boss->getThreatManager().getThreat(member) > 0)) return boss;
        }
        return nullptr;
    }
    inline Plan Build(Player* bot, Plan const& previous)
    {
        Plan plan;
        Creature* boss = ActiveBoss(bot);
        if (!boss) return plan;
        plan.active = true;
        plan.boss = boss->GetObjectGuid();
        plan.overload = boss->HasAura(OverloadAura) || boss->GetHealthPercent() <= 20.0f;
        if (plan.overload) return plan;
        std::vector<Creature*> energies;
        auto& objects = bot->GetMap()->GetObjectsStore();
        for (auto it = objects.begin<Creature>(); it != objects.end<Creature>(); ++it)
        {
            Creature* energy = it->second;
            if (!energy || energy->GetEntry() != PureEnergy || energy->GetSpawnerGuid() != plan.boss
                || !LiveEnergy(energy) || !energy->IsInMap(bot)) continue;
            if (!targetpolicy::Allows(PossibleAttackTargetsValue::IgnoreModeOf(energy), false)
                || PossibleAttackTargetsValue::ProtectStar(energy, bot)) continue;
            energies.push_back(energy);
        }
        std::sort(energies.begin(), energies.end(), [](Creature* a, Creature* b)
            { return a->GetGUIDLow() < b->GetGUIDLow(); });
        if (!boss->GetMap()->IsRegularDifficulty())
        {
            Player* collector = nullptr;
            if (previous.boss == plan.boss && previous.collector && !previous.energyPair.empty())
            {
                Player* member = bot->GetMap()->GetPlayer(previous.collector);
                bool pending = previous.energyPair.size() < 2;
                for (Creature* energy : energies)
                    if (std::find(previous.energyPair.begin(), previous.energyPair.end(), energy->GetObjectGuid())
                        != previous.energyPair.end()) pending = true;
                // Once the pair starts, health and cleanse cooldown changes do
                // not hand its second spark to another DPS.
                if (pending && Collector(member, bot, boss))
                {
                    collector = member;
                    plan.energyPair = previous.energyPair;
                }
            }
            auto score = [](Player* member)
            {
                uint8 const cls = member->getClass();
                bool const instant = cls == CLASS_MAGE || cls == CLASS_HUNTER;
                return std::make_tuple(Stacks(member), !instant,
                    cls != CLASS_MAGE, -member->GetHealthPercent(), member->GetGUIDLow());
            };
            if (!collector && !energies.empty())
                for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
                {
                    Player* member = ref->getSource();
                    if (Collector(member, bot, boss) && member->GetHealthPercent() > 35.0f
                        && Stacks(member) == 0 && debuff_recovery::ReadyFeedbackCleanse(member)
                        && (!collector || score(member) < score(collector))) collector = member;
                }
            if (collector)
            {
                plan.collector = collector->GetObjectGuid();
                // Keep both GUIDs, including a consumed spark. A second summon may
                // become visible later; never refill a completed pair from a new wave.
                for (Creature* energy : energies)
                    if (plan.energyPair.size() < 2
                        && std::find(plan.energyPair.begin(), plan.energyPair.end(), energy->GetObjectGuid())
                            == plan.energyPair.end()) plan.energyPair.push_back(energy->GetObjectGuid());
                // Only one live target is admitted at a time, so focus selection and
                // instant/wand actions agree on which spark this collector takes next.
                for (ObjectGuid const& guid : plan.energyPair)
                {
                    auto const it = std::find_if(energies.begin(), energies.end(),
                        [&](Creature* energy) { return energy->GetObjectGuid() == guid; });
                    if (it == energies.end()) continue;
                    plan.tasks.push_back({plan.collector, guid});
                    break;
                }
                return plan;
            }
            // Without an available native cleanser, retain the original allocation.
        }
        // Reserve consecutive sparks for one native self-cleanser. Keep the
        // reservation between waves, including the short delay before Feedback
        // lands after a spark's prevented death. Two stacks release it to cleanse.
        Player* collector = nullptr;
        auto canCollectPair = [&](Player* member)
        {
            return Collector(member, bot, boss) && member->GetHealthPercent() > 35.0f
                && Stacks(member) < 2 && debuff_recovery::ReadyFeedbackCleanse(member);
        };
        if (previous.boss == plan.boss && previous.collector)
            if (Player* member = bot->GetMap()->GetPlayer(previous.collector))
                if (canCollectPair(member)) collector = member;
        auto pairScore = [](Player* member)
        {
            return std::make_tuple(Stacks(member) == 1 ? 0 : 1,
                member->getClass() == CLASS_MAGE ? 0 : 1, -member->GetHealthPercent(), member->GetGUIDLow());
        };
        if (!collector)
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
                if (Player* member = ref->getSource())
                    if (canCollectPair(member) && (!collector || pairScore(member) < pairScore(collector))) collector = member;
        if (collector)
        {
            plan.collector = collector->GetObjectGuid();
            // One live assignment at a time prevents different projectiles from
            // giving the reserved player a third stack before the cleanse tick.
            if (!energies.empty())
            {
                Creature* target = energies.front();
                if (previous.boss == plan.boss)
                    for (Task const& task : previous.tasks)
                        if (task.owner == plan.collector)
                            for (Creature* energy : energies)
                                if (energy->GetObjectGuid() == task.target) target = energy;
                plan.tasks.push_back({plan.collector, target->GetObjectGuid()});
            }
            return plan;
        }
        std::set<ObjectGuid> used;
        for (Creature* energy : energies)
        {
            Player* owner = nullptr;
            // Preserve a live assignment through the collector's cast/projectile.
            if (previous.boss == plan.boss)
                for (Task const& task : previous.tasks)
                    if (task.target == energy->GetObjectGuid())
                        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
                        {
                            Player* member = ref->getSource();
                            if (member && member->GetObjectGuid() == task.owner && Collector(member, bot, boss)
                                && !used.count(task.owner)) owner = member;
                        }
            auto score = [energy](Player* member)
            {
                uint8 const cls = member->getClass();
                bool const ranged = cls == CLASS_MAGE || cls == CLASS_WARLOCK || cls == CLASS_HUNTER;
                bool const instant = cls == CLASS_MAGE || cls == CLASS_HUNTER;
                return std::make_tuple(Stacks(member), !instant, !ranged, -member->GetHealthPercent(),
                    member->GetDistance(energy, true, DIST_CALC_NONE), member->GetGUIDLow());
            };
            if (!owner)
                for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
                {
                    Player* member = ref->getSource();
                    if (Collector(member, bot, boss) && member->GetHealthPercent() > 35.0f
                        && !used.count(member->GetObjectGuid())
                        && (!owner || score(member) < score(owner))) owner = member;
                }
            if (owner)
            {
                used.insert(owner->GetObjectGuid());
                plan.tasks.push_back({owner->GetObjectGuid(), energy->GetObjectGuid()});
            }
        }
        return plan;
    }
    inline Plan Current(Player* bot)
    {
        if (!bot || !bot->IsInWorld() || !bot->GetMap() || bot->GetMapId() != MapId
            || !bot->GetGroup()) return {};
        struct State { uint32 at = 0, logged = 0; Plan plan; };
        static std::mutex mutex;
        static std::map<std::pair<uint32, uint32>, State> states;
        std::lock_guard<std::mutex> lock(mutex);
        uint32 const now = WorldTimer::getMSTime();
        for (auto it = states.begin(); it != states.end();)
            if (WorldTimer::getMSTimeDiff(it->second.at, now) > 120000) it = states.erase(it);
            else ++it;
        auto const key = std::make_pair(bot->GetInstanceId(), bot->GetGroup()->GetId());
        State& state = states[key];
        if (!state.at || WorldTimer::getMSTimeDiff(state.at, now) >= 250)
        {
            Plan next = Build(bot, state.plan);
            bool const changed = next.tasks != state.plan.tasks || next.overload != state.plan.overload
                || next.collector != state.plan.collector;
            state.plan = next;
            state.at = now ? now : 1;
            if (std::getenv("BOT_KARA_AUDIT") && next.active
                && (changed || !state.logged || WorldTimer::getMSTimeDiff(state.logged, now) >= 2000))
            {
                state.logged = now ? now : 1;
                Player* collector = next.collector ? bot->GetMap()->GetPlayer(next.collector) : nullptr;
                sLog.outError("[VEXALLUS] tick=%u inst=%u group=%u overload=%u assigned=%u collector=%u collectorStacks=%u",
                    now, bot->GetInstanceId(), bot->GetGroup()->GetId(), uint32(next.overload), unsigned(next.tasks.size()),
                    next.collector.GetCounter(), collector ? Stacks(collector) : 0);
                for (Task const& task : next.tasks)
                    sLog.outError("[VEXALLUS-ASSIGN] tick=%u inst=%u owner=%u target=%u",
                        now, bot->GetInstanceId(), task.owner.GetCounter(), task.target.GetCounter());
            }
            if (!next.active) { states.erase(key); return next; }
        }
        return state.plan;
    }

    inline Creature* OverloadBoss(Player* bot)
    {
        Creature* boss = ActiveBoss(bot);
        return boss && (boss->HasAura(OverloadAura) || boss->GetHealthPercent() <= 20.0f) ? boss : nullptr;
    }

    inline bool AllowsHealing(Player* healer, Unit* target)
    {
        return !healer || !target || !PlayerbotAI::IsHeal(healer)
            || !target->IsPlayer() || !PlayerbotAI::IsTank(static_cast<Player*>(target))
            || !OverloadBoss(healer);
    }

    inline bool IsOverload(Unit const* source, uint32 spell)
    {
        return source->GetMapId() == MapId && source->GetEntry() == Boss
            && (spell == OverloadAura || spell == OverloadDamage);
    }

    inline bool AllowsTarget(Unit const* target, Player* bot)
    {
        if (target->GetMapId() != MapId || target->GetEntry() != PureEnergy || !target->IsInMap(bot))
            return true;

        ObjectGuid const summoner = target->GetSpawnerGuid();
        if (summoner.GetEntry() != Boss)
            return true;

        Creature* boss = bot->GetMap()->GetCreature(summoner);
        if (!boss || !boss->IsAlive() || !boss->IsInCombat()) return true;
        if (!LiveEnergy(target) || boss->HasAura(OverloadAura) || boss->GetHealthPercent() <= 20.0f) return false;
        Plan const plan = Current(bot);
        if (!plan.active) return true;
        // Tank cleanup stays legal outside a reserved heroic pair.
        if (PlayerbotAI::IsTank(bot) && plan.energyPair.empty()) return true;
        for (Task const& task : plan.tasks)
            if (task.target == target->GetObjectGuid()) return task.owner == bot->GetObjectGuid();
        return false;
    }
}
