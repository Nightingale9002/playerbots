#include "playerbot/encounters/void_reaver/void_reaver.h"
#include "playerbot/playerbot.h"
#include "playerbot/strategy/values/HazardsValue.h"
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
            entry.second = entry.info.radius = Radius + bot->GetObjectBoundingRadius();
            hazards.push_back(entry);
        }
    }
}
