import csv,collections,statistics as s,random
for fname in ['primary.csv','confirm.csv']:
 g=collections.defaultdict(dict)
 for r in csv.DictReader(open(fname)):
  if r['n']!='16000':continue
  sz=5 if r['stage']=='parse' else 4
  g[(r['format'],r['stage'],r['seed'],int(r['order'])//sz)][r['mode']]=r
 for fmt in ['ini','toml','json']:
  for op in ['parse','cli-check','cli-convert']:
   z=[v for (f,o,_,_),v in g.items() if (f,o)==(fmt,op)]
   if not z:continue
   def pct(k):return s.median((int(v[k]['cpu_ns'])/int(v['base']['cpu_ns'])-1)*100 for v in z)
   def byseed(k):
    d=collections.defaultdict(list)
    for (f,o,seed,i),v in g.items():
     if f==fmt and o==op:d[seed].append((int(v[k]['cpu_ns'])/int(v['base']['cpu_ns'])-1)*100)
    return [round(s.median(v),1) for v in d.values()]
   print(fname,fmt,op,len(z),*[f'{k}={pct(k):+.1f}/{byseed(k)}' for k in ['aa','candidate','release']],f'rss={s.median(int(v["base"]["rss_kib"]) for v in z):g}/{s.median(int(v["candidate"]["rss_kib"]) for v in z):g}')
