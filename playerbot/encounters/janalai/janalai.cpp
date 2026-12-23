#include "playerbot/SpellTargetAdmission.h"
#include "playerbot/EncounterCombat.h"
// Migrated from playerbot/Janalai*.h (file-architecture move only; bombgrid static state is now single-instance).
#include "playerbot/encounters/janalai/janalai.h"

#include "playerbot/playerbot.h"
#include <iterator>

namespace ai::janalai {

bool IsHatcher(Unit const* unit) {
        return unit->GetEntry() == HatcherRight || unit->GetEntry() == HatcherLeft;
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
            if (!member || !member->IsInWorld() || !member->IsAlive() || !member->IsInMap(bot)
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
        return collector && target->GetVictim() && target->GetVictim() != collector;
    }

bool CollectorAwaitingHatchlings(Player* bot) {
        return bot->getClass() == CLASS_PALADIN && ActiveInstance(bot)
            && AssignTanks(bot).adds == bot && Hatchlings(bot).empty();
    }

bool CollectorBossTarget(Player* bot, Unit* target) {
        return target && target->GetEntry() == NPC_JANALAI && bot->getClass() == CLASS_PALADIN
            && ActiveInstance(bot) && AssignTanks(bot).adds == bot;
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
        if (member && member->IsInWorld() && member->IsAlive() && member->IsInMap(bot))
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
        float const desired = caster ? (north ? 1.5f : 7.5f) : 0.0f;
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
            : best == 4 ? 13.0f : 15.0f;
        x += radius * std::cos(angle); y += radius * std::sin(angle);
        return partypos::SafeFromHazards(bot, x, y) && GroundSlot(bot, boss, x, y, z, out);
    }
    return false;
}

bool PositionSlot(Player* bot, Creature* boss, partypos::Slot& out)
{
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
            if (!janalai::Center(bot, sx, sy, sz)) return false;
            float px, py, pz;
            if (!janalai::ReceivingPoint(bot, janalai::SecondFormation(bot), px, py, pz)) return false;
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
        if (IsHatcher(target) && instance->GetJanalaiHatcherToKeep() == target->GetObjectGuid())
            return false;
        if (!PlayerbotAI::IsTank(bot)) return true;

        auto const tanks = AssignTanks(bot);
        if (!tanks.adds) return true;
        if (target->GetEntry() == NPC_HATCHLING || IsHatcher(target)) return bot == tanks.adds;
        return true;
    }

std::vector<Creature*> Hatchlings(Player* bot) {
        std::vector<Creature*> adds;
        float x, y, z;
        if (!Center(bot, x, y, z)) return adds;
        for (Creature* add : ArenaCreatures(bot))
        {
            if (add && add->GetEntry() == NPC_HATCHLING && add->IsAlive() && add->IsInCombat()
                && bot->CanAttack(add) && add->GetDistance(x, y, z, DIST_CALC_NONE) < 60.0f * 60.0f)
                adds.push_back(add);
        }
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
        if (target->GetEntry() != NPC_HATCHLING || !ActiveInstance(bot) || PlayerbotAI::IsTank(bot))
            return true;
        auto const tanks = AssignTanks(bot);
        Player* collector = tanks.adds ? tanks.adds : tanks.main;
        // A short aggro loss must not stop damage on an add the collector has
        // already picked up. Uncollected primary targets still wait for pickup.
        return collector && static_cast<Creature*>(target)->getThreatManager().getThreat(collector) > 0.0f;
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

unsigned CountUnslowed(std::vector<Creature*> const& hatchlings, float x, float y, float z, float radius) {
        unsigned count = 0;
        for (Creature* hatchling : hatchlings)
            if (!targetpolicy::IgnoresAoe(PossibleAttackTargetsValue::IgnoreModeOf(hatchling))
                && hatchling->GetMaxNegativeAuraModifier(SPELL_AURA_MOD_DECREASE_SPEED) == 0
                && hatchling->GetDistance(x, y, z, DIST_CALC_NONE) <= radius * radius)
                ++count;
        return count;
    }

bool TryImprovedBlizzard(PlayerbotAI* ai, Player* bot, std::vector<Creature*> const& hatchlings) {
        // These are the override scripts used by the core Blizzard hit handler.
        if (!bot->HasOverrideScript(836) && !bot->HasOverrideScript(988) && !bot->HasOverrideScript(989))
            return false;

        float x, y, z;
        if (!PickupPoint(bot, x, y, z)) return false;

        uint32 spellId = ai->GetAiObjectContext()->GetValue<uint32>("spell id", "blizzard")->Get();
        SpellEntry const* spell = nullptr;
        // Let native cast checks choose the highest learned rank we can use now.
        for (; spellId; spellId = sSpellMgr.GetPrevSpellInChain(spellId))
        {
            spell = sSpellTemplate.LookupEntry<SpellEntry>(spellId);
            if (spell && bot->HasSpell(spellId) && bot->IsSpellReady(*spell)
                && ai->CanCastSpell(spellId, x, y, z, 0))
                break;
        }
        if (!spellId) return false;

        float radius = GetSpellRadius(sSpellRadiusStore.LookupEntry(spell->EffectRadiusIndex[EFFECT_INDEX_0]));
        bot->ApplySpellMod(spellId, SPELLMOD_RADIUS, radius, false);
        if (radius <= 0.0f)
            return false;

        unsigned const count = CountUnslowed(hatchlings, x, y, z, radius);
        if (count < MinSlowTargets
            || !dpsfsm::CanStartDamageArea(bot, spell, x, y, z)
            || !ai->CastSpell(spellId, x, y, z))
            return false;

        PlayerbotAI::RecordSpellCast(bot->GetObjectGuid(), spellId);
        sLog.outDebug("[ZA] Janalai hatchling slow bot=%s spell=%u pickup=%.2f/%.2f/%.2f targets=%u",
            bot->GetName(), spellId, x, y, z, count);
        return true;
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
                || bot->GetDistance(pickupX, pickupY, pickupZ, DIST_CALC_NONE) > 1.5f * 1.5f)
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
        unsigned const count = CountUnslowed(hatchlings, x, y, z, slowRadius);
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

bool TryAreaSlow(PlayerbotAI* ai, std::vector<Creature*> const& hatchlings) {
        Player* bot = ai->GetBot();
        if (ai->SkillIssuedThisTick()
            || bot->IsNonMeleeSpellCasted(false, false, true))
            return false;

        switch (bot->getClass())
        {
            case CLASS_MAGE:
                return hatchlings.size() >= MinSlowTargets && TryImprovedBlizzard(ai, bot, hatchlings);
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
            if (Player* member = ref->getSource(); member && member->IsInMap(bot))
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
        for (uint32 entry : {23920u, 21252u})
        {
            if (entry == 21252 && state.firewallReady) continue;
            CreatureList objects;
            GetCreatureListWithEntryInGrid(objects, boss, entry, 60.0f);
            float const radius = entry == 23920 ? state.bombRadius : state.wallRadius;
            for (Creature* object : objects)
                if (object->IsAlive() && object->IsInWorld() && state.seen.insert(object->GetObjectGuid()).second)
                {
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

bool Tick(PlayerbotAI* ai) {
        Player* bot = ai ? ai->GetBot() : nullptr;
        auto* instance = ActiveInstance(bot);
        if (!instance) return false;
        Creature* boss = instance->GetSingleCreatureFromStorage(NPC_JANALAI, true);
        if (!boss) return false;
        uint32 remaining = 0;
        auto* script = boss ? dynamic_cast<ScriptedAI*>(boss->AI()) : nullptr;
        bool const active = script && script->GetSpellCastForecast(42630, remaining);
        struct Holder
        {
            State state;
            std::mutex mutex;
        };
        static std::mutex statesMutex;
        static std::map<uint32, std::shared_ptr<Holder>> states;
        static uint32 cleanupAt = 0;
        std::shared_ptr<Holder> holder;
        {
            std::lock_guard<std::mutex> registry(statesMutex);
            uint32 const now = WorldTimer::getMSTime();
            // Cleanup is periodic; per-instance state means other encounters
            // never wait on this registry except for the brief lookup.
            if (!cleanupAt || WorldTimer::getMSTimeDiff(cleanupAt, now) >= 30000)
            {
                cleanupAt = now ? now : 1;
                for (auto it = states.begin(); it != states.end(); )
                {
                    bool stale = false;
                    {
                        std::lock_guard<std::mutex> guard(it->second->mutex);
                        stale = it->second->state.touched
                            && WorldTimer::getMSTimeDiff(it->second->state.touched, now) > 120000;
                    }
                    if (stale) it = states.erase(it);
                    else ++it;
                }
            }
            auto& found = states[bot->GetInstanceId()];
            if (!found) found = std::make_shared<Holder>();
            holder = found;
        }
        std::unique_lock<std::mutex> lock(holder->mutex);
        State& state = holder->state;
        if (!active)
        {
            if (state.active)
            {
                bool warningBombRemains = false;
                for (ObjectGuid const& guid : state.seen)
                    if (Creature* bomb = bot->GetMap()->GetCreature(guid))
                        if (bomb->IsAlive() && bomb->IsInWorld() && bomb->HasAura(42629))
                        {
                            warningBombRemains = true;
                            break;
                        }

                auto const member = state.members.find(bot->GetObjectGuid());
                if (warningBombRemains && member != state.members.end()
                    && member->second.goal < state.points.size()
                    && state.points[member->second.goal].safe
                    && partypos::ReachedPoint2d(bot, state.points[member->second.goal].x,
                        state.points[member->second.goal].y, 0.5f))
                {
                    auto& motion = *bot->GetMotionMaster();
                    MotionMaster::MovementScope scope(motion, MovementOwner::BossMechanic);
                    if (ai->CanMove() && motion.HoldBotPosition(MovementOwner::BossMechanic))
                    {
                        member->second.spline = bot->movespline->GetId();
                        member->second.controlled = true;
                    }
                    return true;
                }
            }

            // Resolve grid heights before the next throw.
            if (state.points.empty()) Begin(bot, state);
            state.active = false;
            Update(bot, boss, state, false, &lock);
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
        bool const throwing = boss->HasAura(42621);
        if (!state.active || (throwing && !state.throwing)) Begin(bot, state);
        Update(bot, boss, state, throwing, &lock);
        auto& motion = *bot->GetMotionMaster();
        MotionMaster::MovementScope scope(motion, MovementOwner::BossMechanic);
        Member& member = state.members[bot->GetObjectGuid()];
        if (!ai->CanMove() || !motion.CanChangeMovement()) return member.controlled;
        auto const hold = [&]()
        {
            if (motion.HoldBotPosition(MovementOwner::BossMechanic))
            {
                member.controlled = true;
                member.spline = bot->movespline->GetId();
            }
        };
        if (throwing) { hold(); return true; }
        float const speed = bot->GetSpeed(MOVE_RUN);
        if (std::abs(speed - member.speed) > 0.01f)
        {
            for (size_t index : member.late) member.rejected.erase(index);
            member.late.clear();
            member.speed = speed;
            member.blockedLogged = false;
        }
        if (member.goal < state.points.size() && state.points[member.goal].safe)
        {
            Point const& point = state.points[member.goal];
            if (partypos::ReachedPoint2d(bot, point.x, point.y, 0.5f))
            { hold(); return true; }
            if (member.spline == bot->movespline->GetId() && !bot->movespline->Finalized()
                && motion.OwnsBotMovement(MovementOwner::BossMechanic))
            {
                auto const& spline = bot->movespline->_Spline();
                Movement::PointsArray path{bot->movespline->ComputePosition()};
                for (int32 i = bot->movespline->GetRawPathIndex() + 1; i <= spline.last(); ++i) path.push_back(spline.getPoint(i));
                if (script->GetSpellCastForecast(42630, remaining) && pointgrid::CanArrive(pointgrid::PathLength(path), speed, remaining)) return true;
                member.rejected.insert(member.goal);
                member.late.insert(member.goal);
                motion.StopOwnedBotMovement(MovementOwner::BossMechanic);
                member.controlled = false;
                member.goal = size_t(-1);
            }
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
                return true;
            }
            // Native forecast already charges this map update and all planning
            // time spent in it. Refresh it after navigation as well.
            if (!script->GetSpellCastForecast(42630, remaining)
                || !pointgrid::CanArrive(std::hypot(point.x - bot->GetPositionX(), point.y - bot->GetPositionY()), speed, remaining)) break;
            // Native navigation must not serialize the raid or other encounters
            // behind the shared grid lock.
            lock.unlock();
            PathFinder finder(bot, true);
            bool const reachable = finder.calculate(point.x, point.y, point.z, false)
                && finder.IsPathExecutable() && finder.IsPathComplete();
            bool const complete = reachable
                && std::hypot(finder.getPath().back().x - point.x, finder.getPath().back().y - point.y) <= 0.5f;
            float const length = complete ? pointgrid::PathLength(finder.getPath()) : 0.0f;
            bool const arrive = complete && script->GetSpellCastForecast(42630, remaining)
                && pointgrid::CanArrive(length, speed, remaining);
            bool const moved = arrive && botmove::ExecutePath(bot, finder.getPath(), {});
            lock.lock();
            if (!complete)
            {
                member.rejected.insert(index);
                continue;
            }
            if (!arrive)
            {
                member.rejected.insert(index);
                member.late.insert(index);
                continue;
            }
            if (moved)
            {
                member.goal = index;
                member.spline = bot->movespline->GetId();
                member.controlled = true;
                member.blockedLogged = false;
                sLog.outError("[JANALAI-GRID] inst=%u bot=%u phase=move speed=%.3f length=%.3f travel_ms=%.0f remaining_ms=%u",
                    bot->GetInstanceId(), bot->GetGUIDLow(), speed, length, std::ceil(double(length) * 1000.0 / speed), remaining);
                return true;
            }
            member.rejected.insert(index);
        }
        if (!member.blockedLogged)
        {
            member.blockedLogged = true;
            script->GetSpellCastForecast(42630, remaining);
            sLog.outError("[JANALAI-GRID] inst=%u bot=%u phase=blocked speed=%.3f remaining_ms=%u rejected=%u",
                bot->GetInstanceId(), bot->GetGUIDLow(), speed, remaining, uint32(member.rejected.size()));
        }
        return member.controlled;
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
        auto* instance = janalai::ActiveInstance(bot);
        if (!instance) return true;
        Player* collector = Collector(bot);
        if (!collector) return PlayerbotAI::IsTank(bot);
        Entries& entries = entriesFor(collector);
        uint32 const wave = instance->GetJanalaiHatcherWaves();
        entries.Begin(bot->GetInstanceId(), wave);
        // Count each hatchling once on entering the collector's Consecration
        // range. Deaths, later movement and temporary aggro loss cannot reclose it.
        constexpr float radius = 8.0f;
        unsigned const required = Entries::Required(bot->getClass() == CLASS_WARLOCK);
        for (Creature* add : Hatchlings(bot))
            if (!targetpolicy::IgnoresAoe(PossibleAttackTargetsValue::IgnoreModeOf(add))
                && collector->IsWithinDistInMap(add, radius)
                && entries.entered.insert(add->GetObjectGuid().GetRawValue()).second
                && PlayerbotAI::PullAdmissionTraceEnabled())
                sLog.outError("[JANALAI-AOE-ENTRY] ms=%u inst=%u wave=%u collector=%u add=%u count=%u required=%u",
                    WorldTimer::getMSTime(), bot->GetInstanceId(), wave, collector->GetGUIDLow(),
                    add->GetGUIDLow(), uint32(entries.entered.size()),
                    required);
        // The collector keeps casting from the first add; only damage AOE waits.
        return PlayerbotAI::IsTank(bot) || entries.entered.size() >= required;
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

    unsigned AddPriority(Player* bot, Unit* add, bool packCaster, bool packWork)
    {
        bool const hatcher = janalai::IsHatcher(add);
        bool const loose = !hatcher && janalai::LooseHatchling(bot, add);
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
        Creature* best = nullptr;
        unsigned bestCount = 1;
        for (Creature* center : adds)
        {
            if (occupied(bot, center)
                || !AtPickup(bot, center)
                || !PossibleAttackTargetsValue::AllowsDamageTarget(center, bot)
                || !DamageReady(bot, center)) continue;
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
            && !PlayerbotAI::IsHeal(bot) && !janalai::IsPackCaster(bot);
    }

    bool IsPackCaster(Player* bot)
    {
        return janalai::IsPackCaster(bot);
    }

    bool CasterOnBoss(Player* bot)
    {
        return janalai::WarlockWork(bot) == janalai::WarlockPhase::Boss;
    }

    bool CasterOnHatcher(Player* bot)
    {
        return janalai::WarlockWork(bot) == janalai::WarlockPhase::Hatcher;
    }

    bool Loose(Player* bot, Unit* target)
    {
        return janalai::LooseHatchling(bot, target);
    }

    bool AtPickup(Player* bot, Unit const* target)
    {
        return janalai::AtPickupPoint(bot, target, 8.0f);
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
        return targetpolicy::IgnoresThreat(PossibleAttackTargetsValue::IgnoreModeOf(target))
            || janalai::DamageTargetCollected(bot, target);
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

    bool TickBombs(PlayerbotAI* ai)
    {
        return janalai::bombgrid::Tick(ai);
    }
}
