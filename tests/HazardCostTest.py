#!/usr/bin/env python3
"""Generic hazard cost evaluator: actual-path sampling, expected/upper damage, budgeted candidate selection; world APIs are doubles."""
import argparse, json, subprocess, tempfile
from pathlib import Path

ap = argparse.ArgumentParser(description=__doc__)
ap.add_argument('--output-dir', type=Path)
args = ap.parse_args()
root = Path(__file__).resolve().parents[1]
out = args.output_dir or Path(tempfile.mkdtemp(prefix='hazard-cost-'))
out.mkdir(parents=True, exist_ok=True)
code = r'''
#include "playerbot/HazardCost.h"
#include "playerbot/HazardDamageRule.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
using namespace hazardcost;

static bool close(float a, float b, float eps = 1.0e-3f)
{
    return std::fabs(a - b) <= eps;
}

int main()
{
    unsigned checks = 0;
    auto check = [&](bool ok)
    {
        ++checks;
        if (!ok) std::fprintf(stderr, "check %u failed\n", checks);
        assert(ok);
    };

    std::vector<DamageRule> rules{
        {30129, Effect::Periodic, 2476.0f, 3.0f, 0.8f, 0.0f, true, true},
        {42630, Effect::Instant, 5000.0f, 0.0f, 2.0f, 0.0f, true, true},
    };
    Path direct{{-10, 0, 91}, {10, 0, 91}};
    Path detour{{-10, 0, 91}, {-10, 20, 91}, {10, 20, 91}, {10, 0, 91}};
    std::vector<HazardView> fire{{30129, 1, 0, 0, 91, 5, false, 0, 1.0e9f}};

    Result r = EvaluatePath(direct, 7.0f, 0.0f, fire, rules);
    check(r.legal());
    check(r.exposures.size() == 1);
    check(r.exposures[0].hits == 1);
    check(close(r.expectedDamage, 2476.0f));
    check(r.upperDamage >= r.expectedDamage);
    check(close(r.exposures[0].timeInside, 1.4286f, 0.01f));

    Result d = EvaluatePath(detour, 7.0f, 0.0f, fire, rules);
    check(close(d.expectedDamage, 0.0f));

    std::vector<Candidate> candidates{{direct, 7.0f}, {detour, 7.0f}};
    Selection best = ChooseBest(candidates, fire, rules);
    check(best.found);
    check(best.index == 1);
    check(best.complete);

    Path bad{{-10, 0, 91}, {0, 0, 91}};
    Result b = EvaluatePath(bad, 7.0f, 0.0f, fire, rules);
    check(!b.endpointSafe);
    check(!b.legal());

    std::vector<HazardView> bomb{{42630, 2, 0, 0, 91, 5, false, 0, 1.0e9f}};
    Result before = EvaluatePath(direct, 7.0f, -3.0f, bomb, rules);
    check(close(before.expectedDamage, 0.0f));
    Result at = EvaluatePath(direct, 7.0f, 0.0f, bomb, rules);
    check(close(at.expectedDamage, 5000.0f));

    std::vector<HazardView> hard{{30129, 3, 0, 0, 91, 5, true, 0, 1.0e9f}};
    Result h = EvaluatePath(direct, 7.0f, 0.0f, hard, rules);
    check(h.hardConflict);
    check(!h.legal());

    std::vector<HazardView> unknown{{99999, 4, 0, 0, 91, 5, false, 0, 1.0e9f}};
    Result u = EvaluatePath(direct, 7.0f, 0.0f, unknown, rules);
    check(u.unknown);
    check(!u.legal());

    std::vector<HazardView> overlap{
        {30129, 5, 0, 0, 91, 5, false, 0, 1.0e9f},
        {30129, 6, 0, 0, 91, 5, false, 0, 1.0e9f}};
    Result o = EvaluatePath(direct, 7.0f, 0.0f, overlap, rules);
    check(close(o.expectedDamage, 4952.0f));

    Path back{{-10, 0, 91}, {10, 0, 91}, {-10, 0, 91}};
    Result re = EvaluatePath(back, 7.0f, 0.0f, fire, rules);
    check(re.exposures[0].hits == 2);
    check(close(re.expectedDamage, 4952.0f));

    std::vector<Candidate> many{{direct, 7.0f}, {detour, 7.0f}, {direct, 7.0f}};
    Selection budget = ChooseBest(many, fire, rules, Inside{}, Options{}, 2);
    check(budget.found);
    check(!budget.complete);
    check(budget.evaluated == 2);

    Path shortPath{{-10, 0, 91}, {-6, 0, 91}};
    Path longPath{{-10, 0, 91}, {-10, 10, 91}};
    std::vector<Candidate> ties{{longPath, 7.0f}, {shortPath, 7.0f}};
    Selection tie = ChooseBest(ties, std::vector<HazardView>{}, rules);
    check(tie.found);
    check(tie.index == 1);

    Options safe;
    safe.safety = 1.2f;
    Result s = EvaluatePath(direct, 7.0f, 0.0f, fire, rules, Inside{}, safe);
    check(close(s.expectedDamage, 2476.0f * 1.2f, 0.01f));

    DamageRule unknownPhase{30129, Effect::Periodic, 2476.0f, 3.0f, 0.8f, 0.0f, true, false};
    std::vector<DamageRule> phaseRules{unknownPhase};
    Result p = EvaluatePath(Path{{0, 0, 91}, {1, 0, 91}}, 7.0f, 0.0f, fire, phaseRules);
    check(p.expectedDamage > 0.0f);
    check(p.upperDamage >= p.expectedDamage);

    // SpellData (DB/DBC-shaped) -> DamageRule builder used by the SpellEntry adapter.
    hazardcost::spell::SpellData periodic;
    periodic.id = 30129;
    periodic.effect[0] = hazardcost::spell::EffectApplyAura;
    periodic.auraName[0] = hazardcost::spell::AuraPeriodicDamage;
    periodic.basePoints[0] = 1000;
    periodic.dieSides[0] = 100;
    periodic.realPointsPerLevel[0] = 0.5f;
    periodic.amplitude[0] = 3000;
    periodic.durationMs = 12000;
    auto built = hazardcost::spell::BuildRule(periodic, 30129, 70.0f);
    check(built.effectIndex == 0);
    check(built.rule.known);
    check(close(built.rule.perHit, 1085.0f));
    check(close(built.rule.interval, 3.0f));
    check(close(built.rule.lingering, 12.0f));
    check(built.rule.firstDelay >= built.rule.interval - 1.0e-3f);

    hazardcost::spell::SpellData directSpell;
    directSpell.id = 30210;
    directSpell.effect[0] = hazardcost::spell::EffectSchoolDamage;
    directSpell.basePoints[0] = 500;
    auto directBuilt = hazardcost::spell::BuildRule(directSpell, 30210, 70.0f);
    check(directBuilt.rule.effect == hazardcost::Effect::Instant);
    check(close(directBuilt.rule.perHit, 500.0f));

    hazardcost::spell::SpellData triggerSpell;
    triggerSpell.id = 30129;
    triggerSpell.effect[0] = hazardcost::spell::EffectApplyAura;
    triggerSpell.auraName[0] = hazardcost::spell::AuraPeriodicTriggerSpell;
    triggerSpell.triggerSpell[0] = 12345;
    auto triggerBuilt = hazardcost::spell::BuildRule(triggerSpell, 30129, 70.0f);
    check(triggerBuilt.triggerSpell == 12345);
    check(!triggerBuilt.rule.known);

    // A known=false rule is unknown, not zero damage.
    DamageRule unknownKnown{30129, Effect::Periodic, 2476.0f, 3.0f, 0.8f, 0.0f, false, true};
    std::vector<DamageRule> unknownKnownRules{unknownKnown};
    Result uk = EvaluatePath(direct, 7.0f, 0.0f, fire, unknownKnownRules);
    check(uk.unknown);
    check(!uk.legal());

    // CrossFree: a no-damage telegraph may be crossed, but still cannot be the endpoint.
    DamageRule freeRule{30129, Effect::Periodic, 0.0f, 3.0f, 0.8f, 0.0f, true, true};
    std::vector<DamageRule> freeRules{freeRule};
    Result fr = EvaluatePath(direct, 7.0f, 0.0f, fire, freeRules);
    check(fr.legal());
    check(close(fr.expectedDamage, 0.0f));
    Result fb = EvaluatePath(bad, 7.0f, 0.0f, fire, freeRules);
    check(!fb.endpointSafe);
    check(!fb.legal());

    std::printf("PASS %u generic hazard cost checks; path sampling is 0.5 yard; world APIs are doubles\n", checks);
}
'''
cpp = out / 'hazard_cost.cpp'
cpp.write_text(code)
binary = out / 'hazard_cost'
build = subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                        '-fno-omit-frame-pointer', '-no-pie', '-I', str(root),
                        str(cpp), '-o', str(binary)], capture_output=True, text=True)
if build.returncode:
    raise RuntimeError(build.stderr)
run = subprocess.run([str(binary)], capture_output=True, text=True)
(out / 'REGRESSION.json').write_text(json.dumps(
    dict(returncode=run.returncode, output=run.stdout + run.stderr, scope=__doc__), indent=2))
assert not run.returncode, run.stdout + run.stderr
print(run.stdout, end='')
