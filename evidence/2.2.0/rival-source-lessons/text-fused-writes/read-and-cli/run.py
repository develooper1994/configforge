import csv,os,random,statistics as s,subprocess,tempfile,time
os.sched_setaffinity(0,{min(os.sched_getaffinity(0))})
shapes=[(32,0),(4096,0),(4096,1),(16000,1)]
seeds=(33180,57103,85328)
rng=random.Random(192708)
def runread(k,build,fmt,path,reps,out):
    p=subprocess.run([f'./reader-{build}',fmt,'peer' if k=='rival' else 'cf',path,str(reps),str(int(out))],capture_output=True,check=True)
    return p.stdout,tuple(map(int,p.stderr.split()))
def getcmd(build,stage,fmt,path):
    cmd=[f'./b-{build}/tools/bin/configforge','codec']
    if stage=='cli-check':
        return cmd+['check',path,'--as',fmt]
    return cmd+['convert',path,'--as',fmt,'--to',fmt]
def cli_check(stage,build,f,path):
    p=subprocess.run(getcmd(build,stage,f,path),capture_output=True)
    if p.returncode:
        raise RuntimeError((stage,build,f,path,p.returncode,p.stderr[:400]))
    return p.stdout,p.stderr
def cli_clock(stage,build,f,path):
    with tempfile.TemporaryFile() as out,tempfile.TemporaryFile() as err:
        before=time.monotonic_ns()
        p=subprocess.Popen(getcmd(build,stage,f,path),stdout=out,stderr=err)
        _,ws,u=os.wait4(p.pid,0)
        p.returncode=os.waitstatus_to_exitcode(ws)
        wall=time.monotonic_ns()-before
        if p.returncode:
            err.seek(0);raise RuntimeError((build,stage,p.returncode,err.read()[:400]))
        return round((u.ru_utime+u.ru_stime)*1e9),wall,u.ru_maxrss,0
with open('raw.csv','w',newline='') as file,open('exact.tsv','w') as exact:
 w=csv.writer(file);w.writerow('format stage n long_keys seed order mode reps cpu_ns wall_ns rss_kib work_bytes'.split())
 print('format\tstage\tn\tlong_keys\tseed\tlane\tstdout_match\tstderr_match',file=exact)
 for f in ('ini','toml','json'):
    candidate='jsonfused' if f=='json' else 'pair'
    for stage in ('parse','cli-check','cli-convert'):
      for n,long in shapes:
        modes={'base':'base','aa':'base','candidate':candidate,'release':'rel'}
        if stage=='parse':modes['rival']='base'
        stats={k:[] for k in modes}
        for seed in seeds:
          path=f'fixtures/{n}-{long}-{seed}.{f}'
          if stage=='parse':
            gold,_=runread('base','base',f,path,1,True)
            verified={}
            for k,build in modes.items():
              got,_=runread(k,build,f,path,1,True)
              verified[k]=(got==gold,True)
              assert got==gold,(k,f,n,long)
          else:
            gold=cli_check(stage,'base',f,path)
            verified={}
            for k,build in modes.items():
              got=cli_check(stage,build,f,path)
              verified[k]=(got[0]==gold[0],got[1]==gold[1])
              if k=='candidate':assert got==gold,(k,stage,f,n,long,got[1],gold[1])
          for k,checks in verified.items():print(f,stage,n,long,seed,k,*map(int,checks),sep='\t',file=exact)
          for rep_idx in range(3):
            order=list(modes);rng.shuffle(order)
            for i,k in enumerate(order):
              if not verified[k][0]:continue
              build=modes[k]
              if stage=='parse':
                reps=160 if n<100 else (13 if n<10000 else 6)
                _,vals=runread(k,build,f,path,reps,False)
              else:
                reps=1;vals=cli_clock(stage,build,f,path)
              w.writerow([f,stage,n,long,seed,rep_idx*len(order)+i,k,reps,*vals])
              stats[k].append(vals[0]/reps/1000)
        file.flush();exact.flush()
        print(f,stage,n,long,*(f'{k}={s.median(v):.1f}' if v else f'{k}=N/A' for k,v in stats.items()),flush=True)
