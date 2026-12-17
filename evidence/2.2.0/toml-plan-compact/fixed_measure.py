"""Check a real fixed-arena admission threshold and exact event parity."""
import csv
import hashlib
from pathlib import Path
import random
import subprocess
import sys
import tempfile

root = Path(sys.argv[1]).resolve()
writer = csv.writer(sys.stdout, lineterminator='\n')
writer.writerow(('arch','case','minimum_base','minimum_tagged','tested_budget',
                 'baseline_status','candidate_status','reference_sha256'))
variants = ('base', 'git')
cases = {
    'small': '[[alpha]]\na=2\n[[beta]]\nb=1\n[[alpha]]\na=3\n',
    'no_plan': '\n'.join(f'item_{i}={i}' for i in range(500))+'\n',
}
r = random.Random(711)
cases['reordered'] = ''.join(
    f'[[alpha]]\nx={i}\n[[alpha.rows]]\ny={r.randrange(10**8)}\n[[beta]]\nz={i}\n'
    for i in range(5000))
qnames = {'armv7': 'arm', 'aarch64': 'aarch64', 'ppc64': 'ppc64'}

def run(arch, variant, path, limit):
    q = [] if arch == 'native' else [str(root / ('qemu-' + qnames[arch]))]
    return subprocess.run(q + [str(root / variant / ('probe-' + arch)),
                                str(path), str(limit)], capture_output=True, check=False)

def exact(arch, variant, path, limit, ref):
    p = run(arch, variant, path, limit)
    if p.returncode == 0:
        assert p.stdout == ref, (arch, variant, limit)
        return True
    assert p.returncode == 4, (arch, variant, limit, p.stderr)
    return False

with tempfile.TemporaryDirectory() as td:
    p = Path(td)/'input.toml'
    for arch in sys.argv[2:]:
        for key, fixture in cases.items():
            p.write_text(fixture, encoding='ascii')
            trial = run(arch, 'base', p, 16*1024*1024)
            assert trial.returncode == 0, (arch, key, trial.stderr)
            ref = trial.stdout
            bounds = []
            for v in variants:
                # Keep enough room to construct the arena itself. A failing
                # attempt is expected to be a decode refusal, not driver error.
                lo, hi = 512, 16*1024*1024
                while lo < hi:
                    mid = (lo + hi)//2
                    if exact(arch, v, p, mid, ref):
                        hi = mid
                    else:
                        lo = mid + 1
                assert exact(arch, v, p, lo, ref)
                assert not exact(arch, v, p, lo-1, ref)
                bounds.append(lo)
            a, b = bounds
            if key == 'no_plan':
                assert a == b
            else:
                assert b < a
            which = (a+b)//2
            results = [run(arch, v, p, which) for v in variants]
            assert results[1].returncode == 0 and results[1].stdout == ref
            assert results[0].returncode == (0 if a == b else 4)
            writer.writerow((arch,key,a,b,which,results[0].returncode,
                             results[1].returncode,hashlib.sha256(ref).hexdigest()))
        for text in ('[[a]]\nx=1\nx=2\n', '[[a]]\n[a]\n',
                     '[[a]]\nx=\n'):
            p.write_text(text, encoding='ascii')
            pair = [run(arch,v,p,4*1024*1024) for v in variants]
            assert pair[0].returncode == pair[1].returncode == 4
            # Arithmetic workspace differs; semantic diagnostic fields cannot.
            assert pair[0].stdout == pair[1].stdout
            assert pair[0].stderr.rsplit(b',',1)[0] == pair[1].stderr.rsplit(b',',1)[0]
