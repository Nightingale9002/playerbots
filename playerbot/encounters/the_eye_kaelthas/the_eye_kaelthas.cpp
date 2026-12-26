#include "the_eye_kaelthas.h"
#include "Entities/Player.h"
#include "Server/Opcodes.h"
#include "Server/WorldPacket.h"
#include <mutex>
#include <unordered_map>

namespace ai::the_eye_kaelthas
{
    namespace
    {
        struct Phase
        {
            uint32 instance, player;
        };

        // Identity only. Never dereference a stored AI pointer.
        std::mutex guard;
        std::unordered_map<PlayerbotAI*, Phase> phases;
    }

    void Forget(PlayerbotAI* owner)
    {
        std::lock_guard<std::mutex> lock(guard);
        phases.erase(owner);
    }

    void Observe(Player* bot, WorldPacket const& packet)
    {
        auto const opcode = packet.GetOpcode();
        if (opcode != SMSG_PLAY_SOUND && opcode != SMSG_SPELL_GO && opcode != SMSG_SPELL_START)
            return;
        if (!bot || !bot->IsInWorld() || bot->GetMapId() != 550)
            return;

        auto* owner = bot->GetPlayerbotAI();
        if (!owner) return;
        if (opcode == SMSG_PLAY_SOUND)
        {
            // BroadcastText 20195 (pull), 19060 (P3), 19195 (P4).
            // P2's 11261 is spoken at cast start, before the weapons exist.
            if (packet.size() != sizeof(uint32)) return;
            auto const sound = packet.read<uint32>(0);
            if (sound == 11256 || sound == 11262 || sound == 11263)
                Forget(owner);
            return;
        }

        if (packet.empty() || !(packet.read<uint8>(0) & 0x80)) return;
        WorldPacket data(packet);
        data.rpos(0);
        ObjectGuid origin, caster;
        data >> origin.ReadAsPacked();
        if (!origin.IsCreature() || origin.GetEntry() != 19622) return;
        uint32 spell;
        data >> caster.ReadAsPacked() >> spell;
        if (origin != caster) return;

        // Direct self-cast, no missile travel. Resurrection also ends focus
        // for observers who missed the P3 sound.
        if (spell == 36976 && opcode == SMSG_SPELL_GO && bot->IsInCombat())
        {
            std::lock_guard<std::mutex> lock(guard);
            phases[owner] = {bot->GetInstanceId(), bot->GetGUIDLow()};
        }
        else if (spell == 36450)
            Forget(owner);
    }

    bool Priority(Player* bot, Unit* target)
    {
        if (!target || target->GetEntry() != 21270 || !bot || !bot->IsInWorld()
            || bot->GetMapId() != 550 || target->GetMap() != bot->GetMap()
            || !bot->IsInCombat() || !target->IsAlive() || !target->IsInCombat())
            return false;
        std::lock_guard<std::mutex> lock(guard);
        auto it = phases.find(bot->GetPlayerbotAI());
        return it != phases.end() && it->second.instance == bot->GetInstanceId()
            && it->second.player == bot->GetGUIDLow();
    }
}
