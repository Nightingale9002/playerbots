#pragma once

#include "Grids/CellImpl.h"
#include "Grids/GridNotifiers.h"
#include "Grids/GridNotifiersImpl.h"

#include "playerbot/playerbot.h"
#include "playerbot/ServerFacade.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/ScriptDevAI/scripts/eastern_kingdoms/zulaman/zulaman.h"
#include "Spells/SpellMgr.h"
#include "playerbot/EscapePathSafety.h"
#include <limits>

namespace ai::janalai
{
    constexpr uint32 HatcherRight = 23818;
    constexpr uint32 HatcherLeft = 24504;

    inline bool IsHatcher(Unit const* unit)
    {
        return unit->GetEntry() == HatcherRight || unit->GetEntry() == HatcherLeft;
    }

    inline instance_zulaman* ActiveInstance(Player* bot)
    {
        if (!bot || !bot->IsInWorld() || bot->GetMapId() != 568 || !bot->IsInCombat() || !bot->GetGroup())
            return nullptr;
        auto* instance = dynamic_cast<instance_zulaman*>(bot->GetMap()->GetInstanceData());
        return instance && instance->GetData(TYPE_JANALAI) == IN_PROGRESS ? instance : nullptr;
    }

    inline bool Center(Player* bot, float& x, float& y, float& z)
    {
        SpellTargetPosition const* point = sSpellMgr.GetSpellTargetPosition(43098);
        if (bot->GetMapId() != 568 || !point || point->target_mapId != 568) return false;
        x = point->target_X;
        y = point->target_Y;
        z = point->target_Z;
        return true;
    }

    inline bool OnPlatform(Player* bot)
    {
        float x, y, z;
        // Stay inside the native encounter leash, on the center's floor.
        return Center(bot, x, y, z) && bot->GetPositionX() >= -56.0f
            && bot->GetPositionX() <= -9.0f && std::abs(bot->GetPositionZ() - z) <= 3.0f;
    }

    inline std::vector<Creature*> ArenaCreatures(Player* bot)
    {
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

    inline bool EntryPoint(Player* bot, float& x, float& y, float& z)
    {
        if (!Center(bot, x, y, z)) return false;
        x -= 10.0f;
        float const floor = z;
        bot->UpdateGroundPositionZ(x, y, z);
        return std::abs(z - floor) <= 3.0f;
    }

    inline std::vector<Creature*> Hatchlings(Player* bot);

    inline bool SecondFormation(Player* bot)
    {
        auto* instance = ActiveInstance(bot);
        return instance && (instance->GetJanalaiHatcherWaves() >= 2
            || ((instance->GetJanalaiHatchedEggs(false) >= 20
                || instance->GetJanalaiHatchedEggs(true) >= 20) && Hatchlings(bot).empty()));
    }

    inline bool ReceivingPoint(Player* bot, bool north, float& x, float& y, float& z,
        float setback = 9.5f)
    {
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

    inline float FormationAngle(unsigned index)
    {
        // Align north/south seats 2/7 with the receiving line. Rotate the main
        // tank's seat too, preserving the 36-degree grid around the 30-degree breath.
        return std::atan2(1177.73f - 1122.81f, -33.4373f + 33.8969f)
            + (float(index) - 2.0f) * 2.0f * float(M_PI) / 10.0f;
    }

    inline bool PickupPoint(Player* bot, float& x, float& y, float& z)
    {
        auto* instance = ActiveInstance(bot);
        if (!instance) return false;
        // The native second hatcher summon opens the northern receiving side.
        // Hatched-egg totals and living adds cannot advance the summon wave.
        return ReceivingPoint(bot, instance->GetJanalaiHatcherWaves() >= 2, x, y, z);
    }

    inline bool HunterPoint(Player* bot, float& x, float& y, float& z)
    {
        bool const north = SecondFormation(bot);
        float px, py, pz;
        if (!ReceivingPoint(bot, north, px, py, pz) || !Center(bot, x, y, z)) return false;
        float const angle = std::atan2(py - y, px - x)
            + (north ? -30.5f : 30.5f) * float(M_PI) / 180.0f;
        x += 18.094212f * std::cos(angle);
        y += 18.094212f * std::sin(angle);
        return true;
    }

    inline bool HunterTrapPoint(Player* bot, float& x, float& y, float& z)
    {
        // Preplace on the entrance line, three yards behind the collector.
        // Once the trap exists, the hunter immediately resumes its separate ray.
        return ReceivingPoint(bot, SecondFormation(bot), x, y, z, 12.5f);
    }

    struct ArenaBounds
    {
        float left = -56.0f, right = -9.0f;
        float bottom = -std::numeric_limits<float>::infinity();
        float top = std::numeric_limits<float>::infinity();
    };

    inline std::vector<Creature*> Firewalls(Player* bot)
    {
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

    inline float FirewallRadius(Player* bot)
    {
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

    inline ArenaBounds FirewallBounds(Player* bot, std::vector<Creature*> const& walls, float margin)
    {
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

    inline bool Inside(ArenaBounds const& bounds, float x, float y)
    {
        return x >= bounds.left && x <= bounds.right && y >= bounds.bottom && y <= bounds.top;
    }

    inline bool FirewallPointSafe(Player* bot, float x, float y)
    {
        if (!ActiveInstance(bot)) return true;
        return Inside(FirewallBounds(bot, Firewalls(bot), FirewallRadius(bot)), x, y);
    }

    template<class Points> inline bool FirewallPathSafe(Player* bot, Points const& points)
    {
        if (!ActiveInstance(bot)) return true;
        if (points.empty()) return false;
        auto const walls = Firewalls(bot);
        float const radius = FirewallRadius(bot);
        auto const bounds = FirewallBounds(bot, walls, radius);
        if (!Inside(bounds, points.back().x, points.back().y)) return false;
        float ax = bot->GetPositionX(), ay = bot->GetPositionY();
        for (size_t i = 1; i < points.size(); ++i)
        {
            float const bx = points[i].x, by = points[i].y;
            // Late arrivals may enter the inner rectangle; a member already
            // inside cannot leave it. Never make an outside start move farther out.
            if (bx < std::min(ax, bounds.left) || bx > std::max(ax, bounds.right)
                || by < std::min(ay, bounds.bottom) || by > std::max(ay, bounds.top)) return false;
            for (Creature* wall : walls)
                if (!pathsafety::NonIntrudingSegment2D(ax, ay, bx, by,
                        wall->GetPositionX(), wall->GetPositionY(), radius)) return false;
            ax = bx; ay = by;
        }
        return true;
    }

    inline bool IsPackCaster(Player const* bot)
    {
        return bot->getClass() == CLASS_MAGE || bot->getClass() == CLASS_WARLOCK;
    }

    inline bool AtPickupPoint(Player* bot, Unit const* target, float radius)
    {
        float x, y, z;
        return PickupPoint(bot, x, y, z)
            && target->GetDistance(x, y, z, DIST_CALC_NONE) <= radius * radius;
    }

    inline bool UnslowedHatchling(Unit const* target)
    {
        return target->GetEntry() == NPC_HATCHLING
            && target->GetMaxNegativeAuraModifier(SPELL_AURA_MOD_DECREASE_SPEED) == 0;
    }

    struct Tanks
    {
        Player* main = nullptr;
        Player* adds = nullptr;
    };

    inline Tanks AssignTanks(Player* bot)
    {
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

    inline bool LooseHatchling(Player* bot, Unit* target)
    {
        if (!target || target->GetEntry() != NPC_HATCHLING || !ActiveInstance(bot)) return false;
        auto const tanks = AssignTanks(bot);
        Player* collector = tanks.adds ? tanks.adds : tanks.main;
        return collector && target->GetVictim() && target->GetVictim() != collector;
    }

    inline bool CollectorAwaitingHatchlings(Player* bot)
    {
        return bot->getClass() == CLASS_PALADIN && ActiveInstance(bot)
            && AssignTanks(bot).adds == bot && Hatchlings(bot).empty();
    }

    inline bool CollectorBossTarget(Player* bot, Unit* target)
    {
        return target && target->GetEntry() == NPC_JANALAI && bot->getClass() == CLASS_PALADIN
            && ActiveInstance(bot) && AssignTanks(bot).adds == bot;
    }

    enum class WarlockPhase { None, Boss, Hatcher, Hatchlings };

    inline WarlockPhase WarlockWork(Player* bot)
    {
        if (bot->getClass() != CLASS_WARLOCK || !ActiveInstance(bot)) return WarlockPhase::None;
        if (!Hatchlings(bot).empty()) return WarlockPhase::Hatchlings;
        for (Creature* hatcher : ArenaCreatures(bot))
            if (hatcher && IsHatcher(hatcher)
                && hatcher->IsInWorld() && hatcher->IsAlive()) return WarlockPhase::Hatcher;
        return WarlockPhase::Boss;
    }

    inline bool CollectorRecovering(Player* bot)
    {
        if (!CollectorAwaitingHatchlings(bot)) return false;
        for (Creature* hatcher : ArenaCreatures(bot))
            if (hatcher && IsHatcher(hatcher)
                && hatcher->IsInWorld() && hatcher->IsAlive()) return false;
        return true;
    }

    inline bool AllowsTarget(Player* bot, Unit* target)
    {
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

    inline std::vector<Creature*> Hatchlings(Player* bot)
    {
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

    inline bool HeldBy(Player* tank, Creature* add)
    {
        return add->GetVictim() == tank && add->getThreatManager().getThreat(tank) > 0.0f;
    }

    inline bool CollectingHatchlings(Player* bot)
    {
        if (!ActiveInstance(bot)) return false;
        auto const tanks = AssignTanks(bot);
        return bot == (tanks.adds ? tanks.adds : tanks.main) && !Hatchlings(bot).empty();
    }

    inline bool HoldAgainstHatchlings(Player* bot)
    {
        // Only ordinary pursuit/flee decisions use this; hazard escape keeps its priority.
        return ActiveInstance(bot) && !PlayerbotAI::IsTank(bot) && !Hatchlings(bot).empty();
    }

    inline bool DamageTargetCollected(Player* bot, Unit* target)
    {
        if (target->GetEntry() != NPC_HATCHLING || !ActiveInstance(bot) || PlayerbotAI::IsTank(bot))
            return true;
        auto const tanks = AssignTanks(bot);
        Player* collector = tanks.adds ? tanks.adds : tanks.main;
        // A short aggro loss must not stop damage on an add the collector has
        // already picked up. Uncollected primary targets still wait for pickup.
        return collector && static_cast<Creature*>(target)->getThreatManager().getThreat(collector) > 0.0f;
    }

    inline Player* HatchlingProtectionTarget(Player* bot)
    {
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

    inline bool CastTaunt(PlayerbotAI* ai, Creature* enemy)
    {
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

    inline void KeepTankTarget(PlayerbotAI* ai, Creature* target)
    {
        Player* bot = ai->GetBot();
        if (bot->GetVictim() == target || !bot->Attack(target, true)) return;
        ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Set(target->GetObjectGuid());
        bot->SetSelectionGuid(target->GetObjectGuid());
    }

    inline bool TryPickup(PlayerbotAI* ai, instance_zulaman* instance, std::vector<Creature*> const& adds)
    {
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
}
