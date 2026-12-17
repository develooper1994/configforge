import json,random
from pathlib import Path
shapes=[(32,False),(4096,False),(4096,True),(16000,True)]
for n,long in shapes:
 for seed in (33180,57103,85328,299141,773531,150923):
  rng=random.Random(seed)
  d={}
  for i in range(n):
   k=f'k{i:07}'
   if long:k+=''.join(rng.choices('abcdefghijklmnopqrstuvwxyz',k=rng.randrange(25,70)))
   d[k]=rng.randrange(-20000,20000)
  for f in ('ini','toml','json'):
   path=Path('fixtures')/f'{n}-{int(long)}-{seed}.{f}'
   path.write_text(json.dumps(d,ensure_ascii=False,separators=(',',':')) if f=='json' else ''.join(f'{k} = {v}\n' for k,v in d.items()),encoding='utf8')
