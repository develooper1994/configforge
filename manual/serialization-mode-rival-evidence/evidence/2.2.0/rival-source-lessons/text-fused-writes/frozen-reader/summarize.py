import csv,collections,statistics as s
g=collections.defaultdict(dict)
for r in csv.DictReader(open('raw.csv')):
 g[tuple(r[k] for k in ['series','stage','n','wide','seed','pair'])][r['mode']]=r
for seq in ['1','2']:
 for n in ['32','4096','16000']:
  for op in ['read','write','check','convert']:
   z=[v for (a,b,c,d,e,f),v in g.items() if (a,b,c)==(seq,op,n)]
   if not z:continue
   print(seq,n,op,*[f'{m}:{s.median([100*(int(r[m]["cpu_ns"])/int(r["orig"]["cpu_ns"])-1) for r in z]):+.1f}' for m in ['aa','fused','dev','inline','release']])
