#include "playerbot/EncounterCombat.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/strategy/actions/AttackAction.h"
// Migrated from playerbot/VexallusTactics.h (file-architecture move only).
#include "playerbot/encounters/vexallus/vexallus.h"

namespace ai::vexallus {

Creature* Leader(Unit const* energy) {
        if (!energy || energy->GetMapId() != MapId || energy->GetEntry() != PureEnergy) return nullptr;
        Creature* boss = energy->GetMap()->GetCreature(energy->GetSpawnerGuid());
        return boss && boss->GetEntry() == Boss ? boss : nullptr;
    }

bool LiveEnergy(Unit const* energy) {
        return energy && energy->IsInWorld() && energy->IsAlive()
            && !energy->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_UNINTERACTIBLE | UNIT_FLAG_IMMUNE_TO_PLAYER);
    }

bool EnergyThreatIrrelevant(Unit* energy) {
        Creature* boss = Leader(energy);
        // Native sparks begin with a million threat on a random player, not on the tank.
        return boss && boss->IsAlive()
            && boss->IsInCombat() && LiveEnergy(energy);
    }

unsigned Stacks(Player* member) {
        SpellAuraHolder* aura = member->GetSpellAuraHolder(Feedback);
        return aura ? aura->GetStackAmount() : 0;
    }

bool Collector(Player* member, Player* bot, Creature* boss, bool includeTank) {
        return member && member->GetPlayerbotAI() && member->IsAlive() && member->IsInWorld()
            && !member->IsBeingTeleported() && member->IsInMap(bot) && member->GetGroup() == bot->GetGroup()
            && member->IsWithinDistInMap(boss, 100.0f)
            && (includeTank || !PlayerbotAI::IsTank(member)) && !PlayerbotAI::IsHeal(member);
    }

Creature* ActiveBoss(Player* bot) {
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

void AssignSpread(Player* bot, Creature* boss, std::vector<Creature*> const& energies, Plan const& previous, Plan& plan, bool includeTank, bool distinct) {
        // One live target per participant; completing it frees that member for the next
        // queued spark, with no Feedback stack cap in this shared allocation.
        std::set<ObjectGuid> used;
        std::map<ObjectGuid, unsigned> load;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            if (Player* member = ref->getSource())
                if (Collector(member, bot, boss, includeTank)) load[member->GetObjectGuid()] = Stacks(member);
        // In the opening wave, the first consumer cannot also take its second spark.
        if (distinct)
            for (Task const& task : plan.waveAssignments)
                if (std::none_of(energies.begin(), energies.end(),
                    [&](Creature* energy) { return energy->GetObjectGuid() == task.target; }))
                    load.erase(task.owner);
        // Count existing projectiles/attacks before handing out more sparks.
        // A fast collector must wait for lower-stack members' pending hits.
        if (previous.boss == plan.boss)
            for (Task const& task : previous.tasks)
            {
                auto const member = load.find(task.owner);
                if (member == load.end() || used.count(task.owner)) continue;
                auto const energy = std::find_if(energies.begin(), energies.end(),
                    [&](Creature* actor) { return actor->GetObjectGuid() == task.target; });
                if (energy == energies.end()) continue;
                used.insert(task.owner);
                ++member->second;
                plan.tasks.push_back(task);
            }
        for (Creature* energy : energies)
        {
            if (std::any_of(plan.tasks.begin(), plan.tasks.end(),
                [&](Task const& task) { return task.target == energy->GetObjectGuid(); })) continue;
            Player* owner = nullptr;
            unsigned minimum = 0;
            if (!load.empty()) minimum = std::min_element(load.begin(), load.end(),
                [](auto const& a, auto const& b) { return a.second < b.second; })->second;
            auto score = [energy](Player* member)
            {
                uint8 const cls = member->getClass();
                bool const ranged = cls == CLASS_MAGE || cls == CLASS_WARLOCK || cls == CLASS_HUNTER;
                bool const instant = cls == CLASS_MAGE || cls == CLASS_HUNTER;
                return std::make_tuple(Stacks(member), member->GetHealthPercent() <= 35.0f,
                    !instant, !ranged, -member->GetHealthPercent(),
                    member->GetDistance(energy, true, DIST_CALC_NONE), member->GetGUIDLow());
            };
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (Collector(member, bot, boss, includeTank) && load.count(member->GetObjectGuid())
                    && !used.count(member->GetObjectGuid())
                    && load.at(member->GetObjectGuid()) == minimum
                    && (!owner || score(member) < score(owner))) owner = member;
            }
            if (owner)
            {
                used.insert(owner->GetObjectGuid());
                ++load.at(owner->GetObjectGuid());
                Task const task{owner->GetObjectGuid(), energy->GetObjectGuid()};
                plan.tasks.push_back(task);
                if (plan.wave)
                {
                    plan.waveAssignments.erase(std::remove_if(plan.waveAssignments.begin(), plan.waveAssignments.end(),
                        [&](Task const& old) { return old.target == task.target; }), plan.waveAssignments.end());
                    plan.waveAssignments.push_back(task);
                }
            }
        }
    }

Plan HeroicPlan(Player* bot, Creature* boss, std::vector<Creature*> const& energies, Plan const& previous, Plan plan) {
        auto* instance = static_cast<ScriptedInstance*>(boss->GetInstanceData());
        if (!instance) return plan;
        GuidVector spawned;
        instance->GetCreatureGuidVectorFromStorage(PureEnergy, spawned, true);
        if (spawned.empty()) return plan;
        bool const sameAttempt = previous.boss == plan.boss && !previous.energyPair.empty()
            && std::find(spawned.begin(), spawned.end(), previous.energyPair.front()) != spawned.end();
        if (sameAttempt)
        {
            plan.pendingCleanses = previous.pendingCleanses;
            if (previous.collector && previous.energyPair.size() == 2
                && std::none_of(previous.energyPair.begin(), previous.energyPair.end(),
                    [&](ObjectGuid guid) { return LiveEnergy(bot->GetMap()->GetCreature(guid)); }))
                plan.pendingCleanses.insert(previous.collector);
        }
        for (auto it = plan.pendingCleanses.begin(); it != plan.pendingCleanses.end();)
        {
            Player* member = bot->GetMap()->GetPlayer(*it);
            if (!member || !Stacks(member)) it = plan.pendingCleanses.erase(it);
            else ++it;
        }
        unsigned first = unsigned(spawned.size());
        for (Creature* energy : energies)
        {
            auto const it = std::find(spawned.begin(), spawned.end(), energy->GetObjectGuid());
            if (it != spawned.end()) first = std::min(first, unsigned(it - spawned.begin()) / 2 * 2);
        }
        if (first == spawned.size())
        {
            // Retain a one-summon opening across the short gap before its sibling.
            if (sameAttempt)
            {
                plan.wave = previous.wave;
                plan.energyPair = previous.energyPair;
                plan.waveAssignments = previous.waveAssignments;
                plan.collector = previous.collector;
            }
            return plan;
        }
        plan.wave = first / 2 + 1;
        for (unsigned i = first; i < std::min(first + 2, unsigned(spawned.size())); ++i)
            plan.energyPair.push_back(spawned[i]);
        bool const sameWave = sameAttempt && previous.wave == plan.wave
            && previous.energyPair.front() == plan.energyPair.front();
        if (sameWave) plan.waveAssignments = previous.waveAssignments;
        std::vector<Creature*> current;
        for (Creature* energy : energies)
            if (std::find(plan.energyPair.begin(), plan.energyPair.end(), energy->GetObjectGuid())
                != plan.energyPair.end()) current.push_back(energy);
        Player* collector = nullptr;
        if (plan.wave >= 2)
        {
            if (sameWave && previous.collector)
            {
                Player* member = bot->GetMap()->GetPlayer(previous.collector);
                if (Collector(member, bot, boss)) collector = member;
            }
            // Once a wave has been split, finish that allocation even if a cooldown returns.
            if (!collector && (!sameWave || previous.collector || plan.waveAssignments.empty()))
                for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
                {
                    Player* member = ref->getSource();
                    auto score = [](Player* player)
                    {
                        return std::make_tuple(Stacks(player), player->getClass() != CLASS_MAGE,
                            -player->GetHealthPercent(), player->GetGUIDLow());
                    };
                    if (Collector(member, bot, boss) && !plan.pendingCleanses.count(member->GetObjectGuid())
                        && debuff_recovery::ReadyFeedbackCleanse(member)
                        && (!collector || score(member) < score(collector))) collector = member;
                }
        }
        if (collector)
        {
            plan.collector = collector->GetObjectGuid();
            plan.waveAssignments.clear();
            for (ObjectGuid guid : plan.energyPair) plan.waveAssignments.push_back({plan.collector, guid});
            for (ObjectGuid guid : plan.energyPair)
                if (std::any_of(current.begin(), current.end(),
                    [&](Creature* energy) { return energy->GetObjectGuid() == guid; }))
                { plan.tasks.push_back({plan.collector, guid}); break; }
        }
        else
        {
            Plan history;
            if (sameWave) history = previous;
            AssignSpread(bot, boss, current, history, plan, true, plan.wave == 1);
        }
        return plan;
    }

Plan Build(Player* bot, Plan const& previous) {
        Plan plan;
        Creature* boss = ActiveBoss(bot);
        if (!boss) return plan;
        plan.active = true;
        plan.boss = boss->GetObjectGuid();
        plan.overload = boss->HasAura(OverloadAura) || boss->GetHealthPercent() <= 20.0f;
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
            return HeroicPlan(bot, boss, energies, previous, plan);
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
        AssignSpread(bot, boss, energies, previous, plan);
        return plan;
    }

Plan Current(Player* bot) {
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
                sLog.outError("[VEXALLUS] tick=%u inst=%u group=%u wave=%u overload=%u assigned=%u collector=%u collectorStacks=%u",
                    now, bot->GetInstanceId(), bot->GetGroup()->GetId(), next.wave, uint32(next.overload), unsigned(next.tasks.size()),
                    next.collector.GetCounter(), collector ? Stacks(collector) : 0);
                for (Task const& task : next.tasks)
                    sLog.outError("[VEXALLUS-ASSIGN] tick=%u inst=%u owner=%u target=%u",
                        now, bot->GetInstanceId(), task.owner.GetCounter(), task.target.GetCounter());
            }
            if (!next.active) { states.erase(key); return next; }
        }
        return state.plan;
    }

bool HoldFeedbackCleanse(Player* bot) {
        if (!bot || !bot->GetMap() || bot->GetMap()->IsRegularDifficulty()) return false;
        Plan const plan = Current(bot);
        if (plan.collector != bot->GetObjectGuid() || plan.wave < 2) return false;
        return plan.energyPair.size() < 2 || std::any_of(plan.energyPair.begin(), plan.energyPair.end(),
            [&](ObjectGuid guid) { return LiveEnergy(bot->GetMap()->GetCreature(guid)); });
    }

Creature* OverloadBoss(Player* bot) {
        Creature* boss = ActiveBoss(bot);
        return boss && (boss->HasAura(OverloadAura) || boss->GetHealthPercent() <= 20.0f) ? boss : nullptr;
    }

bool AllowsHealing(Player* healer, Unit* target) {
        return !healer || !target || !PlayerbotAI::IsHeal(healer)
            || !target->IsPlayer() || !PlayerbotAI::IsTank(static_cast<Player*>(target))
            || !OverloadBoss(healer);
    }

bool IsOverload(Unit const* source, uint32 spell) {
        return source->GetMapId() == MapId && source->GetEntry() == Boss
            && (spell == OverloadAura || spell == OverloadDamage);
    }

bool AllowsTarget(Unit const* target, Player* bot) {
        if (target->GetMapId() != MapId || target->GetEntry() != PureEnergy || !target->IsInMap(bot))
            return true;

        ObjectGuid const summoner = target->GetSpawnerGuid();
        if (summoner.GetEntry() != Boss)
            return true;

        Creature* boss = bot->GetMap()->GetCreature(summoner);
        if (!boss || !boss->IsAlive() || !boss->IsInCombat()) return true;
        if (!LiveEnergy(target)) return false;
        Plan const plan = Current(bot);
        if (!plan.active) return true;
        // Heroic tanks share only their assigned sparks; ordinary tank cleanup stays legal.
        if (PlayerbotAI::IsTank(bot) && boss->GetMap()->IsRegularDifficulty()) return true;
        for (Task const& task : plan.tasks)
            if (task.target == target->GetObjectGuid()) return task.owner == bot->GetObjectGuid();
        return false;
    }

} // ai::vexallus

namespace ai::vexallus
{
    namespace
    {
        struct WandState { ObjectGuid target; uint32 started = 0, rested = 0; };
        std::map<uint32, WandState> wandStates;
        std::mutex wandMutex;
    }
    Unit* FocusTarget(Player* bot, Plan const& plan)
    {
        ObjectGuid focus = plan.boss, wandTarget;
        if (bot->getClass() != CLASS_MAGE && bot->getClass() != CLASS_HUNTER)
            for (auto const& task : plan.tasks)
                if (task.owner == bot->GetObjectGuid()) { wandTarget = task.target; break; }
        uint32 const now = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
        std::lock_guard<std::mutex> lock(wandMutex);
        auto& state = wandStates[bot->GetGUIDLow()];
        if (wandTarget != state.target) state = {wandTarget, now, 0};
        if (wandTarget)
        {
            if (PlayerbotAI::IsTank(bot)) focus = wandTarget;
            else
            {
                if (state.rested && WorldTimer::getMSTimeDiff(state.rested, now) >= 2000)
                { state.rested = 0; state.started = now; }
                if (!state.rested && WorldTimer::getMSTimeDiff(state.started, now) >= 2000) state.rested = now;
                if (!state.rested) focus = wandTarget;
            }
        }
        return bot->GetMap()->GetUnit(focus);
    }
    bool WandResting(Player* bot)
    {
        std::lock_guard<std::mutex> lock(wandMutex);
        auto const it = wandStates.find(bot->GetGUIDLow());
        return it != wandStates.end() && it->second.rested;
    }
}

namespace ai::vexallus
{
    bossburst::Decision BurstDecision(Player* bot)
    {
        if (bot->GetMapId() != MapId || PlayerbotAI::IsHeal(bot)) return bossburst::Decision::Inherit;
        auto const plan = Current(bot);
        return !plan.active ? bossburst::Decision::Inherit : plan.overload
            ? bossburst::Decision::Release : bossburst::Decision::Hold;
    }
    bool TryBurst(PlayerbotAI* ai, bossburst::Actions const& actions)
    {
        Player* bot = ai->GetBot();
        Creature* boss = vexallus::OverloadBoss(bot);
        if (!boss || PlayerbotAI::IsHeal(bot) || PlayerbotAI::IsTank(bot)
            || bot->GetVictim() != boss || bot->IsNonMeleeSpellCasted(false, false, true)
            || !bot->IsWithinLOSInMap(boss) || AttackAction::WaitingForTankThreat(ai, bot, boss)) return false;
        for (std::string const& name : actions())
            if (ai->DoSpecificAction(name, Event("vexallus overload burst"), true))
            {
                sLog.outError("[VEXALLUS-BURST] inst=%u bot=%u hp=%.2f action=%s",
                    bot->GetInstanceId(), bot->GetGUIDLow(), boss->GetHealthPercent(), name.c_str());
                return true;
            }
        return false;
    }
}

namespace ai::vexallus
{
    bool UpdateFocus(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        auto const plan = vexallus::Current(bot);
        if (!plan.active) return false;
        if (PlayerbotAI::IsHeal(bot)) return true;
        Unit* target = vexallus::FocusTarget(bot, plan);
        if (!target || !PossibleAttackTargetsValue::AllowsTarget(target, bot)) return true;
        Unit* previous = bot->GetVictim();
        if (previous != target)
        {
            dpsfsm::SuspendOffense(bot);
            if (previous) bot->MeleeAttackStop(previous);
            bot->Attack(target, ai->IsMelee(bot));
            ai->GetAiObjectContext()->GetValue<ObjectGuid>("old target")->Set(
                previous ? previous->GetObjectGuid() : ObjectGuid());
        }
        ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Set(target->GetObjectGuid());
        bot->SetSelectionGuid(target->GetObjectGuid());
        return true;
    }
}

namespace ai::encountercombat
{
    Unit* AssignedEnergy(Player* bot)
    {
        auto const plan = vexallus::Current(bot);
        if (!plan.active) return nullptr;
        Unit* target = nullptr;
        for (auto const& task : plan.tasks)
            if (task.owner == bot->GetObjectGuid()) target = bot->GetMap()->GetUnit(task.target);
        if (!target || !vexallus::LiveEnergy(target) || !vexallus::AllowsTarget(target, bot)) return nullptr;
        return target;
    }

    bool HoldWand(Player* bot) { return vexallus::WandResting(bot); }
    Creature* OverloadBoss(Player* bot) { return vexallus::OverloadBoss(bot); }
    bool AllowsTankHealing(Player* bot, Unit* patient) { return vexallus::AllowsHealing(bot, patient); }
    bool HoldCleanse(unsigned debuff, Player* patient)
    {
        return debuff == vexallus::Feedback && vexallus::HoldFeedbackCleanse(patient);
    }
}
