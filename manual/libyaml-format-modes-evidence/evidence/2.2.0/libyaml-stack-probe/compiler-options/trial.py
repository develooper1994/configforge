import csv, os, pathlib, random, subprocess, tempfile
root=pathlib.Path.cwd()
cpus=os.sched_getaffinity(0); os.sched_setaffinity(0,{min(cpus)})
exe={'A':root/'base/cf_format_modes','A2':root/'base/cf_format_modes','O2':root/'bO2/cf_format_modes','Os':root/'bOs/cf_format_modes'}
rng=random.Random(121751)
def run(x,doc,m):
 with tempfile.TemporaryFile() as out, tempfile.TemporaryFile() as err:
    proc=subprocess.Popen([x,'yaml',m,doc,'target'],stdout=out,stderr=err)
    _,status,usage=os.wait4(proc.pid,0)
    proc.returncode=os.waitstatus_to_exitcode(status)
    out.seek(0);err.seek(0)
    return (proc.returncode,out.read(),err.read()),1000*(usage.ru_stime+usage.ru_utime),usage.ru_maxrss
with tempfile.TemporaryDirectory() as work, open('matrix.csv','w',newline='') as out:
 writer=csv.writer(out); writer.writerow(['shape','seed','mode','position','variant','cpu_ms','peak_rss_kib'])
 for shape in ('small','map','alias','nested','late_error'):
  for seed in range(12):
    rd=random.Random(seed+1801)
    alphabet='abcdefghijklmnopqrstuvwxyz'
    def val(n):return ''.join(rd.choices(alphabet,k=n))
    p=pathlib.Path(work)/'input.yaml'
    raw='target: 73\n'
    if shape in ('small','map','late_error'):
      raw+=''.join(f'{val(8)}_{i}: "{val(rd.randint(36,72))}"\n' for i in range(8 if shape=='small' else 4200))
      if shape=='late_error':raw+='last: [broken\n'
    elif shape=='alias':
      raw+='base: &copy "'+val(365)+'"\n'+''.join(f'k{i}: *copy\n' for i in range(900))
    else:
      raw+='base: &copy "'+val(242 +seed*3)+'"\n'
      raw+=''.join(f'b{i}: &n{i}\n  a: *copy\n  b: !!str {val(18)}\nc{i}: *n{i}\n' for i in range(190))
    p.write_text(raw)
    for mode in ('select','sax'):
      labels=list(exe);rng.shuffle(labels)
      ref=None
      for pos,v in enumerate(labels):
        t,cpu,rss=run(exe[v],p,mode)
        if ref is None:ref=t
        assert t==ref,(shape,seed,mode,v)
        assert t[0]==(1 if shape=='late_error' else 0),(shape,seed,mode,t[0],t[2])
        writer.writerow([shape,seed,mode,pos,v,cpu,rss])
