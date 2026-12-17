"""Compare semantic event streams and precise failure fields per backend."""
import csv
import hashlib
from pathlib import Path
import random
import subprocess
import sys
import tempfile

root = Path(sys.argv[1]).resolve()
destinations = sys.argv[2:]
writer = csv.writer(sys.stdout, lineterminator='\n')
writer.writerow(('lane','case','result','events_sha256','diagnostic','arena_used'))

def corpus():
    yield 'cached_then_redefined', 'a: &x [1]\nb: *x\nc: *x\nd: &x [3,4,5]\ne: *x\nf: *x\n', 0
    yield 'nested_replay', 'a: &x {u: 7, v: 8}\nb: &y [*x, *x]\nc: *y\nd: *x\ne: *y\n', 0
    yield 'missing_anchor', 'a: *missing\n', 4
    yield 'open_anchor', 'a: &x [*x]\n', 4
    yield 'partial_bad_redefinition', 'a: &x [1,2]\nb: *x\nc: *x\nd: &x [3,4\n', 4
    # Isolate YAML's byte budget, not the flattening sink's overhead.
    # The 125 calls are under the event budget. One document stays under
    # the byte budget and the otherwise equivalent one exceeds it.
    for n, expected in ((45,0),(125,4)):
        a = 'a: &x small\nb: *x\nc: *x\nd: &x "' + 'v'*20000 + '"\nuse:\n'
        a += '  - *x\n'*n
        yield 'redefinition_budget_'+str(n), a, expected
    for seed in range(1189,1221):
        r = random.Random(seed)
        rows = [f'k{k}_{r.randrange(1 << 14)}: [1, "x", {r.randrange(1 << 26)}]'
                for k in range(r.randrange(20,170))]
        payload = 'ar: &values\n  ' + '\n  '.join(rows) + '\n'
        payload += 'clones:\n' + '  - *values\n'*r.randrange(2,19)
        yield 'seed_'+str(seed),payload,0

with tempfile.TemporaryDirectory() as d:
    p = Path(d)/'fixture.yaml'
    for lane in destinations:
        q = {"armv7": "arm", "ppc64": "ppc64"}.get(lane)
        prefix = [str(root / ('qemu-'+q))] if q else []
        for name, text, status in corpus():
            p.write_text(text, encoding='ascii')
            pair=[]
            for variant in ('base','git'):
                cmd = prefix + [root/variant/('proof-'+lane), p, '4194304']
                run = subprocess.run(cmd, capture_output=True, check=False)
                assert run.returncode == status, (lane, name, variant, run.returncode, run.stderr)
                pair.append((run.returncode,run.stdout,run.stderr))
            assert pair[0] == pair[1], (lane,name,'semantic output, location or arena use changed')
            err, used = pair[0][2].decode().strip().rsplit(',',1)
            writer.writerow((lane,name,pair[0][0],hashlib.sha256(pair[0][1]).hexdigest(),
                             err,used))
