from statistics import median
from collections import defaultdict
import hashlib,json,random,sys
seen=set()
for f in sys.argv[1:]:
    groups=defaultdict(list)
    for l in open(f):
        r=json.loads(l)
        if r['stage']!='trial':continue
        assert r['sha256'] not in seen;seen.add(r['sha256'])
        groups[r['case']].append(r['metrics'])
    assert len(groups)==3
    for case,a in sorted(groups.items()):
        assert len(a)==9
        for test,ref in [('json','ref'),('toml','ref'),('combined','ref'),('combined','json'),
                         ('combined','toml'),('capacity','combined'),('safecap','ref'),
                         ('safecap','toml'),('safecap','capacity')]:
            if test not in a[0] or ref not in a[0]:continue
            rng=random.Random(hashlib.sha256((f+case+test+ref).encode()).hexdigest())
            def score(k):
                rs=[x[test][k]/x[ref][k] for x in a]
                bs=sorted(median(rng.choices(rs,k=len(rs))) for _ in range(3000))
                return [round(100*(z-1),2) for z in (median(rs),bs[75],bs[2924])]
            print(json.dumps(dict(panel=f,case=case,test=test,ref=ref,first_cpu=score(1),
                   hot_cpu=score(4),first_wall=score(0),hot_wall=score(3),
                   rss_kib_delta=median(x[test][5]-x[ref][5] for x in a))))
