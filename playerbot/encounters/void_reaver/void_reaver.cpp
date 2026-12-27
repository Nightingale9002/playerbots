#include "playerbot/encounters/void_reaver/void_reaver.h"
#include "playerbot/playerbot.h"
#include "playerbot/strategy/values/HazardsValue.h"
#include "playerbot/EncounterCombat.h"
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

    Player* TankPatient(Player* healer)
    {
        if (!healer || healer->GetMapId() != Eye || healer->getClass() != CLASS_PALADIN
            || !healer->GetGroup() || !healer->IsInCombat() || !PlayerbotAI::IsHeal(healer)) return nullptr;

        // Knock Away reduces threat, but does not always change the victim.
        // Follow the actual holder instead of the puller or a predicted swap.
        Unit* boss = SharedBoss(healer);
        auto* holder = boss ? dynamic_cast<Player*>(boss->GetVictim()) : nullptr;
        if (!holder || !holder->IsAlive() || !holder->IsInMap(healer)
            || holder->GetGroup() != healer->GetGroup() || !PlayerbotAI::IsTank(holder)) return nullptr;

        // Reserve at most two Holy paladins. Leave other healers on raid triage.
        unsigned earlier = 0;
        for (GroupReference* ref = healer->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* p = ref->getSource();
            if (!p || p->GetGUIDLow() >= healer->GetGUIDLow() || p->getClass() != CLASS_PALADIN
                || !p->IsAlive() || !p->IsInWorld() || !p->IsInMap(healer) || p->IsGameMaster()
                || p->IsBeingTeleported() || p->HasCharmer() || !p->GetPlayerbotAI()
                || p->GetPlayerbotAI()->IsRealPlayer() || !PlayerbotAI::IsHeal(p)) continue;
            if (++earlier == 2) return nullptr;
        }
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
