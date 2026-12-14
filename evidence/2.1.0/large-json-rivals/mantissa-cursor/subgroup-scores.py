import json,sys,hashlib,random
from statistics import median
from collections import defaultdict
seen=set()
for panel in sys.argv[1:]:
 data=defaultdict(list)
 for line in open(panel):
    r=json.loads(line)
    if r['stage']=='trial':
        assert r['sha256'] not in seen
        seen.add(r['sha256']); data[r['case']].append(r['metrics'])
 for case,a in data.items():
    assert len(a)==9
    rng=random.Random(hashlib.sha256((panel+case).encode()).hexdigest())
    def stats(ratios):
        b=sorted(median(rng.choices(ratios,k=len(a))) for _ in range(3000))
        return [round((x-1)*100,2) for x in (median(ratios),b[75],b[2924])]
    for v in ('shared','cursor','mantissa','merged','yy'):
        if v not in a[0]:continue
        print(json.dumps(dict(panel=panel,case=case,reference=v,compared='both',
         cpu=stats([x['both'][1]/x[v][1] for x in a]),
         buffer_wall=stats([x['both'][0]/x[v][0] for x in a]),
         rss=median(x['both'][2]-x[v][2] for x in a))))
