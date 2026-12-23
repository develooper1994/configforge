import csv,collections,statistics
g=collections.defaultdict(list)
for r in csv.DictReader(open('raw.csv')):
 g[tuple(r[k] for k in ('format','size','mode','engine'))].append([float(r[k]) for k in ('cpu_ms','wall_ms','peak_kib')])
assert len(g)==28 and all(len(v)==6 for v in g.values())
with open('summary.csv','w') as f:
 w=csv.writer(f); w.writerow(['format','size','mode','engine','median_cpu_ms','median_wall_ms','median_peak_kib'])
 for k,v in sorted(g.items()):
  med=[round(statistics.median(z),5) for z in zip(*v)]
  w.writerow([*k,*med])
