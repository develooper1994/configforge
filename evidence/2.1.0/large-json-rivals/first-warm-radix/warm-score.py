from statistics import median
import collections,hashlib,json,random,sys
seen=set()
for panel in sys.argv[1:]:
    groups=collections.defaultdict(list)
    for line in open(panel):
        r=json.loads(line)
        if r['stage']!='trial':continue
        assert r['sha256'] not in seen
        seen.add(r['sha256']);groups[r['case']].append(r['metrics'])
    assert len(groups)==4
    for case,rs in sorted(groups.items()):
        assert len(rs)==9
        for candidate,reference in [('early9','both'),('early19','both'),('early9','yy'),('early19','yy'),('both','yy')]:
            rng=random.Random(hashlib.sha256((panel+case+candidate+reference).encode()).hexdigest())
            def score(k):
                q=[r[candidate][k]/r[reference][k] for r in rs]
                s=sorted(median(rng.choices(q,k=len(q))) for _ in range(3000))
                return [round(100*(v-1),2) for v in (median(q),s[75],s[2924])]
            # Additional hot-vs-first within the same process is descriptive,
            # separate from across-binary relative comparisons.
            print(json.dumps(dict(panel=panel,case=case,candidate=candidate,reference=reference,
              first_ms_cpu=score(1),hot_ms_cpu=score(4),first_ms_wall=score(0),hot_ms_wall=score(3),
              first_rss_kib_delta=median(r[candidate][2]-r[reference][2] for r in rs),
              hot_rss_kib_delta=median(r[candidate][5]-r[reference][5] for r in rs),
              first_hot_medians={v:[round(median(r[v][k] for r in rs),4) for k in (1,4,6)] for v in (candidate,reference)})))
