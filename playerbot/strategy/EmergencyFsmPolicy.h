#pragma once

#include <cstddef>

namespace ai { namespace dpsfsm { namespace policy
{
    enum class EmergencyClass { Other, Priest, Warlock, Hunter, Rogue };
    enum class EmergencySkill { Evasion, Vanish, Blind, Feint, Fade, Soulshatter, FeignDeath };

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
    };

    struct EmergencyPlan
    {
        EmergencySkill skills[4] = {};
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
            case EmergencyClass::Priest:
                if (in.threatRising) plan.Add(EmergencySkill::Fade);
                break;
            case EmergencyClass::Warlock:
                if (in.threatHigh || in.predictiveShatter) plan.Add(EmergencySkill::Soulshatter);
                break;
            case EmergencyClass::Hunter:
                if (in.threatHigh) plan.Add(EmergencySkill::FeignDeath);
                break;
            case EmergencyClass::Rogue:
                if (in.lowHealth && in.underAttack)
                {
                    if (in.meleePressure && !in.evasionActive) plan.Add(EmergencySkill::Evasion);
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
}}}
