#pragma once

#include <cstddef>

namespace ai { namespace dpsfsm { namespace policy
{
    enum class EmergencyClass { Other, Mage, Warrior, Priest, Warlock, Hunter, Rogue };
    enum class EmergencySkill { FrostNova, Disarm, IntimidatingShout, DesperatePrayer,
        PsychicScream, DeathCoil, HowlOfTerror, Evasion, Vanish, Blind, Feint, Fade, Soulshatter, FeignDeath };

    struct EmergencyInput
    {
        EmergencyClass role = EmergencyClass::Other;
        bool inCombat = false;
        bool lowHealth = false;
        bool criticalHealth = false;
        bool evasionActive = false;
        bool underAttack = false;
        bool meleePressure = false;
        bool vanishAllowed = false;
        bool blindSafe = false;
        bool threatRising = false;
        bool threatHigh = false;
        bool predictiveShatter = false;
        bool novaPressure = false;
        bool disarmTarget = false;
        bool fearSafe = false;
        bool coilTarget = false;
        bool partyMeleeDanger = false;
        bool fearInterrupt = false;
        bool coilInterrupt = false;
        bool coilRescue = false;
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
                if (in.novaPressure) plan.Add(EmergencySkill::FrostNova);
                break;
            case EmergencyClass::Warrior:
                if (in.fearInterrupt && in.fearSafe) plan.Add(EmergencySkill::IntimidatingShout);
                if (in.disarmTarget) plan.Add(EmergencySkill::Disarm);
                if (!in.fearInterrupt && ((in.lowHealth && in.meleePressure) || in.partyMeleeDanger)
                    && in.fearSafe) plan.Add(EmergencySkill::IntimidatingShout);
                break;
            case EmergencyClass::Priest:
                if (in.fearInterrupt && in.fearSafe) plan.Add(EmergencySkill::PsychicScream);
                if (in.lowHealth) plan.Add(EmergencySkill::DesperatePrayer);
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
                break;
            case EmergencyClass::Rogue:
                if (in.meleePressure && !in.evasionActive) plan.Add(EmergencySkill::Evasion);
                if (in.lowHealth && in.underAttack)
                {
                    if (!in.evasionActive || in.criticalHealth)
                    {
                        if (in.vanishAllowed) plan.Add(EmergencySkill::Vanish);
                        if (in.blindSafe) plan.Add(EmergencySkill::Blind);
                    }
                }
                if (in.threatRising) plan.Add(EmergencySkill::Feint);
                break;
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
        float patientTtdMs = 1.0e9f;
        float currentTargetTtdMs = 1.0e9f;
        unsigned remainingMs = 0;
        unsigned replacementMs = 0;
        unsigned gcdRemainingMs = 0;
    };

    // Switch only when the current cast cannot land before the other patient
    // dies, and an available replacement can. Retain a more endangered patient.
    inline bool ShouldRescueOther(RescueInput const& in)
    {
        unsigned const arrival = in.gcdRemainingMs + in.replacementMs + 150;
        return in.differentTarget && in.interruptible && in.replacementReady
            && in.remainingMs > 250 && in.patientHpPct < in.emergencyHpPct
            && in.patientTtdMs <= float(in.remainingMs + in.replacementMs + 150)
            && in.patientTtdMs > float(arrival)
            && in.currentTargetTtdMs > in.patientTtdMs;
    }
}}}
