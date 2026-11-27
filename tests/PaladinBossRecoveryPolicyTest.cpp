#include "playerbot/PaladinBossRecoveryPolicy.h"
#include <cassert>
#include <iostream>
#include <initializer_list>

using namespace ai::paladinrecovery;

int main()
{
    unsigned checks = 0;
    auto check = [&](bool value) { assert(value); ++checks; };
    Input in;
    check(ObserveCleanse(true, true, 0) == CleanseStep::Wait); // accepted does not prove purge
    check(ObserveCleanse(true, false, 0) == CleanseStep::Purged);
    check(ObserveCleanse(true, true, 1499) == CleanseStep::Wait);
    check(ObserveCleanse(true, true, 1500) == CleanseStep::Failed);
    check(ObserveCleanse(false, false, 0) == CleanseStep::Failed); // death/reset is not a purge
    check(Decide(Phase::AwaitShield, in) == Step::Wait);
    check(ConsumesTick(Phase::AwaitShield, Decide(Phase::AwaitShield, in)));
    in.phaseMs = 500;
    check(Decide(Phase::AwaitShield, in) == Step::Cancel);
    in.shield = true;
    check(Observe(Phase::AwaitShield, in) == Phase::AwaitTaunt);
    in.gcd = true;
    check(Decide(Phase::AwaitTaunt, in) == Step::Wait);
    check(ConsumesTick(Phase::AwaitTaunt, Decide(Phase::AwaitTaunt, in))); // reserve the next GCD for RD
    in.gcd = false;
    check(Decide(Phase::AwaitTaunt, in) == Step::Cancel); // no usable taunt
    in.canTaunt = true;
    check(Decide(Phase::AwaitTaunt, in) == Step::CastTaunt);
    check(ConsumesTick(Phase::AwaitTaunt, Decide(Phase::AwaitTaunt, in)));
    in.phaseMs = 0;
    check(Decide(Phase::AwaitTauntLanded, in) == Step::Wait); // accepted is not landed
    check(ConsumesTick(Phase::AwaitTauntLanded, Decide(Phase::AwaitTauntLanded, in)));
    check(Observe(Phase::AwaitTauntLanded, in) == Phase::AwaitTauntLanded);
    in.phaseMs = 700;
    check(Decide(Phase::AwaitTauntLanded, in) == Step::Cancel);
    in.phaseMs = 0;
    in.taunt = true;
    in.tauntRemainingMs = 3000;
    check(Observe(Phase::AwaitTauntLanded, in) == Phase::HoldTaunt);
    check(Decide(Phase::AwaitTauntLanded, in) == Step::Cancel);
    check(Decide(Phase::HoldTaunt, in) == Step::Cancel);
    check(ConsumesTick(Phase::HoldTaunt, Decide(Phase::HoldTaunt, in))); // cancel before the next threat action
    in.tauntRemainingMs = 501;
    check(Decide(Phase::HoldTaunt, in) == Step::Cancel);
    check(ConsumesTick(Phase::HoldTaunt, Decide(Phase::HoldTaunt, in)));
    in.tauntRemainingMs = 500;
    check(Decide(Phase::HoldTaunt, in) == Step::Cancel);
    check(ConsumesTick(Phase::HoldTaunt, Decide(Phase::HoldTaunt, in))); // cancellation still precedes rotation
    in.tauntRemainingMs = 3000;
    in.taunt = false;
    check(Decide(Phase::HoldTaunt, in) == Step::Cancel); // early dispel / missing aura
    check(ConsumesTick(Phase::HoldTaunt, Decide(Phase::HoldTaunt, in)));
    in.taunt = true;
    in.valid = false;
    for (Phase phase : {Phase::AwaitShield, Phase::AwaitTaunt, Phase::AwaitTauntLanded, Phase::HoldTaunt, Phase::Observe})
    {
        check(Decide(phase, in) == Step::Cancel); // death, despawn, combat/map loss
        check(ConsumesTick(phase, Decide(phase, in)));
    }
    in.valid = true;
    in.reset = true;
    check(Decide(Phase::HoldTaunt, in) == Step::Cancel);
    in.reset = false;
    in.elapsedMs = 8000;
    check(Decide(Phase::HoldTaunt, in) == Step::Cancel);
    in.elapsedMs = 0;
    in.shield = false;
    check(Decide(Phase::AwaitTaunt, in) == Step::Cancel);
    check(Decide(Phase::HoldTaunt, in) == Step::Cancel);
    in.shield = true;
    in.elapsedMs = 3000;
    check(Decide(Phase::AwaitTaunt, in) == Step::Cancel);
    in.elapsedMs = 0;
    in.phaseMs = 0;
    check(Decide(Phase::Observe, in) == Step::Cancel); // cancellation not confirmed
    in.shield = false;
    check(Decide(Phase::Observe, in) == Step::Wait);
    check(!ConsumesTick(Phase::Observe, Decide(Phase::Observe, in))); // rebuild threat during observation too
    in.phaseMs = 1500;
    check(Decide(Phase::Observe, in) == Step::Wait); // keep monitoring through the full native taunt
    check(!ConsumesTick(Phase::Observe, Decide(Phase::Observe, in)));
    in.recovered = true;
    check(Decide(Phase::Observe, in) == Step::Wait); // forced taunt still active is not lasting recovery
    in.taunt = false;
    check(Decide(Phase::Observe, in) == Step::Recovered);
    check(ConsumesTick(Phase::Observe, Decide(Phase::Observe, in)));
    in.recovered = false;
    in.phaseMs = 1000;
    check(Decide(Phase::Observe, in) == Step::Failed); // no forced threat/victim repair
    check(ConsumesTick(Phase::Observe, Decide(Phase::Observe, in)));
    in.tauntRemainingMs = 0;
    in.shield = true;
    check(Decide(Phase::HoldTaunt, in) == Step::Cancel); // never wait through taunt expiry
    std::cout << "PaladinBossRecoveryPolicy: " << checks << " checks passed\n";
}
