#include "playerbot/encounters/void_reaver/void_reaver.h"
#include "playerbot/playerbot.h"
#include "playerbot/strategy/values/HazardsValue.h"
#include "playerbot/EncounterCombat.h"
#include "playerbot/BotMovement.h"
#include "playerbot/CombatMovementState.h"
#include "playerbot/TankCarryMovement.h"
#include "playerbot/EncounterStateStore.h"
#include "playerbot/MovementPlanningTick.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "Combat/HostileRefManager.h"
#include "Combat/ThreatManager.h"
#include "Groups/Group.h"
#include "Server/WorldPacket.h"
#include "Spells/Spell.h"
#include <algorithm>
#include <cmath>
#include <mutex>
#include <unordered_map>

namespace ai::void_reaver
{
    namespace
    {
        constexpr uint32 Eye = 550, Reaver = 19516, Missile = 34172, Impact = 34190;
        constexpr float Speed = 7.0f, Radius = 20.0f;

        // Same center as the native leash. The dormant Reaver stands north
        // of it and can detect a level 70 player before they reach center.
        constexpr spread::Point Center{432.59f, 371.93f, 15.f};
        // The Reaver has 18 yd reach. Correcting a small center error forces
        // the holder out of melee to restart chase and swings the boss around.
        constexpr float CenterTolerance = 15.f, TankSeat = 2.f, TankSettle = 3.f;
        struct Carry { uint32 moveAt = 0, logAt = 0; };

        struct Orb
        {
            uint32 instance, launch, flight;
            ObjectGuid receiver, caster;
            float x, y, z;
        };

        std::mutex guard;
        std::unordered_map<PlayerbotAI*, std::list<Orb>> flights;

        // Map::GetCurrentMSTime uses the same world clock across instances.
        void Expire(std::list<Orb>& airborne, uint32 now)
        {
            airborne.remove_if([now](Orb const& orb) { return now - orb.launch >= orb.flight; });
        }
    }

    bool IsReaver(Unit const* target)
    {
        return target && target->GetEntry() == Reaver && target->GetTypeId() == TYPEID_UNIT
            && target->GetMapId() == Eye;
    }

    namespace
    {
        Unit* EngagedReaver(Unit* member)
        {
            if (!member || !member->IsInWorld() || member->GetMapId() != Eye
                || !member->IsAlive() || !member->IsInCombat()) return nullptr;
            for (HostileReference* ref = member->getHostileRefManager().getFirst(); ref; ref = ref->next())
            {
                Unit* enemy = ref->getSource()->getOwner();
                if (IsReaver(enemy) && enemy->IsInWorld() && enemy->IsInMap(member)
                    && enemy->IsAlive() && enemy->IsInCombat()) return enemy;
            }
            return nullptr;
        }

        // Knock Away (25778) removes 25% of the holder's threat. Until a
        // second tank connects, budget against one knockback, never a zero slot.
        float Budget(float holder, float other)
        {
            return other > 0.0f ? std::min(holder, other) : holder * 0.75f;
        }
    }

    Unit* SharedBoss(Player* bot)
    {
        if (!bot || bot->GetMapId() != Eye || !bot->IsInCombat() || !bot->GetGroup()) return nullptr;
        if (Unit* boss = EngagedReaver(bot)) return boss;

        // An assisting tank may not yet have a hostile reference of its own.
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || !member->IsInWorld() || !member->IsAlive() || !member->IsInMap(bot)) continue;
            Unit* enemy = member->GetVictim();
            if (IsReaver(enemy) && enemy->IsAlive() && enemy->IsInCombat() && enemy->GetVictim())
                return enemy;
        }
        return nullptr;
    }

    spread::Point OpeningPost(Player* member, Unit* boss)
    {
        // Approach on the entrance side. Only advance across the aggro
        // boundary once the designated pull has actually started.
        // UnitAI::DetectOrAttack uses center distance without either combat reach.
        float const safe = boss->GetAttackDistance(member) + 3.f;
        float const front = std::min(Center.y, boss->GetPositionY() - safe);
        if (PlayerbotAI::IsTank(member)) return {Center.x, front, Center.z};
        bool const healer = PlayerbotAI::IsHeal(member);
        if (!healer && member->GetPlayerbotAI()->IsMelee(member)) return {Center.x, front - 3.f, Center.z};

        // Fan out by subgroup, leaving the middle lane for the pull.
        float const side = 10.f * (int(member->GetSubGroup()) - 2);
        float const range = partypos::UsableCombatCenterRange(member, boss,
            healer ? partypos::ROLE_HEALER : partypos::ROLE_RANGED, false);
        float const back = std::sqrt(std::max(0.f, (range - 2.f) * (range - 2.f) - side * side));
        return {Center.x + side, std::min(front - 5.f, Center.y - back), Center.z};
    }

    void PositionRaid(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        if (!bot->IsInCombat() || !bot->IsAlive() || bot->HasCharmer() || !bot->GetGroup()
            || !movementplanning::Frame::Allowed() || ai->IsJumping() || bot->IsFalling() || !ai->CanMove()) return;
        Unit* boss = EngagedReaver(bot);
        if (!boss || !boss->GetVictim() || !partypos::SafeFromHazards(bot, bot->GetPositionX(), bot->GetPositionY())) return;
        Unit* tank = boss->GetVictim();
        bool const isTank = PlayerbotAI::IsTank(bot);
        if (isTank && tank == bot && !partypos::ReachedPoint2d(boss, Center.x, Center.y, CenterTolerance))
        {
            // Knock Away can change the holder. Only the current victim steers.
            encounterposition::FixedBossPoint point;
            point.boss = boss;
            point.center = Center;
            point.tolerance = CenterTolerance;
            point.seat = {Center.x, Center.y - TankSeat, Center.z};
            point.steerHazards = true;
            if (!partypos::TerrainOK(bot->GetMap(), Center.z + 3.f, point.seat.x, point.seat.y, point.seat.z)
                || !partypos::SafeFromHazards(bot, point.seat.x, point.seat.y)) return;
            encounterstate::Key const key{reinterpret_cast<std::uintptr_t>(bot->GetMap()),
                bot->GetInstanceId(), bot->GetGUIDLow()};
            auto state = encounterstate::SharedStore<Carry>().Get(key, WorldTimer::getMSTime());
            encounterposition::DriveBossToPoint(ai, bot, point, MovementOwner::BossMechanic, state->moveAt, state->logAt);
            return;
        }
        if (isTank)
        {
            // Release only this Reaver's unfinished guide, including on a swap.
            auto& route = combatmovement::StateOf(bot);
            if (route.bossCarryTarget == boss->GetObjectGuid())
            {
                tankcarry::Stop(bot, route.bossCarry, MovementOwner::BossMechanic);
                route.bossCarryTarget.Clear();
                route.bossCarryWasMoving = false;
                route.bossCarryUntil = 0;
            }
        }

        bool const heal = PlayerbotAI::IsHeal(bot);
        // Melee reach includes the Reaver's own 18 yd reach. Orb selection
        // instead measures from the center, adding only the player's reach.
        bool const inner = isTank || (!heal && ai->IsMelee(bot));
        if (bot->IsNonMeleeSpellCasted(false, false, true)
            || !tank->IsPlayer() || !PlayerbotAI::IsTank(static_cast<Player*>(tank))) return;
        // The current holder still leads the pull above. Once settled, all
        // tanks close along their own bearing, including after a threat swap.
        if (isTank)
        {
            if (!bot->CanReachWithMeleeAttack(boss)) return;
            if (partypos::ReachedPoint2d(bot, boss->GetPositionX(), boss->GetPositionY(), TankSettle))
            {
                botmove::Hold(bot, MovementOwner::BossMechanic);
                return;
            }
        }
        // Let normal melee closing and rear attacks follow a moving target.
        // Do not repeatedly send a cat to the previous inner-ring position.
        else if (inner && (boss->IsMoving() || !bot->CanReachWithMeleeAttack(boss)
            || bot->IsWithinDist3d(boss->GetPositionX(), boss->GetPositionY(), boss->GetPositionZ(), 17.f))) return;
        Unit* anchor = heal ? tank : boss;
        float const limit = inner ? 18.f : partypos::UsableCombatCenterRange(bot, anchor,
            heal ? partypos::ROLE_HEALER : partypos::ROLE_RANGED, false);
        float const distance = std::hypot(bot->GetPositionX() - anchor->GetPositionX(),
            bot->GetPositionY() - anchor->GetPositionY());
        if (!inner && distance >= limit - 4.f && distance <= limit - .5f && bot->IsWithinLOSInMap(anchor, true)) return;
        // Keep the new bearing after an orb dodge instead of running back
        // through the impact. Leave casts, survival and attack selection live.
        float const radius = isTank ? TankSeat : limit - 2.f;
        float const bearing = anchor->GetAngle(bot);
        MotionMaster::MovementScope scope(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
        if (bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::BossMechanic) && bot->IsMoving()) return;
        for (float turn : {0.f, .45f, -.45f, .9f, -.9f})
        {
            spread::Point p{anchor->GetPositionX() + radius * std::cos(bearing + turn),
                anchor->GetPositionY() + radius * std::sin(bearing + turn), Center.z};
            if (std::hypot(p.x - Center.x, p.y - Center.y) > 65.f
                || !partypos::TerrainOK(bot->GetMap(), Center.z + 3.f, p.x, p.y, p.z)
                || !partypos::SafeFromHazards(bot, p.x, p.y)
                || !anchor->IsWithinLOS(p.x, p.y, p.z + bot->GetCollisionHeight())) continue;
            if (encounterposition::MoveToPoint(bot, p, {}, anchor)) return;
        }
    }

    Player* TankPatient(Player* healer)
    {
        if (!healer || healer->GetMapId() != Eye || !healer->GetGroup()) return nullptr;

        // Knock Away reduces threat, but does not always change the victim.
        // Follow the actual holder instead of the puller or a predicted swap.
        Unit* boss = SharedBoss(healer);
        auto* holder = boss ? dynamic_cast<Player*>(boss->GetVictim()) : nullptr;
        if (!holder || !holder->IsAlive() || !holder->IsInMap(healer)
            || holder->GetGroup() != healer->GetGroup() || !PlayerbotAI::IsTank(holder)) return nullptr;

        return holder;
    }

    bool TankCeiling(Player* bot, Unit* target, float& threat)
    {
        if (!IsReaver(target) || !bot || !bot->GetGroup() || !bot->IsInMap(target)
            || !target->IsInCombat() || PlayerbotAI::IsTank(bot) || PlayerbotAI::IsHeal(bot)) return false;

        auto* holder = dynamic_cast<Player*>(target->GetVictim());
        if (!holder || holder->GetGroup() != bot->GetGroup() || !holder->IsAlive()
            || !PlayerbotAI::IsTank(holder)) return false;

        float other = 0.0f;
        auto& manager = target->getThreatManager();
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* tank = ref->getSource();
            if (!tank || tank == holder || !tank->IsInWorld() || !tank->IsAlive()
                || !tank->IsInMap(target) || !tank->IsInCombat() || !PlayerbotAI::IsTank(tank)) continue;
            other = std::max(other, manager.getThreat(tank));
        }
        threat = Budget(manager.getThreat(holder), other);
        return true;
    }

    bool Pounding(Unit* patient, unsigned withinMs)
    {
        if (!patient || patient->GetTypeId() != TYPEID_PLAYER) return false;
        Unit* boss = EngagedReaver(patient);
        if (!boss) return false;
        auto* aura = boss->GetAura(34162, EFFECT_INDEX_0);
        if (!aura || !encountercombat::PeriodicTickDue(aura->GetPeriodicTimer(),
            aura->GetAuraDuration(), withinMs)) return false;

        auto const* pulse = sSpellTemplate.LookupEntry<SpellEntry>(34164);
        if (!pulse) return false;
        float const radius = GetSpellRadius(sSpellRadiusStore.LookupEntry(pulse->EffectRadiusIndex[EFFECT_INDEX_0]));
        // SpellNotifierCreatureAndPlayer measures the squared distance to
        // the NPC's center, with no extra combat reach for player victims.
        return radius > 0.0f && patient->GetDistance(boss->GetPositionX(), boss->GetPositionY(),
            boss->GetPositionZ(), DIST_CALC_NONE) <= radius * radius;
    }

    void Forget(PlayerbotAI* owner)
    {
        std::lock_guard<std::mutex> lock(guard);
        flights.erase(owner);
    }

    void ObserveLaunch(Player* bot, WorldPacket const& packet)
    {
        if (!bot || !bot->IsInWorld() || bot->GetMapId() != Eye || packet.empty()
            || !(packet.read<uint8>(0) & 0x80)) return;

        WorldPacket data(packet);
        data.rpos(0);
        ObjectGuid origin, caster;
        uint32 spell, launch;
        data >> origin.ReadAsPacked() >> caster.ReadAsPacked() >> spell;
        if (spell != Missile || origin != caster || !caster.IsCreature() || caster.GetEntry() != Reaver) return;
        Creature* boss = bot->GetMap()->GetCreature(caster);
        if (!boss) return;
        data.read_skip<uint16>();
        data >> launch;

        // Spell::WriteSpellGoTargets writes full GUIDs before SpellCastTargets.
        for (uint8 hits = data.read<uint8>(); hits; --hits)
            data.read_skip<uint64>();
        for (uint8 misses = data.read<uint8>(); misses; --misses)
        {
            data.read_skip<uint64>();
            if (data.read<uint8>() == SPELL_MISS_REFLECT) data.read_skip<uint8>();
        }
        SpellCastTargets targets;
        targets.read(data, boss);
        if (!(targets.m_targetMask & TARGET_FLAG_DEST_LOCATION)) return;

        Orb orb{bot->GetInstanceId(), launch, 0, bot->GetObjectGuid(), caster, 0, 0, 0};
        targets.getDestination(orb.x, orb.y, orb.z);
        // Match Spell::AddDestExecution, including its five-yard minimum.
        float distance = std::sqrt(boss->GetDistance(orb.x, orb.y, orb.z, DIST_CALC_NONE));
        orb.flight = uint32(std::floor(std::max(5.0f, distance) / Speed * 1000.0f));

        std::lock_guard<std::mutex> lock(guard);
        auto* owner = bot->GetPlayerbotAI();
        if (!owner) return;
        auto& airborne = flights[owner];
        Expire(airborne, bot->GetMap()->GetCurrentMSTime());
        for (Orb const& prev : airborne)
            if (prev.instance == orb.instance && prev.receiver == orb.receiver
                && prev.caster == caster && prev.launch == launch) return;
        airborne.push_back(orb);
    }

    void AppendHazards(Player* bot, std::list<HazardPosition>& hazards)
    {
        if (!bot || !bot->IsInWorld() || bot->GetMapId() != Eye) return;
        std::lock_guard<std::mutex> lock(guard);
        auto it = flights.find(bot->GetPlayerbotAI());
        if (it == flights.end()) return;
        auto& airborne = it->second;
        Expire(airborne, bot->GetMap()->GetCurrentMSTime());
        if (airborne.empty())
        {
            flights.erase(it);
            return;
        }
        for (Orb const& orb : airborne)
        {
            if (orb.instance != bot->GetInstanceId() || orb.receiver != bot->GetObjectGuid()) continue;
            HazardPosition entry;
            entry.first = WorldPosition(Eye, orb.x, orb.y, orb.z);
            entry.info.x = orb.x;
            entry.info.y = orb.y;
            entry.info.z = orb.z;
            entry.info.kind = hazard::HazardKind::GroundAoe;
            entry.info.source = orb.caster;
            entry.info.spell = Impact;
            entry.info.impactAtMs = orb.launch + orb.flight;
            entry.second = entry.info.radius = Radius + bot->GetObjectBoundingRadius();
            hazards.push_back(entry);
        }
    }
}
