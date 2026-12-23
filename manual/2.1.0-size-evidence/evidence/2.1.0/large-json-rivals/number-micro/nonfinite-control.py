"""Untimed overflow check from the first fresh-corpus run; no removal by reader outcome."""
from pathlib import Path
import hashlib,json,math,subprocess
p=Path.cwd()
ts=[s for s in (p/'overflow-discovery-tokens.txt').read_text().splitlines() if math.isinf(float(s))]
raw=('\n'.join(ts)+'\n').encode()
file=p/'overflow-only.txt';file.write_bytes(raw)
r={}
for n in ('lazy','wide','prefix','digits','simd','simdswar','yy','rapid'):
 a=subprocess.check_output([p/(n+'-micro'),file,'0'],text=True).splitlines()
 r[n]=sum(x.startswith('0 ') for x in a)
assert set(r.values())=={len(ts)},r
print(json.dumps(dict(case='overflow',tokens=len(ts),sha256=hashlib.sha256(raw).hexdigest(),rejections=r)))
