#pragma once

#include "playerbot/BossArena.h"
#include "playerbot/strategy/TankSplit.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/ServerFacade.h"
#include "Spells/Spell.h"
#include "AI/ScriptDevAI/include/sc_creature.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/ScriptDevAI/scripts/outland/hellfire_citadel/shattered_halls/shattered_halls.h"

namespace ai::kargath
{
    inline bool Active(Player const* bot)
    {
        if (!bot || !bot->IsInWorld() || bot->GetMapId() != 540)
            return false;
        InstanceData const* instance = bot->GetMap()->GetInstanceData();
        return instance && instance->GetData(TYPE_BLADEFIST) == IN_PROGRESS;
    }

    inline std::optional<bossarena::Arena> Bounds(Player const* bot)
    {
        return Active(bot) ? bossarena::Get(540, NPC_KARGATH_BLADEFIST) : std::nullopt;
    }

    inline std::optional<bossarena::Arena> OccupiedBounds(Player const* bot)
    {
        auto const bounds = Bounds(bot);
        if (bounds && bounds->hasBounds && bossarena::Inside(*bounds, bot->GetPositionX(), bot->GetPositionY()))
            return bounds;
        return std::nullopt;
    }

    inline Unit* ActiveBoss(Player const* bot)
    {
        if (!Active(bot))
            return nullptr;
        auto const* instance = dynamic_cast<ScriptedInstance const*>(bot->GetMap()->GetInstanceData());
        Creature* boss = instance ? instance->GetSingleCreatureFromStorage(NPC_KARGATH_BLADEFIST, true) : nullptr;
        return boss && boss->IsAlive() && boss->IsInCombat() ? boss : nullptr;
    }

    inline bool BladeDance(Unit* boss)
    {
        return boss && boss->AI() && boss->AI()->GetCombatScriptStatus();
    }

    inline bool TankLeavesBoss(Player* bot, Unit const* target)
    {
        PlayerbotAI* ai = bot ? bot->GetPlayerbotAI() : nullptr;
        Unit* boss = ai && !ai->IsRealPlayer() && PlayerbotAI::IsTank(bot) ? ActiveBoss(bot) : nullptr;
        return boss && target == boss && BladeDance(boss);
    }

    // Release an already-running boss chase as soon as the native phase starts.
    // Add selection, pickup and rescue keep their ordinary combat update.
    inline void ReleaseBladeDanceChase(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        if (!TankLeavesBoss(bot, bot->GetVictim())) return;
        bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::Combat);
        bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::Arena);
        bot->AttackStop();
        ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Set(ObjectGuid());
        ai->GetAiObjectContext()->GetValue<ObjectGuid>("attack target")->Set(ObjectGuid());
    }

    inline bool TryBladeDanceProtection(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        if (ai->IsRealPlayer() || !bot->IsAlive() || bot->getClass() != CLASS_PALADIN || !bot->GetGroup()
            || ai->SkillIssuedThisTick() || ai->IsEngineCastLocked() || !BladeDance(ActiveBoss(bot))) return false;

        auto protect = [&](Player* healer, char const* name)
        {
            if (!healer || !healer->IsAlive() || !healer->IsInWorld() || !healer->IsInMap(bot)
                || !PlayerbotAI::IsHeal(healer) || PlayerbotAI::IsTank(healer)
                || healer->HasAura(25771) || healer->IsImmuneToDamage(SPELL_SCHOOL_MASK_NORMAL)) return false;
            uint32 const id = ai->GetAiObjectContext()->GetValue<uint32>("spell id", name)->Get();
            if (!id || !bot->HasSpell(id) || !bot->IsSpellReady(id)) return false;
            SpellCastResult check = SPELL_CAST_OK;
            if (!ai->CanCastSpell(id, healer, 0, true, nullptr, false, false, false, &check)
                || check != SPELL_CAST_OK) return false;
            for (auto type : {CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL})
                if (Spell* cast = bot->GetCurrentSpell(type); cast && !cast->CanBeInterrupted()) return false;
            // CastSpellBody otherwise only turns a masterless caster and fails.
            // Face the healer before sacrificing the current healing cast.
            if (healer != bot && !dpsfsm::KeepTankFacing(bot, healer))
                sServerFacade.SetFacingTo(bot, healer);
            for (auto type : {CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL})
                if (Spell* cast = bot->GetCurrentSpell(type))
                {
                    uint32 const interrupted = cast->m_spellInfo->Id;
                    bot->InterruptSpell(type);
                    ai->SpellInterrupted(interrupted);
                }
            bool const cast = ai->CastSpell(id, healer, nullptr, false);
            if (cast)
                sLog.outError("[KARGATH-PROTECTION] inst=%u caster=%u healer=%u spell=%u",
                    bot->GetInstanceId(), bot->GetGUIDLow(), healer->GetGUIDLow(), id);
            return cast;
        };
        if (PlayerbotAI::IsHeal(bot) && protect(bot, "divine shield")) return true;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* healer = ref->getSource();
            if (healer && healer->getClass() != CLASS_PALADIN && protect(healer, "blessing of protection")) return true;
        }
        return false;
    }

    inline void TankPoint(Player* tank, Unit* boss, float& x, float& y, float& z)
    {
        float const offset = 0.5f * boss->GetCombinedCombatReach(tank, true)
            + boss->GetObjectBoundingRadius() + tank->GetObjectBoundingRadius();
        x = BossX + offset * std::cos(TankBearing);
        y = BossY + offset * std::sin(TankBearing);
        z = BossZ;
        tank->UpdateAllowedPositionZ(x, y, z);
    }

    inline bool IsEncounterSummon(Player const* bot, Unit const* target)
    {
        ObjectGuid source = target->GetSpawnerGuid();
        if (!source) source = target->GetOwnerGuid();
        if (!source) return false;
        if (Unit* boss = ActiveBoss(bot))
            if (source == boss->GetObjectGuid()) return true;
        // The three guard spells are cast by the encounter's portal.
        Creature* portal = bot->GetMap()->GetCreature("SHH_WARCHIEFS_PORTAL");
        return portal && source == portal->GetObjectGuid();
    }

    inline bool AllowsTarget(Player const* bot, Unit const* target)
    {
        if (!bot || !target || !target->IsCreature() || bot->GetMapId() != 540)
            return true;
        if (target->GetEntry() == NPC_KARGATH_BLADEFIST)
            return !TankLeavesBoss(const_cast<Player*>(bot), target);

        bool const assassin = target->GetEntry() == 17695 || target->GetEntry() == 20580;
        if (assassin && !target->IsInCombat())
        {
            auto const room = bossarena::Get(540, NPC_KARGATH_BLADEFIST);
            if (room && bossarena::Inside(*room, bot->GetPositionX(), bot->GetPositionY()))
                return false;
        }

        if (!Active(bot)) return true;
        Player* player = const_cast<Player*>(bot);
        if (IsEncounterSummon(bot, target) && !PlayerbotAI::IsTank(player) && !PlayerbotAI::IsHeal(player))
            return false;
        auto const bounds = Bounds(bot);
        if (bounds && !bossarena::Inside(*bounds, target->GetPositionX(), target->GetPositionY()))
            return false;
        return !assassin || target->IsInCombat();
    }

    inline bool IsRescueTarget(Player* tank, Unit const* target)
    {
        Unit* victim = target ? target->GetVictim() : nullptr;
        return victim && victim != tank && target->IsInCombat() && tank->IsInGroup(victim)
            && (victim->GetTypeId() != TYPEID_PLAYER || !PlayerbotAI::IsTank(static_cast<Player*>(victim)));
    }

    inline bool NeedsImmediatePickup(Player* tank, Unit* target)
    {
        return target && (IsRescueTarget(tank, target) || (target->GetVictim() == tank
            && tanksplit::ThreatLead(*target, *tank) < tanksplit::kMinimumThreatLead));
    }

    inline bool DeferRearPickup(Player* tank, Unit* target)
    {
        if (!target) return false;
        Unit* boss = ActiveBoss(tank);
        return boss && !BladeDance(boss) && boss != target && boss->GetVictim() == tank && !NeedsImmediatePickup(tank, target)
            && (!tank->HasInArc(target)
                || !tank->HasInArcAt(tank->GetPositionX(), tank->GetPositionY(), tank->GetAngle(target), boss));
    }
}
