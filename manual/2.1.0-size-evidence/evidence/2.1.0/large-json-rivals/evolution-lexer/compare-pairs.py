"""Advisory exact-candidate comparison. Never turns a passing bench into CI.
Input independent raw lexer-e2e JSONL cohorts with fresh file SHA and build hashes.
"""
import argparse
import hashlib
import json
import random
import statistics
from pathlib import Path
p=argparse.ArgumentParser()
p.add_argument('inputs', nargs='+', type=Path)
p.add_argument('--base',default='shared')
p.add_argument('--exploratory-review-band',default=.03,type=float)
args=p.parse_args()
seen=set()
for file in args.inputs:
    stream=[json.loads(l) for l in file.read_text().splitlines()]
    if not any(r.get('stage')=='freeze' for r in stream):
        raise ValueError('No frozen-build record')
    groups={}
    for r in stream:
        if r.get('stage')!='trial':
            continue
        sha=r['sha256']
        if sha in seen: raise ValueError('Reused file in holdout')
        seen.add(sha)
        groups.setdefault(r['case'],[]).append(r)
    for case, rows in groups.items():
        if len(rows)<7: raise ValueError(f'Insufficient paired observations: {case}')
        for key in ('ready','strictspace','combined','localcolumn','selective'):
            if not all(key in r['cpu_wall_rss'] for r in rows):
                continue
            ratios=[]
            memrs=[]
            for row in rows:
                rec=row['cpu_wall_rss']
                ratios.append(rec[key][1]/rec[args.base][1])
                memrs.append(rec[key][2]-rec[args.base][2])
            seed=int.from_bytes(hashlib.sha256((str(file)+case+key).encode()).digest()[:8],'big')
            rng=random.Random(seed)
            draws=sorted(statistics.median(rng.choices(ratios,k=len(ratios))) for _ in range(3000))
            lo,hi=draws[75],draws[2924]
            # This band is an exploratory labeling aid, not an allowed
            # slowdown or a project policy. A credible regression is red;
            # an uncertain potentially slower candidate does not advance.
            if lo>1:
                status='regression_detected'
            elif hi<1:
                status='gain_detected'
            elif hi>1+args.exploratory_review_band:
                status='unresolved_potential_slowdown'
            else:
                status='unresolved_near_baseline'
            print(json.dumps(dict(cohort=file.name,case=case,base=args.base,candidate=key,paired=len(ratios),
                            ratio=round(statistics.median(ratios),5),p95_exploratory=[round(lo,5),round(hi,5)],
                            peak_rss_delta_kib=statistics.median(memrs),status=status)))
