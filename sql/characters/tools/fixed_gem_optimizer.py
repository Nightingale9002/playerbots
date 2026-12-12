"""Optimize only sockets on an already reviewed fixed-gear plan, entirely offline.

The item list is immutable. Native gem colors/conditions and exact socket bonuses
are constraints; role-specific meta effects are an explicit policy, not invented EP.
Item/passive/template-enchant totals have no raid buffs and are not a DPS simulation.
"""
import argparse
from collections import Counter, defaultdict
import hashlib
import json
from pathlib import Path

from fixed_gear_optimizer import load_snapshot, Model, lock_optimum
from fixed_gem_data import GemData


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def fits(item, spell):
    if spell['EquippedItemClass'] != -1:
        if spell['EquippedItemClass'] != item['class']:
            return False
        mask = spell['EquippedItemSubClassMask']
        if mask and not mask & (1 << item['subclass']):
            return False
    mask = spell['EquippedItemInventoryTypeMask']
    return not mask or not spell['Targets'] & 0x10 or bool(mask & (1 << item['InventoryType']))


def template_enchants(gear, data, snapshot, current):
    """Mirror EnchantForWeight's existing static scorer and tie-break, not change it."""
    spells = {s['Id']: s for s in current['tables']['spells']}
    result = {}
    for slot, entry in gear['items'].items():
        item = data.items.get(entry)
        if not item:
            continue
        candidates = []
        for row in current['tables']['enchants']:
            if row['class'] != gear['cls'] or row['slotid'] != int(slot):
                continue
            spell = spells.get(row['spellid'])
            if not spell or spell['SpellLevel'] > 70 or not fits(item, spell):
                continue
            for effect in (1, 2, 3):
                if spell[f'Effect{effect}'] != 53 or spell[f'EffectMiscValue{effect}'] <= 0:
                    continue
                eid = spell[f'EffectMiscValue{effect}']
                # Selection must mirror the runtime scorer's omissions too.
                # Actual selected effects are parsed separately for the base.
                score = data.legacy_weight(eid, gear['cls'], gear['wid'])
                if score:
                    candidates.append((score, -row['spellid'], eid))
        if candidates:
            result[int(slot)] = max(candidates)[2]
    return result


def condition_ok(condition, counts):
    for color, op, other, value in zip(condition['color'], condition['comparator'],
                                       condition['compare_color'], condition['value']):
        if not color:
            continue
        left, right = counts[color - 1], counts[other - 1] if other else value
        if op == 2 and not left < right or op == 3 and not left > right or op == 5 and not left >= right:
            return False
    return True


def score_totals(totals, weights, curves):
    score = 0
    for field, weight in weights.items():
        value = totals.get(field, 0)
        if field in curves:
            cap, after = curves[field]
            score += min(value, cap) * weight + max(0, value - cap) * after
        else:
            score += value * weight
    return score


def socket_policy(gear, base):
    """Apply existing alternative safety caps before spending free gem slots.

    Equipment is locked and already passes its hard survival rules. Once bear
    resilience or defense meets the established alternative, both fields use
    the existing capped weights. Protection's 400 pre-immunity defense weight
    must not keep consuming gems beyond the existing 332 safety threshold;
    reuse protection-paladin's established 10/100 post-threshold weight.
    Defense still has avoidance value: the after-threshold weight is not zero.
    """
    weights, curves = dict(gear.get('weights', {})), dict(gear.get('curves', {}))
    if gear['spec'] == 'bear' and (base.get('defrtng',0) >= 156 or base.get('resirtng',0) >= 102):
        for field in ('defrtng','resirtng'):
            if field in curves:
                weights[field] = curves[field][1]
                curves.pop(field)
    if gear['spec'] == 'protwar' and base.get('defrtng',0) >= 332:
        curves['defrtng'] = (332, .1)
    return weights, curves


def solve_gems(gear, data, snapshot, current, seconds=30):
    name, phase, cls = gear['spec'], gear['phase'], gear['cls']
    base = Counter(gear.get('totals', {}))
    permanents = template_enchants(gear, data, snapshot, current) if gear.get('wid') else {}
    for eid in permanents.values():
        base.update(data.enchant_stats(eid, name))
    weights, curves = socket_policy(gear, base)
    sockets, item_sockets = [], defaultdict(list)
    for slot, entry in sorted(gear['items'].items(), key=lambda row: int(row[0])):
        item = data.items.get(entry)
        if not item:
            continue
        for index in range(3):
            color = item[f'socketColor_{index + 1}']
            if color:
                item_sockets[int(slot)].append(len(sockets))
                sockets.append(dict(slot=int(slot), index=index, color=color, item=entry))
    if not sockets:
        return dict(phase=phase, cls=cls, tab=gear['tab'], spec=name, gems=[], bonus_slots=[],
                    base=dict(base), totals=dict(base), permanents=permanents, changes=0)
    ordinary = [g for g in data.gems.values() if not g['color'] & 1 and data.allowed(g, cls, phase)]
    meta_ids = data.meta_candidates(name)
    metas = [data.gems[i] for i in meta_ids if i in data.gems and data.allowed(data.gems[i], cls, phase)]
    if any(s['color'] & 1 for s in sockets) and not metas:
        raise ValueError(f'No proven role meta available: {name}')
    stats = {g['item']: data.enchant_stats(g['enchant'], name) for g in ordinary + metas}
    # Remove strictly dominated same-color ordinary candidates. Keep capped
    # fields equal: excess rating is a later tie-break, not a positive advantage.
    relevant = set(weights) | set(gear.get('hard_floors', {}))
    def dominates(a, b):
        if a['color'] != b['color'] or a['unique'] or b['unique']:
            return False
        av, bv = stats[a['item']], stats[b['item']]
        if any(av.get(k, 0) != bv.get(k, 0) for k in curves):
            return False
        return (all(av.get(k, 0) >= bv.get(k, 0) for k in relevant)
                and (any(av.get(k, 0) > bv.get(k, 0) for k in relevant) or a['item'] < b['item']))
    ordinary = [g for g in ordinary if not any(dominates(h, g) for h in ordinary)]
    # Meta functionality is lexicographically selected by explicit role policy.
    # Never replace e.g. 3% crit damage with flat intellect due to missing proc EP.
    for meta in metas if any(s['color'] & 1 for s in sockets) else [None]:
        model, variables, totals, counts = Model(), [], defaultdict(dict), [defaultdict(float) for _ in range(4)]
        by_socket, uniques = [], defaultdict(dict)
        for n, socket in enumerate(sockets):
            candidates = [meta] if socket['color'] & 1 else ordinary
            assignment = {}
            for gem in candidates:
                i = model.variable()
                assignment[i] = 1
                variables.append((i, n, gem))
                if gem['unique']:
                    uniques[gem['item']][i] = 1
                for field, value in stats[gem['item']].items():
                    totals[field][i] = value
                for bit in range(4):
                    if gem['color'] & (1 << bit):
                        counts[bit][i] = 1
            model.add(assignment, 1, 1)
            by_socket.append(assignment)
        for row in uniques.values():
            model.add(row, high=1)
        bonuses = {}
        for slot, indices in item_sockets.items():
            bonus = data.items[sockets[indices[0]]['item']]['socketBonus']
            if not bonus:
                continue
            y = model.variable()
            matches = {}
            for n in indices:
                row = {i: 1 for i, sn, g in variables if sn == n and g['color'] & sockets[n]['color']}
                model.add({y: 1, **{i: -v for i, v in row.items()}}, high=0)
                matches.update(row)
            model.add({y: 1, **{i: -v for i, v in matches.items()}}, low=1 - len(indices))
            bonuses[slot] = y
            for field, value in data.enchant_stats(bonus, name).items():
                totals[field][y] = value
        if meta:
            condition = data.conditions[meta['condition']]
            for color, op, other, value in zip(condition['color'], condition['comparator'], condition['compare_color'], condition['value']):
                if not color:
                    continue
                row = Counter(counts[color - 1])
                if other:
                    row.subtract(counts[other - 1])
                    value = 0
                if op == 2:
                    model.add(row, high=value - 1)
                elif op in (3, 5):
                    model.add(row, low=value + (op == 3))
                else:
                    raise ValueError(f'Unimplemented native condition comparator: {op}')
        objective, overflow = {}, {}
        for field in relevant:
            row, weight = totals.get(field, {}), weights.get(field, 0)
            for i, amount in row.items():
                objective[i] = objective.get(i, 0) + weight * amount
            if field in curves and weight:
                cap, after = curves[field]
                excess = model.variable(upper=100000)
                model.add({excess: 1, **{i: -v for i, v in row.items()}}, low=base.get(field, 0) - cap)
                objective[excess] = after - weight
                if after == 0:
                    overflow[excess] = -1
        for field, floor in gear.get('hard_floors', {}).items():
            model.add(totals.get(field, {}), low=floor - base.get(field, 0))
        # Gem values/rating thresholds are integral. Integer micro-EP avoids
        # imposing a fragile floating near-equality before later tie-breaks.
        objective = {i: round(v * 1000000) for i, v in objective.items()}
        model.objective = [objective.get(i, 0) for i in range(len(model.upper))]
        result = model.solve(seconds, gap=0)
        if result.status == 2:
            continue  # Explicit next role-meta only if supporting colors impossible.
        if result.status != 0:
            raise RuntimeError(f'{phase}/{name}: gem optimum not proved: {result.message}')
        optimum = round(sum(v * result.x[i] for i, v in objective.items()))
        model.add(objective, optimum, optimum)
        if overflow:
            result, _ = lock_optimum(model, overflow, seconds, 'minimum zero-return overflow', integral=True)
        # Deterministic tie-break, with no change to EP or the selected meta.
        rank = {g['item']: n for n, g in enumerate(sorted(ordinary + ([meta] if meta else []), key=lambda g: g['item']))}
        tie = {i: -rank[g['item']] * (len(sockets) - sn) for i, sn, g in variables}
        result, _ = lock_optimum(model, tie, seconds, 'stable gem plan', integral=True)
        chosen = [dict(sockets[n], gem=g['item'], enchant=g['enchant'], gem_color=g['color'])
                  for i, n, g in variables if result.x[i] > .5]
        final = Counter(base)
        for row in chosen:
            final.update(stats[row['gem']])
        matched = [slot for slot, y in bonuses.items() if result.x[y] > .5]
        for slot in matched:
            final.update(data.enchant_stats(data.items[int(gear['items'][str(slot)])]['socketBonus'], name))
        output = dict(phase=phase, cls=cls, tab=gear['tab'], spec=name, gems=chosen,
                      bonus_slots=matched, base=dict(base), totals=dict(final), permanents=permanents,
                      base_ep=score_totals(base, weights, curves), final_ep=score_totals(final, weights, curves),
                      meta_policy=meta['item'] if meta else None, solver_status=int(result.status),
                      variables=len(model.upper), candidates=len(ordinary), weights=weights, curves=curves)
        validate(output, gear, data)
        return output
    raise ValueError(f'{phase}/{name}: role meta colors not feasible')


def validate(plan, gear, data):
    counts, uniques = [0] * 4, Counter()
    sockets, matched = {}, defaultdict(list)
    totals = Counter(plan['base'])
    for row in plan['gems']:
        key = row['slot'], row['index']
        assert key not in sockets
        sockets[key] = row
        gem = data.gems[row['gem']]
        assert data.allowed(gem, plan['cls'], plan['phase'])
        item = data.items[row['item']]
        assert row['item'] == gear['items'][str(row['slot'])]
        assert row['color'] == item[f'socketColor_{row["index"] + 1}']
        assert row['gem_color'] == gem['color']
        assert bool(item[f'socketColor_{row["index"] + 1}'] & 1) == bool(gem['color'] & 1)
        assert gem['enchant'] == row['enchant']
        for bit in range(4):
            counts[bit] += bool(gem['color'] & (1 << bit))
        if gem['unique']:
            uniques[gem['item']] += 1
        matched[row['slot']].append(bool(gem['color'] & row['color']))
        totals.update(data.enchant_stats(gem['enchant'], plan['spec']))
    assert max(uniques.values(), default=0) <= 1
    expected = {(int(slot), i) for slot, entry in gear['items'].items() if entry in data.items
                for i in range(3) if data.items[entry][f'socketColor_{i + 1}']}
    assert set(sockets) == expected
    for row in plan['gems']:
        gem = data.gems[row['gem']]
        if gem['condition']:
            assert condition_ok(data.conditions[gem['condition']], counts)
    expected_bonuses = {slot for slot, matches in matched.items() if all(matches)
                        and data.items[gear['items'][str(slot)]]['socketBonus']}
    assert set(plan['bonus_slots']) == expected_bonuses
    for slot in expected_bonuses:
        totals.update(data.enchant_stats(data.items[gear['items'][str(slot)]]['socketBonus'], plan['spec']))
    assert dict(totals) == plan['totals']
    assert all(totals.get(k, 0) + 1e-6 >= v for k, v in gear.get('hard_floors', {}).items())


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--snapshot', type=Path, required=True)
    ap.add_argument('--current', type=Path, required=True)
    ap.add_argument('--gear-plan', type=Path, required=True)
    ap.add_argument('--gear-baseline', type=Path, help='Exact published cloud equipment TSV; local test DB may differ')
    ap.add_argument('--dbc', type=Path, required=True)
    ap.add_argument('--output', type=Path, required=True)
    ap.add_argument('--spec')
    ap.add_argument('--seconds', type=float, default=30)
    ap.add_argument('--resume', action='store_true', help='Revalidate and reuse completed per-loadout solves')
    args = ap.parse_args()
    snapshot, current = load_snapshot(args.snapshot), load_snapshot(args.current)
    gear = json.loads(args.gear_plan.read_text(encoding='utf-8'))['plan']
    actual = {(r['phase'], r['class'], r['tab'], r['slot']): r['item_entry'] for r in current['tables']['fixed_gear']}
    if args.gear_baseline:
        rows = [list(map(int, line.split()[:5])) for line in args.gear_baseline.read_text(encoding='utf-8-sig').splitlines() if line.strip()]
        assert all(len(row) == 5 for row in rows)
        actual = {tuple(row[:4]): row[4] for row in rows}
        assert len(actual) == len(rows)
    assert actual == {(p['phase'], p['cls'], p['tab'], int(slot)): entry for p in gear for slot, entry in p['items'].items()}
    data = GemData(snapshot, current, args.dbc)
    args.output.mkdir(parents=True, exist_ok=True)
    plans = []
    for row in gear:
        if args.spec and row['spec'] != args.spec:
            continue
        partial = args.output / f'{row["phase"]}-{row["spec"]}.json'
        if args.resume and partial.exists():
            plan = json.loads(partial.read_text(encoding='utf-8'))
            permanents = template_enchants(row, data, snapshot, current) if row.get('wid') else {}
            expected_base = Counter(row.get('totals', {}))
            for eid in permanents.values():
                expected_base.update(data.enchant_stats(eid, row['spec']))
            expected_weights, expected_curves = socket_policy(row, expected_base)
            if (plan['base'] != dict(expected_base) or plan.get('weights',{}) != expected_weights
                    or {k:tuple(v) for k,v in plan.get('curves',{}).items()} != {k:tuple(v) for k,v in expected_curves.items()}):
                plan = solve_gems(row, data, snapshot, current, args.seconds)
                partial.write_text(json.dumps(plan, ensure_ascii=False, indent=2), encoding='utf-8')
            else:
                validate(plan, row, data)
                if plan.get('meta_policy'):
                    assert plan['meta_policy'] in data.meta_candidates(row['spec'])
                plan['permanents'] = permanents
        else:
            plan = solve_gems(row, data, snapshot, current, args.seconds)
            partial.write_text(json.dumps(plan, ensure_ascii=False, indent=2), encoding='utf-8')
        plans.append(plan)
        print(json.dumps(dict(phase=row['phase'], spec=row['spec'], sockets=len(plan['gems']), meta=plan.get('meta_policy'),
                             ep_gain=round(plan.get('final_ep', 0)-plan.get('base_ep', 0), 3))), flush=True)
    output = dict(inputs={k: digest(getattr(args, k)) for k in ('snapshot', 'current', 'gear_plan')},
                  tool_sha256=digest(__file__), data_tool_sha256=digest(Path(__file__).with_name('fixed_gem_data.py')),
                  plan=plans, scope=__doc__)
    if args.gear_baseline:
        output['inputs']['published_equipment_tsv'] = digest(args.gear_baseline)
    (args.output / 'plan.json').write_text(json.dumps(output, ensure_ascii=False, indent=2), encoding='utf-8')
    print(json.dumps(dict(loadouts=len(plans), sockets=sum(len(p['gems']) for p in plans), sha256=digest(args.output / 'plan.json'))))


if __name__ == '__main__':
    main()
