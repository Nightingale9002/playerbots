#pragma once

// Small, world-free policy helpers used by DpsFsm.cpp and by offline regression tests.
//
// Keep this header dependency-free: it is intentionally compilable with a plain
// `g++ -std=c++17` harness (see _agent_tmp/combat_fix_20261108/test_policy.cpp).
// Anything that needs Player/Unit/SpellEntry stays in DpsFsm.cpp.

#include <cstddef>
#include <cstdint>

namespace ai
{
    namespace dpsfsm
    {
        namespace policy
        {
            // 27243 is the learned Seed of Corruption DoT (aura). 27285 is the
            // explosion spell cast by the core Warlock script; it is not the same
            // SpellEntry and its damage effect is not necessarily EFFECT_INDEX_0.
            constexpr uint32_t kSeedLearnedSpell = 27243;
            constexpr uint32_t kSeedExplosionSpell = 27285;

            // 18788 is the Demonic Sacrifice cast. The actual auras are these
            // five pet-specific buffs (core Warlock.cpp -> DemonicSacrifice).
            inline uint32_t const* WarlockSacrificeBuffIds(size_t& count)
            {
                static uint32_t const ids[] = { 18789, 18790, 18791, 18792, 35701 };
                count = sizeof(ids) / sizeof(ids[0]);
                return ids;
            }

            // Find the damage effect without assuming EFFECT_INDEX_0. The local
            // 27285 data uses Effect[0] (SQL Effect1); custom data may differ.
            inline int FindEffectIndex(uint32_t const effects[3], uint32_t wanted)
            {
                for (int i = 0; i < 3; ++i)
                {
                    if (effects[i] == wanted)
                        return i;
                }
                return -1;
            }

            // CREATURE_ELITE_NORMAL == 0 (SharedDefines.h). The站长-approved
            // exemption applies only to priority>=5 normal (non-elite) mobs.
            inline bool ThreatTierExemptsNormal(uint32_t tier, int rank)
            {
                return tier >= 5 && rank == 0;
            }



            // [2026-12-11 站长口径] 仇恨门的**门槛分开**，不再共用一个"乘自己"的 pct：
            //   ① 起手：坦克必须领先 lead（坦克没仇恨 ⇒ 不许开打）；
            //   ② 停手：self >= tank × holdPct/100（默认 100%）⇒ 停手并进消仇恨；
            //   ③ 继续：self <  tank × resumePct/100（2026-12-11 起也是 100%，90% 中间带作废）⇒ 才恢复输出。
            // 旧写法 `self*pct/100 >= tank` 把 pct 乘在自己身上（120 等于 83% 就停手），方向反了，已废。
            inline bool TankThreatOpeningHolds(float tankThreat, float selfThreat, float lead)
            {
                return tankThreat <= 0.0f || selfThreat + lead >= tankThreat;
            }

            inline bool TankThreatHoldLine(float tankThreat, float selfThreat, float holdPct = 100.0f)
            {
                return tankThreat > 0.0f && selfThreat * 100.0f >= tankThreat * holdPct;
            }

            inline bool TankThreatResumeLine(float tankThreat, float selfThreat, float resumePct = 100.0f)
            {
                return tankThreat > 0.0f && selfThreat * 100.0f < tankThreat * resumePct;
            }

            // Reserve ten percent more room for a damage area, including its
            // remaining-HP release.
            inline double AreaThreatWithMargin(double threat)
            {
                return threat + threat / 10.0;
            }

            struct OpeningInput
            {
                bool hasPullTarget = false;
                bool pullPending = false;      // PullStrategy::IsPullPendingToStart()
                bool pullStarted = false;      // pull action fired, pending cleared
                bool tankEngaged = false;      // tank already has a victim / in combat
                bool tankFull = false;         // opening pre-heal only on a healthy tank
                bool usedThisPhase = false;    // one pre-cast per pull phase
                bool casting = false;
                bool gcd = false;
                bool inHealRange = false;
                bool patientMoving = false;    // pending phase: wait until the tank stops
            };

            // Direct-heal opening pre-cast: the tank is still at (near) full HP and
            // the pull is pending/started/engaged. Never wait for an HP deficit or
            // the 3-second damage-rate window here.
            inline bool OpeningPrecastAllowed(OpeningInput const& in)
            {
                if (!in.hasPullTarget || !in.tankFull || in.usedThisPhase
                    || in.casting || in.gcd || !in.inHealRange)
                    return false;
                if (in.pullStarted || in.tankEngaged)
                    return true;
                if (in.pullPending)
                    return !in.patientMoving;
                return false;
            }

            struct OpeningCancelInput
            {
                bool opening = false;          // only FSM opening pre-casts
                bool emergency = false;        // emergency heals are never cancelled
                bool imminentDamage = false;   // known swing/cast lands before this heal
                uint32_t remainingMs = 0;      // Spell::GetCastedTime(), i.e. m_timer
                uint32_t cancelWindowMs = 0;
                float targetHpPct = 100.0f;
                float cancelHpPct = 98.0f;
                uint64_t damageSinceStart = 0; // monotonic Player::damageTakenTotal delta
            };

            // Cancel an opening pre-cast near landing only when the target took no
            // damage at all since the cast started. A damage counter cannot be
            // erased by a heal, so "掉血后被奶回满" still counts as damage.
            inline bool ShouldCancelOpeningCast(OpeningCancelInput const& in)
            {
                if (!in.opening || in.emergency || in.imminentDamage)
                    return false;
                if (in.damageSinceStart > 0)
                    return false;
                if (in.remainingMs == 0 || in.remainingMs > in.cancelWindowMs)
                    return false;
                return in.targetHpPct >= in.cancelHpPct;
            }

            struct DirectHealCancelInput
            {
                bool singleTargetDirect = false;
                bool imminentDamage = false;
                uint32_t remainingMs = 0;
                uint32_t cancelWindowMs = 500;
                float targetHpPct = 100.0f;
                float currentDeficit = 0.0f;
                float expectedHeal = 0.0f;
                float minEffectiveFraction = 0.5f;
            };

            inline bool ShouldCancelDirectHeal(DirectHealCancelInput const& in)
            {
                return in.singleTargetDirect && !in.imminentDamage
                    && in.remainingMs > 0 && in.remainingMs <= in.cancelWindowMs
                    && in.expectedHeal > 0.0f
                    && in.currentDeficit < in.expectedHeal * in.minEffectiveFraction;
            }

            // Heal rate is computed from a monotonic damage counter, never from a
            // net HP delta. Healing therefore cannot zero out recent damage.
            inline float RateFromDamageDelta(uint64_t damageDelta, uint32_t spanMs)
            {
                if (!spanMs)
                    return 0.0f;
                return float(damageDelta) * 1000.0f / float(spanMs);
            }

            // Seed explosion threat budget. The tank must stay ahead of
            // "my current threat + every explosion this target can receive".
            // ratio is a safety factor on the TANK's threat (0.95 means the
            // predicted value may use at most 95% of the tank's threat).
            inline bool SeedThreatBudgetOk(float myThreat, float tankThreat, float damage,
                float threatMul, float threatModifier, float critMultiplier,
                int explosions, float ratio)
            {
                if (tankThreat <= 0.0f || explosions <= 0)
                    return false;
                float const predicted = myThreat
                    + damage * threatMul * threatModifier * critMultiplier * float(explosions);
                return predicted <= tankThreat * ratio;
            }

            // 3D distance test used for the seed blast: the center is the seed TARGET,
            // never the caster. Keeping this tiny helper pure makes the "center" rule
            // directly testable offline.
            inline bool WithinRadius(float dx, float dy, float dz, float radius)
            {
                return dx * dx + dy * dy + dz * dz <= radius * radius;
            }

            // A demonic-sacrifice buff is a deliberate no-pet state. Summoning a
            // replacement would dispel it, so the pet entry point must stand down.
            inline bool ShouldSummonPet(bool petPresent, bool sacrificeActive)
            {
                return !petPresent && !sacrificeActive;
            }
        }
    }
}
