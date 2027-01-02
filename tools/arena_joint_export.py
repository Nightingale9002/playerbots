"""Build a three-map policy from a sealed joint snapshot and real per-seat scope-0 receipts."""
import json,sys,zipfile
from pathlib import Path
from arena_model import JOINT,digest,encode,require

SPECS=('8.9','4.12','1.3','5.3','11.7','9.13','2.4','2.8','7.11','7.8','3.5','5.5')
def read(path):
    return json.loads(path.read_bytes())

def export(root,folder,out):
    require(folder.isalnum(),'invalid source')
    source=root/folder
    state=read(source/'state.json')
    model=read(source/state['model'])
    key=digest(encode(model).encode())
    require(read(source/'sealed.json')=={'sealed':True} and key==state['sha']==read(source/'accepted.json')['sha'],'unsealed')
    version=model['version']
    tables=[]
    evidence={}
    binary=(root.parent/'phaseS1-reset97/binary.sha').read_text().strip()
    for spec in SPECS:
        table=model['profiles'][spec]
        matches=[]
        for d in root.glob(f'Eval97v{version}x*-focus-{spec}'):
            plan=read(d/'plan.json')
            if plan['candidate']['digest']!=key or plan['focus']!=spec or plan['binary']!=binary:continue
            for f in sorted(d.glob('pair-*.json')):
                legs=read(f)['legs']
                require([x['native_swap'] for x in legs]==[0,1] and legs[0]['seed']==legs[1]['seed'],'swap')
                for x in legs:
                    require(x['binary']==binary and x['scope']==0 and x['valid_native'] and x['side_mapping_verified']
                            and x['candidate_snapshot']==key and x['specs'][0]==spec and x['candidate_seats']==[0]
                            and x['weights_before']==x['weights_after'] and x['weights_before'][0]==digest(encode(table).encode()),
                            'unverified seat '+spec)
                matches.append(digest(f.read_bytes()))
        require(matches,'missing frozen evaluation '+spec)
        evidence[spec]=matches
        tables.append(table)
    out.mkdir(parents=True,exist_ok=True)
    grids={}
    for mid in (559,562,572):
        f=root/f'mapref{mid}.txt'
        buf=f.read_bytes()
        (out/f.name).write_bytes(buf)
        grids[str(mid)]=digest(buf)
    weights=encode(tables).encode()
    meta=dict(format='arena-candidate-3',roles=JOINT,features=32,epoch=version,action_ms=200,movement_ms=200,
              map_id=559,bracket='2v2',scope=0,limit_ms=900000,action_counts=list(map(len,tables)),
              weights_sha256=digest(weights),terrain_sha256=grids['559'],map_hashes=grids,
              source_sha256=key,training_binary=binary,receipts=evidence)
    with zipfile.ZipFile(out/'candidate.zip','w',zipfile.ZIP_DEFLATED) as z:
        z.writestr('manifest.json',encode(meta))
        z.writestr('frozen.json',weights)
    print(version,{k:len(v) for k,v in evidence.items()})

if __name__=='__main__':
    export(Path(sys.argv[1]),sys.argv[2],Path(sys.argv[3]))
