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

    // [2026-12-10 站长口径] 两张表，按"能不能确认来源"分：
    //   ① 来源可定的：Exact NPC source + aura pair（下面的 IgnoreRules）；
    //   ② **来源不定的地面/环境 DoT**：只按 aura 法术否决（IgnoreAuraSpells）——
    //      灼烧土地这类站在火里持续叠的 DoT，正确做法是走出去，驱散只浪费 GCD 和蓝；
    //      它可能由地形触发器/boss/脚本多来源施加，按 sourceEntry 配对会漏。
    static constexpr IgnoreRule IgnoreRules[] = {
        {23598, 43299}, // Amani'shi Hatchling: Flame Buffet (stacking fire vulnerability).
    };

    struct AuraSpellRule
    {
        uint32 auraSpell;
        char const* why;
    };

    static constexpr AuraSpellRule IgnoreAuraSpells[] = {
        {30129, "Charred Earth: ground DoT, walk out instead of dispelling"},
    };

    inline bool IgnoredAuraSpell(uint32 auraSpellId)
    {
        for (auto const& rule : IgnoreAuraSpells)
            if (rule.auraSpell == auraSpellId) return true;
        return false;
    }

    inline bool IgnoredAura(SpellAuraHolder const* holder)
    {
        if (!holder || !holder->GetSpellProto()) return false;
        // 法术级否决先于来源判定：地面/环境 DoT 无论谁施放都不驱散。
        if (IgnoredAuraSpell(holder->GetId())) return true;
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
