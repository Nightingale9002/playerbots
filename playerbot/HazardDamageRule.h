#pragma once
// Pure spell-data -> damage-rule builder.
//
// This is the DB/DBC-shaped half of the SpellMgr adapter. The game-side
// adapter reads SpellEntry fields (EffectApplyAuraName, EffectAmplitude,
// EffectBasePoints/BaseDice/DieSides, DurationIndex, EffectTriggerSpell)
// into SpellData, asks this builder for the effect/interval/duration/base,
// then applies the engine's SpellDamageBonusDone/Taken to obtain the actual
// per-hit damage. Keeping this half pure lets the arithmetic be tested
// offline without game headers.
//
// Rules:
// - Periodic damage aura (EffectApplyAura + AuraPeriodicDamage) wins first.
// - Otherwise direct school damage (EffectSchoolDamage) becomes an instant hit.
// - Otherwise a trigger (periodic trigger aura / trigger effect) is reported
//   so the game adapter can recurse into the real damage spell.
// - No damage/trigger effect => known=false; the caller must treat it as
//   unknown, never as zero damage.

#include "HazardCost.h"

#include <cstdint>

namespace hazardcost
{
    namespace spell
    {
        enum : uint32_t
        {
            EffectApplyAura = 6,              // SPELL_EFFECT_APPLY_AURA
            EffectSchoolDamage = 2,           // SPELL_EFFECT_SCHOOL_DAMAGE
            EffectTriggerSpell = 64,          // SPELL_EFFECT_TRIGGER_SPELL
            AuraPeriodicDamage = 3,           // SPELL_AURA_PERIODIC_DAMAGE
            AuraPeriodicTriggerSpell = 23     // SPELL_AURA_PERIODIC_TRIGGER_SPELL
        };

        struct SpellData
        {
            uint32_t id = 0;
            uint32_t effect[3] = {};
            uint32_t auraName[3] = {};
            int32_t basePoints[3] = {};
            uint32_t baseDice[3] = {};
            int32_t dieSides[3] = {};
            float realPointsPerLevel[3] = {};
            uint32_t amplitude[3] = {};
            uint32_t triggerSpell[3] = {};
            int32_t durationMs = 0;
            uint32_t schoolMask = 0;
        };

        struct BuildResult
        {
            DamageRule rule;
            bool periodic = false;
            int effectIndex = -1;
            int32_t baseDamage = 0;
            uint32_t triggerSpell = 0;
        };

        inline int32_t BaseDamage(SpellData const& data, int effect, float casterLevel)
        {
            int64_t base = int64_t(data.basePoints[effect]) + int64_t(data.baseDice[effect]);
            if (data.dieSides[effect] > 0)
                base += (int64_t(data.dieSides[effect]) + 1) / 2;
            if (data.realPointsPerLevel[effect] != 0.0f)
                base += int64_t(data.realPointsPerLevel[effect] * casterLevel);
            return base > 0 ? int32_t(base) : 0;
        }

        inline BuildResult BuildRule(SpellData const& data, uint32_t hazardSpell, float casterLevel = 0.0f)
        {
            BuildResult out;
            out.rule.spell = hazardSpell;
            out.rule.known = false;

            // 1) Periodic damage aura.
            for (int i = 0; i < 3; ++i)
            {
                if (data.effect[i] != EffectApplyAura || data.auraName[i] != AuraPeriodicDamage)
                    continue;
                out.effectIndex = i;
                out.periodic = true;
                out.baseDamage = BaseDamage(data, i, casterLevel);
                out.rule.effect = Effect::Periodic;
                out.rule.perHit = float(out.baseDamage);
                out.rule.interval = data.amplitude[i] > 0 ? float(data.amplitude[i]) / 1000.0f : 0.0f;
                out.rule.firstDelay = out.rule.interval;
                out.rule.lingering = data.durationMs > 0 ? float(data.durationMs) / 1000.0f : 0.0f;
                out.rule.known = out.baseDamage > 0 && out.rule.interval > 0.0f;
                out.rule.phaseKnown = true;
                return out;
            }

            // 2) Direct damage.
            for (int i = 0; i < 3; ++i)
            {
                if (data.effect[i] != EffectSchoolDamage)
                    continue;
                out.effectIndex = i;
                out.baseDamage = BaseDamage(data, i, casterLevel);
                out.rule.effect = Effect::Instant;
                out.rule.perHit = float(out.baseDamage);
                out.rule.interval = 0.0f;
                out.rule.firstDelay = 0.0f;
                out.rule.known = out.baseDamage > 0;
                out.rule.phaseKnown = true;
                return out;
            }

            // 3) Trigger: the game adapter resolves the real damage spell.
            for (int i = 0; i < 3; ++i)
            {
                if ((data.effect[i] == EffectApplyAura && data.auraName[i] == AuraPeriodicTriggerSpell)
                    || data.effect[i] == EffectTriggerSpell)
                {
                    out.effectIndex = i;
                    out.triggerSpell = data.triggerSpell[i];
                    return out;
                }
            }

            return out;
        }
    }
}
