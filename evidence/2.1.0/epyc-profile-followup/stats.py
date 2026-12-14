import json,random,statistics,sys
from pathlib import Path
rng=random.Random(27360)
for f in sys.argv[1:]:
 print(f)
 for l in Path(f).read_text().splitlines():
    row=json.loads(l)
    if 'case' not in row:continue
    raw=row['raw'];base=raw['baseline']
    vals={}
    for n, a in raw.items():
        if n=='baseline':continue
        d=[100*(p[1]/b[1]-1) for b,p in zip(base,a)]
        q=sorted(statistics.median(rng.choices(d,k=len(d))) for _ in range(5000))
        vals[n]=[round(statistics.median(d),2),round(q[125],2),round(q[4874],2)]
    print(row['case'],vals)
