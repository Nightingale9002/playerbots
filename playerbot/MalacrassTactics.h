#pragma once
#include "playerbot/DelrissaTactics.h"
#include "playerbot/PartyControl.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/ScriptDevAI/scripts/eastern_kingdoms/zulaman/zulaman.h"
#include <cmath>

namespace ai::malacrass
{
    constexpr uint32 MapId = 568, Boss = 24239, Bolts = 43383, Siphon = 43501;
    constexpr uint32 Snake = 24338, SnakeTrap = 186670;

    // MALACRASS_WINDOW_POLICY_BEGIN
    inline int WindowCost(int expiry, int next, int castMs)
    {
        for (int start = next; start <= expiry + castMs + 1000; start += 40000)
            if (expiry >= start - castMs - 1000 && expiry <= start + 10500) return 1;
        return 0;
    }
    inline int BanishCost(int landing, int next, int castMs, int depth, bool shortKnown, bool longKnown)
    {
        int best = 100000;
        for (int duration : {20000, 30000})
        {
            if ((duration == 20000 && !shortKnown) || (duration == 30000 && !longKnown)) continue;
            int const expiry = landing + duration;
            int const cost = 1000 * WindowCost(expiry, next, castMs)
                + (depth ? BanishCost(expiry, next, castMs, depth - 1,
                    shortKnown, longKnown) / 10 : 0);
            best = std::min(best, cost);
        }
        return best;
    }
    inline uint32 BanishRank(int next, int castMs, bool shortKnown, bool longKnown)
    {
        if (!shortKnown) return longKnown ? 18647 : 0;
        if (!longKnown) return 710;
        auto cost = [&](int duration)
        {
            int const expiry = castMs + duration;
            // Never trade a known imminent break for a later predicted window.
            return 1000 * WindowCost(expiry, next, castMs)
                + BanishCost(expiry, next, castMs, 2, shortKnown, longKnown) / 10;
        };
        return cost(20000) < cost(30000) ? 710 : 18647;
    }
    // MALACRASS_WINDOW_POLICY_END

    inline int GroupOf(uint32 entry)
    {
        return entry >= 24240 && entry <= 24247 ? int((entry - 24240) / 2) : -1;
    }
    inline bool IsActor(Unit* unit)
    {
        if (!unit || unit->GetMapId() != MapId || unit->GetTypeId() != TYPEID_UNIT) return false;
        if (unit->GetEntry() == Boss) return true;
        if (GroupOf(unit->GetEntry()) < 0) return false;
        ObjectGuid const source = unit->GetSpawnerGuid();
        return source.IsCreature() && source.GetEntry() == Boss;
    }
    inline Creature* ActiveBoss(Player* bot)
    {
        if (!bot || !bot->IsInWorld() || !bot->IsAlive() || !bot->GetGroup()
            || bot->GetMapId() != MapId) return nullptr;
        auto* instance = dynamic_cast<instance_zulaman*>(bot->GetMap()->GetInstanceData());
        Creature* boss = instance ? instance->GetSingleCreatureFromStorage(Boss, true) : nullptr;
        if (!boss || !boss->IsInWorld() || !boss->IsAlive()) return nullptr;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            if (Player* member = ref->getSource(); delrissa::Member(member, bot)
                && PlayerbotAI::IsTank(member) && member->IsWithinDistInMap(boss, 80.0f))
            {
                if (!boss->IsInCombat()) return !member->IsInCombat() ? boss : nullptr;
                for (GroupReference* r = bot->GetGroup()->GetFirstMember(); r; r = r->next())
                    if (Player* ally = r->getSource(); delrissa::Member(ally, bot)
                        && (boss->GetVictim() == ally || boss->getThreatManager().getThreat(ally) > 0)) return boss;
            }
        return nullptr;
    }
    struct Plan
    {
        bool active = false, bolts = false;
        ObjectGuid boss, focus;
        std::vector<ObjectGuid> actors;
        std::vector<delrissa::Task> controls;
        uint32 nextBolts = 0, boltsEnd = 0, lastBoltsEnd = 0;
    };
    inline int AuraRemaining(Unit* target, uint32 spell, int* maximum = nullptr)
    {
        if (!target) return 0;
        int remaining = 0;
        for (auto const& aura : target->GetSpellAuraHolderMap())
            if (auto* holder = aura.second; holder && !holder->IsDeleted()
                && sSpellMgr.GetFirstSpellInChain(aura.first) == sSpellMgr.GetFirstSpellInChain(spell))
                if (holder->GetAuraDuration() > remaining)
                {
                    remaining = holder->GetAuraDuration();
                    if (maximum) *maximum = holder->GetAuraMaxDuration();
                }
        return remaining;
    }
    inline bool ControlEligible(delrissa::Slot const& slot, Creature* target)
    {
        auto const* spell = sSpellTemplate.LookupEntry<SpellEntry>(slot.spell);
        if (!spell || (spell->TargetCreatureType && !(spell->TargetCreatureType & target->GetCreatureTypeMask())))
            return false;
        if (AuraRemaining(target, slot.spell) > 0) return true;
        if (target->IsImmuneToSpell(spell, false, 0, slot.owner)) return false;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            if (delrissa::ControlEffect(spell, i)
                && !target->IsImmuneToSpellEffect(spell, SpellEffectIndex(i), false)) return true;
        return false;
    }
    inline bool IsSmallAdd(Creature* creature, Creature* boss)
    {
        if (!creature || !creature->IsInWorld() || !creature->IsAlive() || !creature->IsInCombat()
            || creature == boss || IsActor(creature) || !creature->IsWithinDistInMap(boss, 65.0f)) return false;
        ObjectGuid const source = creature->GetSpawnerGuid();
        // The one-use trap is deleted after summoning. Its entry remains in the
        // native spawner GUID; wild snakes have no Unit owner to follow instead.
        return source == boss->GetObjectGuid() || creature->GetOwnerGuid() == boss->GetObjectGuid()
            || (creature->GetEntry() == Snake && source.IsGameObject() && source.GetEntry() == SnakeTrap);
    }
    inline Plan Current(Player* bot)
    {
        Creature* boss = ActiveBoss(bot);
        if (!bot || !bot->GetGroup() || bot->GetMapId() != MapId) return {};
        struct State { uint32 at = 0, started = 0, logged = 0; bool siphon = false; Plan plan; };
        static std::mutex mutex;
        static std::map<std::pair<uint32, uint32>, State> states;
        std::lock_guard<std::mutex> lock(mutex);
        uint32 const now = WorldTimer::getMSTime();
        auto const key = std::make_pair(bot->GetInstanceId(), bot->GetGroup()->GetId());
        if (!boss) { states.erase(key); return {}; }
        for (auto it = states.begin(); it != states.end();)
            if (WorldTimer::getMSTimeDiff(it->second.at, now) > 120000) it = states.erase(it);
            else ++it;
        State& state = states[key];
        if (state.plan.boss != boss->GetObjectGuid() || (!boss->IsInCombat() && state.started)) state = {};
        if (state.at && WorldTimer::getMSTimeDiff(state.at, now) < 200) return state.plan;
        Plan plan;
        plan.active = true; plan.boss = boss->GetObjectGuid(); plan.focus = plan.boss;
        plan.actors.push_back(plan.boss);
        plan.nextBolts = state.plan.nextBolts;
        plan.lastBoltsEnd = state.plan.lastBoltsEnd;
        if (boss->IsInCombat() && !state.started)
        { state.started = now ? now : 1; plan.nextBolts = now + 30000; }
        Spell* channel = boss->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
        bool const casting = channel && channel->m_spellInfo && channel->getState() == SPELL_STATE_CHANNELING;
        plan.bolts = casting && channel->m_spellInfo->Id == Bolts;
        if (plan.bolts)
        {
            plan.boltsEnd = now + channel->GetCastedTime();
            plan.nextBolts = plan.boltsEnd + 30000;
        }
        else if (state.plan.bolts)
        {
            plan.lastBoltsEnd = now;
            plan.nextBolts = now + 30000;
        }
        bool const siphon = casting && channel->m_spellInfo->Id == Siphon;
        if (siphon && !state.siphon) plan.nextBolts = now + 30000;
        state.siphon = siphon;

        std::array<Creature*, 4> helpers{};
        Creature* small = nullptr;
        auto& store = bot->GetMap()->GetObjectsStore();
        for (auto it = store.begin<Creature>(); it != store.end<Creature>(); ++it)
        {
            Creature* creature = it->second;
            if (!creature || !creature->IsInWorld() || !creature->IsAlive()) continue;
            int const group = GroupOf(creature->GetEntry());
            if (group >= 0 && creature->GetSpawnerGuid() == plan.boss) helpers[group] = creature;
            else if (IsSmallAdd(creature, boss) && bot->CanAttack(creature))
                if (!small || std::make_pair(creature->GetHealth(), creature->GetGUIDLow())
                    < std::make_pair(small->GetHealth(), small->GetGUIDLow())) small = creature;
        }
        if (small) plan.focus = small->GetObjectGuid();
        for (Creature* helper : helpers) if (helper) plan.actors.push_back(helper->GetObjectGuid());

        static char const* names[] = {"polymorph", "hibernate", "banish", "shackle undead"};
        std::vector<delrissa::Slot> slots;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!delrissa::Member(member, bot) || !member->GetPlayerbotAI() || PlayerbotAI::IsTank(member)) continue;
            for (auto const* name : names)
                if (uint32 id = delrissa::Known(member, name)) slots.push_back({member, id, name, 100});
        }
        std::sort(slots.begin(), slots.end(), [](auto const& a, auto const& b)
        { return std::make_pair(a.owner->GetGUIDLow(), a.spell) < std::make_pair(b.owner->GetGUIDLow(), b.spell); });
        std::array<std::vector<delrissa::ControlEdge>, 4> edges;
        for (unsigned t = 0; t < helpers.size(); ++t)
            if (helpers[t])
                for (unsigned s = 0; s < slots.size(); ++s)
                    if (std::string(slots[s].name) == names[t] && ControlEligible(slots[s], helpers[t]))
                    {
                        int quality = 100;
                        for (auto const& previous : state.plan.controls)
                            if (previous.owner == slots[s].owner->GetObjectGuid()
                                && previous.target == helpers[t]->GetObjectGuid()) quality += 1000;
                        edges[t].push_back({s, quality});
                    }
        auto const assignment = delrissa::MatchControls(edges, unsigned(slots.size()));
        for (unsigned t = 0; t < helpers.size(); ++t)
            if (helpers[t] && assignment[t] >= 0)
            {
                auto const& slot = slots[assignment[t]];
                uint32 id = slot.spell;
                if (t == 2)
                {
                    auto const* spell = sSpellTemplate.LookupEntry<SpellEntry>(id);
                    int const until = plan.nextBolts ? int32(plan.nextBolts - now) : 30000;
                    id = BanishRank(until, spell ? int(GetSpellCastTime(spell, slot.owner)) : 1500,
                        slot.owner->HasSpell(710), slot.owner->HasSpell(18647));
                }
                if (id) plan.controls.push_back({slot.owner->GetObjectGuid(), helpers[t]->GetObjectGuid(), id, slot.name});
            }
        state.plan = plan; state.at = now ? now : 1;
        if (std::getenv("BOT_KARA_AUDIT") && boss->IsInCombat()
            && (!state.logged || WorldTimer::getMSTimeDiff(state.logged, now) >= 1000))
        {
            unsigned controlled = 0;
            for (Creature* helper : helpers) if (helper && partycontrol::HasLongControl(helper)) ++controlled;
            sLog.outError("[MALACRASS] tick=%u inst=%u group=%u boss=%u focus=%u assigned=%u controlled=%u bolts=%u next=%u",
                now, bot->GetInstanceId(), bot->GetGroup()->GetId(), boss->GetGUIDLow(),
                plan.focus.GetCounter(), unsigned(plan.controls.size()), controlled, uint32(plan.bolts), plan.nextBolts);
            for (auto const& task : plan.controls)
                sLog.outError("[MALACRASS-CONTROL] tick=%u inst=%u owner=%u target=%u entry=%u spell=%u remaining=%d",
                    now, bot->GetInstanceId(), task.owner.GetCounter(), task.target.GetCounter(), task.target.GetEntry(),
                    task.spell, AuraRemaining(bot->GetMap()->GetUnit(task.target), task.spell));
            state.logged = now ? now : 1;
        }
        return plan;
    }
    inline bool Reserved(Player* bot, Unit* target)
    {
        if (!target || GroupOf(target->GetEntry()) < 0 || !IsActor(target)) return false;
        Plan const plan = Current(bot);
        return plan.active && target->GetSpawnerGuid() == plan.boss;
    }
    inline bool AllowsDamage(Player* bot, Unit* target) { return !Reserved(bot, target); }
    inline bool BuffsReady(Player* bot)
    {
        bool mage = false;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            if (Player* member = ref->getSource(); delrissa::Member(member, bot)
                && delrissa::Known(member, "dampen magic")) mage = true;
        if (!mage) return true;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            if (Player* member = ref->getSource(); delrissa::Member(member, bot)
                && !AuraRemaining(member, 604)) return false;
        return true;
    }
    inline bool AssignedControl(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target)
    {
        if (!bot || caster != bot || !spell || !target || !IsActor(target)) return false;
        for (auto const& task : Current(bot).controls)
            if (task.owner == caster->GetObjectGuid() && task.target == target->GetObjectGuid()
                && sSpellMgr.GetFirstSpellInChain(task.spell) == sSpellMgr.GetFirstSpellInChain(spell->Id)) return true;
        return false;
    }
    inline uint32 RenewBefore(Player* bot, delrissa::Task const& task, uint32 castMs)
    {
        if (sSpellMgr.GetFirstSpellInChain(task.spell) == 710) return castMs;
        Plan const plan = Current(bot);
        uint32 const now = WorldTimer::getMSTime();
        int maximum = 0;
        Unit* target = bot->GetMap()->GetUnit(task.target);
        if (!target) return castMs + 500;
        AuraRemaining(target, task.spell, &maximum);
        int const until = plan.nextBolts ? int32(plan.nextBolts - now) : 999999;
        bool const before = !plan.bolts && until >= 0 && until <= 6000;
        bool const after = plan.lastBoltsEnd && WorldTimer::getMSTimeDiff(plan.lastBoltsEnd, now) <= 6000;
        return before || after ? uint32(std::max(int(castMs + 500), maximum - 6000)) : castMs + 500;
    }
    inline bool PreparationReady(Player* bot)
    {
        Plan const plan = Current(bot);
        if (!plan.active) return true;
        if (plan.controls.size() != 4) return false;
        if (!BuffsReady(bot)) return false;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!delrissa::Member(member, bot)) continue;
            Creature* boss = bot->GetMap()->GetCreature(plan.boss);
            if (!member->IsWithinDistInMap(boss, 40.0f) || !member->IsWithinLOSInMap(boss, true)) return false;
        }
        for (auto const& task : plan.controls)
        {
            Player* owner = bot->GetMap()->GetPlayer(task.owner);
            Unit* target = bot->GetMap()->GetUnit(task.target);
            auto const* spell = sSpellTemplate.LookupEntry<SpellEntry>(task.spell);
            if (!owner || !target || !spell || !owner->IsWithinDistInMap(target, 27.0f)
                || !owner->IsWithinLOSInMap(target, true)) return false;
        }
        return true;
    }
    inline bool Position(Player* bot, float& x, float& y, float& z)
    {
        Plan const plan = Current(bot);
        Creature* boss = plan.active ? bot->GetMap()->GetCreature(plan.boss) : nullptr;
        if (!boss) return false;
        if (!boss->IsInCombat() && !BuffsReady(bot))
        { x = bot->GetPositionX(); y = bot->GetPositionY(); z = bot->GetPositionZ(); return true; }
        float cx, cy;
        boss->GetRespawnCoord(cx, cy, z);
        if (PlayerbotAI::IsTank(bot)) { x = cx; y = cy + 18.0f; return true; }
        if (bot->GetPlayerbotAI()->IsMelee(bot))
        {
            x = boss->GetPositionX();
            y = boss->GetPositionY() - boss->GetCombinedCombatReach(bot, true) * 0.75f;
            return true;
        }
        std::vector<Player*> members;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            if (Player* member = ref->getSource(); delrissa::Member(member, bot)
                && !PlayerbotAI::IsTank(member)
                && !(member->GetPlayerbotAI() && member->GetPlayerbotAI()->IsMelee(member))) members.push_back(member);
        std::sort(members.begin(), members.end(), [](Player* a, Player* b) { return a->GetGUIDLow() < b->GetGUIDLow(); });
        auto const it = std::find(members.begin(), members.end(), bot);
        unsigned const index = unsigned(it - members.begin());
        float const side = bot->GetGroup()->GetMemberGroup(bot->GetObjectGuid()) % 2 ? 1.0f : -1.0f;
        x = cx + side * (16.0f + float(index % 3) * 1.5f);
        y = cy + 10.0f + float(index / 3) * 2.0f;
        for (auto const& task : plan.controls)
            if (task.owner == bot->GetObjectGuid())
                if (Unit* target = bot->GetMap()->GetUnit(task.target))
                {
                    float const dx = x - target->GetPositionX(), dy = y - target->GetPositionY();
                    float const distance = std::hypot(dx, dy);
                    if (distance > 26.0f)
                    { x = target->GetPositionX() + dx * 26.0f / distance; y = target->GetPositionY() + dy * 26.0f / distance; }
                }
        return true;
    }
}
