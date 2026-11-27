#pragma once

#include "playerbot/playerbot.h"
#include "playerbot/ServerFacade.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/ScriptDevAI/scripts/eastern_kingdoms/zulaman/zulaman.h"
#include "Spells/SpellMgr.h"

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
        if (!bot->IsInWorld() || bot->GetMapId() != 568 || !bot->IsInCombat() || !bot->GetGroup())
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

    inline bool EntryPoint(Player* bot, float& x, float& y, float& z)
    {
        if (!Center(bot, x, y, z)) return false;
        x -= 16.0f;
        float const floor = z;
        bot->UpdateGroundPositionZ(x, y, z);
        return std::abs(z - floor) <= 3.0f;
    }

    inline std::vector<Creature*> Hatchlings(Player* bot);

    inline bool PickupPoint(Player* bot, float& x, float& y, float& z)
    {
        auto* instance = ActiveInstance(bot);
        if (!instance || !Center(bot, x, y, z)) return false;
        // The native second hatcher summon opens the northern receiving side.
        // Hatched-egg totals and living adds cannot advance the summon wave.
        if (instance->GetJanalaiHatcherWaves() < 2) y -= 17.0f;
        else if (instance->GetJanalaiHatchedEggs(false) < 20 ||
                 instance->GetJanalaiHatchedEggs(true) < 20 || !Hatchlings(bot).empty()) y += 17.0f;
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

        if (!tanks.main)
            for (Player* member : available)
                if (!tanks.main || (tanks.main->getClass() == CLASS_PALADIN && member->getClass() != CLASS_PALADIN))
                    tanks.main = member;

        for (Player* member : available)
            if (member != tanks.main && (!tanks.adds || member->getClass() == CLASS_PALADIN))
                tanks.adds = member;
        return tanks;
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
        auto& store = bot->GetMap()->GetObjectsStore();
        for (auto it = store.begin<Creature>(); it != store.end<Creature>(); ++it)
        {
            Creature* add = it->second;
            if (add && add->GetEntry() == NPC_HATCHLING && add->IsAlive() && add->IsInCombat()
                && bot->CanAttack(add) && bot->GetDistance(add) < 55.0f)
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

    inline Player* BombProtectionTarget(Player* bot)
    {
        if (bot->getClass() != CLASS_PALADIN) return nullptr;
        auto* instance = ActiveInstance(bot);
        if (!instance) return nullptr;
        Creature* boss = instance->GetSingleCreatureFromStorage(NPC_JANALAI, true);
        if (!boss || !boss->IsAlive() || !boss->IsInCombat()) return nullptr;
        bool bombs = boss->HasAura(42621);
        if (!bombs)
        {
            auto& store = bot->GetMap()->GetObjectsStore();
            for (auto it = store.begin<Creature>(); it != store.end<Creature>(); ++it)
            {
                Creature* bomb = it->second;
                if (bomb && bomb->GetEntry() == 23920 && bomb->IsAlive() && bomb->HasAura(42629))
                { bombs = true; break; }
            }
        }
        if (!bombs) return nullptr;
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
