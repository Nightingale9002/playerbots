#pragma once

#include "playerbot/playerbot.h"
#include "Spells/Spell.h"
#include "Util/CallerAddress.h"
#include <atomic>
#include <cstdlib>
#include <utility>

// PlayerBots owns requests and observes the existing outgoing packet hook.
// No core changes and no claim that an admitted cast has healed its patient.
namespace bottrace
{
    inline bool Enabled(Unit* bot)
    {
        return std::getenv("BOT_KARA_AUDIT") && bot && bot->IsPlayer()
            && bot->GetMapId() == 532 && !static_cast<Player*>(bot)->isRealPlayer();
    }
    inline uint64 Next()
    {
        static std::atomic<uint64> next{0};
        return ++next;
    }
    inline void CastLog(Unit* bot, uint64 id, char const* phase, char const* source,
                        uint32 spell, Unit* target, uint32 result)
    {
        if (!id) return;
        sLog.outError("[BOT-SPELL] tick=%u id=%llu phase=%s guid=%u inst=%u source=%s spell=%u target=%u result=%u moving=%u stack=%s",
            WorldTimer::getMSTime(),static_cast<unsigned long long>(id),phase,bot->GetGUIDLow(),bot->GetInstanceId(),source,spell,target?target->GetGUIDLow():0,result,uint32(bot->IsMoving()),MaNGOS::FormatBacktrace().c_str());
    }
    // Every actual bot cast drops the mount aura before native admission.
    // Probes remain side-effect free; pets, vehicles and taxi flights keep
    // their own native casting policy.
    inline void DismountForCast(Unit* caster)
    {
        if (!caster || !caster->IsPlayer()) return;
        Player* player = static_cast<Player*>(caster);
        if (!player->isRealPlayer() && player->IsMounted() && !player->IsTaxiFlying())
            if (PlayerbotAI* ai = player->GetPlayerbotAI()) ai->Unmount();
    }
    template<class... Args>
    inline SpellCastResult Cast(Unit* bot, char const* source, Unit* target, uint32 spell, Args&&... args)
    {
        DismountForCast(bot);
        uint64 const id=Enabled(bot)?Next():0;
        CastLog(bot,id,"request",source,spell,target,0);
        SpellCastResult const result=bot->CastSpell(target,spell,std::forward<Args>(args)...);
        CastLog(bot,id,"admission",source,spell,target,uint32(result));
        return result;
    }
    inline SpellCastResult Start(Spell* spell, SpellCastTargets const* targets)
    {
        Unit* bot=spell->GetCaster();
        DismountForCast(bot);
        uint64 const id=Enabled(bot)?Next():0;
        uint32 const spellId=spell->m_spellInfo->Id;
        Unit* target=targets->getUnitTarget();
        CastLog(bot,id,"request","PlayerbotAI::CastSpell",spellId,target,0);
        SpellCastResult const result=spell->SpellStart(targets);
        CastLog(bot,id,"admission","PlayerbotAI::CastSpell",spellId,target,uint32(result));
        return result;
    }
    inline void Packet(Player* bot, WorldPacket const& packet)
    {
        if (!Enabled(bot)) return;
        switch(packet.GetOpcode())
        {
            case SMSG_MONSTER_MOVE:
            case SMSG_MONSTER_MOVE_TRANSPORT:
            case SMSG_SPELL_START:
            case SMSG_SPELL_GO:
            case SMSG_SPELL_FAILURE:
            case SMSG_SPELL_FAILED_OTHER:
            case SMSG_CAST_RESULT:
            case SMSG_SPELL_DELAYED:
            case SMSG_SPELLHEALLOG:
            case SMSG_PERIODICAURALOG:
            case SMSG_SPELLDISPELLOG:
                break;
            default:return;
        }
        // Preserve exact wire data for offline decoding, including actual heal
        // amounts and movement spline IDs. All lifecycle packets, no sampling.
        std::string bytes;
        static char const hex[]="0123456789abcdef";
        bytes.reserve(packet.size()*2);
        for(size_t i=0;i<packet.size();++i)
        {
            uint8 const value=packet.contents()[i];
            bytes.push_back(hex[value>>4]);bytes.push_back(hex[value&15]);
        }
        sLog.outError("[BOT-ACTION-PACKET] tick=%u observer=%u inst=%u opcode=%u bytes=%s stack=%s",
            WorldTimer::getMSTime(),bot->GetGUIDLow(),bot->GetInstanceId(),uint32(packet.GetOpcode()),bytes.c_str(),MaNGOS::FormatBacktrace().c_str());
    }
}
