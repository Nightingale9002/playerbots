#pragma once

#include <cstddef>

class Player;

namespace ai { namespace dpsfsm { namespace policy
{
    enum class EmergencyClass { Other, Mage, Warrior, Priest, Warlock, Hunter, Rogue, Paladin };
    // [2026-12-11 站长口径] 法师：冰箱（保命）+ 隐身（消仇恨）；盗贼只用消失；
    //   佯攻（Feint）与德鲁伊畏缩（Cower）不适用，故不再保留 Feint；
    //   冰环不消仇恨，已从紧急规划里取消（只作为普通技能留在法师循环里）。
    enum class EmergencySkill { Disarm, IntimidatingShout, DesperatePrayer,
        PsychicScream, DeathCoil, HowlOfTerror, Evasion, Vanish, Blind, Fade, Soulshatter, FeignDeath,
        IceBlock, Invisibility, ColdSnap, Readiness, Preparation, HammerOfJustice };

    struct Pressure
    {
        static constexpr unsigned horizon = 1200;
        unsigned hitMs = horizon + 1;
        unsigned healMs = horizon + 1;
        unsigned long long damage = 0;
        bool meleeOnly = true;
        struct Swing
        {
            unsigned at = horizon + 1;
            unsigned period = 0;
            unsigned amount = 0;
        };

        // Attack timers run during charge. A simultaneous main hand wins,
        // then the core staggers the opposite hand by ATTACK_DISPLAY_DELAY.
        void AddSwings(Swing main, Swing off, unsigned stagger)
        {
            while (main.at <= horizon || off.at <= horizon)
            {
                bool const first = main.at <= off.at;
                Swing& next = first ? main : off;
                Swing& other = first ? off : main;
                if (next.at < hitMs) hitMs = next.at;
                damage += next.amount;
                if (other.at < next.at + stagger) other.at = next.at + stagger;
                next.at = next.period && next.period <= horizon - next.at ? next.at + next.period : horizon + 1;
            }
        }
        bool focused = false;

        bool Imminent() const { return hitMs <= horizon; }
        bool HealFirst() const { return healMs <= horizon && (!Imminent() || healMs + 150 < hitMs); }
        bool NeedsImmunity(bool low, bool critical, unsigned health, unsigned criticalHp) const
        {
            if (!Imminent()) return false;
            if (damage >= health || critical) return true;
            // Spell coefficients are incomplete. Keep the existing low-health
            // rule for casts and periodic effects; quantify ordinary swings.
            return low && !HealFirst() && (!meleeOnly || health - damage <= criticalHp);
        }
    };

    bool NeedsIceBlock(Player* bot);
    bool SafeToLeaveBlock(Player* bot);
    bool WaitForHeal(Player* bot);

    struct EmergencyInput
    {
        EmergencyClass role = EmergencyClass::Other;
        bool inCombat = false;
        bool lowHealth = false;
        bool criticalHealth = false;
        bool survivalBlock = false;
        bool waitForHeal = false;
        bool evasionActive = false;
        bool underAttack = false;
        bool meleePressure = false;
        bool vanishAllowed = false;
        bool blindSafe = false;
        bool threatRising = false;
        bool threatHigh = false;
        bool predictiveShatter = false;
        bool plannedIceBlock = false;
        bool plannedColdSnap = false;
        bool plannedReadiness = false;
        bool plannedPreparation = false;
        bool disarmTarget = false;
        bool fearSafe = false;
        bool coilTarget = false;
        bool partyMeleeDanger = false;
        bool fearInterrupt = false;
        bool coilInterrupt = false;
        bool coilRescue = false;
        bool stunRescue = false;
    };

    struct EmergencyPlan
    {
        EmergencySkill skills[6] = {};
        std::size_t count = 0;
        void Add(EmergencySkill skill) { skills[count++] = skill; }
    };

    // Eligibility and order belong to the FSM. Availability, targets, costs and
    // cooldowns are checked by the native spell/action executor for each candidate.
    inline EmergencyPlan PlanEmergency(EmergencyInput const& in)
    {
        EmergencyPlan plan;
        if (!in.inCombat) return plan;
        switch (in.role)
        {
            case EmergencyClass::Mage:
                // [2026-12-11 站长口径] 法师用冰箱保命、用隐身消仇恨；冰环不消仇恨。
                if (in.survivalBlock) plan.Add(EmergencySkill::IceBlock);
                if (in.plannedColdSnap) plan.Add(EmergencySkill::ColdSnap);
                if (in.plannedIceBlock && !in.survivalBlock) plan.Add(EmergencySkill::IceBlock);
                if (in.threatHigh) plan.Add(EmergencySkill::Invisibility);
                break;
            case EmergencyClass::Warrior:
                if (in.fearInterrupt && in.fearSafe) plan.Add(EmergencySkill::IntimidatingShout);
                if (in.disarmTarget) plan.Add(EmergencySkill::Disarm);
                if (!in.fearInterrupt && ((in.lowHealth && in.meleePressure) || in.partyMeleeDanger)
                    && in.fearSafe) plan.Add(EmergencySkill::IntimidatingShout);
                break;
            case EmergencyClass::Priest:
                if (in.fearInterrupt && in.fearSafe) plan.Add(EmergencySkill::PsychicScream);
                if (in.lowHealth && !in.waitForHeal) plan.Add(EmergencySkill::DesperatePrayer);
                if (in.threatRising || in.underAttack) plan.Add(EmergencySkill::Fade);
                if (!in.fearInterrupt && ((in.lowHealth && in.meleePressure) || in.partyMeleeDanger)
                    && in.fearSafe) plan.Add(EmergencySkill::PsychicScream);
                break;
            case EmergencyClass::Warlock:
                if (((in.lowHealth && in.underAttack) || in.coilRescue || in.coilInterrupt)
                    && in.coilTarget) plan.Add(EmergencySkill::DeathCoil);
                if (in.fearInterrupt && in.fearSafe) plan.Add(EmergencySkill::HowlOfTerror);
                if (in.threatHigh || in.predictiveShatter) plan.Add(EmergencySkill::Soulshatter);
                if (!in.fearInterrupt && ((in.lowHealth && in.meleePressure) || in.partyMeleeDanger)
                    && in.fearSafe) plan.Add(EmergencySkill::HowlOfTerror);
                break;
            case EmergencyClass::Hunter:
                if (in.threatHigh) plan.Add(EmergencySkill::FeignDeath);
                if (in.plannedReadiness) plan.Add(EmergencySkill::Readiness);
                break;
            case EmergencyClass::Paladin:
                if (in.stunRescue) plan.Add(EmergencySkill::HammerOfJustice);
                break;
            case EmergencyClass::Rogue:
            {
                if (in.meleePressure && !in.evasionActive) plan.Add(EmergencySkill::Evasion);
                bool vanishPlanned = false;
                if (in.lowHealth && in.underAttack && !in.waitForHeal)
                {
                    if (!in.evasionActive || in.criticalHealth)
                    {
                        if (in.vanishAllowed) { plan.Add(EmergencySkill::Vanish); vanishPlanned = true; }
                        if (in.blindSafe) plan.Add(EmergencySkill::Blind);
                    }
                }
                // [2026-12-11 站长口径] 盗贼只用消失消仇恨（佯攻不适用）；
                //   已经为保命排过就不再重复排一次。
                if (in.threatRising && in.vanishAllowed && !vanishPlanned) plan.Add(EmergencySkill::Vanish);
                if (in.plannedPreparation) plan.Add(EmergencySkill::Preparation);
                break;
            }
            default:
                break;
        }
        return plan;
    }

    struct RescueInput
    {
        bool differentTarget = false;
        bool interruptible = false;
        bool replacementReady = false;
        float patientHpPct = 100.0f;
        float emergencyHpPct = 35.0f;
        float currentTargetHpPct = 100.0f;
        unsigned remainingMs = 0;
        unsigned replacementMs = 0;
        unsigned gcdRemainingMs = 0;
        bool higherPriority = false;
    };

    // Rescue a critical patient in a higher triage tier, or with lower health
    // in the same tier, only when the ready replacement arrives sooner.
    inline bool ShouldRescueOther(RescueInput const& in)
    {
        unsigned const arrival = in.gcdRemainingMs + in.replacementMs + 150;
        return in.differentTarget && in.interruptible && in.replacementReady
            && in.remainingMs > 250 && in.patientHpPct < in.emergencyHpPct
            && arrival < in.remainingMs
            && (in.higherPriority || in.currentTargetHpPct > in.patientHpPct);
    }
}}}
