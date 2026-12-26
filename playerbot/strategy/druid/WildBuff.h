#pragma once

#include "playerbot/playerbot.h"
#include "Spells/SpellMgr.h"

namespace ai::wildbuff
{
    // Separate rank chains. Group rank 3 is not present in every spell_chain.
    inline constexpr uint32 ranks[] = {26991, 26990, 21850, 9885, 21849, 9884, 8907, 5234, 6756, 5232, 1126};

    inline bool IsWild(std::string const& name)
    {
        return name == "mark of the wild" || name == "gift of the wild";
    }

    // Mark/Gift have no combo-point or target scaling. Preview once per
    // candidate spell per scan, never cache across ticks or casters.
    struct Offer
    {
        uint32 mask = 0;
        int32 amounts[MAX_EFFECT_INDEX] = {};
    };

    inline bool Covered(Player* caster, Unit* target, uint32 id, Offer& offer, int32 refresh = 0)
    {
        if (!target || !id) return false;
        SpellEntry const* spell = sSpellTemplate.LookupEntry<SpellEntry>(id);
        if (!spell) return false;
        auto& mask = offer.mask;
        auto& amounts = offer.amounts;
        for (uint32 rank : ranks)
        {
            auto const bounds = target->GetSpellAuraHolderBounds(rank);
            for (auto it = bounds.first; it != bounds.second; ++it)
            {
                auto const* holder = it->second;
                if (!holder || holder->IsDeleted() || !holder->GetAuraDuration() || !holder->GetStackAmount()) continue;
                if (sSpellMgr.IsSpellHigherRankOfSpell(rank, id)) return true;
                // Same preview as Spell::CheckCast, including Improved Mark.
                if (!mask)
                    for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
                    {
                        if (!spell->EffectApplyAuraName[i]) continue;
                        auto const index = SpellEffectIndex(i);
                        mask |= 1u << i;
                        amounts[i] = Aura::CalculateAuraEffectValue(caster, target, spell, index,
                            caster->CalculateSpellEffectValue(target, spell, index, nullptr, true, false));
                    }
                if (IsSimilarExistingAuraStronger(caster, spell, holder, mask, amounts)) return true;
                // The core only rejects strictly stronger auras. Also skip ties,
                // matching each effect once (armor and resistances share a type).
                uint32 matched = 0, used = 0;
                for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
                    for (uint32 j = 0; j < MAX_EFFECT_INDEX; ++j)
                    {
                        if (!(mask & (1u << i)) || (used & (1u << j))
                            || !IsSimilarAuraEffect(spell, i, holder->GetSpellProto(), j)
                            || spell->EffectMiscValue[i] != holder->GetSpellProto()->EffectMiscValue[j]) continue;
                        auto* aura = holder->GetAuraByEffectIndex(SpellEffectIndex(j));
                        if (!aura || aura->GetModifier()->m_amount / int32(holder->GetStackAmount()) != amounts[i]) continue;
                        matched |= 1u << i;
                        used |= 1u << j;
                        break;
                    }
                if (mask && matched == mask)
                    return rank != id || holder->GetAuraDuration() < 0 || holder->GetAuraDuration() > refresh;
            }
        }
        return false;
    }

    inline bool Needs(PlayerbotAI* ai, Unit* target, std::string const& name, Offer* scan = nullptr)
    {
        if (!target || !target->IsAlive()
            || (target->GetTypeId() == TYPEID_PLAYER && static_cast<Player*>(target)->IsGameMaster())) return false;
        Offer offer;
        uint32 const id = ai->GetAiObjectContext()->GetValue<uint32>("spell id", name)->Get();
        return id && !Covered(ai->GetBot(), target, id, scan ? *scan : offer);
    }
}
