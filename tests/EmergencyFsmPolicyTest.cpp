#include "playerbot/strategy/EmergencyFsmPolicy.h"
#include <cassert>
#include <iostream>
#include <set>

using namespace ai::dpsfsm::policy;

static bool Has(EmergencyPlan const& plan, EmergencySkill skill)
{
    for (std::size_t i = 0; i < plan.count; ++i)
        if (plan.skills[i] == skill) return true;
    return false;
}

int main()
{
    EmergencyInput in;
    in.inCombat = true;
    in.role = EmergencyClass::Mage;
    // [2026-12-11 站长口径] 冰环不消仇恨：法师的紧急规划里没有 FrostNova。
    assert(PlanEmergency(in).count == 0);
    in.role = EmergencyClass::Rogue;
    in.meleePressure = true;
    assert(Has(PlanEmergency(in), EmergencySkill::Evasion)); // Same full-HP rule.
    in.evasionActive = true;
    assert(!Has(PlanEmergency(in), EmergencySkill::Evasion));

    // A healthy caster rescues a teammate. Neither self damage nor self aggro
    // is required, and interrupt control precedes optional threat relief.
    in = EmergencyInput{};
    in.inCombat = true;
    in.partyMeleeDanger = in.fearSafe = in.coilTarget = in.coilRescue = true;
    in.role = EmergencyClass::Priest;
    assert(Has(PlanEmergency(in), EmergencySkill::PsychicScream));
    in.role = EmergencyClass::Warrior;
    assert(Has(PlanEmergency(in), EmergencySkill::IntimidatingShout));
    in.role = EmergencyClass::Warlock;
    assert(Has(PlanEmergency(in), EmergencySkill::DeathCoil));
    assert(Has(PlanEmergency(in), EmergencySkill::HowlOfTerror));
    in.partyMeleeDanger = false;
    in.fearInterrupt = in.coilInterrupt = in.threatHigh = true;
    assert(PlanEmergency(in).skills[0] == EmergencySkill::DeathCoil);
    in.role = EmergencyClass::Priest;
    in.threatRising = true;
    assert(PlanEmergency(in).skills[0] == EmergencySkill::PsychicScream);
    in.role = EmergencyClass::Warrior;
    in.disarmTarget = true;
    assert(PlanEmergency(in).skills[0] == EmergencySkill::IntimidatingShout);
    in.fearSafe = false;
    assert(!Has(PlanEmergency(in), EmergencySkill::IntimidatingShout));
    assert(Has(PlanEmergency(in), EmergencySkill::Disarm));
    in.role = EmergencyClass::Priest;
    in.lowHealth = true;
    assert(Has(PlanEmergency(in), EmergencySkill::DesperatePrayer));

    // [2026-12-11 站长口径] 法师：冰箱保命 + 隐身消仇恨；盗贼：只用消失（无佯攻）。
    in = EmergencyInput{};
    in.inCombat = true;
    in.role = EmergencyClass::Mage;
    in.threatHigh = true;
    assert(Has(PlanEmergency(in), EmergencySkill::Invisibility));
    in.threatHigh = false;
    in.lowHealth = true;
    assert(Has(PlanEmergency(in), EmergencySkill::IceBlock));
    in = EmergencyInput{};
    in.inCombat = true;
    in.role = EmergencyClass::Rogue;
    in.threatRising = true;
    in.vanishAllowed = true;
    assert(Has(PlanEmergency(in), EmergencySkill::Vanish));
    assert(!Has(PlanEmergency(in), EmergencySkill::Blind));

    // Exhaust all combinations of the planner's independent safety signals:
    // every class plan stays bounded, unique, and empty outside combat.
    unsigned plans = 0;
    for (EmergencyClass role : { EmergencyClass::Other, EmergencyClass::Mage, EmergencyClass::Warrior,
        EmergencyClass::Priest, EmergencyClass::Warlock, EmergencyClass::Hunter, EmergencyClass::Rogue })
        for (unsigned mask = 0; mask < (1u << 18); ++mask)
        {
            in = EmergencyInput{};
            in.role = role;
            bool* flags[] = { &in.inCombat, &in.lowHealth, &in.criticalHealth, &in.evasionActive,
                &in.underAttack, &in.meleePressure, &in.vanishAllowed, &in.blindSafe,
                &in.threatRising, &in.threatHigh, &in.predictiveShatter,
                &in.disarmTarget, &in.fearSafe, &in.coilTarget, &in.partyMeleeDanger,
                &in.fearInterrupt, &in.coilInterrupt, &in.coilRescue };
            for (unsigned bit = 0; bit < 18; ++bit) *flags[bit] = (mask & (1u << bit)) != 0;
            auto const plan = PlanEmergency(in);
            assert(plan.count <= 6);
            std::set<EmergencySkill> unique(plan.skills, plan.skills + plan.count);
            assert(unique.size() == plan.count);
            assert(in.inCombat || plan.count == 0);
            ++plans;
        }

    RescueInput rescue;
    rescue.differentTarget = rescue.interruptible = rescue.replacementReady = true;
    rescue.patientHpPct = 10;
    rescue.currentTargetHpPct = 80;
    rescue.remainingMs = 2000;
    rescue.replacementMs = 0; // Ready instant rescues the lower-health patient.
    assert(ShouldRescueOther(rescue));
    rescue.replacementMs = 1500;
    assert(ShouldRescueOther(rescue));
    rescue.replacementMs = 1850; // Equal arrival time does not justify losing a useful cast.
    assert(!ShouldRescueOther(rescue));
    rescue.replacementMs = 1500;
    rescue.remainingMs = 200; // Finish an almost-landed useful heal.
    assert(!ShouldRescueOther(rescue));
    rescue.remainingMs = 2000;
    rescue.patientHpPct = 35; // The emergency threshold is strict.
    assert(!ShouldRescueOther(rescue));
    rescue.patientHpPct = 10;
    rescue.currentTargetHpPct = 9; // Do not abandon the lower-health patient.
    assert(!ShouldRescueOther(rescue));
    rescue.currentTargetHpPct = 80;
    rescue.gcdRemainingMs = 400; // A delayed replacement cannot arrive first.
    assert(!ShouldRescueOther(rescue));
    rescue.gcdRemainingMs = 0;
    rescue.replacementReady = false;
    assert(!ShouldRescueOther(rescue));
    rescue.replacementReady = true;
    rescue.differentTarget = false;
    assert(!ShouldRescueOther(rescue));
    rescue.differentTarget = true;
    rescue.interruptible = false;
    assert(!ShouldRescueOther(rescue));
    std::cout << "Emergency policy: " << plans << " plans and current-health rescue boundaries passed\n";
}
