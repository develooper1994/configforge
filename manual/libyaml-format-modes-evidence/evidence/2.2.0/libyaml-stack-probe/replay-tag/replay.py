import csv, os, pathlib, random, subprocess, tempfile
root=pathlib.Path.cwd()
cpus=os.sched_getaffinity(0)
os.sched_setaffinity(0,{min(cpus)})
bins={v:root/p/'cf_format_modes' for v,p in [('A','base'),('A2','base'),('compact','compact')]}
rng=random.Random(121757)
def run(exe,file,mode):
 with tempfile.TemporaryFile() as out, tempfile.TemporaryFile() as err:
    child=subprocess.Popen([exe,'yaml',mode,file,'target'],stdout=out,stderr=err)
    _,st,usage=os.wait4(child.pid,0)
    child.returncode=os.waitstatus_to_exitcode(st)
    out.seek(0);err.seek(0)
    return (child.returncode,out.read(),err.read()),1000*(usage.ru_stime+usage.ru_utime),usage.ru_maxrss
def payload(shape,seed):
    rd=random.Random(123+seed)
    n=(220,254,255,256,257,300)[seed%6]
    val=''.join(rd.choices('abcdefg',k=n))
    tag,scalar=[('!!float','1.25'),('!!int','123'),('!!str',val),('!!bool','true'),('!!null','null'),('!','hello')][seed%6]
    common=f'base: &old {tag} {scalar}\ntarget: *old\n'
    if shape=='plainmap':
      return 'target: hello\n'+''.join(f'k{i}: "{val}"\n' for i in range(1100))
    if shape=='plain_alias':
      return f'base: &old {val}\ntarget: *old\n'+''.join(f'k{i}: *old\n' for i in range(650))
    if shape=='typed_alias':
      return common+''.join(f'k{i}: *old\n' for i in range(650))
    if shape=='nested':
      return common+''.join(f'b{i}: &n{i} !!map\n  a: *old\n  b: !!seq [one, !!str two]\nc{i}: *n{i}\n' for i in range(100))
    if shape=='late_bad_tag':
      return common+'end: &late !theme obsolete\n'
    raise ValueError(shape)
pairs=0
with tempfile.TemporaryDirectory() as work, open('replay.csv','w',newline='') as out:
 writer=csv.writer(out);writer.writerow(['shape','seed','mode','position','variant','cpu_ms','peak_rss_kib'])
 for shape in ('plainmap','plain_alias','typed_alias','nested','late_bad_tag'):
   for seed in range(12):
    p=pathlib.Path(work)/'sample.yaml';p.write_text(payload(shape,seed))
    for mode in ('select','sax','encode','dom'):
      keys=list(bins);rng.shuffle(keys)
      ref=None
      for pos,k in enumerate(keys):
        m,cpu,rss=run(bins[k],p,mode)
        if ref is None:ref=m
        else:
          assert m==ref,(shape,seed,mode,k,m[0],ref[0])
          pairs+=1
        assert m[0]==(1 if shape=='late_bad_tag' else 0),(shape,seed,mode,m[0],m[2],m[1][:350])
        writer.writerow([shape,seed,mode,pos,k,cpu,rss])
print(f'{pairs} exact status/stdout/stderr comparisons')
