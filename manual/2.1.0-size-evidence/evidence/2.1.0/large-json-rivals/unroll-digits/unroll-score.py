import json,statistics as s,sys,random,hashlib
seen=set()
for path in sys.argv[1:]:
    rows=[json.loads(l) for l in open(path)]
    for c in sorted({r["case"] for r in rows if r["stage"]=="trial"}):
        q=[r for r in rows if r["stage"]=="trial" and r["case"]==c]
        assert len(q)==9
        for r in q:
            assert r['sha256'] not in seen
            seen.add(r['sha256'])
        for variant,b in [('unroll0','shared'),('unroll4','shared'),('unroll8','shared'),
                          ('unroll4','unroll0'),('unroll8','unroll0')]:
            rng=random.Random(int.from_bytes(hashlib.sha256((path+c+variant+b).encode()).digest()[:8],'big'))
            def score(rs):
                seq=sorted(s.median(rng.choices(rs,k=len(q))) for _ in range(3000))
                pct=lambda x:round(100*(x-1),3)
                return [pct(s.median(rs)),pct(seq[75]),pct(seq[2924])]
            cli=lambda r,x,m:r['cpu_wall_rss'][x][m]
            mem=lambda r,x:r['memory_stages_ms'][x+'-checked']
            print(json.dumps(dict(panel=path,case=c,variant=variant,base=b,
                    cpu=score([cli(r,variant,1)/cli(r,b,1) for r in q]),
                    wall=score([cli(r,variant,0)/cli(r,b,0) for r in q]),
                    buffered=score([mem(r,variant)/mem(r,b) for r in q]),
                    rss_delta_kib=s.median(cli(r,variant,2)-cli(r,b,2) for r in q))))
