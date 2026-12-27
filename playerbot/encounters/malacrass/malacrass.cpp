#include "playerbot/strategy/DpsFsm.h"
// Migrated from playerbot/MalacrassTactics.h (file-architecture move only).
#include "playerbot/encounters/malacrass/malacrass.h"
#include "playerbot/EncounterStateStore.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/EncounterSpread.h"
#include "playerbot/strategy/values/HazardsValue.h"
#include <map>
#include "Grids/CellImpl.h"
#include "Grids/GridNotifiers.h"
#include "Grids/GridNotifiersImpl.h"

namespace ai::malacrass {

static bool EncounterMember(Player* member, Player* bot) {
        return delrissa::Member(member, bot) && !member->IsGameMaster();
    }

    namespace
    {
        constexpr uint32 ExplosiveTrap = 43444, TrapDamage = 43446, Consecration = 43429;
        struct SiphonWarning { ObjectGuid boss, victim; uint32 began = 0; };

        encounterstate::Key WarningKey(Unit* unit)
        {
            return {reinterpret_cast<std::uintptr_t>(unit->GetMap()), unit->GetInstanceId(), Boss};
        }

        float EffectRadius(uint32 id)
        {
            SpellEntry const* spell = sSpellTemplate.LookupEntry<SpellEntry>(id);
            return spell ? GetSpellRadius(sSpellRadiusStore.LookupEntry(spell->EffectRadiusIndex[0])) : 0.0f;
        }
    }

    void NativeSpellLaunched(Unit* caster, SpellEntry const* spell, Unit* target)
    {
        if (!spell || (spell->Id != Siphon && spell->Id != ExplosiveTrap && spell->Id != Consecration)
            || !caster || caster->GetEntry() != Boss || caster->GetMapId() != MapId) return;
        auto pending = encounterstate::SharedStore<SiphonWarning>().Get(WarningKey(caster), WorldTimer::getMSTime());
        *pending = {};
        if (spell->Id == Siphon && target && target->GetTypeId() == TYPEID_PLAYER
            && (target->getClass() == CLASS_HUNTER || target->getClass() == CLASS_PALADIN))
            *pending = {caster->GetObjectGuid(), target->GetObjectGuid(), WorldTimer::getMSTime()};
    }

    static float HunterTrapSpacing(Player* bot, Creature* boss)
    {
        auto pending = encounterstate::SharedStore<SiphonWarning>().Find(WarningKey(bot), WorldTimer::getMSTime());
        if (!pending || pending->boss != boss->GetObjectGuid() || pending->victim.IsEmpty()
            || !boss->HasChannelObject(pending->victim)) return 0.0f;
        Player* victim = bot->GetMap()->GetPlayer(pending->victim);
        if (!victim || victim->getClass() != CLASS_HUNTER || !victim->GetSpellAuraHolder(Siphon, pending->boss))
            return 0.0f;
        float const offset = EffectRadius(ExplosiveTrap);
        float const blast = EffectRadius(TrapDamage);
        return offset > 0.0f && blast > 0.0f ? offset + blast + bot->GetObjectBoundingRadius() + 1.0f : 0.0f;
    }

    void AppendHazards(Player* bot, std::list<HazardPosition>& hazards)
    {
        if (!bot || !bot->IsInWorld() || bot->GetMapId() != MapId || !bot->IsInCombat()) return;
        auto pending = encounterstate::SharedStore<SiphonWarning>().Find(WarningKey(bot), WorldTimer::getMSTime());
        if (!pending || pending->victim.IsEmpty() || PlayerbotAI::IsTank(bot)) return;
        Creature* boss = bot->GetMap()->GetCreature(pending->boss);
        if (!boss || !boss->IsAlive() || !boss->IsInCombat() || !boss->HasChannelObject(pending->victim)) return;
        Player* victim = bot->GetMap()->GetPlayer(pending->victim);
        if (!victim || !victim->GetSpellAuraHolder(Siphon, pending->boss)) return;

        // Only Consecration has a fixed window. Hunter traps roll independently
        // and can fail to spawn. HallSlot handles their advance positioning.
        if (victim->getClass() != CLASS_PALADIN) return;
        uint32 const elapsed = WorldTimer::getMSTimeDiff(pending->began, WorldTimer::getMSTime());
        if (elapsed < 11000 || elapsed >= 14000) return;
        float const blast = EffectRadius(Consecration);
        if (blast <= 0.0f) return;
        HazardPosition zone;
        zone.first = WorldPosition(boss);
        zone.info.kind = hazard::HazardKind::GroundAoe;
        zone.info.source = pending->boss;
        zone.info.spell = Consecration;
        zone.info.x = boss->GetPositionX();
        zone.info.y = boss->GetPositionY();
        zone.info.z = boss->GetPositionZ();
        zone.second = zone.info.radius = blast + bot->GetObjectBoundingRadius();
        hazards.push_back(zone);
    }

int WindowCost(int expiry, int next, int castMs) {
        for (int start = next; start <= expiry + castMs + 1000; start += 40000)
            // Banish is precast to land at expiry. A close
            // pre-volley landing is still preferable to casting through bolts.
            if (expiry >= start - castMs - 1000 && expiry <= start + 10500)
                return expiry < start ? 1 : 2;
        return 0;
    }

int BanishCost(int landing, int next, int castMs, int depth, bool shortKnown, bool longKnown) {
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

uint32 BanishRank(int next, int castMs, bool shortKnown, bool longKnown) {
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

int GroupOf(uint32 entry) {
        return entry >= 24240 && entry <= 24247 ? int((entry - 24240) / 2) : -1;
    }

// Same order for scarce controls and for killing helpers with no controller.
static int HelperPriority(uint32 entry)
{
    switch (entry)
    {
        case NPC_ALYSON:     return 8; // dispels other controls, heals and silences
        case NPC_DARKHEART:  return 7; // fear
        case NPC_RADAAN:     return 6; // area attacks
        case NPC_FENSTALKER: return 5; // infection
        case NPC_SLITHER:    return 4;
        case NPC_GAZAKROTH:  return 3;
        case NPC_THURG:      return 2;
        case NPC_KORAGG:     return 1;
        default:             return 0;
    }
}

bool IsActor(Unit* unit) {
        if (!unit || unit->GetMapId() != MapId || unit->GetTypeId() != TYPEID_UNIT) return false;
        if (unit->GetEntry() == Boss) return true;
        if (GroupOf(unit->GetEntry()) < 0) return false;
        ObjectGuid const source = unit->GetSpawnerGuid();
        return source.IsCreature() && source.GetEntry() == Boss;
    }

Creature* ActiveBoss(Player* bot) {
        if (!bot || !bot->IsInWorld() || !bot->IsAlive() || !bot->GetGroup()
            || bot->GetMapId() != MapId) return nullptr;
        auto* instance = dynamic_cast<ScriptedInstance*>(bot->GetMap()->GetInstanceData());
        Creature* boss = instance ? instance->GetSingleCreatureFromStorage(Boss, true) : nullptr;
        if (!boss || !boss->IsInWorld() || !boss->IsAlive()) return nullptr;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            if (Player* member = ref->getSource(); EncounterMember(member, bot)
                && PlayerbotAI::IsTank(member) && member->IsWithinDistInMap(boss, 80.0f))
            {
                if (!boss->IsInCombat()) return !member->IsInCombat() ? boss : nullptr;
                for (GroupReference* r = bot->GetGroup()->GetFirstMember(); r; r = r->next())
                    if (Player* ally = r->getSource(); EncounterMember(ally, bot)
                        && (boss->GetVictim() == ally || boss->getThreatManager().getThreat(ally) > 0)) return boss;
            }
        return nullptr;
    }

    bool HallActive(Player* bot)
    {
        if (!bot || !bot->IsInWorld() || bot->GetMapId() != MapId || !bot->IsInCombat()
            || !bot->GetGroup() || bot->isRealPlayer()) return false;
        auto* instance = bot->GetMap()->GetInstanceData();
        return instance && instance->GetData(TYPE_MALACRASS) == IN_PROGRESS;
    }

    bool HallSlot(Player* bot, Creature* boss, partypos::Slot& out)
    {
        if (!HallActive(bot) || !boss || !boss->IsInCombat()) return false;
        float const bx = bot->GetPositionX(), by = bot->GetPositionY();
        uint8 const role = partypos::RoleOf(bot, boss);
        bool const inside = InHall(bx, by);
        if (role == partypos::ROLE_RANGED || role == partypos::ROLE_MID || role == partypos::ROLE_HEALER)
        {
            // During a hunter siphon prefer a safe firing position, but never
            // block casts on a possible trap. A spawned trap remains a real hazard.
            float const trapRange = HunterTrapSpacing(bot, boss);
            Plan const plan = Current(bot);
            if (trapRange > 0.0f || (!plan.lastBoltsEnd && !plan.bolts && !plan.controls.empty()))
            {
                std::vector<Unit*> controlled;
                Unit* renewal = nullptr;
                char const* renewalSpell = nullptr;
                for (auto const& task : plan.controls)
                {
                    Unit* add = bot->GetMap()->GetUnit(task.target);
                    if (!add || !add->IsAlive() || !add->IsInWorld()) continue;
                    if (task.owner == bot->GetObjectGuid())
                    {
                        if (!AuraRemaining(add, task.spell)) return false;
                        renewal = add;
                        renewalSpell = task.name;
                    }
                    controlled.push_back(add);
                }
                auto clear = [&](float x, float y, float radius)
                {
                    if (trapRange > 0.0f && std::hypot(x - boss->GetPositionX(), y - boss->GetPositionY()) < trapRange)
                        return false;
                    return std::none_of(controlled.begin(), controlled.end(), [&](Unit* add)
                    {
                        return std::hypot(x - add->GetPositionX(), y - add->GetPositionY()) < radius;
                    });
                };
                if (inside && clear(bx, by, 14.0f)) return false;
                float range = 0.0f;
                if (renewal && !bot->GetPlayerbotAI()->GetSpellRange(renewalSpell, &range, nullptr, renewal))
                    return false;
                Unit* anchor = role == partypos::ROLE_HEALER ? boss->GetVictim() : bot->GetMap()->GetUnit(plan.focus);
                if (!anchor || !anchor->IsAlive()) anchor = boss;
                float const maximum = partypos::UsableCombatCenterRange(bot, anchor, role);
                float const minimum = bot->getClass() == CLASS_HUNTER
                    ? partypos::HunterMinimumShotCenterRange(bot, anchor) : 0.0f;
                // Try the entrance side first, then the opposite side for
                // casters assigned to a helper that stayed near the spawn.
                float const lane = std::clamp(bx, 110.0f, 124.0f);
                for (float y : {968.0f, 960.0f, 941.0f, 933.0f})
                    for (float x : {lane, 117.0f, 110.0f, 124.0f, HallLeft + 1.0f, HallRight - 1.0f})
                    {
                        float z;
                        if (!clear(x, y, 16.0f)
                            || !partypos::TerrainOK(bot->GetMap(), bot->GetPositionZ(), x, y, z)
                            || !partypos::SafeFromHazards(bot, x, y)) continue;
                        float const eye = z + bot->GetCollisionHeight();
                        if (renewal && (renewal->GetDistance(x, y, z, DIST_CALC_NONE) > range * range
                            || !renewal->IsWithinLOS(x, y, eye, true))) continue;
                        float const distanceSq = anchor->GetDistance(x, y, z, DIST_CALC_NONE);
                        if (distanceSq > maximum * maximum || distanceSq < minimum * minimum
                            || !anchor->IsWithinLOS(x, y, eye, true)) continue;
                        Movement::PointsArray path;
                        float cost = 0;
                        if (!spread::Route(bot, {x, y, z}, path, cost, 0.5f)) continue;
                        out.guid = bot->GetGUIDLow();
                        out.role = role;
                        out.x = x;
                        out.y = y;
                        out.z = z;
                        return true;
                    }
                return false;
            }
        }
        if (inside) return false;

        float x = std::clamp(bx, 110.0f, 124.0f);
        float y = std::clamp(by, 934.0f, 959.0f);
        if (role == partypos::ROLE_HEALER)
        {
            // Spread the three approach destinations across the middle aisle.
            unsigned rank = 0;
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
                if (Player* member = ref->getSource(); member && member->GetGUIDLow() < bot->GetGUIDLow()
                    && member->IsInWorld() && member->GetMap() == bot->GetMap()
                    && partypos::RoleOf(member, boss) == partypos::ROLE_HEALER) ++rank;
            x = 112.0f + 5.0f * (rank % 3);
            y = 953.0f;
        }

        float z;
        if (!partypos::AdjustForHazards(bot, x, y) || !InHall(x, y)
            || !partypos::TerrainOK(bot->GetMap(), bot->GetPositionZ(), x, y, z)) return false;
        out.guid = bot->GetGUIDLow();
        out.role = role;
        out.x = x;
        out.y = y;
        out.z = z;
        return true;
    }

int AuraRemaining(Unit* target, uint32 spell, int* maximum) {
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

bool ControlEligible(delrissa::Slot const& slot, Creature* target) {
        if (targetpolicy::IgnoresControl(PossibleAttackTargetsValue::IgnoreModeOf(target))) return false;
        auto const* spell = sSpellTemplate.LookupEntry<SpellEntry>(slot.spell);
        if (!spell || (spell->TargetCreatureType && !(spell->TargetCreatureType & target->GetCreatureTypeMask())))
            return false;
        if (AuraRemaining(target, slot.spell) > 0) return true;
        if (Spell* cast = partycontrol::ActiveCast(slot.owner); cast && cast->m_spellInfo
            && cast->m_targets.getUnitTargetGuid() == target->GetObjectGuid()
            && sSpellMgr.GetFirstSpellInChain(cast->m_spellInfo->Id) == sSpellMgr.GetFirstSpellInChain(slot.spell))
            return true;
        if (slot.owner->GetPower(POWER_MANA) < Spell::CalculatePowerCost(spell, slot.owner)) return false;
        if (slot.owner->IsSpellOnPermanentCooldown(*spell) || slot.owner->GetSpellCooldownLeftMs(*spell) > 0
            || target->IsImmuneToSpell(spell, false, 0, slot.owner)) return false;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            if (delrissa::ControlEffect(spell, i)
                && !target->IsImmuneToSpellEffect(spell, SpellEffectIndex(i), false)) return true;
        return false;
    }

bool TrapSnake(Unit* target)
{
    if (!target || target->GetTypeId() != TYPEID_UNIT || target->GetEntry() != Snake
        || target->GetMapId() != MapId || !target->IsAlive() || !target->IsInCombat()
        || target->IsPlayerControlled()) return false;
    ObjectGuid const source = static_cast<Creature*>(target)->GetSpawnerGuid();
    return source.IsGameObject() && source.GetEntry() == SnakeTrap;
}

bool IsSmallAdd(Creature* creature, Creature* boss) {
        if (!creature || !creature->IsInWorld() || !creature->IsAlive() || !creature->IsInCombat()
            || creature == boss || IsActor(creature) || !creature->IsWithinDistInMap(boss, 65.0f)) return false;
        ObjectGuid const source = creature->GetSpawnerGuid();
        // The one-use trap is deleted after summoning. Its entry remains in the
        // native spawner GUID; wild snakes have no Unit owner to follow instead.
        return source == boss->GetObjectGuid() || creature->GetOwnerGuid() == boss->GetObjectGuid()
            || TrapSnake(creature);
    }

// An announced assignment protects the opening cast, not an indefinite wait
// for an unreachable or otherwise unavailable caster. Only count combat time.
struct ControlAttempt
{
    ObjectGuid target, owner;
    uint32 since = 0;
    static constexpr uint32 Window = 8000;
    std::map<ObjectGuid, uint32> failed;

    void Observe(ObjectGuid helper, bool engaged, bool executing, uint32 now)
    {
        if (target != helper || !engaged || executing)
        {
            *this = {};
            target = helper;
        }
        else if (since && WorldTimer::getMSTimeDiff(since, now) >= Window)
        {
            failed[owner] = now;
            since = 0;
        }
    }

    void Assign(ObjectGuid caster, uint32 now)
    {
        if (caster.IsEmpty()) since = 0;
        else if (!since || owner != caster) since = now ? now : 1;
        owner = caster;
    }
};

// Never call CastChecked from inside the plan lock. An unreachable caster can
// approach on first assignment, but must be in position to earn a retry.
static bool InControlPosition(delrissa::Slot const& slot, Creature* helper)
{
    float range = 0.f;
    return !slot.owner->hasUnitState(UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL)
        && !slot.owner->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_SILENCED)
        && slot.owner->GetPlayerbotAI()->GetSpellRange(slot.name, &range, nullptr, helper)
        && slot.owner->GetDistance(helper, true, DIST_CALC_NONE) <= range * range
        && slot.owner->IsWithinLOSInMap(helper, true);
}

static bool VolleyEdge(Plan const& plan, uint32 now)
{
    int const until = plan.nextBolts ? int32(plan.nextBolts - now) : 999999;
    return (!plan.bolts && until >= 0 && until <= 6000)
        || (plan.lastBoltsEnd && WorldTimer::getMSTimeDiff(plan.lastBoltsEnd, now) <= 6000);
}

// Only bridge a real Banish gap. Never reclassify a helper the raid cannot
// banish, or turn a planned opening cast into an order to hit the helper.
static void CoverBanish(Player* bot, Creature* boss, Creature* helper, Plan& plan)
{
    plan.releasedBanish = helper->GetObjectGuid();
    // A recast is not protection if the next Firebolt lands first.
    // Use the same cast deadline as direct spell admission. While Banish
    // is pending only a non-damaging stun may bridge the gap, never an attack.
    if (partycontrol::HasLongControl(helper)
        || partycontrol::Pending(bot, nullptr, helper, partycontrol::StopsCast)) return;
    Player* main = plan.bossTank.IsEmpty() ? nullptr : bot->GetMap()->GetPlayer(plan.bossTank);
    bool const tankable = EncounterMember(main, bot) && !main->HasCharmer()
        && !partycontrol::PendingLongControl(bot, nullptr, helper)
        && targetpolicy::Allows(PossibleAttackTargetsValue::IgnoreModeOf(helper), true);
    Player* cover = nullptr;
    delrissa::Task stun{};
    for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
    {
        Player* peer = ref->getSource();
        if (!EncounterMember(peer, bot) || peer->HasCharmer() || peer->isRealPlayer() || !peer->GetPlayerbotAI()
            || peer == main || peer == boss->GetVictim() || peer->hasUnitState(UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL)
            || !peer->IsWithinDistInMap(boss, 80.f)) continue;
        if (tankable && PlayerbotAI::IsTank(peer) && peer->CanAttack(helper))
        {
            if (!cover || peer == helper->GetVictim()
                || (cover != helper->GetVictim() && peer->GetGUIDLow() < cover->GetGUIDLow())) cover = peer;
        }
        if (peer->getClass() != CLASS_PALADIN || helper->IsCrowdControlled() || !stun.owner.IsEmpty()) continue;
        char const* name = "hammer of justice";
        if (uint32 const id = delrissa::Known(peer, name))
        {
            delrissa::Slot const slot{peer, id, name, 0};
            if (ControlEligible(slot, helper) && InControlPosition(slot, helper))
                stun = {peer->GetObjectGuid(), plan.releasedBanish, id, name};
        }
    }
    if (cover) plan.coverTank = cover->GetObjectGuid();
    else if (!stun.owner.IsEmpty()) plan.controls.push_back(stun);
}

Plan Current(Player* bot) {
        Creature* boss = ActiveBoss(bot);
        if (!bot || !bot->GetGroup() || bot->GetMapId() != MapId) return {};
        struct State
        {
            uint32 at = 0, started = 0, logged = 0;
            bool siphon = false;
            ObjectGuid banished;
            Plan plan;
            std::array<ControlAttempt, 4> attempts{};
        };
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
        // A channel can hide the victim. Retain the last tank for this fight
        // so the off-tank still covers a Banish gap while the boss channels.
        plan.bossTank = state.plan.bossTank;
        if (Unit* victim = boss->GetVictim(); victim && victim->IsPlayer()
            && PlayerbotAI::IsTank(static_cast<Player*>(victim))) plan.bossTank = victim->GetObjectGuid();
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
        auto* instance = static_cast<ScriptedInstance*>(bot->GetMap()->GetInstanceData());
        for (uint32 entry = NPC_ALYSON; entry <= NPC_KORAGG; ++entry)
        {
            Creature* helper = instance->GetSingleCreatureFromStorage(entry, true);
            if (helper && helper->IsInWorld() && helper->IsAlive() && helper->GetSpawnerGuid() == plan.boss)
                helpers[GroupOf(entry)] = helper;
        }
        Creature* small = nullptr;
        auto collect = [&](Creature* creature)
        {
            if (IsSmallAdd(creature, boss) && bot->CanAttack(creature)
                && (!small || std::make_pair(creature->GetHealth(), creature->GetGUIDLow())
                    < std::make_pair(small->GetHealth(), small->GetGUIDLow()))) small = creature;
        };
        MaNGOS::CreatureWorker<decltype(collect)> worker(boss, collect);
        Cell::VisitAllObjects(boss->GetPositionX(), boss->GetPositionY(), bot->GetMap(), worker, 65.0f, true);
        if (small) plan.focus = small->GetObjectGuid();
        for (Creature* helper : helpers) if (helper) plan.actors.push_back(helper->GetObjectGuid());

        Creature* const demon = helpers[GroupOf(NPC_FENSTALKER)];
        // A failed renewal can start before the volley window (e.g. Blind).
        // Keep the actual Banish observation separate from when cover is due.
        if (!demon || PossibleAttackTargetsValue::IsPlayerSkullMarked(demon, bot))
            state.banished.Clear();
        else if (AuraRemaining(demon, 710)) state.banished = demon->GetObjectGuid();
        else if (state.banished != demon->GetObjectGuid()) state.banished.Clear();
        bool gap = false;
        if (demon && state.banished == demon->GetObjectGuid() && !partycontrol::HasBanish(demon))
        {
            gap = plan.bolts || VolleyEdge(plan, now);
            if (!gap)
                for (auto const& task : state.plan.controls)
                    if (task.target == state.banished && sSpellMgr.GetFirstSpellInChain(task.spell) == 710)
                        if (Player* owner = bot->GetMap()->GetPlayer(task.owner))
                            gap = owner->hasUnitState(UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL);
        }
        std::array<partycontrol::ControlExecution, 4> executions{};
        for (unsigned t = 0; t < helpers.size(); ++t)
        {
            if (helpers[t]) executions[t] = partycontrol::ObserveLongControl(bot, helpers[t]);
            state.attempts[t].Observe(helpers[t] ? helpers[t]->GetObjectGuid() : ObjectGuid(),
                boss->IsInCombat(), bool(executions[t]) || (gap && helpers[t] == demon), now);
        }

        static char const* names[] = {"polymorph", "hibernate", "banish", "shackle undead"};
        std::vector<delrissa::Slot> slots;
        bool canRebanish = false;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!EncounterMember(member, bot) || !member->GetPlayerbotAI() || member->isRealPlayer() || PlayerbotAI::IsTank(member)
                || !member->IsWithinDistInMap(boss, 80.0f)) continue;
            for (auto const* name : names)
                if (uint32 id = delrissa::Known(member, name))
                {
                    if (gap && sSpellMgr.GetFirstSpellInChain(id) == 710) canRebanish = true;
                    if (!member->HasCharmer()) slots.push_back({member, id, name, 100});
                }
        }
        std::sort(slots.begin(), slots.end(), [](auto const& a, auto const& b)
        { return std::make_pair(a.owner->GetGUIDLow(), a.spell) < std::make_pair(b.owner->GetGUIDLow(), b.spell); });
        std::array<std::vector<delrissa::ControlEdge>, 4> edges;
        for (unsigned t = 0; t < helpers.size(); ++t)
            if (helpers[t] && !PossibleAttackTargetsValue::IsPlayerSkullMarked(helpers[t], bot))
                for (unsigned s = 0; s < slots.size(); ++s)
                    if (ControlEligible(slots[s], helpers[t]))
                    {
                        // A real player's cast/aura owns its target just like a
                        // bot's. Ability or assignment alone is not execution.
                        if (executions[t])
                            if (Player* owner = bot->GetMap()->GetPlayer(executions[t].owner);
                                // Mind control removes the caster from the available slots,
                                // but their landed control still protects this helper.
                                EncounterMember(owner, bot) && (!owner->HasCharmer()
                                    || AuraRemaining(helpers[t], executions[t].spell) > 0)
                                && (executions[t].owner != slots[s].owner->GetObjectGuid()
                                    || sSpellMgr.GetFirstSpellInChain(executions[t].spell)
                                        != sSpellMgr.GetFirstSpellInChain(slots[s].spell))) continue;
                        // Prefer the opening assignment, while allowing another
                        // compatible control (e.g. Polymorph on a beast) to fill in.
                        auto const& failed = state.attempts[t].failed;
                        auto const retry = failed.find(slots[s].owner->GetObjectGuid());
                        bool const alyson = helpers[t]->GetEntry() == NPC_ALYSON;
                        bool const ready = (alyson || retry != failed.end()) && !executions[t]
                            && InControlPosition(slots[s], helpers[t]);
                        if (retry != failed.end() && (!ready ||
                            WorldTimer::getMSTimeDiff(retry->second, now) < ControlAttempt::Window)) continue;
                        // MatchControls maximizes count first. One priority bit
                        // outweighs all lower bits and all four tie breakers.
                        int quality = 128 << HelperPriority(helpers[t]->GetEntry());
                        if (alyson && ready) quality += 16;
                        if (std::string(slots[s].name) == names[t]) quality += 2;
                        for (auto const& previous : state.plan.controls)
                            if (previous.owner == slots[s].owner->GetObjectGuid()
                                && previous.target == helpers[t]->GetObjectGuid()) quality += 4;
                        edges[t].push_back({s, quality});
                    }
        auto const assignment = delrissa::MatchControls(edges, unsigned(slots.size()));
        for (unsigned t = 0; t < helpers.size(); ++t)
            if (helpers[t] && assignment[t] >= 0)
            {
                auto const& slot = slots[assignment[t]];
                uint32 id = slot.spell;
                if (sSpellMgr.GetFirstSpellInChain(id) == 710)
                {
                    auto const* spell = sSpellTemplate.LookupEntry<SpellEntry>(id);
                    int const until = plan.nextBolts ? int32(plan.nextBolts - now) : 30000;
                    id = BanishRank(until, spell ? int(GetSpellCastTime(spell, slot.owner)) : 1500,
                        slot.owner->HasSpell(710), slot.owner->HasSpell(18647));
                }
                if (!id) continue;
                delrissa::Task task{slot.owner->GetObjectGuid(), helpers[t]->GetObjectGuid(), id, slot.name};
                // Two mages: protect the second sheep but release its cast only
                // once Alyson's control starts or her first owner times out.
                // Existing renewals and other controls work in parallel.
                if (!executions[t] && !executions[0] && state.attempts[0].failed.empty()
                    && !plan.controls.empty()
                    && plan.controls.front().target.GetEntry() == NPC_ALYSON
                    && sSpellMgr.GetFirstSpellInChain(id) == 118)
                    plan.pendingSheep = task;
                else plan.controls.push_back(task);
            }
        for (unsigned t = 0; t < helpers.size(); ++t)
        {
            ObjectGuid caster;
            if (boss->IsInCombat() && !executions[t] && assignment[t] >= 0
                && helpers[t]->GetObjectGuid() != plan.pendingSheep.target)
                caster = slots[assignment[t]].owner->GetObjectGuid();
            state.attempts[t].Assign(caster, now);
        }
        if (canRebanish) CoverBanish(bot, boss, demon, plan);
        // A missing class, death, immunity or a lost assignment leaves a kill
        // target. Never race a controller's first cast with a damage order.
        Creature* uncontrolled = nullptr;
        for (unsigned t = 0; t < helpers.size(); ++t)
        {
            Creature* helper = helpers[t];
            if (!helper || executions[t] || helper->GetObjectGuid() == plan.releasedBanish
                || helper->GetObjectGuid() == plan.pendingSheep.target
                || std::any_of(plan.controls.begin(), plan.controls.end(),
                [&](auto const& task) { return task.target == helper->GetObjectGuid(); })) continue;
            plan.uncontrolled.push_back(helper->GetObjectGuid());
            // A dead banisher's remaining aura still makes the add invulnerable.
            if (!targetpolicy::Allows(PossibleAttackTargetsValue::IgnoreModeOf(helper), false)
                || PossibleAttackTargetsValue::IsImmuneToDamage(helper, bot)) continue;
            if (!uncontrolled || HelperPriority(helper->GetEntry()) > HelperPriority(uncontrolled->GetEntry()))
                uncontrolled = helper;
        }
        if (uncontrolled) plan.focus = uncontrolled->GetObjectGuid();
        state.plan = plan; state.at = now ? now : 1;
        if (std::getenv("BOT_KARA_AUDIT") && boss->IsInCombat()
            && (!state.logged || WorldTimer::getMSTimeDiff(state.logged, now) >= 1000))
        {
            unsigned controlled = 0;
            for (Creature* helper : helpers) if (helper && partycontrol::HasLongControl(helper)) ++controlled;
            sLog.outError("[MALACRASS] tick=%u inst=%u group=%u boss=%u focus=%u assigned=%u controlled=%u bolts=%u next=%u released=%u cover=%u",
                now, bot->GetInstanceId(), bot->GetGroup()->GetId(), boss->GetGUIDLow(),
                plan.focus.GetCounter(), unsigned(plan.controls.size()), controlled, uint32(plan.bolts), plan.nextBolts,
                plan.releasedBanish.GetCounter(), plan.coverTank.GetCounter());
            for (auto const& task : plan.controls)
                sLog.outError("[MALACRASS-CONTROL] tick=%u inst=%u owner=%u target=%u entry=%u spell=%u remaining=%d",
                    now, bot->GetInstanceId(), task.owner.GetCounter(), task.target.GetCounter(), task.target.GetEntry(),
                    task.spell, AuraRemaining(bot->GetMap()->GetUnit(task.target), task.spell));
            state.logged = now ? now : 1;
        }
        return plan;
    }

static bool Protected(Player* bot, Unit* target, Plan const& plan) {
        return plan.active && target->GetSpawnerGuid() == plan.boss
            && (plan.releasedBanish == target->GetObjectGuid() || plan.pendingSheep.target == target->GetObjectGuid()
                || std::any_of(plan.controls.begin(), plan.controls.end(), [&](auto const& task)
                { return task.target == target->GetObjectGuid(); }) || partycontrol::ObserveLongControl(bot, target));
    }

static bool Covering(Player* bot, Unit* target, Plan const& plan)
{
    return target && plan.coverTank == bot->GetObjectGuid() && plan.releasedBanish == target->GetObjectGuid()
        && !partycontrol::HasLongControl(target) && !partycontrol::PendingLongControl(bot, nullptr, target);
}

bool Reserved(Player* bot, Unit* target) {
        if (!target || GroupOf(target->GetEntry()) < 0 || !IsActor(target)) return false;
        Plan const plan = Current(bot);
        return !Covering(bot, target, plan) && Protected(bot, target, plan);
    }

static bool HasProtectedHelper(Player* bot) {
        Plan const plan = Current(bot);
        if (!plan.active) return false;
        if (!plan.controls.empty()) return true;
        for (ObjectGuid const& guid : plan.actors)
            if (guid != plan.boss)
                if (Creature* helper = bot->GetMap()->GetCreature(guid); helper && helper->IsAlive() && Protected(bot, helper, plan))
                    return true;
        return false;
    }

bool SingleTargetOpening(Player* bot, Unit* target) {
        return IsActor(target) && HasProtectedHelper(bot);
    }

bool HoldConsecration(Player* bot) {
        // A helper can enter the eight-second field after this cast or between
        // renewals. Keep the same reservations as the single-target pull.
        return bot && bot->GetMapId() == MapId && bot->getClass() == CLASS_PALADIN && HasProtectedHelper(bot);
    }

bool SeparatedControl(Player* bot, Unit* target) {
        // An assignment protects casts immediately; only landed stationary CC
        // warrants moving the pack. Include Banish and damage-breakable Shackle.
        return target && GroupOf(target->GetEntry()) >= 0 && IsActor(target)
            && (AuraRemaining(target, 118) || AuraRemaining(target, 2637)
                || AuraRemaining(target, 710) || AuraRemaining(target, 9484)) && Reserved(bot, target);
    }

static bool HoldsBossWithBackup(Player* bot, Unit* boss, Plan const& plan) {
        if (!boss || (boss->GetVictim() != bot && plan.bossTank != bot->GetObjectGuid())) return false;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            if (Player* peer = ref->getSource(); peer != bot && EncounterMember(peer, bot)
                && !peer->HasCharmer() && PlayerbotAI::IsTank(peer) && peer->IsWithinDistInMap(boss, 80.0f))
                return true;
        return false;
    }

static Unit* TankFocus(Player* bot, Unit* boss, Plan const& plan)
{
    if (HoldsBossWithBackup(bot, boss, plan)) return boss;
    if (plan.coverTank == bot->GetObjectGuid())
        if (Unit* add = bot->GetMap()->GetUnit(plan.releasedBanish); add && add->IsAlive() && Covering(bot, add, plan))
            return add;
    Unit* focus = bot->GetMap()->GetUnit(plan.focus);
    if (focus && focus->IsAlive() && targetpolicy::Allows(PossibleAttackTargetsValue::IgnoreModeOf(focus), true)
        && !Protected(bot, focus, plan)) return focus;
    return boss;
}

bool CanAssist(Player* bot, Unit* target)
{
    if (!bot || !target || target->GetEntry() != Boss || bot->GetMapId() != MapId
        || !target->IsInCombat() || !target->IsAlive() || !target->IsInMap(bot)
        || !PlayerbotAI::IsTank(bot)) return false;
    // A channel temporarily clears the victim. Use the same holder and
    // temporary Banish cover as TankTargets, without transferring ownership.
    Plan const plan = Current(bot);
    if (!plan.active || plan.boss != target->GetObjectGuid() || plan.focus != plan.boss
        || plan.bossTank.IsEmpty() || plan.coverTank == bot->GetObjectGuid()) return false;
    Player* holder = bot->GetMap()->GetPlayer(plan.bossTank);
    return holder != bot && EncounterMember(holder, bot) && !holder->HasCharmer();
}

bool TankTargets(Player* bot, std::vector<Unit*>& targets) {
        if (!bot || bot->GetMapId() != MapId) return false;
        Creature* boss = ActiveBoss(bot);
        if (!boss || !boss->IsInCombat()) return false;
        Plan const plan = Current(bot);
        if (!plan.active || boss->GetObjectGuid() != plan.boss) return false;
        targets.push_back(TankFocus(bot, boss, plan));
        return true;
    }

Unit* HelperFocus(Player* bot) {
        if (!bot || bot->GetMapId() != MapId || !bot->IsInCombat()) return nullptr;
        Plan const plan = Current(bot);
        if (!plan.active || plan.focus == plan.boss || GroupOf(plan.focus.GetEntry()) < 0) return nullptr;
        Unit* helper = bot->GetMap()->GetUnit(plan.focus);
        return helper && helper->IsAlive() && bot->CanAttack(helper)
            && PossibleAttackTargetsValue::AllowsDamageTarget(helper, bot) ? helper : nullptr;
    }

bool AllowsDamage(Player* bot, Unit* target) { return !Reserved(bot, target); }

bool BuffsReady(Player* bot) {
        bool mage = false;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            if (Player* member = ref->getSource(); EncounterMember(member, bot)
                && !member->isRealPlayer() && delrissa::Known(member, "dampen magic")) mage = true;
        if (!mage) return true;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            if (Player* member = ref->getSource(); EncounterMember(member, bot)
                && !AuraRemaining(member, 604)) return false;
        return true;
    }

bool AssignedControl(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target) {
        if (!bot || caster != bot || !spell || !target || !IsActor(target)) return false;
        for (auto const& task : Current(bot).controls)
            if (task.owner == caster->GetObjectGuid() && task.target == target->GetObjectGuid()
                && sSpellMgr.GetFirstSpellInChain(task.spell) == sSpellMgr.GetFirstSpellInChain(spell->Id)) return true;
        return false;
    }

uint32 RenewBefore(Player* bot, delrissa::Task const& task, uint32 castMs) {
        if (sSpellMgr.GetFirstSpellInChain(task.spell) == 710) return castMs;
        Plan const plan = Current(bot);
        uint32 const now = WorldTimer::getMSTime();
        int maximum = 0;
        Unit* target = bot->GetMap()->GetUnit(task.target);
        if (!target) return castMs + 500;
        AuraRemaining(target, task.spell, &maximum);
        return VolleyEdge(plan, now) ? uint32(std::max(int(castMs + 500), maximum - 6000)) : castMs + 500;
    }

bool PreparationReady(Player* bot) {
        Plan const plan = Current(bot);
        if (!plan.active) return true;
        // Missing, unexecuted controls are kill targets, not an endless ready check.
        return BuffsReady(bot);
    }

bool OpeningControlOwner(Player* bot, Unit* target) {
        if (!bot || !target || target->GetMapId() != MapId || target->GetEntry() != Boss) return false;
        Plan const plan = Current(bot);
        if (!plan.active || plan.boss != target->GetObjectGuid()) return false;
        if (plan.pendingSheep.owner == bot->GetObjectGuid()) return true;
        for (auto const& task : plan.controls)
            if (task.owner == bot->GetObjectGuid()) return true;
        return false;
    }

} // ai::malacrass

namespace ai::malacrass
{
    bool UpdateFocus(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        auto const plan = malacrass::Current(bot);
        if (!plan.active) return false;
        if (!bot->IsInCombat() && !dpsfsm::PartyInCombat(bot, false)) return true;
        // Unassigned helpers take priority, then native summons, then the boss.
        Unit* target = bot->GetMap()->GetUnit(plan.focus);
        // The shared ignore rule keeps casting-only helpers out of tank duties.
        if (PlayerbotAI::IsTank(bot))
        {
            Unit* boss = bot->GetMap()->GetUnit(plan.boss);
            target = TankFocus(bot, boss, plan);
        }
        Unit* ordered = bot->GetVictim();
        if (!PlayerbotAI::IsTank(bot) && ordered && PossibleAttackTargetsValue::IsOrderedFocus(ordered, bot)
            && PossibleAttackTargetsValue::AllowsDamageTarget(ordered, bot)) target = ordered;
        if (!target || PlayerbotAI::IsHeal(bot)
            || !PossibleAttackTargetsValue::AllowsTarget(target, bot)) return true;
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
