import csv,statistics as s
R=list(csv.DictReader(open('runs.csv')))
print('| Warm 16,000 fields | CF ms | CF A/A ms | libcbor ms | Peak KiB CF / libcbor |')
print('|---|---:|---:|---:|---:|')
for m in ('sax','dom','select','index'):
 v=[]
 for e in ('cf','cf2','lib'):
  g=[x for x in R if x['mode']==m and x['engine']==e and x['phase']=='warm' and x['records']=='16000']
  v.append([s.median(float(x[k]) for x in g) for k in ('cpu_ns_per_document','peak_kib')])
 print(f'| {m} | {v[0][0]/1e6:.3f} | {v[1][0]/1e6:.3f} | {v[2][0]/1e6:.3f} | {v[0][1]:.0f} / {v[2][1]:.0f} |')
