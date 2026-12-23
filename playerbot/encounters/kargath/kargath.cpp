#include "playerbot/encounters/kargath/kargath.h"
#include "playerbot/EncounterCombat.h"
#include "playerbot/BossArena.h"
#include "playerbot/strategy/TankSplit.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/ServerFacade.h"
#include "Spells/Spell.h"
#include "AI/ScriptDevAI/include/sc_creature.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/ScriptDevAI/scripts/outland/hellfire_citadel/shattered_halls/shattered_halls.h"
#include "playerbot/EncounterSpread.h"

namespace ai::kargath
{
    static_assert(BossId == NPC_KARGATH_BLADEFIST);
    constexpr float BossX = 244.616516f;
    constexpr float BossY = -83.943062f;
    constexpr float BossZ = 4.938666f;
    constexpr float CorridorBearing = 0.013685f;
    constexpr float TankBearing = CorridorBearing + spread::Pi;

    spread::Profile Formation()
    {
        // Kargath shares the Curator seat solver around the prescribed fight point.
        // Arena movement puts the tank opposite the reinforcement corridor.
        spread::Profile kargath;
        kargath.center = {ai::kargath::BossX, ai::kargath::BossY, ai::kargath::BossZ};
        kargath.centerSet = true;
        kargath.tankBearing = ai::kargath::TankBearing;
        kargath.geometry.distanceMode = true;
        kargath.geometry.radiusMin = 10.0f;
        kargath.geometry.radiusMax = 20.0f;
        kargath.geometry.separation = 7.0f;
        kargath.geometry.pairDistanceMax = 35.0f;
        kargath.moveMask = 30u;
        kargath.countMask = 31u;
        kargath.layout.unified = true;
        kargath.layout.liveMelee = true;
        kargath.layout.innerRoleMask = 3u;
        return kargath;
    }

    bool Active(Player const* bot)
    {
        if (!bot || !bot->IsInWorld() || bot->GetMapId() != MapId)
            return false;
        InstanceData const* instance = bot->GetMap()->GetInstanceData();
        return instance && instance->GetData(TYPE_BLADEFIST) == IN_PROGRESS;
    }

    std::optional<bossarena::Arena> Bounds(Player const* bot)
    {
        return Active(bot) ? bossarena::Get(MapId, BossId) : std::nullopt;
    }

    std::optional<bossarena::Arena> OccupiedBounds(Player const* bot)
    {
        auto const bounds = Bounds(bot);
        if (bounds && bounds->hasBounds && bossarena::Inside(*bounds, bot->GetPositionX(), bot->GetPositionY()))
            return bounds;
        return std::nullopt;
    }

    Unit* ActiveBoss(Player const* bot)
    {
        if (!Active(bot))
            return nullptr;
        auto const* instance = dynamic_cast<ScriptedInstance const*>(bot->GetMap()->GetInstanceData());
        Creature* boss = instance ? instance->GetSingleCreatureFromStorage(NPC_KARGATH_BLADEFIST, true) : nullptr;
        return boss && boss->IsAlive() && boss->IsInCombat() ? boss : nullptr;
    }

    static bool BladeDance(Unit* boss)
    {
        return boss && boss->AI() && boss->AI()->GetCombatScriptStatus();
    }

    static bool TankLeavesBoss(Player* bot, Unit const* target)
    {
        PlayerbotAI* ai = bot ? bot->GetPlayerbotAI() : nullptr;
        Unit* boss = ai && !ai->IsRealPlayer() && PlayerbotAI::IsTank(bot) ? ActiveBoss(bot) : nullptr;
        return boss && target == boss && BladeDance(boss);
    }

    // Release an already-running boss chase as soon as the native phase starts.
    // Add selection, pickup and rescue keep their ordinary combat update.
    void ReleaseBladeDanceChase(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        if (!TankLeavesBoss(bot, bot->GetVictim())) return;
        bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::Combat);
        bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::Arena);
        bot->AttackStop();
        ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Set(ObjectGuid());
        ai->GetAiObjectContext()->GetValue<ObjectGuid>("attack target")->Set(ObjectGuid());
    }

    bool TryBladeDanceProtection(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        if (ai->IsRealPlayer() || !bot->IsAlive() || bot->getClass() != CLASS_PALADIN || !bot->GetGroup()
            || ai->SkillIssuedThisTick() || !BladeDance(ActiveBoss(bot))) return false;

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

    void TankPoint(Player* tank, Unit* boss, float& x, float& y, float& z)
    {
        float const offset = 0.5f * boss->GetCombinedCombatReach(tank, true)
            + boss->GetObjectBoundingRadius() + tank->GetObjectBoundingRadius();
        x = BossX + offset * std::cos(TankBearing);
        y = BossY + offset * std::sin(TankBearing);
        z = BossZ;
        tank->UpdateAllowedPositionZ(x, y, z);
    }

    static bool IsEncounterSummon(Player const* bot, Unit const* target)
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

    bool AllowsTarget(Player const* bot, Unit const* target)
    {
        if (!bot || !target || !target->IsCreature() || bot->GetMapId() != MapId)
            return true;
        if (target->GetEntry() == NPC_KARGATH_BLADEFIST)
            return !TankLeavesBoss(const_cast<Player*>(bot), target);

        bool const assassin = target->GetEntry() == 17695 || target->GetEntry() == 20580;
        if (assassin && !target->IsInCombat())
        {
            auto const room = bossarena::Get(MapId, BossId);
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

    static bool IsRescueTarget(Player* tank, Unit const* target)
    {
        Unit* victim = target ? target->GetVictim() : nullptr;
        return victim && victim != tank && target->IsInCombat() && tank->IsInGroup(victim)
            && (victim->GetTypeId() != TYPEID_PLAYER || !PlayerbotAI::IsTank(static_cast<Player*>(victim)));
    }

    static bool NeedsImmediatePickup(Player* tank, Unit* target)
    {
        return target && (IsRescueTarget(tank, target) || (target->GetVictim() == tank
            && tanksplit::ThreatLead(*target, *tank) < tanksplit::kMinimumThreatLead));
    }

    bool DeferRearPickup(Player* tank, Unit* target)
    {
        if (!target) return false;
        Unit* boss = ActiveBoss(tank);
        return boss && !BladeDance(boss) && boss != target && boss->GetVictim() == tank && !NeedsImmediatePickup(tank, target)
            && (!tank->HasInArc(target)
                || !tank->HasInArcAt(tank->GetPositionX(), tank->GetPositionY(), tank->GetAngle(target), boss));
    }

    bool EnterArena(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        if (!ai::kargath::Active(bot) || !bot->IsAlive() || PlayerbotAI::IsTank(bot)) return false;
        auto const bounds = ai::kargath::Bounds(bot);
        if (!bounds || !bounds->hasBounds) return false;

        float const px = bot->GetPositionX(), py = bot->GetPositionY();
        float const distance = bossarena::Dist2d(px, py, bounds->bx, bounds->by);
        if (distance <= bounds->brad || !ai->CanMove()) return false;

        auto& motion = *bot->GetMotionMaster();
        MotionMaster::MovementScope scope(motion, MovementOwner::Arena);
        if (!motion.CanChangeMovement()) return false;
        if (motion.OwnsBotMovement(MovementOwner::Arena)) return true;
        if (ai->IsResurrectingPartyMember() || ai->IsCurrentHealUseful()) return false;

        // Enter at the nearby edge with enough room for the regular combat positioning.
        float const fraction = std::max(0.0f, bounds->brad - 4.0f) / distance;
        float x = bounds->bx + (px - bounds->bx) * fraction;
        float y = bounds->by + (py - bounds->by) * fraction;
        float z = bot->GetPositionZ();
        ai::spread::Point seat;
        ai::spread::Profile profile;
        if (Unit* boss = ai::kargath::ActiveBoss(bot); boss && ai::spread::Slot(bot, seat, profile, boss))
        {
            x = seat.x;
            y = seat.y;
            z = seat.z;
        }
        else
            bot->UpdateAllowedPositionZ(x, y, z);
        std::vector<ai::pullback::Point> checked;
        if (!ai::pullback::MoveAllowed(bot, x, y, z, &checked) || checked.size() < 2
            || !bossarena::Inside(*bounds, checked.back().x, checked.back().y)) return false;

        ai->InterruptSpell(false, true);
        if (bot->IsNonMeleeSpellCasted(false, false, true)) return false;
        Movement::PointsArray path;
        for (auto const& point : checked) path.emplace_back(point.x, point.y, point.z);
        motion.MovePath(path, FORCED_MOVEMENT_RUN, false, false);
        return motion.OwnsBotMovement(MovementOwner::Arena);
    }

    void UpdateTankPosition(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        if (!bot->IsAlive() || !PlayerbotAI::IsTank(bot) || !ai->CanMove() || !ai->CanMoveDuringFsmCast()) return;
        Unit* boss = ActiveBoss(bot);
        if (!boss || boss->GetVictim() != bot) return;
        if (boss->AI() && boss->AI()->GetCombatScriptStatus()) return;
        if (IsRescueTarget(bot, bot->GetVictim())) return;

        auto& motion = *bot->GetMotionMaster();
        MotionMaster::MovementScope scope(motion, MovementOwner::Arena);
        if (motion.OwnsBotMovement(MovementOwner::Arena) || !motion.CanChangeMovement()) return;

        auto const bounds = Bounds(bot);
        if (!bounds || !bounds->hasBounds) return;
        // Keep the boss between the tank's melee position and the reinforcement corridor.
        float x, y, z;
        TankPoint(bot, boss, x, y, z);
        if (bossarena::Dist2d(bot->GetPositionX(), bot->GetPositionY(), x, y) <= 0.75f)
        {
            if (motion.HoldBotPosition(MovementOwner::Arena))
            {
                if (bot->HasInArcAt(bot->GetPositionX(), bot->GetPositionY(), CorridorBearing, boss))
                {
                    if (std::abs(std::remainder(bot->GetOrientation() - CorridorBearing, 2.0f * ai::spread::Pi)) > 0.1f)
                        bot->SetFacingTo(CorridorBearing);
                }
                else if (!bot->HasInArc(boss))
                    bot->SetFacingToObject(boss);
            }
            return;
        }

        std::vector<ai::pullback::Point> checked;
        bool complete = false;
        if (bossarena::Inside(*bounds, x, y) && ai::pullback::MoveAllowed(bot, x, y, z, &checked,
            false, nullptr, nullptr, &complete))
            ai::pullback::MoveFacingEnemy(bot, checked, boss, false, Movement::PathOrigin::Navmesh, complete);
    }
}

namespace ai::encountercombat::arena
{
    bool Active(Player* bot) { return kargath::Active(bot); }
    Unit* ActiveBoss(Player* bot) { return kargath::ActiveBoss(bot); }

    bool SingleTarget(Player* bot)
    {
        return Active(bot) && !PlayerbotAI::IsTank(bot) && !PlayerbotAI::IsHeal(bot);
    }

    bool ImmediatePickup(Player* bot, Unit* target)
    {
        return Active(bot) && kargath::NeedsImmediatePickup(bot, target);
    }

    bool DeferRearPickup(Player* bot, Unit* target)
    {
        return kargath::DeferRearPickup(bot, target);
    }

    bool AllowsPickup(Player* bot, Unit* target)
    {
        return kargath::AllowsTarget(bot, target) && !DeferRearPickup(bot, target);
    }
}
