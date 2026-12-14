import hashlib, json, os, random, statistics, subprocess
from pathlib import Path
cores=sorted(os.sched_getaffinity(0))
variants=['stock','portable','automatic','fixed32']
work=['tiny_dec','tiny_radix','wide_radix']
def make(shape,r):
    n=512 if shape!='wide_radix' else 96
    out=[]
    for i in range(n):
        if shape=='tiny_dec':
            v=[str(r.randint(0,9999)),f"{r.randint(1,9)}.{r.randint(0,9999):04}",str(-r.randint(1,999))]
        elif shape=='tiny_radix':
            v=[f'0b{r.randint(1,1023):b}',f'0o{r.randint(1,4095):o}',f'0x{r.randint(1,65535):x}']
        else:
            v=[f'0b{r.randrange(2**32,2**38):b}',f'0o{r.randrange(2**53,2**62):o}',f'0x{r.randrange(2**53,2**62):x}']*24
            r.shuffle(v)
        out+= [f'arr=[{",".join(v)}]\n\0']
    return ''.join(out).encode('ascii')
def command(v,name,mode):
    return subprocess.check_output(['taskset','-c',str(cores[-1]),f'./{v}',name,mode],text=True).strip()
def med(x):return statistics.median(x)
def band(xs,p):
    r=random.Random(99601+p)
    return [round(v,2) for v in statistics.quantiles(sorted(med(r.choices(xs,k=len(xs))) for _ in range(4500)),n=40)[::38]]
all_runs={}
for panel in (1,2):
    for shape in work:
        rows=[]
        for round_ in range(9):
            r=random.Random(14629*panel+99171*round_+643*work.index(shape))
            inp=make(shape,r)
            name='case.bin';Path(name).write_bytes(inp)
            signatures={v:command(v,name,'check') for v in variants}
            assert len(set(signatures.values()))==1,signatures
            order=variants[:];r.shuffle(order);result={}
            for v in order:
                cpu,n=command(v,name,'0.105').split()
                result[v]=float(cpu)/int(n)
            rows.append(dict(order=order,cpu=result,input_sha256=hashlib.sha256(inp).hexdigest(),receipt=signatures['stock']))
        all_runs[f'{panel}:{shape}']=rows
summary={}
for key,rows in all_runs.items():
    summary[key]={}
    for v,ref in [('portable','stock'),('automatic','portable'),('fixed32','portable')]:
        pair=[100*(x['cpu'][v]/x['cpu'][ref]-1) for x in rows]
        summary[key][v+'_vs_'+ref]={'median':round(med(pair),2),'exploratory_95pct':band(pair,len(key))}
report=dict(core=cores[-1],protocol='9 paired repeats, two independent panels, 35ms CPU untimed warmup, 105ms CPU minimum, process CPU excluding I/O and startup',summary=summary,raw=all_runs)
Path('native-report.json').write_text(json.dumps(report,indent=2)+'\n')
print(json.dumps(summary,indent=2))
