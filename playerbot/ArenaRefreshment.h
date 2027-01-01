#pragma once

#include "playerbot/strategy/actions/UseItemAction.h"
#include "Globals/ObjectMgr.h"

namespace ai::arena_model
{
    // Reuse PlayerBots' normal item path, including possession, item cheat and cooldown rules.
    class Refreshment final : public UseAction
    {
        static constexpr uint32 Biscuit = 34062;
    public:
        static constexpr uint32 Eat = 50;
        static constexpr uint32 Stand = 51;

        explicit Refreshment(PlayerbotAI* brain) : UseAction(brain) {}

        static bool Eating(Player* p)
        {
            auto item = sObjectMgr.GetItemPrototype(Biscuit);
            auto use = item ? sSpellTemplate.LookupEntry<SpellEntry>(item->Spells[0].SpellId) : nullptr;
            if (!use)
                return false;
            // The instant item spell triggers separate food and drink auras.
            for (uint32 id : use->EffectTriggerSpell)
                if (id && p->HasAura(id))
                    return true;
            return false;
        }

        static bool Available(PlayerbotAI* brain)
        {
            Player* p = brain->GetBot();
            if (p->IsInCombat() || !p->IsAlive() || p->IsFalling() || p->IsCrowdControlled() ||
                p->IsNonMeleeSpellCasted(false, false, true) || Eating(p))
                return false;
            if (p->GetHealth() == p->GetMaxHealth() &&
                (p->GetPowerType() != POWER_MANA || p->GetPower(POWER_MANA) == p->GetMaxPower(POWER_MANA)))
                return false;
            auto item = sObjectMgr.GetItemPrototype(Biscuit);
            return item && (item->Flags & ITEM_FLAG_IGNORE_DEFAULT_ARENA_RESTRICTIONS) &&
                (brain->HasCheat(BotCheatMask::item) || p->HasItemCount(Biscuit, 1)) &&
                p->CanUseItem(item) == EQUIP_ERR_OK && item->Spells[0].SpellId &&
                p->IsSpellReady(item->Spells[0].SpellId, item);
        }

        bool Run(PlayerbotAI* brain, uint32 code)
        {
            Player* p = brain->GetBot();
            if (code == Stand && Eating(p))
            {
                p->SetStandState(UNIT_STAND_STATE_STAND);
                return true;
            }
            return code == Eat && Available(brain) && UseItem(nullptr, Biscuit, p);
        }
    };
}
