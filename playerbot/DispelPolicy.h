#pragma once
#include "Entities/Player.h"
#include "Spells/SpellAuras.h"
#include "Spells/SpellMgr.h"

namespace ai { namespace dispelpolicy {
    struct IgnoreRule
    {
        uint32 sourceEntry;
        uint32 auraSpell;
    };

    // Exact NPC source and aura pairs; no encounter-wide or spell-only veto.
    static constexpr IgnoreRule IgnoreRules[] = {
        {23598, 43299}, // Amani'shi Hatchling: Flame Buffet (stacking fire vulnerability).
    };

    inline bool IgnoredAura(SpellAuraHolder const* holder)
    {
        if (!holder || !holder->GetSpellProto()) return false;
        // Creature GUIDs retain their entry after the caster dies or despawns.
        // Missing/non-creature sources cannot establish an NPC rule match.
        ObjectGuid const& source = holder->GetCasterGuid();
        if (!source.IsCreature()) return false;
        for (auto const& rule : IgnoreRules)
            if (source.GetEntry() == rule.sourceEntry && holder->GetId() == rule.auraSpell)
                return true;
        return false;
    }

    inline uint32 IgnoredMask(Unit* target)
    {
        uint32 mask = 0;
        if (target)
            for (auto const& application : target->GetSpellAuraHolderMap())
                if (SpellAuraHolder const* holder = application.second)
                    if (!holder->IsPositive() && IgnoredAura(holder))
                        mask |= GetDispellMask(DispelType(holder->GetSpellProto()->Dispel));
        return mask;
    }

    inline bool AllowsMask(Player* bot, Unit* target, uint32 dispelMask)
    {
        return !bot || !target || !bot->IsFriend(target)
            || !(dispelMask & IgnoredMask(target));
    }

    inline bool AllowsCast(Player* bot, SpellEntry const* spell, Unit* target)
    {
        uint32 mask = 0;
        if (spell)
            for (uint32 effect = 0; effect < MAX_EFFECT_INDEX; ++effect)
                if (spell->Effect[effect] == SPELL_EFFECT_DISPEL)
                    mask |= GetDispellMask(DispelType(spell->EffectMiscValue[effect]));
        // Native dispels choose randomly within every affected type. A safe
        // aura of another type cannot make a multi-type cleanse safe to cast.
        return AllowsMask(bot, target, mask);
    }
} }
