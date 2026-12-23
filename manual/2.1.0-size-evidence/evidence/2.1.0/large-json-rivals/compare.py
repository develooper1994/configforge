from pathlib import Path
import json,random,hashlib,statistics,subprocess
P=Path.cwd(); d=P/'rival'/'docs'
names=[x for x in ('check-only','fused','yyjson','rapidjson-sax','simdjson-dom') if (P/x).is_file()]
assert names==['check-only','fused','yyjson','rapidjson-sax','simdjson-dom'],names
rng=random.Random(812543)
for seed in (997,4562,18238):
    rr=random.Random(seed)
    rows=[]
    alphabet=('abcXYZ0123 ','çã Ελληνικά 漢字 ','  "\\\t\n ')
    for i in range(7000):
        kind=rr.randrange(len(alphabet))
        msg=''.join(rr.choices(alphabet[kind],k=rr.randrange(4,98)))
        row={'k':i,'payload':msg,'boolean':bool(rr.randrange(2)),
             'score':rr.randrange(-100000000,100000000)/1024,
             'items':[None,rr.randrange(-30000,30000),[rr.randrange(8) for _ in range(4)]]}
        rows.append(row)
    (d/f'random-{seed}.json').write_text(json.dumps({'rows':rows},ensure_ascii=False,separators=(',',':')),encoding='utf-8')
files=sorted(d.glob('*.json'))
sets={x.stem:[x] for x in files}
for key in ('ascii-4MiB','ascii-16MiB','escaped-4MiB','dense-UTF8-4MiB','numbers-4MiB'):
    sets[key]=[P/'large-data'/f'{key}.json']
for label,paths in sets.items():
    results={}
    for n in names:
        a=subprocess.run([P/n,'check',*paths],capture_output=True,timeout=30)
        results[n]=[a.returncode,hashlib.sha256(a.stdout).hexdigest()]
    if not all(r==results['fused'] and r[0]==0 for r in results.values()):
        print(json.dumps(dict(case=label,status='not-comparable',results=results)),flush=True)
        continue
    data={v:[] for v in names}
    for _ in range(21):
        order=list(data);rng.shuffle(order)
        for v in order:
            s=subprocess.check_output([P/'measure',P/v,'check',*paths],text=True,timeout=30)
            wall,u,sys,rss=map(float,s.split());data[v].append([wall,u+sys,rss])
    print(json.dumps(dict(case=label,status='all-accept',bytes=sum(k.stat().st_size for k in paths),
          hashes={k.name:hashlib.sha256(k.read_bytes()).hexdigest() for k in paths},samples=data,
          columns=['wall_ms','cpu_ms','peak_rss_KiB'],median={v:[round(statistics.median(x),3) for x in zip(*vals)] for v,vals in data.items()})),flush=True)
