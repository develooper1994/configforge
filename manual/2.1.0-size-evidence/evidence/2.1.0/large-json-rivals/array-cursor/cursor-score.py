import json,statistics as s,sys,random,hashlib
seen=set()
for path in sys.argv[1:]:
    rows=[json.loads(l) for l in open(path)]
    for c in sorted({r["case"] for r in rows if r["stage"]=="trial"}):
        q=[r for r in rows if r["stage"]=="trial" and r["case"]==c]
        assert len(q) == 9, (path,c,len(q))
        for r in q:
            assert r['sha256'] not in seen
            seen.add(r['sha256'])
        d={'panel':path,'case':c,'n':len(q)}
        for baseline in ('combined','shared'):
            ratios=[r['cpu_wall_rss']['cursor'][1]/r['cpu_wall_rss'][baseline][1] for r in q]
            rng=random.Random(int.from_bytes(hashlib.sha256((path+c+baseline).encode()).digest()[:8],'big'))
            bounds=sorted(s.median(rng.choices(ratios,k=len(q))) for _ in range(3000))
            mem=[r['memory_stages_ms']['cursor-checked']/r['memory_stages_ms'][baseline+'-checked'] for r in q]
            mem_bounds=sorted(s.median(rng.choices(mem,k=len(q))) for _ in range(3000))
            d[baseline]={'cpu_change_pct':round(100*(s.median(ratios)-1),3),
                         'exploratory_p95_pct':[round(100*(bounds[k]-1),3) for k in (75,2924)],
                         'rss_delta_kib':s.median(r['cpu_wall_rss']['cursor'][2]-r['cpu_wall_rss'][baseline][2] for r in q),
                         'wall_change_pct':round(100*(s.median(r['cpu_wall_rss']['cursor'][0]/r['cpu_wall_rss'][baseline][0] for r in q)-1),3),
                         'buffered_change_pct':round(100*(s.median(mem)-1),3),
                         'buffered_exploratory_p95_pct':[round(100*(mem_bounds[k]-1),3) for k in (75,2924)]}
        print(json.dumps(d,sort_keys=True))
