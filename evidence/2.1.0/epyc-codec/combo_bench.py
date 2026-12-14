import hashlib, json, os, random, statistics, subprocess, time
from pathlib import Path
root=Path.cwd()
s=root/'src'
p=root/'synthetic-plain.json'
p.write_text(json.dumps({'rows':[{'label':'long plain config string é ' * 8,'i':i} for i in range(48)]}, ensure_ascii=False), encoding='utf-8')
e=root/'synthetic-escape.json'
e.write_text(json.dumps({'rows':[{'label':'mix: "q" \\ unicode ö\t\n ' * 8,'i':i} for i in range(48)]}, ensure_ascii=False), encoding='utf-8')
cases={'real-json':['check',s/'CMakePresets.json'],
       'heldout-real-json':['check',s/'tests/gen/golden_contract.json'],
       'plain-json':['check',p],
       'escaped-json':['check',e]}
variants=('scalar','p32','combo')
rng=random.Random(211)
def sample(exe,args,work):
    start=time.perf_counter()
    pid=os.fork()
    if pid==0:
        try:
            os.chdir(work)
            fd=os.open('/dev/null',os.O_WRONLY)
            os.dup2(fd,1);os.dup2(fd,2);os.close(fd)
            os.execv(str(exe),[str(exe),*map(str,args)])
        finally:
            os._exit(127)
    _,status,ru=os.wait4(pid,0)
    if status:
        raise RuntimeError((exe, status))
    return (ru.ru_utime*1000, (time.perf_counter()-start)*1000, ru.ru_maxrss)
for name,args in cases.items():
    cwd=root/f'epyc-combo-{name}'
    cwd.mkdir(exist_ok=True)
    paths={v:root/f'native-{v}' for v in variants}
    fingerprints={}
    for v,exe in paths.items():
        # The generated result is bounded here (<200 MB); hash streamed to disk, not materialized in Python.
        with (cwd/'stdout').open('wb') as out, (cwd/'stderr').open('wb') as err:
            ret=subprocess.run([exe,*args],cwd=cwd,stdout=out,stderr=err,timeout=45)
        def digest(filename):
            with (cwd/filename).open('rb') as f:
                return hashlib.file_digest(f,'sha256').hexdigest()
        fingerprints[v]=(ret.returncode,digest('stdout'),digest('stderr'))
    assert len(set(fingerprints.values()))==1, (name, fingerprints)
    if next(iter(fingerprints.values()))[0] != 0:
        print('skipped rejected case',name, fingerprints,flush=True)
        continue
    for n in ('stdout','stderr'):
        (cwd/n).unlink()
    result={v:[] for v in variants}
    for _ in range(7):
        order=list(variants);rng.shuffle(order)
        for v in order:
            result[v].append(sample(paths[v],args,cwd))
    print(name, {v:[(round(statistics.median(x),2),round(min(x),2),round(max(x),2)) for x in zip(*vals)] for v,vals in result.items()},flush=True)
