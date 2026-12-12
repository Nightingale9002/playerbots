"""Emit literal, idempotent gem-plan seed SQL; never change equipment or preferences."""
import argparse
from collections import defaultdict
import hashlib
import json
from pathlib import Path

from fixed_gear_optimizer import load_snapshot
from fixed_gem_data import GemData
from fixed_gem_optimizer import validate


def make_sql(plan, gear):
    indexed = {(g['phase'],g['cls'],g['tab']):g for g in gear}
    rows = []
    for group in plan:
        key = group['phase'],group['cls'],group['tab']
        original = indexed[key]
        items = defaultdict(lambda: [0,0,0])
        for socket in group['gems']:
            assert socket['item'] == original['items'][str(socket['slot'])]
            items[socket['slot']][socket['index']] = socket['enchant']
        for slot, enchants in sorted(items.items()):
            row = (*key,slot,original['items'][str(slot)],*enchants)
            assert all(isinstance(v,int) and 0 <= v <= 0xFFFFFFFF for v in row)
            rows.append(row)
    assert len({row[:4] for row in rows}) == len(rows)
    ddl = '''-- Target: tbccharacters. Requires ai_playerbot_fixed_gear and the matching
-- fixed-gem reader binary. Existing equipment, weight scales and ignore/prio
-- are untouched. INSERT IGNORE preserves all existing manual gem-plan rows.
-- Every row is bound to item_entry; stale/incomplete groups are not applied.
CREATE TABLE IF NOT EXISTS ai_playerbot_fixed_gems (
  phase TINYINT UNSIGNED NOT NULL,
  `class` TINYINT UNSIGNED NOT NULL,
  tab TINYINT UNSIGNED NOT NULL,
  slot TINYINT UNSIGNED NOT NULL,
  item_entry INT UNSIGNED NOT NULL,
  enchant_1 INT UNSIGNED NOT NULL DEFAULT 0,
  enchant_2 INT UNSIGNED NOT NULL DEFAULT 0,
  enchant_3 INT UNSIGNED NOT NULL DEFAULT 0,
  PRIMARY KEY (phase,`class`,tab,slot)
) ENGINE=InnoDB DEFAULT CHARSET=utf8;
'''
    insert = 'INSERT IGNORE INTO ai_playerbot_fixed_gems (phase,`class`,tab,slot,item_entry,enchant_1,enchant_2,enchant_3) VALUES\n'
    insert += ',\n'.join('('+','.join(map(str,row))+')' for row in rows) + ';\n'
    return ddl + '\n' + insert, rows


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    for key in ('plan','gear_plan','snapshot','current','dbc','output'):
        ap.add_argument('--'+key.replace('_','-'),type=Path,required=True)
    args=ap.parse_args()
    inputs=json.loads(args.plan.read_text(encoding='utf-8'))
    gear=json.loads(args.gear_plan.read_text(encoding='utf-8'))['plan']
    assert len(inputs['plan'])==len(gear)==113
    assert inputs['inputs']['gear_plan']==hashlib.sha256(args.gear_plan.read_bytes()).hexdigest()
    assert inputs['inputs']['snapshot']==hashlib.sha256(args.snapshot.read_bytes()).hexdigest()
    assert inputs['inputs']['current']==hashlib.sha256(args.current.read_bytes()).hexdigest()
    data=GemData(load_snapshot(args.snapshot),load_snapshot(args.current),args.dbc)
    indexed={(g['phase'],g['cls'],g['tab']):g for g in gear}
    for group in inputs['plan']:
        validate(group,indexed[(group['phase'],group['cls'],group['tab'])],data)
    sql,rows=make_sql(inputs['plan'],gear)
    sql='-- Plan SHA256: '+hashlib.sha256(args.plan.read_bytes()).hexdigest()+'\n'+sql
    args.output.write_text(sql,encoding='utf-8')
    print(json.dumps(dict(rows=len(rows),sockets=sum(bool(v)for row in rows for v in row[5:]),
                          sha256=hashlib.sha256(args.output.read_bytes()).hexdigest())))


if __name__=='__main__':main()
