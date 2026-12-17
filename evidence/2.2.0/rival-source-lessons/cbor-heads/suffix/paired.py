import os, random, subprocess, csv, statistics as st
modes={'base':('base','cf'),'aa':('base','cf'),'direct':('direct','cf'),'suffix':('suffix','cf'),'sone':('sone','cf'),'sd':('sd','cf'),'libcbor':('base','ref'),'tinycbor':('tiny','ref')}
cpus=os.sched_getaffinity(0);os.sched_setaffinity(0,{min(cpus)})
def run(mode,n,seed,rep,shape,tight,raw=False):
    exe,arg=modes[mode]
    env={k:v for k,v in os.environ.items() if k not in ['CBOR_WORKLOAD','CBOR_EXACT_CAP']}
    if shape!='mixed':env['CBOR_WORKLOAD']=shape
    if tight:env['CBOR_EXACT_CAP']='1'
    p=subprocess.run([f'./writer-{exe}',arg,str(n),str(seed),str(rep)]+(['raw'] if raw else []),env=env,check=True,capture_output=True)
    return p.stdout,tuple(map(int,p.stderr.split()))
rng=random.Random(9564819)
with open('paired.csv','w',newline='') as f:
    w=csv.writer(f);w.writerow(['n','shape','tight','seed','order','mode','rep','cpu_ns','wall_ns','peak_kib'])
    for n in [32,16000]:
        for shape in ['small','mixed','wide']:
            for tight in [False,True]:
                for seed in rng.sample(range(200,9900),17):
                    order=list(modes);rng.shuffle(order)
                    x=run('base',n,seed,1,shape,tight,True)[0]
                    rep=4000 if n==32 else 31
                    for i,m in enumerate(order):
                        assert run(m,n,seed,1,shape,tight,True)[0]==x,(n,seed,m)
                        _,vals=run(m,n,seed,rep,shape,tight)
                        w.writerow([n,shape,int(tight),seed,i,m,rep,*vals])
                f.flush()
                rows=list(csv.DictReader(open('paired.csv')))
                sub=[r for r in rows if r['n']==str(n) and r['shape']==shape and r['tight']==str(int(tight))]
                def med(m):return st.median(int(r['cpu_ns'])/int(r['rep'])/1000 for r in sub if r['mode']==m)
                print(n,shape,tight,*(f'{med(m):.2f}' for m in modes),flush=True)
