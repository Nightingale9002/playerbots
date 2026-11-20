#pragma once

#include "Entities/Player.h"
#include "Entities/Creature.h"
#include "Entities/Unit.h"
#include "Maps/Map.h"
#include "Groups/Group.h"
#include "Spells/Spell.h"
#include "playerbot/EncounterSpreadPolicy.h"

namespace ai { namespace encounterlock {
    // Evaluate movement constraints from the shared encounter policy. Applied
    // party auras include human members in this instance. No timers survive an
    // evade or a map change.
    inline bool Active(Unit* unit)
    {
        if (!unit || !unit->IsPlayer() || !unit->IsAlive() || !unit->IsInWorld()
            || !unit->GetMap()) return false;
        Player* bot = static_cast<Player*>(unit);
        size_t count = 0;
        auto const* rules = ai::spread::MovementLockRules(count);
        for (size_t i = 0; i < count; ++i)
        {
            auto const& rule = rules[i];
            if (rule.mapId != bot->GetMapId()) continue;
            auto affected = [&](Player* member)
            {
                return rule.partyAura && member && member->IsAlive() && member->IsInWorld()
                    && member->IsInMap(bot) && member->HasAura(rule.partyAura);
            };
            bool aura = affected(bot);
            if (Group* group = bot->GetGroup())
                for (GroupReference* ref = group->GetFirstMember(); ref && !aura; ref = ref->next())
                    aura = affected(ref->getSource());
            auto& store = bot->GetMap()->GetObjectsStore();
            for (auto it = store.begin<Creature>(); it != store.end<Creature>(); ++it)
            {
                Creature* boss = it->second;
                if (!boss || boss->GetEntry() != rule.entry || !boss->IsAlive() || !boss->IsInCombat()) continue;
                if (aura) return true;
                if (!rule.castSpell || !boss->IsWithinDistInMap(bot, rule.castRadius)) continue;
                Spell const* cast = boss->GetCurrentSpell(CURRENT_GENERIC_SPELL);
                if (cast && cast->m_spellInfo->Id == rule.castSpell && cast->getState() != SPELL_STATE_FINISHED)
                    return true;
            }
        }
        return false;
    }
} }
