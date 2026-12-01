#pragma once

#include "PlayerbotAI.h"
#include "Entities/Creature.h"
#include "Entities/GameObject.h"
#include "Entities/Player.h"
#include "Globals/ObjectMgr.h"
#include "Log/Log.h"
#include "Server/DBCStores.h"
#include "Spells/SpellMgr.h"
#include "strategy/AiObjectContext.h"
#include "strategy/DpsFsm.h"
#include "strategy/values/PossibleAttackTargetsValue.h"
#include "playerbot/JanalaiTactics.h"

#include <algorithm>
#include <vector>

namespace ai::janalai
{
    constexpr uint32 FrostTrapSpell = 13809;
    constexpr unsigned MinSlowTargets = 2;

    inline bool NeedsFrostTrapPlacement(Player* bot)
    {
        auto* instance = ActiveInstance(bot);
        if (!instance || bot->getClass() != CLASS_HUNTER
            || (instance->GetJanalaiHatchedEggs(false) == 20 && instance->GetJanalaiHatchedEggs(true) == 20))
            return false;
        SpellEntry const* spell = sSpellTemplate.LookupEntry<SpellEntry>(FrostTrapSpell);
        return spell && bot->HasSpell(FrostTrapSpell) && bot->IsSpellReady(*spell)
            && !bot->GetGameObject(FrostTrapSpell) && Hatchlings(bot).empty();
    }

    inline unsigned CountUnslowed(std::vector<Creature*> const& hatchlings,
        float x, float y, float z, float radius)
    {
        unsigned count = 0;
        for (Creature* hatchling : hatchlings)
            if (!targetpolicy::IgnoresAoe(PossibleAttackTargetsValue::IgnoreModeOf(hatchling))
                && hatchling->GetMaxNegativeAuraModifier(SPELL_AURA_MOD_DECREASE_SPEED) == 0
                && hatchling->GetDistance(x, y, z, DIST_CALC_NONE) <= radius * radius)
                ++count;
        return count;
    }

    inline bool TryImprovedBlizzard(PlayerbotAI* ai, Player* bot, std::vector<Creature*> const& hatchlings)
    {
        // These are the override scripts used by the core Blizzard hit handler.
        if (!bot->HasOverrideScript(836) && !bot->HasOverrideScript(988) && !bot->HasOverrideScript(989))
            return false;

        float x, y, z;
        if (!PickupPoint(bot, x, y, z)) return false;

        uint32 spellId = ai->GetAiObjectContext()->GetValue<uint32>("spell id", "blizzard")->Get();
        SpellEntry const* spell = nullptr;
        // Let native cast checks choose the highest learned rank we can use now.
        for (; spellId; spellId = sSpellMgr.GetPrevSpellInChain(spellId))
        {
            spell = sSpellTemplate.LookupEntry<SpellEntry>(spellId);
            if (spell && bot->HasSpell(spellId) && bot->IsSpellReady(*spell)
                && ai->CanCastSpell(spellId, x, y, z, 0))
                break;
        }
        if (!spellId) return false;

        float radius = GetSpellRadius(sSpellRadiusStore.LookupEntry(spell->EffectRadiusIndex[EFFECT_INDEX_0]));
        bot->ApplySpellMod(spellId, SPELLMOD_RADIUS, radius, false);
        if (radius <= 0.0f)
            return false;

        unsigned const count = CountUnslowed(hatchlings, x, y, z, radius);
        if (count < MinSlowTargets
            || !dpsfsm::CanStartDamageArea(bot, spell, x, y, z)
            || !ai->CastSpell(spellId, x, y, z))
            return false;

        PlayerbotAI::RecordSpellCast(bot->GetObjectGuid(), spellId);
        sLog.outDebug("[ZA] Janalai hatchling slow bot=%s spell=%u pickup=%.2f/%.2f/%.2f targets=%u",
            bot->GetName(), spellId, x, y, z, count);
        return true;
    }

    inline bool TryFrostTrap(PlayerbotAI* ai, Player* bot, std::vector<Creature*> const& hatchlings)
    {
        SpellEntry const* spell = sSpellTemplate.LookupEntry<SpellEntry>(FrostTrapSpell);
        if (!spell || !bot->HasSpell(FrostTrapSpell) || !bot->IsSpellReady(*spell)
            || bot->GetGameObject(FrostTrapSpell))
            return false;

        GameObjectInfo const* trap = ObjectMgr::GetGameObjectInfo(spell->EffectMiscValue[EFFECT_INDEX_0]);
        if (!trap || trap->type != GAMEOBJECT_TYPE_TRAP)
            return false;
        SpellEntry const* aura = sSpellTemplate.LookupEntry<SpellEntry>(trap->trap.spellId);
        if (!aura)
            return false;

        // Match GameObject::Update's trigger radius separately from the slow radius.
        float const triggerRadius = float(trap->trap.diameter) * (trap->GetLockId() == 12 ? 1.0f : 0.5f);
        float const slowRadius = GetSpellRadius(sSpellRadiusStore.LookupEntry(aura->EffectRadiusIndex[EFFECT_INDEX_0]));
        if (triggerRadius <= 0.0f || slowRadius <= 0.0f)
            return false;

        bool const preplace = hatchlings.empty() && NeedsFrostTrapPlacement(bot);
        float pickupX, pickupY, pickupZ;
        if (preplace)
        {
            if (!HunterTrapPoint(bot, pickupX, pickupY, pickupZ)
                || bot->GetDistance(pickupX, pickupY, pickupZ, DIST_CALC_NONE) > 1.5f * 1.5f)
                return false;
            // Face the planned receiving side even while the native hatcher
            // counter still belongs to the cleared first wave.
            if (!ReceivingPoint(bot, SecondFormation(bot), pickupX, pickupY, pickupZ)) return false;
            bot->SetFacingTo(bot->GetAngle(pickupX, pickupY));
        }
        // Spell 13809 uses TARGET_LOCATION_CASTER_FRONT, not GetClosePoint's
        // bounding-radius fallback. Match the native destination and collision.
        float radius = GetSpellRadius(sSpellRadiusStore.LookupEntry(spell->EffectRadiusIndex[EFFECT_INDEX_0]));
        bot->ApplySpellMod(FrostTrapSpell, SPELLMOD_RADIUS, radius, false);
        if (bot->IsMoving() && !bot->IsWalking()) radius += AOE_LEEWAY;
        Position destination;
        bot->GetFirstCollisionPosition(destination, radius, bot->GetOrientation());
        float const x = destination.x, y = destination.y, z = destination.z;
        unsigned const count = CountUnslowed(hatchlings, x, y, z, slowRadius);
        if (!preplace && count < MinSlowTargets)
            return false;

        bool const hatchlingInTriggerRange = std::any_of(hatchlings.begin(), hatchlings.end(), [&](Creature* hatchling)
        {
            return hatchling->GetDistance(x, y, z, DIST_CALC_NONE) < triggerRadius * triggerRadius;
        });
        if ((!preplace && !hatchlingInTriggerRange) || !ai->CanCastSpell(FrostTrapSpell, bot, 0)
            || !ai->CastSpell(FrostTrapSpell, bot))
            return false;

        sLog.outDebug("[ZA] Janalai hatchling slow bot=%s spell=%u targets=%u",
            bot->GetName(), FrostTrapSpell, count);
        return true;
    }

    inline bool TryAreaSlow(PlayerbotAI* ai, std::vector<Creature*> const& hatchlings)
    {
        Player* bot = ai->GetBot();
        if (ai->SkillIssuedThisTick()
            || bot->IsNonMeleeSpellCasted(false, false, true))
            return false;

        switch (bot->getClass())
        {
            case CLASS_MAGE:
                return hatchlings.size() >= MinSlowTargets && TryImprovedBlizzard(ai, bot, hatchlings);
            case CLASS_HUNTER:
                return TryFrostTrap(ai, bot, hatchlings);
            default:
                return false;
        }
    }
}
