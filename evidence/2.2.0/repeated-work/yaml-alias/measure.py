"""Pair baseline and lazy budget cache; compare exact CLI event dumps."""
import csv
from pathlib import Path
import random
import subprocess
import sys
import tempfile
from fixtures import documents

root = Path(sys.argv[1]).resolve()
start = int(sys.argv[2]) if len(sys.argv) > 2 else 28817
out = csv.writer(sys.stdout, lineterminator='\n')
out.writerow(('seed','case','variant','file_bytes','events','requests','workspace_bytes','cpu_s'))
variants = ('base', 'git')

def cli(mode, path):
    r = subprocess.run([root / mode / 'codec', 'dump', path, '--as', 'yaml'],
                       capture_output=True, check=False)
    return r.returncode, r.stdout, r.stderr

with tempfile.TemporaryDirectory() as folder:
    p = Path(folder)/'input.yaml'
    for i in range(12):
        seed = start+i
        docs = list(documents(seed).items())
        random.Random(seed).shuffle(docs)
        for case, (body, loops) in docs:
            p.write_text(body, encoding='ascii')
            ref = cli('base', p)
            assert ref[0] == 0 and cli('git', p) == ref, (case,ref[2])
            seen = []
            for mode in (variants if i % 2 == 0 else variants[::-1]):
                data = subprocess.check_output([root / mode / 'probe', p, str(loops)],
                                               text=True).strip().split(',')
                out.writerow((seed,case,mode,len(body),*data))
                seen.append(data[:3])
            assert seen[0] == seen[1]
        for expected, payload in [
            (True,'a: &x [1,2]\nb: *x\nc: *x\nd: &x [3,4,5]\ne: *x\nf: *x\n'),
            (True,'a: &x {u: 7, v: 8}\nb: &y [*x, *x]\nc: *y\nd: *x\ne: *y\n'),
            (False,'a: *missing\n'),
            (False,'a: &x [*x]\n'),
            (False,'a: &x [1,2]\nb: *x\nc: *x\nd: &x [3,4\n'),
        ]:
            p.write_text(payload, encoding='ascii')
            ref = cli('base', p)
            assert (ref[0] == 0) == expected and cli('git', p) == ref
