import csv,os,pathlib,random,statistics,subprocess,tempfile
cpus=sorted(os.sched_getaffinity(0)); os.sched_setaffinity(0,{cpus[-1]})
root=pathlib.Path.cwd()
def call(exe,args):
    return subprocess.run([root/exe,*map(str,args)],check=True,stdout=subprocess.PIPE,stderr=subprocess.PIPE)
rng=random.Random(190018)
engines=('cf','ly','fy')
checks=0
with tempfile.TemporaryDirectory() as d, open('yaml-write.csv','w',newline='') as f:
    p=pathlib.Path(d)/'sample.yaml'
    w=csv.writer(f)
    w.writerow(['shape','style','seed','phase','order','engine','repeats','cpu_ns','wall_ns','peak_kib','bytes','digest'])
    for shape,n,repeats in [('small',24,80),('medium',2048,8),('large',16000,3)]:
        for style in (0,1):
            for seed in range(591,597):
                expect=call('yaml-write',['cf',n,seed,style,1,'expected']).stdout
                for e in engines:
                    p.write_bytes(call('yaml-write',[e,n,seed,style,1,'yaml']).stdout)
                    for reader in engines:
                        out=call('rival-aligned',[reader,'sax',p,1,'dump']).stdout
                        assert out==expect,(e,reader,n,style,seed)
                        checks+=1
                digests={}
                for phase,count in [('first',1),('warm',repeats)]:
                    order=[*engines,'cf2'];rng.shuffle(order)
                    for i,e in enumerate(order):
                        real='cf' if e=='cf2' else e
                        r=call('yaml-write',[real,n,seed,style,count])
                        cpu,wall,peak,size=map(int,r.stderr.split())
                        digest=r.stdout.decode().strip()
                        assert digests.setdefault(real,(size,digest))==(size,digest)
                        w.writerow([shape,style,seed,phase,i,e,count,cpu,wall,peak,size,digest])
print(checks,'exact cross-reader roundtrips')
