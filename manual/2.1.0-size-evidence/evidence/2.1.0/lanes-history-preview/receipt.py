"""Collector and comparison-key validation for the narrowly scoped lanes pilot."""
import datetime as dt
import gzip
import hashlib
import json
import math
import os
from pathlib import Path
import platform
import re
import statistics as stats
import subprocess as sp
import sys

PROFILE = "lanes-ascii-4096-v1"
CASE = {"operation": "ascii_run", "bytes": 4096, "calls_per_sample": 32768}


def sha(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def fail(detail):
    raise ValueError(detail)


def validate(v):
    if v.get('schema') != 1 or v.get('profile') != PROFILE or v.get('case') != CASE:
        fail('receipt schema or workload mismatch')
    cohort = v['cohort']
    if set(cohort) != {'arch','os','cpu','compiler','flags','probe_sha256','runner'} or not all(
        isinstance(x,str) and x for x in cohort.values()
    ):
        fail('incomplete cohort')
    if not re.fullmatch(r'[0-9a-f]{64}',cohort['probe_sha256']) or not re.fullmatch(r'[0-9a-f]{40}',v['product_sha']):
        fail('malformed identity')
    p=v['proof']
    if (p.get('requested') != 'swar' or p.get('resolved') not in {'swar32','swar64'}
        or p.get('observed') != 'ascii_word_loop' or p.get('scalar_only_request_rc') != 77
        or type(p.get('word_loop_hits')) is not int or p['word_loop_hits'] <= 0):
        fail('requested path was not proved; fallback is not acceleration')
    for name in ('scalar_ms','swar_ms'):
        xs=v['samples'][name]
        if len(xs)!=11 or any(type(x) not in (int,float) or not math.isfinite(x) or x<=0 for x in xs):
            fail('nonpositive, nonfinite or missing paired samples')


def collect(src,here,work):
    text=(src/'lib/lanes/src/swar.c').read_text().splitlines()
    start = next(i for i,x in enumerate(text) if x.startswith('static size_t swar_ascii_run('))
    stop = next(i for i in range(start+1,len(text)) if text[i]=='}')
    executed_line = next(i+1 for i in range(start,stop) if text[i].strip()=='i += SWAR_W;')
    files=list(work.glob('*swar*.gcov.json.gz'))
    if len(files)!=1: fail('expected one gcov file')
    with gzip.open(files[0],'rt') as fh:
        trace=json.load(fh)
    hits=[l['count'] for f in trace['files'] if f['file'].endswith('/swar.c')
          for l in f['lines'] if l['line_number']==executed_line and l.get('function_name')=='swar_ascii_run']
    if len(hits)!=1: fail('word loop not attributed')
    resolved=(work/'audit.txt').read_text().strip()
    speed=(work/'speed.txt').read_text().splitlines()
    if speed[0]!=resolved or (work/'absent.txt').read_text().strip()!='unavailable: swar':
        fail('backend selection differs or negative control did not run')
    pairs=[list(map(float,s.split())) for s in speed[1:]]
    if any(len(x)!=2 for x in pairs): fail('missing pair')
    info=Path('/proc/cpuinfo').read_text().splitlines()
    cpu=next((l.split(':',1)[1].strip() for l in info if l.startswith('model name')),platform.machine())
    ident=lambda *args: sp.check_output(args,text=True).splitlines()[0]
    row=dict(schema=1,profile=PROFILE,case=CASE,product_sha=ident('git','-C',str(src),'rev-parse','HEAD'),
             utc=dt.datetime.now(dt.timezone.utc).isoformat(),run_id=os.environ.get('GITHUB_RUN_ID'),
             cohort=dict(arch=platform.machine(),os=platform.platform(),cpu=cpu,compiler=ident('gcc','--version'),
                         flags='-std=c89 -O2 -Wall -Wextra -Werror',probe_sha256=sha(here/'probe.c'),
                         runner=os.environ.get('ImageVersion','local')),
             proof=dict(requested='swar',resolved=resolved,observed='ascii_word_loop',
                        word_loop_hits=hits[0],scalar_only_request_rc=77),
             samples=dict(scalar_ms=[x[0] for x in pairs],swar_ms=[x[1] for x in pairs]))
    validate(row)
    return row


def compare(old,new):
    validate(old);validate(new)
    if (old['cohort'],old['proof']['resolved'])!=(new['cohort'],new['proof']['resolved']):
        fail('different runner, toolchain, workload or backend; do not compare')
    def m(r,k): return stats.median(r['samples'][k])
    return {k:round(100*(m(new,k)/m(old,k)-1),3) for k in ('scalar_ms','swar_ms')}


if __name__=='__main__':
    cmd,*args=sys.argv[1:]
    if cmd=='collect' and len(args)==3:
        print(json.dumps(collect(*map(Path,args)),indent=2))
    elif cmd=='validate' and len(args)==1:
        validate(json.loads(Path(args[0]).read_text()))
    elif cmd=='compare' and len(args)==2:
        print(json.dumps(compare(*(json.loads(Path(p).read_text()) for p in args))))
    else:
        fail('usage: receipt.py collect SRC HERE WORK | validate FILE | compare OLDER NEWER')
