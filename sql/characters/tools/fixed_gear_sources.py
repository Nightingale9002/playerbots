"""Offline acquisition proofs and mutually exclusive quest-ring families.

Moved from the local 2026-11 source audit, including recursive reference loot,
active/heroic spawn anchors, vendor ExtendedCost, quest rewards, recipe learning
and container loot. No database access or dynamic import of legacy scripts.
"""
import collections
import json
import re

TEST = re.compile(r"test|deprecated|\b(?:unused|debug|dummy)\b|Tom.s|Indalamar|测试|废弃|弃用", re.I)


def source_inputs(snapshot):
    d = dict(snapshot['tables'])
    d['object_spawns'] = d['gameobject_spawns']
    for kind in ('creature', 'gameobject'):
        key = 'creature_spawns' if kind == 'creature' else 'object_spawns'
        spawns = list(d[key])
        by_guid = {x['guid']: x for x in spawns}
        for entry in d[kind + '_random_entries']:
            if entry['guid'] in by_guid:
                spawns.append(dict(by_guid[entry['guid']], id=entry['entry']))
        d[key] = spawns
    d['extended_costs'] = [dict(id=r[0], honor=r[1], arena=r[2],
        required_items=[dict(item=r[3+j],count=r[8+j]) for j in range(5) if r[3+j]],
        arena_rating=r[13]) for r in snapshot['dbc']['ItemExtendedCost']['rows']]
    return d

def audit_sources(d):
 items={x['entry']:x for x in d['items']};ct={x['Entry']:x for x in d['creatures']};go={x['entry']:x for x in d['objects']}
 cs=collections.defaultdict(list);gs=collections.defaultdict(list);heroic=collections.defaultdict(list)
 for x in d['creature_spawns']:cs[x['id']].append(x)
 for x in d['object_spawns']:gs[x['id']].append(x)
 for x in ct.values():
  if x['HeroicEntry'] and cs[x['Entry']]:heroic[x['HeroicEntry']].append(x['Entry'])
 def ca(i):
  if i not in ct or not(cs[i] or heroic[i]):return None
  return dict(creature=i,name=ct[i]['Name'],spawn_count=len(cs[i]),maps=sorted({s['map'] for s in cs[i]}),heroic_of=heroic[i])
 def ga(i):
  if i not in go or not gs[i]:return None
  return dict(gameobject=i,name=go[i]['name'],spawn_count=len(gs[i]),maps=sorted({s['map'] for s in gs[i]}))
 sources=collections.defaultdict(list);seen=collections.defaultdict(set)
 def add(i,p):
  if i not in items:return False
  key=json.dumps(p,sort_keys=True)
  if key in seen[i]:return False
  seen[i].add(key);sources[i].append(p);return True
 refs=collections.defaultdict(list)
 for r in d['reference_loot']:refs[r['entry']].append(r)
 cycles=set()
 def expand(row,chain=()):
  if row['maxcount']<=0 or row['mincountOrRef']==0 or (row['ChanceOrQuestChance']==0 and row['groupid']==0):return []
  n=row['mincountOrRef']
  if n>=0:return [(row['item'],[row])] if row['item'] else []
  ref=-n
  if ref in chain:cycles.add(chain+(ref,));return []
  result=[]
  for child in refs[ref]:
   for i,path in expand(child,chain+(ref,)):result.append((i,[row]+path))
  return result
 roots=collections.defaultdict(list)
 for i,x in ct.items():
  a=ca(i)
  if a:
   for k,f in [('creature','LootId'),('pickpocketing','PickpocketLootId'),('skinning','SkinningLootId')]:
    if x[f]:roots[(k,x[f])].append(a)
 for i,x in go.items():
  a=ga(i)
  if a and x['type'] in (3,25) and x['data1']:roots[('gameobject',x['data1'])].append(a)
 deferred=[]
 for k in ['creature','gameobject','pickpocketing','skinning','fishing','item','disenchant','prospecting','mail']:
  for row in d[k+'_loot']:
   for i,path in expand(row):
    p=dict(kind=k+'_loot',table=k+'_loot_template',loot_entry=row['entry'],path=path)
    for a in roots.get((k,row['entry']),[]):add(i,dict(p,anchor=a))
    if k in ('item','disenchant','prospecting','mail','fishing'):deferred.append((k,row['entry'],i,p))
 trainers=[];costs={x['id']:x for x in d['extended_costs']}
 for tag,template in [('npc_vendor',False),('npc_vendor_template',True),('npc_trainer',False),('npc_trainer_template',True)]:
  vendor='vendor' in tag;field='VendorTemplateId' if vendor else 'TrainerTemplateId';by=collections.defaultdict(list)
  for i,x in ct.items():
   a=ca(i)
   if a and x['NpcFlags']&(128 if vendor else 16):by[x[field] if template else i].append(a)
  for r in d[tag]:
   for a in by[r['entry']]:
    p=dict(kind='vendor' if vendor else 'trainer',table=tag,row=r,anchor=a)
    if vendor:
     cost=costs.get(r['ExtendedCost']) if r['ExtendedCost'] else dict(id=0,honor=0,arena=0,required_items=[],arena_rating=0)
     if cost is None:continue  # Undefined client ExtendedCost cannot be a valid purchase proof.
     p['extended_cost']=cost;p['pvp']=bool(cost['honor'] or cost['arena'] or cost['arena_rating']);add(r['item'],p)
    else:trainers.append(p)
 qa=collections.defaultdict(list)
 for k,fn in [('creature',ca),('gameobject',ga)]:
  for suffix in ['questrelation','involvedrelation']:
   tag=k+'_'+suffix
   for r in d[tag]:
    a=fn(r['id'])
    if a:qa[r['quest']].append(dict(table=tag,relation=r,anchor=a))
 mail=collections.defaultdict(list);qspells=[]
 for q in d['quests']:
  for a in qa[q['entry']]:
   p=dict(kind='quest',quest=q['entry'],title=q['Title'],min_level=q['MinLevel'],required_classes=q['RequiredClasses'],required_races=q['RequiredRaces'],previous_quest=q['PrevQuestId'],exclusive_group=q['ExclusiveGroup'],required_items=[dict(item=q['ReqItemId'+str(j)],count=q['ReqItemCount'+str(j)]) for j in range(1,5) if q['ReqItemId'+str(j)]],anchor=a)
   for f in ['RewChoiceItemId'+str(i) for i in range(1,7)]+['RewItemId'+str(i) for i in range(1,5)]:
    if q[f]:add(q[f],dict(p,reward_column=f))
   if q['RewMailTemplateId']:mail[q['RewMailTemplateId']].append(p)
   for f in ['RewSpell','RewSpellCast']:
    if q[f]:qspells.append((q[f],dict(p,reward_column=f)))
 spells={x['Id']:x for x in d['spells']};learned={};links=collections.defaultdict(list)
 for p in trainers:learned.setdefault(abs(p['row']['spell']),p)
 for s,p in qspells:learned.setdefault(s,p)
 for r in d['learn']:links[r['entry']].append(r['SpellID'])
 for s in spells.values():
  for k in range(1,4):
   if s['Effect'+str(k)]==36 and s['EffectTriggerSpell'+str(k)]:links[s['Id']].append(s['EffectTriggerSpell'+str(k)])
 disenchant=collections.defaultdict(list)
 for i,x in items.items():
  if x['DisenchantID']:disenchant[x['DisenchantID']].append(i)
 for iteration in range(40):
  changed=False
  for i,x in items.items():
   if not sources[i] or x['Flags']&16 or TEST.search(x['name']):continue
   for k in range(1,6):
    s=x['spellid_'+str(k)]
    if s and s not in learned:learned[s]=dict(kind='item_spell',item=i,item_source=sources[i][0],spell=s);changed=True
  for sid,p in list(learned.items()):
   for target in links[sid]:
    if target not in learned:learned[target]=dict(kind='learn_spell',from_spell=sid,learning_source=p);changed=True
  for sid,s in spells.items():
   if sid not in learned:continue
   for k in range(1,4):
    if s['Effect'+str(k)]==24 and s['EffectItemType'+str(k)]:
     p=dict(kind='craft_or_create',spell=sid,name=s['SpellName'],effect=k,learning_source=learned[sid],reagents=[dict(item=s['Reagent'+str(j)],count=s['ReagentCount'+str(j)]) for j in range(1,9) if s['Reagent'+str(j)]])
     changed=add(s['EffectItemType'+str(k)],p) or changed
  for k,entry,i,p in deferred:
   anchors=[]
   if k in ('item','prospecting') and sources[entry] and not items[entry]['Flags']&16:anchors=[dict(container_or_ore=entry,source=sources[entry][0])]
   elif k=='disenchant':
    owner=next((v for v in disenchant[entry] if sources[v] and not items[v]['Flags']&16),None)
    if owner:anchors=[dict(disenchanted_item=owner,source=sources[owner][0])]
   elif k=='mail':anchors=mail[entry]
   # Fishing roots deliberately remain structural unless an AreaTable check is added.
   for a in anchors:changed=add(i,dict(p,anchor=a)) or changed
  if not changed:break
 else:raise RuntimeError('Acquisition closure did not converge')
 raw=collections.defaultdict(list)
 for k in ['creature','gameobject','pickpocketing','skinning','fishing','item','disenchant','prospecting','mail','reference']:
  for r in d[k+'_loot']:
   if r['item']:raw[r['item']].append(dict(table=k+'_loot_template',row=r))
 for tag in ['npc_vendor','npc_vendor_template']:
  for r in d[tag]:raw[r['item']].append(dict(table=tag,row=r))
 for s in spells.values():
  for k in range(1,4):
   if s['Effect'+str(k)]==24 and s['EffectItemType'+str(k)]:raw[s['EffectItemType'+str(k)]].append(dict(table='spell_template',spell=s['Id'],name=s['SpellName'],effect=k))
 return items,sources,raw,dict(reference_cycles=[list(x) for x in sorted(cycles)],closure_iterations=iteration+1)

def ring_families(d,items):
 parent={};edges=[];groups=collections.defaultdict(list)
 def root(i):
  parent.setdefault(i,i)
  if parent[i]!=i:parent[i]=root(parent[i])
  return parent[i]
 def union(a,b,q,reason):
  ra,rb=root(a),root(b)
  if ra!=rb:parent[max(ra,rb)]=min(ra,rb)
  edges.append(dict(a=a,b=b,quest=q,reason=reason))
 def ring(i):return i in items and items[i]['InventoryType']==11 and items[i]['bonding']==1
 for q in d['quests']:
  rewards=[q[f] for f in ['RewChoiceItemId'+str(i) for i in range(1,7)]+['RewItemId'+str(i) for i in range(1,5)] if ring(q[f])]
  required=[q['ReqItemId'+str(i)] for i in range(1,5) if ring(q['ReqItemId'+str(i)])]
  for reward in rewards:
   for previous in required:union(reward,previous,q['entry'],'reward consumes predecessor ring')
  choices=[q['RewChoiceItemId'+str(i)] for i in range(1,7) if ring(q['RewChoiceItemId'+str(i)])]
  for v in choices[1:]:union(choices[0],v,q['entry'],'mutually exclusive reward choice')
  if q['ExclusiveGroup']>0:groups[q['ExclusiveGroup']].extend((v,q['entry']) for v in rewards)
 for group,rewards in groups.items():
  for v,q in rewards[1:]:union(rewards[0][0],v,q,'exclusive quest group '+str(group))
 return {i:root(i) for i in parent},edges
