from statistics import median
import collections,hashlib,json,random,sys
seen=set()
for panel in sys.argv[1:]:
    groups=collections.defaultdict(list)
    for line in open(panel):
        r=json.loads(line)
        if r['stage']!='trial':continue
        assert r['sha256'] not in seen
        seen.add(r['sha256']);groups[r['case']].append(r)
    assert len(groups)==5
    for case,rs in sorted(groups.items()):
        assert len(rs)==9
        for candidate,reference in [('cursor','shared'),('exponent','shared'),('merged','shared'),
                                    ('merged','cursor'),('merged','exponent'),('merged','yy')]:
            rng=random.Random(hashlib.sha256((panel+case+candidate+reference).encode()).hexdigest())
            def score(k):
                values=[r['metrics'][candidate][k]/r['metrics'][reference][k] for r in rs]
                samples=sorted(median(rng.choices(values,k=len(values))) for _ in range(3000))
                return [round(100*(v-1),2) for v in (median(values),samples[75],samples[2924])]
            print(json.dumps(dict(panel=panel,case=case,candidate=candidate,reference=reference,
                wall=score(0),cpu=score(1),
                rss_delta=median(r['metrics'][candidate][2]-r['metrics'][reference][2] for r in rs))))
