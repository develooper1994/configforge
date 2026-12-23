"""Compare exact CLI output and count parser workspace across many TOML layouts."""
import csv
import random
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(sys.argv[1]).resolve()
first_seed = int(sys.argv[2]) if len(sys.argv) >= 3 else 15981
writer = csv.writer(sys.stdout, lineterminator='\n')
writer.writerow(('seed','case','variant','file_bytes','events','requests','workspace_bytes','cpu_s'))
variants = ('base', 'tagged')

def fixtures(seed):
    r = random.Random(seed)
    small = f'[[books]]\nprice = {r.randrange(100)}\n'
    basic = ''.join(f'k_{i} = {r.randrange(10**8)}\n' for i in range(6000))
    one = ''.join(f'[[feed]]\nkey = {r.randrange(10**8)}\n[feed.meta]\nx = {i}\n'
                  for i in range(10000))
    # Revisiting alpha after beta means the planner must group sections.
    mixed = []
    for i in range(5000):
        mixed.extend((f'[[alpha]]\nx = {i}\n[[alpha.rows]]\ny = {r.randrange(10**8)}\n',
                      f'[[beta]]\nz = {i}\n'))
    return {'small_plan': (small, 10000), 'no_plan': (basic, 25),
            'many_sections': (one, 10), 'interleaved_nested': (''.join(mixed), 10)}

with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp) / 'fixture.toml'
    for i in range(12):
        seed = first_seed + i
        cases = list(fixtures(seed).items())
        random.Random(seed).shuffle(cases)
        for case, (body, loops) in cases:
            path.write_text(body, encoding='ascii')
            pair = [subprocess.run([root / v / 'codec', 'dump', path, '--as', 'toml'],
                                   capture_output=True) for v in variants]
            assert pair[0].returncode == pair[1].returncode == 0, pair[0].stderr
            assert pair[0].stdout == pair[1].stdout and pair[0].stderr == pair[1].stderr
            observed = []
            for v in (variants if i % 2 == 0 else variants[::-1]):
                data = subprocess.check_output([root / v / 'probe', path, str(loops)],
                                               text=True).strip().split(',')
                observed.append(data[:2])
                writer.writerow((seed,case,v,len(body),*data))
            assert observed[0] == observed[1]
        for bad in ('[[alpha]]\nx=1\nx=2\n', '[[alpha]]\n[alpha]\n', '[[alpha]]\nx=\n'):
            path.write_text(bad, encoding='ascii')
            pair = [subprocess.run([root / v / 'codec', 'dump', path, '--as', 'toml'],
                                   capture_output=True) for v in variants]
            assert pair[0].returncode == pair[1].returncode != 0
            assert pair[0].stdout == pair[1].stdout and pair[0].stderr == pair[1].stderr
