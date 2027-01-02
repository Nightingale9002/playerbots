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
#include <Detour/Include/DetourCommon.h>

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

    static bool OnPlatform(float x, float y)
    {
        // Connected walkable rim from 5403132.mmtile. Close only the two
        // corridor mouths, joining their jambs. Detour still checks every leg.
        static constexpr float rim[] = {
            209.599945f, 0.f, -89.600098f, 210.133270f, 0.f, -90.933441f,
            206.933273f, 0.f, -96.000092f, 205.866608f, 0.f, -99.466766f,
            204.533279f, 0.f, -100.533447f, 204.266602f, 0.f, -102.400116f,
            206.666611f, 0.f, -104.800110f, 205.866608f, 0.f, -102.133423f,
            206.133270f, 0.f, -101.333435f, 206.666611f, 0.f, -101.600098f,
            207.999939f, 0.f, -106.400085f, 213.333267f, 0.f, -106.666779f,
            216.266602f, 0.f, -106.666779f, 228.266602f, 0.f, -107.733429f,
            234.666595f, 0.f, -107.200104f, 239.733261f, 0.f, -106.666779f,
            251.733261f, 0.f, -105.600098f, 252.266602f, 0.f, -101.066772f,
            250.133255f, 0.f, -96.266785f, 248.799927f, 0.f, -90.400116f,
            249.066589f, 0.f, -78.666779f, 249.066589f, 0.f, -75.733429f,
            250.133255f, 0.f, -70.933441f, 253.333267f, 0.f, -67.733459f,
            251.733261f, 0.f, -64.000122f, 250.933258f, 0.f, -61.866791f,
            234.666595f, 0.f, -61.866791f, 213.333267f, 0.f, -61.866791f,
            208.266602f, 0.f, -61.866791f, 207.999939f, 0.f, -64.000122f,
            207.199936f, 0.f, -68.266785f, 210.133270f, 0.f, -77.066772f,
            209.599945f, 0.f, -78.400116f,
        };
        // The common interior does not need the rim crossing test.
        if (x >= 210.14f && x <= 248.79f && y >= -105.59f && y <= -61.88f) return true;
        float const p[] = {x, 0.f, y};
        return dtPointInPolygon(p, rim, int(sizeof(rim) / (3 * sizeof(float))));
    }

    bossarena::Arena Room()
    {
        return { true, 243.7f, -84.09f, 6.17f, 3.0f,
                 true, nullptr, 231.48f, -84.18f, 6.22f, 20.0f };
    }

    std::optional<bossarena::Arena> Bounds(Player const* bot)
    {
        if (!Active(bot)) return std::nullopt;
        bossarena::Arena room;
        room.hasBounds = true;
        room.footprint = OnPlatform;
        return room;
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
            if (OnPlatform(bot->GetPositionX(), bot->GetPositionY()))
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
        if (bossarena::Inside(*bounds, px, py) || !ai->CanMove()) return false;

        auto& motion = *bot->GetMotionMaster();
        MotionMaster::MovementScope scope(motion, MovementOwner::Arena);
        if (!motion.CanChangeMovement()) return false;
        if (motion.OwnsBotMovement(MovementOwner::Arena)) return true;
        if (ai->IsResurrectingPartyMember() || ai->IsCurrentHealUseful()) return false;

        // Prefer the assigned slot. Otherwise step four yards past the
        // nearest entrance into the clear interior instead of aiming at a circle.
        float x = std::clamp(px, 209.60f + 4.f, 248.80f - 4.f);
        float y = std::clamp(py, -105.60f + 4.f, -61.87f - 4.f);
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
        bool complete = false;
        if (!ai::pullback::MoveAllowed(bot, x, y, z, &checked, false, nullptr, nullptr, &complete)
            || checked.size() < 2 || !bossarena::Inside(*bounds, checked.back().x, checked.back().y)) return false;

        if (bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL)) return false;
        if (Spell* cast = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL); cast && !cast->CanBeInterrupted()) return false;
        if (!ai::pullback::ExecuteCheckedMove(bot, checked, complete)) return false;
        ai->InterruptSpell(false, true);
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
        if (partypos::ReachedPoint2d(bot, x, y, 0.75f))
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
