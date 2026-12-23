import csv,statistics as S,collections as C
g=C.defaultdict(list)
for r in csv.DictReader(open('runs-aligned.csv')):
    g[r['shape'],r['style'],r['mode'],r['phase'],r['engine']].append(
      (int(r['cpu_ns'])/int(r['repeats'])/1e6,int(r['wall_ns'])/int(r['repeats'])/1e6,int(r['peak_kib'])))
assert len(g)==192 and all(len(v)==6 for v in g.values())
metrics=lambda v: [S.median(x) for x in zip(*v)]
with open('summary.csv','w',newline='') as f:
    w=csv.writer(f)
    w.writerow(['shape','style','mode','phase','engine','median_cpu_ms','median_wall_ms','median_peak_kib'])
    for k,v in sorted(g.items()):
        cpu,wall,rss=metrics(v);w.writerow([*k,f'{cpu:.4f}',f'{wall:.4f}',rss])
for style in ['plain','escaped']:
    for mode in ['sax','dom','select','index']:
        print(style,mode,[[round(v,3) for v in metrics(g['large',style,mode,'warm',lib])] for lib in ['cf','cf2','ly','fy']])
