#include "playerbot/SpellTargetAdmission.h"
#include "playerbot/EncounterCombat.h"
#include "playerbot/strategy/TankSplit.h"
#include "playerbot/CombatControl.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
// Migrated from playerbot/Janalai*.h (file-architecture move only; bombgrid static state is now single-instance).
#include "playerbot/encounters/janalai/janalai.h"

#include "playerbot/playerbot.h"
#include <iterator>

namespace ai::janalai {

bool IsHatcher(Unit const* unit) {
        return unit && (unit->GetEntry() == HatcherRight || unit->GetEntry() == HatcherLeft);
    }

instance_zulaman* ActiveInstance(Player* bot) {
        if (!bot || !bot->IsInWorld() || bot->GetMapId() != 568 || !bot->GetGroup())
            return nullptr;
        auto* instance = dynamic_cast<instance_zulaman*>(bot->GetMap()->GetInstanceData());
        if (!instance || instance->GetData(TYPE_JANALAI) != IN_PROGRESS) return nullptr;
        // Match encounter admission: late members position as soon as their
        // party engages, before they acquire personal combat or threat.
        if (!bot->IsInCombat())
        {
            Creature* boss = instance->GetSingleCreatureFromStorage(NPC_JANALAI, true);
            if (!partypos::EngagedByParty(bot, boss) || bot->GetDistance(boss) >= 65.0f)
                return nullptr;
        }
        return instance;
    }

bool Center(Player* bot, float& x, float& y, float& z) {
        SpellTargetPosition const* point = sSpellMgr.GetSpellTargetPosition(43098);
        if (bot->GetMapId() != 568 || !point || point->target_mapId != 568) return false;
        x = point->target_X;
        y = point->target_Y;
        z = point->target_Z;
        return true;
    }

bool OnPlatform(Player* bot) {
        float x, y, z;
        // Stay inside the native encounter leash, on the center's floor.
        return Center(bot, x, y, z) && bot->GetPositionX() >= -56.0f
            && bot->GetPositionX() <= -9.0f && std::abs(bot->GetPositionZ() - z) <= 3.0f;
    }

std::vector<Creature*> ArenaCreatures(Player* bot) {
        float x, y, z;
        if (!Center(bot, x, y, z)) return {};
        CreatureList creatures;
        auto check = [=](Creature* creature)
        {
            return creature && creature->IsInWorld()
                && creature->GetDistance(x, y, z, DIST_CALC_NONE) <= 60.0f * 60.0f;
        };
        MaNGOS::CreatureListSearcher<decltype(check)> searcher(creatures, check);
        // Query the encounter's loaded cells, without loading distant grids.
        Cell::VisitAllObjects(x, y, bot->GetMap(), searcher, 60.0f, true);
        return {creatures.begin(), creatures.end()};
    }

bool EntryPoint(Player* bot, float& x, float& y, float& z) {
        if (!Center(bot, x, y, z)) return false;
        x -= 10.0f;
        float const floor = z;
        bot->UpdateGroundPositionZ(x, y, z);
        return std::abs(z - floor) <= 3.0f;
    }

bool SecondFormation(Player* bot) {
        auto* instance = ActiveInstance(bot);
        return instance && (instance->GetJanalaiHatcherWaves() >= 2
            || ((instance->GetJanalaiHatchedEggs(false) >= 20
                || instance->GetJanalaiHatchedEggs(true) >= 20) && Hatchlings(bot).empty()));
    }

bool ReceivingPoint(Player* bot, bool north, float& x, float& y, float& z, float setback) {
        if (!ActiveInstance(bot) || !Center(bot, x, y, z)) return false;
        // Native DoCreateFireWall() south/north sources relative to spell 43098.
        // Stay on their connecting line: fire 3 + player reach 1.5 + clear 5 yards.
        float const southX = 0.4191f, southY = -26.83f;
        float const northX = 0.8787f, northY = 28.09f;
        float const dx = northX - southX, dy = northY - southY;
        float const inset = setback / std::hypot(dx, dy);
        float const fraction = north ? 1.0f - inset : inset;
        x += southX + fraction * dx;
        y += southY + fraction * dy;
        return true;
    }

float FormationAngle(unsigned index) {
        // Align north/south seats 2/7 with the receiving line. Rotate the main
        // tank's seat too, preserving the 36-degree grid around the 30-degree breath.
        return std::atan2(1177.73f - 1122.81f, -33.4373f + 33.8969f)
            + (float(index) - 2.0f) * 2.0f * float(M_PI) / 10.0f;
    }

bool PickupPoint(Player* bot, float& x, float& y, float& z) {
        auto* instance = ActiveInstance(bot);
        if (!instance) return false;
        // The native second hatcher summon opens the northern receiving side.
        // Hatched-egg totals and living adds cannot advance the summon wave.
        return ReceivingPoint(bot, instance->GetJanalaiHatcherWaves() >= 2, x, y, z);
    }

bool HunterPoint(Player* bot, float& x, float& y, float& z) {
        bool const north = SecondFormation(bot);
        float px, py, pz;
        if (!ReceivingPoint(bot, north, px, py, pz) || !Center(bot, x, y, z)) return false;
        float const angle = std::atan2(py - y, px - x)
            + (north ? -30.5f : 30.5f) * float(M_PI) / 180.0f;
        x += 18.094212f * std::cos(angle);
        y += 18.094212f * std::sin(angle);
        return true;
    }

bool HunterTrapPoint(Player* bot, float& x, float& y, float& z) {
        // Preplace on the entrance line, three yards behind the collector.
        // Once the trap exists, the hunter immediately resumes its separate ray.
        return ReceivingPoint(bot, SecondFormation(bot), x, y, z, 12.5f);
    }

std::vector<Creature*> Firewalls(Player* bot) {
        std::vector<Creature*> walls;
        float x, y, z;
        if (!ActiveInstance(bot) || !Center(bot, x, y, z)) return walls;
        for (Creature* wall : ArenaCreatures(bot))
        {
            // These are the same sources used by DoCreateFireWall(), including
            // before their first pulse and without requiring a covered player.
            if (wall && wall->GetEntry() == 21252 && wall->IsInWorld() && wall->IsAlive()
                && wall->GetDistance(x, y, z, DIST_CALC_NONE) <= 60.0f * 60.0f)
                walls.push_back(wall);
        }
        return walls;
    }

float FirewallRadius(Player* bot) {
        SpellEntry const* damage = sSpellTemplate.LookupEntry<SpellEntry>(43114);
        float radius = 0.0f;
        if (damage)
            for (uint8 e = 0; e < MAX_EFFECT_INDEX; ++e)
                if (damage->Effect[e] == SPELL_EFFECT_SCHOOL_DAMAGE
                    || (damage->Effect[e] == SPELL_EFFECT_APPLY_AURA
                        && damage->EffectApplyAuraName[e] == SPELL_AURA_PERIODIC_DAMAGE))
                    if (SpellRadiusEntry const* entry = sSpellRadiusStore.LookupEntry(damage->EffectRadiusIndex[e]))
                        radius = std::max(radius, GetSpellRadius(entry));
        return radius > 0.0f ? radius + bot->GetCombatReach() + 2.0f : 0.0f;
    }

ArenaBounds FirewallBounds(Player* bot, std::vector<Creature*> const& walls, float margin) {
        ArenaBounds bounds;
        float x, y, z;
        if (!Center(bot, x, y, z)) return bounds;
        for (Creature* wall : walls)
        {
            float const dx = wall->GetPositionX() - x, dy = wall->GetPositionY() - y;
            // Staying on the inner side of each source is a positioning rule;
            // the actual circular damage footprint is also checked on routes.
            if (std::abs(dx) > std::abs(dy))
            {
                if (dx < 0.0f) bounds.left = std::max(bounds.left, wall->GetPositionX() + margin);
                else bounds.right = std::min(bounds.right, wall->GetPositionX() - margin);
            }
            else if (dy < 0.0f) bounds.bottom = std::max(bounds.bottom, wall->GetPositionY() + margin);
            else bounds.top = std::min(bounds.top, wall->GetPositionY() - margin);
        }
        return bounds;
    }

bool Inside(ArenaBounds const& bounds, float x, float y) {
        return x >= bounds.left && x <= bounds.right && y >= bounds.bottom && y <= bounds.top;
    }

bool FirewallPointSafe(Player* bot, float x, float y) {
        if (!ActiveInstance(bot)) return true;
        return Inside(FirewallBounds(bot, Firewalls(bot), FirewallRadius(bot)), x, y);
    }

bool IsPackCaster(Player const* bot) {
        return bot->getClass() == CLASS_MAGE || bot->getClass() == CLASS_WARLOCK;
    }

bool AtPickupPoint(Player* bot, Unit const* target, float radius) {
        float x, y, z;
        return PickupPoint(bot, x, y, z)
            && target->GetDistance(x, y, z, DIST_CALC_NONE) <= radius * radius;
    }

bool UnslowedHatchling(Unit const* target) {
        return target->GetEntry() == NPC_HATCHLING
            && target->GetMaxNegativeAuraModifier(SPELL_AURA_MOD_DECREASE_SPEED) == 0;
    }

Tanks AssignTanks(Player* bot) {
        Group* group = bot->GetGroup();
        Tanks tanks;
        std::vector<Player*> available;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || member->IsGameMaster() || !member->IsInWorld() || !member->IsAlive() || !member->IsInMap(bot)
                || !PlayerbotAI::IsTank(member))
                continue;
            available.push_back(member);
            if (group->IsLeader(member->GetObjectGuid())) tanks.main = member;
        }

        // [2026-11-29 站长口径] **防骑只拉小怪，Boss 由另一个坦克拉**。
        // 队长身份不能再把防骑顶成 main：一旦是 main，`TryPickup()` 走的是
        // KeepTankTarget(boss) 分支，整波幼龙他一下都不会碰。
        if (tanks.main && tanks.main->getClass() == CLASS_PALADIN)
            for (Player* member : available)
                if (member->getClass() != CLASS_PALADIN) { tanks.main = member; break; }
        if (!tanks.main)
            for (Player* member : available)
                if (!tanks.main || (tanks.main->getClass() == CLASS_PALADIN && member->getClass() != CLASS_PALADIN))
                    tanks.main = member;

        for (Player* member : available)
            if (member != tanks.main && (!tanks.adds || member->getClass() == CLASS_PALADIN))
                tanks.adds = member;
        return tanks;
    }

bool LooseHatchling(Player* bot, Unit* target) {
        if (!target || target->GetEntry() != NPC_HATCHLING || !ActiveInstance(bot)) return false;
        auto const tanks = AssignTanks(bot);
        Player* collector = tanks.adds ? tanks.adds : tanks.main;
        return encountercombat::waves::LooseFor(collector, target);
    }

bool CollectorAwaitingHatchlings(Player* bot) {
        return encountercombat::waves::WisdomCollector(bot) && Hatchlings(bot).empty();
    }

bool CollectorBossTarget(Player* bot, Unit* target) {
        return target && target->GetEntry() == NPC_JANALAI && encountercombat::waves::WisdomCollector(bot);
    }

WarlockPhase WarlockWork(Player* bot) {
        if (bot->getClass() != CLASS_WARLOCK || !ActiveInstance(bot)) return WarlockPhase::None;
        if (!Hatchlings(bot).empty()) return WarlockPhase::Hatchlings;
        for (Creature* hatcher : ArenaCreatures(bot))
            if (hatcher && IsHatcher(hatcher)
                && hatcher->IsInWorld() && hatcher->IsAlive()) return WarlockPhase::Hatcher;
        return WarlockPhase::Boss;
    }

bool CollectorRecovering(Player* bot) {
        if (!CollectorAwaitingHatchlings(bot)) return false;
        for (Creature* hatcher : ArenaCreatures(bot))
            if (hatcher && IsHatcher(hatcher)
                && hatcher->IsInWorld() && hatcher->IsAlive()) return false;
        return true;
    }

static std::vector<Player*> FormationMembers(Player* bot)
{
    Group* group = bot->GetGroup();
    std::vector<Player*> members;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->getSource();
        if (member && !member->IsGameMaster() && member->IsInWorld() && member->IsAlive() && member->IsInMap(bot))
            members.push_back(member);
    }
    std::sort(members.begin(), members.end(), [group](Player* lhs, Player* rhs)
    {
        bool const lhsLeader = group->IsLeader(lhs->GetObjectGuid());
        bool const rhsLeader = group->IsLeader(rhs->GetObjectGuid());
        if (lhsLeader != rhsLeader) return lhsLeader;
        return lhs->GetGUIDLow() < rhs->GetGUIDLow();
    });
    return members;
}

static bool GroundSlot(Player* bot, Creature* boss, float x, float y, float z, partypos::Slot& out)
{
    if (!FirewallPointSafe(bot, x, y))
        return false;
    bot->UpdateGroundPositionZ(x, y, z);
    out.guid = bot->GetGUIDLow();
    out.role = partypos::RoleOf(bot, boss);
    out.x = x;
    out.y = y;
    out.z = z;
    return true;
}

bool PositionActive(Player* bot, Creature* boss)
{
    if (!janalai::OnPlatform(bot)) return true;
    if (PlayerbotAI::IsTank(bot)) return true;
    Unit* target = bot->GetVictim();
    if (target && janalai::IsHatcher(target) && !PlayerbotAI::IsHeal(bot)) return false;
    return partypos::RoleOf(bot, boss) != partypos::ROLE_MELEE || !target
        || target->GetEntry() != NPC_HATCHLING;
}

static bool PickupSlot(Player* bot, Creature* boss, partypos::Slot& out)
{
    float x, y, z;
    if (!janalai::Center(bot, x, y, z)) return false;
    auto members = FormationMembers(bot);
    auto const tanks = janalai::AssignTanks(bot);
    bool const north = janalai::SecondFormation(bot);
    Player* hunter = nullptr;
    for (Player* member : members)
        if (member->getClass() == CLASS_HUNTER && member != tanks.main && member != tanks.adds)
        { hunter = member; break; }
    // Reserve the tank/hunter lanes, then fill the remaining rays
    // on a 36-degree grid. The native breath is a 30-degree cone.
    bool used[10] = {};
    if (tanks.main) used[5] = true;
    if (tanks.adds)
    {
        auto* instance = janalai::ActiveInstance(bot);
        bool const collectorNorth = janalai::CollectorRecovering(tanks.adds) ? north
            : instance && instance->GetJanalaiHatcherWaves() >= 2;
        used[collectorNorth ? 2 : 7] = true;
    }
    if (hunter) used[north ? 1 : 8] = true;
    members.erase(std::remove_if(members.begin(), members.end(), [&](Player* member)
    { return member == tanks.main || member == tanks.adds || member == hunter; }), members.end());
    std::stable_sort(members.begin(), members.end(), [](Player* a, Player* b)
    { return janalai::IsPackCaster(a) && !janalai::IsPackCaster(b); });
    for (Player* member : members)
    {
        bool const caster = janalai::IsPackCaster(member);
        bool const melee = partypos::RoleOf(member, boss) == partypos::ROLE_MELEE;
        float const desired = caster ? (north ? 7.0f : 2.0f) : 0.0f;
        int best = -1;
        float score = 11.0f;
        for (int i = 0; i < 10; ++i)
        {
            float const gap = std::abs(float(i) - desired);
            float const candidate = std::min(gap, 10.0f - gap);
            if (!used[i] && candidate < score) { best = i; score = candidate; }
        }
        if (best < 0) return false;
        used[best] = true;
        if (member != bot) continue;
        float const angle = janalai::FormationAngle(unsigned(best));
        // Rotating seat 4 toward west puts a 15-yard ranged seat
        // beyond the west firewall's safe edge; shorten that ray.
        float const radius = melee ? bot->GetCombinedCombatReach(boss, true) * 0.75f
            // Leave range for the 30-yard seed and Blizzard on either side.
            : caster ? 9.5f : best == 4 ? 13.0f : 15.0f;
        x += radius * std::cos(angle); y += radius * std::sin(angle);
        return partypos::SafeFromHazards(bot, x, y) && GroundSlot(bot, boss, x, y, z, out);
    }
    return false;
}

static bool HoldingBombPoint(Player* bot);

bool PositionSlot(Player* bot, Creature* boss, partypos::Slot& out)
{
    // Grid and formation both use BossMechanic. Keep a reached slot rather
    // than declining it: SlotFor would otherwise fall through to formation.
    if (HoldingBombPoint(bot))
    {
        out.guid = bot->GetGUIDLow();
        out.role = partypos::RoleOf(bot, boss);
        out.x = bot->GetPositionX(); out.y = bot->GetPositionY(); out.z = bot->GetPositionZ();
        return true;
    }
    if (!janalai::OnPlatform(bot))
    {
        float sx, sy, sz;
        return janalai::EntryPoint(bot, sx, sy, sz) && partypos::SafeFromHazards(bot, sx, sy)
            && GroundSlot(bot, boss, sx, sy, sz, out);
    }
    if (!PositionActive(bot, boss)) return false;
    auto members = FormationMembers(bot);
    bool const tank = PlayerbotAI::IsTank(bot);

    float sx, sy, sz;
    if (tank)
    {
        auto const tanks = janalai::AssignTanks(bot);
        if (bot == tanks.main)
        {
            if (!janalai::Center(bot, sx, sy, sz)) return false;
            float const angle = janalai::FormationAngle(5);
            float const radius = bot->GetCombinedCombatReach(boss, true) * 0.70f;
            sx += radius * std::cos(angle); sy += radius * std::sin(angle);
        }
        else if (janalai::CollectorRecovering(bot))
        {
            float px, py, pz;
            if (!janalai::ReceivingPoint(bot, janalai::SecondFormation(bot), px, py, pz)) return false;
            // Recover in melee of the actual boss, not an empty nominal center.
            sx = boss->GetPositionX(); sy = boss->GetPositionY(); sz = boss->GetPositionZ();
            float const angle = std::atan2(py - sy, px - sx);
            float const radius = bot->GetCombinedCombatReach(boss, true) * 0.70f;
            sx += radius * std::cos(angle); sy += radius * std::sin(angle);
        }
        else if (!janalai::PickupPoint(bot, sx, sy, sz)) return false;
        return GroundSlot(bot, boss, sx, sy, sz, out);
    }
    if (bot->getClass() == CLASS_HUNTER)
    {
        auto const hunter = std::find_if(members.begin(), members.end(), [](Player* member)
        { return member->getClass() == CLASS_HUNTER; });
        if (hunter != members.end() && *hunter == bot)
        {
            bool const point = janalai::NeedsFrostTrapPlacement(bot)
                ? janalai::HunterTrapPoint(bot, sx, sy, sz) : janalai::HunterPoint(bot, sx, sy, sz);
            return point && GroundSlot(bot, boss, sx, sy, sz, out);
        }
    }
    return PickupSlot(bot, boss, out);
}

bool AllowsTarget(Player* bot, Unit* target) {
        if (target->GetMapId() != 568 || (target->GetEntry() != NPC_HATCHLING
            && target->GetEntry() != NPC_JANALAI && !IsHatcher(target)))
            return true;
        auto* instance = ActiveInstance(bot);
        if (!instance) return true;
        if (IsHatcher(target)) return instance->GetJanalaiHatcherToKeep() != target->GetObjectGuid();
        if (!PlayerbotAI::IsTank(bot)) return true;

        auto const tanks = AssignTanks(bot);
        if (!tanks.adds) return true;
        if (target->GetEntry() == NPC_HATCHLING) return bot == tanks.adds;
        return true;
    }

// The collector history is per instance, outside bombgrid::Begin's wave reset.
// Like the creature list, add GUIDs are only updated on this instance's map thread.
struct Holder
{
    bombgrid::State state;
    std::mutex mutex;
    encountercombat::waves::Pickups collected;
    uint32 rosterTick = 0;
    bool needsSlow = false;
    ObjectGuid collector;
    uint32 touched = 0;
};

static std::shared_ptr<Holder> InstanceState(Player* bot)
{
    static std::mutex statesMutex;
    static std::map<uint32, std::shared_ptr<Holder>> states;
    static uint32 cleanupAt = 0;
    std::lock_guard<std::mutex> registry(statesMutex);
    uint32 const now = WorldTimer::getMSTime();
    if (!cleanupAt || WorldTimer::getMSTimeDiff(cleanupAt, now) >= 30000)
    {
        cleanupAt = now ? now : 1;
        for (auto it = states.begin(); it != states.end(); )
            if (WorldTimer::getMSTimeDiff(it->second->touched, now) > 120000) it = states.erase(it);
            else ++it;
    }
    auto& found = states[bot->GetInstanceId()];
    if (!found) found = std::make_shared<Holder>();
    found->touched = now;
    return found;
}

static bool HoldingBombPoint(Player* bot)
{
    auto holder = InstanceState(bot);
    std::lock_guard<std::mutex> lock(holder->mutex);
    auto const& state = holder->state;
    if (!state.active) return false;
    auto const it = state.members.find(bot->GetObjectGuid());
    if (it == state.members.end() || !it->second.controlled) return false;
    // A newer escape route is not a stationary grid assignment.
    if (it->second.spline != bot->movespline->GetId() && !bot->movespline->Finalized()) return false;
    // Before the first marker Tick holds the teleport landing position.
    if (!state.warning) return true;
    size_t const goal = it->second.goal;
    if (goal >= state.points.size()) return false;
    auto const& point = state.points[goal];
    return point.safe && partypos::ReachedPoint2d(bot, point.x, point.y, 0.5f);
}

encountercombat::ThreatDecision PackThreat(Player* bot, Unit* target)
{
    using namespace encountercombat;
    // The permanent OT release belongs to this encounter's hatchlings only.
    if (!target || !target->IsCreature() || !waves::IsHatchling(target)
        || !target->IsAlive() || !target->IsInWorld() || !target->IsInMap(bot)
        || !target->IsInCombat() || target->GetCombatManager().IsInEvadeMode()
        || PlayerbotAI::IsTank(bot) || combatcontrol::IsImmuneToTaunt(target)
        || !static_cast<Creature*>(target)->IsTemporarySummon() || !ActiveInstance(bot)) return {};
    auto history = InstanceState(bot);
    // Resolve a hit between two arena observations without scanning the raid.
    Unit* victim = target->GetVictim();
    Player* collector = victim && victim->IsPlayer() && victim->GetObjectGuid() == history->collector
        ? static_cast<Player*>(victim) : nullptr;
    waves::ObservePickup(history->collected, target, collector);
    auto const it = history->collected.find(target->GetObjectGuid());
    if (it == history->collected.end()) return {ThreatAction::Hold, true};
    return {it->second.clear ? ThreatAction::Allow : ThreatAction::Default, true};
}

bool NeedsPackSlow(Player* bot) {
        return InstanceState(bot)->needsSlow;
    }

std::vector<Creature*> Hatchlings(Player* bot) {
        std::vector<Creature*> adds;
        float x, y, z;
        if (!Center(bot, x, y, z)) return adds;
        auto history = InstanceState(bot);
        bool needsSlow = false;
        for (Creature* add : ArenaCreatures(bot))
        {
            if (!add || add->GetEntry() != NPC_HATCHLING) continue;
            if (!add->IsAlive() || !add->IsInCombat() || add->GetCombatManager().IsInEvadeMode())
            {
                history->collected.erase(add->GetObjectGuid());
                continue;
            }
            if (!bot->CanAttack(add) || add->GetDistance(x, y, z, DIST_CALC_NONE) >= 60.0f * 60.0f) continue;
            if (!needsSlow && !targetpolicy::IgnoresAoe(PossibleAttackTargetsValue::IgnoreModeOf(add)))
                needsSlow = !tanksplit::WaveHeldByParty(bot, add);
            adds.push_back(add);
        }
        // Decide the slow duty before estimating this wave's damage roster.
        bool const changed = history->needsSlow != needsSlow;
        history->needsSlow = needsSlow;
        if (adds.empty()) return adds;
        Player* collector = nullptr;
        uint32 const tick = WorldTimer::tickTime();
        if (changed || history->rosterTick != tick || !history->collector)
        {
            history->rosterTick = tick;
            collector = bot->GetGroup() ? encountercombat::waves::Collector(bot) : nullptr;
            history->collector = collector ? collector->GetObjectGuid() : ObjectGuid();
        }
        else collector = bot->GetMap()->GetPlayer(history->collector);
        for (Creature* add : adds)
            encountercombat::waves::ObservePickup(history->collected, add, collector);
        return adds;
    }

bool HeldBy(Player* tank, Creature* add) {
        return add->GetVictim() == tank && add->getThreatManager().getThreat(tank) > 0.0f;
    }

bool CollectingHatchlings(Player* bot) {
        if (!ActiveInstance(bot)) return false;
        auto const tanks = AssignTanks(bot);
        return bot == (tanks.adds ? tanks.adds : tanks.main) && !Hatchlings(bot).empty();
    }

bool HoldAgainstHatchlings(Player* bot) {
        // Only ordinary pursuit/flee decisions use this; hazard escape keeps its priority.
        return ActiveInstance(bot) && !PlayerbotAI::IsTank(bot) && !Hatchlings(bot).empty();
    }

bool DamageTargetCollected(Player* bot, Unit* target) {
        if (!target || target->GetEntry() != NPC_HATCHLING || !ActiveInstance(bot) || PlayerbotAI::IsTank(bot))
            return true;
        auto const tanks = AssignTanks(bot);
        Player* collector = tanks.adds ? tanks.adds : tanks.main;
        return collector && HeldBy(collector, static_cast<Creature*>(target));
    }

Player* HatchlingProtectionTarget(Player* bot) {
        if (bot->getClass() != CLASS_PALADIN) return nullptr;
        auto* instance = ActiveInstance(bot);
        if (!instance) return nullptr;
        Creature* boss = instance->GetSingleCreatureFromStorage(NPC_JANALAI, true);
        if (!boss || !boss->IsAlive() || !boss->IsInCombat()) return nullptr;
        // An actual hatchling victim needs protection in every encounter phase.
        Player* target = nullptr;
        for (Creature* add : Hatchlings(bot))
        {
            Unit* victim = add->GetVictim();
            if (!victim || !victim->IsPlayer()) continue;
            Player* member = static_cast<Player*>(victim);
            if (member->getClass() != CLASS_WARLOCK || !member->IsAlive() || !member->IsInWorld()
                || !member->IsInMap(bot) || member->GetGroup() != bot->GetGroup()
                || member->HasAura(25771) || member->IsImmuneToDamage(SPELL_SCHOOL_MASK_NORMAL)) continue;
            if (!target || member->GetObjectGuid() < target->GetObjectGuid()) target = member;
        }
        return target;
    }

bool CastTaunt(PlayerbotAI* ai, Creature* enemy) {
        Player* bot = ai->GetBot();
        Unit* target = enemy;
        uint32 spell = 0;
        switch (bot->getClass())
        {
            case CLASS_DRUID: spell = 6795; break;
            case CLASS_WARRIOR: spell = 355; break;
            case CLASS_PALADIN:
                spell = 31789;
                target = enemy->GetVictim();
                if (!target || !target->IsPlayer() || target == bot
                    || !bot->GetGroup()->IsMember(target->GetObjectGuid()))
                    return false;
                break;
            default: return false;
        }
        return sServerFacade.IsSpellReady(bot, spell) && ai->CanCastSpell(spell, target, 0)
            && ai->CastSpell(spell, target);
    }

void KeepTankTarget(PlayerbotAI* ai, Creature* target) {
        Player* bot = ai->GetBot();
        if (bot->GetVictim() == target || !bot->Attack(target, true)) return;
        ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Set(target->GetObjectGuid());
        bot->SetSelectionGuid(target->GetObjectGuid());
    }

bool TryPickup(PlayerbotAI* ai, instance_zulaman* instance, std::vector<Creature*> const& adds) {
        Player* bot = ai->GetBot();
        if (!PlayerbotAI::IsTank(bot)) return false;
        auto const tanks = AssignTanks(bot);
        if (bot == tanks.main && (tanks.adds || adds.empty()))
        {
            Creature* boss = instance->GetSingleCreatureFromStorage(NPC_JANALAI, true);
            if (!boss || !boss->IsAlive() || !bot->CanAttack(boss)) return false;
            KeepTankTarget(ai, boss);
            if (boss->GetVictim() != bot) return CastTaunt(ai, boss);
            return false;
        }
        if (adds.empty() || bot != (tanks.adds ? tanks.adds : tanks.main)) return false;

        Creature* melee = nullptr;
        Creature* pickup = nullptr;
        for (Creature* add : adds)
        {
            if (!bot->IsWithinLOSInMap(add)) continue;
            bool const held = HeldBy(bot, add);
            if (bot->CanReachWithMeleeAttack(add)
                && (!melee || (held != HeldBy(bot, melee) ? !held
                    : bot->GetDistance(add) < bot->GetDistance(melee))))
                melee = add;
            if (!held && (!pickup || bot->GetDistance(add) < bot->GetDistance(pickup)))
                pickup = add;
        }

        // Keep the collector at its receiving position. Ranged pickups must not
        // become a melee chase target while the hatchlings are still approaching.
        if (melee) KeepTankTarget(ai, melee);
        if (!pickup) return false;
        if (CastTaunt(ai, pickup)) return true;
        if (bot->getClass() == CLASS_PALADIN)
            for (uint32 shield : {32700u, 32699u, 31935u})
                if (bot->HasSpell(shield))
                    return sServerFacade.IsSpellReady(bot, shield) && ai->CanCastSpell(shield, pickup, 0)
                        && ai->CastSpell(shield, pickup);
        return false;
    }

bool NeedsFrostTrapPlacement(Player* bot) {
        auto* instance = ActiveInstance(bot);
        if (!instance || bot->getClass() != CLASS_HUNTER
            || (instance->GetJanalaiHatchedEggs(false) == 20 && instance->GetJanalaiHatchedEggs(true) == 20))
            return false;
        SpellEntry const* spell = sSpellTemplate.LookupEntry<SpellEntry>(FrostTrapSpell);
        return spell && bot->HasSpell(FrostTrapSpell) && bot->IsSpellReady(*spell)
            && !bot->GetGameObject(FrostTrapSpell) && Hatchlings(bot).empty();
    }

bool TryFrostTrap(PlayerbotAI* ai, Player* bot, std::vector<Creature*> const& hatchlings) {
        SpellEntry const* spell = sSpellTemplate.LookupEntry<SpellEntry>(FrostTrapSpell);
        if (!spell || !bot->HasSpell(FrostTrapSpell) || !bot->IsSpellReady(*spell)
            || bot->GetGameObject(FrostTrapSpell))
            return false;

        GameObjectInfo const* trap = ObjectMgr::GetGameObjectInfo(spell->EffectMiscValue[EFFECT_INDEX_0]);
        if (!trap || trap->type != GAMEOBJECT_TYPE_TRAP)
            return false;
        SpellEntry const* aura = sSpellTemplate.LookupEntry<SpellEntry>(trap->trap.spellId);
        if (!aura)
            return false;

        // Match GameObject::Update's trigger radius separately from the slow radius.
        float const triggerRadius = float(trap->trap.diameter) * (trap->GetLockId() == 12 ? 1.0f : 0.5f);
        float const slowRadius = GetSpellRadius(sSpellRadiusStore.LookupEntry(aura->EffectRadiusIndex[EFFECT_INDEX_0]));
        if (triggerRadius <= 0.0f || slowRadius <= 0.0f)
            return false;

        bool const preplace = hatchlings.empty() && NeedsFrostTrapPlacement(bot);
        float pickupX, pickupY, pickupZ;
        if (preplace)
        {
            if (!HunterTrapPoint(bot, pickupX, pickupY, pickupZ)
                || !partypos::ReachedPoint2d(bot, pickupX, pickupY, 1.5f))
                return false;
            // Face the planned receiving side even while the native hatcher
            // counter still belongs to the cleared first wave.
            if (!ReceivingPoint(bot, SecondFormation(bot), pickupX, pickupY, pickupZ)) return false;
            bot->SetFacingTo(bot->GetAngle(pickupX, pickupY));
        }
        // Spell 13809 uses TARGET_LOCATION_CASTER_FRONT, not GetClosePoint's
        // bounding-radius fallback. Match the native destination and collision.
        float radius = GetSpellRadius(sSpellRadiusStore.LookupEntry(spell->EffectRadiusIndex[EFFECT_INDEX_0]));
        bot->ApplySpellMod(FrostTrapSpell, SPELLMOD_RADIUS, radius, false);
        if (bot->IsMoving() && !bot->IsWalking()) radius += AOE_LEEWAY;
        Position destination;
        bot->GetFirstCollisionPosition(destination, radius, bot->GetOrientation());
        float const x = destination.x, y = destination.y, z = destination.z;
        unsigned const count = encountercombat::CountUnslowed(hatchlings, x, y, z, slowRadius);
        if (!preplace && count < MinSlowTargets)
            return false;

        bool const hatchlingInTriggerRange = std::any_of(hatchlings.begin(), hatchlings.end(), [&](Creature* hatchling)
        {
            return hatchling->GetDistance(x, y, z, DIST_CALC_NONE) < triggerRadius * triggerRadius;
        });
        if ((!preplace && !hatchlingInTriggerRange) || !ai->CanCastSpell(FrostTrapSpell, bot, 0)
            || !ai->CastSpell(FrostTrapSpell, bot))
            return false;

        sLog.outDebug("[ZA] Janalai hatchling slow bot=%s spell=%u targets=%u",
            bot->GetName(), FrostTrapSpell, count);
        return true;
    }

static bool RearLeak(Creature* add) {
        Unit* victim = add->GetVictim();
        if (!victim || !victim->IsPlayer() || !victim->IsAlive()) return false;
        auto* player = static_cast<Player*>(victim);
        return !PlayerbotAI::IsTank(player) && (PlayerbotAI::IsHeal(player)
            || (player->GetPlayerbotAI() && player->GetPlayerbotAI()->IsRanged(player)));
    }

bool HoldConsecration(Player* bot) {
        if (!encountercombat::waves::WisdomCollector(bot)) return false;
        auto const adds = Hatchlings(bot);
        if (adds.empty()) return true;

        // A passing hatchling is not a pack. After a scatter, refresh on
        // the group already here even if more are still running in.
        constexpr float radius = 8.0f;
        if (AtPickupPoint(bot, bot, radius)) return false;
        unsigned heldNearby = 0;
        for (Creature* add : adds)
        {
            if (add->GetDistance(bot, true, DIST_CALC_NONE) > radius * radius) continue;
            if (HeldBy(bot, add))
            {
                if (++heldNearby >= 2) return false;
            }
            else if (RearLeak(add) && add->CanReachWithMeleeAttack(add->GetVictim())
                && bot->IsWithinLOSInMap(add, true)) return false;
        }
        return true;
    }

bool RescueNova(Player* bot, Unit* target) {
        if (!bot || bot->getClass() != CLASS_MAGE || !ActiveInstance(bot)
            || (target && target->GetEntry() != NPC_HATCHLING)) return false;
        Player* tank = AssignTanks(bot).adds;
        if (!tank || !tank->IsAlive()) return false;
        float const radius = encountercombat::RescueNovaRadius(bot);
        if (radius <= 0.0f) return false;
        unsigned count = 0;
        bool emergency = false;
        for (Creature* add : Hatchlings(bot))
        {
            // PUSH_SRC_CENTER adds only the uncontrolled target's reach.
            float const reach = radius + (add->IsControlledByPlayer() ? 0.0f : add->GetCombatReach());
            if (!bot->IsInMap(add) || bot->GetDistance(add, true, DIST_CALC_NONE) > reach * reach
                || !bot->IsWithinLOSInMap(add, true)) continue;
            if (!RearLeak(add))
            {
                if (!tank->CanReachWithMeleeAttack(add)) return false;
                continue;
            }
            if (add->hasUnitState(UNIT_STAT_ROOT)) continue;
            Unit* victim = add->GetVictim();
            if (add->CanReachWithMeleeAttack(victim)) emergency = true;
            if (add->IsWithinDistInMap(victim, 8.f) && tank->IsWithinDistInMap(add, 30.f)
                && tank->IsWithinLOSInMap(add, true)) ++count;
        }
        return emergency || count >= MinSlowTargets;
    }

bool TryAreaSlow(PlayerbotAI* ai, std::vector<Creature*> const& hatchlings) {
        Player* bot = ai->GetBot();
        if (ai->SkillIssuedThisTick()
            || bot->IsNonMeleeSpellCasted(false, false, true))
            return false;

        switch (bot->getClass())
        {
            case CLASS_MAGE:
            {
                if (hatchlings.empty()) return false;
                if (bot->HasSpell(122) && bot->IsSpellReady(122) && !bot->HasGCD(nullptr)
                    && RescueNova(bot, nullptr) && ai->CastSpell(122u, bot)) return true;
                return encountercombat::TryPackSlow(ai, hatchlings, InstanceState(bot)->collected);
            }
            case CLASS_HUNTER:
                return TryFrostTrap(ai, bot, hatchlings);
            default:
                return false;
        }
    }

} // ai::janalai

namespace ai::janalai::bombgrid {

float Radius(uint32 spell) {
        float radius = 0;
        if (SpellEntry const* info = sSpellTemplate.LookupEntry<SpellEntry>(spell))
            for (uint8 e = 0; e < MAX_EFFECT_INDEX; ++e)
                if (SpellRadiusEntry const* entry = sSpellRadiusStore.LookupEntry(info->EffectRadiusIndex[e]))
                    radius = std::max(radius, GetSpellRadius(entry));
        return radius;
    }

void Begin(Player* bot, State& state) {
        auto points = std::move(state.points);
        bool const firewallReady = state.firewallReady;
        float const previousWallRadius = state.wallRadius;
        state = State{};
        state.points = std::move(points);
        state.active = true;
        Center(bot, state.x, state.y, state.z);
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            if (Player* member = ref->getSource(); member && !member->IsGameMaster() && member->IsInMap(bot))
                state.margin = std::max(state.margin, 1.0f + member->GetObjectBoundingRadius());
        state.bombRadius = Radius(42630) + state.margin;
        state.wallRadius = Radius(43114) + state.margin;
        state.firewallReady = firewallReady && state.wallRadius <= previousWallRadius;
        if (state.points.empty())
        {
            state.points.reserve(std::size(BombPoints));
            for (auto const& point : BombPoints)
                state.points.push_back({point.x, point.y, state.z});
        }
        else for (auto& point : state.points)
            point.safe = (!point.checked || point.terrainSafe) && point.arenaSafe;
    }

void Update(Player* bot, Creature* boss, State& state, bool throwing,
    std::unique_lock<std::mutex>* lock) {
        uint32 const tick = WorldTimer::tickTime();
        if (state.tick == tick && state.touched) return;
        state.tick = tick;
        state.touched = WorldTimer::getMSTime();
        state.warning = false;
        for (uint32 entry : {23920u, 21252u})
        {
            if (entry == 21252 && state.firewallReady) continue;
            CreatureList objects;
            GetCreatureListWithEntryInGrid(objects, boss, entry, 60.0f);
            float const radius = entry == 23920 ? state.bombRadius : state.wallRadius;
            for (Creature* object : objects)
            {
                if (!object->IsAlive() || !object->IsInWorld()) continue;
                if (entry == 23920)
                {
                    if (!object->HasAura(42629)) continue;
                    state.warning = true;
                }
                if (state.seen.insert(object->GetObjectGuid()).second)
                    pointgrid::ExcludeCircle(state.points, {object->GetPositionX(), object->GetPositionY(), radius});
            }
            // Firewall triggers are permanent fixed spawns, not wave summons.
            // Cache their exclusion mask once, including across bomb waves.
            if (entry == 21252 && !objects.empty())
            {
                state.firewallReady = true;
                std::vector<Creature*> walls(objects.begin(), objects.end());
                auto const bounds = FirewallBounds(bot, walls, radius);
                for (auto& point : state.points)
                {
                    point.arenaSafe = Inside(bounds, point.x, point.y);
                    for (Creature* wall : walls)
                        if (std::hypot(point.x-wall->GetPositionX(),point.y-wall->GetPositionY()) <= radius)
                            point.arenaSafe = false;
                    if (!point.arenaSafe) point.safe = false;
                }
            }
        }
        // Center connectivity is baked into BombPoints. Resolve the actual
        // floor height once per instance, outside the shared state lock.
        unsigned budget = 4;
        while (state.cursor < state.points.size() && budget)
        {
            size_t const index = state.cursor++;
            Point const current = state.points[index];
            if (!current.safe) continue;
            if (current.checked)
            {
                state.points[index].safe = current.terrainSafe;
                continue;
            }
            --budget;
            float const centerZ = state.z;
            float z = current.z;
            if (lock) lock->unlock();
            bool const valid = partypos::TerrainOK(bot->GetMap(), centerZ, current.x, current.y, z);
            if (lock) lock->lock();
            if (index >= state.points.size()) continue;
            Point& point = state.points[index];
            if (point.x != current.x || point.y != current.y) continue;
            point.checked = true;
            if (!valid) point.safe = point.terrainSafe = false;
            else point.z = z;
        }
        if (state.throwing && !throwing)
        {
            size_t safe = 0;
            for (auto const& point : state.points) if (point.safe && point.checked) ++safe;
            sLog.outError("[JANALAI-GRID] inst=%u phase=ready points=%u safe=%u checked=%u sources=%u",
                bot->GetInstanceId(), uint32(state.points.size()), uint32(safe), uint32(state.cursor), uint32(state.seen.size()));
        }
        state.throwing = throwing;
    }

bool Tick(PlayerbotAI* ai, bool* safeToCast) {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (safeToCast) *safeToCast = false;
        auto* instance = ActiveInstance(bot);
        if (!instance) return false;
        Creature* boss = instance->GetSingleCreatureFromStorage(NPC_JANALAI, true);
        if (!boss) return false;
        bool const throwing = boss->HasAura(42621);
        auto holder = InstanceState(bot);
        std::unique_lock<std::mutex> lock(holder->mutex);
        State& state = holder->state;
        // The whole group observes the same wave. An individual missing a goal
        // must never end the warning or release anybody else's route.
        if (state.points.empty() || (throwing && !state.throwing)) Begin(bot, state);
        Update(bot, boss, state, throwing, &lock);
        if (!throwing && !state.warning)
        {
            if (state.active)
            {
                state.active = false;
                state.seen.clear();
                state.cursor = 0;
                for (auto& point : state.points)
                    point.safe = point.arenaSafe && (!point.checked || point.terrainSafe);
            }
            // BossMechanic is shared with ordinary encounter positioning. Release
            // only this member's grid route, preserving a newer mechanic spline.
            auto const member = state.members.find(bot->GetObjectGuid());
            if (member != state.members.end())
            {
                if (member->second.controlled && member->second.spline == bot->movespline->GetId())
                    bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::BossMechanic);
                state.members.erase(member);
            }
            return false;
        }
        state.active = true;
        auto& motion = *bot->GetMotionMaster();
        MotionMaster::MovementScope scope(motion, MovementOwner::BossMechanic);
        Member& member = state.members[bot->GetObjectGuid()];
        if (!ai->CanMove() || !motion.CanChangeMovement()) return true;
        auto const hold = [&]()
        {
            if (motion.HoldBotPosition(MovementOwner::BossMechanic))
            {
                member.controlled = true;
                member.spline = bot->movespline->GetId();
            }
        };
        if (!state.warning) { hold(); if (safeToCast) *safeToCast = true; return true; }
        if (member.goal < state.points.size() && state.points[member.goal].safe)
        {
            Point const& point = state.points[member.goal];
            if (partypos::ReachedPoint2d(bot, point.x, point.y, 0.5f))
            { hold(); if (safeToCast) *safeToCast = true; return true; }
            if (member.spline == bot->movespline->GetId() && !bot->movespline->Finalized()
                && motion.OwnsBotMovement(MovementOwner::BossMechanic))
            {
                return true;
            }
        }
        else if (member.goal < state.points.size())
        {
            // A later throw covered the destination. Stop only our own spline.
            if (member.controlled && member.spline == bot->movespline->GetId())
                motion.StopOwnedBotMovement(MovementOwner::BossMechanic);
            member.controlled = false;
            member.goal = size_t(-1);
        }
        bot->InterruptNonMeleeSpells(false);
        // Reachability is individual: a failure for one player never removes a
        // point for the rest of the raid. There is deliberately no occupancy test.
        for (unsigned budget = 0; budget < 2; ++budget)
        {
            size_t const index = pointgrid::Nearest(state.points, bot->GetPositionX(), bot->GetPositionY(), member.rejected);
            if (index == state.points.size()) break;
            Point const point = state.points[index];
            if (partypos::ReachedPoint2d(bot, point.x, point.y, 0.5f))
            {
                member.goal = index;
                hold();
                if (safeToCast) *safeToCast = true;
                return true;
            }
            // Native navigation must not serialize the raid or other encounters
            // behind the shared grid lock.
            lock.unlock();
            PathFinder finder(bot, true);
            bool const reachable = finder.calculate(point.x, point.y, point.z, false)
                && finder.IsPathExecutable() && finder.IsPathComplete();
            bool const complete = reachable
                && std::hypot(finder.getPath().back().x - point.x, finder.getPath().back().y - point.y) <= 0.5f;
            float const length = complete ? pointgrid::PathLength(finder.getPath()) : 0.0f;
            bool const moved = complete && botmove::ExecutePath(bot, finder.getPath(), {});
            lock.lock();
            if (!complete)
            {
                member.rejected.insert(index);
                continue;
            }
            if (moved)
            {
                member.goal = index;
                member.spline = bot->movespline->GetId();
                member.controlled = true;
                member.blockedLogged = false;
                sLog.outDebug("[JANALAI-GRID] inst=%u bot=%u phase=move length=%.3f throwing=%u",
                    bot->GetInstanceId(), bot->GetGUIDLow(), length, uint32(throwing));
                return true;
            }
            break; // A temporary movement denial does not invalidate the destination.
        }
        if (!member.blockedLogged)
        {
            member.blockedLogged = true;
            sLog.outError("[JANALAI-GRID] inst=%u bot=%u phase=blocked rejected=%u",
                bot->GetInstanceId(), bot->GetGUIDLow(), uint32(member.rejected.size()));
        }
        return true;
    }

} // ai::janalai::bombgrid

namespace ai::encountercombat::waves
{
    Arena Current(Player* bot)
    {
        auto* instance = janalai::ActiveInstance(bot);
        return {instance != nullptr, instance ? instance->GetSingleCreatureFromStorage(NPC_JANALAI, true) : nullptr};
    }

    bool AoeReady(Player* bot, Entries& (*entriesFor)(Player*))
    {
        // [2026-12-25 站长口径] 加亚莱小怪不再按出怪/集怪数量放行：
        // 与通用波次一致，由公共仇恨门和 AOE 足迹准入决定。
        (void)bot;
        (void)entriesFor;
        return true;
    }

    Unit* ControlTarget(PlayerbotAI* ai, bool melee)
    {
        Player* bot = ai->GetBot();
        Unit* target = bot->GetVictim();
        if (!HatcherDuty(bot) || !target || !IsHatcher(target)
            || !target->IsAlive() || !target->IsInWorld() || !target->IsInMap(bot)
            || !AllowsTarget(bot, target) || !bot->CanAttack(target)
            || ai->SkillIssuedThisTick() || bot->IsNonMeleeSpellCasted(false, false, true)
            || bot->HasGCD(nullptr) || !bot->IsWithinLOSInMap(target, true)) return nullptr;
        if (melee)
        {
            if (!bot->CanReachWithMeleeAttack(target)) return nullptr;
        }
        else
        {
            float const range = partypos::RangedRotationRange(bot, 0.0f);
            if (range <= 0.0f || bot->GetDistance(target, true, DIST_CALC_COMBAT_REACH) > range)
                return nullptr;
        }
        return target;
    }

    unsigned AddPriority(Player* collector, Unit* add, bool packCaster, bool packWork)
    {
        bool const hatcher = janalai::IsHatcher(add);
        bool const loose = !hatcher && LooseFor(collector, add);
        bool const slow = !hatcher && !loose && !packCaster && janalai::UnslowedHatchling(add);
        return Priority(hatcher, packWork, loose, slow);
    }

    static bool PreferSeedTarget(Creature* candidate, unsigned count, Creature* best, unsigned bestCount)
    {
        return !best || PreferSeed(candidate->GetHealth(), count, candidate->GetObjectGuid(),
            best->GetHealth(), bestCount, best->GetObjectGuid());
    }

    Creature* SeedTarget(PlayerbotAI* ai, unsigned seedId, SpellEntry const* explosion, float radius,
        bool (*occupied)(Player*, Unit*), std::function<bool(Creature*)> const& safe)
    {
        Player* bot = ai->GetBot();
        auto const adds = Hatchlings(bot);
        Player* const collector = Collector(bot);
        Creature* best = nullptr;
        unsigned bestCount = 1;
        for (Creature* center : adds)
        {
            if (occupied(bot, center)) continue;
            // A collected survivor remains eligible after switching to a non-tank.
            if (!PossibleAttackTargetsValue::AllowsDamageTarget(center, bot)) continue;
            auto const pack = PackThreat(bot, center);
            if (pack.Holds() || (!pack.control && !AtPickup(bot, center) && !HeldNearby(collector, center))) continue;
            unsigned count = 0;
            for (Creature* add : adds)
                if (!targetpolicy::IgnoresAoe(PossibleAttackTargetsValue::IgnoreModeOf(add))
                    && add->GetDistance(center, true, DIST_CALC_NONE) <= radius * radius
                    && ai::spelladmission::CanAffect(bot, explosion, add))
                    ++count;
            if (count < 2 || !PreferSeedTarget(center, count, best, bestCount)
                || !ai->CanCastSpell(seedId, center, 0)) continue;
            if (!safe(center)) continue;
            best = center;
            bestCount = count;
        }
        return best;
    }

    bool Active(Player* bot)
    {
        return janalai::ActiveInstance(bot) != nullptr;
    }

    Player* Collector(Player* bot)
    {
        auto const tanks = janalai::AssignTanks(bot);
        return tanks.adds ? tanks.adds : tanks.main;
    }

    bool IsHatchling(Unit const* target)
    {
        return target->GetEntry() == NPC_HATCHLING;
    }

    bool IsHatcher(Unit const* target)
    {
        return janalai::IsHatcher(target);
    }

    bool IsBoss(Unit const* target)
    {
        return target && target->GetEntry() == NPC_JANALAI;
    }

    bool HatcherDuty(Player* bot)
    {
        return bot && Active(bot) && !PlayerbotAI::IsTank(bot)
            && !PlayerbotAI::IsHeal(bot) && (!janalai::IsPackCaster(bot) || Hatchlings(bot).empty());
    }

    bool IsPackCaster(Player* bot)
    {
        return janalai::IsPackCaster(bot);
    }

    bool CasterOnBoss(Player* bot)
    {
        return janalai::WarlockWork(bot) == janalai::WarlockPhase::Boss;
    }

    bool RefillBeforeHatcher(Player* bot)
    {
        if (bot->getClass() != CLASS_WARLOCK) return false;
        auto* instance = janalai::ActiveInstance(bot);
        if (!instance || (instance->GetJanalaiHatchedEggs(false) >= 20 && instance->GetJanalaiHatchedEggs(true) >= 20))
            return false;
        Creature* boss = instance->GetSingleCreatureFromStorage(NPC_JANALAI, true);
        return boss && boss->GetHealthPercent() > 35.0f && CasterOnBoss(bot);
    }

    bool ReleasedHatcher(Player* bot, Unit* target)
    {
        if (!bot || !janalai::IsHatcher(target) || target->GetMapId() != 568) return false;
        auto* instance = janalai::ActiveInstance(bot);
        return instance && instance->GetJanalaiHatcherToKeep() != target->GetObjectGuid();
    }

    Creature* AssistHatcher(Player* bot)
    {
        if (!Active(bot)) return nullptr;
        Creature* best = nullptr;
        for (Creature* add : ArenaCreatures(bot))
            if (janalai::IsHatcher(add) && add->IsAlive() && bot->CanAttack(add)
                && PossibleAttackTargetsValue::AllowsDamageTarget(add, bot)
                && (!best || add->GetObjectGuid() < best->GetObjectGuid())) best = add;
        return best;
    }

    bool WisdomCollector(Player* bot)
    {
        return bot && bot->getClass() == CLASS_PALADIN && Active(bot) && janalai::AssignTanks(bot).adds == bot;
    }

    bool Loose(Player* bot, Unit* target)
    {
        return janalai::LooseHatchling(bot, target);
    }

    bool LooseFor(Player* collector, Unit* target)
    {
        return collector && target && IsHatchling(target) && target->GetVictim() && target->GetVictim() != collector;
    }

    static constexpr float PickupRadius = 8.0f;

    bool HeldNearby(Player* collector, Unit* target)
    {
        return collector && target && target->GetTypeId() == TYPEID_UNIT && IsHatchling(target)
            && target->GetDistance(collector, true, DIST_CALC_NONE) <= PickupRadius * PickupRadius
            && janalai::HeldBy(collector, static_cast<Creature*>(target));
    }

    bool Incoming(Player* collector, Unit* target)
    {
        return collector && target && target->GetVictim() == collector && target->IsMoving()
            && !collector->CanReachWithMeleeAttack(target);
    }

    bool AtPickup(Player* bot, Unit const* target)
    {
        return janalai::AtPickupPoint(bot, target, PickupRadius);
    }

    bool PickupPoint(Player* bot, float& x, float& y, float& z)
    {
        return janalai::PickupPoint(bot, x, y, z);
    }

    bool AllowsTarget(Player* bot, Unit* target)
    {
        return janalai::AllowsTarget(bot, target);
    }

    bool DamageReady(Player* bot, Unit* target)
    {
        return !PackThreat(bot, target).Holds();
    }

    std::vector<Creature*> Hatchlings(Player* bot)
    {
        return janalai::Hatchlings(bot);
    }

    std::vector<Creature*> ArenaCreatures(Player* bot)
    {
        return janalai::ArenaCreatures(bot);
    }

    bool Collecting(Player* bot)
    {
        return janalai::CollectingHatchlings(bot);
    }

    bool CollectorBossTarget(Player* bot, Unit* target)
    {
        return janalai::CollectorBossTarget(bot, target);
    }

    bool AwaitingAdds(Player* bot)
    {
        return janalai::CollectorAwaitingHatchlings(bot);
    }

    Player* ProtectionTarget(Player* bot)
    {
        return janalai::HatchlingProtectionTarget(bot);
    }

    bool TryAreaSlow(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        return Active(bot) && janalai::TryAreaSlow(ai, Hatchlings(bot));
    }

    bool TickBombs(PlayerbotAI* ai, bool* safeToCast)
    {
        return janalai::bombgrid::Tick(ai, safeToCast);
    }
}
