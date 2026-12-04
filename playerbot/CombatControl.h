#pragma once

#include "playerbot/playerbot.h"
#include "playerbot/PlayerbotAI.h"
#include "Groups/Group.h"
#include "Spells/SpellMgr.h"
#include <vector>

namespace ai::combatcontrol
{
    inline std::vector<uint32> CcSpellsFor(Player* bot)
    {
        std::vector<uint32> out;
        if (!bot)
            return out;
        switch (bot->getClass())
        {
            case CLASS_MAGE:     { uint32 const s[] = {12826, 118, 28271, 28272}; out.assign(s, s + 4); break; }
            case CLASS_ROGUE:    { uint32 const s[] = {11297, 6770, 8643, 408}; out.assign(s, s + 4); break; }
            case CLASS_HUNTER:   { uint32 const s[] = {14311, 14310, 1499, 13809}; out.assign(s, s + 4); break; }
            case CLASS_DRUID:    { uint32 const s[] = {26989, 9853, 5196}; out.assign(s, s + 3); break; }
            // Fear scatters the pack and can pull untouched groups. Warlock CC is
            // handled by its class strategy (Banish or explicitly marked Fear),
            // rather than this generic list of per-target control spells.
            case CLASS_WARLOCK:  break;
            case CLASS_PALADIN:  { uint32 const s[] = {20066, 10308, 5589}; out.assign(s, s + 3); break; }
            case CLASS_SHAMAN:   { uint32 const s[] = {2484}; out.assign(s, s + 1); break; }
            default: break;
        }
        return out;
    }

    inline bool IsImmuneToTaunt(Creature* c)
    {
        if (!c)
            return false;
        SpellEntry const* taunt = sSpellTemplate.LookupEntry<SpellEntry>(355);
        if (!taunt)
            return false;
        return c->IsImmuneToSpellEffect(taunt, EFFECT_INDEX_0, false);
    }

    inline bool GroupUnderAttack(Player* bot)
    {
        if (!bot)
            return false;

        auto attacked = [](Player* p) -> bool
        {
            if (!p || !p->IsAlive() || !p->IsInWorld())
                return false;
            if (!p->getAttackers().empty())
                return true;
            if (Unit* pet = p->GetPet())
                if (!pet->getAttackers().empty())
                    return true;
            return false;
        };

        if (attacked(bot))
            return true;
        if (Group* g = bot->GetGroup())
        {
            for (GroupReference* ref = g->GetFirstMember(); ref; ref = ref->next())
                if (attacked(ref->getSource()))
                    return true;
        }
        return false;
    }
}
