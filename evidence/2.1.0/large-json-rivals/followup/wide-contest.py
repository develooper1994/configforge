"""Supplemental wide vs compact rounding evidence; run after contest.py."""
from pathlib import Path
from itertools import product
orig = Path('contest.py').read_text()
orig = orig.split('for group in (1,2):')[0]
orig = orig.replace("('lazy','interval')", "('lazy','wide')")
orig = orig.replace("variants=['lazy','interval','interval-escape']", "variants=['lazy','interval-escape','wide']")
orig = orig.replace("for i,(x,y) in enumerate(zip(a,b)):", "for i,(x,y) in enumerate(zip(a,b)):")
marker="commands=json.loads"
assert orig.count(marker)==1
orig=orig.replace(marker,'''for e in range(-350, -255):
    for n in [1,2,3,5,*[10**j+k for j in range(1,19) for k in (-1,0,1)],9999999999999999999]:
        for sign in ('','-'):
            cases.append(f'{sign}{n}e{e}')
            oracle_ids.append(len(cases)-1)
for e in range(268,310):
    for n in (1,2,5,17,18,19,10**19-1,17976931348623155,17976931348623157,17976931348623159):
        for sign in ('','-'):
            cases.append(f'{sign}{n}e{e}')
''' + marker)
exec(compile(orig,'wide-derived-contest.py','exec'))

rng=random.Random(95311)
compare=['lazy','interval-escape','wide','yyjson','rapidjson-sax','simdjson-dom']
for label in ('numbers-4MiB','numeric-holdout-46719','numeric-holdout-199253','escaped-4MiB','dense-UTF8-4MiB'):
    path=data/(label+'.json')
    witnesses=[invoke(n,'check',path) for n in compare]
    assert all(o.returncode==0 and witnesses[0].stdout==o.stdout for o in witnesses),label
    samples={n:[] for n in compare}
    for _ in range(21):
        order=compare[:];rng.shuffle(order)
        for n in order:
            wall,u,sys,rss=map(float,invoke('measure',d/n,'check',path,check=True).stdout.split())
            samples[n].append([wall,u+sys,rss])
    print(json.dumps(dict(stage='wide-benchmark',case=label,bytes=path.stat().st_size,sha256=sha(path.read_bytes()),
        columns=['wall_ms','cpu_ms','peak_rss_KiB'],samples=samples,
        median={v:[round(statistics.median(q),3) for q in zip(*z)] for v,z in samples.items()})),flush=True)
