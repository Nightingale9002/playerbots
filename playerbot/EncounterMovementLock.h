#pragma once

#include "Entities/Player.h"
#include "Entities/Creature.h"
#include "Entities/Unit.h"
#include "Maps/Map.h"
#include "Groups/Group.h"
#include "Spells/Spell.h"

namespace ai { namespace encounterlock {
    // Read the native cast and applied wreaths, including wreaths on human
    // members. A lock is scoped to this group and this map instance, never a
    // wall-clock guess that can survive an evade or a map change.
    inline bool FlameWreath(Unit* unit)
    {
        if (!unit || !unit->IsPlayer() || !unit->IsAlive() || !unit->IsInWorld()
            || unit->GetMapId() != 532 || !unit->GetMap()) return false;
        Player* bot = static_cast<Player*>(unit);
        auto wreath = [&](Player* member)
        {
            return member && member->IsAlive() && member->IsInWorld() && member->IsInMap(bot)
                && member->HasAura(29946);
        };
        bool aura = wreath(bot);
        if (Group* group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref && !aura; ref = ref->next())
                aura = wreath(ref->getSource());
        auto& store = bot->GetMap()->GetObjectsStore();
        for (auto it = store.begin<Creature>(); it != store.end<Creature>(); ++it)
        {
            Creature* boss = it->second;
            if (!boss || boss->GetEntry() != 16524 || !boss->IsAlive() || !boss->IsInCombat()) continue;
            // Same-instance live wreaths certify this encounter's active effect.
            if (aura) return true;
            if (!boss->IsWithinDistInMap(bot, 120.0f)) continue;
            Spell const* cast = boss->GetCurrentSpell(CURRENT_GENERIC_SPELL);
            if (cast && cast->m_spellInfo->Id == 30004 && cast->getState() != SPELL_STATE_FINISHED)
                return true;
        }
        return false;
    }
} }
